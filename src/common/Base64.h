// Base64 (RFC 4648), used to carry file bytes inside JSON piece packets.

#pragma once

#include <stdexcept>
#include <string>

namespace p2p {

class Base64 {
public:
    static std::string encode(const std::string& bytes);

    // Throws std::invalid_argument if the text is not valid Base64
    static std::string decode(const std::string& text);
};

}  // namespace p2p
