// Sessions: the phased delivery of the world-init burst, the client frames that follow it, movement and
// verbs, and the per-tick diff.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "game.h"
#include "net/resid.h"
#include "proto/resource_msgs.h"
#include "vm/guard.h"
#include "vm/ops.h"

namespace within::game {

using Clock = std::chrono::steady_clock;

namespace {

void dirDelta(uint8_t dir, int& dx, int& dy) {
    dx = dy = 0;
    if (dir & 0x01) dy++;
    if (dir & 0x02) dy--;
    if (dir & 0x04) dx++;
    if (dir & 0x08) dx--;
}

uint32_t rd32(const Bytes& b, size_t at) {
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}

Bytes idBody(uint32_t id) {
    Bytes b;
    put32(b, id);
    return b;
}

}  // namespace

void Game::onEvent(net::Event& e) {
    using K = net::Event::Kind;
    if (e.kind == K::Topic) {
        queueTopic(e);
        return;
    }
    if (e.kind == K::Connected) {
        if (!booted_)
            pendingConnects_.push_back(std::move(e));
        else
            onConnected(e);
        return;
    }
    auto it = sessions_.find(e.id);
    if (e.kind == K::Disconnected) {
        if (it == sessions_.end()) {
            pendingConnects_.erase(std::remove_if(pendingConnects_.begin(), pendingConnects_.end(),
                                                  [&](const net::Event& p) { return p.id == e.id; }),
                                   pendingConnects_.end());
            return;
        }
        log("session " + it->second->ckey + " closed: " + e.reason);
        answerInbox(*it->second);
        closeSession(*it->second);
        sessions_.erase(it);
        return;
    }
    if (it == sessions_.end()) return;
    Session& s = *it->second;
    if (e.type == 0x00b7) {  // the client's post-login prod
        s.sawB7 = true;
        return;
    }
    constexpr size_t kMaxHeld = 8192;
    if (s.phase != Session::Phase::Live) {
        if (s.queued.size() < kMaxHeld) s.queued.push_back(std::move(e));
        return;
    }
    constexpr uint32_t kFilesAtOnce = 256;
    if ((e.type == 0x003c || e.type == proto::type::ResourceData) && s.rscNow < kFilesAtOnce) {
        s.rscNow++;
        if (e.type == 0x003c)
            handleResourceAnnounce(s, e.body);
        else
            handleResourceRequest(s, e.body);
        return;
    }
    if (s.inbox.size() >= kMaxHeld) return;
    s.inbox.push_back(std::move(e));
}

bool Game::injectFrame(uint16_t type, Bytes body, size_t copies) {
    for (auto& kv : sessions_) {
        if (kv.second->phase != Session::Phase::Live) continue;
        for (size_t i = 0; i < copies; i++) {
            net::Event e;
            e.kind = net::Event::Kind::Frame;
            e.id = kv.first;
            e.type = type;
            e.body = body;
            onEvent(e);
        }
        answerInbox();
        return true;
    }
    return false;
}

void Game::dropAllSessions() {
    std::vector<net::ConnId> ids;
    for (auto& kv : sessions_) ids.push_back(kv.first);
    for (net::ConnId id : ids) {
        net::Event e;
        e.kind = net::Event::Kind::Disconnected;
        e.id = id;
        e.reason = "test";
        onEvent(e);
    }
}

void Game::answerInbox(Session& s) {
    // Every frame can run DM; one client's burst must not hold the tick for everyone, so the rest wait for the next.
    constexpr size_t kPerTick = 512;
    std::vector<net::Event> q;
    q.swap(s.inbox);
    size_t n = std::min(q.size(), kPerTick);
    for (size_t i = 0; i < n; i++) {
        if (s.ended || s.phase == Session::Phase::Closed) break;
        onFrame(s, q[i]);
    }
    if (n < q.size() && s.phase != Session::Phase::Closed)
        s.inbox.insert(s.inbox.begin(), std::make_move_iterator(q.begin() + std::ptrdiff_t(n)),
                       std::make_move_iterator(q.end()));
}

void Game::answerInbox() {
    std::vector<Session*> live;
    for (auto& kv : sessions_) live.push_back(kv.second.get());
    for (Session* s : live) {
        if (s->ended || s->inbox.empty() || s->phase != Session::Phase::Live) continue;
        std::string why;
        if (!vm::guard::guarded([&] { answerInbox(*s); }, why)) log("internal fault answering " + s->ckey + ": " + why);
    }
}

void Game::onConnected(net::Event& e) {
    auto s = std::make_unique<Session>();
    s->id = e.id;
    s->ckey = e.ckey;
    s->apprId = e.ckey + '\x01' + std::to_string(e.id);
    s->major = net::kServerMajor;  // the server always answers with its own build, whatever the client announced
    s->buildMinor = net::kServerBuild;
    Session* sp = s.get();
    sessions_[e.id] = std::move(s);
    log("session " + sp->ckey + " connected from " + (e.address.empty() ? e.peer : e.address + " through " + e.peer));
    sp->computerId = e.computerId;
    sp->peerAddr = e.address.empty() ? e.peer.substr(0, e.peer.rfind(':')) : e.address;
    if (e.handshake.proto) {
        sp->clientMajor = e.handshake.proto;  // field2 is a compat constant, not the version
        sp->clientBuild = e.handshake.extended ? e.handshake.buildMinor() : 0;
        sp->clientZone = e.handshake.zone;
    }
    askBan(*sp, !e.address.empty());
}

void Game::askBan(Session& s, bool linked) {
    vm::Interp& in = *interp_;
    const int wt = in.prog.typeByPath("/world");
    const DmString* name = heap_.strings().find("IsBanned");
    vm::ProcInfo* p = name && wt >= 0 ? in.prog.findProc(wt, name) : nullptr;
    Value banned;
    s.phase = Session::Phase::AwaitBan;
    if (p && p->d && (linked || s.peerAddr != "127.0.0.1")) {
        in.lastSlept = nullptr;
        banned = in.callFromNative(p, in.world(),
                                   {in.str(s.ckey), in.str(s.peerAddr),
                                    s.computerId ? in.str(std::to_string(s.computerId)) : Value(), in.str("seeker")});
        if (in.lastSlept && !in.lastSlept->finished) {
            in.onFinish(in.lastSlept, [this, id = s.id](Value r) {
                auto it = sessions_.find(id);
                if (it != sessions_.end() && it->second->phase == Session::Phase::AwaitBan) answerBan(*it->second, r);
            });
            in.lastSlept = nullptr;
            return;
        }
    }
    answerBan(s, banned);
}

void Game::answerBan(Session& s, const Value& banned) {
    vm::Interp& in = *interp_;
    const List* l = banned.isList() ? banned.list() : nullptr;
    if (truthy(banned) && !(l && truthy(l->assocGet(in.str("Login"))))) {
        log("Denied access to '" + s.ckey + "' connecting from " + s.peerAddr);
        for (const char* key : {"message", "desc"}) {
            const Value text = l ? l->assocGet(in.str(key)) : Value();
            if (!text.isString()) continue;
            const std::string say = "Banned by host: " + std::string(text.str()->view()) + "\n";
            Bytes b(say.begin(), say.end());
            b.push_back(0);
            sendFrame(s, ft::HostMessage, b);
            break;
        }
        sendFrame(s, ft::SessionEnd, {10, 0});
        server_->close(s.id);
        s.phase = Session::Phase::Closed;
        return;
    }
    // A player who joins again ends the connection they had, whose client is gone before the new one is made. The
    // latest connection stays, also when an earlier one had to wait longer for its answer.
    if (cfg_.guestCkey.empty()) {
        std::vector<Session*> same;  // from the first to the last
        for (auto& kv : sessions_)
            if (kv.second->phase != Session::Phase::Closed && vm::ckeyOf(kv.second->ckey) == vm::ckeyOf(s.ckey))
                same.push_back(kv.second.get());
        const bool last = same.back() == &s;
        for (Session* x : same) {
            if (last ? x == &s : x != &s) continue;
            x->hold = false;
            flushHeld(*x);
            sendFrame(*x, ft::SessionEnd, {3, 0});
            server_->close(x->id);
            closeSession(*x);
        }
        if (!last) return;
    }
    s.phase = Session::Phase::AwaitProd;
    startSession(s);
}

void Game::closeSession(Session& s) {
    s.phase = Session::Phase::Closed;
    uploadDrop(s);
    dropPending(s);
    if (statFlight_.pending && statFlight_.sess == s.id) statDrop();
    for (const auto& e : s.screen) screenLose(s, e);
    s.screen.clear();
    appr_.releaseClient(s.apprKey());
    interp_->endClient(std::exchange(s.client, Value()));
    knownForget(s);
    s.rscWaiting.clear();
    s.rscWords = 0;
    s.rscActive.clear();
    if (std::all_of(sessions_.begin(), sessions_.end(),
                    [](const auto& o) { return o.second->phase == Session::Phase::Closed; }))
        bundles_->forget();
}

void Game::clientEnded(const Value& client) {
    Session* s = sessionFor(client);
    if (!s) return;
    s->ended = true;
    s->client = s->mob = Value();
}

void Game::sayGoodbye(Session& s) {
    log("session " + s.ckey + " sent away");
    sendFrame(s, 0x0000, {1, 0});
    if (server_) server_->close(s.id);
    s.phase = Session::Phase::Closed;
}

// Whether output text holds a \icon[] naming a minted resource, which the client must hear of first.
bool Game::textWearsMint(const Bytes& body) const {
    static constexpr char kSrc[] = "SRC=[0xc";
    auto it = body.begin();
    while ((it = std::search(it, body.end(), kSrc, kSrc + sizeof kSrc - 1)) != body.end()) {
        it += sizeof kSrc - 1;
        uint32_t ord = 0;
        for (int n = 0; n < 6 && it != body.end() && std::isxdigit(*it); n++, ++it)
            ord = ord << 4 | uint32_t(*it <= '9' ? *it - '0' : (*it | 0x20) - 'a' + 10);
        if (ord >= dmb_->resourceRefs.size()) return true;
    }
    return false;
}

void Game::sendFrame(Session& s, uint16_t type, const Bytes& body) {
    if (s.phase == Session::Phase::Closed) return;
    if (type != ft::Appearance && type != ft::ResourceList && type != ft::VerbEntry && type != ft::InView)
        sendMobTick(s);
    if (s.hold) {
        s.held.push_back({type, body});
        return;
    }
    if (type == ft::ResourceList) {
        const bool told = std::exchange(s.listSent, true);
        if (body.empty() && (told || s.minted < mint_.size())) {  // from sendMintExtension()
            Bytes grown;
            for (; s.minted < mint_.size(); s.minted++) {
                put32(grown, mint_[s.minted].resId);
                grown.push_back(mint_[s.minted].kind);
            }
            if (!grown.empty()) deliver(s, type, grown);
            return;
        }
    }
    if (type == ft::Text && s.listSent && s.minted < mint_.size() && textWearsMint(body)) sendMintExtension(s);
    if (type == ft::Appearance) {
        if (body.size() < 4) return;
        uint32_t id = rd32(body, 0);
        if (!s.sent26.insert(id).second) return;  // this session already holds that definition
        s.held26[id] = body;
        // An appearance may wear a resource minted since the client was last told: the list grows first.
        if (s.listSent && s.minted < mint_.size()) sendFrame(s, ft::ResourceList, {});
    }
    if (type == ft::Appearance)
        for (const Bytes& v : freshVerbs(s, body)) sendFrame(s, ft::VerbEntry, v);
    if (type == ft::Ack09 && body.size() >= 4 && s.ack09Tail.empty()) s.ack09Tail.assign(body.begin() + 4, body.end());
    deliver(s, type, body);
}

void Game::deliver(Session& s, uint16_t type, const Bytes& body) {
    if (frameTap) frameTap(s.ckey, type, body);
    if (server_) server_->send(s.id, type, body);
}

Session* Game::addLocalGuest(const std::string& ckey, uint32_t build) {
    auto s = std::make_unique<Session>();
    s->id = net::ConnId(sessions_.size() + 1000);
    s->ckey = ckey;
    s->clientBuild = build;
    s->major = net::kServerMajor;
    s->buildMinor = net::kServerBuild;
    Session* sp = s.get();
    sessions_[s->id] = std::move(s);
    bindMob(*sp);
    sp->burst = buildBurstFor(*sp);
    sp->phase = Session::Phase::Live;
    return sp;
}

// A reply frame that names an appearance flushes that definition first.
void Game::sendReply(Session& s, uint16_t type, const Bytes& body) {
    if ((type == ft::Ack09 || type == 0x0024) && body.size() >= 8) flush26(s, rd32(body, 4));
    sendFrame(s, type, body);
}

void Game::flush26(Session& s, uint32_t appid) {
    if (auto held = s.held26.find(appid); held != s.held26.end())
        return sendFrame(s, ft::Appearance, Bytes(held->second));
    auto it = wi26_.find(appid);
    if (it == wi26_.end()) return;
    sendFrame(s, ft::Appearance, it->second);
}

void Game::sendPhase(Session& s, size_t from, size_t to) {
    for (size_t i = from; i < to && i < s.burst.size(); i++) sendFrame(s, s.burst[i].type, s.burst[i].body);
}

void Game::send6ATail(Session& s) {
    if (s.sent6A || s.tail6A.empty()) return;
    s.sent6A = true;
    if (s.tail6A.size() >= 22) flush26(s, rd32(s.tail6A, 18));
    sendFrame(s, ft::StatBind, statSplice(s, s.tail6A));
}

std::vector<OutFrame> Game::burstForGuest(const std::string& ckey, uint32_t major) {
    Session s;
    s.ckey = ckey;
    s.major = major;
    bindMob(s);
    std::vector<OutFrame> burst = buildBurstFor(s);
    for (const auto& e : s.screen) screenLose(s, e);
    knownForget(s);
    return burst;
}

// Connects the session to the world: a /client, a mob made of world.mob, then the mob's Login(), whose default places
// it on the first turf that lets it in. A world that declares no /client type has no client object to build; its mob is
// made and logged in the same way.
void Game::bindMob(Session& s) {
    vm::Interp& in = *interp_;
    s.client = in.connectClient(s.ckey, s.peerAddr, int(s.clientMajor), int(s.clientBuild), s.clientZone, s.computerId);
    if (s.ended) s.client = Value();
    if (s.ended) return;
    if (!s.client.isNull()) {
        imagesOf_[&s] = &s, screensOf_[&s.screen] = &s;
        imagesStale_.push_back(&s);
        adoptClientMob(s);
        return;
    }
    int t = in.prog.typeByPath(worldMobPath());
    if (t < 0) t = in.prog.typeByPath("/mob");
    if (t < 0) return;
    s.mob = in.instantiate(t);
    setVarOf(s.mob, "key", in.str(s.ckey));
    for (const char* proc : {"New", "Login"}) {
        const DmString* n = heap_.strings().find(proc);
        vm::ProcInfo* p = n ? in.prog.findProc(t, n) : nullptr;
        if (p)
            in.callFromNative(p, s.mob, {}, s.mob);
        else if (std::strcmp(proc, "Login") == 0)
            in.defaultLogin(in.atomOf(s.mob));
        if (std::strcmp(proc, "New") == 0)
            setVarOf(s.mob, "name", in.str(s.ckey)), setVarOf(s.mob, "gender", in.str("neuter"));
    }
}

void Game::adoptClientMob(Session& s) { s.mob = varOf(s.client, "mob"); }

void Game::startSession(Session& s) {
    bindMob(s);
    if (s.ended) return;  // sent away by its own New()
    if (s.client.isHeap() && !s.mob.isHeap()) {
        // The world's /client/New is still running; the mob
        // exists when it returns, and the burst is built for that mob.
        s.phase = Session::Phase::AwaitMob;
        log("session " + s.ckey + " waiting for its mob");
        return;
    }
    beginSession(s);
}

void Game::beginSession(Session& s) {
    s.burst = buildBurstFor(s);
    log("session " + s.ckey + " bound at (" + std::to_string(s.ms.mobX) + "," + std::to_string(s.ms.mobY) + "," +
        std::to_string(s.ms.mobZ) + ")");
    {  // what the burst is made of, by frame type
        std::map<uint16_t, std::pair<size_t, size_t>> by;
        size_t total = 0;
        for (const auto& f : s.burst) {
            by[f.type].first++;
            by[f.type].second += f.body.size();
            total += f.body.size();
        }
        std::string line = "session " + s.ckey + " burst: " + std::to_string(s.burst.size()) + " frames, " +
                           std::to_string(total) + " bytes;";
        for (const auto& kv : by) {
            char b[64];
            std::snprintf(b, sizeof b, " 0x%04x=%zux/%zuB", kv.first, kv.second.first, kv.second.second);
            line += b;
        }
        log(line);
    }
    size_t n = s.burst.size();
    s.iCD = s.i38 = n;
    for (size_t i = 0; i < n; i++) {
        if (s.burst[i].type == ft::BlankCd && s.iCD == n) s.iCD = i;
        if (s.burst[i].type == ft::Bind38 && s.i38 == n) s.i38 = i;
    }
    s.tail = n;
    if (n && s.burst[n - 1].type == ft::StatBind) {
        s.tail = n - 1;
        s.tail6A = s.burst[n - 1].body;
    }
    if (s.iCD == n || s.i38 == n || s.i38 < s.iCD || s.i38 >= s.tail) {
        // not splittable: stream it all
        sendPhase(s, 0, s.tail);
        send6ATail(s);
        s.phase = Session::Phase::Live;
        flushEarly(s);
        return;
    }
    sendPhase(s, 0, s.iCD);
    s.phase = Session::Phase::AwaitProd;
    s.prodDeadline = Clock::now() + std::chrono::milliseconds(150);
}

void Game::tickSession(Session& s) {
    if (s.ended) return;
    auto now = Clock::now();
    if (s.phase == Session::Phase::AwaitMob) {
        adoptClientMob(s);
        if (!s.mob.isHeap()) return;
        beginSession(s);
    }
    if (s.phase == Session::Phase::AwaitProd && (s.sawB7 || now >= s.prodDeadline)) {
        if (!s.sawB7) sendFrame(s, s.burst[s.iCD].type, s.burst[s.iCD].body);
        sendPhase(s, s.iCD + 1, s.i38 + 1);
        s.phase = Session::Phase::Drain;
        s.drainDeadline = now + std::chrono::milliseconds(50);
    } else if (s.phase == Session::Phase::Drain && now >= s.drainDeadline) {
        s.phase = Session::Phase::Live;
        answerQueued(s);
        sendPhase(s, s.i38 + 1, s.tail);
        send6ATail(s);
        flushEarly(s);
    }
}

void Game::answerQueued(Session& s) {
    std::vector<net::Event> q;
    q.swap(s.queued);
    for (auto& e : q) onFrame(s, e);
}

void Game::onFrame(Session& s, net::Event& e) {
    syncMob(s);  // usr is the body the player is in now
    if (e.type == 0x003c) {
        handleResourceAnnounce(s, e.body);
        return;
    }
    if (e.type == 0x0081) {
        handleTopic(s, std::string(e.body.begin(), e.body.end()));
        return;
    }
    if (e.type == 0x0064) {
        onPendingInput(s);
        return;
    }
    if (e.type == 0x0028) {
        onUpload(s, e.body);
        return;
    }
    if (e.type == 0x0063) {
        onInputResolve(s, e.body);
        return;
    }
    if (e.type == 0x0039) {
        onListResolve(s, e.body, false);
        return;
    }
    if (e.type == 0x003f) {
        onListResolve(s, e.body, true);
        return;
    }
    if (e.type == proto::type::ResourceData) {
        handleResourceRequest(s, e.body);
        return;
    }
    proto::Msg m;
    std::string err;
    if (!proto::decode(proto::Dir::ClientToServer, e.type, e.body, m, err)) {
        if (e.type == 0x0002) log("session " + s.ckey + " command not understood: " + err);
        return;
    }
    if (auto* mv = std::get_if<proto::Move>(&m))
        handleMove(s, mv->dir);
    else if (auto* v = std::get_if<proto::VerbInvoke>(&m))
        handleVerb(s, *v);
    else if (auto* c = std::get_if<proto::Click>(&m))
        handleClick(s, *c);
    else if (auto* mx = std::get_if<proto::MouseExt>(&m))
        handleMouseExt(s, *mx);
    else if (auto* hv = std::get_if<proto::MouseHover>(&m))
        handleHover(s, *hv);
    else if (auto* wr = std::get_if<proto::WingetReply>(&m))
        onWingetReply(s, *wr);
    else if (auto* ar2 = std::get_if<proto::AlertReply>(&m))
        onAlertReply(s, *ar2);
    else if (auto* ir = std::get_if<proto::InputReply>(&m))
        onInputReply(s, *ir);
    else if (auto* mr = std::get_if<proto::MeasureTextReply>(&m))
        onMeasureReply(s, *mr);
    else if (auto* st = std::get_if<proto::StatTabSelect>(&m))
        onStatTab(s, *st);
    else if (auto* ar = std::get_if<proto::AtomResync>(&m))
        handleResync(s, ar->type, ar->ids);
    else if (auto* ack = std::get_if<proto::SessionAck>(&m)) {
        if (ack->type == 0x000b)
            sendFrame(s, ft::Ack09, proto::encodeAck09(ack->counter, s.ack09Tail));
        else if (ack->type == 0x0019) {
            sendFrame(s, 0x0018, {});
            send6ATail(s);
        }
    }
}

void Game::handleResync(Session& s, uint16_t type, const std::vector<uint32_t>& ids) {
    if (type == 0x0073) {  // the client freed these appearances: the next bind of each defines it again
        std::set<uint32_t> freed;
        for (uint32_t id : ids) {
            s.sent26.erase(id);
            appr_.markFreed(s.apprKey(), id);
            freed.insert(id);
        }
        // The client frees in the middle of a burst of ours: a bind sent after it chose what to free, and before it
        // told us, names an id it no longer holds, and the atom stays blank until the client's poll (about a second)
        // is answered. What a view entry was last bound to is exactly what such a bind named, so every freed id that
        // an entry still wears is defined again now, ahead of anything the client could draw from it.
        for (ViewEnt& e : s.view) {
            if (!freed.count(e.appid)) continue;
            Atom* a = interp_->atomOf(e.obj);
            if (!a || a->deleted()) continue;
            std::vector<Bytes> kids;
            OvSink sink = sinkFor(s, kids);
            Bytes body = movableFlyweight(0, interp_->prog.types[a->vmFlags]->path, e.isMob, e.obj, &sink);
            uint32_t now = appr_.alloc(Bytes(body.begin() + 4, body.end()));
            for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
            if (now != e.appid) continue;  // it looks different now: the next view diff binds the new look
            for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(now >> (8 * i));
            if (!appr_.wasSent(s.apprKey(), now)) sendFrame(s, ft::Appearance, body);
            appr_.markSent(s.apprKey(), now);
        }
        return;
    }
    if (type == 0x000c) {  // the appearance-table poll
        for (uint32_t id : ids) {
            // The client holds the definition again once this is answered, so a later bind must not send it twice.
            auto it = s.held26.find(id);
            if (it != s.held26.end()) {
                if (server_) server_->send(s.id, ft::Appearance, it->second);
                s.sent26.insert(id);
                appr_.markSent(s.apprKey(), id);
                continue;
            }
            auto w = wi26_.find(id);
            if (w != wi26_.end()) {
                sendFrame(s, ft::Appearance, w->second);
                appr_.markSent(s.apprKey(), id);
                continue;
            }
            Bytes b{0x3a};
            put32(b, id);
            if (server_) server_->send(s.id, 0x00c7, b);
        }
        return;
    }
    if (type == 0x003d) {  // placed objs by slot: the world-init list numbers them from 0
        for (uint32_t id : ids) {
            Bytes b = idBody(id);
            sendFrame(s, 0x006f, b);
        }
        return;
    }
    // 0x0b: the mob table. A poll names thousands of ids, so what each is looked up in is indexed once.
    std::unordered_map<uint32_t, const Session*> ownerOf;
    for (auto& kv : sessions_)
        if (kv.second->phase != Session::Phase::Closed) ownerOf[uint32_t(kv.second->ms.selfRef)] = kv.second.get();
    std::unordered_map<uint32_t, const ViewEnt*> heldMob;
    for (const ViewEnt& e : s.view)
        if (e.isMob) heldMob.emplace(e.slot, &e);
    for (uint32_t id : ids) {
        const Session* owner = nullptr;
        if (auto o = ownerOf.find(id); o != ownerOf.end()) owner = o->second;
        // Only the player's own client holds the look built for its own body (ms.bound); every other client was
        // sent the mob under the id its view entry names, and that is the one it is answered with.
        if (owner != &s) {
            const ViewEnt* held = nullptr;
            if (auto h = heldMob.find(id); h != heldMob.end()) held = h->second;
            Atom* a = held ? interp_->atomOf(held->obj) : nullptr;
            uint32_t appid = held ? held->appid : 0;
            if (!held && owner) {
                // A player's mob this client holds no entry for: it is answered with the look every other client
                // gets, defined to it first.
                a = interp_->atomOf(owner->mob);
                if (a && !a->deleted()) {
                    std::vector<Bytes> kids;
                    OvSink sink = sinkFor(s, kids);
                    Bytes body = movableFlyweight(0, interp_->prog.types[a->vmFlags]->path, true, owner->mob, &sink);
                    appid = appr_.alloc(Bytes(body.begin() + 4, body.end()));
                    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
                    for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
                    if (!appr_.wasSent(s.apprKey(), appid)) sendFrame(s, ft::Appearance, body);
                    appr_.markSent(s.apprKey(), appid);
                }
            }
            if (!a || a->deleted()) {
                sendFrame(s, 0x006e, idBody(id));
                continue;
            }
            Bytes b = idBody(id);
            put32(b, appid);
            b.push_back(0);
            sendReply(s, ft::Ack09, b);
            continue;
        }
        Bytes b = idBody(id);
        put32(b, owner->ms.bound);
        b.push_back(0);
        sendReply(s, ft::Ack09, b);
    }
}

void Game::handleMove(Session& s, uint8_t dir) {
    int dx, dy;
    dirDelta(dir, dx, dy);
    if (dx == 0 && dy == 0) return;
    if (dir != 1 && dir != 2 && dir != 4 && dir != 8 && dir != 5 && dir != 9 && dir != 6 && dir != 10) return;
    vm::Interp& in = *interp_;
    Atom* mob = in.atomOf(s.mob);
    if (!mob) return;
    int x = 0, y = 0, z = 0;
    in.coordsOf(mob, x, y, z);
    const char* procName = dir == 1   ? "North"
                           : dir == 2 ? "South"
                           : dir == 4 ? "East"
                           : dir == 8 ? "West"
                           : dir == 5 ? "Northeast"
                           : dir == 9 ? "Northwest"
                           : dir == 6 ? "Southeast"
                                      : "Southwest";
    const DmString* nm = heap_.strings().find(procName);
    int ct = s.client.isHeap() ? in.typeOf(s.client) : -1;
    if (vm::ProcInfo* p = nm && ct >= 0 ? in.prog.findProc(ct, nm) : nullptr)
        in.callFromNative(p, s.client, {}, s.mob);
    else
        in.clientStepDefault(s.client, s.mob, dir, s.mob);
    // A body swapped by the procs is the next frame's to sync; a proc that slept moves it later, and the view diff
    // sends that.
    if (s.client.isHeap() && !varOf(s.client, "mob").identical(s.mob)) return;
    mob = in.atomOf(s.mob);
    if (!mob) return;
    int nx = 0, ny = 0, nz = 0;
    in.coordsOf(mob, nx, ny, nz);
    if (nx < 1) return;  // off the map: the view diff clears the client's view
    const bool stayed = nx == x && ny == y && nz == z;
    const bool moved = !stayed && nx == x + dx && ny == y + dy && nz == z;
    // Anywhere else was an override's doing, a jump the view diff sends.
    if (!stayed && !moved) return;
    // A body of a type with no dir var (the engine keeps the facing for it) is turned here, as the move would have.
    if (mob->type()->slotOf(in.prog.nm.dir) == ObjType::kNoSlot) setDir(s.mob, dir);
    dir = dirOf(s.mob);
    s.ms.mobX = nx, s.ms.mobY = ny, s.ms.mobZ = nz;
    log("session " + s.ckey + (moved ? " moved to (" : " blocked at (") + std::to_string(nx) + "," +
        std::to_string(ny) + ")");

    ViewExtent view = viewExtent(&s);
    auto eyeAxis = [&](int v, int mx, int span) { return mx <= 0 || span < mx ? v : mx / 2 + 1; };
    int eyeX = eyeAxis(nx, dmb_->grid.maxX, view.width()), eyeY = eyeAxis(ny, dmb_->grid.maxY, view.height());
    s.ms.eyeX = eyeX, s.ms.eyeY = eyeY;
    s.ms.eyeTX = nx, s.ms.eyeTY = ny;
    s.ms.live = true;

    slideWindow(s, eyeX, eyeY, nz);

    // The facing is sent once per change; a repeat of the same blocked turn is silent. A step that changes it
    // carries the facing record even when the appearance for it was sent before.
    const bool turned = dir != s.ms.lastDir;
    if (!moved && !turned) return;
    s.ms.lastDir = dir;

    // The appearance the step needs: the own-mob body with the new facing, deduplicated by content.
    Bytes body = moveCow26(s.ms.mob26, dir, 0, s.mob.datum()->dirState() != 0);
    s.lastOwnSig ^= std::exchange(s.lastOwnDir, dirSig(s.mob.datum())) ^ dirSig(s.mob.datum());
    Bytes content(body.begin() + 4, body.end());
    uint32_t cow = ownApprId(s, content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(cow >> (8 * i));
    bool needSend = !appr_.wasSent(s.apprKey(), cow);
    appr_.markSent(s.apprKey(), cow);
    s.ms.bound = cow;
    if (!moved) {
        // A blocked step is a turn: the facing's appearance and the own mob's pose update, with no glide and no
        // rebind.
        if (needSend) sendFrame(s, ft::Appearance, body);
        sendFrame(s, ft::WorldState,
                  inView08Update(uint32_t(s.ms.selfRef), s.ms.selfNetid, false, 0, 0, 0, true, dir, true, cow));
        return;
    }
    Bytes ack = moveAck6A(nx, ny, dmb_->grid.maxX);
    bool placed = placedCount(true) > 0;
    bool ackFirst = placed && (dir == 0x01 || dir == 0x02);
    OwnStep step{nx, ny, eyeX, eyeY, dir, uint32_t(s.ms.selfRef), s.ms.selfNetid, {}, 0};
    if (needSend || turned) step.appid = cow;
    Value gs = varOf(s.mob, "glide_size");
    if (gs.isNumber()) step.glideSize = gs.num();
    Bytes glide = ownStepBody(step);
    if (ackFirst) sendFrame(s, ft::StatBind, ack);
    if (needSend) sendFrame(s, ft::Appearance, body);
    sendFrame(s, ft::WorldState, glide);
    if (!ackFirst) sendFrame(s, ft::StatBind, ack);
}

// ---- output from the interpreter ----

std::string Game::describeSessions() {
    std::string out;
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase == Session::Phase::Closed) continue;
        Atom* m = interp_->atomOf(s.mob);
        int x = 0, y = 0, z = 0;
        std::string t = "none";
        if (m) {
            interp_->coordsOf(m, x, y, z);
            t = interp_->prog.types[m->vmFlags]->path;
        }
        out += " [" + s.ckey + " mob=" + t + " at " + std::to_string(x) + "," + std::to_string(y) + "," +
               std::to_string(z) + " view=" + std::to_string(s.view.size()) + " rsc=" + std::to_string(s.rscDecls) +
               "/" + std::to_string(s.rscOffered) + "/" + std::to_string(s.rscRequests) + "/" +
               std::to_string(s.rscFrames) + " rscq=" + std::to_string(s.rscWaiting.size() + s.rscActive.size()) +
               " queued=" + std::to_string(server_ ? server_->queuedBytes(s.id) : 0) + "]";
    }
    return out;
}

Session* Game::sessionOfMob(const Value& recv) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase == Session::Phase::Closed) continue;
        if (recv.identical(s.mob) || recv.identical(s.client)) return &s;
    }
    return nullptr;
}

}  // namespace within::game
