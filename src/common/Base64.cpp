#include "Base64.h"

#include <cstdint>

namespace p2p {

namespace {

const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int valueOf(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

}  // namespace

std::string Base64::encode(const std::string& bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);

    size_t i = 0;
    while (i + 3 <= bytes.size()) {
        unsigned n = (unsigned(uint8_t(bytes[i])) << 16) | (unsigned(uint8_t(bytes[i + 1])) << 8) |
                     unsigned(uint8_t(bytes[i + 2]));
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += ALPHABET[(n >> 6) & 63];
        out += ALPHABET[n & 63];
        i += 3;
    }

    size_t rest = bytes.size() - i;
    if (rest == 1) {
        unsigned n = unsigned(uint8_t(bytes[i])) << 16;
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += "==";
    } else if (rest == 2) {
        unsigned n = (unsigned(uint8_t(bytes[i])) << 16) | (unsigned(uint8_t(bytes[i + 1])) << 8);
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += ALPHABET[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

std::string Base64::decode(const std::string& text) {
    if (text.size() % 4 != 0) throw std::invalid_argument("bad Base64 length");

    std::string out;
    out.reserve(text.size() / 4 * 3);

    for (size_t i = 0; i < text.size(); i += 4) {
        int values[4];
        int padding = 0;
        for (int k = 0; k < 4; ++k) {
            char c = text[i + k];
            if (c == '=' && i + 4 == text.size() && k >= 2) {
                values[k] = 0;
                ++padding;
            } else {
                if (padding > 0) throw std::invalid_argument("bad Base64 padding");
                values[k] = valueOf(c);
                if (values[k] < 0) throw std::invalid_argument("bad Base64 character");
            }
        }

        unsigned n = (unsigned(values[0]) << 18) | (unsigned(values[1]) << 12) |
                     (unsigned(values[2]) << 6) | unsigned(values[3]);
        out += char((n >> 16) & 0xFF);
        if (padding < 2) out += char((n >> 8) & 0xFF);
        if (padding < 1) out += char(n & 0xFF);
    }
    return out;
}

}  // namespace p2p
