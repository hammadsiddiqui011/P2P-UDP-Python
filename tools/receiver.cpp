// First experiment: wait for one UDP message on 127.0.0.1:5001.

#include <iostream>
#include <string>

#include "../src/net/UdpSocket.h"

using namespace p2p;

int main() {
    try {
        NetworkSession network;

        // Create a UDP socket and bind it to the receiver address
        UdpSocket receiver;
        receiver.bind("127.0.0.1", 5001);

        std::cout << "UDP receiver is waiting on port 5001..." << std::endl;

        // Wait for a UDP message
        std::string message;
        Address sender;
        UdpSocket::Result result;
        do {
            result = receiver.receiveFrom(message, sender, 1024);
        } while (result == UdpSocket::Result::Timeout || result == UdpSocket::Result::Reset);

        if (result != UdpSocket::Result::Received) {
            std::cout << "Receive failed." << std::endl;
            return 1;
        }

        std::cout << "Message received: " << message << std::endl;
        std::cout << "Sender address: ('" << sender.ip << "', " << sender.port << ")" << std::endl;

        // Close the socket
        receiver.close();
    } catch (const std::exception& error) {
        std::cout << "Network error: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
