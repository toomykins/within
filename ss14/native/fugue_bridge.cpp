#include "fugue_bridge.h"
#include "icon.h"
#include "maptext.h"
#include "sound.h"

#ifdef __linux__
#include <malloc.h>
#endif
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <variant>

#include "app/choicefetches.h"
#include "audio/mixer.h"
#include "model/appgc.h"
#include "model/browsing.h"
#include "model/prompt.h"
#include "model/resync.h"
#include "model/statpanel.h"
#include "model/verbmenu.h"
#include "model/world.h"
#include "net/input.h"
#include "net/upload.h"
#include "net/session.h"
#include "net/textmacro.h"
#include "proto/enc_c2s_0002_input.h"
#include "shell/mapvisibility.h"
#include "shell/sceneappearance.h"
#include "../../net/link.h"

using namespace fugue;
static_assert(FB_MOB == model::kRegistryA);

// A verb's argument is asked for as an input() is. The server counts its own questions from 0.
constexpr uint32_t kOwnQuestion = 0x80000000u;

struct fb_client {
    struct AtomSent {
        uint32_t appid;
        int x, y, z, dir, px, py, pw, pz;
        bool operator==(const AtomSent&) const = default;
    };
    struct ImageSent {
        uint32_t appid, key;
        int x, y, z;
        bool operator==(const ImageSent&) const = default;
    };
    struct Event {
        int kind = 0;
        uint32_t id = 0, types = 0, resource = 0;
        std::string title, text, value, name;
        std::vector<std::string> choices;
        bool list = false;
        int w = 0, h = 0;
        int64_t since = 0;
        bool unlisted = false;  // id is a place the resource list does not reach yet
        Bytes data;
    };
    struct Effect {
        fb_effect fields{};
        std::string state;
        std::vector<fb_step> steps;
        uint32_t ordinal = 0;  // a sound's place in the resource list, which may not reach that far yet
        int64_t since = 0;
        bool asked = false;
    };
    // Everything that belongs to one login; a reboot replaces it.
    struct Login {
        enum { Appearances, Tiles, Atoms, Screen, Images, Vis, Sight, Drains };
        uint64_t revision = 1, drained[Drains] = {};  // of the world, now and when each was last drained dry
        int64_t second = 0;
        model::Session model;
        model::ResyncPoller resync;
        model::AppearanceGc gc;
        net::InputModel input;
        std::map<uint32_t, proto::Appearance> appearances;
        std::map<std::array<uint16_t, 3>, uint32_t> tiles;
        std::map<uint32_t, AtomSent> atoms;
        std::map<uint32_t, uint32_t> screen;
        std::map<uint32_t, ImageSent> images;
        std::map<uint64_t, std::vector<fb_vis_member>> vis;
        shell::MapVisibility sight;
        std::set<uint32_t> seenAtoms;
        std::set<std::array<uint16_t, 3>> seenTiles;
        uint64_t chat = 0;
        uint64_t chatBefore = 0;
        std::set<uint64_t> notChat;
        // List picks the server has been asked to name, oldest first: a verb's argument, or an input() by its id.
        std::deque<std::variant<net::ListResolve, uint32_t>> resolving;
        PromptFlow prompts;
        // The arguments the player is being asked for, by the id of their question
        struct Asked {
            net::MissingArg arg;
            net::ArgPrompt how;
            bool serverList = false;  // its choices are the server's, and so is the value of one
        };
        std::map<uint32_t, Asked> asked;
        uint32_t nextAsked = kOwnQuestion;
        std::unique_ptr<net::Uploads> uploads;
        std::deque<Event> events;
        std::vector<Event> late;  // files for pages that were waited for in vain
        std::deque<Effect> effects;
        std::vector<std::string> statTabs, statText;
        std::vector<const char*> statTabPtrs;
        std::vector<fb_stat_line> statLines;
        Login() { model.worldMut().changes.on = true; }
    };
    struct Argument {
        std::optional<std::string> text;  // or the file's name
        std::optional<Bytes> file;
    };
    struct VerbText {
        std::string name, desc, category;
        std::vector<uint32_t> types;
    };
    std::unique_ptr<net::Session> net;
    std::unique_ptr<Login> login = std::make_unique<Login>();
    std::map<uint32_t, std::string> files;  // the resources that have arrived, and their names. The bytes stay on disk.
    std::map<uint32_t, std::pair<int, int>> iconSizes;
    int64_t lastFile = 0;  // when one last did
    uint64_t frames = 0;   // read so far
    Bytes file;            // the one last handed out
    std::string snapshot, reason, skin;
    std::vector<VerbText> verbText;
    std::vector<fb_verb> verbs;
    Event event;  // the one last handed out
    Effect effect;
    std::vector<const char*> eventChoices;

    std::vector<fb_filter> filters;  // of the appearance asked for last
    const model::World& world() const { return login->model.world(); }
    void wire();
    std::vector<net::SrcCandidate> candidates(const std::vector<model::VerbSrcCandidate>& in) const;
    std::optional<std::vector<net::SrcCandidate>> argument(const net::VerbArgSpec& a) const;
    net::CommandResult command(const std::string& line, bool dialogs);
    int32_t finish(const net::CommandResult& r, bool ask);
    int32_t complete(net::CommandResult r, std::deque<Argument> args);
    void ask(const net::MissingArg& m);
    void showAsked(uint32_t id, const std::vector<std::string>& choices);
    int32_t answerAsked(uint32_t id, const char* value);
    void pumpPrompts();
    void upload(const std::string& name, Bytes data, net::Uploads::Done done);
    void finishResolved();
    void noteUi(uint16_t type, ByteSpan body);
    void noteEffect(uint16_t type, ByteSpan body);
    void noteAnimation(const proto::Animate& m);
    bool readFile(uint32_t id, Bytes& out);
    bool compose(const Bytes& recipe, Bytes& png);
    std::pair<int, int> iconSize(uint32_t id);
    void noteFile(uint32_t id, ByteSpan data);
    void notePrompt(const model::Prompt& p);
};

namespace {
int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
void copyText(const std::string& s, char* out, int32_t cap) {
    if (!out || cap <= 0) return;
    const size_t n = std::min(s.size(), size_t(cap) - 1);
    std::memcpy(out, s.data(), n);
    out[n] = 0;
}
template <class F, class R>
R guard(R failed, F f) noexcept {
    try {
        return f();
    } catch (...) { return failed; }
}
// A drain, unless nothing has come in since it last ran dry.
template <class F>
int32_t ifChanged(fb_client* c, int which, int32_t cap, F f) noexcept {
    fb_client::Login& l = *c->login;
    if (l.drained[which] == l.revision) return 0;
    const int32_t n = guard(int32_t(0), f);
    if (n < cap) l.drained[which] = l.revision;
    return n;
}
// The records of `now` that differ from `sent`, then those that went away; `sent` is brought up to date.
template <class K, class V, class Out, class Put, class Gone>
int32_t drain(std::map<K, V>& sent, const std::map<K, V>& now, Out* out, int32_t cap, Put put, Gone gone) {
    int32_t n = 0;
    for (const auto& [k, v] : now) {
        if (n == cap) return n;
        auto it = sent.find(k);
        if (it != sent.end() && it->second == v) continue;
        out[n++] = put(k, v);
        sent.insert_or_assign(k, v);
    }
    for (auto it = sent.begin(); it != sent.end();) {
        if (now.count(it->first)) {
            ++it;
            continue;
        }
        if (n == cap) return n;
        out[n++] = gone(it->first);
        it = sent.erase(it);
    }
    return n;
}
// The same of a table that notes its changes, by the keys in `changed`. `now` gives a record, or nothing for one that is gone.
template <class K, class V, class Now, class Out, class Put, class Gone>
int32_t drain(std::set<K>& changed, std::map<K, V>& sent, Now now, Out* out, int32_t cap, Put put, Gone gone) {
    int32_t n = 0;
    while (n < cap && !changed.empty()) {
        const K k = changed.extract(changed.begin()).value();
        const std::optional<V> v = now(k);
        const auto it = sent.find(k);
        if (!v) {
            if (it == sent.end()) continue;
            sent.erase(it);
            out[n++] = gone(k);
        } else if (it == sent.end() || !(it->second == *v)) {
            sent.insert_or_assign(k, *v);
            out[n++] = put(k, *v);
        }
    }
    return n;
}
}  // namespace

