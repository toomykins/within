// Helpers shared by the opcode families.
#pragma once

#include <cstdint>

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "interp.h"

namespace within::vm {

enum ArithKind { AK_ADD, AK_SUB, AK_MUL, AK_DIV, AK_MOD, AK_POW, AK_SHL, AK_SHR, AK_AND, AK_OR, AK_XOR, AK_FMOD };

Status arith(Interp& in, Frame& f, ArithKind k, const Value& a, const Value& b, bool compound, Value& out);

// Relational operators (<, >, <=, >=), dispatched on the right operand.
Status relational(Interp& in, Frame& f, uint16_t op, const Value& a, const Value& b, Value& out);
// a op b where a's type defines op (`<`, `>`, `<=`, `>=`, `<=>`), its negation or `<=>`; false when it does not.
bool orderOperator(Interp& in, uint16_t op, const Value& a, const Value& b, Value& out);

// DM's ckey(): lower case, and only letters, digits and @.
std::string ckeyOf(std::string_view s);

// float -> integer the way x86 does it, out-of-range values included.
int32_t toI32(float f);
int64_t toI64(double d);
int32_t modOperand(float v);
uint32_t mask24(float f);

// 1-based DM list index -> 0-based, or -1 when it is not a valid position (not an integer in range).
Status listIndex(Interp& in, Frame& f, List* l, const Value& idx, int64_t& pos, bool forWrite);
void alistSet(List* l, const Value& key,
              Value val);  // L[key] = val on an alist: a new key goes in at its ordered place

inline Value boolv(bool b) { return Value::number(b ? 1.0f : 0.0f); }
inline Value nullv() { return Value(); }
inline float numOf(const Value& v) { return v.isNumber() ? v.num() : 0.0f; }

// A Value for a decoded constant: takes its own reference, since the instruction keeps the bits.
inline Value constant(uint64_t k) {
    Value t = Value::fromBits(k);
    Value v(t);
    t.releaseBits();
    return v;
}

// `L op= x` for the list forms; cur is the list and is stored back by the caller.
Status listCompound(Interp& in, Frame& f, uint16_t op, const Value& cur, const Value& rhs);
// `L + x`, `L - x`: a new list.
Status listBinary(Interp& in, Frame& f, uint16_t op, const Value& l, const Value& rhs, Value& out);
// Built-in list member procs (Add, Remove, Find, Copy, Cut, Insert, Swap, Join...). handled=false when the
// name is not one of them.
Status listMethod(Interp& in, Frame& f, const DmString* name, const Value& l, std::vector<Value>& args, Value& out,
                  bool& handled);
// params2list(text): a new list.
Value paramsToList(Interp& in, std::string_view text);
// The entries [from, to) that Cut(Start, End) and Splice take out. With entries to put in, Splice reads its range
// loosely: a negative position counts from the end, one past the end is the end, and the two may be swapped.
struct ListRange {
    uint32_t from = 0, to = 0;
};
Status spliceRange(Interp& in, Frame& f, int64_t len, const std::vector<Value>& args, bool loose, ListRange& out);
// `contents` (contents.cpp).
Status contentsAdd(Interp& in, Frame& f, Atom* owner, const std::vector<Value>& vs);
void contentsRemove(Interp& in, const Atom* owner, const std::vector<Value>& vs);
Status contentsCompound(Interp& in, Frame& f, uint16_t op, const Value& cur, const Value& rhs);
Status contentsAssign(Interp& in, Frame& f, Atom* a, const Value& v);
Status contentsResize(Interp& in, Frame& f, List* l, double n);
Status contentsMethod(Interp& in, Frame& f, std::string_view n, const Value& l, const std::vector<Value>& args,
                      Value& out, bool& handled);
Status outputTo(Interp& in, Frame& f, const Value& recv, const Value& v);  // `recv << v`
bool isLogTarget(Interp& in, const Value& v);                              // world.log or a file
Status verbsAdd(Interp& in, Frame& f, List* l, const Value& v);            // `verbs` (verblist.cpp)
Status newVerb(Interp& in, Frame& f, const Value& path, const Value& loc, const Value& name, const Value& desc);
// /regex (regexops.cpp). Start/End arguments as findtext reads them (omitted is 1 / 0, passed by the caller).
bool isRegexValue(Interp& in, const Value& v);
int64_t regexStartArg(const Value& v);
int64_t regexEndArg(const Value& v);
Status regexConstruct(Interp& in, Frame& f, const Value& obj, const Value& pat, const Value& flags,
                      const std::vector<Value>* newArgs = nullptr);
Status regexProc(Interp& in, Frame& f, const std::vector<Value>& a, Value& out);
Status regexMethod(Interp& in, Frame& f, const Value& recv, std::string name, std::vector<Value>& args, Value& out,
                   bool& handled);
Status regexFindText(Interp& in, Frame& f, const Value& hay, const Value& rx, int64_t start, int64_t end, bool chars,
                     Value& out);
ProcInfo* procNamed(Interp& in, const Value& rep);  // a replacement that is a proc path, which is called
Status regexReplaceText(Interp& in, Frame& f, const Value& hay, const Value& rx, const Value& rep, int64_t start,
                        int64_t end, bool chars, Value& out);
Status regexSplitText(Interp& in, Frame& f, const std::string& text, const Value& rx, int64_t start, int64_t end,
                      bool include, Value& out);
// Registers the handler for a group of opcodes.
void reg(uint16_t op, OpFn fn, const char* name);

// The map-facing lists (ops_atom.cpp). kind: 0 view, 1 oview, 2 range, 3 orange, 4 viewers, 5 oviewers,
// 6 hearers, 7 ohearers; (a, b) are the distance and centre in either order.
// Adds what a loop over one visits: the kinds in its class mask (0: all). `typed`: for a loop over objs or mobs only.
Status viewLoop(Interp& in, Frame& f, int kind, const Value& a, const Value& b, uint32_t mask, bool typed,
                std::vector<Value>& items);
// block() of two corner atoms (six == nullptr) or six coordinates.
Value blockList(Interp& in, const Value* v, int n);

// recv.name(args) for a user proc, a built-in list or datum proc, or an atom's native proc. `byText` is
// call(obj, "name"): the name is matched as Program::findCallable does and reported as it was given.
Status callMember(Interp& in, Frame& f, Value recv, const DmString* name, std::vector<Value>& args, const Value& spread,
                  bool byText = false);
// call("/proc/name")(args)
Status callGlobal(Interp& in, Frame& f, const Value& name, std::vector<Value>& args, const Value& spread);
std::string labelOf(Interp& in, const Value& v);  // as the text functions read it: an atom with its article
Status callProc(Interp& in, Frame& f, ProcInfo* p, const Value& src, std::vector<Value>& args);
// Marks what st says was begun, or callDetached() began, as called by name (FF_BYNAME). Set nextByName before the call.
Status begunByName(Interp& in, Frame& f, Status st);
// The same for a proc the caller does not wait for, whatever its `waitfor` says.
Status callNoWait(Interp& in, Frame& f, ProcInfo* p, const Value& src, std::vector<Value>& args);
Status bindNamed(Interp& in, Frame& f, ProcInfo* p, std::vector<Value>& args, const Value& spread);
std::vector<Value> takeArgs(Frame& f, uint32_t argc, Value* spread);
// The built-in value types (builtins.cpp).
Status builtinMethod(Interp& in, Frame& f, const Value& recv, const DmString* name, std::vector<Value>& args,
                     Value& out, bool& handled);
Status builtinConstruct(Interp& in, Frame& f, int type, const Value& obj, const std::vector<Value>& pos,
                        const std::vector<std::pair<std::string, Value>>& named);
bool isBuiltinType(Interp& in, int type);
bool typeMatches(Interp& in, const Value& v, const Value& t);  // istype(v, t)
// The appearance vars and what copies them (builtins.cpp).
using Aff = std::array<float, 6>;
bool isMatrix(Interp& in, const Value& v);
Aff affOf(Interp& in, const Value& m);
void setVisual(Interp& in, const Value& obj, const char* name, Value v);
const std::vector<const DmString*>& lookVarNames(Interp& in);
void imageDefaults(Interp& in, const Value& o);
void putAppearanceVar(Interp& in, Datum* d, const DmString* name, const Value& v);
Status callNew(Interp& in, Frame& f, int t, Value obj, std::vector<Value>& args, const Value& spread,
               bool waits = true);
Status imageNewArgs(Interp& in, Frame& f, const std::vector<Value>& pos,
                    const std::vector<std::pair<std::string, Value>>& named, bool listed, std::vector<Value>& args);
bool isMutableAppearance(Interp& in, const Datum* d);
void copyAppearanceSource(Interp& in, const Value& obj, const Value& src);
bool isAppearanceSource(Interp& in, const Value& v);
// visual.cpp: what assigning a visual var of an atom, image or mutable_appearance stores. visualVarKind is 0 for any
// other var. coerceVisual turns v into it and returns false when the write leaves the var alone; without an Interp it
// serves compiled values. A colour's alpha is textAlpha's, -1 when it names none.
enum VisualFamily : uint8_t { kVisNone, kVisMovable, kVisFixed, kVisImage, kVisMutable };
int visualVarKind(std::string_view name);
bool coerceVisual(Interp* in, Heap& heap, int kind, uint8_t family, Value& v);
int textAlpha(const Value& color);
enum class ColorKind : uint8_t { None, Scalar, Matrix };
ColorKind colorOfList(const List& l, float alpha, float (&m)[20], int& newAlpha);
// A transform as the atom keeps it: its own copy of a /matrix, or the matrix a list of six numbers gives; null
// (identity) for anything else.
Value transformStored(Interp& in, const Value& v);
bool matrixArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out, Status& st);
// /pixloc (pixloc.cpp).
struct PixelSpot {
    Atom* turf = nullptr;
    float stepX = 0, stepY = 0;
    bool offMap = false;  // its box reaches past the edge
};
constexpr int kSouthwest = 10;
bool isPixloc(Interp& in, const Value& v);
Value makePixloc(Interp& in, float x, float y, float z);
void pixlocXYZ(Interp& in, const Value& v, float (&c)[3]);
std::string pixlocText(Interp& in, const Value& v);
Status pixlocConstruct(Interp& in, Frame& f, const std::vector<Value>& a, Value& out);
bool pixlocGet(Interp& in, const Value& v, std::string_view name, Value& out);
bool pixlocSet(Interp& in, Frame& f, const Value& v, std::string_view name, const Value& val, Status& st);
bool pixlocArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out, Status& st);
bool pixelTarget(Interp& in, Atom* mover, const Value& v, PixelSpot& spot);
void putSteps(Interp& in, Atom* a, const PixelSpot& spot);
// /vector (vector.cpp).
bool isVector(Interp& in, const Value& v);
bool matrixEqual(Interp& in, const Value& a, const Value& b);
bool matrixInterpolate(Interp& in, const Value& a, const Value& b, float t, Value& out);
bool matrixInverse(Interp& in, Frame& f, const Value& m, Value& out, Status& st);
bool vectorAt(Interp& in, const Value& v, int64_t i, Value& out);
void turnPoint(float& x, float& y, double deg);  // counter-clockwise around 0,0
Status vectorTurned(Interp& in, Frame& f, const Value& v, const Value& by, Value& out);
Value blendColours(Interp& in, const Value& a, const Value& b, float t);
int colourSpace(const Value& v);                                         // 0 for RGB
bool colourNumbers(const Value& v, int space, std::vector<float>& out);  // rgb2num(); false for no colour
void spaceToRgb(int space, float h, float x, float y, int (&out)[3]);    // hue 0..360, the others 0..100
bool transformPoint(Interp& in, const Value& m, float& x, float& y);
std::string vectorText(Interp& in, const Value& v);
uint32_t codeAt(const std::string& s, size_t at);  // the code point at a byte offset
inline bool arithNumeric(const Value& v) { return v.isNumber() || v.isNull(); }
Value makeVector(Interp& in, float x, float y, float z, int len);
Status vectorConstruct(Interp& in, Frame& f, const std::vector<Value>& a, Value& out);
bool vectorGet(Interp& in, const Value& v, std::string_view name, Value& out);
bool vectorSet(Interp& in, Frame& f, const Value& v, std::string_view name, const Value& val, Status& st);
Value vectorNeg(Interp& in, const Value& v);
int vectorParts(Interp& in, const Value& v, float (&c)[3]);
bool isWorldVarName(std::string_view n);  // varlist.cpp
// `bounds` in its text form, and the bound_x, bound_y, bound_width and bound_height a value of it sets (varlist.cpp).
std::string boundsText(int x, int y, int w, int h);
std::array<int, 4> boundsOf(const Value& v, int icon);
bool vectorMap(Interp& in, const Value& v, double (*fn)(double), Value& out);
bool vectorRound(Interp& in, Frame& f, const Value& v, const Value& step, Value& out, Status& st);
bool vectorPick(Interp& in, const Value& a, const Value& b, bool larger, Value& out);
Status vectorFill(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& a);
Status vectorPut(Interp& in, Frame& f, const Value& v, int64_t i, const Value& val);
bool turfArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, Value& out, Status& st);
bool pixlocMap(Interp& in, const Value& v, double (*fn)(double), bool fraction, Value& out);
bool vectorArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out, Status& st);
Status pixlocMethod(Interp& in, Frame& f, const Value& recv, std::string_view name, const std::vector<Value>& args,
                    Value& out, bool& handled);
