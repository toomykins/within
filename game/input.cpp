// What the client sends that is not a step: mouse events, Topic links and verb invocations. Each is resolved
// against what this session can see, and nothing in it is taken on the client's word.
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "clienttext.h"
#include "game.h"

namespace within::game {

namespace {

constexpr uint8_t kRefObj = 0x01, kRefMob = 0x02, kRefTurf = 0x03, kRefArea = 0x04, kRefTurfId = 0x07,
                  kRefNumber = 0x0a, kRefOther = 0x21;
constexpr uint16_t kTypeResolveReplyOut = 0x0039, kTypeVerbExpansionOut = 0x003f;
constexpr uint16_t kEventDrop = 0x0092, kEventDrag = 0x0093, kEventWheel = 0x010a;
constexpr uint8_t kSubClick = 0x03, kSubDblClick = 0x04, kSubMouseUp = 0x05, kSubMouseDown = 0x06;

// The verb `set src` vocabulary the wire carries (the descriptor's src byte) and the range sentinel.
constexpr uint8_t kSrcDefault = 0x00, kSrcInView = 0x01, kSrcInOView = 0x02, kSrcUsrContents = 0x08, kSrcInWorld = 0x10,
                  kSrcUsrOnly = 0x20;
constexpr uint8_t kSrcKnown = kSrcInView | kSrcInOView | kSrcUsrContents | kSrcInWorld | kSrcUsrOnly;
constexpr uint8_t kSrcUsrLoc = 0x03, kHeadLocEqual = 0xff, kHeadLocIn = 0x7f;
constexpr uint8_t kHeadClientView = 0x7d;

std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+')
            o.push_back(' ');
        else if (s[i] == '%' && i + 2 < s.size() + 0 && std::isxdigit(uint8_t(s[i + 1])) &&
                 std::isxdigit(uint8_t(s[i + 2]))) {
            o.push_back(char(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
            i += 2;
        } else {
            o.push_back(s[i]);
        }
    }
    return o;
}

}  // namespace

bool Game::isTypePath(const Value& v, const char* root) const {
    Atom* a = interp_->atomOf(v);
    if (!a) return false;
    const std::string& p = interp_->prog.types[a->vmFlags]->path;
    size_t n = std::strlen(root);
    return p == root || (p.size() > n && p.compare(0, n, root) == 0 && p[n] == '/');
}

bool Game::inContentsOf(const Value& usr, const Value& target) const {
    Atom* o = interp_->atomOf(target);
    Atom* u = interp_->atomOf(usr);
    for (int hops = 0; o && hops < 16; hops++) {
        Atom* l = o->loc;
        if (!l) return false;
        if (l == u) return true;
        o = l;
    }
    return false;
}

// `set src` re-judged against usr's real position: the client filters its menu, the server filters because a
// frame that never went through a menu exists.
bool Game::verbSrcAdmits(const Session& s, uint8_t head, uint8_t src, const Value& usr, const Value& target) {
    Atom* ua = interp_->atomOf(usr);
    Atom* ta = interp_->atomOf(target);
    if (!ua || !ta) return false;
    // 0x03 is a location clause, not a combination of view and oview.
    // Compare identities before looking up coordinates: a pilot inside a
    // vehicle has no turf coordinates and only that vehicle is usr.loc.
    if (src == kSrcUsrLoc) {
        if (!ua->loc) return false;
        if (head == kHeadLocEqual) return ta == ua->loc;
        if (head == kHeadLocIn) return ta->loc == ua->loc;
        return false;
    }
    bool isSelf = ua == ta;
    int ux = 0, uy = 0, uz = 0, tx = 0, ty = 0, tz = 0;
    interp_->coordsOf(ua, ux, uy, uz);
    interp_->coordsOf(ta, tx, ty, tz);
    auto sameLevel = [&] { return uz == tz || tz == 0; };
    // A numeric range is a square around usr; the bare `view` is the client's own, per axis.
    ViewExtent range;
    if (head == kHeadClientView) {
        range = viewExtent(&s);
        range.loX = std::max(range.loX, 1), range.hiX = std::max(range.hiX, 1);
        range.loY = std::max(range.loY, 1), range.hiY = std::max(range.hiY, 1);
    } else {
        range.loX = range.hiX = range.loY = range.hiY = int(head);
    }
    auto onTile = [&] { return sameLevel() && ux == tx && uy == ty; };
    auto inRange = [&] { return sameLevel() && range.contains(tx - ux, ty - uy); };
    if (src == kSrcDefault) {
        if (isTypePath(target, "/mob")) return isSelf;
        if (isTypePath(target, "/obj")) return inContentsOf(usr, target);
        if (isTypePath(target, "/turf")) return onTile();
        if (isTypePath(target, "/area")) return ta == (ua->loc ? ua->loc->loc : nullptr);
        return false;
    }
    if (src & ~kSrcKnown) return false;
    if (src & kSrcInWorld) return true;
    if (src & (kSrcInView | kSrcInOView)) {
        // view() has what usr holds, and oview() leaves that out with usr.
        if ((src & kSrcInOView) && isSelf) return false;
        return inRange() || (!(src & kSrcInOView) && ta->loc == ua);
    }
    if (src & kSrcUsrOnly) return isSelf;
    if (src & kSrcUsrContents) return inContentsOf(usr, target);
    return false;
}

// The atom a (kind, ref) pair names, among those this session can see.
Value Game::resolveVerbSrc(Session& s, uint8_t kind, uint32_t ref) {
    if (kind == proto::kVerbSrcClient) return s.client;
    if (kind == kRefObj) {
        for (const ViewEnt& e : s.view)
            if (!e.isMob && e.slot == ref) return e.obj;
        // contentsDrive binds carried objects even when they have no map entry.
        // Match the session's binding against live contents: inv retains raw
        // identities for a few ticks after an item leaves the inventory.
        for (const auto& e : s.inv) {
            if (e.slot != ref || e.gone) continue;
            Atom* mob = interp_->atomOf(s.mob);
            if (List* held = mob ? interp_->contentsOf(mob, false) : nullptr)
                for (const Value& v : *held)
                    if (v.isHeap() && v.ptr() == e.key && v.ptr()->idKind == e.tag) {
                        Atom* item = interp_->atomOf(v);
                        if (item && !item->deleted() && item->loc == mob) return v;
                    }
        }
    } else if (kind == kRefMob) {
        if (ref == uint32_t(s.ms.selfRef)) return s.mob;
        for (const ViewEnt& e : s.view)
            if (e.isMob && e.slot == ref) return e.obj;
    } else if (kind == kRefTurf) {
        Atom* mob = interp_->atomOf(s.mob);
        int x = 0, y = 0, z = 0;
        if (mob) interp_->coordsOf(mob, x, y, z);
        Atom* t = interp_->turfAt(int(ref & 0xffff) + 1, int(ref >> 16) + 1, z);
        if (t) return Value::of(t);
    } else if (kind == kRefArea) {
        // An area is named by its place in the registry: only one the client was told of.
        HeapObject* o = s.areas.count(ref) ? heap_.byId(Tag::Area, ref) : nullptr;
        if (o) return Value::of(o);
    }
    return Value();
}

// A verb argument as the wire carries it: a number, a string, or [tag 0][kind][value] naming an atom (a movable by its
// view slot, a turf by its cell or id), a string by its id, or a number. What a ListResolve answered that the view
// cannot name again is held in Session::listResolved.
Value Game::verbArgValue(Session& s, const proto::VerbArg& a) {
    if (a.tag == 0x01) return Value::number(a.num);
    if (a.tag == 0x02) return interp_->str(dmUnescapeClientText(a.str));
    if (a.tag != 0x00) return interp_->str(a.str);
    auto it = s.listResolved.find(uint64_t(a.kind) << 32 | a.ref);
    if (it != s.listResolved.end()) return it->second;
    switch (a.kind) {
        case kRefObj: return objBySlot(s, a.ref);
        case kRefArea: {
            HeapObject* o = heap_.byId(Tag::Area, a.ref);
            return o ? Value::of(o) : Value();
        }
        case kRefMob:
        case kRefTurf: return resolveVerbSrc(s, a.kind, a.ref);
        case kRefTurfId: return mouseAtom(s, proto::MouseRef{a.kind, a.ref, 0, 0});
        case kRefFile: return givenValue(s, a.ref);
        case kRefNumber: return Value::number(std::bit_cast<float>(a.ref));
        default: return Value();
    }
}

namespace {

// A name as a verb argument is matched: case-folded, a space and a `-` alike.
std::string argKey(std::string_view t, bool caseSensitive) {
    std::string o(t);
    for (char& c : o) {
        if (c == ' ') c = '-';
        if (!caseSensitive) c = char(std::tolower(uint8_t(c)));
    }
    return o;
}

}  // namespace

// c2s 0x0039: which member of a verb argument's run-time list (`in view(src)`, `in L`, `in src.list`) a name means.
// [filter u8][0][type mask u32][src kind][src ref u32][argc][the arguments before this one][text\0]. The filter byte
// numbers the list expression, which is run with src = the verb's src. The text is a right-click pick,
// `<name, spaces as '-'>.0x<\ref hex>`, or a name as typed. Answered on s2c 0x0039 [kind][value][u32]: the kind and
// value the verb's own argument then carries, or kind 0 / 0xffff for no member (the last u32 then holds the pick's
// \ref).
// With `choices` it is the c2s 0x003f of the same layout, which a client sends to show that list: answered on s2c 0x003f
// with the members' names.
void Game::onListResolve(Session& s, const Bytes& b, bool choices) {
    auto reply = [&](uint8_t kind, uint32_t value, uint32_t tail) {
        if (choices) return sendUi(s, kTypeVerbExpansionOut, proto::encodeVerbExpansionReply({}));
        Bytes out{kind};
        put32(out, value);
        put32(out, tail);
        sendUi(s, kTypeResolveReplyOut, out);
    };
    if (b.size() < 13 || !s.mob.isHeap()) return reply(0, 0xffff, 0);
    uint32_t mask = proto::le32(&b[2]) & ~0x1080u;  // the null and anything bits do not narrow the list
    uint8_t srcKind = b[6];
    uint32_t srcRef = proto::le32(&b[7]);
    size_t argc = b[11], p = 12;
    std::vector<Value> args;
    for (size_t i = 0; i < argc && p < b.size(); i++) {
        proto::VerbArg a;
        a.tag = b[p++];
        if (a.tag == 0x02) {
            while (p < b.size() && b[p] != 0) a.str.push_back(char(b[p++]));
            p++;
        } else if (a.tag == 0x01 && p + 4 <= b.size()) {
            a.num = std::bit_cast<float>(proto::le32(&b[p]));
            p += 4;
        } else if (a.tag == 0x00 && p + 5 <= b.size()) {
            a.kind = b[p];
            a.ref = proto::le32(&b[p + 1]);
            p += 5;
        }
        args.push_back(verbArgValue(s, a));
    }
    std::string text;
    while (p < b.size() && b[p] != 0) text.push_back(char(b[p++]));

    vm::ProcInfo* expr = interp_->prog.argExprProc(b[0]);
    Value src = resolveVerbSrc(s, srcKind, srcRef);
    if (!expr || !src.isHeap()) return reply(0, 0xffff, 0);
    Value lst = interp_->callFromNative(expr, src, std::move(args), s.mob);
    if (!lst.isList()) return reply(0, 0xffff, 0);

    // The text: a pick names a \ref, a typed word a name.
    uint32_t pickRef = 0;
    std::string pickName;
    bool isPick = false;
    if (size_t at = text.rfind(".0x"); at != std::string::npos && at + 3 < text.size() &&
                                       text.find_first_not_of("0123456789abcdefABCDEF", at + 3) == std::string::npos) {
        isPick = true;
        pickRef = uint32_t(std::strtoul(text.c_str() + at + 3, nullptr, 16));
        pickName = text.substr(0, at);
    }
    bool escaped = false;
    std::string word;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            char c = text[++i];
            word.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c);
            escaped = true;
        } else {
            word.push_back(text[i]);
        }
    }
    const std::string wantKey = argKey(word, escaped);

    struct Cand {
        Value v;
        uint8_t kind = 0;
        uint32_t value = 0, ref = 0, refId = 0;  // refId: the \ref, where the view slot differs
        std::string name;
    };
    vm::Interp& in = *interp_;
    int64_t mx = in.maxX(), my = in.maxY();
    std::vector<Cand> cands;
    for (const Value& v : *lst.list()) {
        Cand c;
        c.v = v;
        if (Atom* a = in.atomOf(v)) {
            int ak = in.atomKindOf(a);
            uint32_t bit = ak == 1 ? 0x20u : ak == 2 ? 0x100u : ak == 3 ? 0x2u : 0x1u;
            if (mask && !(mask & bit)) continue;
            Value nm = varOfText(v, "name");
            if (nm.isString()) c.name = std::string(nm.str()->view());
            if (ak == 1) {
                int x = 0, y = 0, z = 0;
                in.coordsOf(a, x, y, z);
                c.kind = kRefTurfId;
                c.value = uint32_t((x - 1) + int64_t(y - 1) * mx + int64_t(z - 1) * mx * my);
                c.ref = 0x01000000u | c.value;
            } else if (ak == 2) {
                c.kind = kRefArea, c.value = v.ptr()->id(), c.ref = 0x05000000u | c.value;
            } else {
                bool mob = ak == 4;
                c.kind = mob ? kRefMob : kRefObj;
                c.value = v.ptr()->id();
                if (mob && v.identical(s.mob))
                    c.value = uint32_t(s.ms.selfRef);
                else {
                    bool seen = false;
                    for (const ViewEnt& e : s.view)
                        if (e.obj.identical(v)) c.value = e.slot, seen = true;
                    // What the player carries or the HUD shows is named by its screen slot, which is the id the
                    // client holds for it and sends back in a pick.
                    if (!seen && !mob)
                        for (const Session::ScreenEnt& e : s.screen)
                            if (e.key == v.ptr()) c.value = e.slot;
                }
                c.ref = (mob ? 0x03000000u : 0x02000000u) | c.value;
                c.refId = (mob ? 0x03000000u : 0x02000000u) | v.ptr()->id();
            }
        } else if (v.isString()) {
            if (mask && !(mask & (0x4u | 0x800u | 0x40u))) continue;
            c.name = std::string(v.str()->view());
            c.kind = 0x06, c.value = v.ptr()->id();
        } else if (v.isNumber()) {
            if (mask && !(mask & 0x8u)) continue;
            char nb[48];
            std::snprintf(nb, sizeof nb, "%.6g", double(v.num()));
            c.name = nb;
            c.kind = kRefNumber, c.value = std::bit_cast<uint32_t>(v.num());
        } else if (!v.isNull() && !mask) {  // a datum, a type, a list
            c.name = in.toText(v);
            c.kind = kRefOther,
            c.value = uint32_t(s.listResolved.size() << 16 | cands.size());  // only listResolved reads it
        } else {
            continue;
        }
        cands.push_back(std::move(c));
    }

    if (choices) {
        std::vector<std::string> names;
        for (const Cand& c : cands)
            if (std::string n = choiceText(c.name);
                !n.empty() && std::find(names.begin(), names.end(), n) == names.end())
                names.push_back(std::move(n));
        return sendUi(s, kTypeVerbExpansionOut, proto::encodeVerbExpansionReply({names}));
    }

    const Cand* hit = nullptr;
    if (isPick) {
        for (const Cand& c : cands)
            if ((c.ref == pickRef || (c.refId && c.refId == pickRef)) &&
                argKey(c.name, true) == argKey(pickName, true) && !hit)
                hit = &c;
    } else if (!word.empty()) {
        // The whole name first, then its last words after a space; the first in list order wins.
        for (const Cand& c : cands)
            if (!hit && argKey(c.name, escaped) == wantKey) hit = &c;
        for (const Cand& c : cands)
            for (size_t sp = c.name.find(' '); !hit && sp != std::string::npos; sp = c.name.find(' ', sp + 1))
                if (argKey(std::string_view(c.name).substr(sp + 1), escaped) == wantKey) hit = &c;
    }
    if (!hit) return reply(0, 0xffff, isPick ? pickRef : 0);
    if (s.listResolved.size() > 256) s.listResolved.clear();
    s.listResolved[uint64_t(hit->kind) << 32 | hit->value] = hit->v;
    reply(hit->kind, hit->value, 0);
}

