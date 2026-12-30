#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "icon.h"
#include "core/datum.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

int32_t toI32(float f) {
    if (!(f > -2147483904.0f && f < 2147483648.0f)) return INT32_MIN;
    return static_cast<int32_t>(f);
}
int64_t toI64(double d) {
    if (!(d > -9223372036854775808.0 && d < 9223372036854775808.0)) return INT64_MIN;
    return static_cast<int64_t>(d);
}
// `%` reads both operands as 32-bit integers: beyond 2^31 in either direction they saturate to +-(2^31 - 1), and 2^31
// itself wraps to the minimum.
int32_t modOperand(float v) {
    if (v != v) return INT32_MIN;
    if (v > 2147483648.0f) return INT32_MAX;
    if (v < -2147483648.0f) return -INT32_MAX;
    if (v == 2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(v);
}
uint32_t mask24(float f) { return static_cast<uint32_t>(toI32(f)) & 0xffffff; }

// ---------------------------------------------------------------------------------------------------
// text and identity
// ---------------------------------------------------------------------------------------------------

int Interp::typeOf(const Value& v) {
    if (v.isList() && v.list()->role() == List::kAlist) return prog.alistType;
    if (v.tag() == Tag::DatumType) return static_cast<int>(v.immediateId());
    if (v.tag() == Tag::World) return prog.typeByPath("/world");
    if (v.isHeap() && v.tag() != Tag::String && v.tag() != Tag::List) {
        Datum* d = v.datum();
        return static_cast<int>(d->vmFlags);
    }
    return isCallee(v) ? prog.calleeType : -1;
}

std::string Interp::typePath(const Value& v) {
    if (v.isList()) return v.list()->role() == List::kAlist ? "/alist" : "/list";
    if (v.tag() == Tag::World) return "/world";
    int t = typeOf(v);
    if (t >= 0 && t < prog.typeCount()) return prog.types[static_cast<size_t>(t)]->path;
    return "";
}

bool Interp::isAtomType(int type) const {
    for (int t = type; t >= 0; t = prog.types[static_cast<size_t>(t)]->parent)
        if (prog.types[static_cast<size_t>(t)]->path == "/atom") return true;
    return false;
}

Value Interp::fileValue(std::string_view path) {
    auto it = fileIdx_.find(std::string(path));
    if (it == fileIdx_.end()) {
        it = fileIdx_.emplace(std::string(path), static_cast<uint32_t>(filePaths_.size())).first;
        filePaths_.emplace_back(path);
    }
    return Value::immediate(Tag(0x27), it->second);
}

const std::string& Interp::filePath(const Value& v) const {
    static const std::string none;
    return v.immediateId() < filePaths_.size() ? filePaths_[v.immediateId()] : none;
}

Value Interp::givenFile(const std::string& path, const std::string& name) {
    given_.emplace(path, name);
    return fileValue(path);
}

const std::string* Interp::givenName(const Value& v) const {
    if (given_.empty() || !isFileValue(v)) return nullptr;
    auto it = given_.find(filePath(v));
    return it == given_.end() ? nullptr : &it->second;
}

bool Interp::operatorText(const Value& v, Value& out) {
    if (!v.isHeap() || v.isString() || v.isList()) return false;
    ProcInfo* p = prog.textProc(typeOf(v));
    if (!p || textDepth_ >= kMaxTextDepth) return false;
    ++textDepth_;
    struct Leave {
        int& d;
        ~Leave() { --d; }
    } leave{textDepth_};
    out = callFromNative(p, v, {});
    return out.isString();
}

std::string Interp::toText(const Value& v) {
    Value own;
    return operatorText(v, own) ? stripNameMacros(own.str()->view()) : nameText(v);
}

std::string Interp::nameText(const Value& v) {
    if (!dbObjs.empty()) {
        std::string t;
        if (dbText(*this, v, t)) return t;
    }
    if (v.isHeap() && !v.isString() && !v.isList() && typeOf(v) == prog.filterType) return filterText(v);
    if (!generators.empty() && v.isHeap() && !v.isString() && !v.isList() && generators.count(v.datum()))
        return generatorText(*this, v.datum());
    if (v.isHeap() && !v.isString() && !v.isList() && typeOf(v) == prog.vectorType) return vectorText(*this, v);
    if (isPixloc(*this, v)) return pixlocText(*this, v);
    if (isCallee(v)) return calleeText(v);
    if (v.isHeap() && !v.isString() && !v.isList() && typeOf(v) == prog.ptrType) return pointerText(v);
    if (v.isHeap() && v.tag() == Tag::Image && v.datum()->frozen()) return "";
    if (v.isHeap() && v.tag() == Tag::Client) {  // a player is their key
        const DmString* n = heap.strings().find("key");
        const uint16_t slot = n ? v.datum()->type()->slotOf(n) : ObjType::kNoSlot;
        return slot != ObjType::kNoSlot && v.datum()->get(slot).isString()
                   ? std::string(v.datum()->get(slot).str()->view())
                   : "";
    }
    if (v.isHeap() && !v.isString() && !v.isList() && !isAtomType(typeOf(v))) {
        // A datum that declares a text `name` renders as it.
        const DmString* n = heap.strings().find("name");
        uint16_t slot = n ? v.datum()->type()->slotOf(n) : ObjType::kNoSlot;
        if (slot != ObjType::kNoSlot && v.datum()->get(slot).isString())
            return stripNameMacros(v.datum()->get(slot).str()->view());
    }
    if (v.isHeap() && !v.isString() && !v.isList() && isAtomType(typeOf(v))) {
        // An atom renders as its name, empty unless the name is text.
        const DmString* n = heap.strings().find("name");
        uint16_t slot = n ? v.datum()->type()->slotOf(n) : ObjType::kNoSlot;
        if (slot != ObjType::kNoSlot) {
            const Value& nv = v.datum()->get(slot);
            if (nv.isString()) return stripNameMacros(nv.str()->view());
        }
        return "";
    }
    if (const dmb::RscResource* r = prog.resourceOf(v)) return r->name;  // a resource literal prints as its file name
    if (prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase) {
        auto it = iconCache.find(v.immediateId());
        return it != iconCache.end() && it->second && it->second->file ? it->second->fileName : "";
    }
    if (v.tag() == Tag(0x28) && !v.isHeap()) return "/list";  // the /list type constant
    if (const std::string* n = givenName(v)) return *n;
    if (v.tag() == Tag(0x27)) return filePath(v);  // a file() renders as its path
    if (static_cast<uint8_t>(v.tag()) == 0x26) {   // a proc path
        const ProcInfo* p = prog.procAt(v.immediateId());
        return p ? p->path : std::string();
    }
    switch (v.tag()) {
        case Tag::Null: return "";
        case Tag::Number: return formatNum(v.num());
        case Tag::String: return std::string(v.str()->view());
        case Tag::List: return v.list()->role() == List::kFilters ? filterListText(v.list()) : typePath(v);
        case Tag::Image: return "";
        case Tag::World: return "";
        default: return typePath(v);
    }
}

// The runtime errors show the first 30 bytes of a text or a name.
static std::string shortened(std::string s) {
    if (s.size() > 30) s.replace(30, std::string::npos, "...");
    return s;
}

std::string Interp::dmOperand(const Value& v) {
    if (static_cast<uint8_t>(v.tag()) == Program::kResourceTag) return "'" + nameText(v) + "'";
    if (isFileValue(v)) return shortened(nameText(v));
    if (v.tag() == Tag(0x26)) return nameText(v) + " (" + nameText(v) + ")";
    switch (v.tag()) {
        case Tag::Null: return "null";
        case Tag::Number: return formatNum(v.num());
        case Tag::String: return "\"" + shortened(faultText(v.str()->view())) + "\"";
        case Tag::List: return typePath(v) + " (" + typePath(v) + ")";
        case Tag::World: return v.immediateId() == 1 ? "" : "world";
        default: {
            if (isVector(*this, v)) return vectorText(*this, v);
            if (isPixloc(*this, v)) return pixlocText(*this, v);
            if (isCallee(v)) return calleeText(v);
            if (v.isHeap() && typeOf(v) == prog.ptrType) return pointerText(v);
            std::string p = typePath(v);
            if (v.isHeap() && isAtomType(typeOf(v))) {
                const std::string raw = rawName(v);  // the article rule reads it with its macros
                std::string text = faultText(stripNameMacros(raw));
                if (faultArticle(raw)) text = "the " + text;
                text = shortened(std::move(text));
                if (const Atom* t = atomOf(v); t && t->tag() == Tag::Turf) {
                    int x, y, z;
                    coordsOf(t, x, y, z);
                    text += " (" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + ")";
                }
                return text + " (" + p + ")";
            }
            return shortened(faultText(toText(v))) + " (" + p + ")";
        }
    }
}

bool Interp::equal(const Value& a, const Value& b) {
    if (a.isNumber() && b.isNumber()) return a.num() == b.num();
    return a.bits() == b.bits() || sameVars(a, b);
}

// `~=`: as `==`, but lists compare element by element (an association by its value too, an alist in any order), and
// matrices and vectors by their numbers. The elements themselves compare with `==`.
bool Interp::equivalent(const Value& a, const Value& b) {
    if (equal(a, b)) return true;
    if (a.isList() && b.isList()) {
        const List *x = a.list(), *y = b.list();
        if (x->size() != y->size()) return false;
        const bool any = x->role() == List::kAlist && y->role() == List::kAlist;
        for (uint32_t i = 0; i < x->size(); ++i) {
            const Value& k = x->at(i);
            if (any ? !y->assocHas(k) : !equal(k, y->at(i))) return false;
            if (!k.isNumber() || any)
                if (!equal(x->assocGet(k), y->assocGet(k))) return false;
        }
        return true;
    }
    if (!a.isHeap() || !b.isHeap() || a.isString() || b.isString() || a.isList() || b.isList()) return false;
    if (isPixloc(*this, a) && isPixloc(*this, b)) return pixlocText(*this, a) == pixlocText(*this, b);
    if (isVector(*this, a) && isVector(*this, b)) return vectorText(*this, a) == vectorText(*this, b);
    return matrixEqual(*this, a, b);
}

// ---------------------------------------------------------------------------------------------------
// the scalar operator table
// ---------------------------------------------------------------------------------------------------

namespace {

bool arithNum(const Value& v) { return v.isNumber() || v.isNull(); }

Status typeMismatch(Interp& in, Frame& f, const Value& a, const char* sym, const Value& b) {
    return in.raiseText(f, "type mismatch: " + in.dmOperand(a) + " " + sym + " " + in.dmOperand(b));
}
Status undefinedOp(Interp& in, Frame& f, const Value& a, const char* sym, const Value& b) {
    return in.raiseText(f, "Undefined operation: " + in.dmOperand(a) + " " + sym + " " + in.dmOperand(b));
}

const char* symOf(ArithKind k, bool compound) {
    static const char* bin[] = {"+", "-", "*", "/", "%", "**", "<<", ">>", "&", "|", "^", "%%"};
    static const char* cmp[] = {"+=", "-=", "*=", "/=", "%=", "**=", "<<=", ">>=", "&=", "|=", "^=", "%%="};
    return compound ? cmp[k] : bin[k];
}

uint32_t shiftCount(float f) {
    int64_t n = toI64(f);
    if (n < 0) n = 0;
    return static_cast<uint32_t>(n % 32);
}

}  // namespace

ProcInfo* Interp::userOperator(const Value& recv, const char* name) {
    if (!recv.isHeap() || recv.isString() || recv.isList()) return nullptr;
    const DmString* n = heap.strings().find(name);
    return n ? prog.findProc(static_cast<int>(recv.datum()->vmFlags), n) : nullptr;
}

Status arith(Interp& in, Frame& f, ArithKind k, const Value& a0, const Value& b, bool compound, Value& out) {
    {
        Status ms;
        if (iconArith(in, f, static_cast<int>(k), a0, b, compound, out, ms)) return ms;
        if (a0.isHeap() && !a0.isString() && !a0.isList() &&
            pixlocArith(in, f, static_cast<int>(k), a0, b, compound, out, ms))
            return ms;
        if (a0.isHeap() && !a0.isString() && !a0.isList() &&
            vectorArith(in, f, static_cast<int>(k), a0, b, compound, out, ms))
            return ms;
        if (a0.isHeap() && !a0.isString() && !a0.isList() &&
            matrixArith(in, f, static_cast<int>(k), a0, b, compound, out, ms))
            return ms;
        if (iconArith(in, f, static_cast<int>(k), compound, a0, b, out, ms)) return ms;
        if (generatorArith(in, f, static_cast<int>(k), a0, b, compound, out)) return Status::Ok;
    }
    // A datum on the left dispatches to its own operator proc: `+=` prefers operator+= and falls back to operator+.
    if (a0.isHeap() && !a0.isString() && !a0.isList()) {
        static const char* bin[] = {"operator+",  "operator-",  "operator*", "operator/", "operator%", "operator**",
                                    "operator<<", "operator>>", "operator&", "operator|", "operator^"};
        static const char* cmp[] = {
            "operator+=",  "operator-=",  "operator*=", "operator/=", "operator%=", "operator**=",
            "operator<<=", "operator>>=", "operator&=", "operator|=", "operator^="};
        ProcInfo* p = compound ? in.userOperator(a0, cmp[k]) : nullptr;
        if (!p) p = in.userOperator(a0, bin[k]);
        if (p) {
            out = in.callFromNative(p, a0, {b});
            return Status::Ok;
        }
    }
    if (Status ts; a0.isHeap() && turfArith(in, f, static_cast<int>(k), a0, b, out, ts)) return ts;
    Value a = a0;
    const char* sym = symOf(k, compound);
    if (compound && a.isNull() && (k == AK_DIV || k == AK_OR || k == AK_XOR)) a = Value::number(0);

    switch (k) {
        case AK_ADD:
            if (a.isNull()) {
                out = b;
                return Status::Ok;
            }
            if (a.isNumber() && arithNum(b)) {
                out = Value::number(a.num() + numOf(b));
                return Status::Ok;
            }
            if (a.isString() && b.isString()) {
                if (a.str()->view().size() + b.str()->view().size() > kMaxTextLen) {
                    in.outOfMemory();
                    out = in.str("");
                    return Status::Ok;
                }
                std::string s(a.str()->view());
                s += b.str()->view();
                out = in.str(s);
                return Status::Ok;
            }
            if (a.isString() && b.isNull()) {
                out = a;
                return Status::Ok;
            }
            return typeMismatch(in, f, a, sym, b);
        case AK_SUB:
            if (!arithNum(a)) return typeMismatch(in, f, a, sym, b);
            if (!arithNum(b)) return typeMismatch(in, f, compound ? a : Value::number(numOf(a)), sym, b);
            out = Value::number(numOf(a) - numOf(b));
            return Status::Ok;
        case AK_MUL:
            if (!arithNum(a)) return undefinedOp(in, f, a, sym, b);
            out = Value::number(numOf(a) * numOf(b));
            return Status::Ok;
        case AK_DIV:
            if (!compound && a.isNull()) {
                out = Value::number(0);
                return Status::Ok;
            }
            if (!arithNum(a)) return undefinedOp(in, f, a, sym, b);
            if (!b.isNumber()) return undefinedOp(in, f, Value::number(numOf(a)), sym, b);
            if (b.num() == 0) return in.raise(f, "Division by zero");
            out = Value::number(a.num() / b.num());
            return Status::Ok;
        case AK_MOD: {
            if (!arithNum(a)) return typeMismatch(in, f, a, sym, b);
            int32_t bi = b.isNumber() ? modOperand(b.num()) : 0;
            if (bi == 0) return in.raise(f, "Division by zero");
            int32_t ai = modOperand(numOf(a));
            if (bi == -1) {
                if (ai == INT32_MIN) return in.raise(f, "illegal numerical operation");
                out = Value::number(0);
                return Status::Ok;
            }
            out = Value::number(static_cast<float>(ai % bi));
            return Status::Ok;
        }
        case AK_POW: {
            if (!arithNum(a)) return typeMismatch(in, f, a, sym, b);
            double base = numOf(a), ex = numOf(b);
            if (base < 0 && ex != std::trunc(ex)) return in.raise(f, "illegal: pow(%f,%f)", base, ex);
            out = Value::number(static_cast<float>(std::pow(base, ex)));
            return Status::Ok;
        }
        case AK_SHL:
        case AK_SHR: {
            if (!arithNum(a)) {
                const bool datum = a.isHeap() && !a.isString() && !a.isList();
                return typeMismatch(in, f, a, sym, compound && !datum ? Value() : b);
            }
            uint32_t sh = shiftCount(numOf(b));
            if (k == AK_SHL) {
                out = Value::number(sh >= 24 ? 0.0f : static_cast<float>((mask24(numOf(a)) << sh) & 0xffffff));
            } else if (compound) {
                out = Value::number(static_cast<float>((static_cast<uint32_t>(toI32(numOf(a))) >> sh) & 0xffffff));
            } else {
                out = Value::number(sh >= 24 ? 0.0f : static_cast<float>(mask24(numOf(a)) >> sh));
            }
            return Status::Ok;
        }
        case AK_AND:
            if (a.isNull()) {
                out = Value::number(0);
                return Status::Ok;
            }
            if (!a.isNumber()) return typeMismatch(in, f, a, sym, b);
            if (b.isNull()) {
                out = Value::number(0);
                return Status::Ok;
            }
            if (!b.isNumber()) return typeMismatch(in, f, a, sym, b);
            out = Value::number(static_cast<float>(mask24(a.num()) & mask24(b.num())));
            return Status::Ok;
        case AK_OR:
        case AK_XOR:
            if (a.isNull()) {
                out = b;
                return Status::Ok;
            }
            if (!a.isNumber()) return typeMismatch(in, f, a, sym, b);
            if (b.isNull()) {
                out = a;
                return Status::Ok;
            }
            if (!b.isNumber()) return typeMismatch(in, f, a, sym, b);
            out = Value::number(static_cast<float>(k == AK_OR ? (mask24(a.num()) | mask24(b.num()))
                                                              : (mask24(a.num()) ^ mask24(b.num()))));
            return Status::Ok;
        case AK_FMOD: break;  // ops_math.cpp
    }
    return in.defect(f, "arith on unknown kind");
}

bool orderOperator(Interp& in, uint16_t op, const Value& a, const Value& b, Value& out) {
    if (!a.isHeap() || a.isString() || a.isList()) return false;
    auto call = [&](ProcInfo* p) { return in.callFromNative(p, a, {b}); };
    if (op == 0x17d) {
        if (ProcInfo* p = in.userOperator(a, "operator<=>")) {
            out = call(p);
            return true;
        }
        ProcInfo *lt = in.userOperator(a, "operator<"), *ge = lt ? nullptr : in.userOperator(a, "operator>=");
        ProcInfo *gt = in.userOperator(a, "operator>"), *le = gt ? nullptr : in.userOperator(a, "operator<=");
        if (!(lt || ge) || !(gt || le)) return false;
        if (truthy(call(lt ? lt : ge)) == (lt != nullptr))
            out = Value::number(-1);
        else
            out = Value::number(truthy(call(gt ? gt : le)) == (gt != nullptr) ? 1.0f : 0.0f);
        return true;
    }
    static const char* own[] = {"operator<", "operator>", "operator<=", "operator>="};
    static const char* negated[] = {"operator>=", "operator<=", "operator>", "operator<"};
    const unsigned k = op - 0x39u;
    if (ProcInfo* p = in.userOperator(a, own[k])) {
        out = call(p);
    } else if (ProcInfo* q = in.userOperator(a, negated[k])) {
        out = boolv(!truthy(call(q)));
    } else if (ProcInfo* r = in.userOperator(a, "operator<=>")) {
        const float c = numOf(call(r));
        out = boolv(k == 0 ? c < 0 : k == 1 ? c > 0 : k == 2 ? c <= 0 : c >= 0);
    } else {
        return false;
    }
    return true;
}

Status relational(Interp& in, Frame& f, uint16_t op, const Value& a, const Value& b, Value& out) {
    if (orderOperator(in, op, a, b, out)) return Status::Ok;
    auto apply = [&](int c) {
        switch (op) {
            case 0x39: return c < 0;
            case 0x3a: return c > 0;
            case 0x3b: return c <= 0;
            default: return c >= 0;
        }
    };
    if (b.isString()) {
        if (!a.isString() && !a.isNull())
            return in.raiseText(f, "type mismatch: cannot compare " + in.dmOperand(a) + " to " + in.dmOperand(b));
        std::string_view as = a.isNull() ? std::string_view() : a.str()->view();
        int c = as.compare(b.str()->view());
        out = boolv(apply(c < 0 ? -1 : c > 0 ? 1 : 0));
        return Status::Ok;
    }
    if (b.isNumber() || b.isNull()) {
        if (!a.isNumber() && !a.isNull())
            return in.raiseText(f, "type mismatch: cannot compare " + in.dmOperand(a) + " to " + formatNum(numOf(b)));
        float x = numOf(a), y = numOf(b);
        out = boolv(apply(x < y ? -1 : x > y ? 1 : 0));
        return Status::Ok;
    }
    out = a;
    return Status::Ok;
}

// ---------------------------------------------------------------------------------------------------
// format templates
// ---------------------------------------------------------------------------------------------------

namespace {}

std::string Interp::rawName(const Value& v) {
    if (v.isString()) return std::string(v.str()->view());
    if (Value own; operatorText(v, own)) return std::string(own.str()->view());
    if (const dmb::RscResource* r = prog.resourceOf(v)) return r->name;
    if (v.isHeap() && !v.isList()) {
        const DmString* n = heap.strings().find("name");
        uint16_t slot = n ? v.datum()->type()->slotOf(n) : ObjType::kNoSlot;
        if (slot != ObjType::kNoSlot && v.datum()->get(slot).isString())
            return std::string(v.datum()->get(slot).str()->view());
    }
    return "";
}

bool Interp::isAtomValue(const Value& v) { return v.isHeap() && !v.isString() && !v.isList() && isAtomType(typeOf(v)); }

uint32_t Interp::refWordOf(const Value& v) const {
    if (v.isNumber()) {
        const float x = v.num();
        uint32_t bits;
        std::memcpy(&bits, &x, 4);
        return 0x2a000000u | bits;
    }
    if (v.tag() == Tag(0x26) || v.tag() == Tag(0x29)) return uint32_t(v.tag()) << 24 | v.immediateId();
    if (v.tag() == Tag::DatumType && v.immediateId() < prog.types.size()) {
        static constexpr uint8_t kKind[] = {uint8_t(Tag::DatumType), uint8_t(Tag::TurfType), uint8_t(Tag::AreaType),
                                            uint8_t(Tag::ObjType), uint8_t(Tag::MobType)};
        return uint32_t(kKind[prog.types[v.immediateId()]->atomKind]) << 24 | (v.immediateId() & 0xffffff);
    }
    if (prog.isResource(v)) {  // its place in the resource table, icons made at run time after the compiled ones
        const uint32_t i = v.immediateId(), n = uint32_t(prog.dmb.resourceRefs.size());
        return uint32_t(Program::kResourceTag) << 24 |
               (i >= Program::kIconCacheBase ? n + i - Program::kIconCacheBase : i);
    }
    if (v.isHeap() && v.tag() == Tag::Image && v.datum()->frozen())
        return uint32_t(kAppearanceRef) << 24 | v.ptr()->id();
    if (const uint8_t kind = ownRefKind(v)) return uint32_t(kind) << 24 | v.ptr()->id();
    if (isCallee(v)) return uint32_t(kCalleeTag) << 24 | v.immediateId();
    if (v.isList() && v.list()->role() == List::kVars && v.list()->viewOwner().tag() == Program::kGlobalVarsTag)
        return uint32_t(Program::kGlobalVarsTag) << 24;
    return refWord(v);
}

uint8_t Interp::ownRefKind(const Value& v) const {
    if (!v.isHeap() || v.tag() != Tag::Datum) return 0;
    const int t = static_cast<int>(v.datum()->vmFlags);
    return t < 0                  ? 0
           : t == prog.filterType ? 0x53
           : t == prog.pixlocType ? 0x56
           : t == prog.vectorType ? 0x57
           : t == prog.ptrType    ? 0x3c
                                  : 0;
}

Value Interp::formatTemplate(const DmString* tmplS, Value* args, uint32_t argc) {
    std::string_view tmpl = tmplS->view();
    std::string b;
    uint32_t ai = 0;
    Value subject;  // what a pronoun macro speaks of: the last atom, or anything that had an article
    float lastNum = 0;
    bool lastNumSet = false;
    const DmString* const genderName = heap.strings().find("gender");
    auto genderOf = [&](const Value& v) -> std::string {
        if (!v.isHeap() || v.isString() || v.isList() || !genderName) return "";
        const uint16_t slot = v.datum()->type()->slotOf(genderName);
        const Value g = slot != ObjType::kNoSlot ? v.datum()->get(slot) : Value();
        return g.isString() ? std::string(g.str()->view()) : "";
    };
    auto track = [&](const Value& v) {
        if (v.isNumber()) {
            lastNum = v.num();
            lastNumSet = true;
        } else if (isAtomValue(v)) {
            subject = v;
        }
    };
    for (size_t i = 0; i < tmpl.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(tmpl[i]);
        if (c != kFmtMarker) {
            b += static_cast<char>(c);
            continue;
        }
        if (++i >= tmpl.size()) break;
        unsigned char sel = static_cast<unsigned char>(tmpl[i]);
        switch (sel) {
            case SelPlainFinal:
            case SelPlainMid:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    if (isAtomValue(v) && faultArticle(rawName(v))) b += atSentenceStart(b) ? "The " : "the ";
                    b += v.isString() ? stripNameMacros(v.str()->view()) : toText(v);
                    track(v);
                }
                break;
            case SelName:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    if (!v.isNumber() && !v.isNull()) b += v.isString() ? stripNameMacros(v.str()->view()) : toText(v);
                    track(v);
                }
                break;
            case SelArtDef:
            case SelArtDefUp:
            case SelArtIndef:
            case SelArtIndefUp:
                if (ai < argc) subject = args[ai];
                if (ai < argc && !args[ai].isList()) {
                    std::string rawS = rawName(args[ai]);
                    std::string_view raw = rawS;
                    std::string text = stripNameMacros(raw);
                    if (faultArticle(raw)) {
                        if (sel == SelArtDef)
                            b += "the ";
                        else if (sel == SelArtDefUp)
                            b += "The ";
                        else if (genderOf(args[ai]) == "plural")
                            b += sel == SelArtIndefUp ? "Some " : "some ";
                        else
                            b += indefiniteArticle(text, sel == SelArtIndefUp);
                    }
                }
                break;
            case SelOrdinal:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    b += formatNum(numOf(v)) + ordinalSuffix(static_cast<long>(numOf(v)));
                    track(v);
                }
                break;
            case SelRoman:
            case SelRomanUp:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    const double n = numOf(v);
                    if (std::isnan(n)) {
                        b += "-";
                    } else if (std::fabs(n) >= 10000) {  // written as a number
                        b += formatNum(float(n));
                    } else {
                        std::string r = romanNumeral(static_cast<long>(n));
                        if (sel == SelRomanUp)
                            for (char& ch : r) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                        b += r;
                    }
                    track(v);
                }
                break;
            case SelRef:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    char buf[32];
                    uint32_t id = refWordOf(v);
                    std::snprintf(buf, sizeof buf, "[0x%x]", id);
                    b += buf;
                }
                break;
            case SelIcon:
                if (ai < argc) {
                    const Value& v = args[ai++];
                    b += iconMacro ? iconMacro(v) : "<IMG CLASS=icon SRC=[0x0]>";
                }
                break;
            case SelPlural:
                if (!(lastNumSet && lastNum == 1)) b += 's';
                break;
            case SelHe:
            case SelHeUp:
            case SelHis:
            case SelHisUp:
            case SelHers:
            case SelHersUp:
            case SelHim:
            case SelHimself:
                if (!subject.isNull()) b += pronoun(genderOf(subject), sel);
                break;
            default:
                if (sel >= SelKeepFirst && sel <= SelKeepLast) {
                    b += static_cast<char>(kFmtMarker);
                    b += static_cast<char>(sel);
                }
                break;
        }
    }
    return heap.str(b);
}

