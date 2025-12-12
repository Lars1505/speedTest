#pragma once

#include "client/IClient.hpp"
#include "client/KalshiAuth.hpp"
#include "client/TimestampedSocket.hpp"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <string>
#include <memory>

class SyncClient : public IClient {
public:
    SyncClient(const std::string& host, const std::string& port, const std::string& target, std::shared_ptr<KalshiAuth> auth);
    ~SyncClient();

    LatencyStats postOrder(const Order& order) override;
    void warmup() override;

private:
    std::string host_;
    std::string port_;
    std::string target_;
    std::shared_ptr<KalshiAuth> auth_;
    
    boost::asio::io_context io_context_;
    boost::asio::ssl::context ssl_context_;
    std::unique_ptr<boost::asio::ssl::stream<TimestampedSocket>> stream_;

    void connect();
    void disconnect();
};