void Game::handleVerb(Session& s, const proto::VerbInvoke& v) {
    const VerbDef* def = verbByWire(v.verbId);
    const dmb::VerbInfo* vi = def ? &def->info : nullptr;
    auto refuse = [&](const char* why) {
        log("session " + s.ckey + " verb " + (vi ? vi->name : "#" + std::to_string(v.verbId)) + " refused: " + why);
    };
    if (!vi || !s.mob.isHeap()) return refuse("not a verb of this world, or no mob");
    Value target = resolveVerbSrc(s, v.srcKind, v.srcRef);
    if (!target.isHeap()) return refuse("its source is not an atom the client can see");
    if (interp_->typeOf(target) < 0) return refuse("its source has no type");
    // Its source must carry it now, whatever the client was last told.
    const std::vector<uint16_t>& carried = verbsOf(target).ids;
    if (std::find(carried.begin(), carried.end(), v.verbId) == carried.end())
        return refuse("its source does not carry it");
    if (v.srcKind != proto::kVerbSrcClient && !verbSrcAdmits(s, vi->head, vi->src, s.mob, target))
        return refuse("`set src` does not admit its source");
    vm::ProcInfo* p = interp_->prog.procAt(def->proc);
    std::vector<Value> args;
    for (const auto& a : v.args) {
        if (a.tag == 0 && a.kind == kRefFile && a.ref == kNoFile) return refuse("its file was refused");
        args.push_back(verbArgValue(s, a));
        if (a.tag == 0 && a.kind == kRefObj && args.back().isHeap()) {
            Value inv = varOf(args.back(), "invisibility"), see = varOf(s.mob, "see_invisible");
            if (inv.isNumber() && inv.num() > (see.isNumber() ? see.num() : 0))
                return refuse("an argument is an obj the mob cannot see");
        }
    }
    if (const char* why = verbArgsRefused(s, *vi, args)) return refuse(why);
    log("session " + s.ckey + " verb " + vi->name);
    interp_->callFromNative(p, target, std::move(args), s.mob);
}

