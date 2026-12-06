// Self-test of the building blocks: packet header, JSON, SHA-256, Base64,
// peer ids and the chunk placement rule.  Run: build/protocol_test

#include <iostream>
#include <set>
#include <string>

#include "../src/common/Base64.h"
#include "../src/common/Json.h"
#include "../src/common/Sha256.h"
#include "../src/net/Address.h"
#include "../src/peer/FileInfo.h"
#include "../src/protocol/Protocol.h"

using namespace p2p;

static int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::cout << "FAILED line " << __LINE__ << ": " #condition << "\n"; \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

static std::string hexBytes(const std::string& bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (unsigned char c : bytes) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

int main() {
    // ---- packet header (same test as the original protocol self-test) ----
    Json hi = Json::object();
    hi["text"] = "hi";
    std::string packet = PacketCodec::make(MessageType::Chat, 1234, 7, hi, true);
    std::cout << "Packet bytes: " << hexBytes(packet) << std::endl;
    std::cout << "Header size: " << protocol::HEADER_SIZE << std::endl;

    // Exact bytes: version 1, type 16, flags 1, stream 0, session 1234, seq 7, length 14
    CHECK(hexBytes(packet.substr(0, 14)) == "01100100000004d200000007000e");
    CHECK(packet.substr(14) == "{\"text\": \"hi\"}");

    auto result = PacketCodec::read(packet);
    CHECK(result.has_value());
    CHECK(result->type == MessageType::Chat);
    CHECK(result->reliable);
    CHECK(result->stream == 0);
    CHECK(result->session == 1234);
    CHECK(result->seq == 7);
    CHECK(result->data.at("text").asString() == "hi");

    CHECK(!PacketCodec::read(packet.substr(0, packet.size() - 1)));   // broken length is rejected
    CHECK(!PacketCodec::read(packet.substr(0, 10)));                   // too short
    std::string otherVersion = packet;
    otherVersion[0] = 2;
    CHECK(!PacketCodec::read(otherVersion));                           // other version is rejected

    std::string empty = PacketCodec::make(MessageType::Ack, 1, 5, Json(), false, protocol::FILE_STREAM);
    CHECK(empty.size() == 14);
    auto emptyRead = PacketCodec::read(empty);
    CHECK(emptyRead && emptyRead->stream == 1 && emptyRead->data.isObject() && emptyRead->data.size() == 0);

    // ---- JSON: same text as Python json.dumps ----
    Json chat = Json::object();
    chat["version"] = 1;
    chat["type"] = "CHAT";
    chat["seq"] = 3;
    chat["message"] = "a\"b\\c\n\xc3\xa9\xf0\x9f\x98\x80";   // é and an emoji
    CHECK(chat.dump() ==
          "{\"version\": 1, \"type\": \"CHAT\", \"seq\": 3, \"message\": \"a\\\"b\\\\c\\n\\u00e9\\ud83d\\ude00\"}");
    CHECK(Json::parse(chat.dump()) == chat);
    CHECK(Json::parse("[1, 2.5, true, null, \"x\"]").dump() == "[1, 2.5, true, null, \"x\"]");
    CHECK(Json::parse("{\"a\": []}").dump(4) == "{\n    \"a\": []\n}");

    bool threw = false;
    try {
        Json::parse("{\"a\": }");
    } catch (const JsonError&) {
        threw = true;
    }
    CHECK(threw);

    // ---- SHA-256 known answers ----
    CHECK(Sha256::hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::hash(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // ---- Base64 ----
    CHECK(Base64::encode("") == "");
    CHECK(Base64::encode("f") == "Zg==");
    CHECK(Base64::encode("fo") == "Zm8=");
    CHECK(Base64::encode("foobar") == "Zm9vYmFy");
    std::string binary;
    for (int i = 0; i < 256; ++i) binary += static_cast<char>(i);
    CHECK(Base64::decode(Base64::encode(binary)) == binary);

    // ---- peer ids ----
    Address address = Address::fromId("192.168.1.5:5001");
    CHECK(address.ip == "192.168.1.5" && address.port == 5001);
    CHECK(address.toId() == "192.168.1.5:5001");

    // ---- placement rule: 2 different holders per chunk, nobody has every chunk ----
    auto holders = FileInfo::placeChunks(10, {"10.0.0.4:5001", "10.0.0.2:5001", "10.0.0.3:5001", "10.0.0.1:5001"});
    CHECK(holders.size() == 10);
    CHECK(holders[0][0] == "10.0.0.1:5001" && holders[0][1] == "10.0.0.2:5001");
    CHECK(holders[3][0] == "10.0.0.4:5001" && holders[3][1] == "10.0.0.1:5001");
    for (const auto& pair : holders) CHECK(pair[0] != pair[1]);
    std::set<std::string> holdsChunk0(holders[0].begin(), holders[0].end());
    CHECK(holdsChunk0.size() == 2);

    CHECK(FileInfo::isSafeName("video.mp4"));
    CHECK(!FileInfo::isSafeName("../secret"));
    CHECK(!FileInfo::isSafeName("a/b"));

    if (failures == 0) {
        std::cout << "protocol test passed" << std::endl;
        return 0;
    }
    std::cout << failures << " check(s) failed" << std::endl;
    return 1;
}
