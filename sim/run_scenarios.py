"""Run the same parent order with TWAP and with VWAP against 20 different seeded markets.

    python sim/run_scenarios.py            # 20 seeds, about 3 minutes
    python sim/run_scenarios.py --seeds 2  # quick check

For every run it starts a fresh engine, starts the flow generator, runs the Scala EMS once and saves
the engine's event log as logs/run_<seed>_<algo>.csv. logs/runs.csv lists what was run.
Build first: `make build` (CMake for the engine, sbt for the EMS).
"""

import argparse
import csv
import json
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENGINE = ROOT / "engine" / "build" / "engine"
LOGS = ROOT / "logs"

QTY, SLICES, SLICE_MS = 5000, 10, 400


def ems_classpath():
    out = subprocess.run(["sbt", "-batch", "-error", "-no-colors", "compile", "export Runtime/fullClasspath"],
                         cwd=ROOT / "ems", capture_output=True, text=True, check=True).stdout
    # sbt can print other lines (and terminal control codes) around it, so pick the line that is the classpath
    return next(line.strip() for line in reversed(out.splitlines()) if "target" in line and "classes" in line)


def run_one(seed, algo, port, classpath):
    log = LOGS / f"run_{seed}_{algo}.csv"
    duration = SLICES * SLICE_MS / 1000
    engine = subprocess.Popen([str(ENGINE), "--port", str(port), "--log", str(log)], stdout=subprocess.DEVNULL)
    time.sleep(0.3)
    flow = subprocess.Popen([sys.executable, str(ROOT / "sim" / "flow.py"), "--port", str(port), "--seed", str(seed),
                             "--duration", str(duration + 1.0)], stdout=subprocess.DEVNULL)
    time.sleep(0.5)  # let the flow build a book before the parent order arrives
    try:
        ems = subprocess.run(
            ["java", "-cp", classpath, "ems.Main", "--port", str(port), "--algo", algo.lower(), "--id", algo,
             "--side", "buy", "--qty", str(QTY), "--slices", str(SLICES), "--slice-ms", str(SLICE_MS),
             "--profile", str(ROOT / "config" / "volume_profile.json")],
            capture_output=True, text=True, timeout=60, check=True)
        summary = json.loads(ems.stdout.strip().splitlines()[-1])
    finally:
        flow.wait(timeout=30)
        engine.terminate()
        engine.wait(timeout=10)
    return {"seed": seed, "log": log.name, **summary}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seeds", type=int, default=20)
    args = parser.parse_args()
    if not ENGINE.exists():
        sys.exit("engine not built. Run `make build` first.")
    LOGS.mkdir(exist_ok=True)
    classpath = ems_classpath()

    rows = []
    for seed in range(1, args.seeds + 1):
        for i, algo in enumerate(("TWAP", "VWAP")):
            row = run_one(seed, algo, 9400 + seed * 2 + i, classpath)
            rows.append(row)
            print(f"seed {seed:>2} {algo}: filled {row['filled']:.0f}/{row['quantity']:.0f} "
                  f"avg {row['avg_fill_price']:.2f} in {row['child_orders']} child orders")

    with (LOGS / "runs.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print(f"wrote {LOGS / 'runs.csv'}")


if __name__ == "__main__":
    main()
