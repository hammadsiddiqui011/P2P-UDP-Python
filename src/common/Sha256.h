// SHA-256 fingerprint (FIPS 180-4), used to check every chunk and every file.

#pragma once

#include <cstdint>
#include <string>

namespace p2p {

class Sha256 {
public:
    Sha256();

    void update(const void* data, size_t length);
    void update(const std::string& data) { update(data.data(), data.size()); }

    // 64 lowercase hex characters. Call once, after the last update().
    std::string hexDigest();

    // Fingerprint of some bytes in one call
    static std::string hash(const std::string& data);

    // Fingerprint of a whole file (read in 4 KB blocks); empty string if it cannot be read
    static std::string hashFile(const std::string& path);

private:
    void processBlock(const uint8_t* block);

    uint32_t state_[8];
    uint8_t buffer_[64];
    size_t bufferLength_ = 0;
    uint64_t totalLength_ = 0;
};

}  // namespace p2p
