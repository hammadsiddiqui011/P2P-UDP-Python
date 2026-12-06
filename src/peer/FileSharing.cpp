#include "FileSharing.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "../common/Base64.h"
#include "../common/Clock.h"
#include "../common/Console.h"
#include "../common/Random.h"
#include "../common/Sha256.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace p2p {

FileSharing::FileSharing(UdpSocket& socket, Membership& membership, const Identity& identity, double lossRate)
    : socket_(socket), membership_(membership), identity_(identity), lossRate_(lossRate) {
    std::error_code ignored;
    fs::create_directories(storageFolder(), ignored);
}

// ---------------- helpers ----------------

std::string FileSharing::storageFolder() const {
    // Folder where this peer keeps its chunks, e.g. storage_5001
    return "storage_" + std::to_string(identity_.myPort);
}

std::string FileSharing::chunkPath(const std::string& name, int64_t index) const {
    return (fs::path(storageFolder()) / (name + ".chunk" + std::to_string(index))).string();
}

std::vector<std::string> FileSharing::holdersOf(const std::string& name, int64_t index) {
    std::lock_guard<std::mutex> guard(lock_);
    auto it = files_.find(name);
    if (it == files_.end() || index < 0 || static_cast<size_t>(index) >= it->second.holders.size()) return {};
    return it->second.holders[static_cast<size_t>(index)];
}

bool FileSharing::readFile(const std::string& path, std::string& data) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool FileSharing::writeFile(const std::string& path, const std::string& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}

// Same look as a Python dict: {'192.168.1.5:5001': 10, '192.168.1.7:5001': 9}
std::string FileSharing::formatAsked(const std::vector<std::pair<std::string, int>>& asked) {
    std::string text = "{";
    for (size_t i = 0; i < asked.size(); ++i) {
        if (i > 0) text += ", ";
        text += "'" + asked[i].first + "': " + std::to_string(asked[i].second);
    }
    return text + "}";
}

std::string FileSharing::formatList(const std::vector<int64_t>& items) {
    std::string text = "[";
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) text += ", ";
        text += std::to_string(items[i]);
    }
    return text + "]";
}

// ---------------- reliable sending on stream 1 ----------------

void FileSharing::sendReliable(const std::string& peerId, MessageType type, const Json& data) {
    std::string packet;
    {
        std::lock_guard<std::mutex> guard(lock_);
        uint32_t seq = ++nextSeq_[peerId];

        packet = PacketCodec::make(type, identity_.sessionNumber, seq, data, true, protocol::FILE_STREAM);
        waitingAck_[{peerId, seq}] = Waiting{packet, Clock::now(), 1};
    }

    try {
        socket_.sendTo(packet, Address::fromId(peerId));
    } catch (const std::exception&) {
        // resendMissing() will try again
    }
}

void FileSharing::resendMissing() {
    // Send again every file packet whose ACK did not come back in time
    double now = Clock::now();
    std::vector<std::pair<std::string, std::string>> toResend;

    {
        std::lock_guard<std::mutex> guard(lock_);
        for (auto it = waitingAck_.begin(); it != waitingAck_.end();) {
            Waiting& record = it->second;

            if (now - record.lastSent < settings::FILE_ACK_TIMEOUT) {
                ++it;
                continue;
            }

            if (record.attempts >= settings::FILE_MAX_ATTEMPTS) {
                it = waitingAck_.erase(it);   // give up on this packet
                continue;
            }

            record.attempts += 1;
            record.lastSent = now;
            toResend.emplace_back(it->first.first, record.packet);
            ++it;
        }
    }

    for (const auto& item : toResend) {
        try {
            socket_.sendTo(item.second, Address::fromId(item.first));
        } catch (const std::exception&) {
        }
    }
}

void FileSharing::waitForAcks(const std::string& peerId, double timeout) {
    // Wait until our packets (to one peer, or to everyone) are acknowledged
    if (timeout <= 0) timeout = settings::WAIT_FOR_ACKS_TIMEOUT;
    double deadline = Clock::now() + timeout;

    while (Clock::now() < deadline) {
        int stillWaiting = 0;
        {
            std::lock_guard<std::mutex> guard(lock_);
            for (const auto& item : waitingAck_) {
                if (peerId.empty() || item.first.first == peerId) ++stillWaiting;
            }
        }

        if (stillWaiting == 0) return;
        Clock::sleep(0.01);
    }
}

