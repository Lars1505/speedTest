#pragma once

#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "instr/Timestamp.hpp"

struct Order {
    std::string ticker;
    int count;
    int price; // In cents
    std::string side;   // "yes" or "no"
    std::string action; // "buy" or "sell"
    std::string client_order_id;

    std::string to_json() const {
        nlohmann::json j;
        j["ticker"] = ticker;
        j["count"] = count;
        j["action"] = action;
        j["side"] = side;
        j["type"] = "limit";
        j["post_only"] = true;
        j["client_order_id"] = client_order_id;

        // Price handling for Kalshi
        if (side == "yes") {
            j["yes_price"] = price;
        } else {
            j["no_price"] = price;
        }
        
        return j.dump();
    }
};

struct LatencyStats {
    instr::Timestamp user_start;
    instr::Timestamp user_end;
    instr::Timestamp kernel_recv; 
    instr::Timestamp nic_recv; 
};

class IClient {
public:
    virtual ~IClient() = default;
    virtual LatencyStats postOrder(const Order& order) = 0;
    virtual void warmup() = 0;
};
