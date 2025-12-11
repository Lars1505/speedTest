#pragma once

#include <string>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/err.h>
#include <vector>

class KalshiAuth {
public:
    KalshiAuth(const std::string& key_id, const std::string& private_key_path);
    ~KalshiAuth();

    // Sign the request: timestamp + method + path
    std::string sign(const std::string& timestamp, const std::string& method, const std::string& path);
    
    std::string getKeyId() const { return key_id_; }

private:
    std::string key_id_;
    EVP_PKEY* private_key_ = nullptr;

    void loadPrivateKey(const std::string& path);
    std::string base64Encode(const unsigned char* buffer, size_t length);
};

