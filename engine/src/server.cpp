// Matching engine as a TCP server. One thread, poll(), newline-delimited JSON. See docs/protocol.md.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "order_book.hpp"

using json = nlohmann::json;
using ob::OrderBook;
using ob::Side;

namespace {

volatile std::sig_atomic_t g_running = 1;
void stop(int) { g_running = 0; }

struct Client {
    std::string name;
    std::string inbox;  // bytes read but not yet a full line
};

struct OrderInfo {
    std::string client_order_id;
    int fd;
    std::string symbol;
    Side side;
};

struct Top {
    ob::Price bid = 0, ask = 0;
    ob::Qty bid_qty = 0, ask_qty = 0;
    bool operator==(const Top& o) const {
        return bid == o.bid && ask == o.ask && bid_qty == o.bid_qty && ask_qty == o.ask_qty;
    }
};

class Engine {
public:
    explicit Engine(const std::string& log_path) : log_(log_path) {
        log_ << "ts_ns,event,client,order_id,symbol,side,order_type,price,qty,remaining,bid,ask,note\n";
    }

    void add_client(int fd) { clients_[fd] = {"c" + std::to_string(++client_count_), ""}; }
    void remove_client(int fd) { clients_.erase(fd); }  // its resting orders stay on the book

    void on_bytes(int fd, const char* data, size_t n) {
        std::string& inbox = clients_[fd].inbox;
        inbox.append(data, n);
        size_t newline;
        while ((newline = inbox.find('\n')) != std::string::npos) {
            std::string line = inbox.substr(0, newline);
            inbox.erase(0, newline + 1);
            if (!line.empty()) on_line(fd, line);
        }
    }

private:
    std::unordered_map<int, Client> clients_;
    std::unordered_map<std::string, OrderBook> books_;
    std::unordered_map<std::string, Top> tops_;
    std::unordered_map<std::string, ob::OrderId> ids_;     // client order id -> engine id
    std::unordered_map<ob::OrderId, OrderInfo> orders_;    // live orders only
    ob::OrderId next_id_ = 1;
    int client_count_ = 0;
    std::ofstream log_;

    static long long now_ns() {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count();
    }

    void send_to(int fd, const json& msg) {
        if (!clients_.count(fd)) return;  // owner has disconnected
        const std::string line = msg.dump() + "\n";
        ::send(fd, line.data(), line.size(), 0);
    }

    void log(const std::string& event, const std::string& client, const std::string& order_id,
             const std::string& symbol, const std::string& side, const std::string& type, ob::Price price,
             ob::Qty qty, ob::Qty remaining, ob::Price bid, ob::Price ask, const std::string& note) {
        log_ << now_ns() << ',' << event << ',' << client << ',' << order_id << ',' << symbol << ',' << side << ','
             << type << ',' << price << ',' << qty << ',' << remaining << ',' << bid << ',' << ask << ',' << note
             << '\n';
        log_.flush();
    }

    void reject(int fd, const std::string& id, const std::string& reason) {
        send_to(fd, {{"type", "REJECT"}, {"id", id}, {"reason", reason}});
        log("REJECT", clients_[fd].name, id, "", "", "", 0, 0, 0, 0, 0, reason);
    }

    static ob::Qty filled(const std::vector<ob::Fill>& fills) {
        ob::Qty total = 0;
        for (const auto& f : fills) total += f.qty;
        return total;
    }

    void forget(ob::OrderId id) {
        auto it = orders_.find(id);
        if (it == orders_.end()) return;
        ids_.erase(it->second.client_order_id);
        orders_.erase(it);
    }

