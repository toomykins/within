#include "game.h"

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <thread>

#include "net/cipher.h"
#include "vm/guard.h"
#include "net/resid.h"
#include "proto/resource_msgs.h"

namespace within::game {

using Clock = std::chrono::steady_clock;

Game::Game() = default;
Game::~Game() {
    if (server_) server_->stop();
    bundles_.reset();
    sessions_.clear();  // release the heap references before the interpreter goes
    dropGiven();
}

bool Game::load(const Config& cfg, std::string& err) {
    cfg_ = cfg;
    char* rp = realpath(cfg_.dmbPath.c_str(), nullptr);
    if (rp) {
        cfg_.dmbPath = rp;
        free(rp);
    }
    dmb_ = dmb::Dmb::load(cfg_.dmbPath, &err);
    if (!dmb_) return false;
    std::string rscPath =
        cfg_.rscPath.empty() ? cfg_.dmbPath.substr(0, cfg_.dmbPath.rfind('.')) + ".rsc" : cfg_.rscPath;
    std::string rerr;
    rsc_ = dmb::Rsc::load(rscPath, &rerr);  // a world with no resources has no .rsc worth failing for
    if (rsc_)
        for (size_t i = 0; i < rsc_->resources.size(); i++) rscIndex_.emplace(rsc_->resources[i].resId, i);
    bundles_ = std::make_unique<Bundles>(rsc_.get(), [this](uint32_t ord, RscFile& f) { return fileAt(ord, f); });
    {
        size_t sl = cfg_.dmbPath.rfind('/');
        if (sl != std::string::npos && sl > 0 && chdir(cfg_.dmbPath.substr(0, sl).c_str()) != 0)
            log("chdir to the world directory failed");
        if (!cfg_.workDir.empty() && chdir(cfg_.workDir.c_str()) != 0) {
            err = "cannot make '" + cfg_.workDir + "' the working directory";
            return false;
        }
    }
    loadSkin();
    prog_ = std::make_unique<vm::Program>(heap_, *dmb_);
    interp_ = std::make_unique<vm::Interp>(*prog_);
    interp_->host = this;
    interp_->security = cfg_.security;
    interp_->startParams = cfg_.params;
    interp_->startHidden = cfg_.invisible;
    if (!logFile_.empty()) interp_->setLogFile(logFile_);
    interp_->logSink = [this](std::string_view s) { log(std::string(s)); };
    interp_->iconMacro = [this](const Value& v) { return iconMacroText(v); };
    return true;
}

bool Game::listen(std::string& err) {
    net::ServerConfig nc;
    nc.bindAddr = cfg_.bindAddr;
    nc.port = cfg_.port;
    nc.guestCkey = cfg_.guestCkey;
    nc.linkSecret = cfg_.linkSecret;
    nc.hubHost = cfg_.hubHost;
    nc.hubPort = cfg_.hubPort;
    nc.onLinked = cfg_.onLinked;
    nc.maxOutBytes = 32u << 20;  // a burst on a large world is several MB
    nc.maxFrame = proto::kMaxResourcePacketData + proto::kResourceDataHeaderLen + 1;  // a file a player gives
    // The server outlives this world when it reboots, so it holds the log and not the game.
    nc.log = [log = cfg_.log](const std::string& s) {
        if (log) log("net: " + s);
    };
    std::vector<uint16_t> ports = cfg_.ports;
    if (cfg_.port || ports.empty()) ports = {cfg_.port};
    for (size_t i = 0;; i++) {
        nc.port = ports[i];
        server_ = std::make_unique<net::Server>(nc);
        if (server_->listen(err)) break;
        if (i + 1 == ports.size()) {
            err = "cannot open port " + std::to_string(ports[i]) + " of " + cfg_.bindAddr + ": " + err;
            return false;
        }
    }
    server_->start();
    interp_->worldPort = port();
    return true;
}

Game::Carried Game::handOver() {
    return {std::move(server_), std::move(pendingConnects_), std::move(topicQ_), interp_->logFile()};
}

void Game::takeOver(Carried c) {
    server_ = std::move(c.server);
    pendingConnects_ = std::move(c.connects);
    topicQ_ = std::move(c.topics);
    logFile_ = std::move(c.logFile);
}

void Game::startWorld() {
    interp_->worldPort = server_ ? port() : cfg_.port;
    interp_->netSeqStart = uint32_t(placedCount(true) + placedCount(false) + 1);
    // The placed objs are announced by their ordinal, 0..P-1. When they hold the obj table's first P ids and nothing
    // else does (nothing a constructor made sits among them), an obj made later is announced by its table id. If their
    // constructors made objs too, the table's low ids are shared with objs made at boot, and the ids of the objs made
    // later are moved up by P so that no two objs ever share a slot.
    objSlotShift_ =
        interp_->heap.table(Tag::Obj).bound() == uint32_t(placedCount(false)) ? 0u : uint32_t(placedCount(false));
    interp_->startWorld();
    nextMobOrd_ = placedCount(true);
    nextNetid_ = uint16_t(placedCount(true) + placedCount(false) + 1);
    booted_ = false;
}

int Game::tickLagMs() const {
    if (cfg_.tickMs > 0) return cfg_.tickMs;
    if (interp_) return interp_->tickLagMs();
    return dmb_->world.tickLag > 0 ? dmb_->world.tickLag : 100;
}

vm::Ending Game::run() {
    startWorld();
    auto next = Clock::now();
    while (!askedToStop()) {
        next += std::chrono::milliseconds(tickLagMs());
        for (;;) {
            pump();
            auto now = Clock::now();
            if (now >= next || askedToStop()) break;
            std::this_thread::sleep_for(std::min<Clock::duration>(next - now, std::chrono::milliseconds(2)));
        }
        if (askedToStop()) break;
        if (cfg_.requests && cfg_.requests->reboot.exchange(false)) interp_->reboot(Value::number(3));
        auto began = Clock::now();
        if (began > next + std::chrono::milliseconds(10)) next = began;
        stepClock();
        if (cfg_.onTick) cfg_.onTick();
        if (interp_->ended()) break;
    }
    return endWorld();
}

// The end of the world as its players see it: Del() and Logout() for each, with nothing they output reaching the player
// any more; then either word that the world reboots, on which the client logs in again over the same connection, or a
// goodbye.
vm::Ending Game::endWorld() {
    interp_->endWorld();
    const bool reboot = interp_->ending() == vm::Ending::Reboot;
    if (!reboot) interp_->runWorldDel();
    std::vector<net::ConnId> stay;
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        s.hold = false;
        flushHeld(s);
        if (s.ended && s.phase != Session::Phase::Closed) sayGoodbye(s);
        if (s.phase == Session::Phase::Closed) continue;
        for (const auto& p : pending_)
            if (p.second.sess == s.id && (p.second.kind == Pending::Alert || p.second.kind == Pending::Input)) {
                Bytes b;
                put32(b, p.second.wireId);
                b.push_back(p.second.kind == Pending::Alert);
                sendFrame(s, ft::PromptGone, b);
            }
        stay.push_back(kv.first);
        closeSession(s);
    }
    if (server_)
        for (net::ConnId id : stay) {
            if (reboot) {
                server_->askRelogin(id);
            } else {
                server_->send(id, ft::SessionEnd, {0, 0});
                server_->close(id);
            }
        }
    return reboot ? vm::Ending::Reboot : vm::Ending::Shutdown;
}

