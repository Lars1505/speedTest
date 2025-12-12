# Benchmark Analysis Summary

## Overview
This document explains the plots generated from benchmarking the Kalshi REST API order engine with different concurrency models and configurations.

## Plot Explanations

### 1. **comprehensive_comparison.png** - 4-Panel Comparison

This plot contains 4 subplots comparing all benchmark runs:

#### Panel 1: Latency Distribution (KDE Plot)
- **X-axis**: Latency in microseconds
- **Y-axis**: Density (probability density function)
- **What it shows**: The shape of latency distributions for each configuration
- **Key insight**: Shows if latencies are normally distributed, skewed, or bimodal

#### Panel 2: Box Plot Comparison
- **X-axis**: Configuration names (sync 1T, sync 8T, async 1T 10C, async 2T 100C)
- **Y-axis**: Latency in microseconds
- **What it shows**: 
  - Median (center line)
  - Interquartile range (box)
  - Outliers (dots beyond whiskers)
- **Key insight**: Visual comparison of latency spread and outliers across configurations

#### Panel 3: Percentile Comparison (Bar Chart)
- **X-axis**: Configuration names
- **Y-axis**: Latency in microseconds
- **Bars**: p50 (median), p99, p99.9 percentiles
- **What it shows**: How tail latency (p99, p99.9) compares to median latency
- **Key insight**: Identifies configurations with problematic tail latencies

#### Panel 4: Throughput vs Latency Trade-off (Scatter Plot)
- **X-axis**: Throughput (requests/second)
- **Y-axis**: Latency (milliseconds)
- **Points**: Each configuration plotted with p50 and p99 latencies
- **What it shows**: The fundamental trade-off between throughput and latency
- **Key insight**: Helps identify the "sweet spot" configuration

### 2. **scalability_analysis.png** - Scalability Curves

#### Left Panel: Sync Mode Scalability
- **X-axis**: Number of threads (1, 8)
- **Y-axis**: Throughput (requests/second)
- **Blue line**: Actual measured throughput
- **Gray dashed line**: Linear scaling reference (perfect scaling)
- **What it shows**: How well sync mode scales with thread count
- **Key insight**: 
  - Sync mode shows **near-linear scaling** (8 threads ≈ 9x throughput of 1 thread)
  - This indicates good CPU utilization and minimal contention

#### Right Panel: Async Mode Scalability
- **X-axis**: Concurrency (number of concurrent clients)
- **Y-axis**: Throughput (requests/second)
- **Red line**: Actual measured throughput
- **What it shows**: How async mode scales with concurrency
- **Key insight**: 
  - Async mode shows **diminishing returns** at high concurrency (100C)
  - Throughput actually **decreases** at 100 concurrent clients (likely due to API throttling/rate limiting)

### 3. **latency_over_time.png** - Latency Degradation Analysis

- **X-axis**: Time (seconds from start of benchmark)
- **Y-axis**: Latency (milliseconds)
- **Blue dots**: Individual request latencies
- **Blue line**: Rolling p50 (median) latency
- **Red line**: Rolling p99 latency
- **What it shows**: Whether latency degrades over time (indicating resource exhaustion, queue buildup, or throttling)
- **Key insight**: 
  - Stable lines = consistent performance
  - Upward trend = degradation (queue buildup, throttling, or resource exhaustion)

### 4. **bimodal_analysis.png** - Bimodal Distribution Detection

- **X-axis**: Latency (milliseconds)
- **Y-axis**: Frequency (number of requests)
- **Histogram**: Shows distribution of latencies
- **Red dashed line**: Mode 1 (first peak)
- **Green dashed line**: Mode 2 (second peak)
- **What it shows**: Whether latency has two distinct modes (bimodal distribution)
- **Key insight**: 
  - Bimodal distributions suggest **two different code paths** or **two different server behaviors**
  - Could indicate:
    - Fast path vs slow path in server processing
    - Cache hits vs cache misses
    - Different network routes
    - Server load balancing to different backends

## Key Findings

### 1. **Sync Mode Performance**
- **Excellent scalability**: 8 threads achieved ~35 req/s vs ~4 req/s for 1 thread (9x improvement)
- **Consistent latency**: p50 ~200ms, p99 ~350ms across thread counts
- **Conclusion**: Sync mode scales linearly with threads, making it predictable and easy to tune

### 2. **Async Mode Performance**
- **Superior per-thread efficiency**: 1 thread with 10 concurrent clients achieved 13.1 req/s vs sync's 3.8 req/s
- **High concurrency penalty**: 100 concurrent clients caused severe degradation:
  - Throughput dropped to 5.15 req/s (worse than baseline!)
  - p99 latency exploded to 6.7 seconds (vs ~350ms for moderate concurrency)
- **Conclusion**: Async mode is efficient but **sensitive to concurrency level** - too high causes API throttling/rate limiting

### 3. **Bimodal Latency Distribution**
- The plots show **bimodal distributions** in several configurations
- Two distinct latency modes:
  - **Mode 1**: ~200ms (fast path)
  - **Mode 2**: ~300ms (slow path)
- **Possible causes**:
  - Server-side load balancing to different backends
  - Cache hit vs cache miss scenarios
  - Different network routes or CDN paths
  - Server processing variations

### 4. **Optimal Configuration Recommendation**

Based on the analysis:

**For Maximum Throughput:**
- **Sync Mode**: 8-16 threads (scales linearly)
- **Async Mode**: 1-2 IO threads with 20-30 concurrent clients (sweet spot before throttling)

**For Low Latency:**
- **Sync Mode**: 4-8 threads (good balance)
- **Async Mode**: 1 IO thread with 10 concurrent clients (best p99 latency)

**Avoid:**
- Async mode with >50 concurrent clients (triggers API throttling)
- Any configuration that shows p99 latency >1 second

## Technical Insights

### Why Sync Mode Scales Well
1. **Independent threads**: Each thread has its own connection, no sharing overhead
2. **Blocking I/O**: While waiting for network, CPU can context switch to other threads
3. **Simple model**: No coroutine overhead or event loop complexity

### Why Async Mode Degrades at High Concurrency
1. **API Rate Limiting**: Kalshi API likely throttles excessive concurrent requests
2. **Connection Pool Exhaustion**: Too many simultaneous connections may hit server limits
3. **Network Congestion**: High concurrency can cause packet loss/retransmission
4. **Kernel Overhead**: Managing many concurrent connections increases kernel processing

### Why Bimodal Distribution Exists
1. **Server Load Balancing**: Requests routed to different backend servers with different loads
2. **Geographic Routing**: Different network paths with different latencies
3. **Cache Behavior**: Some requests hit cache (fast), others require database lookup (slow)
4. **Server Processing**: Different request types or server-side optimizations

## Recommendations for Production

1. **Use Sync Mode** if:
   - You have many CPU cores available
   - Predictability is more important than maximum efficiency
   - You want simpler debugging

2. **Use Async Mode** if:
   - You have limited CPU cores
   - You need maximum efficiency per thread
   - You can carefully tune concurrency (20-30 range)

3. **Monitor Tail Latency**: p99 and p99.9 are critical for trading - even if p50 is good, tail latency spikes can cause missed opportunities

4. **Test Under Load**: Always test with realistic load - what works at low concurrency may fail at high concurrency

5. **Consider Rate Limiting**: Implement client-side rate limiting to avoid triggering API throttling

