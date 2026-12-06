// File sharing part of the peer (uses stream 1 of our protocol).
//
//  /share  -> cut a file into chunks, choose 2 peers for every chunk,
//             announce the file to every peer and send each chunk to its holders
//  /files  -> list the shared files
//  /get    -> download a file from several peers in parallel, switching to the
//             other holder if a peer fails
//  new peer -> receives the file list and takes over its share of the chunks
//
// File packets use their own sequence numbers and their own ACK table,
// so they never mix with the chat messages (stream 0).

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../net/UdpSocket.h"
#include "../protocol/Protocol.h"
#include "FileInfo.h"
#include "Identity.h"
#include "Membership.h"

namespace p2p {

class FileSharing {
public:
    FileSharing(UdpSocket& socket, Membership& membership, const Identity& identity, double lossRate);

    // ---- called by PeerNode ----
    void handlePacket(const std::string& sender, const Packet& packet);   // every stream-1 packet
    void resendMissing();                                                 // every 0.2 s
    void welcomeNewPeer(const std::string& peerId);                       // a peer joined

    // ---- commands ----
    void shareFile(const std::string& path);   // /share <path>
    void showFiles();                          // /files
    void startDownload(const std::string& name);   // /get <file> (runs in its own thread)

private:
    // Which pieces of one chunk have arrived
    using PieceKey = std::tuple<std::string, int64_t, MessageType>;   // (file, chunk, message type)

    struct Waiting {
        std::string packet;
        double lastSent = 0;
        int attempts = 1;
    };

    struct FetchResult {
        std::vector<int64_t> missing;                      // chunks that did not arrive
        std::vector<std::pair<std::string, int>> asked;    // peer -> chunks asked from it
        int switches = 0;
    };

    // ---- reliable sending on stream 1 ----
    void sendReliable(const std::string& peerId, MessageType type, const Json& data);
    void waitForAcks(const std::string& peerId = "", double timeout = 0);

    // ---- sending and storing chunks ----
    void sendChunk(const std::string& peerId, const std::string& name, int64_t index, const std::string& chunk,
                   MessageType type = MessageType::StoreChunk);
    void receivePiece(const Json& data, MessageType type, const std::string& sender);
    void serveChunk(const std::string& peerId, const std::string& name, int64_t index);

    // ---- downloading ----
    FetchResult fetchChunks(const std::string& name, const std::vector<int64_t>& needed);
    void downloadFile(const std::string& name);
    void takeShare(const std::string& name);
    void saveResult(const std::string& name, int64_t size, double seconds, const FetchResult& result);

    // ---- helpers ----
    std::string storageFolder() const;
    std::string chunkPath(const std::string& name, int64_t index) const;
    std::vector<std::string> holdersOf(const std::string& name, int64_t index);
    static bool readFile(const std::string& path, std::string& data);
    static bool writeFile(const std::string& path, const std::string& data);
    static std::string formatAsked(const std::vector<std::pair<std::string, int>>& asked);
    static std::string formatList(const std::vector<int64_t>& items);

    UdpSocket& socket_;
    Membership& membership_;
    const Identity& identity_;
    double lossRate_;

    std::mutex lock_;
    std::map<std::string, FileInfo> files_;                         // file name -> information about the file
    std::map<std::string, uint32_t> nextSeq_;                       // peer id -> last seq number used on stream 1
    std::map<std::pair<std::string, uint32_t>, Waiting> waitingAck_;   // (peer id, seq) -> waiting for its ACK
    std::set<std::tuple<std::string, uint32_t, uint32_t>> alreadySeen_;   // (peer id, session, seq) handled
    std::map<std::string, double> lastHeard_;                       // peer id -> last file packet from it
    std::set<std::tuple<std::string, int64_t, std::string>> badChunks_;   // (file, chunk, peer) could not give it
    std::map<PieceKey, std::map<int64_t, std::string>> incoming_;   // pieces collected so far
    std::map<std::pair<std::string, int64_t>, std::string> downloaded_;   // chunks received from other peers
    std::map<std::string, std::shared_ptr<std::mutex>> serving_;    // peer id -> one chunk at a time to that peer
    std::set<std::string> takingShare_;                             // files I am fetching my share of
};

}  // namespace p2p