void fb_client::wire() {
    net->setObserver([this](uint16_t type, ByteSpan body) {
        frames++;
        if (type == S2C::Resource) return;
        Login& l = *login;
        l.revision++;
        l.input.setWideVerbIds(net->wideVerbIds());
        l.model.setWideVerbIds(net->wideVerbIds());
        l.model.setIngestClockNs(steadyNs());
        l.input.onFrame(type, body);
        l.chatBefore = l.model.world().chatTotal;
        l.model.ingest(type, body);
        noteUi(type, body);
        try {
            noteEffect(type, body);
        } catch (const std::exception&) {}  // a frame that does not decode shows nothing
    });
    net->setResourceObserver([this](uint32_t id, const std::string& name, ByteSpan data) {
        login->revision++;
        login->model.noteResource(id, data, name);
        files[id] = name.substr(name.find_last_of("/\\") + 1);
        lastFile = steadyNs();
        noteFile(id, data);
    });
    net->resources().setSaver([this](uint32_t id, const std::string& name, Bytes data) {
        Event e;
        e.kind = FB_SAVE_FILE, e.id = id, e.name = name, e.data = std::move(data);
        login->events.push_back(std::move(e));
    });
    net->setTextMeasure([](const std::string& text, const std::string&, uint16_t width) {
        const auto [w, h] = bridge::textSize(text, width);
        return std::pair{uint16_t(std::min(w, 0xffff)), uint16_t(std::min(h, 0xffff))};
    });
    net->setManualPrompts(true);
    net->setWingetHandler([this](ByteSpan b) {  // [control\0][property\0][id u32][winexists u8, may be missing]
        const std::string_view all(reinterpret_cast<const char*>(b.data()), b.size());
        const size_t a = all.find('\0'), z = a == all.npos ? a : all.find('\0', a + 1);
        if (z == all.npos || b.size() < z + 5) return;
        Event e;
        e.name = all.substr(0, a);
        e.value = all.substr(a + 1, z - a - 1);
        for (size_t i = 0; i < 4; i++) e.id |= uint32_t(b[z + 1 + i]) << (8 * i);
        e.kind = b.size() > z + 5 && b[z + 5] ? FB_WINEXISTS : FB_WINGET;
        login->events.push_back(std::move(e));
    });
    net->setPumpHook([this] {
        pumpPrompts();
        const int64_t now = steadyNs();
        auto frames = login->resync.poll(login->model.worldMut(), now);
        for (auto& f : login->gc.step(login->model)) frames.push_back(std::move(f));
        for (const auto& f : frames) net->sendInput(f.type, f.body);
        // Both change the world when they send. Once a second it counts as changed whatever happened.
        if (!frames.empty() || now / 1'000'000'000 != login->second) login->revision++;
        login->second = now / 1'000'000'000;
    });
}

std::vector<net::SrcCandidate> fb_client::candidates(const std::vector<model::VerbSrcCandidate>& in) const {
    std::vector<net::SrcCandidate> out;
    const model::World& w = world();
    for (const auto& c : in) {
        const bool own = c.src.kind == proto::enc::kVerbSrcClient ||
                         (c.src.kind == proto::enc::kVerbSrcMob && w.haveSelf && c.src.ref == w.selfRef);
        out.push_back({{c.src.kind, c.src.ref}, c.name, !own, std::nullopt, c.rank.dist, c.rank.cell, c.rank.carried});
    }
    return out;
}

std::optional<std::vector<net::SrcCandidate>> fb_client::argument(const net::VerbArgSpec& a) const {
    const model::VerbArgSpec spec{a.typeMask, a.filter, a.filterKind};
    if (!model::argResolvesLocally(spec)) return std::nullopt;
    return candidates(model::verbArgCandidates(world(), spec));
}

net::CommandResult fb_client::command(const std::string& line, bool dialogs) {
    const model::World& w = world();
    return login->input.verbCommand(
        line, w.haveSelf, [&](uint32_t id) { return candidates(model::verbSrcCandidates(w, id, true)); },
        [this](const net::VerbArgSpec& a) { return argument(a); }, dialogs);
}

int32_t fb_client::finish(const net::CommandResult& r, bool ask) {
    if (r.resolve) {
        if (!net->sendInput(C2S::ListResolve, net::encodeVerbExpansionRequest(r.resolve->at, r.resolve->text)))
            return FB_REFUSED;
        login->resolving.push_back(*r.resolve);
        return FB_SENT;
    }
    if (r.missing && ask) {
        this->ask(*r.missing);
        return FB_SENT;
    }
    if (r.missing || r.srcChoice) return FB_NEEDS_DIALOG;
    if (r.frames.empty()) return FB_REFUSED;
    for (const auto& f : r.frames)
        if (!net->sendInput(f.type, f.body)) return FB_REFUSED;
    return FB_SENT;
}

int32_t fb_client::complete(net::CommandResult r, std::deque<Argument> args) {
    const auto atoms = [this](const net::VerbArgSpec& a) { return argument(a); };
    while (r.missing && !args.empty()) {
        const net::MissingArg m = std::move(*r.missing);
        Argument a = std::move(args.front());
        args.pop_front();
        if (a.file) {
            if (net::argPrompt(m).kind != net::ArgPrompt::File) return FB_REFUSED;
            const std::string name = a.text.value_or("");
            upload(name, std::move(*a.file), [this, m, name, atoms, rest = std::move(args)](uint32_t ordinal) {
                complete(net::InputModel::completeFile(m, ordinal, name, atoms), rest);
            });
            return FB_SENT;
        }
        if (a.text && m.atoms &&
            std::none_of(m.atoms->begin(), m.atoms->end(), [&](const auto& c) { return c.name == *a.text; }))
            if (const net::SrcCandidate* typed = net::atomTyped(*m.atoms, *a.text)) a.text = typed->name;
        r = a.text ? net::InputModel::completeArg(m, *a.text, world().haveSelf, atoms)
                   : net::InputModel::completeNull(m, world().haveSelf, atoms);
    }
    return finish(r, true);
}

void fb_client::ask(const net::MissingArg& m) {
    const uint32_t id = login->nextAsked++;
    const auto& a =
        login->asked[id] = {m, net::argPrompt(m), !m.atoms && net::argPrompt(m).kind == net::ArgPrompt::List};
    if (a.serverList)
        login->prompts.askVerbArg(id, C2S::VerbExpansion, net::encodeVerbExpansionRequest(m), PromptFlow::Clock::now());
    else
        showAsked(id, a.how.choices);
}

void fb_client::showAsked(uint32_t id, const std::vector<std::string>& choices) {
    const net::ArgPrompt& how = login->asked.at(id).how;
    Event e;
    e.kind = FB_INPUT;
    e.id = id;
    e.title = how.title;
    e.text = how.message;
    e.list = !choices.empty();
    e.choices = choices;
    e.types = model::kInputNull | (how.kind == net::ArgPrompt::Message ? model::kInputMessage
                                   : how.kind == net::ArgPrompt::Num   ? model::kInputNum
                                   : how.kind == net::ArgPrompt::File  ? how.types
                                                                       : model::kInputText);
    login->events.push_back(std::move(e));
}

int32_t fb_client::answerAsked(uint32_t id, const char* value) {
    auto found = login->asked.extract(id);
    if (!found) return -1;
    if (!value) return 0;
    const auto& a = found.mapped();
    const auto atoms = [this](const net::VerbArgSpec& s) { return argument(s); };
    const std::string text = a.serverList ? net::listPickText(value) : value;
    return finish(net::InputModel::completeArg(a.arg, text, world().haveSelf, atoms), true) == FB_SENT ? 0 : -1;
}

void fb_client::pumpPrompts() {
    using Step = PromptFlow::Step;
    for (Step& s : login->prompts.pump(PromptFlow::Clock::now())) {
        if (s.kind == Step::Show)
            notePrompt(*s.prompt);
        else if (s.kind == Step::Send)
            net->sendInput(s.type, s.body);
        else if (s.kind == Step::VerbArgGaveUp && login->asked.count(s.id)) {
            login->asked[s.id].serverList = false;
            showAsked(s.id, {});
        }
    }
}

void fb_client::upload(const std::string& name, Bytes data, net::Uploads::Done done) {
    if (!login->uploads)
        login->uploads = std::make_unique<net::Uploads>(
            [n = net.get()](uint16_t type, const Bytes& body) { return n->sendInput(type, body); });
    login->uploads->add(name, std::move(data), world().resources, std::move(done));
}

void fb_client::finishResolved() {
    uint8_t kind;
    uint32_t value;
    while (login->input.takeListReply(kind, value)) {
        if (login->resolving.empty()) continue;
        const auto pick = std::move(login->resolving.front());
        login->resolving.pop_front();
        if (const uint32_t* id = std::get_if<uint32_t>(&pick)) {
            const model::PromptReply reply = model::PromptBook::resolvedInput(*id, kind, value);
            if (!login->prompts.book.withdrawn(*id, false)) net->sendInput(reply.type, reply.body);
            continue;
        }
        finish(net::InputModel::completeResolve(std::get<net::ListResolve>(pick), kind, value, world().haveSelf,
                                                [this](const net::VerbArgSpec& a) { return argument(a); }),
               true);
    }
}

void fb_client::notePrompt(const model::Prompt& p) {
    Event e;
    e.kind = p.kind == model::Prompt::Alert ? FB_ALERT : FB_INPUT;
    e.id = p.id;
    e.title = p.title;
    e.text = p.message;
    e.value = p.def;
    e.types = p.typeMask;
    e.list = p.inList;
    e.choices = p.kind == model::Prompt::Alert ? p.buttons : p.choices;
    login->events.push_back(std::move(e));
}

bool fb_client::readFile(uint32_t id, Bytes& out) {
    if (!files.count(id)) return false;
    if (net->resources().readStored(id, out)) return true;
    files.erase(id);  // damaged or evicted: it is asked for again
    return false;
}

// An icon the world put together. false: a part of it has not arrived.
bool fb_client::compose(const Bytes& recipe, Bytes& png) {
    const auto& list = world().resources;
    return bridge::composedIcon(
        recipe, [&](uint32_t at, Bytes& out) { return at < list.size() && readFile(list[at].first, out); }, png);
}

// Of one picture. An icon that has not arrived, or that the world put together, counts as one tile.
std::pair<int, int> fb_client::iconSize(uint32_t id) {
    const int tile = model::iconSizeOf(world());
    if (const auto it = iconSizes.find(id); it != iconSizes.end()) return it->second;
    Bytes data;
    if (!readFile(id, data)) return {tile, tile};
    int w = tile, h = tile;
    if (!bridge::cellSize(data, w, h)) w = h = tile;
    return iconSizes[id] = {w, h};
}

void fb_client::noteUi(uint16_t type, ByteSpan body) {
    Login& l = *login;
    if (l.uploads) l.uploads->onFrame(type, body);
    const PromptFlow::Step prompt = l.prompts.onFrame(type, body);
    Event e;
    if (prompt.kind == PromptFlow::Step::VerbArgChoices) {
        std::vector<std::string> choices;
        const bool known = model::parseExpansionReply(body, choices);
        if (l.asked.count(prompt.id) && (!known || choices.empty()))
            l.asked.erase(prompt.id);
        else if (l.asked.count(prompt.id))
            showAsked(prompt.id, choices);
        return;
    } else if (prompt.kind == PromptFlow::Step::Withdraw) {
        e.kind = FB_WITHDRAWN;
        e.id = prompt.id;
        e.value = prompt.alert ? "alert" : "input";
    } else if (type == S2C::Browse) {
        model::BrowseFrame f;
        if (!model::parseBrowseFrame(body, f)) return;
        const model::BrowseParams p = model::parseBrowseParams(f.params);
        e.kind = f.close ? FB_BROWSE_CLOSE : FB_BROWSE;
        e.name = p.window;
        e.text = std::move(f.html);
        e.w = p.w;
        e.h = p.h;
    } else if (type == S2C::BrowseRsc) {
        // The number is a place in the resource list, not an id.
        const auto& list = world().resources;
        std::vector<uint32_t> wanted;
        for (auto& r : model::parseBrowseRscFrame(body)) {
            Event file;
            file.kind = FB_BROWSE_FILE;
            file.name = std::move(r.name);
            file.since = steadyNs();
            file.id = r.ordinal;
            file.unlisted = r.ordinal >= list.size();
            if (!file.unlisted) wanted.push_back(file.resource = list[r.ordinal].first);
            l.events.push_back(std::move(file));
        }
        net->resources().prioritize(wanted);
        return;
    } else if (type == S2C::Output) {
        model::OutputFrame f;
        model::PageCall call;
        if (!model::parseOutputFrame(body, f) || !model::parsePageCall(f.control, f.value, call, true)) return;
        // The model also takes a call to a function named "output" for a chat line
        if (call.fn == "output" && world().chatTotal != l.chatBefore) l.notChat.insert(world().chatTotal - 1);
        e.kind = FB_OUTPUT;
        e.name = call.target + ":" + call.fn;
        e.value = std::move(f.value);
    } else if (type == S2C::Link) {
        model::LinkFrame f;
        if (!model::parseLinkFrame(body, f)) return;
        if (f.kind == model::LinkFrame::Topic) net->sendInput(C2S::Topic, proto::enc::encodeTopic(f.url));
        if (f.kind != model::LinkFrame::External) return;
        e.kind = FB_LINK;
        e.value = std::move(f.url);
    } else if (type == S2C::Winset) {
        const auto m = proto::decodeWinset(body);
        e.kind = FB_WINSET;
        e.name = m.control;
        e.value = m.props;
    } else {
        return;
    }
    l.events.push_back(std::move(e));
}

void fb_client::noteEffect(uint16_t type, ByteSpan body) {
    const model::World& w = world();
    Effect e;
    e.since = steadyNs();
    fb_effect& f = e.fields;
    if (type == S2C::Sound) {
        const proto::Sound m = proto::decodeSound(body);
        audio::Cmd c;
        c.volume = std::min(1.0, m.volume / 255.0);
        c.pan = m.marker & 1 ? (m.pan - 128.0) / 127.0 : 0;
        c.spatial = m.marker & 2;
        c.x = std::bit_cast<float>(m.xBits);
        c.y = std::bit_cast<float>(m.yBits);
        c.z = std::bit_cast<float>(m.zBits);
        c.falloff = std::bit_cast<float>(m.falloffBits);
        double left, right;
        audio::spatialGains(c, left, right);
        f.kind = m.resID == 0xffff ? FB_SOUND_STOP : FB_SOUND;
        f.channel = m.marker & 0x10 ? m.channelWide : m.channel;
        f.repeat = m.repeat;
        f.wait = m.wait;
        f.priority = m.priority;
        f.update = (m.status & audio::kStatusUpdate) != 0;
        f.paused = (m.status & audio::kStatusPaused) != 0;
        f.volume = m.status & audio::kStatusMute ? 0 : float(std::max(left, right));
        f.pan = float(left == right ? 0 : left > right ? right / left - 1 : 1 - left / right);
        f.frequency = std::bit_cast<float>(m.frequencyBits);
        e.ordinal = m.resID;
    } else if (type == S2C::FlickState) {
        const proto::FlickState m = proto::decodeFlickState(body);
        f.kind = FB_FLICK;
        if (m.iconResIndex >= w.resources.size()) return;
        f.resource = w.resources[m.iconResIndex].first;
        e.state = m.iconState;
        if (m.loc.kind == 1) {
            const uint32_t mx = uint32_t(w.bounds.maxX), my = uint32_t(w.bounds.maxY);
            if (!mx || !my) return;
            f.x = int32_t(m.loc.ref % mx + 1);
            f.y = int32_t(m.loc.ref / mx % my + 1);
            f.z = int32_t(m.loc.ref / mx / my + 1);
        } else {
            f.key = m.loc.ref | (m.loc.kind == 0 ? FB_MOB : 0);
            const auto a = w.atoms.find(f.key);
            if (a == w.atoms.end() || w.resync.freed.count(f.key) ||
                (a->second.key && m.loc.aux && a->second.key != m.loc.aux))
                return;
        }
    } else if (type == S2C::Animate) {
        const proto::Animate m = proto::decodeAnimate(body);
        if (m.kind == 2 || m.kind == 3 || m.kind == 13) noteAnimation(m);
        return;
    } else {
        return;
    }
    login->effects.push_back(std::move(e));
}

// The model has just taken the frame in, and has worked out when each of its steps starts.
void fb_client::noteAnimation(const proto::Animate& m) {
    Effect e;
    e.fields.kind = m.kind == 13 ? FB_ANIMATE_IMAGE : FB_ANIMATE;
    e.fields.key = m.ref | (m.kind == 3 ? FB_MOB : 0);
    const model::Atom::Chain* held = nullptr;
    if (m.kind == 13) {
        const auto i = world().imageChains.find(m.ref);
        if (i != world().imageChains.end()) held = &i->second;
    } else if (const auto a = world().atoms.find(e.fields.key); a != world().atoms.end()) {
        held = &a->second.chain;
    }
    if (!held) return;
    const model::Atom::Chain& chain = *held;
    if (chain.rejected || chain.steps.size() < m.steps.size()) return;
    const size_t first = chain.steps.size() - m.steps.size();
    e.fields.replaces = first == 0;
    for (size_t i = first; i < chain.steps.size(); i++) {
        const auto& s = chain.steps[i];
        if (i && s.startNs) break;  // it opens a sequence that runs beside this one
        const float ms = float(double(std::bit_cast<float>(s.timeBits)) * double(chain.tickNs) / 1e6);
        const int64_t wait = s.startNs ? s.startNs - login->model.ingestClockNs() : 0;
        e.steps.push_back({s.from, s.to, ms, float(double(std::max<int64_t>(wait, 0)) / 1e6), s.loop, s.easing});
    }
    if (e.steps.empty() && !m.steps.empty()) return;
    login->effects.push_back(std::move(e));
}

// browse(file) and output(file) come as a resource whose offer says what it is for.
void fb_client::noteFile(uint32_t id, ByteSpan data) {
    const std::string& offer = net->resources().offerParams(id);
    std::string options, control;
    Event e;
    e.kind = FB_BROWSE;
    if (model::browseFileOptions(offer, options)) {
        const model::BrowseParams p = model::parseBrowseParams(options);
        if (p.window.empty()) {
            e.kind = FB_BROWSE_FILE;
            e.name = model::browseFileAlias(options);
            e.resource = id;
            if (e.name.empty()) return;
        } else {
            e.name = p.window;
            e.w = p.w;
            e.h = p.h;
        }
    } else if (model::outputFileControl(offer, control)) {
        e.name = control;
    } else {
        return;
    }
    if (e.kind == FB_BROWSE) e.text.assign(reinterpret_cast<const char*>(data.data()), data.size());
    login->events.push_back(std::move(e));
}

int32_t fb_abi_version(void) { return FB_ABI_VERSION; }

fb_client* fb_connect(const char* host, uint16_t port, const char* state_dir, const char* cache_dir,
                      const fb_link* link, char* err, int32_t err_cap) {
    try {
        if (!host || !state_dir || !*state_dir) {
            copyText("host and state_dir are required", err, err_cap);
            return nullptr;
        }
        auto c = std::make_unique<fb_client>();
        net::SessionConfig cfg;
        cfg.host = host;
        cfg.port = port;
        cfg.stateDir = state_dir;
        cfg.rscDir = cache_dir;
        cfg.humanPacing = false;
        if (link) {
            within::net::LinkedLogin who;
            if (link->name) who.name = link->name;
            who.address = link->address ? link->address : "";
            who.computerId = link->computer_id;
            who.createdDay = link->created_day;
            const std::string secret = link->secret ? link->secret : "";
            if (secret.size() < within::net::kLinkSecretMin || (link->name && !within::net::linkedNameOk(who.name))) {
                copyText("the secret is too short, or the name is not one a link may give", err, err_cap);
                return nullptr;
            }
            cfg.guestLogin = [who, secret](const Bytes& nonce, const Bytes& guest) {
                auto w = who;
                if (w.name.empty()) w.guest = guest;
                return within::net::writeLinkedLogin(secret, nonce, w);
            };
        }
        c->net = std::make_unique<net::Session>(cfg);
        c->wire();
        const std::string e = c->net->connectAndLogin();
        if (!e.empty()) {
            copyText(e, err, err_cap);
            return nullptr;
        }
        return c.release();
    } catch (const std::exception& e) { copyText(e.what(), err, err_cap); } catch (...) {
        copyText("unknown error", err, err_cap);
    }
    return nullptr;
}

void fb_close(fb_client* c) {
    guard(0, [&] {
        if (c && c->net) c->net->close();
        delete c;
        return 0;
    });
}

int32_t fb_run(fb_client* c, int32_t ms) {
    return guard(int32_t(FB_CLOSED), [&]() -> int32_t {
        // Files and the game share one connection. What is left unread holds up the moves behind it.
        constexpr int64_t kMost = 20'000'000;
        const int64_t until = steadyNs() + kMost;
        uint64_t seen;
        do {
            seen = c->frames;
            c->net->run(std::chrono::milliseconds(std::max(ms, 0)));
        } while (c->frames != seen && steadyNs() < until && !c->net->stats().serverClosed &&
                 !c->net->stats().rebootRequested);
        c->finishResolved();
        if (c->net->stats().rebootRequested) return FB_REBOOT;
        return c->net->stats().serverClosed ? FB_CLOSED : FB_RUNNING;
    });
}

void fb_trim(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

void fb_memory(int64_t* used, int64_t* held) {
    *used = *held = 0;
#ifdef __GLIBC__
    const auto m = mallinfo2();
    *used = int64_t(m.uordblks), *held = int64_t(m.arena);
#endif
}

int32_t fb_relogin(fb_client* c) {
    return guard(int32_t(-1), [&]() -> int32_t {
        c->login = std::make_unique<fb_client::Login>();
        return c->net->relogin().empty() ? 0 : -1;
    });
}

const char* fb_end_reason(fb_client* c) {
    return guard((const char*)"", [&] {
        const auto& end = c->world().sessionEnd;
        c->reason = end.seen && !end.text.empty() ? end.text : c->net->stats().closeReason;
        // What the host says of a refusal came before it
        constexpr uint16_t kRefused = 10;
        if (end.seen && end.reason == kRefused && !c->world().hostMessage.empty()) c->reason = c->world().hostMessage;
        return c->reason.c_str();
    });
}

const char* fb_world_name(fb_client* c) { return c->world().name.c_str(); }

void fb_get_world(fb_client* c, fb_world* o) {
    const model::World& w = c->world();
    *o = {};
    o->max_x = w.bounds.maxX;
    o->max_y = w.bounds.maxY;
    o->view_w = w.bounds.viewW;
    o->view_h = w.bounds.viewH;
    o->icon_w = w.iconWidth ? w.iconWidth : model::iconSizeOf(w);
    o->icon_h = w.iconHeight ? w.iconHeight : model::iconSizeOf(w);
    if (w.haveEye) {
        o->eye_x = w.eyeX;
        o->eye_y = w.eyeY;
        o->z = w.viewZ + 1;
    }
    if (w.haveSelf) o->self = w.selfRef | FB_MOB;
    o->sight = w.sight;
    o->see_invisible = w.seeInvisible;
    o->tick_ns = w.tickNanos ? w.tickNanos : model::kDefaultTickNanos;
}

int32_t fb_drain_appearances(fb_client* c, uint32_t* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Appearances, cap, [&]() -> int32_t {
        auto& sent = c->login->appearances;
        auto& changed = c->login->model.worldMut().changes.appearances;
        const auto& now = c->world().appearances;
        int32_t n = 0;
        while (n < cap && !changed.empty()) {
            const uint32_t id = changed.extract(changed.begin()).value();
            const auto a = now.find(id);
            if (a == now.end()) {
                sent.erase(id);
                continue;
            }
            const auto it = sent.find(id);
            if (it != sent.end() && it->second == a->second.fields) continue;
            sent.insert_or_assign(id, a->second.fields);
            out[n++] = id;
        }
        return n;
    });
}

int32_t fb_drain_tiles(fb_client* c, fb_tile* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Tiles, cap, [&] {
        auto rec = [](const std::array<uint16_t, 3>& k, uint32_t appid, int32_t removed = 0) {
            return fb_tile{k[0] + 1, k[1] + 1, k[2] + 1, appid, removed};
        };
        const auto& tiles = c->world().tiles;
        const auto now = [&](const auto& k) {
            const auto t = tiles.find(k);
            return t == tiles.end() ? std::nullopt : std::optional(t->second);
        };
        return drain(c->login->model.worldMut().changes.tiles, c->login->tiles, now, out, cap, rec,
                     [&](const auto& k) { return rec(k, 0, 1); });
    });
}