// The clickable atom on a turf: the topmost mouse-opaque movable by layer, else the turf.
Value Game::clickableOn(Atom* turf) {
    Value best;
    float bestLayer = -1e9f;
    if (turf->contents.isList()) {
        for (const Value& v : *turf->contents.list()) {
            Atom* a = interp_->atomOf(v);
            if (!a || a->loc != turf || a->deleted()) continue;
            int k = interp_->atomKindOf(a);
            if (k != 3 && k != 4) continue;
            if (Value mo = varOf(v, "mouse_opacity"); mo.isNumber() && mo.num() == 0) continue;
            if (Value inv = varOf(v, "invisibility"); inv.isNumber() && inv.num() > 0) continue;
            float layer = k == 4 ? 4.0f : 3.0f;
            if (Value lv = varOf(v, "layer"); lv.isNumber()) layer = lv.num();
            if (layer >= bestLayer) best = v, bestLayer = layer;
        }
    }
    return best.isHeap() ? best : Value::of(turf);
}

void Game::handleClick(Session& s, const proto::Click& c) {
    const char* kind = c.sub == kSubClick       ? "Click"
                       : c.sub == kSubDblClick  ? "DblClick"
                       : c.sub == kSubMouseUp   ? "MouseUp"
                       : c.sub == kSubMouseDown ? "MouseDown"
                                                : nullptr;
    if (!kind || !s.mob.isHeap()) return;
    vm::Interp& in = *interp_;
    if (c.tab) {
        // A row names its atom whatever its mouse_opacity
        if (Value row = mouseAtom(s, c.over, true); row.isHeap())
            runMouseProc(s, kind, {row, in.str(*c.tab), in.str(c.control), in.str(c.params)});
        return;
    }
    // The wire's tile numbers are zero-based.
    int lx = c.loc.x + 1, ly = c.loc.y + 1;
    if (c.loc.kind == 0) lx = c.over.x + 1, ly = c.over.y + 1;
    // An eye in nullspace has no turf; its HUD still takes clicks.
    Atom* turf = in.turfAt(lx, ly, viewZ(s));
    Value location = turf ? Value::of(turf) : Value(), object;
    // A named object or mob in view is the target; failing that, whatever the turf shows on top.
    if (turf && c.over.kind == kRefTurf && c.over.x + 1 == lx && c.over.y + 1 == ly)
        object = location;
    else if (c.over.kind == kRefTurfId)
        object = mouseAtom(s, c.over);
    else if (c.over.kind == kRefObj || c.over.kind == kRefMob) {
        if (c.over.kind == kRefObj) object = objBySlot(s, c.over.ref);
        for (const ViewEnt& e : s.view)
            if (c.over.kind == kRefMob && e.isMob && e.slot == c.over.ref) object = e.obj;
        if (c.over.kind == kRefMob && c.over.ref == uint32_t(s.ms.selfRef)) object = s.mob;
        if (object.isHeap())
            if (Value mo = varOf(object, "mouse_opacity"); mo.isNumber() && mo.num() == 0) object = Value();
    }
    // The location is the client's word for it: none for what is on the screen.
    if (c.over.kind == kRefObj && c.loc.kind == 0) location = Value();
    if (!object.isHeap() && turf) object = clickableOn(turf);
    if (!object.isHeap()) return;
    runMouseProc(s, kind, {object, location, in.str(c.control), in.str(c.params)});
}

