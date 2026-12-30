// Prefabs: types with vars set on them in the map editor or in `new /T{var = val}`.
#include <cstring>

#include "loader.h"

namespace within::dmb {

namespace {
constexpr uint32_t kConstTagNull = 0x00, kConstTagString = 0x06;

float f32(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

// Whether the code only sets vars of src to numbers, texts and null.
bool setsPlainValues(Bytes code, int wordBytes) {
    bool plain = true;
    scanWidth(code, wordBytes, [&](const InstrView& in) {
        const uint32_t tag = in.op == OpPushK && !in.operands.empty() ? in.operands[0] & 0xff : 0;
        const bool push =
            in.op == OpPushI16 ||
            (in.op == OpPushK && (tag == kConstTagNull || tag == kConstTagString || tag == kConstTagNumber));
        const bool set =
            in.op == OpSetVar && in.operands.size() == 3 && in.operands[0] == 0xffdc && in.operands[1] == 0xffce;
        plain = !in.unknown && (push || set || in.op == OpEnd || in.op == OpDbgFile || in.op == OpDbgLine);
        return plain;
    });
    return plain;
}
}  // namespace

std::vector<TypeVar> Dmb::decodeOverrideInstrs(const std::vector<Instr>& instrs) const {
    std::vector<TypeVar> out;
    TypeVar last;
    bool havePush = false;
    for (const Instr& in : instrs) {
        switch (in.op) {
            case OpPushI16:
                last = TypeVar();
                last.kind = VarKind::Number;
                last.tag = 0x2a;
                havePush = true;
                if (in.operands.size() == 1) {
                    last.num = float(in.operands[0]);
                    last.rawVal = in.operands[0];
                }
                break;
            case OpPushK:
                last = TypeVar();
                last.kind = VarKind::Other;
                havePush = true;
                if (!in.operands.empty()) {
                    last.tag = uint8_t(in.operands[0] & 0xff);
                    if (last.tag == kConstTagString && in.operands.size() == 2) {
                        const int64_t id = int64_t(in.operands[0] >> 8 << 16 | in.operands[1]);
                        last.kind = VarKind::String;
                        last.strRef = uint16_t(id);
                        last.str = codeString(id);
                    } else if (last.tag == kConstTagNumber && in.operands.size() == 3) {
                        last.kind = VarKind::Number;
                        last.rawVal = in.operands[1] << 16 | in.operands[2];
                        last.num = f32(last.rawVal);
                    } else if (last.tag == kConstTagNull) {
                        last.kind = VarKind::Null;
                    }
                }
                break;
            case OpSetVar: {
                if (!havePush || in.operands.size() != 3) break;
                TypeVar v = last;
                v.nameRef = in.operands[2];
                v.name = codeString(v.nameRef);
                out.push_back(std::move(v));
                havePush = false;
                break;
            }
        }
    }
    return out;
}

void Loader::loadPrefabs() {
    Reader r(d.raw_, prefabs, d.wide);
    d.map.protos.resize(prefabCount);
    for (MapPopEntry& e : d.map.protos) {
        e.tag = r.u8();
        e.typeOrd = r.u32();
        e.overrideRef = r.ref();
        e.isOverride = e.overrideRef != kNone;
        if (e.tag == 0x08)
            e.global = e.typeOrd < d.mobEnum_.size() ? d.mobEnum_[e.typeOrd] : -1;
        else
            e.global = int(e.typeOrd);
        if (e.global < 0 || size_t(e.global) >= d.types.size()) e.global = -1;
        int off, words;
        if (!e.isOverride || !d.procBody(e.overrideRef, &off, &words)) continue;
        const Bytes code = d.raw_.subspan(size_t(off), size_t(words) * size_t(d.listWordBytes()));
        if (setsPlainValues(code, d.listWordBytes()))
            e.overrideVars = d.decodeOverrideInstrs(disassemble(code, d.listWordBytes()));
        else
            e.thunkOff = off, e.thunkWc = words;
    }
}

}  // namespace within::dmb