int32_t fb_drain_atoms(fb_client* c, fb_atom* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Atoms, cap, [&] {
        const model::World& w = c->world();
        auto& l = *c->login;
        const auto now = [&](uint32_t k) -> std::optional<fb_client::AtomSent> {
            const auto it = w.atoms.find(k);
            if (it == w.atoms.end() || w.resync.freed.count(k)) return std::nullopt;
            const model::Atom& a = it->second;
            const bool on = a.hasPos;
            return fb_client::AtomSent{a.appid,  on ? a.x : 0, on ? a.y : 0, on ? a.z + 1 : 0, a.dir,
                                       a.pixelX, a.pixelY,     a.pixelW,     a.pixelZ};
        };
        return drain(
            l.model.worldMut().changes.atoms, l.atoms, now, out, cap,
            [](uint32_t k, const fb_client::AtomSent& a) {
                return fb_atom{k, a.appid, a.x, a.y, a.z, a.dir, a.px, a.py, a.pw, a.pz, 0};
            },
            [&](uint32_t k) {
                l.seenAtoms.erase(k);
                return fb_atom{k, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
            });
    });
}

int32_t fb_drain_sight(fb_client* c, fb_seen* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Sight, cap, [&]() -> int32_t {
        using shell::VisibilityFrame;
        using shell::VisibilityOutcome;
        const model::World& w = c->world();
        auto& l = *c->login;
        const auto frame = l.sight.prepare(w);
        constexpr int kReach = 12;  // tiles from which an icon can still reach into the view
        const int tile = frame->tile;
        int32_t n = 0;
        const auto put = [&](auto& seen, const auto& id, VisibilityOutcome o, const fb_seen& r) {
            const bool now = o == VisibilityOutcome::Visible || o == VisibilityOutcome::Sight;
            // Blind is Unsupported. The others are undecided, for want of an appearance, or outside the view.
            if (!now && o != VisibilityOutcome::Hidden && o != VisibilityOutcome::Unsupported) return;
            if (now == (seen.count(id) != 0)) return;
            if (now)
                seen.insert(id);
            else
                seen.erase(id);
            out[n] = r;
            out[n++].seen = now;
        };
        // In the world's pixels, y downwards
        const auto test = [&](int x, int y, int width, int height, uint32_t category, QPoint cell) {
            return frame->test(QRect(x, -y - height, width, height), VisibilityFrame::Category(category), cell);
        };
        const QRect& view = frame->cells;
        for (int y = view.top(); y <= view.bottom(); y++)
            for (int x = view.left(); x <= view.right(); x++) {
                if (n == cap) return n;
                const std::array<uint16_t, 3> at{uint16_t(x), uint16_t(y), w.viewZ};
                if (x >= 0 && y >= 0 && w.tiles.count(at))
                    put(l.seenTiles, at, test(x * tile, y * tile, tile, tile, VisibilityFrame::Turf, {x, y}),
                        {0, x + 1, y + 1, w.viewZ + 1, 0});
            }
        for (uint32_t k : w.atomIndex().placed) {
            if (n == cap) return n;
            const model::Atom& a = w.atoms.at(k);
            if (a.z != w.viewZ || w.resync.freed.count(k)) continue;
            const QPoint cell(a.x - 1, a.y - 1);
            if (!view.adjusted(-kReach, -kReach, kReach, kReach).contains(cell)) continue;
            const auto found = w.appearances.find(a.appid);
            if (found == w.appearances.end()) continue;
            const proto::Appearance& look = found->second.fields;
            const bool icon = look.iconResID < w.resources.size();
            const auto [width, height] = icon ? c->iconSize(w.resources[look.iconResID].first) : std::pair(tile, tile);
            uint32_t category = k & FB_MOB ? VisibilityFrame::Mob : VisibilityFrame::Object;
            if (w.haveSelf && k == (w.selfRef | FB_MOB)) category |= 0x20;  // SEE_SELF
            put(l.seenAtoms, k,
                test(cell.x() * tile + look.pixelX + look.pixelW + a.pixelX + a.pixelW,
                     cell.y() * tile + look.pixelY + look.pixelZ + a.pixelY + a.pixelZ, width, height, category, cell),
                {k, 0, 0, 0, 0});
        }
        return n;
    });
}