Status vectorMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                    Value& out, bool& handled);
Value identityMatrix(Interp& in);
bool iconArith(Interp& in, Frame& f, int kind, bool compound, const Value& a, const Value& b, Value& out, Status& st);
// `F[key] << v` and `F << v`; false when recv is neither a savefile nor an entry of one.
bool savefileStore(Interp& in, Frame& f, const Value& slot, const Value& v, Status& st);
bool turnValue(Interp& in, Frame& f, const Value& d, float angle, Value& out);
bool fileExists(const std::string& path);
bool readFileText(const std::string& path, std::string& out);

// /generator (builtins_icon.cpp holds it beside the other value types that draw on pixels and ranges).
Status generatorConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& pos);
Status generatorMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                       Value& out, bool& handled);
bool generatorArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out);
bool generatorNeg(Interp& in, const Value& v, Value& out);

// /icon (builtins_icon.cpp).
Status iconConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& pos,
                     const std::vector<std::pair<std::string, Value>>& named);
Status iconMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                  Value& out, bool& handled);
bool iconStatesOf(Interp& in, const Value& v, Value& out);  // false when v is no icon
bool isIconBuiltinStub(Interp& in, const Value& recv, const ProcInfo* p);
bool iconArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out, Status& st);
// The .dmi bytes of an /icon value (false for anything else), and whether a value is icon-shaped at all.
bool iconFileBytes(Interp& in, const Value& v, std::vector<uint8_t>& out);
// A hash of an /icon datum's current sheet (never 0), or 0 when v is not an /icon: equal sheets give equal keys.
uint64_t iconDatumKey(Interp& in, const Value& v);
// The DDMI program body that rebuilds an /icon or derived-icon resource from compiled files; false when it needs pixels.
bool iconProgram(Interp& in, const Value& v, std::vector<uint8_t>& prog);
bool fileBytesOf(Interp& in, const Value& src, std::vector<uint8_t>& data);  // an icon, a world resource or a disk file
bool fileLength(Interp& in, const Value& v, Value& out);                     // length() of a file() or a resource
std::string generatorText(Interp& in, const Datum* d);
bool iconIsIcon(Interp& in, const Value& v);
bool iconIsPicture(Interp& in, const Value& v);  // whether a file holds an image
bool resourceIsIcon(Interp& in, const dmb::RscResource& r);
Value fileAsIcon(Interp& in, const Value& v);
// What a file() holds now, as a file of its own that a later write or fdel() does not reach.
Value copiedFile(Interp& in, const Value& file);
Value iconAsResource(Interp& in, const Value& v);  // an /icon as a derived-icon resource
bool iconTurn(Interp& in, const Value& v, float angle, Value& out);

