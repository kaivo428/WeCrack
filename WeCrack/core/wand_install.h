#pragma once
// C++ port of WandInstall.cs. Resolves the Wand install layout, exposes paths, reads/writes
// Electron's asar-integrity metadata in Wand.exe (fuse byte + stored header hash), and checks
// the running/locked state. All paths are stored wide; .u8() accessors give UTF-8 for logs/UI.
#include <string>
#include <vector>
#include <optional>
#include <cstdint>

namespace wc {

class WandInstall {
  public:
    static constexpr uint8_t FuseEnabled = 0x31;  // '1'
    static constexpr uint8_t FuseDisabled = 0x30; // '0'
    static constexpr int HashHexLength = 64;

    // Throws std::runtime_error (message lists every source tried) if nothing is found.
    static WandInstall discover(const std::string& overrideRootUtf8);

    // Paths (wide for file APIs).
    std::wstring wandExe() const { return join(versionDir_, L"Wand.exe"); }
    std::wstring appAsar() const { return join(join(versionDir_, L"resources"), L"app.asar"); }
    std::wstring wandExeBackup() const { return wandExe() + L".orig"; }
    std::wstring appAsarBackup() const { return appAsar() + L".orig"; }
    std::wstring appAsarUnpacked() const { return appAsar() + L".unpacked"; }
    std::wstring auxService() const;
    std::wstring auxServiceBackup() const { return auxService() + L".orig"; }

    const std::wstring& installRoot() const { return root_; }
    const std::wstring& versionDirPath() const { return versionDir_; }
    std::string rootUtf8() const;
    std::string versionDirUtf8() const;
    std::string version() const { return version_; } // "12.82.0"

    uint64_t fuseOffset() const { return fuseOffset_; }
    uint64_t hashSlotOffset() const { return hashSlotOffset_; }

    uint8_t readFuseByte() const;
    std::optional<std::string> readStoredHash() const; // 64 hex or nullopt if not valid hex
    void writeStoredHash(const std::string& hex64);    // throws on invalid input

    static std::string computeAsarHeaderHash(const std::wstring& asarPath); // 64 hex
    static void ensureNotRunning();                                         // throws if running

  private:
    WandInstall() = default;
    static std::optional<WandInstall> tryLoad(const std::wstring& path);
    static std::wstring join(const std::wstring& a, const std::wstring& b);

    std::wstring root_;
    std::wstring versionDir_;
    std::string version_;
    uint64_t fuseOffset_ = 0;
    uint64_t hashSlotOffset_ = 0;
};

} // namespace wc
