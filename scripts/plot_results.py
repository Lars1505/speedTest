import pandas as pd
import matplotlib.pyplot as plt
import seaborn as sns
import sys
import os
import numpy as np
from pathlib import Path

# Set style
sns.set_style("whitegrid")
plt.rcParams['figure.figsize'] = (14, 8)

def parse_filename(filename):
    """Extract configuration from filename"""
    name = os.path.splitext(os.path.basename(filename))[0]
    parts = name.split('_')
    
    config = {
        'model': parts[0] if len(parts) > 0 else 'unknown',
        'threads': None,
        'concurrency': None,
        'name': name
    }
    
    for i, part in enumerate(parts):
        if part == 'thread' or part == 'threads':
            if i > 0:
                try:
                    config['threads'] = int(parts[i-1])
                except:
                    pass
        elif part == 'conn':
            if i > 0:
                try:
                    config['concurrency'] = int(parts[i-1])
                except:
                    pass
    
    return config

def calculate_throughput(df, duration=20):
    """Calculate requests per second"""
    return len(df) / duration

def plot_comparative_latency_distributions(files):
    """Compare latency distributions across all runs"""
    fig, axes = plt.subplots(2, 2, figsize=(16, 12))
    
    # Plot 1: KDE plots comparing all runs
    ax1 = axes[0, 0]
    for f in files:
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            label = f"{config['model']}"
            if config['threads']:
                label += f" {config['threads']}T"
            if config['concurrency']:
                label += f" {config['concurrency']}C"
            
            # Filter outliers for cleaner visualization
            p99 = df['user_rtt_us'].quantile(0.99)
            df_clean = df[df['user_rtt_us'] <= p99]
            sns.kdeplot(data=df_clean, x='user_rtt_us', label=label, ax=ax1, fill=True, alpha=0.5)
        except Exception as e:
            print(f"Error reading {f}: {e}")

    ax1.set_title('Latency Distribution Comparison (User-Space RTT)', fontsize=14, fontweight='bold')
    ax1.set_xlabel('Latency (microseconds)', fontsize=12)
    ax1.set_ylabel('Density', fontsize=12)
    ax1.legend()
    ax1.grid(True, alpha=0.3)
    
    # Plot 2: Box plot comparison
    ax2 = axes[0, 1]
    data_for_box = []
    labels_for_box = []
    for f in files:
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            label = f"{config['model']}"
            if config['threads']:
                label += f" {config['threads']}T"
            if config['concurrency']:
                label += f" {config['concurrency']}C"
            
            p99 = df['user_rtt_us'].quantile(0.99)
            df_clean = df[df['user_rtt_us'] <= p99]
            data_for_box.append(df_clean['user_rtt_us'].values)
            labels_for_box.append(label)
        except Exception as e:
            print(f"Error reading {f}: {e}")

    if data_for_box:
        bp = ax2.boxplot(data_for_box, labels=labels_for_box, patch_artist=True)
        for patch in bp['boxes']:
            patch.set_facecolor('lightblue')
            patch.set_alpha(0.7)
        ax2.set_title('Latency Box Plot Comparison (p99 filtered)', fontsize=14, fontweight='bold')
        ax2.set_ylabel('Latency (microseconds)', fontsize=12)
        ax2.tick_params(axis='x', rotation=45)
        ax2.grid(True, alpha=0.3, axis='y')
    
    # Plot 3: Percentile comparison (p50, p99, p99.9)
    ax3 = axes[1, 0]
    percentiles_data = []
    for f in files:
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            label = f"{config['model']}"
            if config['threads']:
                label += f" {config['threads']}T"
            if config['concurrency']:
                label += f" {config['concurrency']}C"
            
            percentiles_data.append({
                'Config': label,
                'p50': df['user_rtt_us'].quantile(0.50),
                'p99': df['user_rtt_us'].quantile(0.99),
                'p99.9': df['user_rtt_us'].quantile(0.999)
            })
        except Exception as e:
            print(f"Error reading {f}: {e}")

    if percentiles_data:
        df_percentiles = pd.DataFrame(percentiles_data)
        x = np.arange(len(df_percentiles))
        width = 0.25
        ax3.bar(x - width, df_percentiles['p50'], width, label='p50', alpha=0.8)
        ax3.bar(x, df_percentiles['p99'], width, label='p99', alpha=0.8)
        ax3.bar(x + width, df_percentiles['p99.9'], width, label='p99.9', alpha=0.8)
        ax3.set_xlabel('Configuration', fontsize=12)
        ax3.set_ylabel('Latency (microseconds)', fontsize=12)
        ax3.set_title('Latency Percentiles Comparison', fontsize=14, fontweight='bold')
        ax3.set_xticks(x)
        ax3.set_xticklabels(df_percentiles['Config'], rotation=45, ha='right')
        ax3.legend()
        ax3.grid(True, alpha=0.3, axis='y')
    
    # Plot 4: Throughput vs Latency scatter
    ax4 = axes[1, 1]
    throughput_data = []
    for f in files:
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            throughput = calculate_throughput(df)
            p50_latency = df['user_rtt_us'].quantile(0.50)
            p99_latency = df['user_rtt_us'].quantile(0.99)
            
            label = f"{config['model']}"
            if config['threads']:
                label += f" {config['threads']}T"
            if config['concurrency']:
                label += f" {config['concurrency']}C"
            
            throughput_data.append({
                'Config': label,
                'Throughput (req/s)': throughput,
                'p50 Latency (ms)': p50_latency / 1000,
                'p99 Latency (ms)': p99_latency / 1000,
                'Model': config['model']
            })
        except Exception as e:
            print(f"Error reading {f}: {e}")
    
    if throughput_data:
        df_throughput = pd.DataFrame(throughput_data)
        colors = {'sync': 'blue', 'async': 'red'}
        for model in df_throughput['Model'].unique():
            df_model = df_throughput[df_throughput['Model'] == model]
            ax4.scatter(df_model['Throughput (req/s)'], df_model['p50 Latency (ms)'], 
                       s=100, alpha=0.7, label=f'{model} p50', c=colors.get(model, 'gray'))
            ax4.scatter(df_model['Throughput (req/s)'], df_model['p99 Latency (ms)'], 
                       s=100, alpha=0.7, marker='^', label=f'{model} p99', c=colors.get(model, 'gray'))
        
        for _, row in df_throughput.iterrows():
            ax4.annotate(row['Config'], 
                        (row['Throughput (req/s)'], row['p50 Latency (ms)']),
                        fontsize=8, alpha=0.7)
        
        ax4.set_xlabel('Throughput (requests/second)', fontsize=12)
        ax4.set_ylabel('Latency (milliseconds)', fontsize=12)
        ax4.set_title('Throughput vs Latency Trade-off', fontsize=14, fontweight='bold')
        ax4.legend()
        ax4.grid(True, alpha=0.3)
    
    plt.tight_layout()
    plt.savefig('comprehensive_comparison.png', dpi=300, bbox_inches='tight')
    print("Saved comprehensive_comparison.png")

