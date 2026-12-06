#include "Config.h"

#include <cstdlib>

namespace p2p {

namespace {

int parseInteger(const std::string& text, const std::string& what) {
    char* end = nullptr;
    long value = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end != '\0') throw UsageError(what + " must be an integer: " + text);
    return static_cast<int>(value);
}

double parseReal(const std::string& text, const std::string& what) {
    char* end = nullptr;
    double value = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != '\0') throw UsageError(what + " must be a number: " + text);
    return value;
}

}  // namespace

std::string Config::usage(const std::string& program) {
    return "usage: " + program + " <port> [--ip IP] [--join IP:PORT] [--loss P] [--no-broadcast] [--local]\n"
           "\n"
           "P2P chat and file sharing over UDP\n"
           "\n"
           "  port              my port, 5001 to 5010\n"
           "  --ip IP           my LAN IP address (found automatically if not given)\n"
           "  --join IP:PORT    a running peer (only needed if broadcast is blocked); may be repeated\n"
           "  --loss P          drop this part of received packets, e.g. 0.1 = 10% (for tests)\n"
           "  --no-broadcast    find peers only through --join (no LAN broadcast)\n"
           "  --local           test on one computer only (127.0.0.1, no broadcast)\n";
}

Config Config::fromArguments(int argc, char** argv) {
    Config config;
    bool havePort = false;

    for (int i = 1; i < argc; ++i) {
        std::string argument = argv[i];

        auto needValue = [&](const std::string& option) -> std::string {
            if (i + 1 >= argc) throw UsageError(option + " needs a value");
            return argv[++i];
        };

        if (argument == "-h" || argument == "--help") {
            config.showHelp = true;
        } else if (argument == "--ip") {
            config.ip = needValue(argument);
        } else if (argument == "--join") {
            config.joinIds.push_back(needValue(argument));
        } else if (argument == "--loss") {
            config.loss = parseReal(needValue(argument), "--loss");
            if (config.loss < 0.0 || config.loss >= 1.0) throw UsageError("--loss must be between 0 and 1");
        } else if (argument == "--no-broadcast") {
            config.noBroadcast = true;
        } else if (argument == "--local") {
            config.local = true;
        } else if (!argument.empty() && argument[0] == '-') {
            throw UsageError("unknown option: " + argument);
        } else if (!havePort) {
            int port = parseInteger(argument, "Port");
            if (port < 0 || port > 65535) throw UsageError("Port must be between 5001 and 5010.");
            config.port = static_cast<uint16_t>(port);
            havePort = true;
        } else {
            throw UsageError("unexpected argument: " + argument);
        }
    }

    if (!havePort && !config.showHelp) throw UsageError("the port is required");
    return config;
}

}  // namespace p2p
