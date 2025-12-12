import pandas as pd
import matplotlib.pyplot as plt
import seaborn as sns
import glob
import os
import numpy as np

# Set style
sns.set_style("whitegrid")
plt.rcParams['figure.figsize'] = (16, 10)
plt.rcParams['font.size'] = 12

RESULTS_DIR = "../newResults"
OUTPUT_DIR = "../newResults/plots"

if not os.path.exists(OUTPUT_DIR):
    os.makedirs(OUTPUT_DIR)

def parse_filename(filename):
    name = os.path.basename(filename)
    parts = name.replace(".csv", "").split('_')
    # Expected: model_tX_cY_runZ_docker
    if len(parts) >= 3:
        model = parts[0]
        threads = parts[1].replace("t", "")
        concurrency = parts[2].replace("c", "")
        return model, threads, concurrency
    return "unknown", "0", "0"

def load_data():
    files = glob.glob(f"{RESULTS_DIR}/*_docker.csv")
    if not files:
        print("No Docker CSV files found.")
        return None

    all_data = []
    for f in files:
        try:
            df = pd.read_csv(f)
            model, threads, concurrency = parse_filename(f)
            
            # Create a readable label
            if model == "sync":
                label = f"Sync (T={threads})"
            else:
                label = f"Async (C={concurrency})"
            
            df['label'] = label
            df['model'] = model
            df['threads'] = int(threads)
            df['concurrency'] = int(concurrency)
            
            # Convert timestamps to relative seconds for timeline
            start_time = df['user_start_ns'].min()
            df['time_sec'] = (df['user_start_ns'] - start_time) / 1e9
            
            # Convert latency to ms for easier reading
            df['latency_ms'] = df['user_rtt_us'] / 1000.0
            
            all_data.append(df)
        except Exception as e:
            print(f"Skipping {f}: {e}")
            
    return pd.concat(all_data) if all_data else None

def plot_throughput(df):
    # Calculate throughput for each group
    # Throughput = Count / (Max Time - Min Time)
    stats = []
    for label, group in df.groupby('label'):
        duration = group['time_sec'].max() - group['time_sec'].min()
        if duration < 1: duration = 1 # Avoid div by zero for short runs
        throughput = len(group) / duration
        stats.append({'Configuration': label, 'Throughput (req/s)': throughput})
    
    stats_df = pd.DataFrame(stats).sort_values('Throughput (req/s)', ascending=False)
    
    plt.figure(figsize=(10, 6))
    sns.barplot(data=stats_df, x='Configuration', y='Throughput (req/s)', palette='viridis')
    plt.title('Throughput Comparison (Docker)', fontsize=16)
    plt.ylabel('Requests per Second')
    plt.xticks(rotation=45)
    plt.tight_layout()
    plt.savefig(f"{OUTPUT_DIR}/throughput_comparison.png")
    print(f"Saved throughput_comparison.png")

def plot_latency_distribution(df):
    plt.figure(figsize=(12, 6))
    sns.violinplot(data=df, x='label', y='latency_ms', palette='viridis', cut=0)
    plt.title('End-to-End Latency Distribution', fontsize=16)
    plt.ylabel('Latency (ms)')
    plt.xlabel('Configuration')
    plt.xticks(rotation=45)
    plt.tight_layout()
    plt.savefig(f"{OUTPUT_DIR}/latency_distribution.png")
    print(f"Saved latency_distribution.png")

def plot_latency_timeline(df):
    plt.figure(figsize=(14, 7))
    sns.scatterplot(data=df, x='time_sec', y='latency_ms', hue='label', alpha=0.6, s=30)
    plt.title('Latency over Time', fontsize=16)
    plt.xlabel('Time (seconds)')
    plt.ylabel('Latency (ms)')
    plt.legend(title='Configuration', bbox_to_anchor=(1.05, 1), loc='upper left')
    plt.tight_layout()
    plt.savefig(f"{OUTPUT_DIR}/latency_timeline.png")
    print(f"Saved latency_timeline.png")

def plot_kernel_latency(df):
    # Filter for Sync model where we have kernel timestamps
    sync_df = df[df['model'] == 'sync'].copy()
    if sync_df.empty:
        return

    # Filter out 0 values (if any failed captures)
    sync_df = sync_df[sync_df['kernel_rx_us'] > 0]
    
    plt.figure(figsize=(12, 6))
    sns.histplot(data=sync_df, x='kernel_rx_us', hue='label', kde=True, element="step")
    plt.title('Kernel-to-User Latency Distribution (System Jitter)', fontsize=16)
    plt.xlabel('Latency (microseconds)')
    plt.ylabel('Count')
    plt.tight_layout()
    plt.savefig(f"{OUTPUT_DIR}/kernel_latency_distribution.png")
    print(f"Saved kernel_latency_distribution.png")

def main():
    df = load_data()
    if df is None:
        return

    plot_throughput(df)
    plot_latency_distribution(df)
    plot_latency_timeline(df)
    plot_kernel_latency(df)

if __name__ == "__main__":
    main()
