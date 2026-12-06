// Command-line options of the peer program.
//
//   p2p_peer <port> [--ip IP] [--join IP:PORT]... [--loss P] [--no-broadcast] [--local]

#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace p2p {

class UsageError : public std::runtime_error {
public:
    explicit UsageError(const std::string& message) : std::runtime_error(message) {}
};

struct Config {
    uint16_t port = 0;                  // my port, 5001 to 5010
    std::string ip;                     // my LAN IP (found automatically if empty)
    std::vector<std::string> joinIds;   // --join: bootstrap peers, only needed if broadcast is blocked
    double loss = 0.0;                  // --loss: drop this part of received packets (for tests)
    bool noBroadcast = false;           // --no-broadcast: find peers only through --join
    bool local = false;                 // --local: test on one computer only (127.0.0.1, no broadcast)
    bool showHelp = false;

    // Throws UsageError with a message when the arguments are wrong
    static Config fromArguments(int argc, char** argv);

    static std::string usage(const std::string& program);
};

}  // namespace p2p