int32_t fb_drain_screen(fb_client* c, fb_screen* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Screen, cap, [&] {
        std::map<uint32_t, uint32_t> now;
        for (const auto& [k, r] : c->world().hud) now[k] = r.appid;
        return drain(
            c->login->screen, now, out, cap, [](uint32_t k, uint32_t appid) { return fb_screen{k, appid, 0}; },
            [](uint32_t k) { return fb_screen{k, 0, 1}; });
    });
}

int32_t fb_drain_images(fb_client* c, fb_image* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Images, cap, [&] {
        const model::World& w = c->world();
        std::map<uint32_t, fb_client::ImageSent> now;
        for (const auto& [id, i] : w.imageInstances) {
            if (i.locKind == 7) {
                if (w.imageTurfCurrent(id, i.identity, i.turfCell))
                    now[id] = {i.appid, 0, i.turfCell[0] + 1, i.turfCell[1] + 1, i.turfCell[2] + 1};
            } else if (w.imageTargetCurrent(id, i.identity, i.target, i.targetIdentity)) {
                now[id] = {i.appid, i.target, 0, 0, 0};
            }
        }
        return drain(
            c->login->images, now, out, cap,
            [](uint32_t id, const fb_client::ImageSent& i) { return fb_image{id, i.appid, i.key, i.x, i.y, i.z, 0}; },
            [](uint32_t id) { return fb_image{id, 0, 0, 0, 0, 0, 1}; });
    });
}

