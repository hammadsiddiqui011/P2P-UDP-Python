// Time helpers: seconds as a double, like Python's time.monotonic().

#pragma once

#include <chrono>
#include <ctime>
#include <string>
#include <thread>

namespace p2p {

class Clock {
public:
    // Seconds since an arbitrary start; never goes back
    static double now() {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    static void sleep(double seconds) {
        std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
    }

    // Wall clock time as "HH:MM:SS" (for the results file)
    static std::string timeOfDay() {
        std::time_t t = std::time(nullptr);
        std::tm parts{};
#ifdef _WIN32
        localtime_s(&parts, &t);
#else
        localtime_r(&t, &parts);
#endif
        char text[16];
        std::strftime(text, sizeof(text), "%H:%M:%S", &parts);
        return text;
    }
};

}  // namespace p2p
