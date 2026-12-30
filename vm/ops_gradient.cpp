// gradient(): opcodes 0x163 (`gradient(Items, index)`) and 0x164 (the variadic form, every argument gathered into one
// list: NEWLIST when all are positional, NEWLISTA when any is named).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "interp.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr int kRGB = 0, kHSV = 1, kHSL = 2, kHCY = 3;
constexpr double kWtR = 0.299, kWtG = 0.587, kWtB = 0.114;
constexpr double kWtGInv = 0.557;  // the inverse HCY transform weights green differently

struct Col {
    int c[4];
};
struct Stop {
    float pos;
    Col col;
};

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool namedColour(const std::string& low, int out[3]) {
    struct N {
        const char* n;
        int r, g, b;
    };
    static const N t[] = {
        {"black", 0, 0, 0},       {"silver", 0xC0, 0xC0, 0xC0}, {"gray", 0x80, 0x80, 0x80}, {"grey", 0x80, 0x80, 0x80},
        {"white", 255, 255, 255}, {"maroon", 0x80, 0, 0},       {"red", 255, 0, 0},         {"purple", 0x80, 0, 0x80},
        {"fuchsia", 255, 0, 255}, {"magenta", 255, 0, 255},     {"green", 0, 0xC0, 0},      {"lime", 0, 255, 0},
        {"olive", 0x80, 0x80, 0}, {"gold", 0x80, 0x80, 0},      {"yellow", 255, 255, 0},    {"navy", 0, 0, 0x80},
        {"blue", 0, 0, 255},      {"teal", 0, 0x80, 0x80},      {"aqua", 0, 255, 255},      {"cyan", 0, 255, 255}};
    for (const N& e : t)
        if (low == e.n) {
            out[0] = e.r;
            out[1] = e.g;
            out[2] = e.b;
            return true;
        }
    return false;
}

// A stop colour: null and every unparseable value are transparent black, never an error.
Col colourOf(const Value& v) {
    Col z{{0, 0, 0, 0}};
    if (!v.isString()) return z;
    std::string s(v.str()->view());
    if (s.empty()) return z;
    if (s[0] != '#') {
        std::string low;
        for (char ch : s) low += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        int rgb[3];
        if (!namedColour(low, rgb)) return z;
        return Col{{rgb[0], rgb[1], rgb[2], 255}};
    }
    int n[8];
    size_t len = s.size() - 1;
    if (len != 3 && len != 4 && len != 6 && len != 8) return z;
    for (size_t i = 0; i < len; ++i)
        if ((n[i] = hexNibble(s[i + 1])) < 0) return z;
    if (len == 3) return Col{{n[0] * 17, n[1] * 17, n[2] * 17, 255}};
    if (len == 4) return Col{{n[0] * 17, n[1] * 17, n[2] * 17, n[3] * 17}};
    if (len == 6) return Col{{n[0] << 4 | n[1], n[2] << 4 | n[3], n[4] << 4 | n[5], 255}};
    return Col{{n[0] << 4 | n[1], n[2] << 4 | n[3], n[4] << 4 | n[5], n[6] << 4 | n[7]}};
}

int spaceOf(const Value& v) {
    if (!v.isNumber()) return kRGB;
    double d = v.num();
    if (std::isnan(d)) return kRGB;
    int n = d >= 2147483647.0 || d <= -2147483648.0 ? 0 : static_cast<int>(d);
    return n < kHSV || n > kHCY ? kRGB : n;
}

