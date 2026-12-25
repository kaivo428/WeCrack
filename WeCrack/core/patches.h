#pragma once
// JS patch set: the same regex-driven patches the C# Patches.cs applied, but the set is now
// DATA (loaded from JSON) instead of code. The engine fetches patches.json from GitHub at
// install time; if that fails it falls back to the on-disk cache, then to the copy bundled in
// this binary. Patterns use ECMAScript regex with NUMBERED capture groups ($1), because MSVC's
// std::regex has no named groups.
#include "asar.h"
#include "types.h"
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace wc {

struct JsPatch {
    std::string description;
    std::string mustContain; // cheap literal pre-filter ("" = always run the regex)
    std::string pattern;     // ECMAScript regex
    std::string replacement; // may reference $1..$9
    int minFiles = 1;
    int maxFiles = 2;
    bool optional = false;   // opt-in: applied (and count-enforced) only when its group is enabled
    std::string group;       // optional-group id, e.g. "freeze-updates"
    bool all = false;        // replace EVERY occurrence in a file (default: refuse if >1 per file)
};

struct PatchSet {
    int schema = 1;
    std::string weCrackVersion; // latest WeCrack build this feed maps to, for the update notice
    int patchSetVersion = 0;    // bumped whenever the patch bodies change
    std::string wandTested;    // last WeMod version this set was verified against
    std::vector<JsPatch> patches;
    std::string source;        // "online" / "cached" / "bundled" (filled by the loader)
};

struct PatchApplication {
    std::string archivePath;
    std::string description;
    long long sizeDelta;
};

// The copy baked into the exe (last-known-good). Also what we seed the on-disk cache with.
const std::string& bundled_patchset_json();

// Parse a patches.json document. Returns false + err on malformed/empty input.
bool parse_patchset(const std::string& json, PatchSet& out, std::string& err);

// Apply every patch across the archive's .js files. Mirrors Patches.ApplyAll:
//  * >1 match of one patch in one file -> throw (refuse)
//  * a patch whose hit count falls outside [minFiles,maxFiles] -> throw (JS drifted)
std::vector<PatchApplication> apply_all(AsarArchive& archive, const PatchSet& set,
                                        const std::function<void(const LogLine&)>& log,
                                        const std::set<std::string>& enabledGroups = {});

} // namespace wc
