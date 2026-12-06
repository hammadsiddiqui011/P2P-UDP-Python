// Thread-safe random numbers (random holder choice, simulated loss, session ids).

#pragma once

#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace p2p {

class Random {
public:
    // true with probability p (0.0 to 1.0)
    static bool chance(double p) {
        std::lock_guard<std::mutex> guard(lock());
        return std::uniform_real_distribution<double>(0.0, 1.0)(engine()) < p;
    }

    // One element chosen at random (like random.choice)
    template <typename T>
    static const T& choice(const std::vector<T>& items) {
        if (items.empty()) throw std::out_of_range("choice from an empty list");
        std::lock_guard<std::mutex> guard(lock());
        std::uniform_int_distribution<size_t> pick(0, items.size() - 1);
        return items[pick(engine())];
    }

    // n random lowercase hex characters (uuid4().hex has 32)
    static std::string hex(size_t n) {
        static const char digits[] = "0123456789abcdef";
        std::lock_guard<std::mutex> guard(lock());
        std::uniform_int_distribution<int> pick(0, 15);
        std::string text;
        for (size_t i = 0; i < n; ++i) text += digits[pick(engine())];
        return text;
    }

    // n random bytes (for test files)
    static std::string bytes(size_t n) {
        std::lock_guard<std::mutex> guard(lock());
        std::uniform_int_distribution<int> pick(0, 255);
        std::string data(n, '\0');
        for (size_t i = 0; i < n; ++i) data[i] = static_cast<char>(pick(engine()));
        return data;
    }

private:
    static std::mt19937_64& engine() {
        static std::mt19937_64 generator{std::random_device{}()};
        return generator;
    }

    static std::mutex& lock() {
        static std::mutex mutex;
        return mutex;
    }
};

}  // namespace p2p
