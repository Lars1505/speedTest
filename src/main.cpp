#include "BenchmarkHarness.hpp"
#include <boost/program_options.hpp>
#include <iostream>
#include <fmt/core.h>

namespace po = boost::program_options;

int main(int argc, char* argv[]) {
    try {
        Config config;
        po::options_description desc("Allowed options");
        desc.add_options()
            ("help", "produce help message")
            ("host", po::value<std::string>(&config.host)->required(), "Host address (e.g. api.exchange.com)")
            ("port", po::value<std::string>(&config.port)->default_value("443"), "Port")
            ("target", po::value<std::string>(&config.target)->default_value("/trade-api/v2/portfolio/orders"), "Target path")
            ("model", po::value<std::string>(&config.model)->default_value("sync"), "Concurrency model: sync or async")
            ("threads", po::value<int>(&config.threads)->default_value(1), "Number of threads")
            ("duration", po::value<int>(&config.duration_sec)->default_value(10), "Duration in seconds")
            ("concurrency", po::value<int>(&config.concurrency)->default_value(1), "Async concurrency (clients)")
            ("key-id", po::value<std::string>(&config.key_id), "Kalshi Key ID")
            ("key-file", po::value<std::string>(&config.key_file), "Path to Kalshi private key file")
            ("csv-output", po::value<std::string>(&config.csv_output), "Path to save CSV results")
            ("ticker", po::value<std::string>(&config.ticker)->default_value("KXNBAGAME-25DEC09MIAORL-MIA"), "Market Ticker")
            ("side", po::value<std::string>(&config.side)->default_value("yes"), "Side (yes/no)");

        po::variables_map vm;
        po::store(po::parse_command_line(argc, argv, desc), vm);

        if (vm.count("help")) {
            std::cout << desc << "\n";
            return 0;
        }

        po::notify(vm);

        if (!config.key_id.empty() && !config.key_file.empty()) {
            // Auth provided
        } else {
             // Warn or fail if strict, but maybe allow unauthed for generic tests if needed. 
             // But goal is Kalshi.
             if (config.key_id.empty() || config.key_file.empty()) {
                 std::cerr << "Warning: key-id or key-file missing. Authentication will fail if required.\n";
             }
        }

        BenchmarkHarness harness(config);
        harness.run();

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
