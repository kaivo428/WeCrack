#pragma once
// C++ port of CrackService.cs + Config.cs. UI-agnostic: each operation reports through a Sink
// (log lines, staged progress, a cooperative cancel flag) and returns a structured report.
#include "patches.h"
#include "types.h"
#include <functional>
#include <string>

namespace wc {

// Built-in version of this WeCrack build. The remote patches.json maps the latest known WeCrack
// version in "weCrackVersion"; if it is greater than this, the UI shows an "update available" notice.
extern const char* kAppVersion; // "2.0" — must match patches.json "weCrackVersion" on release

struct Config {
    std::string overrideRoot;    // UTF-8 path, empty = none
    bool freezeUpdates = false;  // opt-in: neutralize WeMod's self-updater on next Install
};
Config load_config();
void save_config(const Config&);

// (Sink lives in types.h so the UI layer can use it without pulling in the JSON headers.)

// Load the active patch set: remote (GitHub) -> on-disk cache -> bundled. Fills .source.
PatchSet load_patchset(const Sink& sink);

VerifyReport verify(const Sink& sink);
ActionReport install(const Sink& sink);
ActionReport uninstall(const Sink& sink);

// Compare a patch set's advertised weCrackVersion to kAppVersion. Returns the newer version
// string if an update is available, else "".
std::string update_available(const PatchSet& set);

} // namespace wc