int32_t fb_drain_vis(fb_client* c, fb_vis* out, int32_t cap) {
    return ifChanged(c, fb_client::Login::Vis, cap, [&]() -> int32_t {
        const model::World& w = c->world();
        auto& sent = c->login->vis;
        const uint32_t mx = uint32_t(w.bounds.maxX), my = uint32_t(w.bounds.maxY);
        auto record = [](uint64_t holder) {
            fb_vis v{};
            if (holder & model::VisContents::turfBit) {
                v.holder = FB_HOLDER_TURF;
                v.x = uint16_t(holder) + 1;
                v.y = uint16_t(holder >> 16) + 1;
                v.z = uint16_t(holder >> 32) + 1;
            } else {
                v.holder = holder & model::VisContents::imageBit ? FB_HOLDER_IMAGE : FB_HOLDER_ATOM;
                v.key = uint32_t(holder);
            }
            return v;
        };
        int32_t n = 0;
        for (const auto& [holder, list] : w.vis.lists) {
            if (n == cap) return n;
            std::vector<fb_vis_member> members;
            for (const auto& m : list.members) {
                const uint32_t ref = m.reference.ref;
                if (model::VisContents::movable(m.reference)) {
                    if (m.childIdentity) members.push_back({model::VisContents::atom(m.reference), 0, 0, 0});
                } else if (m.reference.kind == 1 && mx && my) {
                    members.push_back(
                        {0, int32_t(ref % mx + 1), int32_t(ref / mx % my + 1), int32_t(ref / mx / my + 1)});
                }
            }
            auto it = sent.find(holder);
            const bool same = it == sent.end()
                                  ? members.empty()
                                  : std::ranges::equal(it->second, members, [](const auto& a, const auto& b) {
                                        return a.key == b.key && a.x == b.x && a.y == b.y && a.z == b.z;
                                    });
            if (same) continue;
            it = sent.insert_or_assign(holder, std::move(members)).first;
            out[n] = record(holder);
            out[n].count = int32_t(it->second.size());
            out[n++].members = it->second.data();
        }
        for (auto it = sent.begin(); it != sent.end();) {
            if (w.vis.lists.count(it->first)) {
                ++it;
                continue;
            }
            if (n == cap) return n;
            out[n++] = record(it->first);
            it = sent.erase(it);
        }
        return n;
    });
}

