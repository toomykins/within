// Overlays and underlays: each entry of an atom's lists becomes a child appearance of its own, sent before the
// appearance that names it. Covers entries built from strings, /image, /mutable_appearance and other datums.
#include <algorithm>

#include "game.h"

namespace within::game {

namespace {

constexpr int kMaxOverlayDepth = 8;
constexpr float kFloatLayer = -1.0f;
constexpr int16_t kFloatPlane = -32767;

}  // namespace

// One overlay entry resolved to the fields of its appearance, with its own overlays beneath it.
struct Game::OvNode {
    ApprArgs look;
    std::vector<OvNode> overlays, underlays;
    std::vector<OvNode> pointers;  // at pointerAt
    std::vector<int> pointerAt;

    Bytes body() const {
        ApprArgs a = look;
        a.worn = true;
        return atomAppearance(a);
    }
    Bytes contentKey() const {
        Bytes b = body();
        b.erase(b.begin(), b.begin() + 4);
        for (const auto& c : overlays) {
            b.push_back('o');
            Bytes k = c.contentKey();
            b.insert(b.end(), k.begin(), k.end());
        }
        for (const auto& c : underlays) {
            b.push_back('u');
            Bytes k = c.contentKey();
            b.insert(b.end(), k.begin(), k.end());
        }
        for (size_t i = 0; i < pointers.size(); i++) {
            b.push_back('p');
            b.push_back(uint8_t(pointerAt[i]));
            Bytes k = pointers[i].contentKey();
            b.insert(b.end(), k.begin(), k.end());
        }
        return b;
    }
};

// The look a text stands for: that icon state, of whatever wears it.
Game::OvNode Game::textLook(const Value& state) {
    OvNode n;
    if (state.isString()) n.look.iconState = std::string(state.str()->view());
    n.look.w = n.look.h = uint16_t(iconSize());
    n.look.layer = kFloatLayer;
    n.look.attrs.plane = kFloatPlane;
    n.look.attrs.mousePointers[2] = {true, 0};
    n.look.textSet = true;
    return n;
}

// A mouse pointer of the world's own: a text or a file stands for the look image() gives it.
std::optional<Game::OvNode> Game::pointerNode(const Value& v) {
    if (v.isNumber() || v.isNull()) return std::nullopt;
    if (v.isHeap() && !v.isString() && v.tag() == Tag::Image) return overlayNodeFromObject(v, 0);
    OvNode n = textLook(v);
    if (!v.isString()) n.look.iconResId = iconValueOrd(v, 0xffff), n.look.flags = kFlagVisible;
    return n;
}

std::vector<Game::OvNode> Game::overlayNodes(const Value& obj, bool under, int depth) {
    std::vector<OvNode> out;
    if (!obj.isHeap() || depth >= kMaxOverlayDepth) return out;
    Value lv = under ? varOf(obj, "underlays") : varOf(obj, "overlays");
    if (!lv.isList()) return out;
    const List* l = lv.list();
    if (!l || l->size() == 0) return out;
    for (uint32_t i = 0; i < l->size(); i++) {
        const Value& el = l->at(i);
        if (el.isString()) {
            if (el.str()->len()) out.push_back(textLook(el));
        } else if (el.isHeap() && !el.isList()) {
            if (auto n = overlayNodeFromObject(el, depth)) out.push_back(std::move(*n));
        }
    }
    if (under) std::reverse(out.begin(), out.end());  // of one layer, the last added is lowest
    std::stable_sort(out.begin(), out.end(),
                     [](const OvNode& a, const OvNode& b) { return a.look.layer < b.look.layer; });
    return out;
}

std::optional<Game::OvNode> Game::overlayNodeFromObject(const Value& o, int depth) {
    noteRead(o);
    if (o.tag() == Tag::Image || o.tag() == Tag::Obj || o.tag() == Tag::Mob || o.tag() == Tag::Datum) {
        if (o.datum()->deleted()) return std::nullopt;
    }
    int t = interp_->typeOf(o);
    if (t < 0) return std::nullopt;
    const std::string& path = interp_->prog.types[size_t(t)]->path;
    // An image or mutable_appearance made from an atom or a type wears that source's compiled appearance: its
    // mouse-proc bits, flags and glyph.
    int srcT = interp_->appearanceSourceType(o);
    const bool textKind = interp_->textAppearance(o);  // wears a text overlay's appearance
    const std::string& srcPath = srcT >= 0 ? interp_->prog.types[size_t(srcT)]->path : path;
    OvNode n;
    liveLook(o, textKind ? nullptr : appearanceForType(srcPath), n.look);
    n.overlays = overlayNodes(o, false, depth + 1);
    n.underlays = overlayNodes(o, true, depth + 1);
    static constexpr Name kPointers[3] = {"mouse_over_pointer", "mouse_drag_pointer", "mouse_drop_pointer"};
    for (int i = 0; i < 3 && depth < kMaxOverlayDepth; i++)
        if (n.look.attrs.mousePointers[i].look)
            if (auto p = pointerNode(varOf(o, kPointers[i])))
                n.pointers.push_back(std::move(*p)), n.pointerAt.push_back(i);
    return n;
}

uint32_t Game::emitOverlayTree(const OvNode& n, const OvSink& sink) {
    ApprArgs a = n.look;
    a.worn = true;
    for (const auto& c : n.overlays) a.overlays.push_back(emitOverlayTree(c, sink));
    for (const auto& c : n.underlays) a.underlays.push_back(emitOverlayTree(c, sink));
    for (size_t i = 0; i < n.pointers.size(); i++)
        a.attrs.mousePointers[n.pointerAt[i]].appid = emitOverlayTree(n.pointers[i], sink);
    return sink(atomAppearance(a));
}

// An entry of an atom's own overlays or underlays: a kept look, or a node built for the occasion.
struct Game::WornEntry {
    float layer = 0;
    Value look;
    std::shared_ptr<Worn> worn;
    std::optional<OvNode> node;
};

Game::Worn Game::buildWorn(const Value& look) {
    Worn w;
    if (auto n = overlayNodeFromObject(look, 0)) {
        w.shown = true, w.layer = n->look.layer;
        const Bytes k = n->contentKey();
        w.key.assign(k.begin(), k.end());
    }
    return w;
}

// As overlayNodes() of the atom itself.
std::vector<Game::WornEntry> Game::wornEntries(const Value& obj, bool under) {
    std::vector<WornEntry> out;
    if (!obj.isHeap()) return out;
    const Value lv = varOf(obj, under ? Name("underlays") : Name("overlays"));
    if (!lv.isList() || lv.list()->size() == 0) return out;
    out.reserve(lv.list()->size());
    for (const Value& el : *lv.list()) {
        WornEntry e;
        if (el.isString()) {
            if (!el.str()->len()) continue;
            e.node = textLook(el);
        } else if (!el.isHeap() || el.isList()) {
            continue;
        } else if ((e.worn = wornOf(el))) {
            if (!e.worn->shown) continue;
            e.look = el, e.layer = e.worn->layer;
        } else if (!(e.node = overlayNodeFromObject(el, 0))) {
            continue;
        }
        if (e.node) e.layer = e.node->look.layer;
        out.push_back(std::move(e));
    }
    if (under) std::reverse(out.begin(), out.end());  // of one layer, the last added is lowest
    std::stable_sort(out.begin(), out.end(), [](const WornEntry& a, const WornEntry& b) { return a.layer < b.layer; });
    return out;
}

uint32_t Game::emitEntry(WornEntry& e, const OvSink& sink) {
    if (e.node) return emitOverlayTree(*e.node, sink);
    if (apprTap) return emitOverlayTree(*overlayNodeFromObject(e.look, 0), sink);  // chainLook(): numbers of its own
    Worn& w = *e.worn;
    if (!w.numbered || w.freed != appr_.freed()) {
        const auto n = overlayNodeFromObject(e.look, 0);
        w.ids.clear();
        // Through the sink: a login numbers what it defines itself, and moves the shared numbers out of its way first.
        const uint32_t own = emitOverlayTree(*n, [&](const Bytes& body) {
            const uint32_t id = sink(body);
            if (std::find(w.ids.begin(), w.ids.end(), id) == w.ids.end()) w.ids.push_back(id);
            return id;
        });
        w.numbered = true, w.freed = appr_.freed();
        return own;
    }
    uint32_t own = 0;
    for (uint32_t id : w.ids) own = sink(apprFrame(id));
    return own;
}

void Game::emitWorn(const Value& obj, const OvSink& sink, ApprArgs& a) {
    for (auto& e : wornEntries(obj, false)) a.overlays.push_back(emitEntry(e, sink));
    for (auto& e : wornEntries(obj, true)) a.underlays.push_back(emitEntry(e, sink));
    static constexpr Name kPointers[3] = {"mouse_over_pointer", "mouse_drag_pointer", "mouse_drop_pointer"};
    for (int i = 0; i < 3; i++)
        if (a.attrs.mousePointers[i].look)
            if (auto p = pointerNode(varOf(obj, kPointers[i])))
                a.attrs.mousePointers[i].appid = emitOverlayTree(*p, sink);
}

// A digest of what an atom wears, to notice a change in it.
std::string Game::overlaySigRaw(const Value& obj) {
    if (!obj.isHeap()) return {};
    std::string sig;
    for (bool under : {false, true}) {
        for (const auto& e : wornEntries(obj, under)) {
            if (e.worn) {
                sig += e.worn->key;
                continue;
            }
            const Bytes k = e.node->contentKey();
            sig.append(k.begin(), k.end());
        }
        sig.push_back('|');
    }
    return sig == "||" ? std::string() : sig;
}

// The sink a client's stream uses: a child takes the id its content already has, and goes out ahead of the parent
// the first time that client is told of it.
Game::OvSink Game::sinkFor(Session& s, std::vector<Bytes>& frames) {
    return [this, &s, &frames](const Bytes& body) {
        Bytes content(body.begin() + 4, body.end());
        uint32_t id = appr_.alloc(content);
        if (!appr_.wasSent(s.apprKey(), id)) {
            Bytes out = body;
            for (int i = 0; i < 4; i++) out[size_t(i)] = uint8_t(id >> (8 * i));
            frames.push_back(std::move(out));
        }
        appr_.markSent(s.apprKey(), id);
        return id;
    };
}

}  // namespace within::game
