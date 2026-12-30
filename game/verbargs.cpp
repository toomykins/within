// What a client may hand a verb. A value from `in <list>` is held to its type alone. A call with an argument that does
// not fit runs nothing.
#include <algorithm>
#include <cmath>

#include "game.h"

namespace within::game {

namespace {

// The `as` type mask.
constexpr uint32_t kAsMob = 0x01, kAsObj = 0x02, kAsNum = 0x08, kAsTurf = 0x20, kAsNull = 0x80, kAsArea = 0x100,
                   kAsAnything = 0x1000;
constexpr uint32_t kAsText = 0x04, kAsMessage = 0x800;
// The declaration's `in` clause (ArgSpec::filterKind).
constexpr uint8_t kInView = 0x01, kInOView = 0x02, kInUsrLoc = 0x03, kInRange = 0x05, kInORange = 0x06, kInUsr = 0x08,
                  kInWorld = 0x10, kInList = 0x40;
constexpr uint8_t kClientViewFrom = 0x7d;  // ArgSpec::filter from here on is no number of tiles
constexpr int kSeeMobs = 0x04, kSeeObjs = 0x08, kSeeTurfs = 0x10;

}  // namespace

Value Game::objBySlot(Session& s, uint32_t slot) {
    for (const ViewEnt& e : s.view)
        if (!e.isMob && e.slot == slot) return e.obj;
    if (slot < objSlotShift_) return Value();
    HeapObject* o = heap_.byId(Tag::Obj, slot - objSlotShift_);
    if (!o) return Value();
    Value v = Value::of(o);
    Atom* a = interp_->atomOf(v);
    return a && !a->deleted() ? v : Value();
}

// Whether `t` is where the clause `kind`/`range` lets usr reach.
bool Game::argInScope(const Session& s, const dmb::ArgSpec& spec, Atom* usr, Atom* t) {
    vm::Interp& in = *interp_;
    const uint8_t kind = spec.filterKind;
    if (kind == kInWorld || kind == kInList) return true;
    if (kind == kInUsr) return t->loc == usr;
    const int at = in.atomKindOf(t), around = usr->loc ? in.atomKindOf(usr->loc) : 0;
    if (kind == kInUsrLoc) return around == 1 && t->loc == usr->loc;
    const bool others = kind == kInOView || kind == kInORange;
    if (t == usr || t->loc == usr) return !others;
    if (at == 2) return true;
    // From inside something only that and what it holds is in reach.
    if (around == 3 || around == 4) return t == usr->loc || t->loc == usr->loc;
    Atom* tile = at == 1 ? t : t->loc;
    if (around != 1 || !tile || in.atomKindOf(tile) != 1) return false;
    int ux = 0, uy = 0, uz = 0, tx = 0, ty = 0, tz = 0;
    in.coordsOf(usr, ux, uy, uz);
    in.coordsOf(tile, tx, ty, tz);
    if (uz != tz) return false;
    ViewExtent e;
    if (spec.filter >= kClientViewFrom)
        e = viewExtent(&s);
    else
        e.loX = e.hiX = e.loY = e.hiY = int(spec.filter);
    if (!e.contains(tx - ux, ty - uy)) return false;
    if (kind != kInView && kind != kInOView) {
        // range() lists what is invisible to nobody, whatever the mob sees.
        Value inv = varOf(Value::of(t), "invisibility");
        return !(inv.isNumber() && inv.num() > 0);
    }
    float sight = 0;
    if (Value v = varOf(Value::of(usr), "sight"); v.isNumber()) sight = v.num();
    if (int(sight) & (at == 1 ? kSeeTurfs : at == 3 ? kSeeObjs : kSeeMobs)) return true;
    return in.tileInSight(usr, std::max(std::abs(tx - ux), std::abs(ty - uy)), tx - ux, ty - uy);
}

const char* Game::verbArgsRefused(const Session& s, const dmb::VerbInfo& vi, const std::vector<Value>& args) {
    vm::Interp& in = *interp_;
    Atom* usr = in.atomOf(s.mob);
    for (size_t i = 0; i < vi.args.size(); i++) {
        const dmb::ArgSpec& spec = vi.args[i];
        const bool listed = spec.filterKind == kInList;
        const bool any = listed && (spec.typeMask & ~kAsNull) == 0;
        const Value v = i < args.size() ? args[i] : Value();
        if (v.isNull()) {
            if ((spec.typeMask & kAsNull) || (listed && spec.typeMask == 0)) continue;
            return "an argument is missing";
        }
        if (any) continue;
        const bool anything = spec.typeMask & kAsAnything;
        if (v.isString()) {
            // `as color` and `as command_text` leave the mask empty.
            const uint32_t text = kAsText | kAsMessage;
            if (spec.typeMask == 0 || (spec.typeMask & text) || (anything && listed)) continue;
            return "an argument is text";
        }
        if (v.isNumber()) {
            if ((spec.typeMask & kAsNum) || (anything && listed)) continue;
            return "an argument is a number";
        }
        Atom* a = in.atomOf(v);
        if (!a) continue;  // a file, or a datum the world's own list gave
        const int k = in.atomKindOf(a);
        const uint32_t bit = k == 1 ? kAsTurf : k == 2 ? kAsArea : k == 3 ? kAsObj : kAsMob;
        if (!(spec.typeMask & (bit | kAsAnything))) return "an argument is of the wrong type";
        if (!usr || !argInScope(s, spec, usr, a)) return "an argument is out of reach";
    }
    return nullptr;
}

}  // namespace within::game