// ---------------- receiving on stream 1 ----------------

void FileSharing::handlePacket(const std::string& sender, const Packet& packet) {
    {
        // Any file packet from this peer shows that it is still alive
        std::lock_guard<std::mutex> guard(lock_);
        lastHeard_[sender] = Clock::now();

        // An ACK: the other peer got our packet, stop waiting for it
        if (packet.type == MessageType::Ack) {
            waitingAck_.erase({sender, packet.seq});
            return;
        }
    }

    // Always send an ACK, even for a duplicate (our first ACK may have been lost)
    try {
        socket_.sendTo(PacketCodec::make(MessageType::Ack, identity_.sessionNumber, packet.seq, Json(), false,
                                         protocol::FILE_STREAM),
                       Address::fromId(sender));
    } catch (const std::exception&) {
    }

    {
        // Ignore a packet we already handled (a duplicate)
        std::lock_guard<std::mutex> guard(lock_);
        auto key = std::make_tuple(sender, packet.session, packet.seq);
        if (alreadySeen_.count(key)) return;
        alreadySeen_.insert(key);
    }

    const Json& data = packet.data;

    try {
        switch (packet.type) {
            case MessageType::FileAnnounce: {
                FileInfo info = FileInfo::fromJson(data);
                if (!FileInfo::isSafeName(info.name)) return;

                {
                    std::lock_guard<std::mutex> guard(lock_);
                    if (files_.count(info.name)) return;   // we already know this file
                    files_[info.name] = info;
                }

                Console::event("New shared file: " + info.name + " (" + std::to_string(info.size) + " bytes, " +
                               std::to_string(info.chunkCount()) + " chunks)");

                // I joined after this file was shared, so I take my share of it
                Json late = data.get("late");
                if (late.isBool() && late.asBool()) {
                    std::thread(&FileSharing::takeShare, this, info.name).detach();
                }
                break;
            }

            case MessageType::HaveChunk: {
                // Another peer now stores this chunk: add it to the holders
                std::string name = data.at("file").asString();
                int64_t chunk = data.at("chunk").asInt();

                std::lock_guard<std::mutex> guard(lock_);
                auto it = files_.find(name);
                if (it != files_.end() && chunk >= 0 && static_cast<size_t>(chunk) < it->second.holders.size()) {
                    auto& holders = it->second.holders[static_cast<size_t>(chunk)];
                    if (std::find(holders.begin(), holders.end(), sender) == holders.end()) holders.push_back(sender);
                }
                break;
            }

            case MessageType::StoreChunk:
                receivePiece(data, MessageType::StoreChunk, sender);
                break;

            case MessageType::ChunkData:
                receivePiece(data, MessageType::ChunkData, sender);
                break;

            case MessageType::ChunkError: {
                // The peer does not have the chunk we asked for
                std::lock_guard<std::mutex> guard(lock_);
                badChunks_.insert({data.at("file").asString(), data.at("chunk").asInt(), sender});
                break;
            }

            case MessageType::ChunkRequest: {
                // Send it from a new thread, so this peer can keep receiving
                std::string name = data.at("file").asString();
                int64_t chunk = data.at("chunk").asInt();
                std::thread(&FileSharing::serveChunk, this, sender, name, chunk).detach();
                break;
            }

            default:
                break;
        }
    } catch (const std::exception&) {
        // a field is missing or has the wrong type: ignore the packet
    }
}

// ---------------- commands ----------------

