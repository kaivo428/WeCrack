#include "asar.h"
#include "fileio.h"
#include "sha256.h"
#include "types.h"
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <windows.h>

namespace wc {
namespace {
constexpr int kAlign = 4;
constexpr int kIntegrityBlockSize = 4 * 1024 * 1024;

uint32_t rd_u32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}
void wr_u32(uint8_t* p, uint32_t v) {
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
    p[2] = (v >> 16) & 0xFF;
    p[3] = (v >> 24) & 0xFF;
}
int align_up(int v, int a) { return (v + a - 1) & ~(a - 1); }

// Streaming writer around a HANDLE.
struct FileWriter {
    HANDLE h;
    explicit FileWriter(const std::wstring& path) {
        h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                        nullptr);
        if (h == INVALID_HANDLE_VALUE)
            throw std::runtime_error("asar: cannot create " + to_utf8(path));
    }
    ~FileWriter() {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
    void write(const uint8_t* data, size_t len) {
        size_t done = 0;
        while (done < len) {
            DWORD chunk = (DWORD)std::min<size_t>(len - done, 1u << 24);
            DWORD wrote = 0;
            if (!WriteFile(h, data + done, chunk, &wrote, nullptr) || wrote == 0)
                throw std::runtime_error("asar: write failed");
            done += wrote;
        }
    }
};

} // namespace

bool AsarArchive::isUnpacked(const ajson& node) {
    auto it = node.find("unpacked");
    return it != node.end() && it->is_boolean() && it->get<bool>();
}

AsarArchive AsarArchive::load(const std::wstring& path) {
    auto raw = read_all_bytes(path);
    if (raw.size() < 16)
        throw std::runtime_error("asar: file too small");

    uint32_t sizePicklePayload = rd_u32(raw.data());
    if (sizePicklePayload != 4)
        throw std::runtime_error("asar: size-pickle payload width != 4");
    uint32_t headerPickleSize = rd_u32(raw.data() + 4);
    if (8ull + headerPickleSize > raw.size())
        throw std::runtime_error("asar: header pickle size exceeds file length");
    uint32_t headerPayloadSize = rd_u32(raw.data() + 8);
    if (headerPayloadSize + 4 != headerPickleSize)
        throw std::runtime_error("asar: header payload/size mismatch");
    uint32_t jsonLen = rd_u32(raw.data() + 12);
    if (jsonLen == 0 || 16ull + jsonLen > raw.size())
        throw std::runtime_error("asar: bad json byte length");

    AsarArchive a;
    a.header_ = ajson::parse(raw.begin() + 16, raw.begin() + 16 + jsonLen);
    if (!a.header_.is_object())
        throw std::runtime_error("asar: json header is not an object");
    a.dataStart_ = 8ull + headerPickleSize;
    a.source_ = std::move(raw);
    return a;
}

std::vector<AsarArchive::Entry> AsarArchive::enumerateFiles() {
    std::vector<Entry> out;
    // Recursive DFS preserving natural key order.
    std::function<void(const std::string&, ajson*)> walk = [&](const std::string& prefix, ajson* obj) {
        auto it = obj->find("files");
        if (it == obj->end() || !it->is_object())
            return;
        for (auto& kv : it->items()) {
            if (!kv.value().is_object())
                continue;
            std::string childPath = prefix.empty() ? kv.key() : prefix + "/" + kv.key();
            ajson* child = &kv.value();
            if (child->find("files") != child->end() && child->at("files").is_object())
                walk(childPath, child);
            else
                out.push_back({childPath, child});
        }
    };
    walk("", &header_);
    return out;
}

ajson* AsarArchive::resolveNode(const std::string& archivePath) {
    std::string norm = archivePath;
    std::replace(norm.begin(), norm.end(), '\\', '/');
    ajson* cursor = &header_;
    size_t start = 0;
    while (start < norm.size()) {
        size_t slash = norm.find('/', start);
        std::string part = norm.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        start = slash == std::string::npos ? norm.size() : slash + 1;
        if (part.empty())
            continue;
        auto files = cursor->find("files");
        if (files == cursor->end() || !files->is_object())
            return nullptr;
        auto child = files->find(part);
        if (child == files->end() || !child->is_object())
            return nullptr;
        cursor = &(*child);
    }
    return cursor;
}

std::vector<uint8_t> AsarArchive::sliceSource(int64_t offset, int64_t size) const {
    std::vector<uint8_t> buf((size_t)size);
    std::copy(source_.begin() + (ptrdiff_t)(dataStart_ + offset),
              source_.begin() + (ptrdiff_t)(dataStart_ + offset + size), buf.begin());
    return buf;
}

