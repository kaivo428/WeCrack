#include "crack_service.h"
#include "asar.h"
#include "fileio.h"
#include "http.h"
#include "service_patch.h"
#include "sha256.h"
#include "wand_install.h"
#include <nlohmann/json.hpp>
#include <array>
#include <sstream>
#include <stdexcept>

namespace wc {

const char* kAppVersion = "2.0";

namespace {
const char* kPatchesUrl = "https://raw.githubusercontent.com/kaivo428/WeCrack/main/patches.json";

std::wstring config_dir() { return local_appdata() + L"\\WeCrack"; }
std::wstring config_file() { return config_dir() + L"\\config.json"; }
std::wstring patches_cache() { return config_dir() + L"\\patches.json"; }

void logline(const Sink& s, std::vector<LogLine>& into, LogLevel lvl, const std::string& text) {
    into.push_back({lvl, text});
    if (s.log)
        s.log({lvl, text});
}
void stage(const Sink& s, float p, const std::string& label) {
    if (s.stage)
        s.stage(p, label);
}
bool cancelled(const Sink& s) { return s.cancelled && s.cancelled(); }

std::string fuse_text(uint8_t b) {
    if (b == WandInstall::FuseEnabled)
        return "ENABLED";
    if (b == WandInstall::FuseDisabled)
        return "DISABLED";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "UNKNOWN(0x%02X)", b);
    return buf;
}

FileStat stat_file(const std::wstring& path, const std::string& name) {
    FileStat fs;
    fs.name = name;
    if (!file_exists(path))
        return fs;
    fs.exists = true;
    fs.size = file_size(path);
    if (fs.size < 400000000ull) {
        try {
            fs.shaShort = short_hash(sha256_hex_file(path));
        } catch (...) {
        }
    }
    return fs;
}

bool same(const FileStat& a, const FileStat& b) {
    return !a.shaShort.empty() && a.shaShort == b.shaShort;
}

std::pair<InstallState, std::string> classify(uint8_t fuse, bool hashMatches, const FileStat& wand,
                                              const FileStat& asar, const FileStat& wandBk,
                                              const FileStat& asarBk) {
    bool fuseOff = fuse == WandInstall::FuseDisabled;
    bool fuseOn = fuse == WandInstall::FuseEnabled;
    bool haveBackups = wandBk.exists && asarBk.exists;
    bool noBackups = !wandBk.exists && !asarBk.exists;
    bool liveMatchesBackup = haveBackups && same(wand, wandBk) && same(asar, asarBk);
    bool liveAsarDiffers = haveBackups && !same(asar, asarBk);

    if (fuseOn && noBackups && hashMatches)
        return {InstallState::Clean, "CLEAN - pristine, never patched"};
    if (haveBackups && liveMatchesBackup)
        return {InstallState::Ready, "READY - backups present, patch not applied yet"};
    if (fuseOn && haveBackups && liveAsarDiffers && hashMatches)
        return {InstallState::Patched, "PATCHED - Pro unlocked (hash-matched)"};
    if (fuseOff && haveBackups && liveAsarDiffers)
        return {InstallState::Patched, "PATCHED (legacy v1.3) - reinstall recommended to fix mod loading"};
    return {InstallState::Mixed, "MIXED - inspect files above"};
}

std::string aux_state(const std::wstring& auxPath) {
    auto n = service_patch_is_neutralized(auxPath);
    if (n.has_value())
        return *n ? "PATCHED" : "ORIGINAL";
    return file_exists(auxPath) ? "UNKNOWN" : "MISSING";
}

// Full read + classify of an install, no logging, never throws.
InstallInfo build_info(const WandInstall& inst) {
    InstallInfo info;
    info.found = true;
    info.root = inst.rootUtf8();
    info.versionDir = inst.versionDirUtf8();
    info.version = inst.version();
    info.fuseOffset = inst.fuseOffset();
    info.hashSlotOffset = inst.hashSlotOffset();

    try {
        info.fuseByte = inst.readFuseByte();
    } catch (...) {
        info.fuseByte = 0;
    }
    info.fuseState = fuse_text(info.fuseByte);

    try {
        auto s = inst.readStoredHash();
        info.storedHash = s ? *s : "ERROR";
    } catch (...) {
        info.storedHash = "ERROR";
    }
    try {
        info.headerHash = WandInstall::computeAsarHeaderHash(inst.appAsar());
    } catch (...) {
        info.headerHash = "—";
    }
    info.hashMatches = info.storedHash.size() == WandInstall::HashHexLength &&
                       info.storedHash == info.headerHash;

    info.auxState = aux_state(inst.auxService());

    info.files[0] = stat_file(inst.wandExe(), "Wand.exe");
    info.files[1] = stat_file(inst.appAsar(), "app.asar");
    info.files[2] = stat_file(inst.wandExeBackup(), "Wand.exe.orig");
    info.files[3] = stat_file(inst.appAsarBackup(), "app.asar.orig");

    auto [state, text] = classify(info.fuseByte, info.hashMatches, info.files[0], info.files[1],
                                  info.files[2], info.files[3]);
    info.state = state;
    info.stateText = text;
    info.installed = state == InstallState::Patched;
    return info;
}

void backup(const std::wstring& src, const std::wstring& bk, const Sink& s, std::vector<LogLine>& log) {
    if (file_exists(bk)) {
        logline(s, log, LogLevel::Info, "backup already present: " + short_path(to_utf8(bk)));
        return;
    }
    copy_file(src, bk, false);
    logline(s, log, LogLevel::Ok, "backup: " + short_path(to_utf8(src)) + " -> " + short_path(to_utf8(bk)));
}

bool parse_version_triplet(const std::string& v, std::array<int, 4>& out) {
    out = {0, 0, 0, 0};
    std::stringstream ss(v);
    std::string tok;
    int i = 0;
    while (std::getline(ss, tok, '.') && i < 4) {
        try {
            out[i++] = std::stoi(tok);
        } catch (...) {
            return false;
        }
    }
    return i > 0;
}

} // namespace

