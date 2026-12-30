// The pixel model behind /icon: states of directions and frames of RGBA cells, parsed from a .dmi and edited in place
// by the /icon procs.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace within::vm::icon {

struct Px {
    uint8_t r = 0, g = 0, b = 0, a = 0;
    bool operator==(const Px& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

// One cell. Rows run top-down; the procs address it with DM's 1-based, y-up coordinates.
//
// A cell at rest keeps its pixels as a palette and bit-packed indices (a sprite has a few dozen colours, so about
// a fifth of the 4 bytes a pixel would take). Reading or writing unpacks it and puts it on a list of cells in use;
// they are packed again at the next tick boundary, or after an operation once more than a thousand are in use,
// so a loop over one sprite's pixels unpacks it once. A cell only read since it was unpacked keeps its packed
// form and drops the raw pixels without recompressing. A cell with more than 256 colours stays raw.
// Single-threaded: the list is shared.
struct Cell {
    int w = 0, h = 0;

    Cell() = default;
    Cell(int w_, int h_);
    Cell(const Cell& o);
    Cell(Cell&& o) noexcept;
    Cell& operator=(const Cell& o);
    Cell& operator=(Cell&& o) noexcept;
    ~Cell();

    // w*h*4 bytes, straight alpha. The reference holds until the next pack. The non-const form is for writing.
    std::vector<uint8_t>& pixels();
    const std::vector<uint8_t>& pixels() const;
    Px at(int x, int y) const;
    void set(int x, int y, Px p);
    void pack();                                    // compress now, if it fits a palette
    static void packHot();                          // pack every cell in use
    static void packExcess();                       // pack them all if there are many
    static inline uint64_t packs = 0, unpacks = 0;  // how often, for the memory report
    size_t heapBytes() const;                       // malloc bytes behind the cell, chunk overhead included

private:
    void unpack() const;
    void readable() const;
    void writable();
    void markHot() const;
    void unmarkHot() const;
    mutable std::vector<uint8_t> px_;      // raw pixels; empty while packed
    mutable std::vector<uint8_t> packed_;  // palette form; empty once written, or if it does not fit
    mutable bool hot_ = false;             // on the hot list
    bool dirty_ = false;                   // px_ has been written since it was packed
    bool noPack_ = false;                  // more than 256 colours
};
using CellPtr = std::shared_ptr<Cell>;

// An optional decoder installed by the host before loading a world.
inline CellPtr (*decodeJpeg)(std::span<const uint8_t>) = nullptr;

struct State {
    std::string name;
    int dirs = 1, frames = 1;
    std::vector<float> delays;  // one for each cell; empty while they are all 1
    bool movement = false, rewind = false;
    int loop = 0;
    std::vector<int> hotspot;    // x, y and the number of the cell (from 1), for each
    std::vector<CellPtr> cells;  // frame-major, directions fastest

    // A cell with what the file says of it alone. Procs that move cells about take the state apart and put it back.
    struct Slot {
        CellPtr cell;
        float delay = 1;
        bool hot = false;
        int hotX = 0, hotY = 0;
    };
    std::vector<Slot> slots() const;
    void setSlots(std::vector<Slot> s, int dirs_, int frames_);
};

// The most pixels one cell may hold (a Scale or Crop past it is refused rather than allocated).
inline constexpr int64_t kMaxPixels = int64_t(1) << 26;

// DM's ICON_* blend functions.
enum Blend { kAdd = 0, kSubtract = 1, kMultiply = 2, kOverlay = 3, kAnd = 4, kOr = 5, kUnderlay = 6 };

struct Data {
    int w = 0, h = 0;
    std::string version;
    bool dead = false;     // an Insert of null left it with no size at all (Width() reads null)
    bool unsized = false;  // made of nothing: Width() and Height() stay 0 until its recipe is too long to keep
    std::vector<State> states;
    std::vector<uint8_t> prog;
    bool progOk = false;
    size_t steps = 6;                                  // how long the recipe is, also where prog has none of it
    std::shared_ptr<const std::vector<uint8_t>> file;  // the bytes of a file read from disk, until a proc changes it
    std::string fileName;

    // The first state of that name; moving 0 or 1 takes only a non-movement or a movement state, -1 either.
    State* find(const std::string& name, int moving = -1);
    static int dirIndex(int dirs, int byondDir);
    const Cell* cell(const State& s, int byondDir, int frame) const;
    static int byondDir(int dirs, int index);
    static bool hasDir(int dirs, int byondDir);
    // The cell of `op` that pairs with a cell of `self` (same state name, else its first; the same direction when
    // it has several, else its only one; frames cycle). Null for an icon with no cells.
    static const Cell* pairedCell(const Data& op, const State& self, int byondDir, int frame);

    // Copy-on-write access to every cell, for the in-place procs.
    template <class F>
    void eachCell(F f) {
        for (State& s : states)
            for (CellPtr& c : s.cells) {
                if (c.use_count() > 1) c = std::make_shared<Cell>(*c);
                f(*c);
            }
    }
    template <class F>
    void mapCells(F f) {  // replaces each cell with f(cell)
        for (State& s : states)
            for (CellPtr& c : s.cells) c = std::make_shared<Cell>(f(*c));
    }
};

// Parses a .dmi (or a plain PNG or GIF, which is one unnamed state). False when it is none of them.
bool parse(std::span<const uint8_t> bytes, Data& out);
// The text a .dmi carries beside its picture. False when there is none.
bool description(std::span<const uint8_t> bytes, std::string& out);
bool parseGif(std::span<const uint8_t> bytes, Data& out);

// Serialises to a .dmi: a PNG sheet carrying the state metadata.
std::vector<uint8_t> writeDmi(const Data& d);

Px blendPixel(Blend mode, Px self, Px other);
void blendWith(Cell& dst, Blend mode, const Cell& src, int offX, int offY);
void blendColor(Cell& dst, Blend mode, Px col);
void scaleRgb(Cell& c, double f);
void drawBox(Cell& c, Px col, int x1, int y1, int x2, int y2);
Cell scaled(const Cell& c, int w, int h);
Cell cropped(const Cell& c, int x1, int y1, int x2, int y2);
Cell turned(const Cell& c, double deg);
Cell flipped(const Cell& c, int dir);
Cell shifted(const Cell& c, int dir, int offset, bool wrap);
// exact: old has an alpha to match, and all clear pixels are one colour. Otherwise a pixel keeps its own alpha.
void swapColor(Cell& c, Px old, Px nw, bool exact);
void mapColors(Cell& c, const float m[20]);
void setIntensity(Cell& c, float r, float g, float b);

// "#rrggbb" / "#rrggbbaa" / "#rgb" / "#rgba" or a colour name. hasAlpha tells an alpha digit pair was present.
bool parseColor(const std::string& s, Px& out, bool& hasAlpha);

}  // namespace within::vm::icon
