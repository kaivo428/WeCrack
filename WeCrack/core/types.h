#pragma once
// Shared value types + small helpers for the WeCrack engine. UI-agnostic: the engine
// speaks only in these structs and log lines, exactly like the C# CrackService layer did.
#include <string>
#include <vector>
#include <functional>
#include <cstdint>

namespace wc {

enum class LogLevel { Info, Ok, Warn, Error };

struct LogLine {
    LogLevel level;
    std::string text;
};

// Which long-running operation a worker runs.
enum class JobKind { Verify, Install, Uninstall };

// How an operation reports back. All callbacks are optional (may be empty).
struct Sink {
    std::function<void(const LogLine&)> log;              // append an event
    std::function<void(float, const std::string&)> stage; // progress 0..1 + stage label
    std::function<bool()> cancelled;                      // true -> stop at next boundary
};

// Mirrors the C# InstallState enum.
enum class InstallState {
    NotFound, // couldn't locate WeMod / Wand
    Clean,    // pristine, never patched
    Ready,    // backups present, patch not applied yet
    Patched,  // Pro unlocked (hash-matched, or legacy fuse-flip)
    Mixed,    // inconsistent — inspect manually
};

struct FileStat {
    std::string name;      // display name, e.g. "Wand.exe"
    bool exists = false;
    uint64_t size = 0;
    std::string shaShort;  // first 16 hex + "..." or empty
};

// One snapshot of a discovered install, produced by Verify()/Install()/Uninstall().
// Everything the dashboard renders about files/version/integrity comes from here.
struct InstallInfo {
    bool found = false;
    std::string root;        // UTF-8, e.g. C:\Users\x\AppData\Local\Wand
    std::string versionDir;  // full path of app-X.Y.Z
    std::string version;     // "12.82.0"
    uint64_t fuseOffset = 0;
    uint64_t hashSlotOffset = 0;
    uint8_t fuseByte = 0;
    std::string fuseState;   // ENABLED / DISABLED / UNKNOWN(0x..)
    std::string storedHash;  // 64 hex or "ERROR"/"—"
    std::string headerHash;  // 64 hex or "—"
    bool hashMatches = false;
    std::string auxState;    // PATCHED / ORIGINAL / UNKNOWN / MISSING
    InstallState state = InstallState::NotFound;
    std::string stateText;   // friendly one-liner
    // [0]=Wand.exe [1]=app.asar [2]=Wand.exe.orig [3]=app.asar.orig
    FileStat files[4];
    bool installed = false;  // state == Patched
};

// Full result of a run.
struct VerifyReport {
    InstallInfo info;
    std::vector<LogLine> log;
};
struct ActionReport {
    bool success = false;
    InstallInfo info;
    std::vector<LogLine> log;
};

// ---- small formatting helpers (defined in util.cpp) ----
std::string human_size(uint64_t bytes);      // "234.6 MiB"
std::string grouped(uint64_t n);              // "246,006,584"
std::string short_hash(const std::string& h); // first16 + "..."

// Privacy-safe display form of a filesystem path: drops the user-profile prefix
// (C:\Users\<name>\AppData\Local\...) and keeps only the install folder onward, e.g.
// "C:\Users\matts\AppData\Local\Wand\app-12.82.0" -> "Wand\app-12.82.0".
// Used for everything shown on screen or in the activity log; the real path is kept
// internally (e.g. the "Copy install path" button still copies the full path).
std::string short_path(const std::string& fullPath);

std::string to_utf8(const std::wstring& w);
std::wstring to_wide(const std::string& s);

} // namespace wc
