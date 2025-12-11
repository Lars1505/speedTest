#include "BenchmarkHarness.hpp"
#include "client/SyncClient.hpp"
#include "client/AsyncClient.hpp"
#include <iostream>
#include <fstream>
#include <thread>
#include <chrono>
#include <fmt/core.h>
#include <algorithm>
#include <numeric>
#include <boost/asio/steady_timer.hpp>

#include "client/WsClient.hpp"

BenchmarkHarness::BenchmarkHarness(const Config& config) : config_(config) {
    if (!config_.key_id.empty() && !config_.key_file.empty()) {
        auth_ = std::make_shared<KalshiAuth>(config_.key_id, config_.key_file);
    }
}

void BenchmarkHarness::run() {
    fmt::print("Starting benchmark: Model={}, Host={}, Threads={}, Duration={}s\n", 
        config_.model, config_.host, config_.threads, config_.duration_sec);

    if (config_.model == "sync") {
        run_sync();
    } else if (config_.model == "ws") {
        run_ws();
    } else {
        run_async();
    }

    print_report();
    if (!config_.csv_output.empty()) {
        save_csv();
    }
}

void BenchmarkHarness::run_sync() {
    std::vector<std::thread> workers;
    std::vector<std::vector<LatencyStats>> thread_samples(config_.threads);
    running_ = true;

    for (int i = 0; i < config_.threads; ++i) {
        workers.emplace_back([this, i, &thread_samples]() {
            SyncClient client(config_.host, config_.port, config_.target, auth_);
            client.warmup();
            
            // Kalshi order for benchmarking
            Order order;
            order.ticker = "KXNBAGAME-25DEC09MIAORL-ORL";
            order.count = 1;
            order.price = 10; // 10 cents
            order.side = "yes";
            order.action = "buy";
            order.client_order_id = "bench_" + std::to_string(i);

            auto& my_samples = thread_samples[i];
            my_samples.reserve(100000);

            while (running_) {
                // Update client order id to be unique if needed, or API might reject duplicate.
                // Kalshi dedupes by client_order_id?
                // If so, we should change it.
                // Generating unique ID in hot loop might affect latency measurement user_start.
                // We'll generate it inside loop but outside measurement if possible, 
                // but SyncClient::postOrder takes const ref. 
                // We'll just update the struct.
                order.client_order_id = "bench_" + std::to_string(i) + "_" + std::to_string(instr::now().nanos);
                
                my_samples.push_back(client.postOrder(order));
            }
        });
    }

    std::this_thread::sleep_for(std::chrono::seconds(config_.duration_sec));
    running_ = false;

    for (auto& t : workers) {
        if (t.joinable()) t.join();
    }

    // Merge samples
    for (const auto& vec : thread_samples) {
        samples_.insert(samples_.end(), vec.begin(), vec.end());
    }
}

