#pragma once
#include "client/IClient.hpp"
#include "client/KalshiAuth.hpp"
#include <vector>
#include <string>
#include <mutex>
#include <atomic>
#include <memory>

struct Config {
    std::string host;
    std::string port;
    std::string target;
    std::string model; // "sync" or "async"
    int threads = 1;
    int duration_sec = 10;
    int rate = 0; // 0 = max
    int concurrency = 1; // for async
    
    std::string key_id;
    std::string key_file;
    std::string csv_output;
    std::string ticker = "KXNBAGAME-25DEC09MIAORL-ORL";
    std::string side = "yes";
};

class BenchmarkHarness {
public:
    BenchmarkHarness(const Config& config);
    void run();

private:
    Config config_;
    std::shared_ptr<KalshiAuth> auth_;
    
    // Use a vector of vectors to avoid locking during the hot path if possible, 
    // or just a mutex for simplicity in this iteration. 
    // For high performance benchmarking, per-thread storage is better.
    std::vector<LatencyStats> samples_;
    std::vector<double> ws_inter_arrival_samples_;
    std::vector<double> ws_processing_samples_;
    std::vector<double> ws_exchange_latency_samples_;
    std::mutex samples_mutex_;
    std::atomic<bool> running_{false};

    void run_sync();
    void run_async();
    void run_ws();
    void print_report();
    void save_csv();
};