void Interp::seedRandom(uint32_t seed) {
    mtState_[0] = seed;
    for (int i = 1; i < 624; ++i) mtState_[i] = 1812433253u * (mtState_[i - 1] ^ (mtState_[i - 1] >> 30)) + uint32_t(i);
    mtIdx_ = 624;
}

uint32_t Interp::randomWord() {
    if (mtIdx_ >= 624) {
        for (int i = 0; i < 624; ++i) {
            uint32_t y = (mtState_[i] & 0x80000000u) | (mtState_[(i + 1) % 624] & 0x7fffffffu);
            mtState_[i] = mtState_[(i + 397) % 624] ^ (y >> 1);
            if (y & 1) mtState_[i] ^= 0x9908b0dfu;
        }
        mtIdx_ = 0;
    }
    uint32_t y = mtState_[mtIdx_++];
    y ^= y >> 11;
    y ^= (y << 7) & 0x9d2c5680u;
    y ^= (y << 15) & 0xefc60000u;
    y ^= y >> 18;
    return y;
}

Value Interp::randomFloat() {
    return Value::number(static_cast<float>(double(randomWord() & 0xffffff00u) * 2.3283064365386963e-10));
}

// ---------------------------------------------------------------------------------------------------
// objects
// ---------------------------------------------------------------------------------------------------

