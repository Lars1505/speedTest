#include "instr/Timestamp.hpp"
#include <cstring>
#include <time.h>
#include <sys/types.h>
#include <sys/socket.h>

// Ensure SO_TIMESTAMPING definitions are available if not provided by sys/socket.h
#ifndef SO_TIMESTAMPING
#define SO_TIMESTAMPING 37
#define SCM_TIMESTAMPING SO_TIMESTAMPING
#endif

// SO_TIMESTAMPNS is usually 35 on Linux
#ifndef SO_TIMESTAMPNS
#define SO_TIMESTAMPNS 35
#endif

namespace instr {

Timestamp now() {
    struct timespec ts;
    // Use CLOCK_REALTIME for absolute time, or CLOCK_MONOTONIC for intervals.
    // Ideally we match what the kernel uses for timestamps.
    // SO_TIMESTAMPNS uses system time (CLOCK_REALTIME).
    clock_gettime(CLOCK_REALTIME, &ts);
    return Timestamp{static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + ts.tv_nsec};
}

Timestamp extract_kernel_timestamp(struct msghdr* msg) {
    struct cmsghdr* cmsg;
    for (cmsg = CMSG_FIRSTHDR(msg); cmsg != NULL; cmsg = CMSG_NXTHDR(msg, cmsg)) {
        // Legacy SO_TIMESTAMPNS
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMPNS) {
            struct timespec* ts = (struct timespec*)CMSG_DATA(cmsg);
            return Timestamp{static_cast<uint64_t>(ts->tv_sec) * 1000000000ULL + ts->tv_nsec};
        }
        
        // Modern SO_TIMESTAMPING (software timestamp is usually the first one)
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMPING) {
            struct timespec* ts = (struct timespec*)CMSG_DATA(cmsg);
            // ts[0] is software (kernel) timestamp
            if (ts[0].tv_sec != 0 || ts[0].tv_nsec != 0) {
                 return Timestamp{static_cast<uint64_t>(ts[0].tv_sec) * 1000000000ULL + ts[0].tv_nsec};
            }
        }
    }
    return Timestamp{0};
}

Timestamp extract_nic_timestamp(struct msghdr* msg) {
    struct cmsghdr* cmsg;
    for (cmsg = CMSG_FIRSTHDR(msg); cmsg != NULL; cmsg = CMSG_NXTHDR(msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SO_TIMESTAMPING) {
            struct timespec* ts = (struct timespec*)CMSG_DATA(cmsg);
            // ts[2] is usually the raw hardware timestamp
            if (ts[2].tv_sec != 0 || ts[2].tv_nsec != 0) {
                 return Timestamp{static_cast<uint64_t>(ts[2].tv_sec) * 1000000000ULL + ts[2].tv_nsec};
            }
        }
    }
    return Timestamp{0};
}

} // namespace instr

