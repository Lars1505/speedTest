#pragma once

#include <cstdint>
#include <ctime>
#include <sys/socket.h>

namespace instr {

/**
 * Represents a timestamp in nanoseconds since epoch.
 */
struct Timestamp {
    uint64_t nanos;
};

/**
 * Get current user-space time (CLOCK_REALTIME).
 */
Timestamp now();

/**
 * Extract kernel timestamp from msghdr (SO_TIMESTAMPNS or SO_TIMESTAMPING).
 * This usually represents the time the packet entered the kernel networking stack.
 * Returns 0 if not found.
 */
Timestamp extract_kernel_timestamp(struct msghdr* msg);

/**
 * Extract hardware NIC timestamp from msghdr (SO_TIMESTAMPING).
 * This represents the time the packet was received by the NIC.
 * Returns 0 if not found.
 */
Timestamp extract_nic_timestamp(struct msghdr* msg);

} // namespace instr