void FileSharing::shareFile(const std::string& path) {
    std::string fileData;
    std::error_code error;
    if (!fs::is_regular_file(path, error) || !readFile(path, fileData)) {
        Console::line("File not found: " + path);
        return;
    }

    std::string name = fs::path(path).filename().string();
    std::vector<std::string> peerIds = membership_.ids();

    // 1. Cut the file into chunks
    std::vector<std::string> chunks;
    for (size_t start = 0; start < fileData.size(); start += settings::CHUNK_SIZE) {
        chunks.push_back(fileData.substr(start, settings::CHUNK_SIZE));
    }

    // 2. Placement rule: chunk i -> peer (i mod n) and peer ((i+1) mod n)
    std::vector<std::string> allPeers = peerIds;
    allPeers.push_back(identity_.myId);

    // 3. Information about the file
    FileInfo info;
    info.name = name;
    info.size = static_cast<int64_t>(fileData.size());
    info.sha256 = Sha256::hash(fileData);
    info.chunkSize = static_cast<int64_t>(settings::CHUNK_SIZE);
    for (const std::string& chunk : chunks) info.chunks.push_back(Sha256::hash(chunk));
    info.holders = FileInfo::placeChunks(chunks.size(), allPeers);

    {
        std::lock_guard<std::mutex> guard(lock_);
        files_[name] = info;
    }

    // 4. Keep the chunks that the rule gives to me
    for (size_t i = 0; i < chunks.size(); ++i) {
        const auto& holders = info.holders[i];
        if (std::find(holders.begin(), holders.end(), identity_.myId) != holders.end()) {
            writeFile(chunkPath(name, static_cast<int64_t>(i)), chunks[i]);
        }
    }

    // 5. Tell every peer about the file
    Json announce = info.toJson();
    for (const std::string& peerId : peerIds) sendReliable(peerId, MessageType::FileAnnounce, announce);

    // 6. Send every chunk to its holders (each chunk goes to 2 peers)
    waitForAcks();   // first make sure everyone got the announcement

    int sent = 0;
    for (size_t i = 0; i < chunks.size(); ++i) {
        for (const std::string& peerId : info.holders[i]) {
            if (peerId != identity_.myId) {
                sendChunk(peerId, name, static_cast<int64_t>(i), chunks[i]);
                ++sent;
            }
        }
    }

    Console::line("Shared " + name + ": " + std::to_string(chunks.size()) + " chunks, announced to " +
                  std::to_string(peerIds.size()) + " peer(s), sent " + std::to_string(sent) + " chunk copies.");
}

void FileSharing::showFiles() {
    // /files: list shared files and how many chunks each peer should store
    std::lock_guard<std::mutex> guard(lock_);

    if (files_.empty()) {
        Console::line("No shared files yet.");
        return;
    }

    for (const auto& item : files_) {
        const FileInfo& info = item.second;
        Console::line(info.name + ": " + std::to_string(info.size) + " bytes, " + std::to_string(info.chunkCount()) +
                      " chunks");

        std::map<std::string, int> count;
        for (const auto& pair : info.holders) {
            for (const std::string& peerId : pair) count[peerId] += 1;
        }

        for (const auto& entry : count) {
            Console::line("   peer " + entry.first + " stores " + std::to_string(entry.second) + " chunks");
        }
    }
}

void FileSharing::startDownload(const std::string& name) {
    std::thread(&FileSharing::downloadFile, this, name).detach();
}

// ---------------- sending and storing chunks ----------------

void FileSharing::sendChunk(const std::string& peerId, const std::string& name, int64_t index,
                            const std::string& chunk, MessageType type) {
    // Cut the chunk into small pieces that fit in one UDP packet
    std::vector<std::string> pieces;
    for (size_t start = 0; start < chunk.size(); start += settings::PIECE_SIZE) {
        pieces.push_back(chunk.substr(start, settings::PIECE_SIZE));
    }

    for (size_t number = 0; number < pieces.size(); ++number) {
        Json data = Json::object();
        data["file"] = name;
        data["chunk"] = index;
        data["piece"] = static_cast<int64_t>(number);
        data["total_pieces"] = static_cast<int64_t>(pieces.size());
        data["data"] = Base64::encode(pieces[number]);
        sendReliable(peerId, type, data);
    }

    // Wait until this chunk has arrived before sending the next one,
    // so we do not flood the other peer with thousands of packets at once
    waitForAcks(peerId);
}