void Game::runMouseProc(Session& s, const char* kind, std::vector<Value> args) {
    vm::Interp& in = *interp_;
    const DmString* nm = heap_.strings().find(kind);
    if (!nm) return;
    if (s.client.isHeap()) {
        int ct = in.typeOf(s.client);
        if (vm::ProcInfo* p = ct >= 0 ? in.prog.findProc(ct, nm) : nullptr) {
            in.callFromNative(p, s.client, std::move(args), s.mob);
            return;
        }
    }
    Value object = args[0];
    if (!object.isHeap()) return;
    int ot = in.typeOf(object);
    vm::ProcInfo* p = ot >= 0 ? in.prog.findProc(ot, nm) : nullptr;
    if (!p) return;
    args.erase(args.begin());
    in.callFromNative(p, object, std::move(args), s.mob);
}

// The z the default map shows: client.eye's, else the mob's, through any containers. 0 when it is on no turf.
int Game::viewZ(Session& s) {
    vm::Interp& in = *interp_;
    Atom* a = s.client.isHeap() ? in.atomOf(varOf(s.client, "eye")) : nullptr;
    if (!a) a = in.atomOf(s.mob);
    for (int depth = 0; a && in.atomKindOf(a) >= 3 && depth < 64; depth++) a = a->loc;
    if (!a) return 0;
    int x = 0, y = 0, z = 0;
    in.coordsOf(a, x, y, z);
    return z;
}

