// Everything peers know about one shared file (payload of FILE_ANNOUNCE,
// PROTOCOL.md section 6.1).

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../common/Json.h"

namespace p2p {

struct FileInfo {
    std::string name;
    int64_t size = 0;
    std::string sha256;                              // whole file
    int64_t chunkSize = 0;
    std::vector<std::string> chunks;                 // SHA-256 of every chunk
    std::vector<std::vector<std::string>> holders;   // peer ids storing each chunk

    size_t chunkCount() const { return chunks.size(); }

    // JSON form; late = true tells a new peer to take its share
    Json toJson(bool late = false) const;

    // Throws JsonError if a field is missing or has the wrong type
    static FileInfo fromJson(const Json& data);

    // Placement rule: chunk i -> members[i mod n] and members[(i+1) mod n]
    static std::vector<std::vector<std::string>> placeChunks(size_t chunkCount,
                                                             std::vector<std::string> members);

    // A file name we accept from the network: no folders, no ".."
    static bool isSafeName(const std::string& name);
};

}  // namespace p2p
