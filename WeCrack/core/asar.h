#pragma once
// C++ port of AsarArchive.cs — minimal reader/writer for Electron's ASAR v1 archive.
// Uses nlohmann::ordered_json so header key order is preserved on round-trip.
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <nlohmann/json.hpp>

namespace wc {

using ajson = nlohmann::ordered_json;

class AsarArchive {
  public:
    static AsarArchive load(const std::wstring& path); // throws on malformed archive

    struct Entry {
        std::string path; // forward-slash archive path
        ajson* node;      // pointer into the header tree (stable for leaf-value edits)
    };
    // Flat list of every file (leaf) node, directories excluded.
    std::vector<Entry> enumerateFiles();

    std::vector<uint8_t> readFile(const std::string& archivePath); // throws if unpacked/missing
    void replaceFile(const std::string& archivePath, std::vector<uint8_t> contents);

    // Serialize with recomputed offsets + per-file integrity (when stripIntegrity).
    void save(const std::wstring& path, bool stripIntegrity, const std::wstring& asarUnpackedDir);

    static bool isUnpacked(const ajson& node);

  private:
    ajson header_;
    std::vector<uint8_t> source_;
    uint64_t dataStart_ = 0;
    std::unordered_map<std::string, std::vector<uint8_t>> overrides_;

    ajson* resolveNode(const std::string& archivePath);
    std::vector<uint8_t> sliceSource(int64_t offset, int64_t size) const;
    static ajson buildIntegrity(const uint8_t* data, size_t len);
};

} // namespace wc
