// P2P group chat and file sharing over UDP - peer program.
//
//   p2p_peer 5001                       (one peer per laptop, LAN broadcast)
//   p2p_peer 5001 --join 192.168.1.5:5001
//   p2p_peer 5002 --local               (several peers on one computer)

#include <cstdlib>
#include <iostream>

#include "net/UdpSocket.h"
#include "peer/Config.h"
#include "peer/PeerNode.h"
#include "peer/Settings.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>
#endif

namespace {

p2p::PeerNode* runningPeer = nullptr;

// Ctrl+C is a normal exit, like /quit: the other peers get LEAVE.
// Closing the window or killing the process is a crash (no LEAVE).
#ifdef _WIN32
BOOL WINAPI onConsoleEvent(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        if (runningPeer) runningPeer->leaveGroup();
        std::cout << "\nPeer closed." << std::endl;
        std::_Exit(0);
    }
    return FALSE;   // window closed: let Windows end the process (a crash for the others)
}

void installCtrlC() {
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
    // Show and read chat text as UTF-8
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
}
#else
void onInterrupt(int) {
    // Nothing else here: reading the next command fails, and the
    // command loop then leaves the group normally.
}

void installCtrlC() {
    struct sigaction action {};
    action.sa_handler = onInterrupt;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;   // no SA_RESTART: the blocked read returns
    sigaction(SIGINT, &action, nullptr);
}
#endif

}  // namespace

int main(int argc, char** argv) {
    p2p::Config config;

    try {
        config = p2p::Config::fromArguments(argc, argv);
    } catch (const p2p::UsageError& error) {
        std::cerr << p2p::Config::usage(argv[0]) << "\nerror: " << error.what() << std::endl;
        return 2;
    }

    if (config.showHelp) {
        std::cout << p2p::Config::usage(argv[0]);
        return 0;
    }

    if (config.port < p2p::settings::FIRST_PORT || config.port > p2p::settings::LAST_PORT) {
        std::cout << "Port must be between 5001 and 5010." << std::endl;
        return 1;
    }

    int exitCode = 0;
    try {
        p2p::NetworkSession network;
        p2p::PeerNode peer(config);
        runningPeer = &peer;
        installCtrlC();

        exitCode = peer.run();

        // Downloads and chunk transfers run in their own threads and may still
        // be busy; end the process here instead of waiting for them.
        std::cout.flush();
        std::_Exit(exitCode);
    } catch (const std::exception& error) {
        std::cout << "Error: " << error.what() << std::endl;
        exitCode = 1;
    }

    return exitCode;
}