namespace {
// The parameters of a filter lie in the order of their mask bits.
fb_filter filterOf(const proto::Appearance::Filter& f, const model::World& w) {
    fb_filter o{};
    o.type = f.type, o.icon = 0xffffffffu, o.render_source = f.str.c_str();
    size_t at = 0;
    auto take = [&](size_t n) {
        uint32_t v = 0;
        for (size_t i = 0; i < n && at < f.params.size(); i++) v |= uint32_t(f.params[at++]) << (8 * i);
        return v;
    };
    auto number = [&] { return std::bit_cast<float>(take(4)); };
    for (uint32_t bit = 1; bit <= 0x4000; bit <<= 1) {
        if (!(f.paramMask & bit)) continue;
        switch (bit) {
            case 0x01: o.size = number(); break;
            case 0x02: o.rgba = take(4); break;
            case 0x04: o.x = number(); break;
            case 0x08: o.y = number(); break;
            case 0x10: o.offset = number(); break;
            case 0x20: o.flags = take(2); break;
            case 0x40: o.repeat = number(); break;
            case 0x100:
                if (const uint32_t n = take(4); n < w.resources.size() && n != 0xffff) o.icon = w.resources[n].first;
                break;
            case 0x200: at += f.str.size() + 1; break;
            case 0x400:
                for (float& v : o.matrix) v = number();
                break;
            case 0x800: o.falloff = number(); break;
            case 0x1000: take(4); break;
            case 0x2000: o.blend = int32_t(take(1)); break;
            case 0x4000: take(1); break;
        }
    }
    return o;
}
}  // namespace

int32_t fb_get_appearance(fb_client* c, uint32_t appid, fb_appearance_t* o) {
    const model::World& w = c->world();
    const auto it = w.appearances.find(appid);
    if (it == w.appearances.end()) return 0;
    const proto::Appearance& a = it->second.fields;
    const shell::SceneAppearance semantics(a);
    *o = {};
    o->appid = appid;
    o->icon = a.iconResID < w.resources.size() ? w.resources[a.iconResID].first : 0xffffffffu;
    o->name = a.name.c_str();
    o->icon_state = a.iconState.c_str();
    o->maptext = a.maptext.c_str();
    o->screen_loc = a.screenLoc.c_str();
    o->render_source = a.renderSource.c_str();
    o->render_target = a.renderTarget.c_str();
    o->overlays = a.overlays.data();
    o->overlay_count = int32_t(a.overlays.size());
    o->underlays = a.underlays.data();
    o->underlay_count = int32_t(a.underlays.size());
    o->dir = a.dir;
    o->pixel_x = a.pixelX;
    o->pixel_y = a.pixelY;
    o->pixel_w = a.pixelW;
    o->pixel_z = a.pixelZ;
    // FLOAT_PLANE is -32767, and a plane is 16 bits: a little under it wraps to the top of the range
    o->plane = !a.hasPlane ? -32767 : a.plane > 32767 - 10000 ? a.plane - 65536 : a.plane;
    o->has_plane = a.hasPlane;
    o->own_dir = (a.appearanceFlags & 0x200u) != 0;
    o->is_override = (a.appearanceFlags & 0x40000u) != 0;
    o->blend = semantics.blend;
    o->invisibility = semantics.invisibility;
    o->vis_flags = semantics.visFlags;
    o->fixed_dir = semantics.fixedDir;
    o->has_color_matrix = semantics.hasColorMatrix;
    for (size_t i = 0; i < 20; i++) o->color_matrix[i] = float(semantics.color[i]);
    o->opaque = it->second.opaque();
    o->mouse_opacity = int32_t(((a.appearanceFlags >> 12) + 1) & 3);
    o->maptext_w = a.maptextW;
    o->maptext_h = a.maptextH;
    o->maptext_x = a.maptextX;
    o->maptext_y = a.maptextY;
    o->flags = a.appearanceFlags >> 21;
    o->rgba = a.hasColor ? uint32_t(a.color[0]) | uint32_t(a.color[1]) << 8 | uint32_t(a.color[2]) << 16 |
                               uint32_t(a.color[3]) << 24
                         : 0xffffffffu;
    o->layer = std::bit_cast<float>(a.layerBits);
    o->glide_size = a.hasGlideSize ? std::bit_cast<float>(a.glideSizeBits) : 0.0f;
    const float identity[6] = {1, 0, 0, 0, 1, 0};
    for (int i = 0; i < 6; i++)
        o->transform[i] = a.hasTransform ? std::bit_cast<float>(a.transformBits[size_t(i)]) : identity[i];
    c->filters.clear();
    for (const auto& f : a.filters) c->filters.push_back(filterOf(f, w));
    o->filters = c->filters.data(), o->filter_count = int32_t(c->filters.size());
    return 1;
}

const char* fb_next_chat(fb_client* c) {
    const model::World& w = c->world();
    uint64_t& next = c->login->chat;
    const uint64_t oldest = w.chatTotal - w.chatHtml.size();
    next = std::max(next, oldest);
    while (c->login->notChat.erase(next)) next++;
    return next < w.chatTotal ? w.chatHtml[size_t(next++ - oldest)].c_str() : nullptr;
}

const char* fb_skin(fb_client* c) {
    return guard((const char*)"", [&]() -> const char* {
        const model::World& w = c->world();
        if (!w.skinDmf.empty()) return w.skinDmf.c_str();
        if (w.skinResID == 0 || w.skinResID == 0xffffffffu) return "";
        if (!c->readFile(w.skinResID, c->file)) return nullptr;
        c->skin.assign(c->file.begin(), c->file.end());
        return c->skin.c_str();
    });
}

int32_t fb_resource(fb_client* c, uint32_t id, const uint8_t** data) {
    return guard(int32_t(-1), [&]() -> int32_t {
        if (!c->readFile(id, c->file)) return -1;
        if (bridge::isRecipe(c->file)) {
            Bytes made;
            if (!c->compose(c->file, made)) return -1;
            c->file = std::move(made);
        } else if (Bytes made; bridge::isOtherPicture(c->file) && bridge::pictureAsDmi(c->file, made)) {
            c->file = std::move(made);
        }
        *data = c->file.data();
        return int32_t(c->file.size());
    });
}

const char* fb_snapshot(fb_client* c) {
    return guard((const char*)"", [&] {
        c->snapshot = c->login->model.snapshot();
        return c->snapshot.c_str();
    });
}

int32_t fb_move(fb_client* c, int32_t dir) {
    return guard(int32_t(-1), [&]() -> int32_t {
        const net::FrameOut f = net::stockMoveFrame(dir);
        return c->net->sendInput(f.type, f.body) ? 0 : -1;
    });
}

static proto::enc::AtomRef refOf(int32_t over, uint32_t key, int32_t x, int32_t y) {
    namespace enc = proto::enc;
    if (over == FB_OVER_NOTHING) return enc::nullRef();
    return over == FB_OVER_TURF ? enc::turfRef(x, y) : key & FB_MOB ? enc::mobRef(key & ~FB_MOB) : enc::objRef(key);
}

static proto::enc::ClickCmd mouseOn(fb_client* c, const fb_spot& on, const fb_mouse& m) {
    proto::enc::ClickCmd cmd;
    cmd.over = refOf(on.over, on.key, on.x, on.y);
    if (on.x > 0 && on.y > 0) cmd.loc = proto::enc::turfRef(on.x, on.y);
    cmd.iconX = m.icon_x;
    cmd.iconY = m.icon_y;
    cmd.screenX = m.screen_x;
    cmd.screenY = m.screen_y;
    cmd.screenPX = m.screen_px;
    cmd.screenPY = m.screen_py;
    cmd.screenTileSize = model::iconSizeOf(c->world());
    cmd.button = m.button == 1 ? "right" : m.button == 2 ? "middle" : "left";
    cmd.mods = {m.ctrl != 0, m.shift != 0, m.alt != 0};
    return cmd;
}

static bool sendMouse(fb_client* c, Bytes b) {
    return c->net->sendInput(C2S::Command, proto::enc::mouseWireBody(std::move(b), c->net->wideVerbIds()));
}

int32_t fb_click(fb_client* c, int32_t what, int32_t over, uint32_t key, int32_t x, int32_t y, const fb_mouse* m) {
    return guard(int32_t(-1), [&]() -> int32_t {
        const auto cmd = mouseOn(c, {over, key, x, y}, *m);
        auto hooks = c->login->input.hooks();
        hooks.down &= (what & FB_PRESS) != 0;
        hooks.up &= (what & FB_RELEASE) != 0;
        hooks.click &= (what & FB_CLICK) != 0;
        for (Bytes& b : proto::enc::clickSequence(cmd, hooks))
            if (!sendMouse(c, std::move(b))) return -1;
        return 0;
    });
}