// /savefile (savefile.cpp). The trees live in Interp::savefiles.
Status saveConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& pos);
bool pictureName(std::string_view name);  // .dmi, .png, .jpg, .gif or .bmp
std::string blobOf(Interp& in, const Value& file);
Value fileOfBlob(Interp& in, std::string_view blob);
bool saveIndex(Interp& in, const Value& sf, const Value& key, Value& out);  // F[n]: the nth entry's name
Status saveRead(Interp& in, Frame& f, const Value& sf, const std::string& key, Value& out);
Status saveWrite(Interp& in, Frame& f, const Value& sf, const std::string& key, const Value& v);
Status saveReadNext(Interp& in, Frame& f, const Value& sf, Value& out);       // F >> v
Status saveWriteNext(Interp& in, Frame& f, const Value& sf, const Value& v);  // F << v
bool saveGetVar(Interp& in, const Value& recv, std::string_view name, Value& out);
bool saveSetVar(Interp& in, const Value& recv, std::string_view name, const Value& v);
Status saveMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                  Value& out, bool& handled);
// The Write() and Read() every datum has; false for another name.
bool saveHook(Interp& in, Frame& f, const Value& src, const DmString* name, const std::vector<Value>& args, Status& st);
void saveClosed(Interp& in, const Datum* d);           // a /savefile is gone
void saveSync(Interp& in);                             // what changed goes to the files
void saveForget(Interp& in, const std::string& path);  // the file was deleted under its savefiles

