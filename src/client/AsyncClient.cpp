#include "client/AsyncClient.hpp"
#include "instr/Timestamp.hpp"
#include <boost/asio/use_future.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <fmt/core.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <chrono>
#include <cstring>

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

AsyncClient::AsyncClient(boost::asio::io_context& ioc, boost::asio::ssl::context& ssl_ctx, 
            const std::string& host, const std::string& port, const std::string& target,
            std::shared_ptr<KalshiAuth> auth)
    : host_(host), port_(port), target_(target), auth_(auth), io_context_(ioc), ssl_context_(ssl_ctx) {
}

AsyncClient::~AsyncClient() {
    disconnect();
}

void AsyncClient::disconnect() {
    if (stream_) {
        // Just close, don't worry about clean shutdown in destructor for now
        boost::system::error_code ec;
        stream_->next_layer().close(ec);
        stream_.reset();
        connected_ = false;
    }
}

boost::asio::awaitable<void> AsyncClient::connect() {
    if (connected_ && stream_) co_return;

    tcp::resolver resolver(io_context_);
    auto endpoints = co_await resolver.async_resolve(host_, port_, boost::asio::use_awaitable);

    stream_ = std::make_unique<ssl::stream<tcp::socket>>(io_context_, ssl_context_);
    
    if (!SSL_set_tlsext_host_name(stream_->native_handle(), host_.c_str())) {
        throw std::runtime_error("SSL_set_tlsext_host_name failed");
    }

    co_await boost::asio::async_connect(stream_->next_layer(), endpoints, boost::asio::use_awaitable);

    // Enable timestamps
    int enabled = 1;
    int fd = stream_->next_layer().native_handle();
    
    // Set SO_RCVTIMEO and SO_SNDTIMEO
    struct timeval tv;
    tv.tv_sec = 5;  // 5 second timeout
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);

    // Enable SO_TIMESTAMPNS - this is critical for kernel timestamping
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

    co_await stream_->async_handshake(ssl::stream_base::client, boost::asio::use_awaitable);
    connected_ = true;
}

void AsyncClient::warmup() {
    // Block until connected
    std::future<void> f = boost::asio::co_spawn(io_context_, 
        [this]() -> boost::asio::awaitable<void> {
            try {
                co_await connect();
            } catch (const std::exception& e) {
                fmt::print("Async warmp failed: {}\n", e.what());
            }
        }, 
        boost::asio::use_future);
    f.wait();
}

LatencyStats AsyncClient::postOrder(const Order& order) {
    // This blocks the calling thread to wait for the result
    // Useful for mixed mode or simple testing
    std::future<LatencyStats> f = boost::asio::co_spawn(io_context_, 
        postOrderAsync(order), 
        boost::asio::use_future);
    
    return f.get();
}

boost::asio::awaitable<LatencyStats> AsyncClient::postOrderAsync(Order order) {
    LatencyStats stats = {};
    
    try {
        if (!connected_ || !stream_) {
            co_await connect();
        }

        if (!auth_) {
            throw std::runtime_error("Authentication not provided");
        }
        
        std::string body = order.to_json();
        std::string timestamp = getTimestamp();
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

        stats.user_start = instr::now();

        // Log request start
        // fmt::print(stderr, "Sending request...\n"); 

        co_await boost::asio::async_write(*stream_, boost::asio::buffer(request), boost::asio::use_awaitable);

        boost::asio::streambuf response;
        co_await boost::asio::async_read_until(*stream_, response, "\r\n", boost::asio::use_awaitable);

        // Capture kernel timestamp
#ifdef __linux__
        int fd = stream_->next_layer().native_handle();
        
        // Method 1: Try ioctl (older method, less reliable)
        struct timespec ts;
        if (ioctl(fd, SIOCGSTAMPNS, &ts) == 0) {
            if (ts.tv_sec > 0 || ts.tv_nsec > 0) {
                stats.kernel_recv.nanos = static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + ts.tv_nsec;
            }
        } else {
            // ioctl failed - try recvmsg method
        }
        
        // Method 2: Try recvmsg with MSG_PEEK to get control messages (only if ioctl failed)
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

        stats.user_end = instr::now();

    } catch (const std::exception& e) {
        fmt::print(stderr, "Async request failed: {}\n", e.what());
        disconnect();
        // Return empty stats
    }

    co_return stats;
}