std::vector<uint8_t> AsarArchive::readFile(const std::string& archivePath) {
    auto ov = overrides_.find(archivePath);
    if (ov != overrides_.end())
        return ov->second;
    ajson* node = resolveNode(archivePath);
    if (!node)
        throw std::runtime_error("asar: not present: " + archivePath);
    if (isUnpacked(*node))
        throw std::runtime_error("asar: unpacked file: " + archivePath);
    int64_t offset = std::stoll(node->at("offset").get<std::string>());
    int64_t size = node->at("size").get<int64_t>();
    return sliceSource(offset, size);
}

void AsarArchive::replaceFile(const std::string& archivePath, std::vector<uint8_t> contents) {
    ajson* node = resolveNode(archivePath);
    if (!node)
        throw std::runtime_error("asar: not present: " + archivePath);
    if (isUnpacked(*node))
        throw std::runtime_error("asar: unpacked file: " + archivePath);
    overrides_[archivePath] = std::move(contents);
}

ajson AsarArchive::buildIntegrity(const uint8_t* data, size_t len) {
    std::string top = sha256_hex(data, len);
    ajson blocks = ajson::array();
    if (len == 0) {
        blocks.push_back(top);
    } else {
        for (size_t off = 0; off < len; off += kIntegrityBlockSize) {
            size_t bl = std::min<size_t>(kIntegrityBlockSize, len - off);
            blocks.push_back(sha256_hex(data + off, bl));
        }
    }
    ajson node = ajson::object();
    node["algorithm"] = "SHA256";
    node["hash"] = top;
    node["blockSize"] = kIntegrityBlockSize;
    node["blocks"] = std::move(blocks);
    return node;
}

void AsarArchive::save(const std::wstring& path, bool stripIntegrity, const std::wstring& asarUnpackedDir) {
    auto entries = enumerateFiles();

    // Snapshot originals before mutation.
    struct Orig {
        int64_t offset, size;
    };
    std::unordered_map<std::string, Orig> originals;
    for (auto& e : entries) {
        if (isUnpacked(*e.node))
            continue;
        originals[e.path] = {std::stoll(e.node->at("offset").get<std::string>()),
                             e.node->at("size").get<int64_t>()};
    }

    struct WriteItem {
        std::string path;
        const std::vector<uint8_t>* override; // nullptr -> slice from source
    };
    std::vector<WriteItem> writeOrder;
    int64_t cursor = 0;

    for (auto& e : entries) {
        ajson* node = e.node;
        if (isUnpacked(*node)) {
            if (stripIntegrity) {
                std::wstring diskPath = asarUnpackedDir;
                std::wstring rel = to_wide(e.path);
                std::replace(rel.begin(), rel.end(), L'/', L'\\');
                diskPath += L"\\" + rel;
                if (file_exists(diskPath)) {
                    auto bytes = read_all_bytes(diskPath);
                    (*node)["integrity"] = buildIntegrity(bytes.data(), bytes.size());
                }
            }
            continue;
        }

        const std::vector<uint8_t>* ov = nullptr;
        auto it = overrides_.find(e.path);
        if (it != overrides_.end())
            ov = &it->second;
        int64_t newSize = ov ? (int64_t)ov->size() : originals[e.path].size;

        (*node)["offset"] = std::to_string(cursor);
        (*node)["size"] = newSize;

        if (stripIntegrity) {
            if (ov) {
                (*node)["integrity"] = buildIntegrity(ov->data(), ov->size());
            } else {
                auto o = originals[e.path];
                (*node)["integrity"] =
                    buildIntegrity(source_.data() + (dataStart_ + o.offset), (size_t)o.size);
            }
        }
        writeOrder.push_back({e.path, ov});
        cursor += newSize;
    }

    std::string jsonBytes = header_.dump(); // compact
    int jsonPaddedLen = align_up((int)jsonBytes.size(), kAlign);
    uint32_t headerPayloadSize = (uint32_t)(4 + jsonPaddedLen);
    uint32_t headerPickleSize = 4 + headerPayloadSize;

    FileWriter fw(path);
    uint8_t hdr[16];
    wr_u32(hdr + 0, 4);
    wr_u32(hdr + 4, headerPickleSize);
    wr_u32(hdr + 8, headerPayloadSize);
    wr_u32(hdr + 12, (uint32_t)jsonBytes.size());
    fw.write(hdr, 16);
    fw.write((const uint8_t*)jsonBytes.data(), jsonBytes.size());
    int pad = jsonPaddedLen - (int)jsonBytes.size();
    if (pad > 0) {
        uint8_t zeros[4] = {0, 0, 0, 0};
        fw.write(zeros, (size_t)pad);
    }

    for (auto& w : writeOrder) {
        if (w.override) {
            fw.write(w.override->data(), w.override->size());
        } else {
            auto o = originals[w.path];
            fw.write(source_.data() + (dataStart_ + o.offset), (size_t)o.size);
        }
    }
}

} // namespace wc