Config load_config() {
    Config c;
    try {
        if (file_exists(config_file())) {
            auto bytes = read_all_bytes(config_file());
            auto j = nlohmann::json::parse(bytes.begin(), bytes.end());
            if (j.contains("OverrideInstallRoot") && j["OverrideInstallRoot"].is_string())
                c.overrideRoot = j["OverrideInstallRoot"].get<std::string>();
            else if (j.contains("overrideRoot") && j["overrideRoot"].is_string())
                c.overrideRoot = j["overrideRoot"].get<std::string>();
            if (j.contains("FreezeUpdates") && j["FreezeUpdates"].is_boolean())
                c.freezeUpdates = j["FreezeUpdates"].get<bool>();
            else if (j.contains("freezeUpdates") && j["freezeUpdates"].is_boolean())
                c.freezeUpdates = j["freezeUpdates"].get<bool>();
        }
    } catch (...) {
    }
    return c;
}

void save_config(const Config& c) {
    nlohmann::json j;
    j["OverrideInstallRoot"] = c.overrideRoot;
    j["FreezeUpdates"] = c.freezeUpdates;
    std::string s = j.dump(2);
    ensure_dir(config_dir());
    write_all_bytes(config_file(), (const uint8_t*)s.data(), s.size());
}

std::string update_available(const PatchSet& set) {
    if (set.weCrackVersion.empty())
        return "";
    std::array<int, 4> a, b;
    if (!parse_version_triplet(set.weCrackVersion, a) || !parse_version_triplet(kAppVersion, b))
        return "";
    for (int i = 0; i < 4; ++i) {
        if (a[i] != b[i])
            return a[i] > b[i] ? set.weCrackVersion : "";
    }
    return "";
}

PatchSet load_patchset(const Sink& sink) {
    std::vector<LogLine> scratch;
    PatchSet set;
    std::string err;

    HttpResult r = http_get(kPatchesUrl, 8000);
    if (r.ok && parse_patchset(r.body, set, err)) {
        set.source = "online";
        try {
            ensure_dir(config_dir());
            write_all_bytes(patches_cache(), (const uint8_t*)r.body.data(), r.body.size());
        } catch (...) {
        }
        logline(sink, scratch, LogLevel::Ok,
                "patch set: online v" + std::to_string(set.patchSetVersion) + " (WeMod " +
                    set.wandTested + ")");
        return set;
    }
    if (!r.ok)
        logline(sink, scratch, LogLevel::Info, "patch feed offline (" + r.error + ") - using local set");
    else
        logline(sink, scratch, LogLevel::Warn, "patch feed invalid (" + err + ") - using local set");

    if (file_exists(patches_cache())) {
        try {
            auto bytes = read_all_bytes(patches_cache());
            std::string body((const char*)bytes.data(), bytes.size());
            if (parse_patchset(body, set, err)) {
                set.source = "cached";
                logline(sink, scratch, LogLevel::Ok,
                        "patch set: cached v" + std::to_string(set.patchSetVersion));
                return set;
            }
        } catch (...) {
        }
    }

    if (!parse_patchset(bundled_patchset_json(), set, err))
        throw std::runtime_error("bundled patch set is corrupt: " + err); // never happens
    set.source = "bundled";
    logline(sink, scratch, LogLevel::Ok,
            "patch set: bundled v" + std::to_string(set.patchSetVersion));
    return set;
}