void FileSharing::receivePiece(const Json& data, MessageType type, const std::string& sender) {
    // Collect the pieces of a chunk. When it is complete, check it and save it.
    std::string name = data.at("file").asString();
    int64_t index = data.at("chunk").asInt();
    int64_t piece = data.at("piece").asInt();
    int64_t totalPieces = data.at("total_pieces").asInt();
    std::string bytes = Base64::decode(data.at("data").asString());

    if (!FileInfo::isSafeName(name)) return;

    std::map<int64_t, std::string> pieces;
    FileInfo info;
    bool known = false;
    {
        std::lock_guard<std::mutex> guard(lock_);
        PieceKey key{name, index, type};
        auto& collected = incoming_[key];
        collected[piece] = bytes;

        // Not all pieces yet: wait for more
        if (static_cast<int64_t>(collected.size()) < totalPieces) return;

        pieces = std::move(collected);
        incoming_.erase(key);

        auto it = files_.find(name);
        if (it != files_.end()) {
            info = it->second;
            known = true;
        }
    }

    // Join the pieces in the right order
    std::string chunk;
    for (int64_t number = 0; number < totalPieces; ++number) {
        auto it = pieces.find(number);
        if (it == pieces.end()) return;
        chunk += it->second;
    }

    // Check the fingerprint before saving
    bool good = known && index >= 0 && static_cast<size_t>(index) < info.chunks.size() &&
                Sha256::hash(chunk) == info.chunks[static_cast<size_t>(index)];
    if (!good) {
        if (type == MessageType::ChunkData) {
            std::lock_guard<std::mutex> guard(lock_);
            badChunks_.insert({name, index, sender});   // ask the other holder
        }
        Console::event("Chunk " + std::to_string(index) + " of " + name + " is damaged, not saved.");
        return;
    }

    if (type == MessageType::ChunkData) {
        std::lock_guard<std::mutex> guard(lock_);
        downloaded_[{name, index}] = chunk;
        return;
    }

    writeFile(chunkPath(name, index), chunk);

    // When all my chunks of this file are stored, tell the user
    int myTotal = 0;
    for (const auto& pair : info.holders) {
        if (std::find(pair.begin(), pair.end(), identity_.myId) != pair.end()) ++myTotal;
    }

    int stored = 0;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(storageFolder(), error)) {
        if (entry.path().filename().string().rfind(name + ".chunk", 0) == 0) ++stored;
    }

    if (stored == myTotal) {
        Console::event("Stored all " + std::to_string(stored) + " of my chunks of " + name + " (SHA-256 checked).");
    }
}

void FileSharing::serveChunk(const std::string& peerId, const std::string& name, int64_t index) {
    // Another peer asked me for a chunk: send it, or say I do not have it
    std::shared_ptr<std::mutex> peerLock;
    {
        std::lock_guard<std::mutex> guard(lock_);
        auto& slot = serving_[peerId];
        if (!slot) slot = std::make_shared<std::mutex>();
        peerLock = slot;
    }

    std::lock_guard<std::mutex> oneAtATime(*peerLock);

    std::string chunk;
    std::error_code error;
    if (FileInfo::isSafeName(name) && fs::is_regular_file(chunkPath(name, index), error) &&
        readFile(chunkPath(name, index), chunk)) {
        sendChunk(peerId, name, index, chunk, MessageType::ChunkData);
    } else {
        Json data = Json::object();
        data["file"] = name;
        data["chunk"] = index;
        sendReliable(peerId, MessageType::ChunkError, data);
    }
}

// ---------------- fault tolerance during a download ----------------

