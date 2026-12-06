#include "FileInfo.h"

#include <algorithm>

namespace p2p {

Json FileInfo::toJson(bool late) const {
    Json data = Json::object();
    data["name"] = name;
    data["size"] = size;
    data["sha256"] = sha256;
    data["chunk_size"] = chunkSize;

    Json chunkList = Json::array();
    for (const std::string& hash : chunks) chunkList.push(hash);
    data["chunks"] = chunkList;

    Json holderList = Json::array();
    for (const auto& pair : holders) {
        Json ids = Json::array();
        for (const std::string& peerId : pair) ids.push(peerId);
        holderList.push(ids);
    }
    data["holders"] = holderList;

    if (late) data["late"] = true;
    return data;
}

FileInfo FileInfo::fromJson(const Json& data) {
    FileInfo info;
    info.name = data.at("name").asString();
    info.size = data.at("size").asInt();
    info.sha256 = data.at("sha256").asString();
    info.chunkSize = data.at("chunk_size").asInt();

    for (const Json& hash : data.at("chunks").asArray()) info.chunks.push_back(hash.asString());

    for (const Json& pair : data.at("holders").asArray()) {
        std::vector<std::string> ids;
        for (const Json& peerId : pair.asArray()) ids.push_back(peerId.asString());
        info.holders.push_back(ids);
    }

    if (info.holders.size() != info.chunks.size()) throw JsonError("holders and chunks differ in length");
    return info;
}

std::vector<std::vector<std::string>> FileInfo::placeChunks(size_t chunkCount, std::vector<std::string> members) {
    std::sort(members.begin(), members.end());
    size_t n = members.size();

    std::vector<std::vector<std::string>> holders;
    for (size_t i = 0; i < chunkCount; ++i) {
        holders.push_back({members[i % n], members[(i + 1) % n]});
    }
    return holders;
}

bool FileInfo::isSafeName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") return false;
    return name.find('/') == std::string::npos && name.find('\\') == std::string::npos &&
           name.find(':') == std::string::npos;
}

}  // namespace p2p
