#pragma once

#include "client/IClient.hpp"
#include "client/KalshiAuth.hpp"
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <memory>
#include <string>
#include <vector>
#include <functional>

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace websocket = beast::websocket; // from <boost/beast/websocket.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>

struct WsStats {
    uint64_t msg_count = 0;
    std::vector<double> inter_arrival_us; // Time between messages
    std::vector<double> processing_us;    // Time to parse/process
    std::vector<double> exchange_latency_us; // Local Time - Exchange Timestamp
};

class WsClient {
public:
    WsClient(net::io_context& ioc, ssl::context& ssl_ctx, 
             const std::string& host, const std::string& port,
             std::shared_ptr<KalshiAuth> auth);
    ~WsClient();

    // Connect and run the WebSocket loop
    // ticker: e.g., "KXNBAGAME-25DEC09MIAORL-ORL"
    void run(const std::string& ticker, std::function<void(const WsStats&)> on_stats);

    // Async version for harness
    net::awaitable<void> runAsync(std::string ticker, std::string side);
    
    WsStats getStats() const { return stats_; }

private:
    std::string host_;
    std::string port_;
    std::shared_ptr<KalshiAuth> auth_;
    
    net::io_context& ioc_;
    ssl::context& ssl_ctx_;
    websocket::stream<ssl::stream<beast::tcp_stream>> ws_;
    beast::flat_buffer buffer_;
    
    WsStats stats_;
    bool running_ = false;

    net::awaitable<void> connect();
    net::awaitable<void> authenticate();
    net::awaitable<void> subscribe(const std::string& ticker);
    net::awaitable<void> read_loop(std::string side);
};

