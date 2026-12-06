// Small file helpers shared by the tools (whole-file read/write, chunk listing).

#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace p2p {

class Files {
public:
    static bool read(const std::filesystem::path& path, std::string& data) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;
        data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return true;
    }

    static bool write(const std::filesystem::path& path, const std::string& data) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        file.write(data.data(), static_cast<std::streamsize>(data.size()));
        return static_cast<bool>(file);
    }

    static bool isFile(const std::filesystem::path& path) {
        std::error_code error;
        return std::filesystem::is_regular_file(path, error);
    }

    // Files named chunk_*.bin in a folder, sorted by name (like sorted(folder.glob("chunk_*.bin")))
    static std::vector<std::filesystem::path> chunkFiles(const std::filesystem::path& folder) {
        std::vector<std::filesystem::path> result;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            std::string name = entry.path().filename().string();
            bool matches = name.size() >= 10 && name.rfind("chunk_", 0) == 0 &&
                           name.compare(name.size() - 4, 4, ".bin") == 0;
            if (matches) result.push_back(entry.path());
        }
        std::sort(result.begin(), result.end());
        return result;
    }
};

}  // namespace p2p
