import subprocess
import re
import pandas as pd
import matplotlib.pyplot as plt
import os
import sys

# Paths
BINARY = "./build/order_engine"
HOST = "api.sandbox.kalshi.com" # Or whatever user wants
KEY_ID = os.environ.get("KALSHI_KEY_ID", "")
KEY_FILE = os.environ.get("KALSHI_KEY_FILE", "")

if not KEY_ID or not KEY_FILE:
    print("Please set KALSHI_KEY_ID and KALSHI_KEY_FILE env vars")
    # sys.exit(1) # Allow running without for compile check

def run_benchmark(model, threads, concurrency, duration=5):
    cmd = [
        BINARY,
        "--host", HOST,
        "--model", model,
        "--threads", str(threads),
        "--concurrency", str(concurrency),
        "--duration", str(duration),
        "--key-id", KEY_ID,
        "--key-file", KEY_FILE
    ]
    
    print(f"Running: {' '.join(cmd)}")
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, check=True)
        output = result.stdout
        
        # Parse N from "User-Space RTT: ..., N=1234"
        match = re.search(r"User-Space RTT:.*N=(\d+)", output)
        if match:
            n = int(match.group(1))
            throughput = n / duration
            
            # Parse p50, p99
            p50_match = re.search(r"p50=([\d\.]+)us", output)
            p99_match = re.search(r"p99=([\d\.]+)us", output)
            p50 = float(p50_match.group(1)) if p50_match else 0
            p99 = float(p99_match.group(1)) if p99_match else 0
            
            return throughput, p50, p99
        else:
            print("Could not parse output")
            print(output)
            return 0, 0, 0
    except subprocess.CalledProcessError as e:
        print(f"Error running benchmark: {e}")
        print(e.stderr)
        return 0, 0, 0

def main():
    results = []
    
    # Sync Scalability (Threads)
    print("--- Testing Sync Model ---")
    for t in [1, 2, 4, 8, 16]:
        tp, p50, p99 = run_benchmark("sync", t, 1)
        results.append({
            "Model": "Sync",
            "Threads": t,
            "Concurrency": t, # Effective concurrency
            "Throughput": tp,
            "Latency_p50": p50,
            "Latency_p99": p99
        })

    # Async Scalability (Concurrency)
    print("--- Testing Async Model ---")
    # Fixed 1 thread, varying concurrency
    for c in [1, 10, 50, 100, 200]:
        tp, p50, p99 = run_benchmark("async", 1, c)
        results.append({
            "Model": "Async",
            "Threads": 1,
            "Concurrency": c,
            "Throughput": tp,
            "Latency_p50": p50,
            "Latency_p99": p99
        })

    df = pd.DataFrame(results)
    df.to_csv("scalability_results.csv", index=False)
    print("Saved scalability_results.csv")
    
    # Plotting
    plt.figure(figsize=(10, 6))
    
    sync_data = df[df['Model'] == 'Sync']
    async_data = df[df['Model'] == 'Async']
    
    plt.plot(sync_data['Concurrency'], sync_data['Throughput'], marker='o', label='Sync (Thread per Client)')
    plt.plot(async_data['Concurrency'], async_data['Throughput'], marker='x', label='Async (1 Thread, N Clients)')
    
    plt.title('Throughput Scalability')
    plt.xlabel('Concurrency (Active Requests)')
    plt.ylabel('Throughput (req/sec)')
    plt.legend()
    plt.grid(True)
    plt.savefig('scalability_throughput.png')
    print("Saved scalability_throughput.png")

if __name__ == "__main__":
    main()

