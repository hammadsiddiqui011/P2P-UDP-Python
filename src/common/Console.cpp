#include "Console.h"

#include <iostream>
#include <mutex>

namespace p2p {

namespace {
std::mutex& outputLock() {
    static std::mutex lock;
    return lock;
}
}  // namespace

void Console::line(const std::string& text) {
    std::lock_guard<std::mutex> guard(outputLock());
    std::cout << text << std::endl;
}

void Console::event(const std::string& text) {
    std::lock_guard<std::mutex> guard(outputLock());
    std::cout << "\n" << text << "\nYou: " << std::flush;
}

void Console::prompt() {
    std::lock_guard<std::mutex> guard(outputLock());
    std::cout << "You: " << std::flush;
}

}  // namespace p2p
