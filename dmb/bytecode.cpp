#include "bytecode.h"

#include <cstdio>
#include <unordered_map>

namespace within::dmb {

namespace {
std::array<int8_t, kIsaSize> buildIsa() {
    std::array<int8_t, kIsaSize> t{};
    for (int op :
         {0x001, 0x00f, 0x010, 0x011, 0x01a, 0x025, 0x026, 0x02b, 0x02d, 0x02f, 0x050, 0x058, 0x05e, 0x06c, 0x072,
          0x073, 0x0a5, 0x0a6, 0x0a7, 0x0a9, 0x0b2, 0x0b3, 0x0b5, 0x0c8, 0x0cd, 0x0d4, 0x0d5, 0x0de, 0x0f8, 0x0f9,
          0x0fa, 0x0fb, 0x106, 0x110, 0x115, 0x116, 0x11b, 0x11c, 0x12a, 0x12b, 0x12c, 0x12e, 0x12f, 0x13a, 0x13d,
          0x13e, 0x15d, 0x15e, 0x165, 0x167, 0x168, 0x172, 0x17a, 0x17c, 0x17f, 0x180, 0x084, 0x085})
        t[op] = 1;
    for (int op : {0x002, 0x004, 0x030, 0x052, 0x00d}) t[op] = 2;
    for (int op : {0x0c1, 0x0c6}) t[op] = 3;
    for (int op : {0x033, 0x034, 0x035, 0x045, 0x046, 0x047, 0x048, 0x049, 0x04a, 0x04b, 0x04c, 0x04d, 0x04e, 0x062,
                   0x063, 0x064, 0x065, 0x066, 0x067, 0x0e0, 0x0e1, 0x0e2, 0x0e3, 0x105, 0x119, 0x15a, 0x177, 0x17e})
        t[op] = wVarRef;
    t[0x111] = 0;
    t[0x112] = 0;
    t[0x029] = wMember;
    t[0x02a] = wMember;
    t[0x060] = wPushK;
    t[0x0ce] = wPushK;
    t[0x0b1] = wPickProb;
    t[0x0df] = wVarRefCount;
    t[0x0fd] = wForRange;
    t[0x0ff] = wForRange;
    t[0x078] = wSwitch;
    t[0x079] = wPick;
    t[0x07a] = wVSwitch;
    return t;
}

const std::unordered_map<uint16_t, const char*>& mnemonics() {
    static const std::unordered_map<uint16_t, const char*> m = {
        {0x000, "END"},
        {0x003, "OUTPUT"},
        {0x00d, "JZ"},
        {0x00e, "NOT"},
        {0x012, "RET"},
        {0x030, "CALL"},
        {0x033, "PUSHVAR"},
        {0x034, "SETVAR"},
        {0x036, "EQ.b"},
        {0x037, "EQ.a"},
        {0x039, "LT"},
        {0x03a, "GT"},
        {0x03d, "NEG"},
        {0x03e, "ADD"},
        {0x03f, "SUB"},
        {0x040, "MUL"},
        {0x041, "DIV"},
        {0x050, "PUSHI16"},
        {0x051, "EQ.m"},
        {0x060, "PUSHK"},
        {0x066, "INC"},
        {0x0b3, "AND"},
        {0x0f8, "JMP"},
        {0x002, "FORMAT"},
        {0x00f, "JMP"},
        {0x010, "JT"},
        {0x011, "JF"},
        {0x01a, "NEWLIST"},
        {0x019, "NEWLISTN"},
        {0x023, "RAND"},
        {0x024, "SLEEP"},
        {0x025, "SPAWN"},
        {0x031, "LOG"},
        {0x032, "LOG2"},
        {0x035, "SETVARK"},
        {0x02b, "CALLNAME"},
        {0x03b, "LE"},
        {0x03c, "GE"},
        {0x042, "MOD"},
        {0x043, "ROUND"},
        {0x045, "ADDA"},
        {0x046, "SUBA"},
        {0x047, "MULA"},
        {0x048, "DIVA"},
        {0x049, "MODA"},
        {0x04a, "ANDA"},
        {0x04b, "ORA"},
        {0x04c, "XORA"},
        {0x04d, "SHLA"},
        {0x04e, "SHRA"},
        {0x056, "NUM2TEXT2"},
        {0x05f, "ROLL"},
        {0x057, "ROLL2"},
        {0x09b, "FCOPY"},
        {0x12d, "THROW"},
        {0x062, "PREINC"},
        {0x063, "POSTINC"},
        {0x064, "PREDEC"},
        {0x065, "POSTDEC"},
        {0x067, "DEC"},
        {0x068, "ABS"},
        {0x069, "SQRT"},
        {0x06a, "POW"},
        {0x06c, "ADDTEXT"},
        {0x06d, "LENGTH"},
        {0x05b, "LOCATE"},
        {0x06e, "COPYTEXT"},
        {0x06f, "FINDTEXT"},
        {0x070, "FINDTEXTEX"},
        {0x071, "SWCASE"},
        {0x072, "SORTTEXT"},
        {0x073, "SORTTEXTEX"},
        {0x074, "UPPERTEXT"},
        {0x075, "LOWERTEXT"},
        {0x132, "FINDLASTTEXT"},
        {0x133, "FINDLASTTEXTEX"},
        {0x134, "SPANTEXT"},
        {0x135, "NONSPANTEXT"},
        {0x140, "EQUIV"},
        {0x141, "NEQUIV"},
        {0x14c, "TEXT2ASCIICHAR"},
        {0x14d, "LENGTHCHAR"},
        {0x155, "SPANTEXTCHAR"},
        {0x158, "TEXT2NUMR"},
        {0x159, "NUM2TEXT3"},
        {0x16e, "TRIMTEXT"},
        {0x14b, "SHA1"},
        {0x15f, "SPLICETEXT"},
        {0x076, "TEXT2NUM"},
        {0x0db, "TEXT2ASCII"},
        {0x077, "NUM2TEXT"},
        {0x07b, "LGET"},
        {0x07c, "LSET"},
        {0x0a8, "CKEY"},
        {0x078, "SWITCH"},
        {0x079, "PICK"},
        {0x07a, "VSWITCH"},
        {0x0b1, "PICKPROB"},
        {0x0b2, "OR"},
        {0x182, "SIN"},
        {0x183, "COS"},
        {0x0c4, "ARCSIN"},
        {0x0c5, "ARCCOS"},
        {0x0c8, "NEWLISTA"},
        {0x17c, "NEWALIST"},
        {0x0cd, "CALL1C"},
        {0x001, "NEW"},
        {0x0cf, "NEWVAR"},
        {0x00c, "DEL"},
        {0x0f7, "FEXISTS"},
        {0x169, "CEIL"},
        {0x16b, "FRACT"},
        {0x0d7, "FCOPYRSC"},
        {0x0e4, "ISFILE"},
        {0x0f9, "JTL"},
        {0x0fa, "JFL"},
        {0x0fb, "POPN"},
        {0x0fd, "FORRANGE"},
        {0x0ff, "FORSTEP"},
        {0x12c, "SCOPE"},
        {0x12e, "BREAK"},
        {0x12f, "CONTINUE"},
        {0x130, "REPLACETEXT"},
        {0x131, "REPLACETEXTEX"},
        {0x13d, "NULLCOND"},
        {0x13e, "NULLCONDASSIGN"},
        {0x13c, "DUP"},
        {0x13f, "ASSIGNRES"},
        {0x128, "ANIMATE"},
        {0x13b, "FILTER"},
        {0x12a, "MATRIX"},
        {0x0d3, "IMAGE"},
        {0x061, "IMAGE2"},
        {0x0d4, "IMAGEN"},
        {0x0e9, "DBNEWCON"},
        {0x0ea, "DBNEWQUERY"},
        {0x0eb, "DBCONNECT"},
        {0x0ec, "DBEXECUTE"},
        {0x0ed, "DBNEXTROW"},
        {0x0ee, "DBERRORMSG"},
        {0x0ef, "DBCLOSE"},
        {0x0f0, "DBISCONNECTED"},
        {0x0f1, "DBROWSAFFECTED"},
        {0x0f2, "DBROWCOUNT"},
        {0x0f3, "DBQUOTE"},
        {0x0f4, "DBCOLUMNS"},
        {0x184, "TAN"},
        {0x146, "ARCTAN"},
        {0x14e, "COPYTEXTCHAR"},
        {0x139, "JSONDECODE"},
        {0x176, "MODF"},
        {0x02a, "MEMBERCALL"},
        {0x029, "MEMBERCALLK"},
        {0x162, "RGB2NUM"},
        {0x084, "DBGFILE"},
        {0x085, "DBGLINE"},
    };
    return m;
}
}  // namespace

const std::array<int8_t, kIsaSize>& isaWords() {
    static const auto t = buildIsa();
    return t;
}

std::string mnemonic(uint16_t op) {
    if (op == OpNativeProcRef) return "NATIVEPROC";
    auto& m = mnemonics();
    if (auto it = m.find(op); it != m.end()) return it->second;
    char b[16];
    std::snprintf(b, sizeof b, "OP_%03x", op);
    return b;
}

bool isTentative(uint16_t op) {
    switch (op) {
        case 0x035:
        case 0x05f:
        case 0x062:
        case 0x063:
        case 0x064:
        case 0x065:
        case 0x067:
        case 0x0cf:
        case 0x0fd:
        case 0x0ff:
        case 0x03b: return true;
    }
    return false;
}

std::vector<Instr> disassemble(Bytes bc, int wordBytes) {
    std::vector<Instr> out;
    scanWidth(bc, wordBytes, [&](const InstrView& v) {
        out.push_back(Instr{v.pc, v.op, v.unknown, v.tentative, {v.operands.begin(), v.operands.end()}});
        return true;
    });
    return out;
}

int maxLocalSlot(Bytes bc, int wordBytes) {
    int mx = -1;
    scanWidth(bc, wordBytes, [&](const InstrView& v) {
        if ((v.op == OpPushVar || v.op == OpSetVar || v.op == OpInc) && v.operands.size() == 2 &&
            v.operands[0] == kVarBaseLocal) {
            int idx = static_cast<int>(v.operands[1]);
            if (idx > mx) mx = idx;
        }
        return true;
    });
    return mx;
}

bool bodyWellFormed(Bytes bc, int wordBytes) {
    int n = 0;
    uint16_t last = 0;
    bool unk = false;
    scanWidth(bc, wordBytes, [&](const InstrView& v) {
        n++;
        last = v.op;
        if (v.unknown) {
            unk = true;
            return false;
        }
        return true;
    });
    return n > 0 && !unk && last == OpEnd;
}

int instrCount(Bytes bc, int wordBytes, int limit) {
    int n = 0;
    scanWidth(bc, wordBytes, [&](const InstrView&) { return ++n < limit; });
    return n;
}

bool bodyHasOp(Bytes bc, int wordBytes, uint16_t op) {
    bool found = false;
    scanWidth(bc, wordBytes, [&](const InstrView& v) {
        if (v.op == op) {
            found = true;
            return false;
        }
        return true;
    });
    return found;
}

}  // namespace within::dmb
