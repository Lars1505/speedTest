#include "client/WsClient.hpp"
#include "instr/Timestamp.hpp"
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <fmt/core.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <iostream>

using json = nlohmann::json;

static std::string getTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    return std::to_string(ms);
}

WsClient::WsClient(net::io_context& ioc, ssl::context& ssl_ctx, 
                   const std::string& host, const std::string& port,
                   std::shared_ptr<KalshiAuth> auth)
    : host_(host), port_(port), auth_(auth), ioc_(ioc), ssl_ctx_(ssl_ctx), 
      ws_(ioc, ssl_ctx) {
}

WsClient::~WsClient() {
    running_ = false;
}

boost::asio::awaitable<void> WsClient::runAsync(std::string ticker, std::string side) {
    try {
        co_await connect();
        // Kalshi WS doesn't use standard HTTP auth headers for connection usually,
        // but sends auth/sub message after connect.
        // Wait, Python code sends headers during connect:
        // headers = [("KALSHI-ACCESS-KEY", ...), ...]
        // async with websockets.connect(..., additional_headers=headers)
        
        // We need to redo connect to include headers if we want to match Python exactly.
        // But beast websocket handshake takes a decorator for headers.
        
        co_await authenticate(); // If headers approach fails or is alternative
        co_await subscribe(ticker);
        co_await read_loop(side);
    } catch (const std::exception& e) {
        fmt::print(stderr, "WebSocket error: {}\n", e.what());
    }
}

boost::asio::awaitable<void> WsClient::connect() {
    tcp::resolver resolver(ioc_);
    auto const results = co_await resolver.async_resolve(host_, port_, net::use_awaitable);

    beast::get_lowest_layer(ws_).expires_after(std::chrono::seconds(30));
    co_await beast::get_lowest_layer(ws_).async_connect(results, net::use_awaitable);

    // SNI
    if(!SSL_set_tlsext_host_name(ws_.next_layer().native_handle(), host_.c_str()))
        throw beast::system_error(
            beast::error_code(static_cast<int>(::ERR_get_error()), net::error::get_ssl_category()),
            "SSL_set_tlsext_host_name");

    beast::get_lowest_layer(ws_).expires_after(std::chrono::seconds(30));
    // SSL handshake
    co_await ws_.next_layer().async_handshake(ssl::stream_base::client, net::use_awaitable);

    beast::get_lowest_layer(ws_).expires_never();
    ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));

    // Decorator for headers to match Python script
    std::string timestamp = getTimestamp();
    std::string signature = auth_->sign(timestamp, "GET", "/trade-api/ws/v2");
    
    // Set decorator
    ws_.set_option(websocket::stream_base::decorator(
        [&](websocket::request_type& req) {
            req.set("KALSHI-ACCESS-KEY", auth_->getKeyId());
            req.set("KALSHI-ACCESS-SIGNATURE", signature);
            req.set("KALSHI-ACCESS-TIMESTAMP", timestamp);
        }
    ));

    // WebSocket Handshake
    co_await ws_.async_handshake(host_, "/trade-api/ws/v2", net::use_awaitable);
        
    running_ = true;
    fmt::print(stderr, "WS Connected to {}\n", host_);
}

boost::asio::awaitable<void> WsClient::authenticate() {
    // If headers worked, we might not need this. 
    // But keeping empty for now or for app-level auth if needed.
    co_return;
}

boost::asio::awaitable<void> WsClient::subscribe(const std::string& ticker) {
    json msg = {
        {"id", 1},
        {"cmd", "subscribe"},
        {"params", {
            {"channels", {"trade"}},
            {"market_ticker", ticker}
        }}
    };
    
    std::string str = msg.dump();
    co_await ws_.async_write(net::buffer(str), net::use_awaitable);
    fmt::print(stderr, "Subscribed to {}\n", ticker);
}

boost::asio::awaitable<void> WsClient::read_loop(std::string side) {
    auto last_msg_time = instr::now();
    
    while(running_) {
        try {
            buffer_.clear();
            
            // Measure time just before read completes (approximate) is hard with async.
            // We measure inter-arrival time: time between read completions.
            
            co_await ws_.async_read(buffer_, net::use_awaitable);
            auto now = instr::now();
            
            // Calculate inter-arrival time
            if (stats_.msg_count > 0) {
                double inter_arrival = (double)(now.nanos - last_msg_time.nanos) / 1000.0; // us
                stats_.inter_arrival_us.push_back(inter_arrival);
            }
            last_msg_time = now;
            stats_.msg_count++;
            
            // Parse JSON (measure processing time)
            auto start_proc = instr::now();
            
            std::string data_str = beast::buffers_to_string(buffer_.data());
            json data = json::parse(data_str);
            
            // Simulate processing logic from Python script
            if (data.value("type", "") == "trade") {
                auto msg = data.value("msg", json::object());
                // price_key = f"{self.side}_price_dollars"
                std::string price_key = side + "_price_dollars";
                
                // Access fields
                if (msg.contains(price_key)) {
                    double price = 0.0;
                    if (msg[price_key].is_string()) {
                        try { price = std::stod(msg[price_key].get<std::string>()); } catch(...) {}
                    } else if (msg[price_key].is_number()) {
                        price = msg[price_key].get<double>();
                    }

                    double ts = 0.0;
                    if (msg.contains("ts")) {
                        if (msg["ts"].is_string()) {
                            try { ts = std::stod(msg["ts"].get<std::string>()); } catch(...) {}
                        } else if (msg["ts"].is_number()) {
                            ts = msg["ts"].get<double>();
                        }
                    }
                    
                    if (ts > 0) {
                        // ts is likely in seconds (float). Convert to microseconds.
                        // Local time 'now' is in nanoseconds since epoch (from instr::now() which uses system_clock)
                        // Wait, instr::now() might be steady_clock or system_clock. 
                        // Let's check Timestamp.cpp. If it's steady_clock, we can't compare with epoch.
                        // Assuming we need system time for this comparison.
                        
                        auto sys_now = std::chrono::system_clock::now();
                        double sys_now_us = std::chrono::duration_cast<std::chrono::microseconds>(sys_now.time_since_epoch()).count();
                        double exchange_ts_us = ts * 1000000.0;
                        
                        // If the difference is huge (e.g. years), then ts might be ms.
                        // Kalshi usually uses seconds for 'ts' in trade messages.
                        
                        double latency = sys_now_us - exchange_ts_us;
                        stats_.exchange_latency_us.push_back(latency);
                    }

                    volatile double v_price = price;
                    volatile double v_ts = ts;
                    (void)v_price; (void)v_ts;
                }
            }
            
            auto end_proc = instr::now();
            double proc_time = (double)(end_proc.nanos - start_proc.nanos) / 1000.0; // us
            stats_.processing_us.push_back(proc_time);
            
        } catch(beast::system_error const& se) {
            if(se.code() != websocket::error::closed) {
                fmt::print(stderr, "WS Read Error: {}\n", se.code().message());
            }
            break;
        }
    }
}