Value Interp::newDatumOf(int type) {
    if (size_t(type) >= prog.types.size()) throw std::out_of_range("no such type");  // the proc that asked faults
    const TypeInfo& ti = *prog.types[static_cast<size_t>(type)];
    Value v = heap.newDatum(ti.ot.get(), ti.tag);
    v.datum()->vmFlags = static_cast<uint32_t>(type);
    if (netSeq_ != 0 && (ti.atomKind == 3 || ti.atomKind == 4))
        static_cast<Atom*>(v.datum())->setNetSeq(netSeq_++ & 0xffffu);
    return v;
}

void Interp::datumZero(Datum* d) {
    int t = static_cast<int>(d->vmFlags);
    const DmString* del = heap.strings().find("Del");
    ProcInfo* p = del && !(d->frozen() && d->tag() == Tag::Image) ? prog.findProc(t, del) : nullptr;
    if (!p) {
        heap.destroyDatum(d);
        return;
    }
    // Del() runs nested and synchronously, before the releasing statement finishes. Without `..()` the
    // object stays, holding kDyingRc.
    try {
        callFromNative(p, Value::of(d), {});
    } catch (const RebootUnwind&) {}
}

// References the engine owns and the del() walk must not look for: the receiver-style registers of live
// frames (the walk visits slots, stacks and globals, never these) plus a handler's own temporaries.
uint32_t Interp::engineHolds(const Datum* d) {
    uint64_t bits = Value::adopt(const_cast<Datum*>(d)).releaseBits();
    // Once they account for every reference there is nothing left to look for. Most are the running task's.
    const uint32_t all = d->rc >= kDyingRc ? d->rc - kDyingRc : d->rc;
    uint32_t n = extraHolds;
    auto count = [&](const Task* t) {
        for (Frame* fr = t->top; fr && n < all; fr = fr->caller)
            for (const Value* r : {&fr->src, &fr->usr, &fr->cached, &fr->elemIdx, &fr->retOverride})
                if (r->bits() == bits) ++n;
    };
    if (curTask) count(curTask);
    for (auto& t : tasks_) {
        if (n >= all) break;
        if (&*t != curTask) count(&*t);
    }
    return n;
}

void Interp::destroyDatum(Datum* d) { heap.destroyDatum(d, engineHolds(d)); }

void Interp::delObject(Value v, const Value& usr) {
    if (!v.isHeap() || v.isString() || v.isList()) return;
    Datum* d = v.datum();
    if (d->deleted()) return;
    if (v.tag() == Tag::Turf || v.tag() == Tag::Area) return;  // a map cell is never freed
    if (v.tag() == Tag::Client) return endClient(v);
    const DmString* del = heap.strings().find("Del");
    ProcInfo* p = del ? prog.findProc(static_cast<int>(d->vmFlags), del) : nullptr;
    if (d->rc == 1) {  // nothing else holds it: this is just the zero path
        v = Value();
        return;
    }
    const uint32_t outer = extraHolds;  // those of the object this one is inside of
    if (p) {
        extraHolds = 0;
        try {
            // Inspect the operand before moving it into the Del frame's src. Only atoms inherit usr.
            const bool passUsr = atomOf(v) != nullptr;
            callFromNative(p, std::move(v), {}, passUsr ? usr : Value());
        } catch (const RebootUnwind&) {}
    } else {
        extraHolds = 1;
        destroyDatum(d);
    }
    extraHolds = outer;
}

}  // namespace within::vm
