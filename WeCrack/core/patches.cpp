#include "patches.h"
#include <nlohmann/json.hpp>
#include <regex>
#include <stdexcept>

namespace wc {
namespace {

// Last-known-good patch set (WeCrack v2.0, verified against WeMod 12.82.0). Kept in sync with
// the patches.json shipped in the repo so an offline install still works identically.
const char* kBundled = R"JSON(
{
  "schema": 1,
  "weCrackVersion": "2.0",
  "patchSetVersion": 2,
  "wandTested": "12.82.0",
  "jsPatches": [
    {
      "description": "isPro getter -> always true (app + overlay)",
      "mustContain": "=e=>!!e?.subscription",
      "pattern": "const ([A-Za-z_$][\\w$]*)=e=>!!e\\?\\.subscription",
      "replacement": "const $1=e=>!0/*P*/",
      "minFiles": 1,
      "maxFiles": 2
    },
    {
      "description": "DailyTimeLimit.isEnabled -> false (kills the 2h timer)",
      "mustContain": "isEnabledForUser",
      "pattern": "get isEnabled\\(\\)\\{return this\\.isEnabledForUser&&!this\\.account\\?\\.subscription\\}",
      "replacement": "get isEnabled(){return !1/*P*/}",
      "minFiles": 1,
      "maxFiles": 1
    },
    {
      "description": "ThemeSelector.isPro getter -> true (unlocks Pro themes: selection gate)",
      "mustContain": "get isPro(){return!!this.account?.subscription}",
      "pattern": "get isPro\\(\\)\\{return!!this\\.account\\?\\.subscription\\}",
      "replacement": "get isPro(){return!0/*P*/}",
      "minFiles": 1,
      "maxFiles": 1
    },
    {
      "description": "Theme applier reset-gate -> disabled (Pro theme applies + sticks in-session)",
      "mustContain": "!==this.theme&&!this.subscription&&",
      "pattern": "!==this\\.theme&&!this\\.subscription&&",
      "replacement": "!==this.theme&&!1/*            */&&",
      "minFiles": 1,
      "maxFiles": 1
    },
    {
      "description": "AdPopup.accountChanged free-user branch -> hide (removes ads + upsell banner)",
      "mustContain": "subscription?this.active=!1:this.active=!0",
      "pattern": "subscription\\?this\\.active=!1:this\\.active=!0",
      "replacement": "subscription?this.active=!1:this.active=!1",
      "minFiles": 1,
      "maxFiles": 1
    },
    {
      "description": "overlay isPro (host.account?.subscription) -> true (root VM: Precision Controls + overlay ad-popup; window VM: Game Guide badge + settings gates)",
      "mustContain": "return!!this.host.account?.subscription",
      "pattern": "get isPro\\(\\)\\{return!!this\\.host\\.account\\?\\.subscription\\}",
      "replacement": "get isPro(){return!0/*P*/}",
      "minFiles": 2,
      "maxFiles": 4
    },
    {
      "description": "overlay pro store selector (account.subscription) -> true (unlocks in-overlay Precision Controls + overlay pro gates on 12.82.0+)",
      "mustContain": ".account?.subscription",
      "pattern": "([A-Za-z_$])=>!!\\1\\.account\\?\\.subscription",
      "replacement": "$1=>!0",
      "minFiles": 2,
      "maxFiles": 8,
      "all": true
    },
    {
      "description": "overlay footer: suppress 'Your Wand Pro payment didn't go through' banner (force the isPastDue gate to false)",
      "mustContain": "isPastDue:",
      "pattern": "(\\{isPastDue:([A-Za-z_$][\\w$]*),appBanner:[A-Za-z_$][\\w$]*\\}\\)\\{return )\\2\\?",
      "replacement": "$1!1?",
      "minFiles": 1,
      "maxFiles": 1
    },
    {
      "description": "FREEZE: downloadAndApplyUpdate -> no-op (WeMod can't swap its own app-X.Y.Z)",
      "mustContain": "async function downloadAndApplyUpdate(",
      "pattern": "async function downloadAndApplyUpdate\\(([A-Za-z_$][\\w$]*)\\)\\{",
      "replacement": "async function downloadAndApplyUpdate($1){return Promise.resolve(\"not-available\");",
      "minFiles": 1,
      "maxFiles": 1,
      "optional": true,
      "group": "freeze-updates"
    },
    {
      "description": "FREEZE: checkForUpdate -> always reports no update available",
      "mustContain": "function checkForUpdate(",
      "pattern": "function checkForUpdate\\(([A-Za-z_$][\\w$]*)\\)\\{if\\(!isUpdaterAvailable\\(\\)\\)\\{return Promise\\.resolve\\(([A-Za-z_$][\\w$]*)\\)\\}",
      "replacement": "function checkForUpdate($1){if(true){return Promise.resolve(\"not-available\")}",
      "minFiles": 1,
      "maxFiles": 1,
      "optional": true,
      "group": "freeze-updates"
    }
  ]
}
)JSON";

bool ends_with_js(const std::string& s) {
    if (s.size() < 3)
        return false;
    std::string tail = s.substr(s.size() - 3);
    for (auto& c : tail)
        c = (char)tolower((unsigned char)c);
    return tail == ".js";
}

} // namespace

