#include "session.h"
#include "core/crack_service.h"
#include <algorithm>
#include <ctime>

namespace ui {
namespace {
std::string timestamp(std::time_t t) {
    std::tm local{};
    localtime_s(&local, &t);
    char value[12]{};
    std::strftime(value, sizeof(value), "%H:%M:%S", &local);
    return value;
}
Level map_level(wc::LogLevel l) {
    switch (l) {
    case wc::LogLevel::Ok: return Level::Success;
    case wc::LogLevel::Info: return Level::Info;
    default: return Level::Warning; // Warn + Error both surface as warnings in the log
    }
}
} // namespace

// ---------------- EngineRunner ----------------

EngineRunner::~EngineRunner() {
    cancel_.store(true);
    join();
}

void EngineRunner::join() {
    if (thread_.joinable())
        thread_.join();
}

void EngineRunner::start(wc::JobKind kind) {
    if (running_.load())
        return;
    join(); // reap a previously finished thread
    {
        std::lock_guard<std::mutex> lk(m_);
        pendingLog_.clear();
        progress_ = 0;
        stage_.clear();
        done_ = false;
        delivered_ = false;
        success_ = false;
        result_ = wc::InstallInfo{};
    }
    cancel_.store(false);
    running_.store(true);
    thread_ = std::thread([this, kind] {
        wc::Sink sink;
        sink.log = [this](const wc::LogLine& l) {
            std::lock_guard<std::mutex> lk(m_);
            pendingLog_.push_back(l);
        };
        sink.stage = [this](float p, const std::string& s) {
            std::lock_guard<std::mutex> lk(m_);
            progress_ = p;
            stage_ = s;
        };
        sink.cancelled = [this] { return cancel_.load(); };

        bool ok = false;
        wc::InstallInfo info;
        switch (kind) {
        case wc::JobKind::Verify: {
            auto r = wc::verify(sink);
            ok = r.info.found;
            info = r.info;
            break;
        }
        case wc::JobKind::Install: {
            auto r = wc::install(sink);
            ok = r.success;
            info = r.info;
            break;
        }
        case wc::JobKind::Uninstall: {
            auto r = wc::uninstall(sink);
            ok = r.success;
            info = r.info;
            break;
        }
        }
        {
            std::lock_guard<std::mutex> lk(m_);
            result_ = info;
            success_ = ok;
            done_ = true;
        }
        running_.store(false);
    });
}

void EngineRunner::drainLog(std::deque<wc::LogLine>& into) {
    std::lock_guard<std::mutex> lk(m_);
    while (!pendingLog_.empty()) {
        into.push_back(std::move(pendingLog_.front()));
        pendingLog_.pop_front();
    }
}

float EngineRunner::progress() {
    std::lock_guard<std::mutex> lk(m_);
    return progress_;
}

std::string EngineRunner::stage() {
    std::lock_guard<std::mutex> lk(m_);
    return stage_;
}

bool EngineRunner::takeResult(bool& success, wc::InstallInfo& info) {
    std::lock_guard<std::mutex> lk(m_);
    if (done_ && !delivered_) {
        delivered_ = true;
        success = success_;
        info = result_;
        return true;
    }
    return false;
}

// ---------------- Session ----------------

int Session::eventCount() const {
    return int(std::count_if(events.begin(), events.end(),
                             [this](const Event& e) { return filter == Level::All || e.level == filter; }));
}

std::string Session::logText() const {
    constexpr const char* labels[] = {"", "[info] ", "[ok] ", "[warning] "};
    std::string output;
    for (const Event& e : events) {
        if (filter != Level::All && filter != e.level)
            continue;
        if (timestamps)
            output += e.time + "  ";
        output += labels[int(e.level)] + e.message + "\r\n";
    }
    return output;
}

void Session::notify(const char* text) {
    notice = text;
    noticeTime = now;
}

void Session::append(Level level, const std::string& text) {
    if ((int)events.size() == limit) {
        if (filter == Level::All || events.front().level == filter) {
            scroll = std::max(0.f, scroll - 1);
            target = std::max(0.f, target - 1);
        }
        events.pop_front();
    }
    events.push_back({timestamp(epoch + std::time_t(now)), level, text, now});
}

void Session::appendEngine(wc::LogLevel level, const std::string& text) {
    append(map_level(level), text);
}

void Session::pumpIncoming() {
    constexpr float interval = 0.045f;
    if (incoming.empty())
        return;
    if (lastEmit < 0 || now - lastEmit >= interval) {
        auto l = incoming.front();
        incoming.pop_front();
        appendEngine(l.level, l.text);
        lastEmit = now;
    }
}

void Session::beginEngineJob(Job j, wc::JobKind kind) {
    job = j;
    jobChanged = now;
    progress = 0;
    elapsed = 0;
    stage.clear();
    noticeTime = now - 3;
    haveResult = false;
    lastOk = false;
    canceling = false;
    incoming.clear();
    lastEmit = now;
    engine.start(kind);
}

void Session::start(Job action) {
    if (job != Job::Idle || action == Job::Idle)
        return;
    switch (action) {
    case Job::Startup:
        job = Job::Startup;
        jobChanged = now;
        progress = elapsed = 0;
        noticeTime = now - 3;
        break;
    case Job::Discover:
        beginEngineJob(Job::Discover, wc::JobKind::Verify);
        startUpdateProbe();
        break;
    case Job::Verify:
        beginEngineJob(Job::Verify, wc::JobKind::Verify);
        break;
    case Job::Install:
        beginEngineJob(Job::Install, wc::JobKind::Install);
        break;
    case Job::Uninstall:
        beginEngineJob(Job::Uninstall, wc::JobKind::Uninstall);
        break;
    default:
        break;
    }
}

void Session::finishStartup() {
    if (job != Job::Startup)
        return;
    dashboardOpened = now;
    job = Job::Idle;
    start(Job::Discover);
}

void Session::finishDiscover() {
    if (!events.empty())
        lastCheck = events.back().time;
    jobChanged = now;
    job = Job::Idle;
    haveResult = false;
}

void Session::tick(float dt) {
    now += dt;
    if (!configLoaded_) {
        freezeUpdates = wc::load_config().freezeUpdates;
        configLoaded_ = true;
    }
    if (job == Job::Idle) {
        pumpIncoming();
        return;
    }
    elapsed += dt;

    if (job == Job::Startup) {
        progress = std::min(1.f, elapsed / startupDuration);
        if (elapsed >= startupDuration + readyHold)
            finishStartup();
        return;
    }

    engine.drainLog(incoming);
    {
        bool ok = false;
        wc::InstallInfo ni;
        if (engine.takeResult(ok, ni)) {
            info = ni;
            lastOk = ok;
            haveResult = true;
        }
    }

    if (job == Job::Discover) {
        progress = std::min(1.f, elapsed / Discovery::complete);
        pumpIncoming();
        if (elapsed >= Discovery::complete && haveResult && incoming.empty())
            finishDiscover();
        return;
    }

    // Install / Verify / Uninstall: progress + stage come straight from the worker.
    progress = engine.progress();
    stage = canceling ? "Cancelling..." : engine.stage();
    pumpIncoming();

    if (haveResult && !engine.running() && incoming.empty()) {
        Job finished = job;
        if (finished == Job::Install || finished == Job::Uninstall)
            installed = info.installed;
        if (!events.empty())
            lastCheck = events.back().time;
        std::string msg;
        if (canceling)
            msg = "Cancelled";
        else if (finished == Job::Install)
            msg = lastOk ? "Patch installed" : "Install failed";
        else if (finished == Job::Uninstall)
            msg = lastOk ? "Restored to original" : "Uninstall failed";
        else
            msg = lastOk ? "Verify complete" : "Install not found";
        notify(msg);
        jobChanged = now;
        job = Job::Idle;
        haveResult = false;
        canceling = false;
    }
}

void Session::cancel() {
    if (job == Job::Idle || job == Job::Discover || job == Job::Startup)
        return;
    engine.requestCancel();
    canceling = true;
    notify("Cancelling...");
}

void Session::clear() {
    events.clear();
    logChanged = now;
    scroll = target = 0;
    notify("Activity log cleared");
}

void Session::setFilter(Level selected) {
    filter = selected;
    logChanged = now;
    scroll = target = 0;
}

void Session::setFreezeUpdates(bool on) {
    freezeUpdates = on;
    wc::Config c = wc::load_config(); // preserve OverrideInstallRoot
    c.freezeUpdates = on;
    wc::save_config(c);
    notify(on ? "Update freeze ON - applies on next Install"
              : "Update freeze OFF - applies on next Install");
}

std::string Session::updateVersion() const {
    std::lock_guard<std::mutex> lk(update_->m);
    return update_->done ? update_->version : std::string();
}

std::string Session::patchSource() const {
    std::lock_guard<std::mutex> lk(update_->m);
    return update_->done ? update_->source : std::string();
}

void Session::startUpdateProbe() {
    if (probeStarted_)
        return;
    probeStarted_ = true;
    auto st = update_;
    std::thread([st] {
        wc::Sink none;
        wc::PatchSet set = wc::load_patchset(none);
        std::string up = wc::update_available(set);
        std::lock_guard<std::mutex> lk(st->m);
        st->version = up;
        st->source = set.source;
        st->done = true;
    }).detach();
}

} // namespace ui