// The stops of an item stream, positioned and stably sorted. False is `bad gradient`.
bool buildStops(const std::vector<Value>& items, std::vector<Stop>& stops, bool& loop) {
    std::vector<Value> vals;
    loop = false;
    for (const Value& it : items) {
        if (it.isString() && it.str()->view() == "loop") {
            loop = true;
            continue;
        }
        vals.push_back(it);
    }
    struct Entry {
        float pos = 0;
        bool has = false;
        Col c{};
    };
    std::vector<Entry> cols;
    for (size_t i = 0; i < vals.size();) {
        const Value& v = vals[i];
        if (v.isNumber()) {
            Entry e;
            e.pos = v.num();
            e.has = true;
            e.c = Col{{0, 0, 0, 0}};
            ++i;
            if (i < vals.size() && !vals[i].isNumber()) {
                e.c = colourOf(vals[i]);
                ++i;
            }
            cols.push_back(e);
        } else if (v.isNull()) {
            ++i;
        } else if (!v.isString()) {
            ++i;  // a bare reference is dropped and takes no part in the ordinal spread
        } else {
            Entry e;
            e.c = colourOf(v);
            cols.push_back(e);
            ++i;
        }
    }
    const int n = static_cast<int>(cols.size());
    if (n == 0) return false;
    int first = -1, last = -1;
    for (int k = 0; k < n; ++k)
        if (cols[k].has) {
            if (first < 0) first = k;
            last = k;
        }
    if (first < 0) {
        for (int k = 0; k < n; ++k) {
            cols[k].pos = n == 1 ? 0.f : static_cast<float>(k) / static_cast<float>(n - 1);
            cols[k].has = true;
        }
    } else {
        if (!cols[0].has) {
            cols[0].pos = std::min(0.f, cols[first].pos);
            cols[0].has = true;
        }
        if (!cols[n - 1].has) {
            cols[n - 1].pos = std::max(1.f, cols[last].pos);
            cols[n - 1].has = true;
        }
        for (int k = 1; k < n - 1; ++k) {
            if (cols[k].has) continue;
            int j = k;
            while (!cols[j].has) ++j;
            float p0 = cols[k - 1].pos, p1 = cols[j].pos;
            for (int m = k; m < j; ++m) {
                cols[m].pos = p0 + (p1 - p0) * static_cast<float>(m - (k - 1)) / static_cast<float>(j - (k - 1));
                cols[m].has = true;
            }
            k = j - 1;
        }
    }
    stops.resize(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k) stops[static_cast<size_t>(k)] = Stop{cols[k].pos, cols[k].c};
    for (size_t i = 1; i < stops.size(); ++i) {  // stable insertion sort: the last of equal positions wins
        Stop s = stops[i];
        size_t j = i;
        while (j > 0 && stops[j - 1].pos > s.pos) {
            stops[j] = stops[j - 1];
            --j;
        }
        stops[j] = s;
    }
    return true;
}

int lerpByte(int c0, int c1, float t) {
    float v = static_cast<float>(static_cast<double>(c0) +
                                 (static_cast<double>(c1) - static_cast<double>(c0)) * static_cast<double>(t));
    return static_cast<int>(std::floor(static_cast<double>(v)));
}

bool hueOf(double r, double g, double b, double& h) {
    double mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    double c = mx - mn;
    if (c == 0) return false;
    if (mx == r)
        h = std::fmod((g - b) / c, 6);
    else if (mx == g)
        h = (b - r) / c + 2;
    else
        h = (r - g) / c + 4;
    h *= 60;
    return true;
}

void hueRGB(double h, double out[3]) {
    double hp = std::fmod(std::fmod(h, 360) + 360, 360) / 60;
    out[0] = std::fabs(hp - 3) - 1;
    out[1] = 2 - std::fabs(hp - 2);
    out[2] = 2 - std::fabs(hp - 4);
    for (int i = 0; i < 3; ++i) out[i] = std::min(std::max(out[i], 0.0), 1.0);
}

double dotW(const double p[3], double wg) { return p[0] * kWtR + p[1] * wg + p[2] * kWtB; }

struct Coords {
    double h = 0, x = 0, y = 0;
    bool hOK = false, xOK = false;
};

Coords toSpace(const Col& c, int space) {
    double r = c.c[0] / 255.0, g = c.c[1] / 255.0, b = c.c[2] / 255.0;
    double mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    double chroma = mx - mn;
    Coords o;
    double h = 0;
    o.hOK = hueOf(r, g, b, h);
    o.h = o.hOK ? h : 0;
    if (space == kHSV) {
        if (mx == 0) return o;
        o.x = chroma / mx;
        o.xOK = true;
        o.y = mx;
        return o;
    }
    if (space == kHSL) {
        double l = (mx + mn) / 2, d = 1 - std::fabs(2 * l - 1);
        o.x = d != 0 ? chroma / d : 0;
        o.xOK = true;
        o.y = l;
        return o;
    }
    double yy = r * kWtR + g * kWtG + b * kWtB;
    double p[3];
    hueRGB(o.hOK ? h : 0, p);
    double z = dotW(p, kWtG), cc = 0;
    if (yy < z) {
        if (yy > 0) cc = chroma * z / yy;
    } else if (yy < 1)
        cc = chroma * (1 - z) / (1 - yy);
    o.x = cc;
    o.xOK = true;
    o.y = yy;
    return o;
}

void fromSpace(double h, double x, double y, int space, double out[3]) {
    double p[3];
    hueRGB(h, p);
    if (space == kHSV) {
        double c = x * y, m = y - c;
        for (int i = 0; i < 3; ++i) out[i] = p[i] * c + m;
    } else if (space == kHSL) {
        double c = (1 - std::fabs(2 * y - 1)) * x, m = y - c / 2;
        for (int i = 0; i < 3; ++i) out[i] = p[i] * c + m;
    } else {
        double z = dotW(p, kWtGInv), c = x;
        if (y < z)
            c = z > 0 ? x * y / z : 0;
        else if (z < 1)
            c = x * (1 - y) / (1 - z);
        for (int i = 0; i < 3; ++i) out[i] = (p[i] - z) * c + y;
    }
}