// A HUD object is named by its slot in the client's object table, the space client.screen entries are sent in.
Value Game::screenObject(Session& s, uint32_t slot) {
    if (!s.client.isHeap()) return Value();
    Value sv = varOf(s.client, "screen");
    if (!sv.isList()) return Value();
    for (const auto& e : s.screen) {
        if (e.slot != slot) continue;
        for (const Value& v : *sv.list())
            if (v.isHeap() && v.ptr() == e.key && v.ptr()->idKind == e.tag) return v;
        break;
    }
    return Value();
}

// The atom one end of a drag names, among those this session can see: a movable by its view slot, the own mob, a
// client.screen object by its slot, a turf by its cell on the z the map shows or by its id.
Value Game::mouseAtom(Session& s, const proto::MouseRef& r, bool anyOpacity) {
    vm::Interp& in = *interp_;
    Value o;
    if (r.kind == kRefTurf) {
        if (Atom* t = in.turfAt(r.x + 1, r.y + 1, viewZ(s))) return Value::of(t);
        return Value();
    }
    if (r.kind == kRefTurfId) {
        int64_t mx = in.maxX(), my = in.maxY();
        if (mx < 1 || my < 1) return Value();
        int64_t id = r.ref;
        if (Atom* t = in.turfAt(int(id % mx) + 1, int(id / mx % my) + 1, int(id / (mx * my)) + 1)) return Value::of(t);
        return Value();
    }
    if (r.kind == kRefArea) return rowAtom(s, r.kind, r.ref);
    if (r.kind != kRefObj && r.kind != kRefMob) return Value();
    for (const ViewEnt& e : s.view)
        if (e.isMob == (r.kind == kRefMob) && e.slot == r.ref) o = e.obj;
    if (r.kind == kRefMob && r.ref == uint32_t(s.ms.selfRef)) o = s.mob;
    if (!o.isHeap() && r.kind == kRefObj) o = screenObject(s, r.ref);
    if (!o.isHeap()) o = rowAtom(s, uint8_t(r.kind + 1), r.ref);
    if (o.isHeap() && !anyOpacity)
        if (Value mo = varOf(o, "mouse_opacity"); mo.isNumber() && mo.num() == 0) return Value();
    return o;
}