def plot_scalability_analysis(files):
    """Analyze scalability: throughput vs thread/concurrency count"""
    fig, axes = plt.subplots(1, 2, figsize=(16, 6))
    
    # Separate sync and async
    sync_data = []
    async_data = []
    
    for f in files:
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            throughput = calculate_throughput(df)
            p50_latency = df['user_rtt_us'].quantile(0.50) / 1000  # Convert to ms
            
            data_point = {
                'threads': config['threads'] or 1,
                'concurrency': config['concurrency'] or config['threads'] or 1,
                'throughput': throughput,
                'p50_latency_ms': p50_latency,
                'name': config['name']
            }
            
            if config['model'] == 'sync':
                sync_data.append(data_point)
            else:
                async_data.append(data_point)
        except Exception as e:
            print(f"Error reading {f}: {e}")
    
    # Plot 1: Sync scalability (threads vs throughput)
    ax1 = axes[0]
    if sync_data:
        df_sync = pd.DataFrame(sync_data)
        df_sync = df_sync.sort_values('threads')
        ax1.plot(df_sync['threads'], df_sync['throughput'], 'o-', linewidth=2, markersize=10, label='Sync Mode')
        ax1.set_xlabel('Number of Threads', fontsize=12)
        ax1.set_ylabel('Throughput (requests/second)', fontsize=12)
        ax1.set_title('Sync Mode Scalability: Threads vs Throughput', fontsize=14, fontweight='bold')
        ax1.grid(True, alpha=0.3)
        ax1.legend()
        
        # Add linear scaling reference
        if len(df_sync) > 1:
            first_throughput = df_sync.iloc[0]['throughput']
            first_threads = df_sync.iloc[0]['threads']
            linear_x = df_sync['threads'].values
            linear_y = first_throughput * (linear_x / first_threads)
            ax1.plot(linear_x, linear_y, '--', alpha=0.5, label='Linear Scaling', color='gray')
            ax1.legend()
    
    # Plot 2: Async scalability (concurrency vs throughput)
    ax2 = axes[1]
    if async_data:
        df_async = pd.DataFrame(async_data)
        df_async = df_async.sort_values('concurrency')
        ax2.plot(df_async['concurrency'], df_async['throughput'], 's-', linewidth=2, markersize=10, 
                label='Async Mode', color='red')
        ax2.set_xlabel('Concurrency (Concurrent Clients)', fontsize=12)
        ax2.set_ylabel('Throughput (requests/second)', fontsize=12)
        ax2.set_title('Async Mode Scalability: Concurrency vs Throughput', fontsize=14, fontweight='bold')
        ax2.grid(True, alpha=0.3)
        ax2.legend()
    
    plt.tight_layout()
    plt.savefig('scalability_analysis.png', dpi=300, bbox_inches='tight')
    print("Saved scalability_analysis.png")

