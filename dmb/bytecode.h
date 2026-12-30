#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace within::dmb {

using Bytes = std::span<const uint8_t>;

constexpr uint16_t OpEnd = 0x0000;
constexpr uint16_t OpOutput = 0x0003;
constexpr uint16_t OpReturn = 0x0012;
constexpr uint16_t OpPushI16 = 0x0050;
constexpr uint16_t OpAddAssign = 0x0045;
constexpr uint16_t OpSubAssign = 0x0046;
constexpr uint16_t OpAndAssign = 0x004a;
constexpr uint16_t OpOrAssign = 0x004b;
constexpr uint16_t OpXorAssign = 0x004c;
constexpr uint16_t OpDbgLine = 0x0085;
constexpr uint16_t OpPushVar = 0x0033;
constexpr uint16_t OpSetVar = 0x0034;
constexpr uint16_t OpPushK = 0x0060;
constexpr uint16_t OpInc = 0x0066;
constexpr uint16_t OpDbgFile = 0x0084;
constexpr uint16_t OpNativeProcRef = 0x7d01;
constexpr uint16_t OpStmtMark01f2 = 0x01f2;

constexpr uint32_t kConstTagNumber = 0x002a;
constexpr uint32_t kVarBaseLocal = 0xffda;
constexpr uint32_t kFirstVarRefBase = 0xffcd;
constexpr uint32_t kLastVarRefBase = 0xfff1;
constexpr int kIsaSize = 0x18d;

// Negative framing classes: operand lists of variable width.
enum : int8_t {
    wVarRef = -1,
    wVariable = -2,
    wMember = -3,
    wPushK = -4,
    wPickProb = -5,
    wVarRefCount = -6,
    wForRange = -7,
    wSwitch = -8,
    wPick = -9,
    wVSwitch = -10,
};

const std::array<int8_t, kIsaSize>& isaWords();

// Display name; "" never returned (unnamed opcodes render OP_xxx).
std::string mnemonic(uint16_t op);
bool isTentative(uint16_t op);

struct InstrView {
    int pc;
    uint16_t op;
    bool unknown;
    bool tentative;
    std::span<const uint32_t> operands;  // valid only during the callback
};

struct Instr {
    int pc = 0;
    uint16_t op = 0;
    bool unknown = false;
    bool tentative = false;
    std::vector<uint32_t> operands;
};

