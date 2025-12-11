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

    stream_ = std::make_unique<ssl::stream<tcp::socket>>(io_context_, ssl_context_);
    
    // Set SNI Hostname (required for many HTTPS servers)
    if (!SSL_set_tlsext_host_name(stream_->native_handle(), host_.c_str())) {
        throw boost::system::system_error(
            ::ERR_get_error(), boost::asio::error::get_ssl_category());
    }

    boost::asio::connect(stream_->next_layer(), endpoints);
    
    // Enable SO_TIMESTAMPNS on the underlying socket
    int enabled = 1;
    int fd = stream_->next_layer().native_handle();
    if (setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &enabled, sizeof(enabled)) < 0) {
        fmt::print(stderr, "Failed to set SO_TIMESTAMPNS: {}\n", strerror(errno));
    } else {
        // Verify it was set
        int verify = 0;
        socklen_t len = sizeof(verify);
        if (getsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &verify, &len) == 0) {
            if (verify == 0) {
                fmt::print(stderr, "Warning: SO_TIMESTAMPNS was set but verify shows 0\n");
            }
        }
    }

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
        // Try to capture kernel timestamp of the last packet received.
#ifdef __linux__
        int fd = stream_->next_layer().native_handle();
        
        // Method 1: Try ioctl (older method, less reliable)
        struct timespec ts;
        if (ioctl(fd, SIOCGSTAMPNS, &ts) == 0) {
            if (ts.tv_sec > 0 || ts.tv_nsec > 0) {
                stats.kernel_recv.nanos = static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + ts.tv_nsec;
            } else {
                // ioctl returned 0 but timestamp is invalid - try recvmsg method
                // This happens when ioctl doesn't have a valid timestamp
            }
        } else {
            // ioctl failed - log for debugging
            fmt::print(stderr, "ioctl(SIOCGSTAMPNS) failed: {}\n", strerror(errno));
        }
        
        // Method 2: Try recvmsg with MSG_PEEK to get control messages (only if ioctl failed)
        // Note: This might not work if Boost.Asio has already consumed the data
        if (stats.kernel_recv.nanos == 0) {
            char peek_buf[1];
            struct msghdr msg = {};
            struct iovec iov = {};
            char control_buf[256];
            
            iov.iov_base = peek_buf;
            iov.iov_len = 1;
            msg.msg_iov = &iov;
            msg.msg_iovlen = 1;
            msg.msg_control = control_buf;
            msg.msg_controllen = sizeof(control_buf);
            
            // Peek at socket to get control messages with timestamp
            ssize_t n = recvmsg(fd, &msg, MSG_PEEK | MSG_DONTWAIT);
            if (n >= 0) {
                // Extract timestamp from control messages
                struct cmsghdr* cmsg;
                for (cmsg = CMSG_FIRSTHDR(&msg); cmsg != NULL; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
                    if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMPNS) {
                        struct timespec* ts_ptr = (struct timespec*)CMSG_DATA(cmsg);
                        if (ts_ptr->tv_sec > 0 || ts_ptr->tv_nsec > 0) {
                            stats.kernel_recv.nanos = static_cast<uint64_t>(ts_ptr->tv_sec) * 1000000000ULL + ts_ptr->tv_nsec;
                            break; // Found valid timestamp
                        }
                    }
                }
            }
        }
        
        // Debug: Log if we still don't have a timestamp
        static int debug_count = 0;
        if (stats.kernel_recv.nanos == 0 && (debug_count++ % 100 == 0)) {
            fmt::print(stderr, "Warning: Kernel timestamp not captured (attempt {})\n", debug_count);
        }
#endif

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