VerifyReport verify(const Sink& sink) {
    VerifyReport rep;
    try {
        stage(sink, 0.08f, "Locating install");
        Config cfg = load_config();
        WandInstall inst = WandInstall::discover(cfg.overrideRoot);
        logline(sink, rep.log, LogLevel::Ok, "discovered: " + short_path(inst.versionDirUtf8()));

        char off[128];
        std::snprintf(off, sizeof(off), "fuse sentinel at 0x%llX, hash slot at 0x%llX",
                      (unsigned long long)inst.fuseOffset(), (unsigned long long)inst.hashSlotOffset());
        logline(sink, rep.log, LogLevel::Info, off);

        stage(sink, 0.35f, "Hashing files");
        InstallInfo info = build_info(inst);
        rep.info = info;

        stage(sink, 0.85f, "Checking integrity");
        char l1[96];
        std::snprintf(l1, sizeof(l1), "fuse byte = 0x%02X (%s)", info.fuseByte, info.fuseState.c_str());
        logline(sink, rep.log, LogLevel::Info, l1);
        logline(sink, rep.log, LogLevel::Info,
                "stored hash: " + short_hash(info.storedHash) + "  |  live asar header: " +
                    short_hash(info.headerHash) + "  |  match: " + (info.hashMatches ? "true" : "false"));
        logline(sink, rep.log, LogLevel::Info,
                "aux service (injection integrity gate): " + info.auxState);
        logline(sink, rep.log, info.state == InstallState::Mixed ? LogLevel::Warn : LogLevel::Ok,
                "state: " + info.stateText);
        stage(sink, 1.0f, "Ready");
        return rep;
    } catch (const std::exception& ex) {
        // Not found / error: split the message into lines so the attempts show individually.
        std::string msg = ex.what();
        std::stringstream ss(msg);
        std::string line;
        bool first = true;
        while (std::getline(ss, line)) {
            while (!line.empty() && (line.front() == ' '))
                line.erase(line.begin());
            if (line.empty())
                continue;
            logline(sink, rep.log, first ? LogLevel::Warn : LogLevel::Info, line);
            first = false;
        }
        logline(sink, rep.log, LogLevel::Info,
                "click [ Browse for WeMod folder... ] to point WeCrack at your install.");
        rep.info.found = false;
        rep.info.state = InstallState::NotFound;
        rep.info.stateText = "NOT FOUND";
        stage(sink, 1.0f, "Not found");
        return rep;
    }
}

ActionReport install(const Sink& sink) {
    ActionReport rep;
    try {
        stage(sink, 0.03f, "Preparing installation");
        Config cfg = load_config();
        WandInstall inst = WandInstall::discover(cfg.overrideRoot);
        WandInstall::ensureNotRunning();
        logline(sink, rep.log, LogLevel::Info, "target: " + short_path(inst.versionDirUtf8()));

        // Fetch the active patch set first so we fail early if the JS has drifted and no local set helps.
        PatchSet set = load_patchset(sink);

        if (cancelled(sink)) {
            logline(sink, rep.log, LogLevel::Warn, "Cancelled before any change was made");
            rep.success = false;
            rep.info = build_info(inst);
            return rep;
        }

        stage(sink, 0.12f, "Backing up files");
        backup(inst.wandExe(), inst.wandExeBackup(), sink, rep.log);
        backup(inst.appAsar(), inst.appAsarBackup(), sink, rep.log);

        stage(sink, 0.30f, "Patching service");
        if (file_exists(inst.auxService())) {
            backup(inst.auxService(), inst.auxServiceBackup(), sink, rep.log);
            copy_file(inst.auxServiceBackup(), inst.auxService(), true); // fresh pristine copy
            std::string svc = service_patch_neutralize(inst.auxService());
            logline(sink, rep.log, LogLevel::Ok, "WandAuxiliaryService.exe: " + svc);
        } else {
            logline(sink, rep.log, LogLevel::Warn,
                    "auxiliary service not found - trainer injection may fail on 12.62.0+ (client "
                    "integrity check)");
        }

        // Migration: clear a legacy fuse flip from the backup before writing the new hash.
        uint8_t fuseNow = inst.readFuseByte();
        if (fuseNow != WandInstall::FuseEnabled && file_exists(inst.wandExeBackup())) {
            copy_file(inst.wandExeBackup(), inst.wandExe(), true);
            char m[96];
            std::snprintf(m, sizeof(m), "restored Wand.exe from backup to clear legacy fuse (was 0x%02X)",
                          fuseNow);
            logline(sink, rep.log, LogLevel::Info, m);
        }

        if (cancelled(sink)) {
            logline(sink, rep.log, LogLevel::Warn, "Cancelled - backups made, patch not applied (state: READY)");
            rep.success = false;
            rep.info = build_info(inst);
            return rep;
        }

        stage(sink, 0.45f, "Applying patches");
        logline(sink, rep.log, LogLevel::Info, "loading asar from backup...");
        AsarArchive archive = AsarArchive::load(inst.appAsarBackup());
        std::set<std::string> groups;
        if (cfg.freezeUpdates) {
            groups.insert("freeze-updates");
            logline(sink, rep.log, LogLevel::Info, "freeze WeMod version: ON (neutralizing self-updater)");
        } else {
            logline(sink, rep.log, LogLevel::Info, "freeze WeMod version: OFF (WeMod may auto-update)");
        }
        logline(sink, rep.log, LogLevel::Info, "applying patches:");
        auto apps = apply_all(
            archive, set, [&](const LogLine& l) { logline(sink, rep.log, l.level, l.text); }, groups);
        logline(sink, rep.log, LogLevel::Info,
                std::to_string(apps.size()) + " patch application(s) total.");

        stage(sink, 0.70f, "Writing archive");
        std::wstring tmp = inst.appAsar() + L".new";
        archive.save(tmp, true, inst.appAsarUnpacked());
        move_file(tmp, inst.appAsar(), true);
        logline(sink, rep.log, LogLevel::Ok,
                "asar written  size=" + grouped(file_size(inst.appAsar())) + "  sha256=" +
                    short_hash(sha256_hex_file(inst.appAsar())));

        stage(sink, 0.90f, "Updating integrity hash");
        std::string newHeaderHash = WandInstall::computeAsarHeaderHash(inst.appAsar());
        inst.writeStoredHash(newHeaderHash);
        char h[160];
        std::snprintf(h, sizeof(h), "stored hash updated -> %s... at 0x%llX", newHeaderHash.substr(0, 16).c_str(),
                      (unsigned long long)inst.hashSlotOffset());
        logline(sink, rep.log, LogLevel::Ok, h);
        logline(sink, rep.log, LogLevel::Info,
                "fuse left " + fuse_text(inst.readFuseByte()) +
                    " - integrity check now validates patched asar");
        logline(sink, rep.log, LogLevel::Ok, "DONE - launch Wand: timer gone, Pro visible, ads removed, mods will activate.");

        stage(sink, 1.0f, "Installed");
        rep.info = build_info(inst);
        rep.success = true;
        return rep;
    } catch (const std::exception& ex) {
        logline(sink, rep.log, LogLevel::Error, ex.what());
        rep.success = false;
        rep.info.state = InstallState::Mixed;
        stage(sink, 1.0f, "Failed");
        return rep;
    }
}