// The network half of the loop: take what arrived, advance each session's own state machine. Cheap enough to
// call every couple of milliseconds, so a frame is answered promptly without waiting for the next tick.
void Game::pump() {
    auto t0 = Clock::now();
    std::vector<net::Event> evs;
    if (server_) server_->poll(evs);
    for (auto& e : evs) onEvent(e);
    std::vector<Session*> live;
    for (auto& kv : sessions_) live.push_back(kv.second.get());
    for (Session* s : live) tickSession(*s);
    sendFiles(live);
    pumpUs_ += std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
    heartbeat.fetch_add(1, std::memory_order_relaxed);
}

TickMetrics Game::drainMetrics() {
    TickMetrics m;
    std::swap(m, metrics_);
    return m;
}

// The world half: run every ready task, tell each client what changed, run what the players sent, advance the clock.
void Game::stepClock() {
    tick_++;
    turfLogStep();
    chainSweep();
    if (tick_ % 512 == 0) sigSweep();
    for (auto& kv : sessions_)
        if (kv.second->phase == Session::Phase::Live) kv.second->hold = true;
    auto us = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::micro>(b - a).count();
    };
    auto t0 = Clock::now();
    // Scheduler bookkeeping runs outside any proc; a fault there costs this tick's work, not the server.
    std::string why;
    Clock::time_point t1 = t0, t2 = t0;
    double commandUs = 0;
    std::function<void()> commands = [&] {
        sweepPending();
        t1 = Clock::now();
        if (!booted_ && (interp_->bootDone || interp_->now() > 0)) {  // players come in while world/New() sleeps
            booted_ = true;
            std::vector<net::Event> held;
            held.swap(pendingConnects_);
            for (auto& e : held) onConnected(e);
        }
        std::string fwhy;
        for (auto& kv : sessions_)
            if (kv.second->ended) {
                kv.second->hold = false;
                flushHeld(*kv.second);
                if (kv.second->phase != Session::Phase::Closed) sayGoodbye(*kv.second);
            } else if (kv.second->phase == Session::Phase::Live) {
                Session& s = *kv.second;
                if (s.emptyInView) {
                    s.emptyInView = false;
                    s.afterCells.push_back({ft::InView, Bytes{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}});
                }
                // One client's frame reads DM state of every kind; a fault in it costs that client's frame.
                if (!vm::guard::guarded(
                        [&] {
                            syncMob(s);
                            statDrive(s);
                            clientVerbDrive(s);
                            animPrelude(s);
                            mediaTick(s);
                            viewDiff(s);
                            contentsDrive(s);
                            releaseFlickIds(s);
                            visDrive(s);
                            animFlush(s);
                        },
                        fwhy))
                    log("internal fault building the frame for " + s.ckey + ": " + fwhy);
                sendMobTick(s);
                s.hold = false;
                flushHeld(s);
            } else {
                kv.second->hold = false;
            }
        t2 = Clock::now();
        if (interp_->ending() == vm::Ending::None) {
            answerInbox();
            runTopics();
        }
        commandUs = us(t2, Clock::now());
    };
    // Its first tick a world always gets, but it may fall asleep with world/New() still running.
    const bool asleep = booted_ && sessions_.empty() && pendingConnects_.empty() && interp_->sleepsOffline();
    if (!vm::guard::guarded(
            [&] {
                if (asleep)
                    commands();
                else
                    interp_->stepTick(&commands);
            },
            why))
        log("internal fault in the scheduler: " + why);
    if (t1 == t0) {  // the world was deleted before the tick's frame
        t1 = t2 = Clock::now();
    }
    double tot = us(t0, Clock::now()) + pumpUs_;
    metrics_.vm.push_back(us(t0, t1) + commandUs);
    metrics_.broadcast.push_back(us(t1, t2));
    metrics_.pump.push_back(pumpUs_);
    metrics_.total.push_back(tot);
    if (tot > tickLagMs() * 1000.0) metrics_.overBudget++;
    metrics_.ticks++;
    pumpUs_ = 0;
    heartbeat.fetch_add(1, std::memory_order_relaxed);
    if (server_) {
        uint64_t b = server_->stats().bytesOut.load();
        metrics_.wire.push_back(b - lastBytesOut_);
        lastBytesOut_ = b;
    }
}

}  // namespace within::game