double lerpHue(double h0, bool ok0, double h1, bool ok1, double t) {
    if (!ok0 && !ok1) return 0;
    if (!ok0) return h1;
    if (!ok1) return h0;
    double d = std::fmod(h1 - h0 + 540, 360) - 180;
    return std::fmod(std::fmod(h0 + d * t, 360) + 360, 360);
}

double lerpOpt(double a, bool ok0, double b, bool ok1, double t) {
    if (!ok0 && !ok1) return 0;
    if (!ok0) return b;
    if (!ok1) return a;
    return a + (b - a) * t;
}

int roundByte(double v) {
    int n = static_cast<int>(std::floor(static_cast<double>(static_cast<float>(v * 255)) + 0.5));
    return n < 0 ? 0 : n > 255 ? 255 : n;
}

std::string hexText(int r, int g, int b, int a) {
    char buf[16];
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    if (a != 255)
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x%02x", r, g, b, a);
    else
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", r, g, b);
    return buf;
}

enum Fault { kOk, kBad, kMissingIndex };

Fault evaluate(const std::vector<Value>& items, int space, const Value& index, std::string& out) {
    if (!index.isNumber()) return kMissingIndex;
    std::vector<Stop> stops;
    bool loop;
    if (!buildStops(items, stops, loop)) return kBad;
    float idx = index.num();
    const size_t n = stops.size();
    if (std::isnan(idx)) {
        out = "#00000000";
        return kOk;
    }
    if (loop) {
        float lo = std::min(0.f, stops[0].pos), hi = std::max(1.f, stops[n - 1].pos);
        idx =
            static_cast<float>(static_cast<double>(lo) + std::fmod(static_cast<double>(idx) - static_cast<double>(lo),
                                                                   static_cast<double>(hi) - static_cast<double>(lo)));
    }
    // A clamped end is handed back verbatim; only a t = 0 interpolation at the first stop converts.
    if (idx < stops[0].pos) {
        const Col& c = stops[0].col;
        out = hexText(c.c[0], c.c[1], c.c[2], c.c[3]);
        return kOk;
    }
    if (idx >= stops[n - 1].pos) {
        const Col& c = stops[n - 1].col;
        out = hexText(c.c[0], c.c[1], c.c[2], c.c[3]);
        return kOk;
    }
    size_t j = 0;
    for (size_t m = 0; m < n; ++m)
        if (stops[m].pos <= idx) j = m;
    size_t lo = j, hi = j;
    float t = 0;
    if (j != n - 1) {
        hi = j + 1;
        float d = stops[hi].pos - stops[lo].pos;
        if (d != 0) t = static_cast<float>(static_cast<double>(idx - stops[lo].pos) / static_cast<double>(d));
    }
    const Col &c0 = stops[lo].col, &c1 = stops[hi].col;
    int a = std::min(255, std::max(0, lerpByte(c0.c[3], c1.c[3], t)));
    int rgb[3];
    if (space == kRGB) {
        for (int k = 0; k < 3; ++k) rgb[k] = std::min(255, std::max(0, lerpByte(c0.c[k], c1.c[k], t)));
    } else {
        Coords p = toSpace(c0, space), q = toSpace(c1, space);
        double tt = t;
        double h = lerpHue(p.h, p.hOK, q.h, q.hOK, tt);
        double x = lerpOpt(p.x, p.xOK, q.x, q.xOK, tt);
        double y = p.y + (q.y - p.y) * tt;
        double comp[3];
        fromSpace(h, x, y, space, comp);
        for (int k = 0; k < 3; ++k) rgb[k] = roundByte(comp[k]);
    }
    out = hexText(rgb[0], rgb[1], rgb[2], a);
    return kOk;
}

// An item list's elements and colourspace: only an associative "space" entry selects the space.
void itemsOf(const List* l, std::vector<Value>& items, int& space) {
    space = kRGB;
    items.clear();
    for (const Value& v : *l) {
        if (v.isString() && v.str()->view() == "space" && l->assocHas(v)) {
            space = spaceOf(l->assocGet(v));
            continue;
        }
        items.push_back(v);
    }
}

