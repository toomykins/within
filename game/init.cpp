#include <algorithm>
#include <cctype>
#include <cstring>

#include "../vm/ops.h"
#include "game.h"
#include "net/platform.h"
#include "dmb/skin.h"

namespace within::game {

namespace {
uint8_t genderBits(const Value& v) {
    std::string_view g = v.str()->view();
    return g == "male" ? 0x40 : g == "female" ? 0x80 : g == "plural" ? 0xc0 : 0;
}

constexpr int kDefaultView = 2;
constexpr int kDefaultTickLag = 100;
constexpr uint32_t kTypeIcon = 0xfffffffeu;  // a turf that wears its type's icon

std::string leafName(const std::string& path) {
    size_t i = path.rfind('/');
    return i == std::string::npos ? path : path.substr(i + 1);
}

struct Stamp {
    uint32_t major;
    uint16_t build;
};
Stamp stampVersion(uint32_t major, uint16_t) { return major == 516 ? Stamp{516, 1684} : Stamp{515, 1642}; }

Bytes le32(uint32_t v) {
    Bytes b;
    put32(b, v);
    return b;
}

}  // namespace

// ---- the world as the dmb describes it ----

// Resolves the world's .dmf, if it has one: the .dmb names a resource-reference entry, and the .rsc holds
// the interface as plain text under that entry's id. Any failure leaves the world skinless.
void Game::loadSkin() {
    if (!dmb_ || !rsc_) return;
    const uint32_t idx = dmb_->world.skin;
    if (idx >= dmb_->resourceRefs.size()) return;
    uint32_t id = dmb_->resourceRefs[idx].resId;
    for (const auto& r : rsc_->resources) {
        if (r.resId != id) continue;
        auto span = rsc_->bytes(r);
        skinResId_ = id;
        skinDmf_.assign(reinterpret_cast<const char*>(span.data()), span.size());
        return;
    }
}

// A /client type that declares `view` replaces world.view for every client: the radius it announces, unclamped
// by the map. A fractional or negative value is not a radius that can be announced.
bool Game::clientViewOverride(int& radius) const {
    if (!interp_) return false;
    int ct = interp_->prog.typeByPath("/client");
    const DmString* n = interned("view");
    if (ct < 0 || !n) return false;
    const vm::TypeInfo& ti = *interp_->prog.types[size_t(ct)];
    uint16_t sl = ti.ot ? ti.ot->slotOf(n) : ObjType::kNoSlot;
    if (sl == ObjType::kNoSlot) return false;
    const Value& v = ti.ot->defaultAt(sl);
    if (!v.isNumber()) return false;
    int r = int(v.num());
    if (r < 0 || float(r) != v.num()) return false;
    radius = r;
    return true;
}

namespace {

// The tiles of an axis the streamed map window spans, centred on the eye: the view and six more each way.
int windowSpan(int viewSpan) { return 2 * (viewSpan / 2 + 6) + 1; }

// A view value is a radius ("view = 5") or a size ("view = \"19x15\"").
bool extentOfValue(const Value& v, ViewExtent& e) {
    if (v.isNumber()) {
        if (v.num() < 0) return false;
        int r = int(v.num());
        e.loX = e.hiX = e.loY = e.hiY = r;
        return true;
    }
    if (!v.isString()) return false;
    std::string s(v.str()->view());
    size_t i = s.find_first_of("xX");
    if (i == std::string::npos || i == 0 || i + 1 >= s.size()) return false;
    int w = std::atoi(s.substr(0, i).c_str()), h = std::atoi(s.substr(i + 1).c_str());
    if (w <= 0 || h <= 0) return false;
    e.loX = w / 2, e.hiX = w - 1 - w / 2;
    e.loY = h / 2, e.hiY = h - 1 - h / 2;
    return true;
}

}  // namespace

ViewExtent Game::viewExtent(const Session* s) const {
    ViewExtent e;
    if (s && s->client.isHeap() && extentOfValue(varOfText(s->client, "view"), e)) return e;
    if (int cv = 0; clientViewOverride(cv)) {
        e.loX = e.hiX = e.loY = e.hiY = cv;
        return e;
    }
    if (interp_ && extentOfValue(interp_->worldVar(interp_->prog.nm.view), e)) return e;
    const auto& w = dmb_->world;
    if (w.viewW >= 1 && w.viewH >= 1) {
        e.loX = w.viewW / 2, e.hiX = w.viewW - 1 - w.viewW / 2;
        e.loY = w.viewH / 2, e.hiY = w.viewH - 1 - w.viewH / 2;
        return e;
    }
    int v = w.worldView >= 0 ? w.worldView : kDefaultView;
    e.loX = e.hiX = e.loY = e.hiY = v;
    return e;
}

bool Game::showsWholeMap(const ViewExtent& e) const {
    const int mx = dmb_->grid.maxX, my = dmb_->grid.maxY;
    int cv = 0;
    return dmb_->worldViewUnset && mx <= 21 && my <= 21 && e.width() == mx && e.height() == my &&
           !clientViewOverride(cv);
}

int Game::iconSize() const { return dmb_->iconSize(); }

std::string Game::worldName() const {
    if (!dmb_->world.name.empty()) return dmb_->world.name;
    std::string p = cfg_.dmbPath;
    size_t sl = p.rfind('/');
    std::string base = sl == std::string::npos ? p : p.substr(sl + 1);
    size_t dot = base.rfind('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
    if (base == "test" || base.empty()) {
        std::string dir = sl == std::string::npos ? "" : p.substr(0, sl);
        size_t s2 = dir.rfind('/');
        std::string d2 = s2 == std::string::npos ? dir : dir.substr(s2 + 1);
        if (!d2.empty() && d2 != ".") return d2;
    }
    return base;
}

std::string Game::worldMobPath() const { return dmb_->world.mobPath.empty() ? "/mob" : dmb_->world.mobPath; }

const dmb::Appearance* Game::appearanceForTruePath(std::string path) const {
    auto hit = apprTrueCache_.find(path);
    if (hit != apprTrueCache_.end()) return hit->second;
    const dmb::Appearance* r = findApprTrue(path);
    apprTrueCache_.emplace(std::move(path), r);
    return r;
}

const dmb::Appearance* Game::findApprTrue(std::string path) const {
    while (!path.empty()) {
        for (const auto& a : dmb_->appearances)
            if (a.hasAppearance && a.path == path) return &a;
        size_t i = path.rfind('/');
        if (i == std::string::npos || i == 0) break;
        path.resize(i);
    }
    return nullptr;
}

const dmb::Appearance* Game::appearanceForType(std::string path) const {
    auto hit = apprTypeCache_.find(path);
    if (hit != apprTypeCache_.end()) return hit->second;
    const dmb::Appearance* r = findApprType(path);
    apprTypeCache_.emplace(std::move(path), r);
    return r;
}

const dmb::Appearance* Game::findApprType(std::string path) const {
    while (!path.empty()) {
        for (const auto& a : dmb_->appearances)
            if (a.hasAppearance && a.path == path) return &a;
        size_t i = path.rfind('/');
        if (i == std::string::npos || i == 0) break;
        path.resize(i);
    }
    return nullptr;
}

static uint32_t wireIconResId(const dmb::Appearance* a) {
    if (!a) return 0;
    if (a->iconResIndex == 0xffff) return 0xffff;
    return a->iconResIndex;
}

ApprAttrs Game::attrsFor(const dmb::Appearance* a) const {
    ApprAttrs at;
    if (!a) return at;
    at.color = a->color;
    float v;
    if (a->varNum("plane", &v)) at.plane = int16_t(v);
    if (a->varNum("pixel_x", &v)) at.pixelX = int16_t(v);
    if (a->varNum("pixel_y", &v)) at.pixelY = int16_t(v);
    if (a->varNum("pixel_w", &v)) at.pixelW = int16_t(v);
    if (a->varNum("pixel_z", &v)) at.pixelZ = int16_t(v);
    if (a->varNum("icon_w", &v)) at.iconW = int16_t(v);
    if (a->varNum("icon_z", &v)) at.iconZ = int16_t(v);
    if (a->varNum("glide_size", &v)) at.glideSize = v;
    if (a->varNum("blend_mode", &v)) at.blendMode = uint8_t(v);
    if (a->varNum("alpha", &v)) at.alpha = uint8_t(v), at.alphaSet = true;
    if (a->varNum("luminosity", &v)) at.luminosity = uint8_t(v);
    if (a->varNum("invisibility", &v)) at.invisibility = uint8_t(v);
    std::string s;
    if (a->varStr("screen_loc", &s)) at.screenLoc = s;
    if (a->appearanceFlags) at.appearanceFlags = a->appearanceFlags;
    at.typeDir = a->dir;
    at.mouseOpacityBits = a->mouseOpacityBits;
    at.mouseProcBits = a->mouseProcBits;
    if (a->varNum("mouse_opacity", &v)) at.mouseOpacityBits = uint32_t(uint8_t(uint8_t(v) - 1)) & 3;
    static const char* names[3] = {"mouse_over_pointer", "mouse_drag_pointer", "mouse_drop_pointer"};
    for (int i = 0; i < 3; i++)
        if (a->varNum(names[i], &v) && v >= 0 && v < 256) at.mousePointers[i] = {true, uint8_t(v)};
    return at;
}

void Game::liveLook(const Value& obj, const dmb::Appearance* ap, ApprArgs& a) {
    const bool seeded = dmb_->typeTableTrusted();
    a.dirLive = seeded;
    if (const uint32_t ds = obj.isHeap() ? obj.datum()->dirState() : 0)
        a.dirSet = ds & Datum::kDirSet, a.dirFixed = ds & Datum::kDirFixed;
    a.onScreen = obj.isHeap() && obj.datum()->onScreen();
    a.attrs = seeded ? ApprAttrs() : attrsFor(ap);
    ApprAttrs& at = a.attrs;
    if (ap) a.iconRef = ap->iconRef, at.typeDir = ap->dir, at.mouseProcBits = ap->mouseProcBits;
    auto num = [&](Name n, float unset) {
        const Value v = varOf(obj, n);
        return v.isNumber() ? v.num() : unset;
    };
    auto text = [&](Name n, std::string& out) {
        const Value v = varOf(obj, n);
        if (v.isString()) out = std::string(v.str()->view());
        return v.isString();
    };
    a.name.clear(), a.suffix.clear(), a.iconState.clear(), a.text.clear(), a.maptext.clear();
    if (ap && !seeded) a.iconState = ap->iconState, a.suffix = ap->suffix;
    text("name", a.name);
    text("suffix", a.suffix);
    text("icon_state", a.iconState);
    text("maptext", a.maptext);
    a.textSet = true;
    if (!text("text", a.text) && !seeded && !a.name.empty()) a.text = a.name.substr(0, 1);
    a.iconResId = liveIconResId(obj, seeded ? 0xffff : wireIconResId(ap));
    const uint16_t box = uint16_t(iconSize());
    a.w = uint16_t(num("maptext_width", box)), a.h = uint16_t(num("maptext_height", box));
    a.maptextX = int16_t(num("maptext_x", 0)), a.maptextY = int16_t(num("maptext_y", 0));
    a.dir = uint8_t(num("dir", 2));
    a.layer = num("layer", ap ? ap->layer : 2.0f);
    // A bare mutable_appearance and a text's look have none of an atom's flags.
    const int srcT = interp_->appearanceSourceType(obj);
    const bool bare =
        interp_->textAppearance(obj) || (srcT >= 0 && interp_->prog.types[size_t(srcT)]->visFamily == vm::kVisMutable);
    a.flags = bare ? 0 : kFlagVisible;
    if (num("density", 0) != 0) a.flags |= kFlagDense;
    // The client's line of sight reads this bit: a closed door hides what is behind it.
    if (num("opacity", 0) != 0) a.flags |= kFlagOpaque;
    if (const Value g = varOf(obj, "gender"); g.isString()) a.flags |= genderBits(g);
    if (num("mouse_drop_zone", 0) != 0) a.extraFlags |= kDropZoneBit;
    if (num("override", 0) != 0) a.extraFlags |= kImageOverrideFlag;
    if (seeded || at.color.empty())
        if (std::string c; text("color", c)) at.color = c;
    if (float v = num("alpha", 255); seeded || !at.alphaSet) at.alpha = uint8_t(v), at.alphaSet = true;
    at.plane = int16_t(num("plane", at.plane));
    at.glideSize = num("glide_size", at.glideSize);
    at.animMove = uint8_t(uint32_t(num("animate_movement", 1)) & 3);
    at.blendMode = uint8_t(num("blend_mode", at.blendMode));
    at.invisibility = uint8_t(int(num("invisibility", 0)));
    at.infraLuminosity = uint8_t(int(num("infra_luminosity", 0)));
    at.luminosity = uint8_t(int(num("luminosity", 0))), at.lumLive = true;
    if (float lum = 0; int8_t(at.luminosity) > 7 && ap && ap->varNum("luminosity", &lum))
        at.typeLum = uint8_t(int(lum));
    at.appearanceFlags = uint32_t(num("appearance_flags", 0)) | (seeded ? 0 : at.appearanceFlags);
    at.visFlags = uint16_t(num("vis_flags", 0));
    at.pixelX = int16_t(num("pixel_x", 0)), at.pixelY = int16_t(num("pixel_y", 0));
    at.pixelW = int16_t(num("pixel_w", 0)), at.pixelZ = int16_t(num("pixel_z", 0));
    at.iconW = int16_t(num("icon_w", 0)), at.iconZ = int16_t(num("icon_z", 0));
    at.mouseOpacityBits = uint32_t(int(num("mouse_opacity", 1)) - 1) & 3;
    static constexpr Name kPointers[3] = {"mouse_over_pointer", "mouse_drag_pointer", "mouse_drop_pointer"};
    for (int i = 0; i < 3; i++) {
        const Value v = varOf(obj, kPointers[i]);
        const bool look = !v.isNumber() && !v.isNull();
        at.mousePointers[i] = {true, look ? kPointerLook : uint8_t(v.isNumber() ? v.num() : 0), look};
    }
    text("screen_loc", at.screenLoc);
    applyRuntimeFx(obj, at);
}

Bytes Game::floorAppearance(uint32_t appid) const {
    ApprArgs a;
    a.appid = appid;
    a.marker = kMarkerTurf;
    a.flags = kFlagsTurf;
    a.dir = 2;
    uint16_t sz = uint16_t(iconSize());
    a.name = "turf";
    a.w = a.h = sz;
    a.layer = 2.0f;
    a.iconResId = 0;
    if (const auto* t = appearanceForType("/turf")) {
        a.iconRef = t->iconRef;
        a.iconResId = wireIconResId(t);
        a.layer = t->layer;
        a.flags = t->flags;
        a.attrs = attrsFor(t);
    }
    return atomAppearance(a);
}

namespace {
uint64_t fnv(uint64_t h, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        h ^= (v >> (8 * i)) & 0xff;
        h *= 0x100000001b3ull;
    }
    return h;
}
}  // namespace

// The area the clients' registry names first: that of the map's first turf.
Atom* Game::registryArea() const {
    Atom* t = interp_->gridSize() ? interp_->gridAt(0) : nullptr;
    return t ? t->loc : nullptr;
}

// What a client needs to redraw the area: the vars of its appearance, hashed.
uint64_t Game::areaSigRaw(Atom* area) {
    Value av = Value::of(area);
    uint64_t h = atomSigRaw(av, true, false);
    for (unsigned char c : overlaySig(av)) h = fnv(h, c);
    return h;
}

// `from` gets the entry that keeps it, null when it cannot be kept.
uint64_t Game::areaSig(Atom* area, const SigEntry** from) {
    if (from) *from = nullptr;
    if (!area) return 0;
    SigEntry* e = sigParts(Value::of(area), kHaveArea);
    if (!e) return areaSigRaw(area);
    e->is = SigEntry::Is::Area;
    if (from) *from = e;
    return e->turf;
}

// Asks to be told when a turf leaves the area or comes to it.
void Game::watchArea(uint32_t index) {
    const Atom* area = areaByIndex(index);
    if (area && area->contents.isList()) watchFor(area->contents.list(), &areasMoved_);
}

// An area is named by its place in the world's registry, the number of its \ref.
uint32_t Game::areaIndexAt(int x, int y, int z) const {
    const Atom* t = interp_->turfAt(x, y, z);
    return t && t->loc ? t->loc->id() : 0;
}

Atom* Game::areaByIndex(uint32_t index) {
    HeapObject* o = heap_.byId(Tag::Area, index);
    return o ? interp_->atomOf(Value::of(o)) : nullptr;
}

// Binds those of the areas whose look the client does not have; `looks` gets the appearances to send first.
AreaBinds Game::bindAreas(Session& s, const std::set<uint32_t>& which, std::vector<Bytes>& looks) {
    AreaBinds binds;
    for (uint32_t index : which) {
        Atom* area = areaByIndex(index);
        if (!area) continue;
        const SigEntry* from = nullptr;
        const uint64_t sig = areaSig(area, &from);
        s.ground.mints |= from && from->mintDep;
        s.ground.loose |= !from;
        auto [told, fresh] = s.areas.try_emplace(index, sig);
        if (!fresh && told->second == sig) continue;
        told->second = sig;
        std::vector<Bytes> kids;
        OvSink sink = sinkFor(s, kids);
        Bytes body = areaAppearance(0, &sink, area);
        const uint32_t appid = appr_.alloc(Bytes(body.begin() + 4, body.end()));
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
        for (Bytes& k : kids) looks.push_back(std::move(k));
        if (!appr_.wasSent(s.apprKey(), appid)) looks.push_back(std::move(body));
        appr_.markSent(s.apprKey(), appid);
        binds.push_back({index, appid});
    }
    return binds;
}

Bytes Game::areaAppearance(uint32_t appid, const OvSink* sink, Atom* area) {
    std::string name = "area";
    const bool other = area && area != registryArea();
    if (!area) area = registryArea();
    Value av = area ? Value::of(area) : Value();
    if (area) {
        Value n = varOf(av, "name");
        if (n.isString() && !n.str()->view().empty()) name = std::string(n.str()->view());
    }
    ApprArgs a;
    a.appid = appid;
    a.marker = kMarkerArea;
    a.flags = kFlagsArea;
    a.name = name;
    a.w = a.h = 0x20;
    a.iconRef = 0xffff;
    a.dir = 2;
    a.layer = 1.0f;
    a.iconResId = 0xffff;
    a.attrs.luminosity = 1;
    if (area) {
        liveLook(av, appearanceForType(interp_->prog.types[area->vmFlags]->path), a);
        // The glyph stays that of the name the area had when the first client was told of it.
        if (a.name.empty()) a.name = name;
        if (!other && areaGlyph_ == 0 && !name.empty()) areaGlyph_ = name[0];
        if (!other && areaGlyph_) a.text = std::string(1, areaGlyph_);
        a.dir = 2;
        a.verbSection = verbsOf(av).section;
        if (sink) emitWorn(av, *sink, a);
    }
    return atomAppearance(a);
}

bool Game::movablePath(const std::string& p) const {
    auto under = [&](const char* root) {
        size_t n = std::strlen(root);
        return p == root || (p.size() > n && p.compare(0, n, root) == 0 && p[n] == '/');
    };
    return under("/obj") || under("/mob");
}

int Game::placedCount(bool mobsOnly) const {
    int& cached = placedCount_[mobsOnly ? 1 : 0];
    if (cached >= 0) return cached;
    int n = 0;
    for (const auto& p : dmb_->map.placements) {
        if (p.typeOrd < 0 || size_t(p.typeOrd) >= dmb_->types.size()) continue;
        std::string path = dmb_->typePath(dmb_->types[size_t(p.typeOrd)]);
        bool mob = path == "/mob" || path.compare(0, 5, "/mob/") == 0;
        if (mobsOnly ? mob : (movablePath(path) && !mob)) n++;
    }
    return cached = n;
}

Bytes Game::verbEntryFrame(const dmb::VerbInfo& v) {
    proto::VerbEntry e;
    e.id = v.wireId, e.name = v.name, e.desc = v.desc, e.category = v.category, e.head = v.head, e.src = v.src,
    e.flags = 0x04;
    if (!v.flags.empty()) {
        e.flags = v.flags[0];
        if (e.flags & 0x80) {
            if (v.flags.size() >= 6) {
                e.flagsExt = uint32_t(v.flags[1]) | uint32_t(v.flags[2]) << 8 | uint32_t(v.flags[3]) << 16 |
                             uint32_t(v.flags[4]) << 24;
                e.extByte = v.flags[5];
            } else {
                e.flags = 0x04;  // truncated extension: never emit a desyncing record
            }
        }
    }
    for (const auto& a : v.args) e.args.push_back({a.typeMask, a.filter, a.filterKind});
    return proto::encodeVerbEntry(e);
}

// The type's declared `name`, else the last path component.
std::string Game::typeDefaultName(int type) const {
    const vm::TypeInfo& ti = *interp_->prog.types[size_t(type)];
    const DmString* n = interned("name");
    if (n && ti.ot) {
        uint16_t sl = ti.ot->slotOf(n);
        if (sl != ObjType::kNoSlot) {
            const Value& v = ti.ot->defaultAt(sl);
            if (v.isString() && !v.str()->view().empty()) return std::string(v.str()->view());
        }
    }
    return leafName(ti.path);
}

// The placed movable standing on (x, y, z) whose type is `path`.
Atom* Game::placedObjAt(int x, int y, int z, const std::string& path) {
    Atom* t = interp_->turfAt(x, y, z);
    if (!t || !t->contents.isList()) return nullptr;
    for (const Value& v : *t->contents.list()) {
        Atom* a = interp_->atomOf(v);
        if (a && a->loc == t && interp_->prog.types[a->vmFlags]->path == path) return a;
    }
    return nullptr;
}

const DmString* Game::interned(Name name) const {
    if (const DmString* n = names_[name.idx]) return n;
    const DmString* n = const_cast<Heap&>(heap_).strings().find(name.text());
    if (n && n->pinned()) names_[name.idx] = n;
    return n;
}

Value Game::varOf(const Value& obj, Name name) const {
    if (!obj.isHeap() || obj.isString() || obj.isList()) return Value();
    noteRead(obj);
    Datum* d = obj.datum();
    const DmString* n = interned(name);
    if (!n) return Value();
    uint16_t s = d->type()->slotOf(n);
    if (s == ObjType::kNoSlot) return Value();
    const Value& v = d->peek(s);
    if (v.isList()) noteRead(v);
    return v;
}

Value Game::varOfText(const Value& obj, const char* name) const {
    if (!obj.isHeap() || obj.isString() || obj.isList()) return Value();
    Datum* d = obj.datum();
    const DmString* n = const_cast<Heap&>(heap_).strings().find(name);
    noteRead(obj);
    if (!n) return Value();
    uint16_t s = d->type()->slotOf(n);
    if (s == ObjType::kNoSlot) return Value();
    const Value& v = d->peek(s);
    if (v.isList()) noteRead(v);
    return v;
}

void Game::setVarOf(const Value& obj, const char* name, Value v) {
    if (!obj.isHeap()) return;
    Datum* d = obj.datum();
    const DmString* n = heap_.strings().find(name);
    if (!n) return;
    uint16_t s = d->type()->slotOf(n);
    if (s != ObjType::kNoSlot) d->set(s, std::move(v));
}

// The 0x26 body of a movable standing in the world: the type's base appearance, and for a mob the live name,
// icon_state, facing and verb ids.
Bytes Game::movableFlyweight(uint32_t appid, const std::string& path, bool isMob, const Value& obj,
                             const std::function<uint32_t(const Bytes&)>* sink, bool withPixel) {
    ApprArgs a;
    a.appid = appid;
    a.marker = kMarkerObj;
    a.flags = isMob ? kFlagsMob : kFlagsObj;
    a.dir = 2;
    a.name = leafName(path);
    const dmb::Appearance* ap = appearanceForType(path);
    a.w = a.h = uint16_t(iconSize());
    if (ap) {
        a.iconState = ap->iconState;
        a.iconRef = ap->iconRef;
        a.suffix = ap->suffix;
        a.flags |= uint8_t(ap->flags & kFlagGenderMask);
        a.iconResId = wireIconResId(ap);
        a.w = ap->maptextW, a.h = ap->maptextH;
        a.layer = ap->layer;
        a.attrs = attrsFor(ap);
        if (!ap->name.empty()) a.name = ap->name;
    }
    if (obj.isHeap()) {
        liveLook(obj, ap, a);
        a.verbSection = verbsOf(obj).section;
    }
    if (sink && obj.isHeap()) emitWorn(obj, *sink, a);
    if (!withPixel) a.attrs.pixelX = a.attrs.pixelY = a.attrs.pixelW = a.attrs.pixelZ = 0;
    return atomAppearance(a);
}

void Game::readPixels(const Value& obj, int16_t (&px)[4]) const {
    static constexpr Name kPixelVars[4] = {"pixel_x", "pixel_y", "pixel_w", "pixel_z"};
    for (int i = 0; i < 4; i++) {
        Value v = varOf(obj, kPixelVars[i]);
        px[i] = v.isNumber() ? int16_t(std::clamp(v.num(), -32768.0f, 32767.0f)) : int16_t(0);
    }
}

// The player's own appearance as it is now: the login body rebuilt from the live mob.
Bytes Game::ownMobBody(Session& s, uint32_t appid, const OvSink* sink, bool withPixel) {
    vm::Interp& in = *interp_;
    Atom* ma = in.atomOf(s.mob);
    std::string path = ma ? in.prog.types[ma->vmFlags]->path : worldMobPath();
    const dmb::Appearance* ap = appearanceForTruePath(path);
    if (!ap) {
        path = worldMobPath();
        ap = appearanceForTruePath(path);
    }
    ApprArgs mp;
    liveLook(s.mob, ap, mp);
    if (!varOf(s.mob, "name").isString()) mp.name = s.ckey;
    if (!withPixel) mp.attrs.pixelX = mp.attrs.pixelY = mp.attrs.pixelW = mp.attrs.pixelZ = 0;
    mp.appid = appid;
    mp.verbSection = verbsOf(s.mob).section;
    if (sink) emitWorn(s.mob, *sink, mp);
    return atomAppearance(mp);
}

// The 0x26 body of a turf kind: the world default (type < 0) or a typed turf as it looks now.
Bytes Game::turfFlyweight(uint32_t appid, int type, Atom* rep, const std::function<uint32_t(const Bytes&)>* sink) {
    vm::Interp& in = *interp_;
    if (type < 0) return floorAppearance(appid);
    const std::string& path = in.prog.types[size_t(type)]->path;
    const dmb::Appearance* a = appearanceForType(path);
    ApprArgs ta;
    ta.appid = appid;
    ta.marker = kMarkerTurf;
    ta.dir = 2;
    Value tv = rep ? Value::of(rep) : Value();
    if (tv.isHeap()) {
        liveLook(tv, a, ta);
    } else {
        ta.name = leafName(path);
        ta.flags = a ? a->flags : kFlagsTurf;
        ta.iconState = a ? a->iconState : std::string();
        ta.w = a ? a->maptextW : uint16_t(iconSize()), ta.h = a ? a->maptextH : uint16_t(iconSize());
        ta.iconRef = a ? a->iconRef : 0xffff;
        ta.layer = a ? a->layer : 2.0f;
        ta.iconResId = a ? wireIconResId(a) : 0;
        ta.attrs = attrsFor(a);
    }
    ta.verbSection = (tv.isHeap() ? verbsOf(tv) : verbsOfType(type)).section;
    ta.dirLive = true, ta.dirSet = false;
    if (sink && tv.isHeap()) emitWorn(tv, *sink, ta);
    return atomAppearance(ta);
}

// The id of a look of the player's own mob. The one of the login burst has an id that says nothing to other clients:
// every burst numbers its appearances from 0.
uint32_t Game::ownApprId(const Session& s, const Bytes& content) {
    return content == s.burstOwn.first ? s.burstOwn.second : appr_.alloc(content);
}

// The appearance id of the turf at (x, y, z) for this client, sending its definition if the client lacks it.
// What tells two turfs of one type apart as map cells: how they look, what they wear, and their facing.
uint64_t Game::turfKindSig(Atom* t) {
    if (t->writtenVars() == 0) return 0;
    const Value tv = Value::of(t);
    uint64_t h = fnv(atomSigRaw(tv, true, false), dirOf(tv));
    if (turfWears(t))
        for (unsigned char c : overlaySig(tv)) h = fnv(h, c);
    return h | 1;
}

uint32_t Game::turfCellAppid(Session& s, int x, int y, int z, std::map<std::pair<int, uint64_t>, uint32_t>& memo) {
    vm::Interp& in = *interp_;
    Atom* t = in.turfAt(x, y, z);
    const int type = t ? int(t->vmFlags) : -1;
    const auto key = std::make_pair(type, t && type >= 0 ? turfKindSig(t) : 0);
    auto it = memo.find(key);
    if (it != memo.end()) return it->second;
    std::vector<Bytes> kids;
    OvSink sink = sinkFor(s, kids);
    Bytes body = turfFlyweight(0, type, t, &sink);
    for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
    Bytes content(body.begin() + 4, body.end());
    uint32_t id = appr_.alloc(content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(id >> (8 * i));
    if (!appr_.wasSent(s.apprKey(), id)) sendFrame(s, ft::Appearance, body);
    appr_.markSent(s.apprKey(), id);
    memo[key] = id;
    return id;
}

// The streamed map window follows the eye: when what the client must draw leaves it, or the eye changes level,
// a window around the eye is sent.
void Game::slideWindow(Session& s, int eyeX, int eyeY, int mobZ) {
    vm::Interp& in = *interp_;
    int maxx = in.maxX(), maxy = in.maxY();
    if (maxx < 1 || maxy < 1 || !s.win.set) return;
    ViewExtent view = viewExtent(&s);
    bool zChanged = mobZ >= 1 && mobZ != s.win.z;
    int vx0 = std::max(eyeX - 1 - view.loX, 0), vy0 = std::max(eyeY - 1 - view.loY, 0);
    int vx1 = std::min(eyeX - 1 + view.hiX, maxx - 1), vy1 = std::min(eyeY - 1 + view.hiY, maxy - 1);
    int sx = std::max(std::min(windowSpan(view.width()), maxx), 1),
        sy = std::max(std::min(windowSpan(view.height()), maxy), 1);
    const bool resized = view.width() != s.win.viewW || view.height() != s.win.viewH;
    const bool gridChanged = sx != s.win.sx || sy != s.win.sy;
    if (!zChanged && !resized && !gridChanged && vx0 >= s.win.x0 && vy0 >= s.win.y0 && vx1 < s.win.x0 + s.win.sx &&
        vy1 < s.win.y0 + s.win.sy)
        return;
    auto origin = [](int eye1, int sp, int ws) {
        int o = (eye1 - 1) - (sp - 1) / 2;
        if (o > ws - sp) o = ws - sp;
        return std::max(o, 0);
    };
    int x0 = origin(eyeX, sx, maxx), y0 = origin(eyeY, sy, maxy);
    if (sx == maxx && sy == maxy) x0 = y0 = 0;
    if (!zChanged && !resized && !gridChanged && x0 == s.win.x0 && y0 == s.win.y0) return;
    int z = zChanged ? mobZ : s.win.z;
    std::map<std::pair<int, uint64_t>, uint32_t> memo;
    std::vector<uint32_t> cells;
    for (int y = y0; y < y0 + sy; y++)
        for (int x = x0; x < x0 + sx; x++)
            cells.push_back(x >= 0 && x < maxx && y >= 0 && y < maxy ? turfCellAppid(s, x + 1, y + 1, z, memo) : 0);
    const std::set<uint32_t> hadAreas(s.cellArea.begin(), s.cellArea.end());
    s.win = {true, x0, y0, sx, sy, z, view.width(), view.height()};
    s.winCells = cells;
    seedCells(s);
    // The client sizes the incoming grid from the bounds record.
    if (resized || gridChanged)
        sendFrame(s, ft::Bounds,
                  boundsBody(uint16_t(maxx), uint16_t(maxy), view.width(), view.height(), true, showsWholeMap(view)));
    sendFrame(s, ft::Grid61, mapGridBody61(cells, x0, y0, std::max(z - 1, 0)));
    const std::set<uint32_t> areas(s.cellArea.begin(), s.cellArea.end());
    std::erase_if(s.areas, [&](const auto& a) { return !areas.count(a.first) && !hadAreas.count(a.first); });
    std::vector<Bytes> looks;
    const AreaBinds binds = bindAreas(s, areas, looks);
    for (const Bytes& b : looks) sendFrame(s, ft::Appearance, b);
    sendFrame(s, ft::Grid20, areaGridBody20(s.cellArea, binds));
}

// ---- the layout ----

struct Game::Layout {
    struct TurfKind {
        int type = -1;  // -1 = the world default
        uint32_t appid = 0;
        Atom* rep = nullptr;
    };
    std::vector<TurfKind> turfKinds;
    uint32_t clientAppid = 0, playerAppid = 0, next = 0;
    struct Placed {
        uint32_t appid = 0;
        uint16_t netid = 0;
        uint32_t slot = 0;  // of an obj: its place among the placed objs
        int mobOrd = -1;
        int x = 0, y = 0, dir = 2;
        Bytes body;
        std::string path;
        Atom* obj = nullptr;
        bool isMob = false;
    };
    std::vector<Placed> objs, mobs;
    std::vector<uint32_t> cellAppid;  // per cell of the map window, row by row
    AreaBinds areas;                  // the areas of those cells
};

// Only the map window is described: a client is never told how the rest of the level looks, nor what stands there. The
// numbers count every placement.
Game::Layout Game::makeLayout(int x0, int y0, int sx, int sy, int z) {
    Layout l;
    vm::Interp& in = *interp_;
    uint32_t next = 0;
    auto mint = [&] { return next = appr_.nextBurst(next), next++; };
    std::map<std::pair<int, uint64_t>, int> kindOf;
    for (size_t i = 0; i < size_t(sx) * size_t(sy); i++) {
        Atom* t = in.turfAt(x0 + int(i % size_t(sx)) + 1, y0 + int(i / size_t(sx)) + 1, z);
        Layout::TurfKind k;
        if (t) k.type = int(t->vmFlags);
        auto [kit, fresh] =
            kindOf.try_emplace(std::make_pair(k.type, t && k.type >= 0 ? turfKindSig(t) : 0), int(l.turfKinds.size()));
        int found = kit->second;
        if (fresh) {
            k.appid = mint();
            k.rep = t;
            l.turfKinds.push_back(k);
        }
        l.cellAppid.push_back(l.turfKinds[size_t(found)].appid);
        const uint32_t area = t && t->loc ? t->loc->id() : 0;
        if (std::none_of(l.areas.begin(), l.areas.end(), [&](const auto& a) { return a.first == area; }))
            l.areas.push_back({area, mint()});
    }
    // Placed movables: one base appearance per type path, in placement order.
    const bool windowed = sx < in.maxX() || sy < in.maxY();
    if (placedTypes_.empty()) {
        std::unordered_map<std::string, size_t> first;
        for (const auto& t : dmb_->types) {
            const std::string path = dmb_->typePath(t);
            placedTypes_.push_back({path, movablePath(path), path == "/mob" || path.compare(0, 5, "/mob/") == 0,
                                    first.try_emplace(path, placedTypes_.size()).first->second});
        }
    }
    std::vector<std::optional<uint32_t>> base(dmb_->types.size());
    std::map<std::string, uint32_t> cow;
    int mobOrd = 0, ord = 0;
    uint32_t slot = 0;
    bool playerBase = false;
    for (const auto& pl : dmb_->map.placements) {
        if (pl.typeOrd < 0 || size_t(pl.typeOrd) >= dmb_->types.size()) continue;
        const PlacedType& type = placedTypes_[size_t(pl.typeOrd)];
        if (!type.movable) continue;
        const std::string& path = type.path;
        std::optional<uint32_t>& own = base[type.first];
        if (!own) {
            own = mint();
            playerBase = playerBase || path == worldMobPath();
        }
        Layout::Placed p;
        p.isMob = type.isMob;
        p.appid = *own;
        p.netid = uint16_t(++ord);
        p.slot = p.isMob ? 0 : slot++;
        p.mobOrd = p.isMob ? mobOrd++ : -1;
        p.x = pl.x, p.y = pl.y;
        if (windowed && (pl.z != z || pl.x <= x0 || pl.x > x0 + sx || pl.y <= y0 || pl.y > y0 + sy)) continue;
        p.path = path;
        p.obj = placedObjAt(pl.x, pl.y, pl.z, path);
        if (p.obj) {
            Value nv = varOf(Value::of(p.obj), "name");
            std::string nm = nv.isString() ? std::string(nv.str()->view()) : "";
            if (!nm.empty() && nm != typeDefaultName(int(p.obj->vmFlags))) {
                std::string ck = path + '\0' + nm;
                if (!cow.count(ck)) cow[ck] = mint();
                p.appid = cow[ck];
            }
        }
        (p.isMob ? l.mobs : l.objs).push_back(std::move(p));
    }
    std::sort(l.areas.begin(), l.areas.end());
    l.clientAppid = mint();
    if (!playerBase) mint();  // the player mob type's base, never sent
    l.playerAppid = mint();
    l.next = next;
    return l;
}

int Game::mobOrdFor(const Value& mob) {
    const void* k = mob.isHeap() ? mob.ptr() : nullptr;
    auto it = mobOrd_.find(k);
    if (it != mobOrd_.end()) return it->second;
    int o = nextMobOrd_++;
    mobOrd_[k] = o;
    return o;
}

uint16_t Game::netidFor(const Value& mob) {
    if (Atom* a = interp_->atomOf(mob); a && a->netSeq() != 0) return uint16_t(a->netSeq());
    const void* k = mob.isHeap() ? mob.ptr() : nullptr;
    auto it = netid_.find(k);
    if (it != netid_.end()) return it->second;
    uint16_t n = nextNetid_++;
    netid_[k] = n;
    return n;
}

// ---- the burst ----

std::vector<OutFrame> Game::buildBurstFor(Session& s) {
    std::vector<OutFrame> out;
    auto add = [&](uint16_t t, Bytes b) { out.push_back({t, std::move(b)}); };
    std::set<uint32_t> emitted;
    std::set<uint32_t> sentInBurst;
    auto emitAppr = [&](const Bytes& body) {
        if (body.size() < 4) return;
        uint32_t id = uint32_t(body[0]) | uint32_t(body[1]) << 8 | uint32_t(body[2]) << 16 | uint32_t(body[3]) << 24;
        if (!emitted.insert(id).second) return;
        appr_.raiseFloor(id);
        appr_.pin(id);
        appr_.markSent(s.apprKey(), id);
        wi26_[id] = body;
        for (Bytes& v : freshVerbs(s, body)) add(ft::VerbEntry, std::move(v));
        add(ft::Appearance, body);
    };

    vm::Interp& in = *interp_;
    const dmb::Dmb& d = *dmb_;
    int maxx = d.grid.maxX, maxy = d.grid.maxY;
    int bMaxX = maxx, bMaxY = maxy;
    if (maxx <= 0) maxx = 1;
    if (maxy <= 0) maxy = 1;

    Atom* mobAtom = in.atomOf(s.mob);
    int mobX = 0, mobY = 0, mobZ = 1;
    if (mobAtom) in.coordsOf(mobAtom, mobX, mobY, mobZ);
    s.ms.live = mobX >= 1 && mobY >= 1 && mobX <= 100000;
    if (mobX < 1 || mobY < 1 || mobX > 100000) {
        mobX = std::max((d.grid.maxX + 1) / 2, 1);
        mobY = std::max((d.grid.maxY + 1) / 2, 1);
        mobZ = 1;
    }
    ViewExtent view = viewExtent(&s);
    auto clampEye = [&](int v, int mx, int span) {
        if (mx <= 0) return v;
        if (span < mx) return v;
        return mx / 2 + 1;
    };
    int eyeX = clampEye(mobX, d.grid.maxX, view.width()), eyeY = clampEye(mobY, d.grid.maxY, view.height());
    s.ms.mobX = mobX, s.ms.mobY = mobY, s.ms.mobZ = mobZ, s.ms.eyeX = eyeX, s.ms.eyeY = eyeY;
    s.ms.eyeTX = mobX, s.ms.eyeTY = mobY;

    Stamp st = stampVersion(s.major, s.buildMinor);
    int tickLag = d.world.tickLag > 0 ? d.world.tickLag : kDefaultTickLag;
    Bytes metric;
    put32(metric, uint32_t(tickLag));
    put32(metric, uint32_t(tickLag));
    if (d.world.tickLag > 0 && d.world.tickLag != kDefaultTickLag) add(ft::Metric, metric);
    // The lengths the world runs at now: a world that sets world.tick_lag or client.fps in code is
    // not the one the .dmb header describes.
    {
        const int tickNow = tickLagMs(), frameNow = tickNow;  // the client's own fps follows in a diff
        metric.clear();
        put32(metric, uint32_t(tickNow));
        put32(metric, uint32_t(frameNow));
        s.sentMetric.tick = tickNow, s.sentMetric.frame = frameNow;
    }

    int resCount = int(d.resourceRefs.size());
    add(ft::ClientCommands, clientCommandsBody(st.major, st.build, resCount, d.formatFlags, d.movementDescriptor));
    if (d.world.hub.empty() && skinResId_ == 0xffffffffu)
        add(ft::SkinRes, Bytes{0xff, 0xff, 0xff, 0xff, 0, 0, 0});
    else
        add(ft::SkinRes, proto::encodeSkinRes({skinResId_, d.world.hub, 0}));
    {
        Bytes rl;
        for (const auto& r : d.resourceRefs) {
            put32(rl, r.resId);
            rl.push_back(r.kind);
        }
        size_t off = 0;
        do {  // an empty list is sent too
            add(ft::ResourceList, Bytes(rl.begin() + long(off), rl.begin() + long(std::min(rl.size(), off + 32000))));
        } while ((off += 32000) < rl.size());
    }
    if (const std::string& cmd = d.world.commandText; !cmd.empty()) {
        Bytes b;
        b.push_back(0);
        b.insert(b.end(), cmd.begin(), cmd.end());
        b.push_back(0);
        add(ft::CommandText, std::move(b));
    }
    add(ft::BlankCd, {});

    add(ft::Metric, metric);
    {
        Bytes b;
        put16(b, uint16_t(iconSize()));
        put16(b, uint16_t(iconSize()));
        put16(b, 0);
        add(ft::IconSize, std::move(b));
    }
    const bool whole = showsWholeMap(view);
    add(ft::Bounds, boundsBody(uint16_t(bMaxX), uint16_t(bMaxY), view.width(), view.height(), false, whole));
    add(ft::Blank8d, {});
    if (d.world.hub.empty() && skinDmf_.empty())
        add(ft::SkinText, Bytes{0, 0, 0, 0});
    else
        add(ft::SkinText, proto::encodeSkinText({skinDmf_, d.world.hub, true, 0, true}));
    uint32_t nonce = 0;  // another number for each login
    net::platform::randomBytes(reinterpret_cast<uint8_t*>(&nonce), sizeof nonce);
    add(ft::WorldInfo, worldInfoBody(worldName(), st.major, d.world.hub, nonce));

    int mobOrd = mobOrdFor(s.mob);
    uint16_t netid = netidFor(s.mob);
    int selfOrd71 = mobOrd;
    add(ft::Signal71, le32(uint32_t(selfOrd71)));

    // the map window
    const int sx = std::max(std::min(windowSpan(view.width()), maxx), 1),
              sy = std::max(std::min(windowSpan(view.height()), maxy), 1);
    auto origin = [](int eye1, int sp, int ws) {
        int o = (eye1 - 1) - (sp - 1) / 2;
        if (o > ws - sp) o = ws - sp;
        return std::max(o, 0);
    };
    const int x0 = origin(eyeX, sx, maxx), y0 = origin(eyeY, sy, maxy);
    const bool mapless = bMaxX == 0 && bMaxY == 0;
    Layout lay = makeLayout(x0, y0, mapless ? 0 : sx, mapless ? 0 : sy, mobZ);

    // Overlay children take their ids from the shared allocator, so one the world's other clients were sent
    // under an id is never given a second meaning in this stream. The allocator is lifted clear of this
    // burst's own ids before the first child is minted.
    std::vector<Value> others = otherPlayersInView(s, eyeX, eyeY, mobZ);
    std::vector<uint32_t> otherIds;
    uint32_t burstTop = appr_.nextBurst(lay.playerAppid + 1);  // the last id the burst numbers itself
    for (size_t i = 0; i < others.size(); i++) {
        otherIds.push_back(appr_.nextBurst(burstTop + 1));
        burstTop = appr_.nextBurst(otherIds.back() + 1);
    }
    bool floorLifted = false;
    auto burstSink = [&](std::vector<Bytes>& kids) -> OvSink {
        return [&](const Bytes& body) {
            if (!floorLifted) {
                floorLifted = true;
                appr_.raiseFloor(burstTop);
            }
            Bytes content(body.begin() + 4, body.end());
            uint32_t id = appr_.alloc(content);
            if (!appr_.wasSent(s.apprKey(), id) && !sentInBurst.count(id)) {
                Bytes named = body;
                for (int i = 0; i < 4; i++) named[size_t(i)] = uint8_t(id >> (8 * i));
                kids.push_back(std::move(named));
                sentInBurst.insert(id);
            }
            return id;
        };
    };

    // Login() has run: the body is sent wearing the look it gave it.
    ApprArgs mp;
    liveLook(s.mob, appearanceForTruePath(worldMobPath()), mp);
    if (!varOf(s.mob, "name").isString()) mp.name = s.ckey;
    mp.attrs.pixelX = mp.attrs.pixelY = mp.attrs.pixelW = mp.attrs.pixelZ = 0;
    mp.appid = lay.playerAppid;
    mp.dir = 0x02;
    mp.verbSection = verbsOf(s.mob).section;
    std::vector<Bytes> ownKids;
    {
        OvSink sink = burstSink(ownKids);
        emitWorn(s.mob, sink, mp);
    }
    Bytes mobFrame = atomAppearance(mp);
    for (const Bytes& k : ownKids) emitAppr(k);
    emitAppr(mobFrame);
    s.ms.wireAppid = lay.playerAppid;
    s.ms.mob26 = mobFrame;
    if (mobFrame.size() > 4) s.burstOwn = {Bytes(mobFrame.begin() + 4, mobFrame.end()), lay.playerAppid};
    s.ms.bound = lay.playerAppid;
    s.ms.lastDir = 2;
    s.ms.selfRef = mobOrd;
    s.ms.selfNetid = netid;

    {
        Bytes b;
        put32(b, uint32_t(mobOrd));
        put32(b, lay.playerAppid);
        b.push_back(0);
        add(ft::Ack09, std::move(b));
    }
    // A grant made in client/New is there from the start.
    const VerbSet& clientVerbs = s.client.isHeap() ? verbsOf(s.client) : verbSetOf({});
    s.clientVerbs = &clientVerbs;
    emitAppr(clientAppearance(clientVerbs, lay.clientAppid));
    {
        Bytes b(12, 0);
        for (int i = 0; i < 4; i++) b[size_t(i)] = uint8_t(lay.clientAppid >> (8 * i));
        add(ft::Bind38, std::move(b));
    }
    // A client.screen the world filled before the burst goes out here, children first; the objects' records ride the
    // 0x08 below.
    struct Made {
        Value obj;
        Session::CreatedId id;
    };
    std::vector<Made> made;
    if (int ox = 0, oy = 0, oz = 0; mobAtom && (in.coordsOf(mobAtom, ox, oy, oz), ox >= 1)) {
        std::set<const Atom*> placed;
        for (const auto& p : lay.objs)
            if (p.obj) placed.insert(p.obj);
        for (const Value& v : viewSet(s, eyeX, eyeY, mobZ, mobAtom)) {
            Atom* a = in.atomOf(v);
            if (in.atomKindOf(a) == 3 && !placed.count(a)) made.push_back({v, {}});
        }
        std::stable_sort(made.begin(), made.end(), [&](const Made& x, const Made& y) {
            return in.atomOf(x.obj)->netSeq() < in.atomOf(y.obj)->netSeq();
        });
        for (Made& m : made) { m.id = objIdFor(in.atomOf(m.obj)); }
    }
    std::vector<InViewObj> hudRecs;
    if (s.client.isHeap()) {
        Value sv = varOf(s.client, "screen");
        const std::vector<Value> cur = screenThings(sv);
        std::vector<Bytes> kidFrames, bodyFrames;
        std::vector<proto::HudSlot> slots;
        for (const Value& obj : cur) {
            if (!floorLifted) {
                floorLifted = true;
                appr_.raiseFloor(burstTop + 1);
            }
            screenGain(s, obj);
            std::vector<Bytes> kids;
            OvSink sink = burstSink(kids);
            Bytes body = screenFlyweight(obj, &sink);
            Bytes content(body.begin() + 4, body.end());
            uint32_t appid = appr_.alloc(content);
            for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
            for (Bytes& k : kids) kidFrames.push_back(std::move(k));
            if (!emitted.count(appid) && !appr_.wasSent(s.apprKey(), appid)) bodyFrames.push_back(body);
            Session::ScreenEnt e;
            e.key = obj.ptr(), e.tag = obj.ptr()->idKind;
            e.slot = in.atomOf(obj)->id() + objSlotShift_;
            e.ver = netidFor(obj);
            e.appid = appid;
            s.screen.push_back(e);
            slots.push_back({proto::kHudAdd, 0x02, e.slot, e.ver, appid, 0});
            InViewObj r;
            r.slot = e.slot, r.ref = e.ver, r.appid = appid, r.dir = dirOf(obj), r.offView = true;
            int16_t px[4];
            readPixels(obj, px);
            r.pixelX = px[0], r.pixelY = px[1], r.pixelW = px[2], r.pixelZ = px[3];
            hudRecs.push_back(r);
        }
        for (const Bytes& k : kidFrames) emitAppr(k);
        for (const Bytes& b : bodyFrames) emitAppr(b);
        if (!slots.empty()) add(0x0076, proto::encodeWorld(proto::HudList{slots}));
    }
    if (bMaxX > 0 || bMaxY > 0)
        add(ft::Bounds, boundsBody(uint16_t(bMaxX), uint16_t(bMaxY), view.width(), view.height(), true, whole));

    for (const auto& k : lay.turfKinds) {
        std::vector<Bytes> kids;
        OvSink sink = burstSink(kids);
        const Bytes body = turfFlyweight(k.appid, k.type, k.rep, &sink);
        for (const Bytes& kid : kids) emitAppr(kid);
        emitAppr(body);
    }
    if (mapless) {
        // A mapless world: the empty-map viewport and a zero activation.
        static const uint8_t ev[] = {0x03, 0x02, 0x00, 0x80, 0x00, 0x80, 0,    0, 0, 0, 0,
                                     0x01, 0,    0,    0,    0,    0,    0x02, 0, 0, 0};
        add(0x0021, Bytes(ev, ev + sizeof ev));
        add(ft::WorldState, Bytes(12, 0));
        add(ft::StatBind, mobBindingBody(1, 1, lay.playerAppid, mobOrd, netid, 1, 1, 1, 0));
        return out;
    }
    s.win = {true, x0, y0, sx, sy, mobZ, view.width(), view.height()};
    s.winCells = lay.cellAppid;
    seedCells(s);
    add(ft::Grid61, mapGridBody61(lay.cellAppid, x0, y0, std::max(mobZ - 1, 0)));
    s.areas.clear();
    for (const auto& [index, appid] : lay.areas) {
        Atom* area = areaByIndex(index);
        std::vector<Bytes> kids;
        OvSink sink = burstSink(kids);
        const Bytes body = areaAppearance(appid, &sink, area);
        for (const Bytes& k : kids) emitAppr(k);
        emitAppr(body);
        s.areas[index] = areaSig(area);
    }
    add(ft::Grid20, areaGridBody20(s.cellArea, lay.areas));

    // placed objs first (their 0x26, then the 0x08 in-view list), then placed mobs
    std::vector<InViewObj> recs;
    // Sends an atom's look under the id its content has, and gives that id.
    auto emitOwn = [&](Bytes body) {
        if (!floorLifted) {
            floorLifted = true;
            appr_.raiseFloor(burstTop);
        }
        const uint32_t id = appr_.alloc(Bytes(body.begin() + 4, body.end()));
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(id >> (8 * i));
        emitAppr(body);
        return id;
    };
    // A placed atom's appearance, its overlay children first. The atoms of a type share an id while they look alike; one
    // that has changed since the world began has its own. Gives the id.
    auto emitPlaced = [&](const Layout::Placed& p) {
        std::vector<Bytes> kids;
        OvSink sink = burstSink(kids);
        Bytes body = movableFlyweight(p.appid, p.path, p.isMob, p.obj ? Value::of(p.obj) : Value(), &sink);
        for (const Bytes& k : kids) emitAppr(k);
        if (emitted.count(p.appid) && wi26_[p.appid] != body) return emitOwn(std::move(body));
        emitAppr(body);
        return p.appid;
    };
    // Only what the client can see is streamed: a placed atom outside the map window, on another level, gone, or
    // carried inside something names a tile or a place the client was never sent. A window that covers the whole map
    // streams all.
    const bool windowed = sx < maxx || sy < maxy;
    auto liveSpot = [&](const Layout::Placed& p, int& lx, int& ly) {
        lx = p.x, ly = p.y;
        if (!windowed) return true;
        if (!p.obj || p.obj->deleted()) return false;
        int lz = 1;
        in.coordsOf(p.obj, lx, ly, lz);
        return lx >= 1 && lz == mobZ;  // x is 0 inside a container
    };
    for (const auto& p : lay.objs) {
        int lx, ly;
        if (!liveSpot(p, lx, ly)) continue;
        if (windowed && (lx < x0 + 1 || lx > x0 + sx || ly < y0 + 1 || ly > y0 + sy)) continue;
        InViewObj r;
        r.slot = p.slot, r.ref = p.netid, r.x = lx, r.y = ly, r.z = 1, r.appid = emitPlaced(p);
        if (p.obj) {
            int16_t px[4];
            readPixels(Value::of(p.obj), px);
            r.pixelX = px[0], r.pixelY = px[1], r.pixelW = px[2], r.pixelZ = px[3];
            r.dir = dirOf(Value::of(p.obj));
        }
        recs.push_back(r);
        if (p.obj) {
            ViewEnt e{Value::of(p.obj), r.slot, p.netid, lx, ly, 1, r.dir, false, r.appid};
            remember(e);
            s.view.push_back(std::move(e));
        }
    }
    for (Made& m : made) {
        Atom* a = in.atomOf(m.obj);
        int lx = 0, ly = 0, lz = 0;
        in.coordsOf(a, lx, ly, lz);
        std::vector<Bytes> kids;
        OvSink sink = burstSink(kids);
        Bytes body = movableFlyweight(0, in.prog.types[a->vmFlags]->path, false, m.obj, &sink);
        for (const Bytes& k : kids) emitAppr(k);
        m.id.appid = emitOwn(std::move(body));
        InViewObj r;
        r.slot = m.id.slot, r.ref = m.id.ref, r.x = lx, r.y = ly, r.z = lz, r.appid = m.id.appid;
        r.dir = dirOf(m.obj);
        int16_t px[4];
        readPixels(m.obj, px);
        r.pixelX = px[0], r.pixelY = px[1], r.pixelW = px[2], r.pixelZ = px[3];
        recs.push_back(r);
        ViewEnt e{m.obj, r.slot, r.ref, lx, ly, lz, r.dir, false, r.appid};
        remember(e);
        s.view.push_back(std::move(e));
    }
    for (const InViewObj& r : hudRecs) recs.push_back(r);
    if (recs.empty()) {
        add(ft::InView, Bytes{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    } else {
        for (auto& c : inView08Chunks(recs)) add(ft::InView, std::move(c));
    }
    std::vector<ActAtom> acts;
    for (const auto& p : lay.mobs) {
        int lx, ly;
        if (!liveSpot(p, lx, ly)) continue;
        if (windowed && (lx < std::max(x0 + 1, eyeX - view.loX - 2) || lx > std::min(x0 + sx, eyeX + view.hiX + 2) ||
                         ly < std::max(y0 + 1, eyeY - view.loY - 2) || ly > std::min(y0 + sy, eyeY + view.hiY + 2)))
            continue;
        ActAtom a;
        a.appid = emitPlaced(p), a.netid = p.netid, a.x = lx, a.y = ly, a.z = 1, a.dir = 2;
        a.id = uint32_t(p.mobOrd);
        if (p.obj) {
            int16_t px[4];
            readPixels(Value::of(p.obj), px);
            a.pixelX = px[0], a.pixelY = px[1], a.pixelW = px[2], a.pixelZ = px[3];
            a.dir = dirOf(Value::of(p.obj));
        }
        acts.push_back(a);
        if (p.obj) {
            ViewEnt e{Value::of(p.obj), a.id, p.netid, lx, ly, 1, uint8_t(a.dir), true, a.appid};
            remember(e);
            s.view.push_back(std::move(e));
        }
    }
    // The other players in view, streamed like a placed mob: appearance, then the binding that names it, then
    // a place in the activation. Their appearance ids sit past the player's own.
    {
        std::vector<Bytes> binds;
        uint32_t idx = 0;
        for (const Value& o : others) {
            Atom* oa = in.atomOf(o);
            uint32_t ap = otherIds[size_t(idx)];
            idx++;
            std::vector<Bytes> kids;
            OvSink sink = burstSink(kids);
            Bytes ob = movableFlyweight(ap, in.prog.types[oa->vmFlags]->path, true, o, &sink);
            for (const Bytes& k : kids) emitAppr(k);
            emitAppr(ob);
            int ox = 0, oy = 0, oz = 0;
            in.coordsOf(oa, ox, oy, oz);
            uint32_t oref = uint32_t(mobOrdFor(o));
            uint16_t onetid = netidFor(o);
            ActAtom a;
            a.appid = ap, a.netid = onetid, a.x = ox, a.y = oy, a.z = oz, a.dir = dirOf(o), a.id = oref;
            acts.push_back(a);
            Bytes bind(9, 0);
            bind[0] = uint8_t(oref);
            for (int i = 0; i < 4; i++) bind[size_t(4 + i)] = uint8_t(ap >> (8 * i));
            binds.push_back(std::move(bind));
            ViewEnt e;
            e.obj = o;
            e.slot = oref;
            e.ref = onetid;
            e.x = ox, e.y = oy, e.z = oz;
            e.dir = uint8_t(a.dir);
            e.isMob = true;
            e.appid = ap;
            remember(e);
            s.view.push_back(std::move(e));
        }
        for (auto& b : binds) add(ft::Ack09, std::move(b));
    }
    ActAtom self;
    self.appid = lay.playerAppid;
    self.netid = netid;
    self.x = mobX, self.y = mobY, self.z = mobZ;
    self.dir = 2;
    self.id = uint32_t(mobOrd);
    acts.push_back(self);
    ActEnv env;
    env.iconSize = iconSize();
    env.maxX = maxx, env.maxY = maxy;
    int vw = view.width(), vh = view.height();
    env.scrollX = vw > 0 && maxx > vw;
    env.scrollY = vh > 0 && maxy > vh;
    auto num8 = [&](Name n, uint8_t def) {
        Value v = varOf(s.mob, n);
        if (!v.isNumber()) return def;
        return uint8_t(std::clamp(int(v.num()), 0, 255));
    };
    {
        Value v = varOf(s.mob, "appearance_flags");
        if (v.isNumber()) env.apprFlags = uint32_t(std::max(int(v.num()), 0));
        v = varOf(s.mob, "sight");
        if (v.isNumber()) env.sight = uint32_t(std::max(int(v.num()), 0));
        v = varOf(s.mob, "glide_size");
        if (v.isNumber()) env.glideSize = v.num();
    }
    env.seeInDark = num8("see_in_dark", 2);
    env.seeInvisible = num8("see_invisible", 0);
    add(ft::WorldState, activationBody(env, eyeX, eyeY, acts));

    uint32_t underAppid = 0;
    if (mobX > x0 && mobX <= x0 + sx && mobY > y0 && mobY <= y0 + sy)
        underAppid = lay.cellAppid[size_t(mobY - 1 - y0) * size_t(sx) + size_t(mobX - 1 - x0)];
    add(ft::StatBind, mobBindingBody(maxx, maxy, lay.playerAppid, mobOrd, netid, mobX, mobY, mobZ, underAppid));
    s.sentVision.sightKnown = s.sentVision.visionKnown = true, s.sentVision.sight = env.sight,
    s.sentVision.seeInDark = env.seeInDark, s.sentVision.seeInvisible = env.seeInvisible;
    s.ownSeeded = true;
    s.lastOwnIcon = ownIconKey(s.mob);
    s.lastOwnOvSig = poseNow(s.mob).ov;
    s.lastOwnPose = 0;
    s.lastOwnSig = atomSig(s.mob, false), s.lastOwnDir = s.mob.isHeap() ? dirSig(s.mob.datum()) : 0;
    readPixels(s.mob, s.lastOwnPx);
    if (lay.next > 0) appr_.raiseFloor(lay.next - 1);
    return out;
}

}  // namespace within::game
