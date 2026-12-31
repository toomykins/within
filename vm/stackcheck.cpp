// The operand stack of a decoded body. Compiled code never takes more from the stack than it has put there; a damaged
// file's may, and pop() does not look. So each body is followed once, when it is decoded.
#include <algorithm>
#include <array>

#include "opcodes.h"
#include "program.h"

namespace within::vm {

namespace {

struct Effect {
    int16_t pops = -1, pushes = 0;  // pops -1: an opcode without a handler
};

struct Group {
    int16_t pops, pushes;
    std::initializer_list<std::array<uint16_t, 2>> ops;  // first and last of a run
};

// What the handlers with a fixed effect take and leave. An operand that is only read counts as taken and put back.
const Group kGroups[] = {
    {0,
     0,
     {{0x00, 0x00},
      {0x54, 0x55},
      {0x5d, 0x5d},
      {0x66, 0x67},
      {0x84, 0x85},
      {0xae, 0xae},
      {0xba, 0xba},
      {0x142, 0x143},
      {0x15b, 0x15c},
      {0x17e, 0x17e},
      {0x1f2, 0x1f2}}},
    {0,
     1,
     {{0x2c, 0x2c},
      {0x2e, 0x2e},
      {0x33, 0x33},
      {0x36, 0x36},
      {0x50, 0x50},
      {0x53, 0x53},
      {0x60, 0x60},
      {0x62, 0x65},
      {0xd9, 0xd9},
      {0xe9, 0xea},
      {0x13f, 0x13f}}},
    {1,
     0,
     {{0x0c, 0x0d},
      {0x12, 0x17},
      {0x24, 0x25},
      {0x34, 0x34},
      {0x45, 0x4e},
      {0x51, 0x51},
      {0x78, 0x78},
      {0x7a, 0x7a},
      {0x8a, 0x8a},
      {0xa2, 0xa2},
      {0xc7, 0xc7},
      {0xda, 0xda},
      {0x12d, 0x12d},
      {0x149, 0x149},
      {0x15a, 0x15a},
      {0x16c, 0x16d},
      {0x177, 0x177}}},
    {1, 1, {{0x0e, 0x0e},   {0x19, 0x19},   {0x21, 0x22},   {0x28, 0x28},   {0x31, 0x31},   {0x35, 0x35},
            {0x3d, 0x3d},   {0x43, 0x43},   {0x5b, 0x5b},   {0x5f, 0x5f},   {0x68, 0x69},   {0x6d, 0x6d},
            {0x74, 0x77},   {0x81, 0x81},   {0x94, 0x94},   {0x98, 0x98},   {0x9a, 0x9a},   {0x9e, 0xa0},
            {0xa8, 0xa8},   {0xac, 0xac},   {0xaf, 0xaf},   {0xb4, 0xb4},   {0xb7, 0xb9},   {0xbe, 0xbf},
            {0xc2, 0xc5},   {0xc9, 0xc9},   {0xcd, 0xcd},   {0xd0, 0xd3},   {0xd7, 0xd7},   {0xdc, 0xdd},
            {0xe4, 0xe4},   {0xee, 0xf2},   {0xf5, 0xf5},   {0xf7, 0xf7},   {0x108, 0x10a}, {0x128, 0x129},
            {0x138, 0x139}, {0x13b, 0x13b}, {0x144, 0x145}, {0x147, 0x148}, {0x14b, 0x14b}, {0x14d, 0x14d},
            {0x164, 0x164}, {0x166, 0x166}, {0x169, 0x16b}, {0x16e, 0x16e}, {0x173, 0x174}, {0x178, 0x178},
            {0x182, 0x184}, {0x186, 0x186}, {0x188, 0x189}}},
    {1, 2, {{0x13c, 0x13c}}},
    {2,
     0,
     {{0x03, 0x03},
      {0x05, 0x05},
      {0x07, 0x07},
      {0x09, 0x09},
      {0x5c, 0x5c},
      {0x86, 0x86},
      {0x89, 0x89},
      {0x8f, 0x8f},
      {0xaa, 0xaa},
      {0x122, 0x122}}},
    {2, 1, {{0x1b, 0x1f},   {0x23, 0x23},   {0x32, 0x32},   {0x37, 0x3c},   {0x3e, 0x42},   {0x44, 0x44},
            {0x56, 0x57},   {0x59, 0x59},   {0x61, 0x61},   {0x6a, 0x6b},   {0x71, 0x71},   {0x7b, 0x7b},
            {0x7d, 0x80},   {0x82, 0x83},   {0x90, 0x90},   {0x93, 0x93},   {0x95, 0x97},   {0x99, 0x99},
            {0x9b, 0x9b},   {0xad, 0xad},   {0xb0, 0xb0},   {0xbc, 0xbc},   {0xc0, 0xc0},   {0xcb, 0xcb},
            {0xcf, 0xcf},   {0xdb, 0xdb},   {0xe5, 0xe8},   {0xf3, 0xf4},   {0xf6, 0xf6},   {0x107, 0x107},
            {0x114, 0x114}, {0x118, 0x118}, {0x11d, 0x11d}, {0x140, 0x141}, {0x146, 0x146}, {0x14c, 0x14c},
            {0x158, 0x158}, {0x162, 0x163}, {0x167, 0x168}, {0x16f, 0x16f}, {0x176, 0x176}, {0x17d, 0x17d},
            {0x181, 0x181}, {0x185, 0x185}, {0x18a, 0x18a}}},
    {2, 2, {{0xfc, 0xfd}}},
    {3,
     0,
     {{0x08, 0x08},
      {0x27, 0x27},
      {0x7c, 0x7c},
      {0x87, 0x88},
      {0x8b, 0x8b},
      {0x8e, 0x8e},
      {0xab, 0xab},
      {0x10b, 0x10c},
      {0x10e, 0x10f},
      {0x11e, 0x11e},
      {0x121, 0x121},
      {0x127, 0x127}}},
    {3,
     1,
     {{0x5a, 0x5a},
      {0x6e, 0x6e},
      {0x91, 0x92},
      {0xa1, 0xa1},
      {0xbb, 0xbb},
      {0xcc, 0xcc},
      {0xed, 0xed},
      {0x10d, 0x10d},
      {0x117, 0x117},
      {0x134, 0x135},
      {0x14a, 0x14a},
      {0x14e, 0x14e},
      {0x155, 0x156},
      {0x159, 0x159},
      {0x15d, 0x15d},
      {0x175, 0x175},
      {0x187, 0x187},
      {0x18b, 0x18c}}},
    {3, 3, {{0xfe, 0xff}}},
    {4, 0, {{0x8c, 0x8d}, {0x11f, 0x120}, {0x123, 0x123}, {0x126, 0x126}}},
    {4,
     1,
     {{0x6f, 0x70}, {0x113, 0x113}, {0x132, 0x133}, {0x137, 0x137}, {0x14f, 0x150}, {0x153, 0x154}, {0x15f, 0x160}}},
    {5, 0, {{0x124, 0x125}}},
    {5,
     1,
     {{0xc6, 0xc6}, {0xec, 0xec}, {0x130, 0x131}, {0x136, 0x136}, {0x151, 0x152}, {0x157, 0x157}, {0x161, 0x161}}},
    {6, 1, {{0x18, 0x18}, {0xeb, 0xeb}, {0x170, 0x170}}},
};

// Whether the instruction after it can follow.
bool falls(uint16_t op) {
    switch (op) {
        case OP_END:
        case OP_RET:
        case OP_JMP:
        case OP_JMPLOOP:
        case OP_SWITCH:
        case 0x79:
        case 0x7a:
        case 0xb1:
        case 0xc7:
        case 0x12d:
        case 0x12e:
        case 0x12f:
        case kOpUnknown: return false;
        default: return true;
    }
}

}  // namespace

bool stackEffect(const Code& c, const Ins& i, int64_t& pops, int64_t& pushes) {
    static const std::vector<Effect> fixed = [] {
        std::vector<Effect> t(size_t(kOpUnknown) + 1);
        for (const Group& g : kGroups)
            for (const auto& [from, to] : g.ops)
                for (size_t op = from; op <= to; ++op) t[op] = {g.pops, g.pushes};
        return t;
    }();
    constexpr uint32_t kArglist = 0xffff;
    const auto args = [](uint32_t n) { return int64_t(n == kArglist ? 1 : n); };
    pushes = 1;
    switch (i.op) {
        case OP_MEMBERCALLK:
        case OP_MEMBERCALL: pops = args(i.c); return true;
        case OP_CALL: pops = args(i.b); return true;
        case OP_NEW:
        case 0x2b: pops = args(i.a) + 1; return true;
        case 0xb5:
        case 0x116: pops = args(i.a) + 2; return true;
        case OP_SUPERARGS:
        case OP_SELF: pops = args(i.a); return true;
        case OP_FORMAT: pops = args(i.b); return true;
        case OP_OUTPUTFMT:
            pops = args(i.b) + 1;
            pushes = 0;
            return true;
        case OP_NEWLIST:
        case 0x6c:
        case 0x72:
        case 0x73:
        case 0xa5:
        case 0xa6:
        case 0xa7:
        case 0xd4:
        case 0x11b:
        case 0x11c:
        case 0x12a:
        case 0x13a:
        case 0x172:
        case 0x17f:
        case 0x180: pops = i.a; return true;
        case OP_NEWLISTA:
        case 0x17c: pops = int64_t(i.a) * 2; return true;
        case OP_POPN:
            pops = i.a;
            pushes = 0;
            return true;
        case OP_IN:
            pops = i.a == 0xb ? 3 : i.a == 0xc ? 4 : 2;
            pushes = 0;
            return true;
        case OP_SETMODE:
            pops = (i.a == 5 || i.a == 0x14 ? 1 : i.a == 0x13 ? 6 : 2) + (i.b & 0x4000 && !(i.b & 0x1000) ? 1 : 0);
            pushes = 0;
            return true;
        case 0xb1:
            pops = c.tab[i.a];
            pushes = 0;
            return true;
        case 0xc1: pops = i.c & 0x40 ? 5 : 4; return true;
        case OP_AND:
        case OP_OR:
        case 0x13d:  // the value stays when it branches
        case 0x13e:
            pops = 1;
            pushes = 0;
            return true;
        case OP_JMP:
        case OP_JT:
        case OP_JF:
        case OP_JMPLOOP:
        case OP_JTL:
        case OP_JFL:
        case 0x79:
        case 0x12c:
        case 0x12e:
        case 0x12f: pops = pushes = 0; return true;
        default: break;
    }
    const Effect e = i.op < fixed.size() ? fixed[i.op] : Effect{};
    if (e.pops < 0) return false;
    pops = e.pops;
    pushes = e.pushes;
    return true;
}

void checkStack(Code& c) {
    const size_t n = c.ins.size();
    std::vector<int64_t> depth(n, -1);  // the fewest operands an instruction is reached with
    std::vector<uint8_t> lowered(n, 0);
    std::vector<uint32_t> work;
    int64_t most = 0;
    c.regular = !c.defect;
    const auto reach = [&](uint32_t at, int64_t d) {
        most = std::max(most, d);
        if (at < n && depth[at] >= 0 && depth[at] != d) c.regular = false;
        if (at >= n || (depth[at] >= 0 && depth[at] <= d)) return;
        // A loop that takes more than it puts back would lower it a step a round.
        if (depth[at] >= 0 && ++lowered[at] > 8) d = 0;
        depth[at] = d;
        work.push_back(at);
    };
    const auto targets = [&](const Ins& i, int64_t d) {
        const uint32_t* t = c.tab.data() + i.a;
        const auto each = [&](uint32_t count, uint32_t words) {
            for (uint32_t e = 0; e < count; ++e) reach(t[words - 1 + e * words], d);
            t += size_t(count) * words;
        };
        if (i.op == 0xb1 || i.op == 0x79 || i.op == OP_SWITCH) {
            const uint32_t count = *t++;
            if (i.op != 0xb1) reach(*t++, d);
            each(count, i.op == 0xb1 ? 1 : i.op == 0x79 ? 2 : 3);
        } else {
            uint32_t count = *t++;
            each(count, 5);
            count = *t++;
            each(count, 3);
            reach(*t, d);
        }
    };
    reach(0, 0);
    while (!work.empty()) {
        const uint32_t at = work.back();
        work.pop_back();
        Ins& i = c.ins[at];
        int64_t pops = 0, pushes = 0;
        if (!stackEffect(c, i, pops, pushes)) continue;  // no handler: it faults
        if (depth[at] < pops) {
            i = Ins{};
            i.op = kOpUnknown;
            i.aux = kNoOperands;
            c.defect = true;
            c.regular = false;
            continue;
        }
        const int64_t d = depth[at] - pops + pushes;
        most = std::max(most, d);
        switch (i.op) {
            case OP_JZ:
            case OP_JMP:
            case OP_JT:
            case OP_JF:
            case OP_JMPLOOP:
            case OP_JTL:
            case OP_JFL:
            case OP_SPAWN:  // the block starts with a copy of the stack
            case 0x12e:
            case 0x12f:
            case 0x13e: reach(i.a, d); break;
            case OP_AND:
            case OP_OR:
            case 0x13d:
            case 0x12c: reach(i.a, d + 1); break;  // the value, or what a catch block receives
            case OP_FORRANGE:
            case OP_FORSTEP: reach(i.b, d); break;
            case OP_SWITCH:
            case 0x79:
            case 0x7a:
            case 0xb1: targets(i, d); break;
            default: break;
        }
        if (falls(i.op)) reach(at + 1, d);
    }
    c.regular = c.regular && most < 0x10000;
    c.maxStack = c.regular ? static_cast<uint32_t>(most) : 0;
}

}  // namespace within::vm