    void report_fills(const std::string& symbol, const std::vector<ob::Fill>& fills, const OrderInfo& taker) {
        for (const auto& f : fills) {
            const OrderInfo maker = orders_.at(f.maker_id);
            send_to(taker.fd, {{"type", "FILL"}, {"id", taker.client_order_id}, {"symbol", symbol},
                               {"price", f.price}, {"qty", f.qty}, {"remaining", f.taker_remaining}});
            send_to(maker.fd, {{"type", "FILL"}, {"id", maker.client_order_id}, {"symbol", symbol},
                               {"price", f.price}, {"qty", f.qty}, {"remaining", f.maker_remaining}});
            const std::string taker_name = clients_.count(taker.fd) ? clients_[taker.fd].name : "gone";
            const std::string maker_name = clients_.count(maker.fd) ? clients_[maker.fd].name : "gone";
            log("FILL", taker_name, taker.client_order_id, symbol, taker.side == Side::Buy ? "BUY" : "SELL", "",
                f.price, f.qty, f.taker_remaining, 0, 0, "taker");
            log("FILL", maker_name, maker.client_order_id, symbol, maker.side == Side::Buy ? "BUY" : "SELL", "",
                f.price, f.qty, f.maker_remaining, 0, 0, "maker");
            if (f.maker_remaining == 0) forget(f.maker_id);
        }
    }

    void publish_top(const std::string& symbol) {
        const OrderBook& book = books_[symbol];
        Top top;
        if (auto b = book.best_bid()) { top.bid = b->price; top.bid_qty = b->qty; }
        if (auto a = book.best_ask()) { top.ask = a->price; top.ask_qty = a->qty; }
        if (top == tops_[symbol]) return;
        tops_[symbol] = top;
        const json msg = {{"type", "BOOK_TOP"}, {"symbol", symbol}, {"bid", top.bid}, {"bid_qty", top.bid_qty},
                          {"ask", top.ask}, {"ask_qty", top.ask_qty}};
        for (auto& [fd, client] : clients_) send_to(fd, msg);
        log("BOOK_TOP", "", "", symbol, "", "", 0, 0, 0, top.bid, top.ask, "");
    }

    void on_line(int fd, const std::string& line) {
        json msg = json::parse(line, nullptr, false);
        if (msg.is_discarded() || !msg.is_object()) return reject(fd, "", "not valid JSON");
        const std::string type = msg.value("type", "");
        const std::string id = msg.value("id", "");
        if (id.empty()) return reject(fd, id, "missing id");
        try {
            if (type == "NEW") on_new(fd, id, msg);
            else if (type == "CANCEL") on_cancel(fd, id);
            else if (type == "AMEND") on_amend(fd, id, msg);
            else reject(fd, id, "unknown type");
        } catch (const json::exception&) {
            reject(fd, id, "bad field type");
        }
    }

    void on_new(int fd, const std::string& id, const json& msg) {
        const std::string symbol = msg.value("symbol", "");
        const std::string side_text = msg.value("side", "");
        const std::string order_type = msg.value("order_type", "LIMIT");
        const ob::Qty qty = msg.value("qty", ob::Qty{0});
        const ob::Price price = msg.value("price", ob::Price{0});
        if (symbol.empty()) return reject(fd, id, "missing symbol");
        if (side_text != "BUY" && side_text != "SELL") return reject(fd, id, "side must be BUY or SELL");
        if (order_type != "LIMIT" && order_type != "MARKET") return reject(fd, id, "order_type must be LIMIT or MARKET");
        if (ids_.count(id)) return reject(fd, id, "duplicate id");
        if (qty <= 0) return reject(fd, id, "qty must be positive");
        if (order_type == "LIMIT" && price <= 0) return reject(fd, id, "price must be positive");

        const Side side = side_text == "BUY" ? Side::Buy : Side::Sell;
        const ob::OrderId engine_id = next_id_++;
        const OrderInfo info{id, fd, symbol, side};
        ids_[id] = engine_id;
        orders_[engine_id] = info;
        log("NEW", clients_[fd].name, id, symbol, side_text, order_type, price, qty, qty, 0, 0, "");

        OrderBook& book = books_[symbol];
        const auto fills = order_type == "LIMIT" ? book.add_limit(engine_id, side, price, qty)
                                                 : book.add_market(engine_id, side, qty);
        const ob::Qty resting = book.remaining(engine_id);
        // filled_qty tells the client how much to expect in the FILL messages that follow
        send_to(fd, {{"type", "ACK"}, {"id", id}, {"resting_qty", resting}, {"filled_qty", filled(*fills)}});
        log("ACK", clients_[fd].name, id, symbol, side_text, order_type, price, qty, resting, 0, 0, "");
        report_fills(symbol, *fills, info);
        if (resting == 0) forget(engine_id);
        publish_top(symbol);
    }

