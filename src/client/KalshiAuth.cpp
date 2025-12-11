#include "client/KalshiAuth.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <iostream>
#include <openssl/bio.h>
#include <openssl/buffer.h>

KalshiAuth::KalshiAuth(const std::string& key_id, const std::string& private_key_path)
    : key_id_(key_id) {
    loadPrivateKey(private_key_path);
}

KalshiAuth::~KalshiAuth() {
    if (private_key_) {
        EVP_PKEY_free(private_key_);
    }
}

void KalshiAuth::loadPrivateKey(const std::string& path) {
    FILE* fp = fopen(path.c_str(), "r");
    if (!fp) {
        throw std::runtime_error("Failed to open private key file: " + path);
    }

    private_key_ = PEM_read_PrivateKey(fp, nullptr, nullptr, nullptr);
    fclose(fp);

    if (!private_key_) {
        throw std::runtime_error("Failed to parse private key.");
    }
}

std::string KalshiAuth::sign(const std::string& timestamp, const std::string& method, const std::string& path) {
    // Message = timestamp + method + path (stripped of query params handled by caller or here?)
    // Python code: message = f"{timestamp}{method}{path.split('?', 1)[0]}"
    
    std::string clean_path = path;
    size_t q_pos = clean_path.find('?');
    if (q_pos != std::string::npos) {
        clean_path = clean_path.substr(0, q_pos);
    }

    std::string message = timestamp + method + clean_path;
    
    EVP_MD_CTX* md_ctx = EVP_MD_CTX_new();
    if (!md_ctx) {
        throw std::runtime_error("Failed to create EVP_MD_CTX");
    }

    EVP_PKEY_CTX* pkey_ctx = nullptr;
    if (EVP_DigestSignInit(md_ctx, &pkey_ctx, EVP_sha256(), nullptr, private_key_) <= 0) {
        EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("EVP_DigestSignInit failed");
    }

    if (EVP_PKEY_CTX_set_rsa_padding(pkey_ctx, RSA_PKCS1_PSS_PADDING) <= 0) {
        EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("Failed to set PSS padding");
    }

    if (EVP_PKEY_CTX_set_rsa_pss_saltlen(pkey_ctx, RSA_PSS_SALTLEN_MAX) <= 0) { // Salt length MAX (-2) or Digest (-1)? Python uses MAX_LENGTH.
        // Python: padding.PSS(mgf=padding.MGF1(hashes.SHA256()), salt_length=padding.PSS.MAX_LENGTH)
        // In OpenSSL, RSA_PSS_SALTLEN_MAX corresponds to using the maximum possible salt length.
         EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("Failed to set PSS salt length");
    }

    if (EVP_DigestSignUpdate(md_ctx, message.c_str(), message.length()) <= 0) {
        EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("EVP_DigestSignUpdate failed");
    }

    size_t sig_len = 0;
    if (EVP_DigestSignFinal(md_ctx, nullptr, &sig_len) <= 0) {
        EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("EVP_DigestSignFinal (get length) failed");
    }

    std::vector<unsigned char> signature(sig_len);
    if (EVP_DigestSignFinal(md_ctx, signature.data(), &sig_len) <= 0) {
        EVP_MD_CTX_free(md_ctx);
        throw std::runtime_error("EVP_DigestSignFinal (sign) failed");
    }

    EVP_MD_CTX_free(md_ctx);

    return base64Encode(signature.data(), sig_len);
}

std::string KalshiAuth::base64Encode(const unsigned char* buffer, size_t length) {
    BIO* bio = BIO_new(BIO_f_base64());
    BIO* mem = BIO_new(BIO_s_mem());
    bio = BIO_push(bio, mem);

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL); // No newlines
    BIO_write(bio, buffer, length);
    BIO_flush(bio);

    char* data;
    long len = BIO_get_mem_data(mem, &data);
    std::string result(data, len);

    BIO_free_all(bio);
    return result;
}