namespace detail {
inline bool isBareFieldRef(uint32_t w) { return w < kFirstVarRefBase || w > kLastVarRefBase; }
inline bool isCompoundAssignOp(uint16_t op) {
    return (op >= 0x45 && op <= 0x4e) || (op >= 0x62 && op <= 0x67) || op == 0x33 || op == 0x34 || op == 0x35 ||
           op == 0x15a || op == 0x177;
}

template <class R>
int varRefWords(R& read, int64_t i, int64_t words, bool wide);
template <class R>
int fieldDescWords(R& read, int64_t j, int64_t words, bool wide);

template <class R>
int memberRecvWords(R& read, int64_t i, int64_t words, bool wide) {
    if (i < 0 || i >= words) return 0;
    switch (read(i)) {
        case 0xffde:
        case 0xffdf:
        case 0xffe0: return 1;
    }
    return varRefWords(read, i, words, wide);
}

template <class R>
int varRefWords(R& read, int64_t i, int64_t words, bool wide) {
    if (i < 0 || i >= words) return 0;
    switch (read(i)) {
        case 0xffcd:
        case 0xffce:
        case 0xffcf:
        case 0xffd0:
        case 0xffd8:
        case 0xffe1:
        case 0xffe3:
        case 0xffe4:
        case 0xffe5:
        case 0xffe6:
        case 0xfff0:
        case 0xfff1: return 1;
        case 0xffe7: {
            if (int sub = varRefWords(read, i + 1, words, wide)) return 1 + sub;
            if (i + 1 < words && isBareFieldRef(read(i + 1))) return 2;
            return 1;
        }
        case 0xffd9:
        case 0xffda:
        case 0xffdb: return 2;
        case 0xffe8: {
            if (int sub = varRefWords(read, i + 1, words, wide)) return 1 + sub;
            if (i + 1 < words && isBareFieldRef(read(i + 1))) return 2;
            return 0;
        }
        case 0xffef:
        case 0xffd5: {
            if (int sub = varRefWords(read, i + 1, words, wide)) return 1 + sub;
            if (i + 1 < words && isBareFieldRef(read(i + 1))) return 2;
            return 0;
        }
        case 0xffdd: return 1;
        case 0xffde:
        case 0xffdf:
        case 0xffe0: return 3;
        case 0xffdc: {
            int sub = varRefWords(read, i + 1, words, wide);
            if (sub == 0 && i + 1 < words && isBareFieldRef(read(i + 1))) sub = 1;
            if (sub == 0) return 0;
            int fd = fieldDescWords(read, i + 1 + sub, words, wide);
            if (fd == 0) return 0;
            return 1 + sub + fd;
        }
        default: return 0;
    }
}

template <class R>
int fieldDescWords(R& read, int64_t j, int64_t words, bool wide) {
    if (j < 0 || j >= words) return 0;
    uint32_t w = read(j);
    if (w == 0xffe7 || w == 0xffe8 || w == 0xffef) {
        if (j + 1 >= words) return 0;
        return 2;
    }
    if (w == 0xffd5) return varRefWords(read, j, words, wide);  // `*x.p`: the dereference comes after the receiver
    if (w == 0xffdc) {
        int slot = 1;
        if (int n = varRefWords(read, j + 1, words, wide)) slot = n;
        int inner = fieldDescWords(read, j + 1 + slot, words, wide);
        if (inner == 0) return 0;
        return 1 + slot + inner;
    }
    return 1;
}

template <class R>
bool switchTableWords(R& read, int64_t i, int64_t words, bool withDefault, int64_t* out) {
    if (i >= words) return false;
    int64_t count = read(i);
    if (count < 0 || i + 1 + count > words) return false;
    int64_t pc = i + 1;
    for (int64_t e = 0; e < count; e++) {
        if (pc >= words) return false;
        int payload = (read(pc) & 0xff) == kConstTagNumber ? 2 : 1;
        pc += 1 + payload + 1;
        if (pc > words) return false;
    }
    if (withDefault) {
        if (pc >= words) return false;
        pc++;
    }
    *out = pc - i;
    return true;
}

template <class R>
bool vswitchTableWords(R& read, int64_t i, int64_t words, int64_t* out) {
    if (i >= words) return false;
    int64_t pc = i;
    auto constOK = [&]() {
        if (pc >= words) return false;
        int payload = (read(pc) & 0xff) == kConstTagNumber ? 2 : 1;
        pc += 1 + payload;
        return pc <= words;
    };
    int64_t nRanges = read(pc);
    pc++;
    for (int64_t e = 0; e < nRanges; e++) {
        if (!constOK() || !constOK()) return false;
        if (pc >= words) return false;
        pc++;
    }
    if (pc >= words) return false;
    int64_t nValues = read(pc);
    pc++;
    for (int64_t e = 0; e < nValues; e++) {
        if (!constOK()) return false;
        if (pc >= words) return false;
        pc++;
    }
    if (pc >= words) return false;
    pc++;
    *out = pc - i;
    return true;
}
}  // namespace detail

