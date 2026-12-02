.PHONY: build test bench run report clean

build:
	cmake -S engine -B engine/build -DCMAKE_BUILD_TYPE=Release
	cmake --build engine/build -j
	cd ems && sbt -batch compile

test:
	ctest --test-dir engine/build --output-on-failure
	cd ems && sbt -batch test
	python -m pytest -q tests

bench:
	./engine/build/bench_order_book

# 20 seeded markets x 2 algos, then the report (about 3 minutes)
run:
	python sim/run_scenarios.py

report:
	python report/execution_report.py

clean:
	rm -rf engine/build ems/target ems/project/target logs