void BenchmarkHarness::run_async() {
    boost::asio::io_context ioc(config_.threads); 
    boost::asio::ssl::context ssl_ctx(boost::asio::ssl::context::tls_client);
    ssl_ctx.set_default_verify_paths();
    ssl_ctx.set_verify_mode(boost::asio::ssl::verify_peer); 

    int num_clients = config_.concurrency > 0 ? config_.concurrency : 1;
    std::vector<std::unique_ptr<AsyncClient>> clients;
    
    running_ = true;
    
    for (int i = 0; i < num_clients; ++i) {
        auto client = std::make_unique<AsyncClient>(ioc, ssl_ctx, config_.host, config_.port, config_.target, auth_);
        clients.push_back(std::move(client));
    }
    
    // Spawn loops
    for (int i = 0; i < num_clients; ++i) {
        boost::asio::co_spawn(ioc, 
            [&, i]() -> boost::asio::awaitable<void> {
                auto& client = *clients[i];
                try {
                    // Warmup
                    Order order;
                    order.ticker = "KXNBAGAME-25DEC09MIAORL-ORL"; 
                    order.count = 1;
                    order.price = 10;
                    order.side = "yes";
                    order.action = "buy";
                    order.client_order_id = "warmup_" + std::to_string(i);
                    
                    co_await client.postOrderAsync(order); 
                } catch (const std::exception& e) {
                    fmt::print(stderr, "Warmup failed for client {}: {}\n", i, e.what());
                }
                
                std::vector<LatencyStats> my_stats;
                my_stats.reserve(10000); 
                
                Order order;
                order.ticker = "KXNBAGAME-25DEC09MIAORL-ORL"; 
                order.count = 1;
                order.price = 10;
                order.side = "yes";
                order.action = "buy";
                
                while (running_) {
                    bool had_error = false;
                    try {
                        order.client_order_id = "bench_async_" + std::to_string(i) + "_" + std::to_string(instr::now().nanos);
                        LatencyStats stats = co_await client.postOrderAsync(order);
                        // Only add valid samples (with user_end > user_start)
                        if (stats.user_end.nanos > stats.user_start.nanos) {
                            my_stats.push_back(stats);
                        }
                    } catch (const std::exception& e) {
                        // Log error but continue - don't let one failed request stop the benchmark
                        fmt::print(stderr, "Request failed for client {}: {}\n", i, e.what());
                        had_error = true;
                    }
                    
                    // Small delay after errors to avoid tight error loop
                    if (had_error) {
                        boost::asio::steady_timer delay_timer(ioc);
                        delay_timer.expires_after(std::chrono::milliseconds(100));
                        co_await delay_timer.async_wait(boost::asio::use_awaitable);
                    }
                }
                
                // Merge samples before coroutine exits
                {
                    std::lock_guard<std::mutex> lock(samples_mutex_);
                    samples_.insert(samples_.end(), my_stats.begin(), my_stats.end());
                }
                
                co_return;
            }, 
            boost::asio::detached);
    }

    std::vector<std::thread> threads;
    for (int i = 0; i < config_.threads; ++i) {
        threads.emplace_back([&ioc]() {
            ioc.run();
        });
    }

    std::this_thread::sleep_for(std::chrono::seconds(config_.duration_sec));
    running_ = false;
    
    // Give coroutines a moment to finish their current iteration and merge samples
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    ioc.stop(); 

    for (auto& t : threads) {
        if (t.joinable()) t.join();
    }
}

void BenchmarkHarness::run_ws() {
    boost::asio::io_context ioc(config_.threads); 
    boost::asio::ssl::context ssl_ctx(boost::asio::ssl::context::tls_client);
    ssl_ctx.set_default_verify_paths();
    ssl_ctx.set_verify_mode(boost::asio::ssl::verify_peer); 

    int num_clients = config_.concurrency > 0 ? config_.concurrency : 1;
    std::vector<std::shared_ptr<WsClient>> clients;
    
    // Create clients
    for (int i = 0; i < num_clients; ++i) {
        auto client = std::make_shared<WsClient>(ioc, ssl_ctx, config_.host, config_.port, auth_);
        clients.push_back(client);
    }
    
    running_ = true;
    
    // Spawn client loops
    for (int i = 0; i < num_clients; ++i) {
        boost::asio::co_spawn(ioc, 
            [client = clients[i], ticker = config_.ticker, side = config_.side]() -> boost::asio::awaitable<void> {
                co_await client->runAsync(ticker, side);
            }, 
            boost::asio::detached);
    }

    // Run IO threads
    std::vector<std::thread> threads;
    for (int i = 0; i < config_.threads; ++i) {
        threads.emplace_back([&ioc]() {
            try {
                ioc.run();
            } catch (const std::exception& e) {
                fmt::print(stderr, "IO thread exception: {}\n", e.what());
            }
        });
    }

    std::this_thread::sleep_for(std::chrono::seconds(config_.duration_sec));
    running_ = false;
    // Note: WsClient destructor doesn't stop immediately, we rely on ioc.stop() or manual close
    
    ioc.stop(); 

    for (auto& t : threads) {
        if (t.joinable()) t.join();
    }
    
    // Collect stats
    for (auto& client : clients) {
        WsStats s = client->getStats();
        std::lock_guard<std::mutex> lock(samples_mutex_);
        ws_inter_arrival_samples_.insert(ws_inter_arrival_samples_.end(), s.inter_arrival_us.begin(), s.inter_arrival_us.end());
        ws_processing_samples_.insert(ws_processing_samples_.end(), s.processing_us.begin(), s.processing_us.end());
        ws_exchange_latency_samples_.insert(ws_exchange_latency_samples_.end(), s.exchange_latency_us.begin(), s.exchange_latency_us.end());
    }
}