// /database and /database/query (database.cpp).
Status dbConstruct(Interp& in, Frame& f, const Value& obj, bool query, const std::vector<Value>& pos);
Status dbMethod(Interp& in, Frame& f, const Value& recv, bool query, const std::string& name, std::vector<Value>& args,
                Value& out, bool& handled);
bool dbText(Interp& in, const Value& v, std::string& out);  // "[D]": the path, or a query's SQL
void dbDestroyed(Interp& in, const Datum* d);

// bound_pixloc(): a /pixloc at the point of the atom's bounds that dir names (ops_move.cpp).
Value boundPixloc(Interp& in, Atom* a, int dir);

// What the receiver register holds after a null was put there, apart from the null of a frame that has not used it.
inline Value nullReceiver() { return Value::immediate(Tag(0x7d), 0); }
// The receiver register, which starts as src.
inline Value receiverOf(const Frame& f) {
    if (f.cached.isNull()) return f.src;
    return f.cached.tag() == Tag(0x7d) ? Value() : f.cached;
}
// The place `a.b.c op= v` changes: what leads to it is read once, then the place itself is read and written.
struct Place {
    Value recv;
    const VRNode* field = nullptr;  // recv's own var, or null when node says all
    int32_t node = -1;
};
Status readPlace(Interp& in, Frame& f, int32_t node, Place& at, Value& out);  // vars.cpp
Status writePlace(Interp& in, Frame& f, Place& at, Value v);

// l[at + 1] = v on a list indexed by position.
inline void listPut(Interp& in, List* l, uint32_t at, Value v) {
    l->set(at, std::move(v));
    if (l->role() == List::kArgs) [[unlikely]]
        in.argsStored(l, at);
}

// A new empty list, ready to take elements.
Value makeList(Interp& in);

}  // namespace within::vm