int32_t fb_drag(fb_client* c, int32_t drop, const fb_spot* src, const fb_spot* over, const fb_mouse* m) {
    return guard(int32_t(-1), [&]() -> int32_t {
        const auto hooks = c->login->input.hooks();
        if (drop ? !hooks.drop : !hooks.drag) return 0;
        const auto from = mouseOn(c, *src, *m), to = mouseOn(c, *over, *m);
        proto::enc::DragCmd d;
        d.drop = drop != 0;
        d.src = from.over;
        d.srcLoc = from.loc;
        d.over = to.over;
        d.overLoc = to.loc;
        d.overLocBlank = over->over == FB_OVER_NOTHING;
        d.params = proto::enc::clickParams(to);
        // Only a drop says where on an icon it is when there is none
        if (!drop && d.overLocBlank) d.params.erase(0, std::min(d.params.find(to.button + "=1"), d.params.size()));
        return sendMouse(c, proto::enc::encodeDragCmd(d)) ? 0 : -1;
    });
}

int32_t fb_command(fb_client* c, const char* line, char* err, int32_t err_cap) {
    return guard(int32_t(FB_REFUSED), [&]() -> int32_t {
        const net::CommandResult r = c->command(line, false);
        copyText(r.error, err, err_cap);
        return c->finish(r, false);
    });
}

static int32_t handOut(fb_client* c, const std::vector<uint32_t>& ids, const fb_verb** out) {
    const model::World& w = c->world();
    c->verbs.clear();
    c->verbText.clear();
    c->verbText.reserve(ids.size());  // the records below point into it
    for (uint32_t id : ids) {
        const auto it = w.verbById.find(id);
        if (it == w.verbById.end()) continue;
        model::VerbDef d = model::verbDefOf(it->second);
        fb_client::VerbText t{std::move(d.name), std::move(d.desc), std::move(d.category), {}};
        for (const auto& a : d.args) t.types.push_back(a.typeMask);
        const auto& k = c->verbText.emplace_back(std::move(t));
        c->verbs.push_back({id, k.name.c_str(), k.desc.c_str(), k.category.c_str(),
                            (d.flagWord() & model::kVerbFlagHidden) != 0, (d.flagWord() & model::kVerbFlagNoPopup) != 0,
                            int32_t(k.types.size()), k.types.data(), d.src, d.head == 0x7d ? -1 : d.head});
    }
    *out = c->verbs.data();
    return int32_t(c->verbs.size());
}

int32_t fb_verbs(fb_client* c, const fb_verb** out) {
    return guard(int32_t(-1), [&]() -> int32_t {
        std::vector<uint32_t> ids;
        return model::verbScope(c->world(), ids) ? handOut(c, ids, out) : -1;
    });
}

int32_t fb_atom_verbs(fb_client* c, uint32_t appid, const fb_verb** out) {
    return guard(int32_t(0), [&]() -> int32_t {
        const auto it = c->world().appearances.find(appid);
        return it == c->world().appearances.end() ? 0 : handOut(c, it->second.fields.verbs, out);
    });
}

int32_t fb_carried(fb_client* c, uint32_t key) {
    return guard(int32_t(0), [&]() -> int32_t { return c->world().usrContents.count(key) != 0; });
}

static std::deque<fb_client::Argument> arguments(const fb_arg* args, int32_t count) {
    std::deque<fb_client::Argument> all(size_t(std::max(count, 0)));
    for (size_t i = 0; i < all.size(); i++) {
        if (args[i].text) all[i].text = args[i].text;
        if (args[i].data) all[i].file.emplace(args[i].data, args[i].data + args[i].length);
    }
    return all;
}

int32_t fb_run_verb(fb_client* c, const char* name, const fb_arg* args, int32_t count) {
    return guard(int32_t(FB_REFUSED),
                 [&]() -> int32_t { return c->complete(c->command(name, true), arguments(args, count)); });
}

int32_t fb_verb_on(fb_client* c, uint32_t verb, int32_t over, uint32_t key, int32_t x, int32_t y, const fb_arg* args,
                   int32_t count) {
    return guard(int32_t(FB_REFUSED), [&]() -> int32_t {
        const model::World& w = c->world();
        const auto entry = c->login->input.verbs().find(verb);
        model::VerbSrc src;
        if (entry == c->login->input.verbs().end() || !model::ownVerbSrc(w, verb, src)) return FB_REFUSED;
        model::AtomTarget t;
        t.x = x;
        t.y = y;
        uint32_t ref, dmRef, appid = 0;
        if (over == FB_OVER_TURF) {
            const uint32_t mx = uint32_t(w.bounds.maxX), my = uint32_t(w.bounds.maxY), cx = uint32_t(x - 1),
                           cy = uint32_t(y - 1);
            if (cx >= mx || cy >= my) return FB_REFUSED;
            t.kind = model::kTargetTurf;
            ref = cx | cy << 16;
            dmRef = 0x01000000u | (cx + cy * mx + uint32_t(w.viewZ) * mx * my);
            if (auto it = w.tiles.find({uint16_t(cx), uint16_t(cy), uint16_t(w.viewZ)}); it != w.tiles.end())
                appid = it->second;
        } else {
            t.kind = key & FB_MOB ? model::kTargetMob : model::kTargetObj;
            t.ref = ref = key & ~FB_MOB;
            dmRef = model::dmRefOf(w, t);
            if (auto it = w.atoms.find(key); it != w.atoms.end())
                appid = it->second.appid;
            else if (auto hud = w.hud.find(key); hud != w.hud.end())
                appid = hud->second.appid;
        }
        const auto app = w.appearances.find(appid);
        const std::string name = app == w.appearances.end() ? "" : net::plainText(app->second.fields.name);
        return c->complete(net::InputModel::atomArgument(entry->second, {src.kind, src.ref}, t.kind, ref,
                                                         net::atomArgumentText(name, dmRef), w.haveSelf, name,
                                                         [c](const net::VerbArgSpec& a) { return c->argument(a); }),
                           arguments(args, count));
    });
}

int32_t fb_verb_of(fb_client* c, uint32_t verb, uint32_t key, const fb_arg* args, int32_t count) {
    return guard(int32_t(FB_REFUSED), [&]() -> int32_t {
        const model::World& w = c->world();
        const auto entry = c->login->input.verbs().find(verb);
        if (entry == c->login->input.verbs().end()) return FB_REFUSED;
        uint32_t appid = 0;
        if (auto hud = w.hud.find(key); hud != w.hud.end())
            appid = hud->second.appid;
        else if (auto it = w.atoms.find(key); it != w.atoms.end())
            appid = it->second.appid;
        const auto app = w.appearances.find(appid);
        const std::string name = app == w.appearances.end() ? "" : net::plainText(app->second.fields.name);
        const net::VerbSrc src{key & FB_MOB ? model::kTargetMob : model::kTargetObj, key & ~FB_MOB};
        return c->complete(net::InputModel::atomVerb(entry->second, src, name, w.haveSelf,
                                                     [c](const net::VerbArgSpec& a) { return c->argument(a); }),
                           arguments(args, count));
    });
}