Value Game::mouseValue(Session& s, const proto::MouseValue& v) {
    return v.tag == 0x00 ? mouseAtom(s, v.atom) : v.tag == 0x01 ? Value::number(v.num) : interp_->str(v.str);
}

// MouseDrag / MouseDrop: seven values in /client/MouseDrag's own order (src_object, over_object, src_location,
// over_location, src_control, over_control, params); MouseWheel six (object, delta_x, delta_y, location, control,
// params). Each is an atom, a number or a string as the client wrote it.
void Game::handleMouseExt(Session& s, const proto::MouseExt& m) {
    const char* kind = m.event == kEventDrag    ? "MouseDrag"
                       : m.event == kEventDrop  ? "MouseDrop"
                       : m.event == kEventWheel ? "MouseWheel"
                                                : nullptr;
    if (!kind || !s.mob.isHeap() || m.values.size() != (m.event == kEventWheel ? 6u : 7u)) return;
    std::vector<Value> args;
    for (const proto::MouseValue& v : m.values) args.push_back(mouseValue(s, v));
    if (m.event != kEventDrop) {
        runMouseProc(s, kind, std::move(args));
        return;
    }
    Session::Hover entered{args[1], args[3], args[5], args[6]};
    runMouseProc(s, kind, std::move(args));
    // A drop over an atom other than the hovered one makes it the hovered atom: MouseEntered, and no MouseExited for
    // the one it replaces.
    if (entered.object.isHeap() && !entered.object.identical(s.hover.object)) {
        s.hover = entered;
        runMouseProc(s, "MouseEntered", {entered.object, entered.loc, entered.control, entered.params});
    }
}

