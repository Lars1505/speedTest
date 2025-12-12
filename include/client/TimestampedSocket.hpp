#pragma once

#include <boost/asio.hpp>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <vector>
#include <ctime>
#include <iostream>

// Define constants for different platforms
#ifdef __APPLE__
    #ifndef SO_TIMESTAMP
    #define SO_TIMESTAMP 0x0400
    #endif
#else
    #ifndef SO_TIMESTAMPNS
    #define SO_TIMESTAMPNS 35
    #endif
#endif

class TimestampedSocket {
public:
    using lowest_layer_type = boost::asio::ip::tcp::socket;
    using executor_type = lowest_layer_type::executor_type;
    using native_handle_type = lowest_layer_type::native_handle_type;

    explicit TimestampedSocket(boost::asio::io_context& ioc) 
        : socket_(ioc) {}

    // Proxy everything to the underlying socket
    lowest_layer_type& lowest_layer() { return socket_; }
    const lowest_layer_type& lowest_layer() const { return socket_; }
    
    executor_type get_executor() { return socket_.get_executor(); }
    native_handle_type native_handle() { return socket_.native_handle(); }

    void close(boost::system::error_code& ec) { socket_.close(ec); }

    void enable_timestamping() {
        int enabled = 1;
        int fd = socket_.native_handle();
#ifdef __APPLE__
        if (setsockopt(fd, SOL_SOCKET, SO_TIMESTAMP, &enabled, sizeof(enabled)) < 0) {
             perror("setsockopt SO_TIMESTAMP");
        }
#else
        if (setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &enabled, sizeof(enabled)) < 0) {
             perror("setsockopt SO_TIMESTAMPNS");
        }
#endif
    }
    
    // Implement read_some with recvmsg
    template <typename MutableBufferSequence>
    size_t read_some(const MutableBufferSequence& buffers, boost::system::error_code& ec) {
        // Construct iovec from buffers
        std::vector<struct iovec> iovs;
        
        auto begin = boost::asio::buffer_sequence_begin(buffers);
        auto end = boost::asio::buffer_sequence_end(buffers);

        for (auto it = begin; it != end; ++it) {
            iovs.push_back({(void*)it->data(), it->size()});
        }

        if (iovs.empty()) return 0;

        struct msghdr msg = {};
        msg.msg_iov = iovs.data();
        msg.msg_iovlen = static_cast<int>(iovs.size());
        
        union {
            char buf[1024]; // Generous buffer
            struct cmsghdr align;
        } control_un;
        
        msg.msg_control = control_un.buf;
        msg.msg_controllen = sizeof(control_un.buf);

        int fd = socket_.native_handle();
        
        ssize_t n = recvmsg(fd, &msg, 0);

        if (n < 0) {
            ec = boost::system::error_code(errno, boost::system::generic_category());
            return 0;
        }
        
        ec = boost::system::error_code();

        // Extract timestamp
        if (msg.msg_controllen > 0) {
            struct cmsghdr* cmsg;
            for (cmsg = CMSG_FIRSTHDR(&msg); cmsg != NULL; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
#ifdef __APPLE__
                if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMP) {
                    struct timeval* tv = (struct timeval*)CMSG_DATA(cmsg);
                    last_kernel_timestamp_ = static_cast<uint64_t>(tv->tv_sec) * 1000000000ULL + 
                                             static_cast<uint64_t>(tv->tv_usec) * 1000ULL;
                }
#else
                if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMPNS) {
                    struct timespec* ts = (struct timespec*)CMSG_DATA(cmsg);
                    last_kernel_timestamp_ = static_cast<uint64_t>(ts->tv_sec) * 1000000000ULL + ts->tv_nsec;
                }
#endif
            }
        }

        return n;
    }

    template <typename ConstBufferSequence>
    size_t write_some(const ConstBufferSequence& buffers, boost::system::error_code& ec) {
        return socket_.write_some(buffers, ec);
    }

    // Helper to get the last timestamp
    uint64_t get_last_kernel_timestamp() const { return last_kernel_timestamp_; }
    
    // Reset timestamp
    void reset_timestamp() { last_kernel_timestamp_ = 0; }

    // Expose next_layer for consistency
    boost::asio::ip::tcp::socket& next_layer() { return socket_; }
    const boost::asio::ip::tcp::socket& next_layer() const { return socket_; }

private:
    boost::asio::ip::tcp::socket socket_;
    uint64_t last_kernel_timestamp_ = 0;
};
