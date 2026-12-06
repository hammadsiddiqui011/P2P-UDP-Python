// Simulate UDP packets arriving out of order, and deliver them in order
// with a reorder buffer (the same idea the chat uses).

#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

int main() {
    const std::vector<std::pair<int, std::string>> packets = {
        {1, "Hello"},
        {3, "Good morning"},
        {2, "How are you?"},
        {5, "See you"},
        {4, "I am fine"}};

    int expectedSeq = 1;
    std::map<int, std::string> buffer;

    for (const auto& packet : packets) {
        int seq = packet.first;
        std::cout << "\nPacket arrived: seq=" << seq << std::endl;

        if (seq < expectedSeq) {
            std::cout << "Duplicate or old packet. Ignored." << std::endl;
            continue;
        }

        // Store packet until its turn comes
        buffer[seq] = packet.second;

        // Display all consecutive packets available
        while (buffer.count(expectedSeq)) {
            std::cout << "Delivered seq=" << expectedSeq << ": " << buffer[expectedSeq] << std::endl;
            buffer.erase(expectedSeq);
            ++expectedSeq;
        }

        std::cout << "Waiting for sequence: " << expectedSeq << std::endl;
        std::cout << "Buffered sequences: [";
        bool first = true;
        for (const auto& item : buffer) {
            std::cout << (first ? "" : ", ") << item.first;
            first = false;
        }
        std::cout << "]" << std::endl;
    }

    std::cout << "\nFinal delivery complete." << std::endl;
    return 0;
}
