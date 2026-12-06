// Send one chat message reliably: the sender retries until the receiver's ACK
// arrives; the receiver ACKs every copy but shows each message only once.
//
//   reliable_demo receive 5002
//   reliable_demo send 5001 5002 "Hello"

#include <iostream>
#include <set>
#include <string>
#include <tuple>

#include "../src/common/Json.h"
#include "../src/common/Random.h"
#include "../src/net/UdpSocket.h"

using namespace p2p;

const std::string HOST = "127.0.0.1";
const double ACK_TIMEOUT = 1.0;
const int MAX_ATTEMPTS = 5;
const int VERSION = 1;

void receiveMode(uint16_t myPort) {
    // Receive chat messages and send acknowledgments
    UdpSocket sock;
    sock.bind(HOST, myPort);

    // Remember messages already delivered
    std::set<std::tuple<std::string, std::string, int64_t>> receivedMessages;

    std::cout << "Receiver started on port " << myPort << std::endl;
    std::cout << "Press Ctrl+C to stop." << std::endl;

    while (true) {
        std::string data;
        Address address;
        UdpSocket::Result result = sock.receiveFrom(data, address, 4096);
        if (result == UdpSocket::Result::Closed) break;
        if (result != UdpSocket::Result::Received) continue;

        std::string session, message;
        int64_t seq;

        try {
            Json packet = Json::parse(data);
            if (!packet.isObject()) continue;
            if (packet.get("version") != Json(VERSION)) continue;
            if (packet.get("type") != Json("CHAT")) continue;

            session = packet.at("session").asString();
            seq = packet.at("seq").asInt();
            message = packet.at("message").asString();
            if (seq < 1) continue;
        } catch (const std::exception&) {
            continue;
        }

        // Identify this message uniquely
        auto messageId = std::make_tuple(address.toId(), session, seq);

        // Display only previously unseen messages
        if (!receivedMessages.count(messageId)) {
            receivedMessages.insert(messageId);
            std::cout << "Received seq=" << seq << ": " << message << std::endl;
        } else {
            std::cout << "Duplicate seq=" << seq << ", not displayed again." << std::endl;
        }

        // Acknowledge even duplicate messages
        Json ack = Json::object();
        ack["version"] = VERSION;
        ack["type"] = "ACK";
        ack["session"] = Random::hex(32);
        ack["ack_session"] = session;
        ack["seq"] = seq;

        sock.sendTo(ack.dump(), address);
        std::cout << "ACK sent for seq=" << seq << std::endl;
    }
}

void sendMode(uint16_t myPort, uint16_t peerPort, const std::string& message) {
    // Send one message reliably using retries
    UdpSocket sock;
    sock.bind(HOST, myPort);
    sock.setReceiveTimeout(ACK_TIMEOUT);

    // Unique identifier for this sender session
    std::string session = Random::hex(32);

    // First message in this experiment
    int64_t seq = 1;

    Json packet = Json::object();
    packet["version"] = VERSION;
    packet["type"] = "CHAT";
    packet["session"] = session;
    packet["seq"] = seq;
    packet["message"] = message;

    Address destination{HOST, peerPort};

    for (int attempt = 1; attempt <= MAX_ATTEMPTS; ++attempt) {
        std::cout << "Sending seq=" << seq << ", attempt=" << attempt << std::endl;
        sock.sendTo(packet.dump(), destination);

        while (true) {
            std::string data;
            Address address;
            UdpSocket::Result result = sock.receiveFrom(data, address, 4096);

            if (result == UdpSocket::Result::Timeout) {
                std::cout << "ACK timeout. Retrying..." << std::endl;
                break;
            }
            if (result != UdpSocket::Result::Received) continue;

            // Ignore replies from other addresses
            if (address != destination) continue;

            try {
                Json ack = Json::parse(data);
                if (!ack.isObject()) continue;

                // Check that ACK matches our message
                if (ack.get("version") == Json(VERSION) && ack.get("type") == Json("ACK") &&
                    ack.get("ack_session") == Json(session) && ack.get("seq") == Json(seq)) {
                    std::cout << "ACK received for seq=" << seq << std::endl;
                    std::cout << "Message delivery confirmed!" << std::endl;
                    return;
                }
            } catch (const JsonError&) {
                continue;
            }
        }
    }

    std::cout << "Delivery not confirmed after retries." << std::endl;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage:" << std::endl;
        std::cout << "  reliable_demo receive 5002" << std::endl;
        std::cout << "  reliable_demo send 5001 5002 \"Hello\"" << std::endl;
        return 0;
    }

    std::string mode = argv[1];

    try {
        NetworkSession network;

        if (mode == "receive" && argc == 3) {
            int myPort = std::stoi(argv[2]);
            if (myPort < 1 || myPort > 65535) throw std::invalid_argument("port");
            receiveMode(static_cast<uint16_t>(myPort));
        } else if (mode == "send" && argc >= 5) {
            int myPort = std::stoi(argv[2]);
            int peerPort = std::stoi(argv[3]);
            if (myPort < 1 || myPort > 65535 || peerPort < 1 || peerPort > 65535 || myPort == peerPort) {
                throw std::invalid_argument("port");
            }

            std::string message = argv[4];
            for (int i = 5; i < argc; ++i) message += std::string(" ") + argv[i];

            sendMode(static_cast<uint16_t>(myPort), static_cast<uint16_t>(peerPort), message);
        } else {
            std::cout << "Invalid arguments." << std::endl;
        }
    } catch (const std::invalid_argument&) {
        std::cout << "Invalid port number." << std::endl;
    } catch (const NetworkError& error) {
        std::cout << "Network error: " << error.what() << std::endl;
    }
    return 0;
}
