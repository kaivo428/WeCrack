#pragma once
// WeCrack dashboard model. The layout in menu.cpp renders these fields; session.cpp drives them
// from the real engine (core/) running on a background thread. No simulated data.
#include "core/types.h"
#include <atomic>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace ui {

enum class Job { Idle, Startup, Discover, Install, Verify, Uninstall };
enum class Level { All, Info, Success, Warning };

struct Event {
    std::string time;
    Level level;
    std::string message;
    float born;
};

// Reveal milestones for the one-off discovery animation on the dashboard (cosmetic staggering;
// the real data arrives from the engine and is gated on info.found).
struct Discovery {
    static constexpr float begin = .28f, locate = .60f, found = 1.02f;
    static constexpr float fileAt(int row) { return found + .19f * row; }
    static constexpr float filesReady = 1.80f, backups = 1.98f;
    static constexpr float checks[] = {2.28f, 2.70f, 3.12f};
    static constexpr float complete = checks[2];
};

// Runs one engine operation on a worker thread and reports progress/log/result back to the UI
// thread through a mutex-guarded channel.
class EngineRunner {
  public:
    EngineRunner() = default;
    ~EngineRunner();
    EngineRunner(const EngineRunner&) = delete;
    EngineRunner& operator=(const EngineRunner&) = delete;

    void start(wc::JobKind kind);
    bool running() const { return running_.load(); }
    void requestCancel() { cancel_.store(true); }

    void drainLog(std::deque<wc::LogLine>& into); // move any new lines into `into`
    float progress();
    std::string stage();
    bool takeResult(bool& success, wc::InstallInfo& info); // true once, when finished

  private:
    void join();
    std::thread thread_;
    std::mutex m_;
    std::deque<wc::LogLine> pendingLog_;
    float progress_ = 0;
    std::string stage_;
    std::atomic<bool> running_{false};
    std::atomic<bool> cancel_{false};
    bool done_ = false;
    bool delivered_ = false;
    bool success_ = false;
    wc::InstallInfo result_;
};

// Shared with the detached update-probe thread via shared_ptr so it outlives the Session safely.
struct UpdateState {
    std::mutex m;
    bool done = false;
    std::string version; // "" when up to date / unknown
    std::string source;  // online / cached / bundled
};

struct Session {
    static constexpr int limit = 250;
    Job job = Job::Idle;
    bool installed = false;
    bool follow = true;
    bool timestamps = true;
    bool reducedMotion = false;
    bool particles = true;
    bool freezeUpdates = false; // mirrors config; applied to WeMod on the next Install
    Level filter = Level::All;
    std::deque<Event> events;
    std::string lastCheck = "--:--:--";
    std::string stage;
    float now = 0, progress = 0;
    float jobChanged = 0, logChanged = 0;
    float dashboardOpened = 0;
    float discoveryTime() const { return job == Job::Discover ? elapsed : Discovery::complete + 1.f; }
    static constexpr float startupDuration = 4.05f, readyHold = 1.f;
    float scroll = 0, target = 0;
    std::string notice;
    float noticeTime = -3;

    // Real install snapshot (filled by the engine). Everything the panels show comes from here.
    wc::InstallInfo info;

    int eventCount() const;
    std::string logText() const;
    void notify(const char* text);
    void notify(const std::string& text) { notify(text.c_str()); }
    void start(Job action);
    void finishStartup();
    void tick(float dt);
    void cancel();
    void clear();
    void setFilter(Level selected);
    void setFreezeUpdates(bool on); // persists to config; takes effect on next Install

    std::string updateVersion() const; // available newer WeCrack version, else ""
    std::string patchSource() const;   // online / cached / bundled, else ""

  private:
    const std::time_t epoch = std::time(nullptr);
    void append(Level level, const std::string& text);
    void appendEngine(wc::LogLevel level, const std::string& text);
    void pumpIncoming();
    void finishDiscover();
    void beginEngineJob(Job job, wc::JobKind kind);
    void startUpdateProbe();

    float elapsed = 0;
    EngineRunner engine;
    std::deque<wc::LogLine> incoming; // engine log lines waiting to be revealed
    float lastEmit = -1;
    bool haveResult = false;
    bool lastOk = false;
    bool canceling = false;
    std::shared_ptr<UpdateState> update_ = std::make_shared<UpdateState>();
    bool probeStarted_ = false;
    bool configLoaded_ = false; // one-time pull of persisted prefs (freezeUpdates)
};

} // namespace ui