int32_t fb_next_event(fb_client* c, fb_event* o) {
    return guard(int32_t(0), [&]() -> int32_t {
        auto& queue = c->login->events;
        auto& late = c->login->late;
        const auto& list = c->world().resources;
        const auto arrived = [&](fb_client::Event& e) {
            if (e.unlisted && e.id < list.size()) {
                e.unlisted = false;
                e.resource = list[e.id].first;
                c->net->resources().prioritize({e.resource});
            }
            if (e.unlisted || !c->files.count(e.resource)) return false;
            Bytes file;
            return !c->readFile(e.resource, file) || !bridge::isRecipe(file) || c->compose(file, e.data);
        };
        for (auto it = late.begin(); it != late.end(); ++it) {
            if (!arrived(*it)) continue;
            queue.push_front(std::move(*it));
            late.erase(it);
            break;
        }
        for (;; queue.pop_front()) {
            if (queue.empty()) return 0;
            auto& e = queue.front();
            if (e.kind != FB_BROWSE_FILE || arrived(e)) break;
            // A page must not open before its files are there, but one that never comes must not block the rest. While
            // others still come in, the server is only slow.
            const int64_t now = steadyNs();
            if (now - std::max(e.since, c->lastFile) < 10'000'000'000 && now - e.since < 60'000'000'000) return 0;
            late.push_back(std::move(e));
        }
        c->event = std::move(queue.front());
        queue.pop_front();
        const auto& e = c->event;
        c->eventChoices.clear();
        for (const auto& s : e.choices) c->eventChoices.push_back(s.c_str());
        *o = {};
        o->kind = e.kind;
        o->id = e.id;
        o->title = e.title.c_str();
        o->text = e.text.c_str();
        o->value = e.value.c_str();
        if (e.kind == FB_BROWSE_FILE && e.name.empty()) c->event.name = c->files[e.resource];
        o->name = e.name.c_str();
        o->types = e.types;
        o->w = e.w;
        o->h = e.h;
        o->is_list = e.list;
        o->choice_count = int32_t(c->eventChoices.size());
        o->choices = c->eventChoices.data();
        if (e.kind == FB_SAVE_FILE) o->data = e.data.data(), o->data_len = int32_t(e.data.size());
        if (e.kind == FB_BROWSE_FILE) {
            bool read = true;
            if (e.data.empty())
                read = c->readFile(e.resource, c->file);
            else
                c->file = e.data;
            if (Bytes one; read && bridge::firstPicture(c->file, one)) c->file = std::move(one);
            o->data = read ? c->file.data() : nullptr;
            o->data_len = read ? int32_t(c->file.size()) : -1;
        }
        return 1;
    });
}

int32_t fb_next_effect(fb_client* c, fb_effect* o) {
    return guard(int32_t(0), [&]() -> int32_t {
        auto& queue = c->login->effects;
        const auto& list = c->world().resources;
        for (auto it = queue.begin(); it != queue.end();) {
            auto& e = *it;
            if (e.fields.kind == FB_SOUND) {  // one that waits for its file holds up nothing else
                const bool known = e.ordinal < list.size();
                if (known) e.fields.resource = list[e.ordinal].first;
                if (!known || !c->files.count(e.fields.resource)) {
                    if (known && !e.asked) {
                        c->net->resources().prioritize({e.fields.resource});
                        e.asked = true;
                    }
                    if (steadyNs() - e.since > 300'000'000'000)
                        it = queue.erase(it);
                    else
                        ++it;
                    continue;
                }
            }
            c->effect = std::move(e);
            queue.erase(it);
            *o = c->effect.fields;
            o->icon_state = c->effect.state.c_str();
            o->step_count = int32_t(c->effect.steps.size());
            o->steps = c->effect.steps.data();
            return 1;
        }
        return 0;
    });
}

int32_t fb_text_height(const char* html, int32_t width) {
    return guard(int32_t(0), [&]() -> int32_t { return bridge::textSize(html, width).second; });
}

int32_t fb_make_sound(const uint8_t* file, int32_t length, float frequency, float pan, fb_sound* o) {
    *o = {};
    return guard(int32_t(0), [&]() -> int32_t {
        auto made = std::make_unique<bridge::Sound>();
        if (!bridge::playable(ByteSpan(file, size_t(length)), frequency, pan, *made)) return 0;
        *o = {made->data.data(), int32_t(made->data.size()), made->wav, made->seconds, made.get()};
        made.release();
        return 1;
    });
}

void fb_free_sound(fb_sound* s) {
    delete static_cast<bridge::Sound*>(s->handle);
    *s = {};
}

int32_t fb_answer(fb_client* c, int32_t alert, uint32_t id, const char* value) {
    return guard(int32_t(-1), [&]() -> int32_t {
        if (!alert && id >= kOwnQuestion) return c->answerAsked(id, value);
        auto& book = c->login->prompts.book;
        const model::PromptReply r = alert   ? book.answerAlert(id, value ? value : "")
                                     : value ? book.answerInput(id, value)
                                             : book.cancel(id);
        if (!r.type || !c->net->sendInput(r.type, r.body)) return -1;
        if (r.type == C2S::InputResolve) c->login->resolving.push_back(id);
        return 0;
    });
}

int32_t fb_answer_file(fb_client* c, uint32_t id, const char* name, const uint8_t* data, int32_t length) {
    return guard(int32_t(-1), [&]() -> int32_t {
        if (id >= kOwnQuestion) {
            auto asked = c->login->asked.extract(id);
            if (!asked || asked.mapped().how.kind != net::ArgPrompt::File) return -1;
            net::CommandResult r;
            const net::MissingArg m = r.missing.emplace(std::move(asked.mapped().arg));
            if (data) return c->complete(std::move(r), {{name, Bytes(data, data + length)}}) == FB_SENT ? 0 : -1;
            if (asked.mapped().how.allowNull) c->complete(std::move(r), {{}});
            return 0;
        }
        const model::Prompt* p = c->login->prompts.book.find(id, false);
        if (!p || !p->wantsFile()) return -1;
        const auto answer = [c, id](uint32_t ordinal) {
            const model::PromptReply r = c->login->prompts.book.answerFile(id, ordinal);
            if (r.type) c->net->sendInput(r.type, r.body);
        };
        if (data)
            c->upload(name, Bytes(data, data + length), answer);
        else
            answer(net::kNoFile);
        return 0;
    });
}

int32_t fb_answer_winget(fb_client* c, uint32_t id, const char* value) {
    return guard(int32_t(-1), [&]() -> int32_t { return c->net->replyWinget(id, value ? value : "") ? 0 : -1; });
}

void fb_get_stat(fb_client* c, fb_stat* o) {
    *o = {};
    guard(0, [&] {
        const model::World& w = c->world();
        auto& l = *c->login;
        l.statTabs.clear();
        l.statTabPtrs.clear();
        l.statText.clear();
        l.statLines.clear();
        for (const auto& t : w.stat.tabs) l.statTabs.push_back(net::plainText(t));
        for (const auto& t : l.statTabs) l.statTabPtrs.push_back(t.c_str());
        l.statText.reserve(w.stat.lines.size() * 2);  // the records below point into it
        for (const auto& line : w.stat.lines) {
            const char* name = l.statText.emplace_back(net::plainText(line.name)).c_str();
            const char* value = l.statText.emplace_back(model::statText(w, line)).c_str();
            const model::StatValue v = model::statValueOf(line.value);
            proto::enc::AtomRef ref;
            const bool atom = model::statRowRef(w, v, ref) && ref.kind != proto::enc::RefTurfId;
            l.statLines.push_back(
                {name, value, atom ? ref.ref | (ref.kind == proto::enc::RefMob ? FB_MOB : 0) : 0, atom});
        }
        o->tab_count = int32_t(l.statTabPtrs.size());
        o->tabs = l.statTabPtrs.data();
        o->selected = w.stat.selected;
        o->line_count = int32_t(l.statLines.size());
        o->lines = l.statLines.data();
        return 0;
    });
}

int32_t fb_select_stat(fb_client* c, int32_t tab) {
    return guard(int32_t(-1), [&]() -> int32_t {
        model::StatTabSelect s;
        if (!model::selectStatTab(c->login->model.worldMut(), tab, s)) return -1;
        return c->net->sendInput(C2S::StatTab, model::encodeStatTabBody(s.index, s.token, s.name)) ? 0 : -1;
    });
}

int32_t fb_click_stat(fb_client* c, uint32_t key, const fb_mouse* m) {
    return guard(int32_t(-1), [&]() -> int32_t {
        namespace enc = proto::enc;
        model::StatRowClick click;
        click.button = m->button == 2 ? "middle" : "left";
        click.mods = {m->ctrl != 0, m->shift != 0, m->alt != 0};
        click.control = "infowindow.info";
        const enc::AtomRef ref = key & FB_MOB ? enc::mobRef(key & ~FB_MOB) : enc::objRef(key);
        return c->net->sendInput(C2S::Command, model::statRowClickBody(c->world(), ref, click)) ? 0 : -1;
    });
}

int32_t fb_topic(fb_client* c, const char* href) {
    return guard(int32_t(-1),
                 [&]() -> int32_t { return c->net->sendInput(C2S::Topic, proto::enc::encodeTopic(href)) ? 0 : -1; });
}