FileSharing::FetchResult FileSharing::fetchChunks(const std::string& name, const std::vector<int64_t>& needed) {
    // Ask holders for the chunks in `needed` and wait for them.
    // If a holder crashes, leaves, says CHUNK_ERROR or sends a damaged chunk,
    // the same chunk is asked again from another holder of that chunk.
    FetchResult result;
    std::map<int64_t, std::pair<std::string, double>> current;   // chunk -> (peer I asked, time I asked)
    double startTime = Clock::now();

    auto ask = [&](int64_t i, const std::string& peerId) {
        {
            std::lock_guard<std::mutex> guard(lock_);
            badChunks_.erase({name, i, peerId});
        }
        current[i] = {peerId, Clock::now()};

        auto entry = std::find_if(result.asked.begin(), result.asked.end(),
                                  [&](const std::pair<std::string, int>& item) { return item.first == peerId; });
        if (entry == result.asked.end()) result.asked.emplace_back(peerId, 1);
        else entry->second += 1;

        Json data = Json::object();
        data["file"] = name;
        data["chunk"] = i;
        sendReliable(peerId, MessageType::ChunkRequest, data);
    };

    // 1. Ask for every chunk, from one of its holders (chosen at random)
    for (int64_t i : needed) {
        std::vector<std::string> options, alive;
        for (const std::string& peerId : holdersOf(name, i)) {
            if (peerId == identity_.myId) continue;
            options.push_back(peerId);
            if (membership_.isActive(peerId)) alive.push_back(peerId);
        }

        if (!alive.empty()) ask(i, Random::choice(alive));
        else if (!options.empty()) ask(i, Random::choice(options));
        else current[i] = {"", Clock::now()};   // no holder known: looked at again below
    }

    // 2. Wait for the chunks. Switch to another holder when one fails.
    while (true) {
        std::vector<int64_t> waiting;
        {
            std::lock_guard<std::mutex> guard(lock_);
            for (int64_t i : needed) {
                if (!downloaded_.count({name, i})) waiting.push_back(i);
            }
        }

        if (waiting.empty()) return result;

        if (Clock::now() - startTime > settings::DOWNLOAD_TIMEOUT) {
            result.missing = waiting;
            return result;
        }

        double now = Clock::now();

        for (int64_t i : waiting) {
            std::string peerId = current[i].first;
            double askedAt = current[i].second;

            bool saidNo, gone;
            double heard;
            {
                std::lock_guard<std::mutex> guard(lock_);
                saidNo = badChunks_.count({name, i, peerId}) > 0;
                auto it = lastHeard_.find(peerId);
                heard = it == lastHeard_.end() ? 0.0 : it->second;
            }
            gone = !membership_.isActive(peerId);   // peer left or crashed
            bool stuck = now - std::max(askedAt, heard) > settings::STUCK_TIMEOUT;

            if (!saidNo && !gone && !stuck) continue;

            // Other holders of this chunk that are still alive
            std::vector<std::string> others;
            for (const std::string& p : holdersOf(name, i)) {
                if (p != identity_.myId && p != peerId && membership_.isActive(p)) others.push_back(p);
            }

            std::string newPeer;
            if (!others.empty()) newPeer = Random::choice(others);
            else if (stuck && !gone) newPeer = peerId;   // no other copy alive: ask the same peer again
            else continue;                               // no holder can give this chunk now, keep waiting

            if (!peerId.empty()) {
                std::string reason = saidNo ? "could not give" : gone ? "is down, could not finish" : "is not sending";
                if (newPeer == peerId) {
                    Console::event("Peer " + peerId + " " + reason + " chunk " + std::to_string(i) +
                                   ", asking it again.");
                } else {
                    Console::event("Peer " + peerId + " " + reason + " chunk " + std::to_string(i) +
                                   ", asking peer " + newPeer + " instead.");
                }
                result.switches += 1;
            }

            ask(i, newPeer);
        }

        Clock::sleep(0.1);
    }
}

void FileSharing::downloadFile(const std::string& name) {
    // /get <file>: collect all chunks and rebuild the file
    FileInfo info;
    {
        std::lock_guard<std::mutex> guard(lock_);
        auto it = files_.find(name);
        if (it == files_.end()) {
            Console::line("Unknown file: " + name);
            return;
        }
        info = it->second;
    }

    size_t total = info.chunkCount();
    double startTime = Clock::now();
    std::error_code error;

    std::vector<int64_t> needed;
    for (size_t i = 0; i < total; ++i) {
        if (!fs::is_regular_file(chunkPath(name, static_cast<int64_t>(i)), error)) {
            needed.push_back(static_cast<int64_t>(i));
        }
    }

    FetchResult result = fetchChunks(name, needed);

    if (!result.missing.empty()) {
        Console::event("Download failed: chunks " + formatList(result.missing) + " did not arrive.");
        return;
    }

    // 3. Put the file together: my own chunks + the chunks that arrived
    std::string fileData;
    for (size_t i = 0; i < total; ++i) {
        int64_t index = static_cast<int64_t>(i);
        std::string chunk;
        if (readFile(chunkPath(name, index), chunk)) {
            fileData += chunk;
        } else {
            std::lock_guard<std::mutex> guard(lock_);
            fileData += downloaded_[{name, index}];
            downloaded_.erase({name, index});
        }
    }

    // 4. Check the fingerprint of the whole file, then save it
    if (Sha256::hash(fileData) != info.sha256) {
        Console::event("Download failed: the file is damaged.");
        return;
    }

    std::string folder = "downloads_" + std::to_string(identity_.myPort);
    fs::create_directories(folder, error);
    writeFile((fs::path(folder) / name).string(), fileData);

    double seconds = Clock::now() - startTime;
    char secondsText[32];
    std::snprintf(secondsText, sizeof(secondsText), "%.1f", seconds);

    Console::event("Downloaded " + name + " in " + secondsText + " s, SHA-256 OK.\n" +
                   "Chunks asked from peers: " + formatAsked(result.asked) +
                   ", holder switches: " + std::to_string(result.switches));
    saveResult(name, info.size, seconds, result);
}

