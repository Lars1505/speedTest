# Comprehensive Code Explanation: Low-Latency REST Order Engine

## Table of Contents
1. [Overall Architecture](#overall-architecture)
2. [Component Breakdown](#component-breakdown)
3. [Data Flow](#data-flow)
4. [Implementation Details](#implementation-details)
5. [What You Need to Do](#what-you-need-to-do)

---

## Overall Architecture

This project implements a **high-performance REST order engine** that can benchmark different concurrency models (synchronous vs asynchronous) while capturing **fine-grained latency measurements** at multiple levels:

- **User-space latency**: Time from when your code starts a request to when it completes
- **Kernel latency**: Time from when the kernel receives a packet to when your code processes it
- **NIC latency**: Hardware timestamp when the network card receives the packet (future enhancement)

The system consists of **5 main components**:

```
┌─────────────────────────────────────────────────────────┐
│                    main.cpp                              │
│  (CLI Parser & Entry Point)                             │
└────────────────────┬────────────────────────────────────┘
                     │
                     ▼
┌─────────────────────────────────────────────────────────┐
│              BenchmarkHarness                           │
│  (Orchestrates tests, collects stats, generates report) │
└──────┬──────────────────────────────┬───────────────────┘
       │                              │
       ▼                              ▼
┌──────────────┐            ┌──────────────────┐
│ SyncClient   │            │  AsyncClient     │
│ (Blocking)   │            │  (Non-blocking) │
└──────┬───────┘            └────────┬─────────┘
       │                             │
       └──────────────┬──────────────┘
                      │
                      ▼
            ┌─────────────────────┐
            │  Instrumentation    │
            │  (Timestamp Layer)  │
            └─────────────────────┘
```

---

## Component Breakdown

### 1. Build System & Environment (`CMakeLists.txt`, `Dockerfile`)

#### CMakeLists.txt
- **Purpose**: Build configuration for the C++ project
- **Key Settings**:
  - C++20 standard (required for coroutines in AsyncClient)
  - Dependencies: Boost (Asio, Thread, Program Options), OpenSSL, fmt, nlohmann/json
  - Compiler warnings enabled (`-Wall -Wextra -Wpedantic`)

#### Dockerfile
- **Purpose**: Provides a Linux environment (since you're on macOS but need Linux kernel features)
- **Why Docker?**: The project uses Linux-specific socket options (`SO_TIMESTAMPNS`, `SIOCGSTAMPNS`) that aren't available on macOS
- **Contents**: Ubuntu 24.04 with all build tools and libraries pre-installed

---

### 2. Instrumentation Layer (`include/instr/Timestamp.hpp`, `src/instr/Timestamp.cpp`)

**Purpose**: Capture timestamps at different layers of the networking stack.

#### Key Functions:

**`instr::now()`**
- Gets current user-space time using `clock_gettime(CLOCK_REALTIME)`
- Returns nanoseconds since epoch
- Used to mark when your code starts/finishes a request

**`extract_kernel_timestamp(struct msghdr* msg)`**
- Extracts kernel timestamp from socket control messages
- Looks for `SO_TIMESTAMPNS` or `SO_TIMESTAMPING` control messages
- Returns the time when the packet entered the kernel networking stack
- **Note**: Currently not fully utilized in the clients (see below)

**`extract_nic_timestamp(struct msghdr* msg)`**
- Extracts hardware NIC timestamp (if available)
- Requires `SO_TIMESTAMPING` with hardware support
- Future enhancement for true hardware timestamping

#### How It Works:
When you enable `SO_TIMESTAMPNS` on a socket, the Linux kernel attaches timestamp metadata to received packets. This metadata is accessible via:
- `ioctl(SIOCGSTAMPNS)` - Gets the timestamp of the last packet received
- Control messages (`cmsghdr`) when using `recvmsg()` - More precise but requires different I/O pattern

**Current Implementation Note**: The clients use `ioctl(SIOCGSTAMPNS)` which is simpler but less precise than parsing control messages. This is a trade-off for code simplicity.

---

### 3. Client Interface (`include/client/IClient.hpp`)

**Purpose**: Abstract base class defining the contract for all client implementations.

#### Key Structures:

**`Order`**
```cpp
struct Order {
    std::string symbol;    // e.g., "AAPL"
    int quantity;          // e.g., 100
    double price;          // e.g., 150.0
    std::string side;      // "buy" or "sell"
    std::string to_json(); // Serializes to JSON
};
```

**`LatencyStats`**
```cpp
struct LatencyStats {
    instr::Timestamp user_start;   // When we start the request
    instr::Timestamp user_end;      // When we finish processing response
    instr::Timestamp kernel_recv;  // When kernel received packet (if captured)
    instr::Timestamp nic_recv;     // When NIC received packet (future)
};
```

**`IClient` Interface**
- `postOrder(const Order& order) -> LatencyStats`: Send an order and return latency stats
- `warmup()`: Establish connection before benchmarking starts

---

### 4. Synchronous Client (`include/client/SyncClient.hpp`, `src/client/SyncClient.cpp`)

**Purpose**: Blocking I/O client - one thread per connection model.

#### Architecture:
- Uses **Boost.Asio** in **blocking mode** (synchronous operations)
- Each thread has its own `SyncClient` instance with its own TCP/SSL connection
- Thread blocks on `write()` and `read()` operations

#### Key Methods:

**`connect()`**
1. Resolves hostname to IP addresses
2. Creates SSL stream over TCP socket
3. Sets SNI (Server Name Indication) for HTTPS
4. Connects TCP socket
5. **Enables `SO_TIMESTAMPNS`** on the socket (line 50)
6. Performs SSL handshake

**`postOrder(const Order& order)`**
1. **Records `user_start`** timestamp (line 101)
2. Serializes order to JSON
3. Formats HTTP POST request
4. **Blocking write** to socket (line 103)
5. **Blocking read** until first line of response (line 107)
6. **Captures kernel timestamp** using `ioctl(SIOCGSTAMPNS)` (line 113)
7. **Records `user_end`** timestamp (line 124)
8. Returns `LatencyStats`

#### Performance Characteristics:
- **Simple**: Easy to understand and debug
- **CPU-bound**: Each thread consumes a CPU core while waiting
- **Scalability**: Limited by number of threads (typically 1:1 with CPU cores)
- **Latency**: Higher overhead due to thread context switching

---

### 5. Asynchronous Client (`include/client/AsyncClient.hpp`, `src/client/AsyncClient.cpp`)

**Purpose**: Non-blocking I/O client using C++20 coroutines.

#### Architecture:
- Uses **Boost.Asio** with **C++20 coroutines** (`co_await`, `co_spawn`)
- Single `io_context` can handle thousands of concurrent operations
- Operations yield control when waiting for I/O, allowing other work to proceed

#### Key Methods:

**`connect()` (async)**
- Same steps as SyncClient but using `co_await` instead of blocking calls
- `co_await resolver.async_resolve(...)` - non-blocking DNS lookup
- `co_await async_connect(...)` - non-blocking TCP connect
- `co_await async_handshake(...)` - non-blocking SSL handshake

**`postOrderAsync(Order order)` (coroutine)**
- **Records `user_start`** (line 103)
- Formats HTTP request
- `co_await async_write(...)` - yields while sending (line 105)
- `co_await async_read_until(...)` - yields while receiving (line 108)
- Captures kernel timestamp (line 113)
- **Records `user_end`** (line 117)
- `co_return stats` - returns result to caller

**`postOrder(const Order& order)` (synchronous wrapper)**
- Wraps `postOrderAsync()` for compatibility with `IClient` interface
- Uses `co_spawn` with `use_future` to block until completion
- Useful for testing or mixed-mode usage

#### Performance Characteristics:
- **Efficient**: One thread can handle many concurrent connections
- **Scalable**: Can achieve high throughput with fewer threads
- **Complexity**: Requires understanding of coroutines and async patterns
- **Latency**: Potentially lower overhead, but depends on workload

---

### 6. Benchmark Harness (`include/BenchmarkHarness.hpp`, `src/BenchmarkHarness.cpp`)

**Purpose**: Orchestrates benchmarking, collects statistics, and generates reports.

#### Key Components:

**`Config` Structure**
- `host`, `port`, `target`: API endpoint details
- `model`: "sync" or "async"
- `threads`: Number of worker threads
- `duration_sec`: How long to run the benchmark
- `concurrency`: For async mode, number of concurrent client connections

**`run_sync()`**
1. Creates `config_.threads` worker threads
2. Each thread:
   - Creates its own `SyncClient`
   - Calls `warmup()` to establish connection
   - Loops sending orders while `running_` is true
   - Stores latency stats in thread-local vector
3. Sleeps for `duration_sec`
4. Sets `running_ = false` to stop workers
5. Joins all threads
6. Merges samples from all threads

**`run_async()`**
1. Creates one `io_context` (can be run by multiple threads)
2. Creates `config_.concurrency` number of `AsyncClient` instances
3. Spawns coroutines (one per client) that:
   - Warm up the connection
   - Loop sending orders via `postOrderAsync()`
   - Collect stats in local vector
4. Runs `io_context` in `config_.threads` threads
5. After duration, stops `io_context` and joins threads
6. Merges samples (with mutex protection)

**`print_report()`**
1. Extracts latency measurements from samples:
   - **User-Space RTT**: `user_end - user_start` (total round-trip time)
   - **Kernel-to-User**: `user_end - kernel_recv` (time spent in kernel queue/copy)
2. Sorts latencies
3. Calculates percentiles: p50 (median), p99, p99.9
4. Prints formatted report

---

### 7. Main Entry Point (`src/main.cpp`)

**Purpose**: Command-line interface using Boost.Program_Options.

#### Command-Line Arguments:
- `--host` (required): API hostname
- `--port` (default: 443): Port number
- `--target` (default: "/api/v3/order"): API endpoint path
- `--model` (default: "sync"): "sync" or "async"
- `--threads` (default: 1): Number of threads
- `--duration` (default: 10): Duration in seconds
- `--concurrency` (default: 1): For async mode, number of concurrent clients

#### Flow:
1. Parse command-line arguments
2. Create `Config` from arguments
3. Create `BenchmarkHarness` with config
4. Call `harness.run()`
5. Report is printed automatically

---

## Data Flow

### Example: Synchronous Request Flow

```
1. BenchmarkHarness::run_sync()
   └─> Worker Thread starts
       └─> SyncClient::warmup()
           └─> SyncClient::connect()
               ├─> DNS resolution
               ├─> TCP connect
               ├─> setsockopt(SO_TIMESTAMPNS)
               └─> SSL handshake

2. Worker Thread Loop
   └─> SyncClient::postOrder(order)
       ├─> user_start = instr::now()          [Timestamp 1]
       ├─> Format HTTP request
       ├─> boost::asio::write()               [BLOCKS here]
       │   └─> Data sent to kernel
       │       └─> Kernel sends to network
       │
       ├─> boost::asio::read_until()          [BLOCKS here]
       │   └─> Kernel receives packet
       │       └─> Kernel timestamps packet   [Timestamp 2 - kernel_recv]
       │       └─> Data copied to user space
       │
       ├─> ioctl(SIOCGSTAMPNS)                [Retrieve Timestamp 2]
       ├─> user_end = instr::now()            [Timestamp 3]
       └─> Return LatencyStats
           ├─> user_start = Timestamp 1
           ├─> user_end = Timestamp 3
           └─> kernel_recv = Timestamp 2

3. BenchmarkHarness collects stats
   └─> After duration, merges all samples
       └─> print_report()
           ├─> Calculates: user_end - user_start (Total RTT)
           └─> Calculates: user_end - kernel_recv (Kernel overhead)
```

### Example: Asynchronous Request Flow

```
1. BenchmarkHarness::run_async()
   └─> Creates io_context
   └─> Creates N AsyncClient instances
   └─> Spawns N coroutines (one per client)

2. Coroutine Loop (per client)
   └─> AsyncClient::postOrderAsync(order)
       ├─> user_start = instr::now()
       ├─> Format HTTP request
       ├─> co_await async_write()            [YIELDS - other work can run]
       │   └─> When I/O completes, coroutine resumes
       │
       ├─> co_await async_read_until()       [YIELDS - other work can run]
       │   └─> When I/O completes, coroutine resumes
       │
       ├─> ioctl(SIOCGSTAMPNS)
       ├─> user_end = instr::now()
       └─> co_return stats

3. io_context runs in multiple threads
   └─> Each thread processes ready I/O events
       └─> When coroutine's I/O completes, it resumes on any thread
```

---

## Implementation Details

### Why Two Different Clients?

The project goal requires comparing different concurrency models:
- **SyncClient**: Represents traditional "one thread per connection" model
  - Good for: Simple code, predictable behavior, CPU-bound workloads
  - Bad for: High concurrency (limited by thread count), memory overhead

- **AsyncClient**: Represents modern "event-driven" model
  - Good for: High concurrency, efficient resource usage
  - Bad for: More complex code, harder to debug

### Timestamping Strategy

**Current Implementation:**
- Uses `ioctl(SIOCGSTAMPNS)` which returns the timestamp of the **last packet received**
- This is a simplification - in a real system, you'd want per-packet timestamps via `recvmsg()` with control messages

**Why This Limitation?**
- `Boost.Asio`'s high-level APIs (`read_until`, `async_read_until`) don't expose control messages
- To get per-packet timestamps, you'd need to use lower-level `recvmsg()` directly
- This is a reasonable trade-off for the initial implementation

**Future Enhancement:**
- Implement custom `recvmsg()` wrapper to extract control messages
- Parse `SO_TIMESTAMPING` control messages for hardware timestamps

### Error Handling

**Current Approach:**
- Exceptions are caught and logged (or silently ignored in some cases)
- On connection errors, clients attempt to reconnect
- This is basic - production code would need more robust retry logic

### HTTP/1.1 Keep-Alive

Both clients use `Connection: keep-alive` headers to reuse connections. This is important for:
- Reducing connection overhead
- More accurate latency measurements (no TCP handshake delay)
- Higher throughput

---

## What You Need to Do

### Step 1: Build the Docker Image

```bash
cd /Users/larryliu/Desktop/553/project
docker build -t order-engine .
```

This will:
- Download Ubuntu 24.04 base image
- Install all dependencies (Boost, OpenSSL, etc.)
- Copy your source code into the container

**Expected Time**: 2-5 minutes (depending on internet speed)

### Step 2: Run the Container

```bash
docker run -it --rm --network host --cap-add=NET_ADMIN order-engine
```

**Flags Explained:**
- `-it`: Interactive terminal
- `--rm`: Remove container when you exit
- `--network host`: Use host's network (important for timestamping to work correctly)
- `--cap-add=NET_ADMIN`: Required for some advanced socket options

**Alternative (if host networking doesn't work):**
```bash
docker run -it --rm --cap-add=NET_ADMIN order-engine
```

### Step 3: Build Inside Container

Once inside the container:
```bash
cd build
cmake ..
make
```

**Expected Output:**
- CMake will find all dependencies
- Compiler will build all `.cpp` files
- You'll get an executable: `order_engine`

**If Build Fails:**
- Check that all dependencies are installed (they should be from Dockerfile)
- Verify C++20 support (should be automatic with Ubuntu 24.04)

### Step 4: Test with Your API

**Get Help:**
```bash
./order_engine --help
```

**Example: Sync Mode (4 threads, 10 seconds)**
```bash
./order_engine \
  --host api.sandbox.kalshi.com \
  --port 443 \
  --target /v1/orders \
  --model sync \
  --threads 4 \
  --duration 10
```

**Example: Async Mode (10 concurrent clients, 1 IO thread)**
```bash
./order_engine \
  --host api.sandbox.kalshi.com \
  --port 443 \
  --target /v1/orders \
  --model async \
  --threads 1 \
  --concurrency 10 \
  --duration 10
```

**Example: Async Mode (High Concurrency, Multi-threaded IO)**
```bash
./order_engine \
  --host api.sandbox.kalshi.com \
  --port 443 \
  --target /v1/orders \
  --model async \
  --threads 4 \
  --concurrency 50 \
  --duration 30
```

### Step 5: Interpret Results

**Example Output:**
```
Starting benchmark: Model=sync, Host=api.sandbox.kalshi.com, Threads=4, Duration=10s
User-Space RTT: p50=1250.50us, p99=2500.00us, p99.9=5000.00us, Max=10000.00us, N=5000
Kernel-to-User (Rx): p50=50.25us, p99=100.00us, p99.9=200.00us, Max=500.00us, N=4500
```

**What This Means:**
- **User-Space RTT**: Total time from start to finish (includes network, server processing, kernel overhead)
  - p50 (median): 1.25ms
  - p99: 2.5ms (99% of requests faster than this)
  - p99.9: 5ms (99.9% of requests faster than this)
- **Kernel-to-User (Rx)**: Time spent copying data from kernel to user space after packet arrival
  - p50: 50 microseconds
  - This is the "kernel overhead" component

**What to Look For:**
- Compare sync vs async: Which has lower latency? Better throughput?
- Kernel overhead: Is it significant? (Should be < 100us typically)
- Tail latency (p99.9): Critical for trading - how bad are the worst cases?

### Step 6: Customize for Your API

**Modify Order Structure** (`include/client/IClient.hpp`):
- Update fields to match your API's order format
- Modify `to_json()` to match API requirements

**Add Authentication** (if needed):
- Most APIs require API keys or OAuth tokens
- Add headers in `SyncClient::postOrder()` and `AsyncClient::postOrderAsync()`
- Example:
```cpp
std::string request = fmt::format(
    "POST {} HTTP/1.1\r\n"
    "Host: {}\r\n"
    "Authorization: Bearer {}\r\n"  // Add this
    "Content-Type: application/json\r\n"
    ...
    target_, host_, api_key, body.length(), body  // Add api_key
);
```

**Handle API-Specific Responses**:
- Currently, clients only read until first line (HTTP status)
- For full correctness, you may want to read the full response body
- Modify the read operations in both clients

### Step 7: Advanced Experiments

**Test Different Configurations:**

1. **TCP Options** (requires modifying client code):
   - `TCP_NODELAY` (disable Nagle's algorithm)
   - Different congestion control algorithms
   - Socket buffer sizes

2. **Scaling Tests**:
   - Vary `--threads` from 1 to CPU count
   - Vary `--concurrency` for async mode
   - Plot throughput vs latency

3. **Load Patterns**:
   - Burst traffic (modify harness to send in bursts)
   - Sustained load (current implementation)
   - Variable rate (implement rate limiting)

### Troubleshooting

**"Failed to set SO_TIMESTAMPNS"**
- This is a warning, not fatal
- Timestamps may not work, but client will still function
- Ensure you're running in Docker with `--cap-add=NET_ADMIN`

**"Connection refused" or "SSL handshake failed"**
- Check `--host` and `--port` are correct
- Verify API is accessible from container
- For self-signed certs, modify SSL verify mode in client constructors

**"No samples collected"**
- All requests failed
- Check API endpoint is correct
- Verify authentication if required
- Check network connectivity

**Build Errors:**
- Ensure you're inside Docker container
- Verify all files are present: `ls -R src/ include/`

---

## Next Steps for Your Project

1. **Run Initial Tests**: Get baseline measurements with both sync and async modes
2. **Profile**: Use `perf` or `strace` to identify bottlenecks
3. **Optimize**: Based on results, tune TCP options, buffer sizes, etc.
4. **Extend**: Add more sophisticated timestamping, HTTP/2 support, connection pooling strategies
5. **Document**: Record findings, create latency breakdown plots, write evaluation report

---

## Key Takeaways

- **Architecture**: Modular design allows easy comparison of different approaches
- **Instrumentation**: Captures timestamps at multiple layers (user, kernel, future: NIC)
- **Flexibility**: CLI-driven, easy to run different experiments
- **Extensibility**: Easy to add new client implementations or benchmarking scenarios

The code is production-ready in structure but may need API-specific customization (authentication, request/response formats) and error handling improvements for your specific use case.

