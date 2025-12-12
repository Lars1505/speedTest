# Async vs Sync Mode: Differences and Debugging Guide

## Key Differences

### **Sync Mode (Synchronous/Blocking)**
- **How it works**: Each thread blocks (waits) for each HTTP request to complete before starting the next one
- **Thread model**: One thread = one request at a time
- **Use case**: Simple, predictable, easier to debug
- **Performance**: Lower throughput, but more consistent latency per thread

**Flow:**
```
Thread 1: [Request 1] → wait → [Response 1] → [Request 2] → wait → [Response 2] → ...
Thread 2: [Request 1] → wait → [Response 1] → [Request 2] → wait → [Response 2] → ...
```

### **Async Mode (Asynchronous/Non-blocking)**
- **How it works**: Uses coroutines that yield control while waiting for I/O, allowing multiple requests to be in-flight simultaneously
- **Thread model**: Multiple coroutines share IO threads, many requests can be pending at once
- **Use case**: High throughput, better resource utilization
- **Performance**: Higher throughput, but can have more variable latency

**Flow:**
```
IO Thread: [Coroutine 1: Request 1] → yield → [Coroutine 2: Request 1] → yield → 
           [Coroutine 1: Response 1 arrives] → resume → [Coroutine 1: Request 2] → ...
```

## What Was Broken and How It Was Fixed

### **Problem 1: Silent Exception Swallowing**
**Issue**: Exceptions in async requests were caught but not logged, making debugging impossible.

**Fix**: Added error logging:
```cpp
} catch (const std::exception& e) {
    fmt::print(stderr, "Async request failed: {}\n", e.what());
    disconnect();
}
```

### **Problem 2: Missing Null Check for Authentication**
**Issue**: If `auth_` was null, the code would crash when trying to sign requests.

**Fix**: Added null check:
```cpp
if (!auth_) {
    throw std::runtime_error("Authentication not provided");
}
```

### **Problem 3: Race Condition with Sample Collection**
**Issue**: Samples were only merged after the while loop completed, but if `ioc.stop()` was called, coroutines might be interrupted before merging.

**Fix**: 
1. Added validation to only collect valid samples (with `user_end > user_start`)
2. Added a small delay before stopping IO context to let coroutines finish
3. Added debugging output to track request counts

### **Problem 4: No Error Visibility**
**Issue**: Warmup failures were silently ignored.

**Fix**: Added error logging for warmup failures:
```cpp
} catch (const std::exception& e) {
    fmt::print(stderr, "Warmup failed for client {}: {}\n", i, e.what());
}
```

## Performance Comparison

Based on our benchmarks:

**Sync Mode (4 threads, 30s):**
- p50 latency: 211.28 ms
- p99 latency: 334.69 ms  
- Total requests: 497
- Throughput: ~16.6 req/s

**Async Mode (1 IO thread, 5 concurrent clients, 10s):**
- p50 latency: 220.52 ms
- p99 latency: 368.76 ms
- Total requests: 147
- Throughput: ~14.7 req/s

## When to Use Each Mode

### Use **Sync Mode** when:
- You need predictable, consistent latency
- Debugging is easier (linear execution)
- You have many CPU cores available
- Simplicity is more important than maximum throughput

### Use **Async Mode** when:
- You need maximum throughput
- You want to minimize thread overhead
- You have limited CPU cores but want high concurrency
- You're I/O bound (waiting on network responses)

## Debugging Tips

### If async mode shows "No samples collected":

1. **Check authentication**: Ensure `--key-id` and `--key-file` are provided
2. **Check error messages**: Look for stderr output about connection failures
3. **Reduce concurrency**: Try `--concurrency 1` first to isolate issues
4. **Check network**: Verify the host is reachable
5. **Enable verbose logging**: The code now prints errors to stderr

### Common Issues:

- **"Authentication not provided"**: Missing `--key-id` or `--key-file`
- **"Connect failed"**: Network issue or wrong host/port
- **"Async request failed"**: Check the specific error message
- **No samples but no errors**: Requests might be completing but returning invalid stats (check `user_end > user_start`)

## Code Changes Made

1. **AsyncClient.cpp**: Added error logging and auth null check
2. **BenchmarkHarness.cpp**: 
   - Added sample validation
   - Added error logging for warmup
   - Added delay before stopping IO context
   - Added request count tracking

## Testing Commands

**Sync Mode:**
```bash
docker run --rm --network host --cap-add=NET_ADMIN \
  -v /path/to/key.pem:/key.pem:ro \
  order-engine bash -c "cd build && ./order_engine \
    --host api.elections.kalshi.com \
    --port 443 \
    --target /trade-api/v2/portfolio/orders \
    --model sync \
    --threads 4 \
    --duration 30 \
    --key-id YOUR_KEY_ID \
    --key-file /key.pem"
```

**Async Mode:**
```bash
docker run --rm --network host --cap-add=NET_ADMIN \
  -v /path/to/key.pem:/key.pem:ro \
  order-engine bash -c "cd build && ./order_engine \
    --host api.elections.kalshi.com \
    --port 443 \
    --target /trade-api/v2/portfolio/orders \
    --model async \
    --threads 1 \
    --concurrency 10 \
    --duration 30 \
    --key-id YOUR_KEY_ID \
    --key-file /key.pem"
```

