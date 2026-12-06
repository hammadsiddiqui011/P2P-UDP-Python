// First experiment: send one UDP message to 127.0.0.1:5001.
// Run receiver first, then sender.

#include <iostream>
#include <string>

#include "../src/net/UdpSocket.h"

using namespace p2p;

int main() {
    // Receiver IP address and port
    const Address receiver{"127.0.0.1", 5001};

    try {
        NetworkSession network;

        // Create UDP socket
        UdpSocket sender;

        // Prepare message
        std::string message = "Hello from C++ UDP Sender!";

        // Send message
        sender.sendTo(message, receiver);

        std::cout << "Message sent: " << message << std::endl;

        // Close socket
        sender.close();
    } catch (const std::exception& error) {
        std::cout << "Network error: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
