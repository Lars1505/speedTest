#pragma once

#include "client/IClient.hpp"
#include "client/KalshiAuth.hpp"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/awaitable.hpp>
#include <memory>
#include <string>

class AsyncClient : public IClient {
public:
    AsyncClient(boost::asio::io_context& ioc, boost::asio::ssl::context& ssl_ctx, 
                const std::string& host, const std::string& port, const std::string& target,
                std::shared_ptr<KalshiAuth> auth);
    ~AsyncClient() override;

    LatencyStats postOrder(const Order& order) override;
    void warmup() override;

    // Async version for high-concurrency harness usage
    boost::asio::awaitable<LatencyStats> postOrderAsync(Order order);

private:
    std::string host_;
    std::string port_;
    std::string target_;
    std::shared_ptr<KalshiAuth> auth_;
    
    boost::asio::io_context& io_context_;
    boost::asio::ssl::context& ssl_context_;
    std::unique_ptr<boost::asio::ssl::stream<boost::asio::ip::tcp::socket>> stream_;
    bool connected_ = false;

    boost::asio::awaitable<void> connect();
    void disconnect();
};
