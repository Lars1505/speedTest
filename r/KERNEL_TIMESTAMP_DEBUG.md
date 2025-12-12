# Kernel Timestamp Debugging Guide

## Problem
Kernel timestamps (`kernel_recv_ns`) are always 0 in the CSV output, meaning we're not capturing when packets arrive at the kernel.

## Root Cause
The current implementation uses `ioctl(SIOCGSTAMPNS)` which:
1. **Doesn't work with SSL/TLS streams**: The underlying socket descriptor might not be directly accessible
2. **Requires specific socket state**: The timestamp is only available immediately after data is received
3. **May not be supported**: Some systems/kernels don't support this ioctl

## Solution: Use `recvmsg` with Control Messages

The proper way to get kernel timestamps with `SO_TIMESTAMPNS` is to use `recvmsg()` which puts the timestamp in control messages (`msghdr`). However, this requires:

1. **Reading data with `recvmsg` directly** instead of Boost.Asio's high-level APIs
2. **Parsing control messages** to extract the timestamp
3. **Handling SSL/TLS manually** or finding a way to get the raw socket

## Current Status

The code now tries two methods:
1. **ioctl(SIOCGSTAMPNS)**: Fails with "No such file or directory" - not compatible with SSL streams
2. **recvmsg with MSG_PEEK**: Attempts to peek at socket but may not work if Boost.Asio already consumed data

## Next Steps

### Option 1: Refactor to use `recvmsg` directly (Recommended)
- Replace `boost::asio::read_until` with manual `recvmsg` calls
- Parse control messages to extract `SO_TIMESTAMPNS` timestamp
- More complex but most reliable

### Option 2: Use Boost.Asio's lower-level APIs
- Use `boost::asio::basic_raw_socket` if available
- Or access the underlying socket more directly

### Option 3: Accept limitation
- Kernel timestamps may not be feasible with SSL/TLS over Boost.Asio
- Focus on user-space latency measurements which are working

## Testing

Run with debug output:
```bash
docker run --rm --network host --cap-add=NET_ADMIN \
  -v /path/to/key.pem:/key.pem:ro \
  order-engine bash -c "cd build && ./order_engine \
    --host api.elections.kalshi.com \
    --port 443 \
    --target /trade-api/v2/portfolio/orders \
    --model sync --threads 1 --duration 5 \
    --key-id YOUR_KEY --key-file /key.pem 2>&1 | grep -i timestamp"
```

## Expected Behavior

If working correctly:
- `kernel_recv_ns` should be non-zero in CSV
- `kernel_rx_us` should show time from kernel receive to user-space processing
- Should be typically < 100 microseconds