const std::string& bundled_patchset_json() {
    static const std::string s = kBundled;
    return s;
}

bool parse_patchset(const std::string& text, PatchSet& out, std::string& err) {
    try {
        auto j = nlohmann::json::parse(text);
        PatchSet set;
        set.schema = j.value("schema", 1);
        // Prefer the explicit key; fall back to the legacy "appVersion" name.
        set.weCrackVersion = j.value("weCrackVersion", j.value("appVersion", std::string()));
        set.patchSetVersion = j.value("patchSetVersion", 0);
        set.wandTested = j.value("wandTested", std::string());
        if (!j.contains("jsPatches") || !j["jsPatches"].is_array()) {
            err = "patches.json: missing jsPatches array";
            return false;
        }
        for (auto& p : j["jsPatches"]) {
            JsPatch jp;
            jp.description = p.value("description", std::string());
            jp.mustContain = p.value("mustContain", std::string());
            jp.pattern = p.value("pattern", std::string());
            jp.replacement = p.value("replacement", std::string());
            jp.minFiles = p.value("minFiles", 1);
            jp.maxFiles = p.value("maxFiles", 2);
            jp.optional = p.value("optional", false);
            jp.group = p.value("group", std::string());
            jp.all = p.value("all", false);
            if (jp.pattern.empty()) {
                err = "patches.json: a patch has an empty pattern";
                return false;
            }
            set.patches.push_back(std::move(jp));
        }
        if (set.patches.empty()) {
            err = "patches.json: jsPatches is empty";
            return false;
        }
        out = std::move(set);
        return true;
    } catch (const std::exception& e) {
        err = std::string("patches.json parse error: ") + e.what();
        return false;
    }
}

std::vector<PatchApplication> apply_all(AsarArchive& archive, const PatchSet& set,
                                        const std::function<void(const LogLine&)>& log,
                                        const std::set<std::string>& enabledGroups) {
    // A patch is active when it is not optional, or when its optional group is enabled.
    std::vector<bool> active(set.patches.size(), true);
    for (size_t i = 0; i < set.patches.size(); ++i) {
        const auto& p = set.patches[i];
        active[i] = !p.optional || enabledGroups.count(p.group) != 0;
    }

    std::vector<std::regex> compiled;
    compiled.reserve(set.patches.size());
    for (const auto& p : set.patches) {
        try {
            compiled.emplace_back(p.pattern, std::regex::ECMAScript | std::regex::optimize);
        } catch (const std::regex_error& e) {
            throw std::runtime_error("patch '" + p.description + "' has an invalid regex: " + e.what());
        }
    }

    std::vector<int> hits(set.patches.size(), 0);
    std::vector<PatchApplication> applications;

    for (auto& e : archive.enumerateFiles()) {
        if (!ends_with_js(e.path))
            continue;
        if (AsarArchive::isUnpacked(*e.node))
            continue;

        auto bytes = archive.readFile(e.path);
        std::string text((const char*)bytes.data(), bytes.size());
        bool modified = false;

        for (size_t i = 0; i < set.patches.size(); ++i) {
            const auto& p = set.patches[i];
            if (!active[i])
                continue;
            if (!p.mustContain.empty() && text.find(p.mustContain) == std::string::npos)
                continue;

            auto begin = std::sregex_iterator(text.begin(), text.end(), compiled[i]);
            auto end = std::sregex_iterator();
            int count = (int)std::distance(begin, end);
            if (count == 0)
                continue;
            // Normal patches must be unique per file; `all` patches intentionally hit every
            // occurrence (e.g. a store selector reused across a bundle).
            if (count > 1 && !p.all)
                throw std::runtime_error("patch '" + p.description + "': " + std::to_string(count) +
                                         " matches in " + e.path + " (expected 1) — refusing");

            long long before = (long long)text.size();
            text = std::regex_replace(text, compiled[i], p.replacement,
                                      p.all ? std::regex_constants::format_default
                                            : std::regex_constants::format_first_only);
            long long delta = (long long)text.size() - before;

            hits[i]++;
            applications.push_back({e.path, p.description, delta});
            modified = true;
            if (log) {
                std::string sign = delta >= 0 ? "+" + std::to_string(delta) : std::to_string(delta);
                log({LogLevel::Ok, e.path + "  " + sign + " chars  (" + p.description + ")"});
            }
        }

        if (modified)
            archive.replaceFile(e.path, std::vector<uint8_t>(text.begin(), text.end()));
    }

    std::string failures;
    for (size_t i = 0; i < set.patches.size(); ++i) {
        const auto& p = set.patches[i];
        if (!active[i])
            continue;
        if (hits[i] < p.minFiles || hits[i] > p.maxFiles)
            failures += "\n  * '" + p.description + "': hit " + std::to_string(hits[i]) +
                        " file(s), expected " + std::to_string(p.minFiles) + ".." +
                        std::to_string(p.maxFiles);
    }
    if (!failures.empty())
        throw std::runtime_error(
            "one or more patches did not fire the expected number of times — the JS has likely been "
            "refactored:" +
            failures);

    return applications;
}

} // namespace wc
