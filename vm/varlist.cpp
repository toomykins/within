#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "interp.h"
#include "ops.h"

namespace within::vm {

namespace {

#define WITHIN_LOOK_VARS                                                                                              \
    "type", "parent_type", "tag", "name", "desc", "suffix", "text", "icon", "icon_state", "overlays", "underlays",    \
        "dir", "visibility", "luminosity", "opacity", "density", "layer", "gender", "mouse_over_pointer",             \
        "mouse_drag_pointer", "mouse_drop_pointer", "mouse_drop_zone", "verbs", "vars", "contents", "invisibility",   \
        "infra_luminosity", "pixel_x", "pixel_y", "mouse_opacity", "pixel_z", "override", "maptext", "maptext_width", \
        "maptext_height", "transform", "alpha", "color", "blend_mode", "appearance", "maptext_x", "maptext_y",        \
        "plane", "appearance_flags", "pixel_w", "filters", "render_source", "render_target", "icon_w", "icon_z"
#define WITHIN_BOUND_VARS                                                                                   \
    "bounds", "locs", "step_x", "step_y", "step_size", "bound_x", "bound_y", "bound_width", "bound_height", \
        "glide_size", "vis_contents", "vis_locs", "vis_flags", "particles", "pixloc"

const std::vector<const char*> kMovable = {
    "animate_movement", "loc", "x", "y", "z", "screen_loc", "pixel_step_size", WITHIN_BOUND_VARS, WITHIN_LOOK_VARS};
const std::vector<const char*> kMob = {WITHIN_LOOK_VARS,
                                       "loc",
                                       "x",
                                       "y",
                                       "z",
                                       "sight",
                                       "client",
                                       "group",
                                       "ckey",
                                       "key",
                                       "see_in_dark",
                                       "see_invisible",
                                       "see_infrared",
                                       "pixel_step_size",
                                       "animate_movement",
                                       "screen_loc",
                                       WITHIN_BOUND_VARS};
const std::vector<const char*> kTurf = {
    "loc", "x", "y", "z", "vis_contents", "vis_locs", "vis_flags", "pixloc", WITHIN_LOOK_VARS};
const std::vector<const char*> kArea = {"pixloc", WITHIN_LOOK_VARS};
const std::vector<const char*> kImage = {
    "animate_movement", "loc",           "x", "y", "z", "screen_loc", "pixel_step_size", "glide_size",
    "vis_contents",     WITHIN_LOOK_VARS};
const std::vector<const char*> kClient = {"mob",
                                          "eye",
                                          "lazy_eye",
                                          "preload_rsc",
                                          "command_text",
                                          "command_prompt",
                                          "authenticate",
                                          "mouse_pointer_icon",
                                          "screen",
                                          "view",
                                          "images",
                                          "perspective",
                                          "virtual_eye",
                                          "edge_limit",
                                          "pixel_x",
                                          "pixel_y",
                                          "control_freak",
                                          "pixel_z",
                                          "address",
                                          "byond_version",
                                          "CGI",
                                          "ckey",
                                          "computer_id",
                                          "dir",
                                          "gender",
                                          "inactivity",
                                          "key",
                                          "pixel_step_size",
                                          "script",
                                          "show_map",
                                          "show_popup_menus",
                                          "show_verb_panel",
                                          "statobj",
                                          "statpanel",
                                          "verbs",
                                          "connection",
                                          "glide_size",
                                          "bounds",
                                          "bound_x",
                                          "bound_y",
                                          "bound_width",
                                          "bound_height",
                                          "color",
                                          "pixel_w",
                                          "tick_lag",
                                          "fps",
                                          "byond_build",
                                          "tag",
                                          "type",
                                          "parent_type",
                                          "vars"};
const std::vector<const char*> kWorld = {"address",     "area",        "byond_version", "contents",
                                         "cpu",         "hub",         "hub_password",  "internet_address",
                                         "log",         "loop_checks", "maxx",          "maxy",
                                         "maxz",        "mob",         "name",          "params",
                                         "port",        "realtime",    "sleep_offline", "status",
                                         "system_type", "tick_lag",    "time",          "turf",
                                         "url",         "version",     "view",          "visibility",
                                         "timeofday",   "host",        "game_state",    "icon_size",
                                         "map_format",  "fps",         "reachable",     "tick_usage",
                                         "byond_build"};
const std::vector<const char*> kSavefile = {"cd",          "name", "eof",  "dir",         "byond_version",
                                            "byond_build", "tag",  "type", "parent_type", "vars"};
const std::vector<const char*> kSound = {
    "x",      "y",         "z",    "len",    "file",     "params",      "status",      "channel", "wait",
    "repeat", "frequency", "pan",  "volume", "priority", "falloff",     "environment", "echo",    "transform",
    "offset", "pitch",     "atom", "tag",    "type",     "parent_type", "vars"};
const std::vector<const char*> kRegex = {"name", "text",  "group", "_binobj", "flags",       "index",
                                         "next", "match", "tag",   "type",    "parent_type", "vars"};
const std::vector<const char*> kParticles = {
    "icon",     "icon_state", "transform",    "color",    "width",    "height",      "spawning",
    "count",    "bound1",     "bound2",       "gradient", "lifespan", "fade",        "position",
    "velocity", "gravity",    "color_change", "friction", "drift",    "scale",       "rotation",
    "spin",     "grow",       "fadein",       "tag",      "type",     "parent_type", "vars"};
const std::vector<const char*> kPlain = {"tag", "type", "parent_type", "vars"};
// Declared by this engine but not listed.
const std::vector<const char*> kClientOwn = {"default_verb_category", "view_size", "view_cur", "timezone",
                                             "visibility"};
const std::vector<const char*> kMobOwn = {"lazy_eye"};
const std::vector<const char*> kLookOwn = {
    "vis_locs", "particles",   "vis_flags",    "step_x",     "step_y",     "step_size",        "bound_x",
    "bound_y",  "bound_width", "bound_height", "glide_size", "screen_loc", "animate_movement", "vis_contents"};

Value slotValue(Interp& in, Datum* d, const char* name) {
    const uint16_t s = d->type()->slotOf(in.heap.strings().find(name));
    return s == ObjType::kNoSlot ? Value() : d->get(s);
}

int slotInt(Interp& in, Datum* d, const char* name) {
    const Value v = slotValue(in, d, name);
    return v.isNumber() ? int(v.num()) : 0;
}

void putSlot(Interp& in, Datum* d, const char* name, int v) {
    const uint16_t s = d->type()->slotOf(in.heap.strings().find(name));
    if (s != ObjType::kNoSlot) d->set(s, Value::number(float(v)));
}

}  // namespace

bool isWorldVarName(std::string_view n) {
    return std::any_of(kWorld.begin(), kWorld.end(), [&](const char* w) { return n == w; });
}

// The vars of a type, its own first.
const std::vector<Value>& Interp::varNames(const Datum* d) {
    const TypeInfo& ti = *prog.types[d->vmFlags];
    if (!ti.varNames.empty()) return ti.varNames;
    const std::vector<const char*>& base = ti.path.rfind("/client", 0) == 0      ? kClient
                                           : ti.atomKind == 4                    ? kMob
                                           : ti.atomKind == 1                    ? kTurf
                                           : ti.atomKind == 2                    ? kArea
                                           : ti.movable                          ? kMovable
                                           : ti.dirRule == 2                     ? kImage
                                           : ti.path == "/savefile"              ? kSavefile
                                           : ti.path.rfind("/sound", 0) == 0     ? kSound
                                           : ti.path.rfind("/regex", 0) == 0     ? kRegex
                                           : ti.path.rfind("/particles", 0) == 0 ? kParticles
                                                                                 : kPlain;
    static const std::vector<const char*> kNone;
    const std::vector<const char*>& hidden = &base == &kClient  ? kClientOwn
                                             : &base == &kMob   ? kMobOwn
                                             : &base == &kPlain ? kNone
                                                                : kLookOwn;
    auto in = [](const std::vector<const char*>& l, std::string_view s) {
        return std::find(l.begin(), l.end(), s) != l.end();
    };
    for (uint16_t q = 0; q < d->type()->slotCount(); ++q) {
        const DmString* n = d->type()->nameAt(q);
        if (n && !in(base, n->view()) && !in(hidden, n->view()))
            ti.varNames.push_back(Value::of(const_cast<DmString*>(n)));
    }
    std::sort(ti.varNames.begin(), ti.varNames.end(),
              [](const Value& a, const Value& b) { return a.str()->id() < b.str()->id(); });
    for (const char* n : base) ti.varNames.push_back(str(n));
    return ti.varNames;
}

Value Interp::varsOf(const Value& recv) {
    if (recv.tag() == Tag::World) {
        Value l = heap.newList(uint32_t(kWorld.size()));
        for (const char* n : kWorld) l.list()->append(str(n));
        l.list()->setView(List::kVars, recv);
        return l;
    }
    const std::vector<Value>& names = varNames(recv.datum());
    Value l = heap.newList(uint32_t(names.size()));
    for (const Value& n : names) l.list()->append(n);
    l.list()->setView(List::kVars, recv);
    return l;
}

Value Interp::varsEntry(const List* l, const Value& key) {
    Value out;
    const Value owner = l->viewOwner();
    if (key.isString() && curTask && curTask->top) getField(*curTask->top, owner, key.str(), out);
    return out;
}

bool Interp::sameVars(const Value& a, const Value& b) {
    return a.isList() && b.isList() && a.list()->role() == List::kVars && b.list()->role() == List::kVars &&
           a.list()->viewOwner().identical(b.list()->viewOwner());
}

// The box a movable takes up, in pixels from its tile's corner: "w,h" when it starts there, else "x,y to x,y".
std::string boundsText(int x, int y, int w, int h) {
    char b[96];
    if (!x && !y)
        std::snprintf(b, sizeof b, "%d,%d", w, h);
    else
        std::snprintf(b, sizeof b, "%d,%d to %d,%d", x + 1, y + 1, x + w, y + h);
    return b;
}

// "right,top" or "left,bottom to right,top", either corner first; anything else is the size of an icon.
std::array<int, 4> boundsOf(const Value& v, int icon) {
    int a[4] = {1, 1, icon, icon}, r[4], end = 0;
    if (v.isNumber()) {
        a[2] = a[3] = toI32(v.num());
    } else if (v.isString()) {
        const std::string s(v.str()->view());
        if (std::sscanf(s.c_str(), "%d,%d to %d,%d%n", &r[0], &r[1], &r[2], &r[3], &end) == 4 && !s[size_t(end)])
            std::copy(r, r + 4, a);
        else if (std::sscanf(s.c_str(), "%d,%d%n", &r[0], &r[1], &end) == 2 && !s[size_t(end)])
            std::copy(r, r + 2, a + 2);
    }
    const auto side = [](int p, int q) { return int(std::min<int64_t>(std::abs(int64_t(p) - q) + 1, 0x7fffffff)); };
    return {int(std::max<int64_t>(int64_t(std::min(a[0], a[2])) - 1, INT32_MIN)),
            int(std::max<int64_t>(int64_t(std::min(a[1], a[3])) - 1, INT32_MIN)), side(a[0], a[2]), side(a[1], a[3])};
}

static void setBounds(Interp& in, Datum* d, const Value& v) {
    const auto [x, y, w, h] = boundsOf(v, in.iconSize());
    putSlot(in, d, "bound_x", x), putSlot(in, d, "bound_y", y);
    putSlot(in, d, "bound_width", w), putSlot(in, d, "bound_height", h);
    if (in.prog.types[d->vmFlags]->movable) in.boxChanged(static_cast<Atom*>(d));
}

// issaved(): not a var/tmp, var/const or static, nor one the engine works out or keeps to itself.
bool Interp::isSavedVar(const Value& recv, const DmString* name) const {
    if (!recv.isHeap() || recv.isString() || recv.isList()) return false;
    const TypeInfo& ti = *prog.types[recv.datum()->vmFlags];
    const auto has = [&](const std::vector<const DmString*>& l) {
        return std::find(l.begin(), l.end(), name) != l.end();
    };
    if (has(ti.consts) || has(ti.temps)) return false;
    for (const auto& s : ti.statics)
        if (s.first == name) return false;
    const std::string_view n = name->view();
    if (n == "type" || n == "parent_type" || n == "vars") return false;
    if (!ti.atomKind && ti.dirRule != 2) return true;
    static const std::vector<const char*> kUnsaved = {"animate_movement",
                                                      "loc",
                                                      "x",
                                                      "y",
                                                      "z",
                                                      "pixel_step_size",
                                                      "locs",
                                                      "bound_x",
                                                      "bound_y",
                                                      "bound_width",
                                                      "bound_height",
                                                      "vis_locs",
                                                      "particles",
                                                      "pixloc",
                                                      "visibility",
                                                      "mouse_over_pointer",
                                                      "mouse_drag_pointer",
                                                      "mouse_drop_pointer",
                                                      "verbs",
                                                      "mouse_opacity",
                                                      "override",
                                                      "appearance"};
    if (std::find(kUnsaved.begin(), kUnsaved.end(), n) != kUnsaved.end()) return false;
    return ti.atomKind != 4 || (n != "client" && n != "group" && n != "ckey");
}

// A var that is another one seen differently. False when `name` is none of these for this thing.
bool Interp::derivedVar(const Value& recv, const DmString* name, Value& out) {
    Datum* d = recv.datum();
    const TypeInfo& ti = *prog.types[d->vmFlags];
    const std::string_view n = name->view();
    const bool image = ti.dirRule == 2;
    if (!ti.atomKind && !image) return false;
    if (n == "visibility") {
        out = num(slotInt(*this, d, "invisibility") == 0);
        return true;
    }
    if (n == "pixel_step_size" && (ti.movable || image)) {
        out = slotValue(*this, d, "glide_size");
        return true;
    }
    if (n == "bounds" && ti.movable) {
        out = str(boundsText(slotInt(*this, d, "bound_x"), slotInt(*this, d, "bound_y"),
                             slotInt(*this, d, "bound_width"), slotInt(*this, d, "bound_height")));
        return true;
    }
    if (image && (n == "x" || n == "y" || n == "z")) {
        out = num(0);
        return true;
    }
    if (image && n == "contents") {
        out = heap.newList();
        return true;
    }
    return false;
}

bool Interp::setDerivedVar(Frame& f, const Value& recv, const DmString* name, const Value& v, Status& st) {
    Datum* d = recv.datum();
    const TypeInfo& ti = *prog.types[d->vmFlags];
    const std::string_view n = name->view();
    st = Status::Ok;
    if (n == "vars" || n == "parent_type") {
        st = raise(f, "Cannot write to datum.%s.", std::string(n).c_str());
        return true;
    }
    const bool image = ti.dirRule == 2;
    if (!ti.atomKind && !image) return false;
    if (n == "type" || (n == "locs" && ti.movable)) {
        st = raise(f, "Cannot write to atom.%s.", std::string(n).c_str());
        return true;
    }
    if (n == "visibility") {
        const bool show = v.isNumber() ? v.num() != 0 : !v.isNull();
        if (show != (slotInt(*this, d, "invisibility") == 0))
            st = setField(f, recv, heap.strings().find("invisibility"), num(show ? 0 : 1));
        return true;
    }
    if (n == "pixel_step_size" && (ti.movable || image)) {
        st = setField(f, recv, heap.strings().find("glide_size"), v);
        return true;
    }
    if (n == "bounds" && ti.movable) {
        setBounds(*this, d, v);
        return true;
    }
    return false;
}

}  // namespace within::vm