// Frames bc (wordBytes 2 or 4) and calls fn(InstrView) per instruction until fn returns false.
template <class F>
void scanWidth(Bytes bc, int wordBytes, F&& fn) {
    using namespace detail;
    if (wordBytes != 4) wordBytes = 2;
    const int64_t words = static_cast<int64_t>(bc.size()) / wordBytes;
    const bool wide = wordBytes == 4;
    auto read = [&](int64_t i) -> uint32_t {
        const uint8_t* p = bc.data() + i * wordBytes;
        if (wordBytes == 4) return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        return uint32_t(p[0]) | uint32_t(p[1]) << 8;
    };
    const auto& isa = isaWords();
    uint32_t opbuf[8];
    std::vector<uint32_t> big;
    auto ops = [&](int64_t i, int64_t n) -> std::span<const uint32_t> {
        if (n > 8) {
            big.resize(static_cast<size_t>(n));
            for (int64_t k = 0; k < n; k++) big[static_cast<size_t>(k)] = read(i + k);
            return {big.data(), big.size()};
        }
        for (int64_t k = 0; k < n; k++) opbuf[k] = read(i + k);
        return {opbuf, static_cast<size_t>(n)};
    };
    for (int64_t pc = 0; pc < words;) {
        uint16_t op = static_cast<uint16_t>(read(pc));
        const int start = static_cast<int>(pc);
        pc++;
        auto unk = [&]() { return fn(InstrView{start, op, true, false, {}}); };
        auto emit = [&](std::span<const uint32_t> o, bool tent) { return fn(InstrView{start, op, false, tent, o}); };

        if (op == OpNativeProcRef) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            opbuf[0] = read(pc);
            if (!emit({opbuf, 1}, false)) return;
            pc++;
            continue;
        }
        if (op == OpStmtMark01f2) {
            if (!emit({}, false)) return;
            continue;
        }
        if (op >= kIsaSize) {
            if (!unk()) return;
            continue;
        }
        const int w = isa[op];
        if (w == wPushK) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            uint32_t tag = read(pc);
            int payload = (tag & 0xff) == kConstTagNumber ? 2 : 1;
            if (pc + 1 + payload > words) {
                if (!unk()) return;
                continue;
            }
            opbuf[0] = tag;
            for (int k = 0; k < payload; k++) opbuf[1 + k] = read(pc + 1 + k);
            if (!emit({opbuf, static_cast<size_t>(1 + payload)}, false)) return;
            pc += 1 + payload;
        } else if (w == wVarRef) {
            int n = varRefWords(read, pc, words, wide);
            if (n == 0 && isCompoundAssignOp(op) && pc < words && isBareFieldRef(read(pc)) &&
                (pc + 1 >= words || int(read(pc + 1)) < kIsaSize))
                n = 1;
            if (n == 0 || pc + n > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, n), isTentative(op))) return;
            pc += n;
        } else if (w == wVarRefCount) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            int sub = varRefWords(read, pc + 1, words, wide);
            if (sub == 0 || pc + 1 + sub > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, 1 + sub), false)) return;
            pc += 1 + sub;
        } else if (w == wForRange) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            int sub = varRefWords(read, pc + 1, words, wide);
            if (sub == 0 || pc + 1 + sub > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, 1 + sub), isTentative(op))) return;
            pc += 1 + sub;
        } else if (w == wMember) {
            int n = memberRecvWords(read, pc, words, wide);
            if (n == 0 || pc + n + 2 > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, n + 2), false)) return;
            pc += n + 2;
        } else if (w == wPickProb) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            int64_t n = read(pc);
            if (pc + 1 + n > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, 1 + n), false)) return;
            pc += 1 + n;
        } else if (w == wPick) {
            if (pc >= words) {
                if (!unk()) return;
                continue;
            }
            int64_t count = read(pc);
            int64_t n = 1 + 2 * count + 1;
            if (count < 0 || pc + n > words) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, n), false)) return;
            pc += n;
        } else if (w == wSwitch) {
            int64_t n;
            if (!switchTableWords(read, pc, words, true, &n)) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, n), false)) return;
            pc += n;
        } else if (w == wVSwitch) {
            int64_t n;
            if (!vswitchTableWords(read, pc, words, &n)) {
                if (!unk()) return;
                continue;
            }
            if (!emit(ops(pc, n), false)) return;
            pc += n;
        } else if (w == wVariable) {
            if (!unk()) return;
        } else if (w >= 0) {
            int n = w;
            if (pc + n > words) {
                if (!unk()) return;
                continue;
            }
            std::span<const uint32_t> o;
            if (n > 0) o = ops(pc, n);
            if (!emit(o, isTentative(op))) return;
            pc += n;
        } else {
            if (!unk()) return;
        }
    }
}

std::vector<Instr> disassemble(Bytes bc, int wordBytes);

// Var-ref base tags: the 0xffxx block a variable reference opens with (read side / write side).
constexpr bool isVarRefBaseTag(uint32_t w) { return w >= kFirstVarRefBase && w <= kLastVarRefBase; }
constexpr bool isVarRefBaseTagWrite(uint32_t w) { return w >= kFirstVarRefBase && w <= 0xffef; }

// Highest local slot (base 0xffda) touched by PUSHVAR/SETVAR/INC, or -1.
int maxLocalSlot(Bytes bc, int wordBytes);
// true if the body has at least one instruction, ends in END and has no Unknown.
bool bodyWellFormed(Bytes bc, int wordBytes);
// Number of instructions, stopping the count at limit.
int instrCount(Bytes bc, int wordBytes, int limit);
bool bodyHasOp(Bytes bc, int wordBytes, uint16_t op);

}  // namespace within::dmb