// The hover report (sub 0x08). The server keeps the atom the last report named, with the arguments its MouseEntered
// got: a report naming it again runs MouseMove; one naming another atom runs MouseExited on the old one (with those
// stored arguments) and MouseEntered on the new. A null atom (the letterbox, the pointer leaving the control) runs
// nothing of its own.
void Game::handleHover(Session& s, const proto::MouseHover& m) {
    if (!s.mob.isHeap() || m.values.size() != 3) return;
    Value object = mouseAtom(s, m.over), loc = mouseValue(s, m.values[0]), ctrl = mouseValue(s, m.values[1]),
          params = mouseValue(s, m.values[2]);
    if (object.identical(s.hover.object)) {
        if (object.isHeap()) runMouseProc(s, "MouseMove", {object, loc, ctrl, params});
        return;
    }
    Session::Hover old = std::exchange(s.hover, {object, loc, ctrl, params});
    if (Atom* oa = interp_->atomOf(old.object); oa && !oa->deleted())
        runMouseProc(s, "MouseExited", {old.object, old.loc, old.control, old.params});
    if (object.isHeap()) runMouseProc(s, "MouseEntered", {object, loc, ctrl, params});
}

// A link in a browse window: the query string becomes a list, and the client's Topic (or the Topic of the atom
// named by src=) is called with the text, the list and that atom.
void Game::handleTopic(Session& s, std::string href) {
    if (href.compare(0, 8, "byond://") == 0) href.erase(0, 8);
    if (!href.empty() && href[0] == '?') href.erase(0, 1);
    while (!href.empty() && href.back() == '\0') href.pop_back();
    if (href.empty() || !s.mob.isHeap()) return;
    vm::Interp& in = *interp_;
    Value list = heap_.newList();
    Value hsrc;
    size_t pos = 0;
    while (pos <= href.size()) {
        size_t amp = href.find_first_of("&;", pos);
        std::string part = href.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        if (!part.empty()) {
            size_t eq = part.find('=');
            std::string k = urlDecode(part.substr(0, eq)),
                        val = eq == std::string::npos ? "" : urlDecode(part.substr(eq + 1));
            list.list()->assocSet(in.str(k), eq == std::string::npos ? Value() : in.str(val));
            if (k == "src") {
                size_t h = val.find("0x");
                if (h != std::string::npos) {
                    uint32_t ref = uint32_t(std::strtoul(val.c_str() + h, nullptr, 16));
                    Tag t = Tag((ref >> 24) & 0x7f);
                    HeapObject* o = t == Tag::String ? nullptr : heap_.byId(t, ref & 0xffffff);
                    if (o && t != Tag::List && static_cast<Datum*>(o)->deleted()) o = nullptr;
                    if (o && t != Tag::List && in.typeOf(Value::of(o)) == in.prog.ptrType) o = nullptr;
                    if (o) hsrc = Value::of(o);
                }
            }
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    const DmString* nm = heap_.strings().find("Topic");
    if (!nm) return;
    Value target;
    vm::ProcInfo* proc = nullptr;
    if (s.client.isHeap()) {
        int ct = in.typeOf(s.client);
        if (ct >= 0) proc = in.prog.findProc(ct, nm), target = s.client;
    }
    if (!proc && hsrc.isHeap() && !hsrc.isList() && !hsrc.isString()) {
        int ht = in.typeOf(hsrc);
        if (ht >= 0) proc = in.prog.findProc(ht, nm), target = hsrc;
    }
    if (!proc) return;
    // usr is the body the player is in now, which is not the one they logged in as after a client.mob swap.
    Value usr = s.client.isHeap() ? varOf(s.client, "mob") : Value();
    in.callFromNative(proc, target, {in.str(href), list, hsrc}, usr.isHeap() ? usr : s.mob);
}

// Test seam: "client.prefs.saveloaded=1" sets a number var down a path of vars that starts at the first live
// session's client or mob.
bool Game::injectSet(const std::string& spec) {
    size_t eq = spec.find('=');
    if (eq == std::string::npos) return false;
    std::string path = spec.substr(0, eq);
    double val = std::atof(spec.c_str() + eq + 1);
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live) continue;
        size_t dot = path.find('.');
        std::string head = path.substr(0, dot);
        Value cur = head == "client" ? s.client : head == "mob" ? s.mob : Value();
        while (dot != std::string::npos && cur.isHeap()) {
            size_t next = path.find('.', dot + 1);
            std::string name = path.substr(dot + 1, next == std::string::npos ? std::string::npos : next - dot - 1);
            if (next == std::string::npos) {
                setVarOf(cur, name.c_str(), Value::number(float(val)));
                return true;
            }
            cur = varOfText(cur, name.c_str());
            dot = next;
        }
        return false;
    }
    return false;
}

bool Game::injectResync(uint16_t type, const std::vector<uint32_t>& ids) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live || !s.mob.isHeap()) continue;
        handleResync(s, type, ids);
        return true;
    }
    return false;
}

bool Game::injectClick(const proto::Click& c) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live || !s.mob.isHeap()) continue;
        handleClick(s, c);
        return true;
    }
    return false;
}

bool Game::injectMouseExt(const proto::MouseExt& m) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live || !s.mob.isHeap()) continue;
        handleMouseExt(s, m);
        return true;
    }
    return false;
}

bool Game::injectHover(const proto::MouseHover& m) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live || !s.mob.isHeap()) continue;
        handleHover(s, m);
        return true;
    }
    return false;
}

bool Game::injectTopic(std::string href) {
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Live || !s.mob.isHeap()) continue;
        char buf[32];
        std::snprintf(buf, sizeof buf, "[0x%x]", uint32_t(s.mob.tag()) << 24 | s.mob.ptr()->id());
        for (size_t p; (p = href.find("@mob")) != std::string::npos;) href.replace(p, 4, buf);
        handleTopic(s, href);
        return true;
    }
    return false;
}

}  // namespace within::game
