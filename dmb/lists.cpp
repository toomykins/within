// The var table, the per-type lists into it and the procs that build initial values.
#include <algorithm>
#include <cstring>

#include "loader.h"

namespace within::dmb {

namespace {
float f32(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
}  // namespace

uint32_t Dmb::rd16(int64_t o) const {
    if (o < 0 || o + 2 > int64_t(raw_.size())) return 0;
    return uint32_t(raw_[size_t(o)]) | uint32_t(raw_[size_t(o) + 1]) << 8;
}

uint32_t Dmb::rd32(int64_t o) const {
    if (o < 0 || o + 4 > int64_t(raw_.size())) return 0;
    const uint8_t* p = raw_.data() + o;
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

bool Dmb::applyConstTag(TypeVar* v, uint8_t tag, uint32_t val) const {
    switch (tag) {
        case 0x08:
            v->kind = VarKind::TypePath;
            v->typeOrd = val < mobEnum_.size() ? mobEnum_[val] : -1;
            return true;
        case 0x09:
        case 0x0a:
        case 0x0b:
        case 0x20:
        case 0x3f:
            v->kind = VarKind::TypePath;
            v->typeOrd = val;
            return true;
        case 0x26:
            v->kind = VarKind::ProcPath;
            v->procOrd = val;
            return true;
        case 0x0c:
            v->kind = VarKind::Resource;
            v->resIdx = val;
            return true;
        case 0x24:
            v->kind = VarKind::BuiltinPath;
            v->str = "/savefile";
            return true;
        case 0x3b:
            v->kind = VarKind::BuiltinPath;
            v->str = "/client";
            return true;
    }
    return false;
}

TypeVar Dmb::decodeVarEntry(int o) const {
    const uint8_t tag = raw_[size_t(o)];
    const uint32_t val = rd32(o + 1);
    TypeVar v;
    v.offset = o;
    v.tag = tag;
    v.rawVal = val;
    v.nameRef = wide ? rd32(o + 5) : rd16(o + 5);
    v.name = codeString(v.nameRef);
    switch (tag) {
        case 0x2a:
            v.kind = VarKind::Number;
            v.num = f32(val);
            break;
        case 0x06:
            v.kind = VarKind::String;
            v.strRef = uint16_t(val & 0xffff);
            v.str = codeString(val);
            break;
        case 0x00: v.kind = VarKind::Null; break;
        case 0x3e: v.kind = VarKind::List; break;
        default:
            if (!applyConstTag(&v, tag, val)) v.kind = VarKind::Other;
    }
    return v;
}

void Loader::loadVars() {
    d.varInits.reserve(varCount);
    for (uint32_t i = 0; i < varCount; i++) d.varInits.push_back(d.decodeVarEntry(vars + int(i) * d.varStride()));
}

// A type's declarations: pairs of a var-table slot and flags.
std::vector<VarDecl> Dmb::typeVarDecls(int typeOrd) const {
    std::vector<VarDecl> out;
    if (typeOrd < 0 || size_t(typeOrd) >= types.size()) return out;
    const List l = list(types[size_t(typeOrd)].varInit);
    for (int k = 0; k + 1 < l.size; k += 2) {
        if (l[k] >= varInits.size()) continue;
        out.push_back(VarDecl{int(l[k]), varInits[l[k]].name, uint16_t(l[k + 1])});
    }
    return out;
}

std::vector<Dmb::GlobalVar> Dmb::globalVarList() const {
    std::vector<GlobalVar> out;
    const List l = list(globalVars_);
    for (int k = 0; k + 1 < l.size; k += 2)
        if (l[k] < varInits.size()) out.push_back({l[k], (l[k + 1] & kVarDeclConst) != 0});
    std::stable_sort(out.begin(), out.end(), [&](const GlobalVar& a, const GlobalVar& b) {
        return varInits[a.entry].nameRef < varInits[b.entry].nameRef;
    });
    return out;
}

std::vector<const TypeVar*> Dmb::typeVarInits(int typeOrd) const {
    std::vector<const TypeVar*> out;
    if (typeOrd < 0 || size_t(typeOrd) >= types.size()) return out;
    const List l = list(types[size_t(typeOrd)].varInit);
    for (int i = 0; i + 1 < l.size; i += 2)
        if (l[i] < varInits.size()) out.push_back(&varInits[l[i]]);
    return out;
}

// A type's overrides of vars it did not declare: a var-table slot, a word with the tag and the high bits of the value,
// and the value in one word, or two for a number.
std::vector<TypeVar> Dmb::typeConstOverrides(int typeOrd) const {
    std::vector<TypeVar> out;
    if (typeOrd < 0 || size_t(typeOrd) >= types.size()) return out;
    const List l = list(types[size_t(typeOrd)].constInit);
    for (int i = 0; i + 3 <= l.size;) {
        const uint32_t slot = l[i];
        const uint8_t tag = uint8_t(l[i + 1]);
        const int n = tag == 0x2a ? 4 : 3;
        if (i + n > l.size) break;
        const uint32_t val = tag == 0x2a ? l[i + 2] << 16 | l[i + 3] : l[i + 1] >> 8 << 16 | l[i + 2];
        i += n;
        if (slot >= varInits.size() || varInits[slot].name.empty()) continue;
        TypeVar tv;
        tv.name = varInits[slot].name;
        tv.nameRef = varInits[slot].nameRef;
        tv.tag = tag;
        tv.rawVal = val;
        switch (tag) {
            case 0x00: tv.kind = VarKind::Null; break;
            case 0x2a:
                tv.kind = VarKind::Number;
                tv.num = f32(val);
                break;
            case 0x06:
                tv.kind = VarKind::String;
                tv.strRef = uint16_t(val);
                tv.str = codeString(val);
                break;
            default:
                if (!applyConstTag(&tv, tag, val)) tv.kind = VarKind::Other;
        }
        out.push_back(std::move(tv));
    }
    return out;
}

const Type* Dmb::typeByPath(const std::string& path) const {
    if (!typeIndexDone_) {
        typeIndexDone_ = true;
        for (const Type& t : types) typeIndex_.emplace(typePath(t), &t);  // the first type of a path wins
    }
    auto it = typeIndex_.find(path);
    return it == typeIndex_.end() ? nullptr : it->second;
}

bool Dmb::typeTableTrusted() const { return typeTableTrusted_; }

bool Dmb::hasProcOverride(const std::string& name) const {
    const std::string suffix = "/" + name;
    for (const Proc& p : procs)
        if (p.path.size() >= suffix.size() && p.path.compare(p.path.size() - suffix.size(), suffix.size(), suffix) == 0)
            return true;
    return false;
}

bool Dmb::initThunk(int typeOrd, int* off, int* wordCount) const {
    return typeOrd >= 0 && size_t(typeOrd) < types.size() && procBody(types[size_t(typeOrd)].initThunk, off, wordCount);
}

bool Dmb::globalInit(int* off, int* wordCount) const { return procBody(world.globalInit, off, wordCount); }

const std::set<int>& Dmb::globalSlotsUsedAsList() const {
    std::call_once(globalListOnce_, [&] {
        for (const Proc& p : procs) {
            scanWidth(bytecode(p), p.wordBytes, [&](const InstrView& in) {
                switch (in.op) {
                    case OpAddAssign:
                    case OpSubAssign:
                    case OpOrAssign:
                    case OpAndAssign:
                    case OpXorAssign:
                        if (in.operands.size() >= 2 && in.operands[0] == 0xffdb)
                            globalListSlots_.insert(int(in.operands[1]));
                }
                return true;
            });
        }
    });
    return globalListSlots_;
}

}  // namespace within::dmb
