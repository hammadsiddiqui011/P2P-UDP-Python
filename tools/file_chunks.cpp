// Split a file into 4 KB chunks in the folder chunks/ and print each chunk's SHA-256.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/common/Files.h"
#include "../src/common/Sha256.h"

using namespace p2p;
namespace fs = std::filesystem;

const size_t CHUNK_SIZE = 4096;

void splitFile(const std::string& filename) {
    // Split a file into smaller chunks
    if (!Files::isFile(filename)) {
        std::cout << "File not found." << std::endl;
        return;
    }

    fs::path outputFolder = "chunks";
    fs::create_directories(outputFolder);

    std::ifstream file(filename, std::ios::binary);
    int chunkNumber = 0;
    std::string data(CHUNK_SIZE, '\0');

    while (true) {
        file.read(&data[0], static_cast<std::streamsize>(CHUNK_SIZE));
        size_t length = static_cast<size_t>(file.gcount());
        if (length == 0) break;

        std::string chunk = data.substr(0, length);

        char chunkName[32];
        std::snprintf(chunkName, sizeof(chunkName), "chunk_%04d.bin", chunkNumber);
        Files::write(outputFolder / chunkName, chunk);

        std::cout << "Chunk " << chunkNumber << ": " << length << " bytes, SHA256=" << Sha256::hash(chunk)
                  << std::endl;

        ++chunkNumber;
    }

    std::cout << "Total chunks created: " << chunkNumber << std::endl;
}

int main() {
    std::cout << "Enter file name: " << std::flush;
    std::string filename;
    std::getline(std::cin, filename);

    // remove spaces at both ends
    size_t first = filename.find_first_not_of(" \t\r");
    size_t last = filename.find_last_not_of(" \t\r");
    filename = first == std::string::npos ? "" : filename.substr(first, last - first + 1);

    splitFile(filename);
    return 0;
}
