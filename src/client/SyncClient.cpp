#include "client/SyncClient.hpp"
#include "instr/Timestamp.hpp"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <fmt/core.h>
#include <iostream>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <chrono>
#include <cstring>

// Linux specific ioctl for timestamp if not defined
#ifndef SIOCGSTAMPNS
#define SIOCGSTAMPNS 0x8907
#endif

// SO_TIMESTAMPNS for control messages
#ifndef SO_TIMESTAMPNS
#define SO_TIMESTAMPNS 35
#endif

using boost::asio::ip::tcp;
namespace ssl = boost::asio::ssl;

static std::string getTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    return std::to_string(ms);
}

SyncClient::SyncClient(const std::string& host, const std::string& port, const std::string& target, std::shared_ptr<KalshiAuth> auth)
    : host_(host), port_(port), target_(target), auth_(auth), ssl_context_(ssl::context::tls_client) {
    
    ssl_context_.set_default_verify_paths();
    // In production/benchmarking against self-signed or test envs, might need:
    // ssl_context_.set_verify_mode(ssl::verify_none);
    ssl_context_.set_verify_mode(ssl::verify_peer);
}

SyncClient::~SyncClient() {
    disconnect();
}

void SyncClient::connect() {
    if (stream_) return;

    tcp::resolver resolver(io_context_);
    auto endpoints = resolver.resolve(host_, port_);

    stream_ = std::make_unique<ssl::stream<TimestampedSocket>>(io_context_, ssl_context_);
    
    // Set SNI Hostname (required for many HTTPS servers)
    if (!SSL_set_tlsext_host_name(stream_->native_handle(), host_.c_str())) {
        throw boost::system::system_error(
            ::ERR_get_error(), boost::asio::error::get_ssl_category());
    }

    boost::asio::connect(stream_->next_layer().next_layer(), endpoints);
    
    // Enable timestamps via the wrapper
    stream_->next_layer().enable_timestamping();

    stream_->handshake(ssl::stream_base::client);
}

void SyncClient::disconnect() {
    if (stream_) {
        boost::system::error_code ec;
        stream_->shutdown(ec);
        stream_->next_layer().close(ec);
        stream_.reset();
    }
}

void SyncClient::warmup() {
    try {
        connect();
        // Send a dummy request or just handshake
        // Here we just ensure connected
    } catch (const std::exception& e) {
        fmt::print(stderr, "Warmup failed: {}\n", e.what());
    }
}

LatencyStats SyncClient::postOrder(const Order& order) {
    LatencyStats stats = {};
    
    if (!stream_) {
        try {
            connect();
        } catch (const std::exception& e) {
            fmt::print(stderr, "Connect failed: {}\n", e.what());
            return stats;
        }
    }

    std::string body = order.to_json();
    std::string timestamp = getTimestamp();
    
    // Sign request
    // Method: POST
    // Path: target_ (should include /trade-api/v2/portfolio/orders)
    std::string signature = auth_->sign(timestamp, "POST", target_);

    std::string request = fmt::format(
        "POST {} HTTP/1.1\r\n"
        "Host: {}\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: {}\r\n"
        "Connection: keep-alive\r\n"
        "KALSHI-ACCESS-KEY: {}\r\n"
        "KALSHI-ACCESS-SIGNATURE: {}\r\n"
        "KALSHI-ACCESS-TIMESTAMP: {}\r\n"
        "\r\n"
        "{}",
        target_, host_, body.length(), 
        auth_->getKeyId(), signature, timestamp,
        body
    );

    try {
        stats.user_start = instr::now();
        
        boost::asio::write(*stream_, boost::asio::buffer(request));

        boost::asio::streambuf response;
        // Read until header end
        boost::asio::read_until(*stream_, response, "\r\n");
        
        // At this point we received the first packet(s).
        // Get the timestamp captured by TimestampedSocket during read
        stats.kernel_recv.nanos = stream_->next_layer().get_last_kernel_timestamp();
        
        // Reset for next time
        stream_->next_layer().reset_timestamp();

        // Read rest of response (optional for latency, but good for correctness)
        // For benchmarking, we might just stop here or read basic body.
        // Reading full response:
        // boost::asio::read(*stream_, response); // This blocks until EOF which is bad for Keep-Alive
        
        stats.user_end = instr::now();
        
    } catch (const std::exception& e) {
        // Reconnect on error
        disconnect();
    }

    return stats;
}
