import pandas as pd
import matplotlib.pyplot as plt
import sys
import os

def plot_results(csv_path, output_path):
    try:
        df = pd.read_csv(csv_path)
    except Exception as e:
        print(f"Error reading CSV: {e}")
        return

    if df.empty:
        print("DataFrame is empty.")
        return

    # Separate data
    inter_arrival = df[df['type'] == 'inter_arrival']['latency_us']
    processing = df[df['type'] == 'processing']['latency_us']
    exchange_latency = df[df['type'] == 'exchange_latency']['latency_us']

    fig, axes = plt.subplots(1, 3, figsize=(18, 5))

    # Inter-arrival plot
    if not inter_arrival.empty:
        axes[0].hist(inter_arrival, bins=30, alpha=0.7, color='blue', edgecolor='black')
        axes[0].set_title('Inter-Arrival Time Distribution')
        axes[0].set_xlabel('Latency (us)')
        axes[0].set_ylabel('Frequency')
        axes[0].grid(True, alpha=0.3)
        
        # Add stats
        stats = inter_arrival.describe()
        stats_text = f"Count: {stats['count']:.0f}\nMean: {stats['mean']:.2f}\nStd: {stats['std']:.2f}\nMin: {stats['min']:.2f}\nMax: {stats['max']:.2f}"
        axes[0].text(0.95, 0.95, stats_text, transform=axes[0].transAxes, verticalalignment='top', horizontalalignment='right', bbox=dict(boxstyle='round', facecolor='white', alpha=0.5))

    # Processing plot
    if not processing.empty:
        axes[1].hist(processing, bins=30, alpha=0.7, color='green', edgecolor='black')
        axes[1].set_title('Processing Time Distribution')
        axes[1].set_xlabel('Latency (us)')
        axes[1].set_ylabel('Frequency')
        axes[1].grid(True, alpha=0.3)

        # Add stats
        stats = processing.describe()
        stats_text = f"Count: {stats['count']:.0f}\nMean: {stats['mean']:.2f}\nStd: {stats['std']:.2f}\nMin: {stats['min']:.2f}\nMax: {stats['max']:.2f}"
        axes[1].text(0.95, 0.95, stats_text, transform=axes[1].transAxes, verticalalignment='top', horizontalalignment='right', bbox=dict(boxstyle='round', facecolor='white', alpha=0.5))

    # Exchange Latency plot
    if not exchange_latency.empty:
        axes[2].hist(exchange_latency, bins=30, alpha=0.7, color='red', edgecolor='black')
        axes[2].set_title('Exchange-to-Client Latency (One-Way)')
        axes[2].set_xlabel('Latency (us)')
        axes[2].set_ylabel('Frequency')
        axes[2].grid(True, alpha=0.3)

        # Add stats
        stats = exchange_latency.describe()
        stats_text = f"Count: {stats['count']:.0f}\nMean: {stats['mean']:.2f}\nStd: {stats['std']:.2f}\nMin: {stats['min']:.2f}\nMax: {stats['max']:.2f}"
        axes[2].text(0.95, 0.95, stats_text, transform=axes[2].transAxes, verticalalignment='top', horizontalalignment='right', bbox=dict(boxstyle='round', facecolor='white', alpha=0.5))

    plt.tight_layout()
    plt.savefig(output_path)
    print(f"Plot saved to {output_path}")

if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("Usage: python plot_ws_results.py <csv_path> <output_path>")
        sys.exit(1)
    
    csv_path = sys.argv[1]
    output_path = sys.argv[2]
    plot_results(csv_path, output_path)