// A leading list IS the item list, down to a small depth.
void descend(std::vector<Value>& items, int& space) {
    for (int depth = 0; depth < 8 && !items.empty() && items[0].isList(); ++depth) {
        std::vector<Value> inner;
        int sp;
        itemsOf(items[0].list(), inner, sp);
        items = std::move(inner);
        if (space == kRGB) space = sp;
    }
}

Status finish(Interp& in, Frame& f, const std::vector<Value>& items, int space, const Value& index) {
    std::string out;
    switch (evaluate(items, space, index, out)) {
        case kMissingIndex: return in.raise(f, "missing index");
        case kBad: return in.raise(f, "bad gradient");
        default: break;
    }
    f.push(in.str(out));
    return Status::Ok;
}

Status opGradientList(Interp& in, Frame& f, const Ins&) {
    Value index = f.pop(), lv = f.pop();
    if (!lv.isList()) return in.raise(f, "bad gradient");
    std::vector<Value> items;
    int space;
    itemsOf(lv.list(), items, space);
    descend(items, space);
    return finish(in, f, items, space, index);
}

Status opGradientArgs(Interp& in, Frame& f, const Ins&) {
    Value lv = f.pop();
    if (!lv.isList() || lv.list()->size() == 0) return in.raise(f, "bad gradient");
    const List* l = lv.list();
    std::vector<Value> all(l->begin(), l->end());
    if (all[0].isList() && all.size() >= 2) {
        std::vector<Value> items;
        int space;
        itemsOf(all[0].list(), items, space);
        descend(items, space);
        return finish(in, f, items, space, all[1]);
    }
    std::vector<Value> items;
    int space = kRGB;
    Value index;
    bool haveIndex = false;
    for (const Value& e : all) {
        if (e.isString() && l->assocHas(e)) {
            std::string_view nm = e.str()->view();
            if (nm == "space") {
                space = spaceOf(l->assocGet(e));
                continue;
            }
            if (nm == "index") {
                index = l->assocGet(e);
                haveIndex = true;
                continue;
            }
        }
        items.push_back(e);  // a plain element, or an unknown name whose value is ignored
    }
    if (haveIndex) {
        if (!index.isNumber()) index = Value::number(0);
    } else {
        const Value& last = all.back();
        if (last.isString() && l->assocHas(last))
            index = last;  // a trailing named argument: its key is the index
        else if (!items.empty()) {
            index = items.back();
            items.pop_back();
        }
    }
    return finish(in, f, items, space, index);
}

}  // namespace

void registerGradientOps() {
    reg(0x163, opGradientList, "GRADIENT_LIST");
    reg(0x164, opGradientArgs, "GRADIENT");
}

int colourSpace(const Value& v) { return spaceOf(v); }

bool colourNumbers(const Value& v, int space, std::vector<float>& out) {
    Col c{{255, 255, 255, 255}};
    bool alpha = false;
    if (v.isString()) {
        const std::string_view s = v.str()->view();
        std::string low;
        for (char ch : s) low += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        int rgb[3];
        if (low == "transparent") {
            alpha = true;
        } else if (s.empty() || (s[0] != '#' && !namedColour(low, rgb))) {
            return false;
        } else if (s[0] == '#') {
            const size_t n = s.size() - 1;
            if (n != 3 && n != 4 && n != 6 && n != 8) return false;
            for (char ch : s.substr(1))
                if (hexNibble(ch) < 0) return false;
            alpha = n == 4 || n == 8;
        }
        c = colourOf(v);
    } else if (!v.isNull()) {
        return false;
    }
    if (space == kRGB) {
        for (int i = 0; i < 3; ++i) out.push_back(static_cast<float>(c.c[i]));
    } else {
        const Coords p = toSpace(c, space);
        double h = std::fmod(p.h + 360, 360);
        for (double x : {h, p.x * 100, p.y * 100}) out.push_back(static_cast<float>(x));
    }
    if (alpha) out.push_back(static_cast<float>(c.c[3]));
    return true;
}

void spaceToRgb(int space, float h, float x, float y, int (&out)[3]) {
    double c[3];
    fromSpace(std::fmod(std::fmod(double(h), 360) + 360, 360), std::clamp(double(x), 0.0, 100.0) / 100,
              std::clamp(double(y), 0.0, 100.0) / 100, space, c);
    for (int i = 0; i < 3; ++i) out[i] = roundByte(c[i]);
}

Value blendColours(Interp& in, const Value& a, const Value& b, float t) {
    const Col x = colourOf(a), y = colourOf(b);
    int c[4];
    for (int i = 0; i < 4; ++i) c[i] = static_cast<int>(std::lround(x.c[i] + (y.c[i] - x.c[i]) * double(t)));
    return in.str(hexText(c[0], c[1], c[2], c[3]));
}

}  // namespace within::vm