// ---------------- a new peer gets the file list and takes its share ----------------

void FileSharing::welcomeNewPeer(const std::string& peerId) {
    // Send the new peer every file we know
    std::vector<Json> known;
    {
        std::lock_guard<std::mutex> guard(lock_);
        for (const auto& item : files_) known.push_back(item.second.toJson(true));   // late: take your share
    }

    for (const Json& info : known) sendReliable(peerId, MessageType::FileAnnounce, info);
}

void FileSharing::takeShare(const std::string& name) {
    // I joined late: fetch the chunks the placement rule gives me, store them,
    // and tell every peer with HAVE_CHUNK
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (takingShare_.count(name)) return;
        takingShare_.insert(name);
    }

    Clock::sleep(settings::NEW_PEER_WAIT);   // wait a moment so I know every peer in the group

    size_t chunkCount;
    {
        std::lock_guard<std::mutex> guard(lock_);
        chunkCount = files_[name].chunkCount();
    }

    std::vector<std::string> members = membership_.ids();
    members.push_back(identity_.myId);
    std::sort(members.begin(), members.end());
    size_t n = members.size();
    size_t k = static_cast<size_t>(std::find(members.begin(), members.end(), identity_.myId) - members.begin());

    // Rule from PROTOCOL.md: new peer at position k takes every chunk i with i mod n == k
    std::vector<int64_t> mine;
    std::error_code error;
    for (size_t i = 0; i < chunkCount; ++i) {
        if (i % n == k && !fs::is_regular_file(chunkPath(name, static_cast<int64_t>(i)), error)) {
            mine.push_back(static_cast<int64_t>(i));
        }
    }

    Console::event("I am peer " + std::to_string(k + 1) + " of " + std::to_string(n) + ": fetching my share of " +
                   name + " (" + std::to_string(mine.size()) + " chunks).");

    FetchResult result = fetchChunks(name, mine);

    int stored = 0;
    for (int64_t i : mine) {
        std::string chunk;
        {
            std::lock_guard<std::mutex> guard(lock_);
            auto it = downloaded_.find({name, i});
            if (it == downloaded_.end()) continue;
            chunk = it->second;
            downloaded_.erase(it);
        }

        writeFile(chunkPath(name, i), chunk);
        ++stored;

        {
            std::lock_guard<std::mutex> guard(lock_);
            auto& holders = files_[name].holders[static_cast<size_t>(i)];
            if (std::find(holders.begin(), holders.end(), identity_.myId) == holders.end()) {
                holders.push_back(identity_.myId);
            }
        }

        // Tell every peer that I now hold this chunk
        Json data = Json::object();
        data["file"] = name;
        data["chunk"] = i;
        for (const std::string& peerId : membership_.ids()) sendReliable(peerId, MessageType::HaveChunk, data);
    }

    std::string text = "Took my share of " + name + ": stored " + std::to_string(stored) +
                       " chunks (SHA-256 checked), sent HAVE_CHUNK to " + std::to_string(membership_.count()) +
                       " peer(s). Asked: " + formatAsked(result.asked);
    if (!result.missing.empty()) text += "\nCould not get chunks " + formatList(result.missing) + ".";
    Console::event(text);
}

// ---------------- measurements for the report ----------------

void FileSharing::saveResult(const std::string& name, int64_t size, double seconds, const FetchResult& result) {
    // Add one line per finished download to results_<port>.csv
    std::string path = "results_" + std::to_string(identity_.myPort) + ".csv";
    std::error_code error;
    bool newFile = !fs::exists(path, error);

    std::ofstream file(path, std::ios::app);
    if (!file) return;

    if (newFile) file << "time,file,size_bytes,seconds,mbit_per_s,sources,switches,loss\n";

    double mbit = seconds > 0 ? static_cast<double>(size) * 8 / seconds / 1000000 : 0;
    char line[512];
    std::snprintf(line, sizeof(line), "%s,%s,%lld,%.2f,%.2f,%zu,%d,%g\n", Clock::timeOfDay().c_str(), name.c_str(),
                  static_cast<long long>(size), seconds, mbit, result.asked.size(), result.switches, lossRate_);
    file << line;
}

}  // namespace p2p
