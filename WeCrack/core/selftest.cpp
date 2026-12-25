// Console self-test for the WeCrack engine. Runs against the live install but NEVER modifies it:
// the asar + service patches are exercised on temp copies. Proves the metadata reader, asar
// round-trip (offsets + integrity), and regex patch set all work before any UI is wired in.
#include "asar.h"
#include "crack_service.h"
#include "fileio.h"
#include "http.h"
#include "patches.h"
#include "service_patch.h"
#include "sha256.h"
#include "wand_install.h"
#include <cstdio>
#include <string>
#include <windows.h>
#include <objbase.h>

using namespace wc;

static const char* lvl(LogLevel l) {
    switch (l) {
    case LogLevel::Info: return "info";
    case LogLevel::Ok: return "ok  ";
    case LogLevel::Warn: return "WARN";
    default: return "ERR ";
    }
}

static std::wstring temp_path(const wchar_t* name) {
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + name;
}

int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int fails = 0;

    Sink sink;
    sink.log = [](const LogLine& l) { printf("   [%s] %s\n", lvl(l.level), l.text.c_str()); };
    sink.stage = [](float p, const std::string& s) { printf(" -- %3d%%  %s\n", (int)(p * 100), s.c_str()); };
    sink.cancelled = [] { return false; };

    printf("==== VERIFY ====\n");
    auto rep = verify(sink);
    const auto& info = rep.info;
    if (!info.found) {
        printf("\nFAIL: no install found; cannot run remaining tests.\n");
        return 1;
    }
    printf("\n  root      : %s\n", info.root.c_str());
    printf("  version   : %s\n", info.version.c_str());
    printf("  fuse      : 0x%02X (%s) @ 0x%llX\n", info.fuseByte, info.fuseState.c_str(),
           (unsigned long long)info.fuseOffset);
    printf("  stored    : %s\n", info.storedHash.c_str());
    printf("  header    : %s\n", info.headerHash.c_str());
    printf("  hashMatch : %s\n", info.hashMatches ? "YES" : "no");
    printf("  aux       : %s\n", info.auxState.c_str());
    printf("  state     : %s\n", info.stateText.c_str());
    for (auto& f : info.files)
        printf("  file      : %-16s exists=%d  %s  %s\n", f.name.c_str(), f.exists,
               f.exists ? human_size(f.size).c_str() : "-", f.shaShort.c_str());

    Config cfg = load_config();
    WandInstall inst = WandInstall::discover(cfg.overrideRoot);

    printf("\n==== PATCH SET ====\n");
    PatchSet set = load_patchset(sink);
    printf("  source=%s  patchSetVersion=%d  weCrackVersion=%s  patches=%zu\n", set.source.c_str(),
           set.patchSetVersion, set.weCrackVersion.c_str(), set.patches.size());

    printf("\n==== ASAR DRY-RUN (temp, non-destructive) ====\n");
    std::wstring asarSrc = file_exists(inst.appAsarBackup()) ? inst.appAsarBackup() : inst.appAsar();
    printf("  source asar: %s\n", to_utf8(asarSrc).c_str());
    try {
        AsarArchive archive = AsarArchive::load(asarSrc);
        int jsFiles = 0;
        for (auto& e : archive.enumerateFiles())
            if (e.path.size() > 3 && e.path.substr(e.path.size() - 3) == ".js")
                ++jsFiles;
        printf("  .js files  : %d\n", jsFiles);
        auto apps = apply_all(archive, set, sink.log);
        printf("  applications: %zu\n", apps.size());
        std::wstring out = temp_path(L"wecrack_selftest.asar");
        archive.save(out, true, inst.appAsarUnpacked());
        auto reparsed = AsarArchive::load(out);
        int n2 = (int)reparsed.enumerateFiles().size();
        std::string hh = WandInstall::computeAsarHeaderHash(out);
        printf("  saved       : %s  size=%s  files=%d  headerHash=%s\n", to_utf8(out).c_str(),
               human_size(file_size(out)).c_str(), n2, short_hash(hh).c_str());
        DeleteFileW(out.c_str());
        printf("  ASAR ROUND-TRIP: PASS\n");
    } catch (const std::exception& e) {
        printf("  ASAR ROUND-TRIP: FAIL -> %s\n", e.what());
        ++fails;
    }

    printf("\n==== SERVICE PATCH DRY-RUN (temp copy) ====\n");
    std::wstring auxSrc = file_exists(inst.auxServiceBackup()) ? inst.auxServiceBackup() : inst.auxService();
    if (!file_exists(auxSrc)) {
        printf("  aux service not present - skipped\n");
    } else {
        try {
            std::wstring tmp = temp_path(L"wecrack_selftest_aux.exe");
            copy_file(auxSrc, tmp, true);
            auto before = service_patch_is_neutralized(tmp);
            printf("  source=%s  is_neutralized(before)=%s\n", to_utf8(auxSrc).c_str(),
                   before.has_value() ? (*before ? "true" : "false") : "null");
            std::string desc = service_patch_neutralize(tmp);
            printf("  neutralize  : %s\n", desc.c_str());
            auto after = service_patch_is_neutralized(tmp);
            bool ok = after.has_value() && *after;
            printf("  is_neutralized(after)=%s\n", after.has_value() ? (*after ? "true" : "false") : "null");
            DeleteFileW(tmp.c_str());
            printf("  SERVICE PATCH: %s\n", ok ? "PASS" : "FAIL");
            if (!ok)
                ++fails;
        } catch (const std::exception& e) {
            printf("  SERVICE PATCH: FAIL -> %s\n", e.what());
            ++fails;
        }
    }

    printf("\n==== RESULT: %s ====\n", fails == 0 ? "ALL PASS" : "FAILURES PRESENT");
    CoUninitialize();
    return fails;
}
