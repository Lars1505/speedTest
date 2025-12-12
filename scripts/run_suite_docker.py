import subprocess
import os
import time
import sys

# Configuration for Docker Environment
BINARY = "./build/order_engine" 
HOST = "api.elections.kalshi.com"
KEY_ID = "b9211c39-2e95-496c-9130-db07a2c1366b"
KEY_FILE = "/data/Polystream/execution/kalshi/cMM/prod_private_key.pem"
TICKER = "KXNFLGAME-25DEC14ARIHOU-HOU"
SIDE = "yes"
DURATION = 10
OUTPUT_DIR = "newResults"

def run_test(model, threads, concurrency, run_id):
    output_csv = f"{OUTPUT_DIR}/{model}_t{threads}_c{concurrency}_{run_id}_docker.csv"
    cmd = [
        BINARY,
        "--host", HOST,
        "--key-id", KEY_ID,
        "--key-file", KEY_FILE,
        "--ticker", TICKER,
        "--side", SIDE,
        "--csv-output", output_csv,
        "--duration", str(DURATION),
        "--model", model,
        "--threads", str(threads),
        "--concurrency", str(concurrency)
    ]
    
    print(f"Running: {' '.join(cmd)}")
    try:
        subprocess.run(cmd, check=True)
        # Wait a bit between runs to avoid rate limits
        time.sleep(2)
    except subprocess.CalledProcessError as e:
        print(f"Error running test: {e}")

def main():
    if not os.path.exists(OUTPUT_DIR):
        os.makedirs(OUTPUT_DIR)

    # Suite
    # Sync: 1, 4 threads
    print("--- Starting Sync Tests (Docker) ---")
    run_test("sync", 1, 1, "run1")
    run_test("sync", 4, 1, "run1")
    
    # Async: 1 thread, 10, 50 concurrency
    print("--- Starting Async Tests (Docker) ---")
    run_test("async", 1, 10, "run1")
    run_test("async", 1, 50, "run1")

if __name__ == "__main__":
    main()