void BenchmarkHarness::print_report() {
    if (samples_.empty() && ws_inter_arrival_samples_.empty()) {
        fmt::print("No samples collected.\n");
        return;
    }

    std::vector<double> user_latencies; // microseconds
    std::vector<double> kernel_latencies; // microseconds
    
    for (const auto& s : samples_) {
        if (s.user_end.nanos > s.user_start.nanos) {
            user_latencies.push_back((s.user_end.nanos - s.user_start.nanos) / 1000.0);
        }
        
        if (s.kernel_recv.nanos > 0 && s.user_end.nanos > s.kernel_recv.nanos) {
            kernel_latencies.push_back((s.user_end.nanos - s.kernel_recv.nanos) / 1000.0);
        }
    }

    auto calculate_stats = [](std::vector<double>& v, const std::string& name) {
        if (v.empty()) return;
        std::sort(v.begin(), v.end());
        double p50 = v[v.size() * 0.50];
        double p99 = v[v.size() * 0.99];
        double p999 = v[v.size() * 0.999];
        fmt::print("{}: p50={:.2f}us, p99={:.2f}us, p99.9={:.2f}us, Max={:.2f}us, N={}\n",
            name, p50, p99, p999, v.back(), v.size());
    };

    calculate_stats(user_latencies, "User-Space RTT");
    calculate_stats(kernel_latencies, "Kernel-to-User (Rx)");
    
    if (!ws_inter_arrival_samples_.empty()) {
        calculate_stats(ws_inter_arrival_samples_, "WS Inter-Arrival Time");
        calculate_stats(ws_processing_samples_, "WS Processing Time");
        calculate_stats(ws_exchange_latency_samples_, "WS Exchange Latency (One-Way)");
        fmt::print("Total WS Messages: {}\n", ws_inter_arrival_samples_.size());
    }
}

void BenchmarkHarness::save_csv() {
    std::ofstream f(config_.csv_output);
    
    if (config_.model == "ws") {
        f << "type,latency_us\n";
        for (double val : ws_inter_arrival_samples_) {
            f << "inter_arrival," << val << "\n";
        }
        for (double val : ws_processing_samples_) {
            f << "processing," << val << "\n";
        }
        for (double val : ws_exchange_latency_samples_) {
            f << "exchange_latency," << val << "\n";
        }
    } else {
        f << "user_start_ns,user_end_ns,kernel_recv_ns,user_rtt_us,kernel_rx_us\n";
        
        for (const auto& s : samples_) {
            double user_rtt = (s.user_end.nanos - s.user_start.nanos) / 1000.0;
            double kernel_rx = 0;
            if (s.kernel_recv.nanos > 0) {
                kernel_rx = (s.user_end.nanos - s.kernel_recv.nanos) / 1000.0;
            }
            
            f << s.user_start.nanos << "," 
              << s.user_end.nanos << ","
              << s.kernel_recv.nanos << ","
              << user_rtt << ","
              << kernel_rx << "\n";
        }
    }
    fmt::print("Saved results to {}\n", config_.csv_output);
}
