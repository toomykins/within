// The var names the game layer reads by. A name written at a call site is turned into an index into
// this table when the code compiles, and each Game resolves the index to the world's interned string once, so a
// per-tick read never looks a name up by its text.
#pragma once
#include <cstddef>
#include <cstdint>

namespace within::game {

// clang-format off
inline constexpr const char* kNames[] = {
    "a", "alpha", "animate_movement", "appearance_flags", "b", "blend_mode", "c", "channel", "ckey", "client", "color", "d", "density",
    "dir", "e", "environment", "eye", "f", "falloff", "file", "filters", "frequency", "gender", "glide_size", "icon", "icon_state", "icon_w", "icon_z", "infra_luminosity",
    "images", "invisibility", "layer", "loc", "luminosity", "maptext", "maptext_height", "maptext_width",
    "maptext_x", "maptext_y", "mob", "mouse_drag_pointer", "mouse_drop_pointer", "mouse_drop_zone", "mouse_opacity", "mouse_over_pointer",
    "name", "opacity", "overlays", "override", "pan", "pixel_w",
    "pixel_x", "pixel_y", "pixel_z", "plane", "priority", "render_source", "render_target", "repeat", "screen",
    "screen_loc", "see_in_dark", "see_invisible", "sight", "status", "suffix", "text", "transform", "underlays", "verbs", "view",
    "vis_contents", "vis_flags", "volume", "wait", "x", "y", "z",
};
// clang-format on
inline constexpr size_t kNameCount = sizeof kNames / sizeof kNames[0];

namespace detail {
consteval bool sameText(const char* a, const char* b) {
    for (; *a && *a == *b; ++a, ++b) {}
    return *a == *b;
}
consteval uint16_t nameIndex(const char* s) {
    for (size_t i = 0; i < kNameCount; ++i)
        if (sameText(kNames[i], s)) return uint16_t(i);
    throw "name missing from kNames";
}
}  // namespace detail

// A name from kNames, checked when the code compiles.
struct Name {
    uint16_t idx;
    consteval Name(const char* s) : idx(detail::nameIndex(s)) {}
    const char* text() const { return kNames[idx]; }
};

}  // namespace within::game