def plot_latency_over_time(files):
    """Plot latency over time to see if there's degradation"""
    fig, axes = plt.subplots(len(files), 1, figsize=(14, 4*len(files)))
    if len(files) == 1:
        axes = [axes]
    
    for idx, f in enumerate(files):
        try:
            df = pd.read_csv(f)
            config = parse_filename(f)
            
            # Convert timestamps to relative time (seconds from start)
            df['time_s'] = (df['user_start_ns'] - df['user_start_ns'].iloc[0]) / 1e9
            
            # Calculate rolling percentiles
            window_size = max(10, len(df) // 20)  # Adaptive window
            df['p50_rolling'] = df['user_rtt_us'].rolling(window=window_size, center=True).quantile(0.50)
            df['p99_rolling'] = df['user_rtt_us'].rolling(window=window_size, center=True).quantile(0.99)
            
            ax = axes[idx]
            ax.scatter(df['time_s'], df['user_rtt_us'] / 1000, alpha=0.3, s=1, label='Individual Requests')
            ax.plot(df['time_s'], df['p50_rolling'] / 1000, 'b-', linewidth=2, label='Rolling p50')
            ax.plot(df['time_s'], df['p99_rolling'] / 1000, 'r-', linewidth=2, label='Rolling p99')
            
            label = f"{config['model']}"
            if config['threads']:
                label += f" {config['threads']}T"
            if config['concurrency']:
                label += f" {config['concurrency']}C"
            
            ax.set_title(f'Latency Over Time: {label}', fontsize=12, fontweight='bold')
            ax.set_xlabel('Time (seconds)', fontsize=10)
            ax.set_ylabel('Latency (milliseconds)', fontsize=10)
            ax.legend()
            ax.grid(True, alpha=0.3)
        except Exception as e:
            print(f"Error plotting time series for {f}: {e}")
    
    plt.tight_layout()
    plt.savefig('latency_over_time.png', dpi=300, bbox_inches='tight')
    print("Saved latency_over_time.png")

def plot_bimodal_analysis(files):
    """Analyze and visualize bimodal distributions"""
    fig, axes = plt.subplots(len(files), 1, figsize=(14, 5*len(files)))
    if len(files) == 1:
        axes = [axes]
    
    for idx, f in enumerate(files):
        df = pd.read_csv(f)
        config = parse_filename(f)
        
        # Filter extreme outliers
        p99 = df['user_rtt_us'].quantile(0.99)
        df_clean = df[df['user_rtt_us'] <= p99]
        
        # Histogram to identify modes
        ax = axes[idx]
        n, bins, patches = ax.hist(df_clean['user_rtt_us'] / 1000, bins=50, alpha=0.7, edgecolor='black')
        
        # Find peaks (simple mode detection)
        peak_indices = []
        for i in range(1, len(n)-1):
            if n[i] > n[i-1] and n[i] > n[i+1] and n[i] > np.max(n) * 0.1:  # At least 10% of max
                peak_indices.append(i)
        
        if len(peak_indices) >= 2:
            mode1 = bins[peak_indices[0]]
            mode2 = bins[peak_indices[1]]
            ax.axvline(mode1, color='red', linestyle='--', linewidth=2, label=f'Mode 1: {mode1:.1f}ms')
            ax.axvline(mode2, color='green', linestyle='--', linewidth=2, label=f'Mode 2: {mode2:.1f}ms')
        
        label = f"{config['model']}"
        if config['threads']:
            label += f" {config['threads']}T"
        if config['concurrency']:
            label += f" {config['concurrency']}C"
        
        ax.set_title(f'Latency Histogram (Bimodal Analysis): {label}', fontsize=12, fontweight='bold')
        ax.set_xlabel('Latency (milliseconds)', fontsize=10)
        ax.set_ylabel('Frequency', fontsize=10)
        ax.legend()
        ax.grid(True, alpha=0.3, axis='y')
    
    plt.tight_layout()
    plt.savefig('bimodal_analysis.png', dpi=300, bbox_inches='tight')
    print("Saved bimodal_analysis.png")

def plot_ws_analysis(files):
    """Analyze WebSocket latency: inter-arrival and processing times"""
    ws_files = [f for f in files if 'ws' in f or 'websocket' in f or 'type,latency_us' in open(f).readline()]
    
    if not ws_files:
        return

    for f in ws_files:
        try:
            df = pd.read_csv(f)
            if 'type' not in df.columns:
                continue
                
            fig, axes = plt.subplots(1, 2, figsize=(16, 6))
            
            # Plot 1: Inter-arrival times
            df_arrival = df[df['type'] == 'inter_arrival']
            if not df_arrival.empty:
                # Filter huge outliers (reconnections)
                p99 = df_arrival['latency_us'].quantile(0.99)
                df_clean = df_arrival[df_arrival['latency_us'] <= p99]
                
                sns.histplot(data=df_clean, x='latency_us', kde=True, ax=axes[0])
                axes[0].set_title('WS Message Inter-Arrival Time', fontsize=14)
                axes[0].set_xlabel('Microseconds')
                
                # Stats
                stats_text = f"Mean: {df_clean['latency_us'].mean():.1f}us\n"
                stats_text += f"Median: {df_clean['latency_us'].median():.1f}us\n"
                stats_text += f"StdDev: {df_clean['latency_us'].std():.1f}us"
                axes[0].text(0.95, 0.95, stats_text, transform=axes[0].transAxes, 
                            verticalalignment='top', horizontalalignment='right', 
                            bbox=dict(boxstyle='round', facecolor='white', alpha=0.8))

            # Plot 2: Processing times
            df_proc = df[df['type'] == 'processing']
            if not df_proc.empty:
                p99 = df_proc['latency_us'].quantile(0.99)
                df_clean = df_proc[df_proc['latency_us'] <= p99]
                
                sns.histplot(data=df_clean, x='latency_us', kde=True, ax=axes[1], color='orange')
                axes[1].set_title('WS Message Processing Time', fontsize=14)
                axes[1].set_xlabel('Microseconds')
                
                stats_text = f"Mean: {df_clean['latency_us'].mean():.1f}us\n"
                stats_text += f"Median: {df_clean['latency_us'].median():.1f}us\n"
                stats_text += f"p99: {df_clean['latency_us'].quantile(0.99):.1f}us"
                axes[1].text(0.95, 0.95, stats_text, transform=axes[1].transAxes, 
                            verticalalignment='top', horizontalalignment='right', 
                            bbox=dict(boxstyle='round', facecolor='white', alpha=0.8))

            plt.tight_layout()
            output_name = f"ws_analysis_{os.path.basename(f)}.png"
            plt.savefig(output_name, dpi=300)
            print(f"Saved {output_name}")
            
        except Exception as e:
            print(f"Error analyzing WS file {f}: {e}")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python plot_results.py file1.csv [file2.csv ...]")
        sys.exit(1)

    files = sys.argv[1:]
    
    print("Generating comprehensive analysis plots...")
    # Separate standard benchmark files from WS files
    std_files = [f for f in files if 'type,latency_us' not in open(f).readline()]
    
    if std_files:
        plot_comparative_latency_distributions(std_files)
        plot_scalability_analysis(std_files)
        plot_latency_over_time(std_files)
        plot_bimodal_analysis(std_files)
    
    plot_ws_analysis(files)
    
    print("\nAll plots generated successfully!")
