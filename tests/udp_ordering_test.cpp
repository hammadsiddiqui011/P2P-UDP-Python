// Send 5 numbered UDP messages out of order to port 6000; the receiver
// delivers them in order with a reorder buffer.
//
//   udp_ordering_test receive     (first window)
//   udp_ordering_test send        (second window)

#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../src/common/Clock.h"
#include "../src/common/Json.h"
#include "../src/net/UdpSocket.h"

using namespace p2p;

const std::string HOST = "127.0.0.1";
const uint16_t PORT = 6000;

void receiver() {
    UdpSocket sock;
    sock.bind(HOST, PORT);
    sock.setReceiveTimeout(10);

    int64_t expectedSeq = 1;
    std::map<int64_t, std::string> buffer;

    std::cout << "UDP receiver started on port 6000" << std::endl;

    while (expectedSeq <= 5) {
        std::string data;
        Address address;
        UdpSocket::Result result = sock.receiveFrom(data, address, 4096);

        if (result == UdpSocket::Result::Timeout) {
            std::cout << "Timed out waiting for missing packets." << std::endl;
            break;
        }
        if (result != UdpSocket::Result::Received) continue;

        Json packet = Json::parse(data);
        int64_t seq = packet.at("seq").asInt();
        std::string message = packet.at("message").asString();

        std::cout << "\nArrived: seq=" << seq << ", message=" << message << std::endl;

        if (seq < expectedSeq) {
            std::cout << "Duplicate packet ignored." << std::endl;
            continue;
        }

        buffer[seq] = message;

        while (buffer.count(expectedSeq)) {
            std::cout << "Delivered seq=" << expectedSeq << ": " << buffer[expectedSeq] << std::endl;
            buffer.erase(expectedSeq);
            ++expectedSeq;
        }

        std::cout << "Next expected: " << expectedSeq << std::endl;
        std::cout << "Buffer: [";
        bool first = true;
        for (const auto& item : buffer) {
            std::cout << (first ? "" : ", ") << item.first;
            first = false;
        }
        std::cout << "]" << std::endl;
    }
}

void sender() {
    UdpSocket sock;

    const std::vector<std::pair<int, std::string>> packets = {
        {1, "Hello"},
        {3, "Good morning"},
        {2, "How are you?"},
        {5, "See you"},
        {4, "I am fine"}};

    for (const auto& item : packets) {
        Json packet = Json::object();
        packet["seq"] = item.first;
        packet["message"] = item.second;

        sock.sendTo(packet.dump(), Address{HOST, PORT});
        std::cout << "Sent seq=" << item.first << ": " << item.second << std::endl;

        Clock::sleep(0.5);
    }
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cout << "Usage: udp_ordering_test receive|send" << std::endl;
        return 0;
    }

    try {
        NetworkSession network;
        std::string mode = argv[1];

        if (mode == "receive") receiver();
        else if (mode == "send") sender();
        else std::cout << "Invalid mode." << std::endl;
    } catch (const std::exception& error) {
        std::cout << "Error: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