    void on_cancel(int fd, const std::string& id) {
        auto it = ids_.find(id);
        if (it == ids_.end()) return reject(fd, id, "unknown order");
        const OrderInfo info = orders_.at(it->second);
        if (info.fd != fd) return reject(fd, id, "not your order");
        books_[info.symbol].cancel(it->second);
        forget(it->second);
        send_to(fd, {{"type", "ACK"}, {"id", id}, {"resting_qty", 0}, {"filled_qty", 0}});
        log("CANCEL", clients_[fd].name, id, info.symbol, "", "", 0, 0, 0, 0, 0, "");
        publish_top(info.symbol);
    }

    void on_amend(int fd, const std::string& id, const json& msg) {
        auto it = ids_.find(id);
        if (it == ids_.end()) return reject(fd, id, "unknown order");
        const ob::OrderId engine_id = it->second;
        const OrderInfo info = orders_.at(engine_id);
        if (info.fd != fd) return reject(fd, id, "not your order");
        const ob::Price price = msg.value("price", ob::Price{0});
        const ob::Qty qty = msg.value("qty", ob::Qty{0});

        OrderBook& book = books_[info.symbol];
        std::vector<ob::Fill> fills;
        if (book.amend(engine_id, price, qty, &fills) != ob::AmendResult::Ok)
            return reject(fd, id, "price and qty must be positive");
        const ob::Qty resting = book.remaining(engine_id);
        send_to(fd, {{"type", "ACK"}, {"id", id}, {"resting_qty", resting}, {"filled_qty", filled(fills)}});
        log("AMEND", clients_[fd].name, id, info.symbol, "", "", price, qty, resting, 0, 0, "");
        report_fills(info.symbol, fills, info);
        if (resting == 0) forget(engine_id);
        publish_top(info.symbol);
    }
};

int listen_on(int port) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(fd, 16) != 0) {
        std::cerr << "cannot listen on port " << port << ": " << std::strerror(errno) << "\n";
        std::exit(1);
    }
    return fd;
}

}  // namespace

int main(int argc, char** argv) {
    int port = 9001;
    std::string log_path = "logs/events.csv";
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::string(argv[i]) == "--port") port = std::stoi(argv[i + 1]);
        if (std::string(argv[i]) == "--log") log_path = argv[i + 1];
    }
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    std::signal(SIGPIPE, SIG_IGN);

    Engine engine(log_path);
    const int listener = listen_on(port);
    std::vector<pollfd> fds{{listener, POLLIN, 0}};
    std::cout << "engine listening on " << port << ", logging to " << log_path << std::endl;

    char buffer[4096];
    while (g_running) {
        if (::poll(fds.data(), fds.size(), 200) <= 0) continue;
        if (fds[0].revents & POLLIN) {
            const int client = ::accept(listener, nullptr, nullptr);
            if (client >= 0) {
                int yes = 1;
                ::setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
                fds.push_back({client, POLLIN, 0});
                engine.add_client(client);
            }
        }
        for (size_t i = fds.size() - 1; i >= 1; --i) {
            if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t n = ::recv(fds[i].fd, buffer, sizeof(buffer), 0);
            if (n <= 0) {
                engine.remove_client(fds[i].fd);
                ::close(fds[i].fd);
                fds.erase(fds.begin() + static_cast<long>(i));
            } else {
                engine.on_bytes(fds[i].fd, buffer, static_cast<size_t>(n));
            }
        }
    }
    for (auto& p : fds) ::close(p.fd);
    return 0;
}