ActionReport uninstall(const Sink& sink) {
    ActionReport rep;
    try {
        stage(sink, 0.1f, "Preparing restore");
        Config cfg = load_config();
        WandInstall inst = WandInstall::discover(cfg.overrideRoot);
        WandInstall::ensureNotRunning();

        bool any = false;
        stage(sink, 0.3f, "Restoring Wand.exe");
        if (file_exists(inst.wandExeBackup())) {
            copy_file(inst.wandExeBackup(), inst.wandExe(), true);
            logline(sink, rep.log, LogLevel::Ok,
                    "restored Wand.exe from " + short_path(to_utf8(inst.wandExeBackup())));
            any = true;
        } else
            logline(sink, rep.log, LogLevel::Warn, "no backup: " + short_path(to_utf8(inst.wandExeBackup())));

        stage(sink, 0.55f, "Restoring app.asar");
        if (file_exists(inst.appAsarBackup())) {
            copy_file(inst.appAsarBackup(), inst.appAsar(), true);
            logline(sink, rep.log, LogLevel::Ok,
                    "restored app.asar from " + short_path(to_utf8(inst.appAsarBackup())));
            any = true;
        } else
            logline(sink, rep.log, LogLevel::Warn, "no backup: " + short_path(to_utf8(inst.appAsarBackup())));

        stage(sink, 0.8f, "Restoring service");
        if (file_exists(inst.auxServiceBackup())) {
            copy_file(inst.auxServiceBackup(), inst.auxService(), true);
            logline(sink, rep.log, LogLevel::Ok,
                    "restored WandAuxiliaryService.exe from " + short_path(to_utf8(inst.auxServiceBackup())));
            any = true;
        }

        if (!any) {
            logline(sink, rep.log, LogLevel::Warn, "nothing restored - no *.orig backups were present.");
            rep.success = false;
            rep.info = build_info(inst);
            return rep;
        }

        logline(sink, rep.log, LogLevel::Ok, "DONE - install restored to original state.");
        stage(sink, 1.0f, "Restored");
        rep.info = build_info(inst);
        rep.success = true;
        return rep;
    } catch (const std::exception& ex) {
        logline(sink, rep.log, LogLevel::Error, ex.what());
        rep.success = false;
        rep.info.state = InstallState::Mixed;
        stage(sink, 1.0f, "Failed");
        return rep;
    }
}

} // namespace wc
