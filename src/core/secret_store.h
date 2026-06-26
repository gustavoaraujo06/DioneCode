#pragma once

// Per-user encrypted storage for the OpenRouter API key, using the Windows Data
// Protection API (DPAPI). The key is never written to disk in plaintext: it is
// encrypted with CryptProtectData (scoped to the current user) into key.dat.
//
// SecureString wraps a std::string and securely zeros its buffer on destruction
// to minimize plaintext-key exposure in process memory.

#include <string>
#include <cstddef>

namespace dione::core {

class SecureString
{
public:
    SecureString() = default;
    explicit SecureString(std::string s) : data_(std::move(s)) {}
    SecureString(const char* s) : data_(s) {}
    SecureString(const char* s, size_t n) : data_(s, n) {}
    ~SecureString() { Wipe(); }

    SecureString(SecureString&& o) noexcept : data_(std::move(o.data_)) { o.Zero(); }
    SecureString& operator=(SecureString&& o) noexcept
    {
        if (this != &o) { Wipe(); data_ = std::move(o.data_); o.Zero(); }
        return *this;
    }

    SecureString(const SecureString&) = delete;
    SecureString& operator=(const SecureString&) = delete;

    const std::string& str() const { return data_; }
    bool empty() const { return data_.empty(); }
    size_t size() const { return data_.size(); }
    const char* c_str() const { return data_.c_str(); }
    const char* data() const { return data_.data(); }

private:
    void Wipe() { if (!data_.empty()) { volatile char* p = data_.data(); for (size_t i = 0; i < data_.size(); ++i) p[i] = 0; } }
    void Zero()  { data_.clear(); }

    std::string data_;
};

// Encrypt `key` with DPAPI and write it to KeyPath(). An empty key removes the
// stored key. Returns false on failure.
bool SaveApiKey(const SecureString& key);

// Decrypt and return the stored key, or empty if none/undecryptable.
SecureString LoadApiKey();

} // namespace dione::core