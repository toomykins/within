// One handle is one player's connection. A handle is not thread-safe: every call on it must come from one thread at a
// time. No call throws. Pointers handed out (strings, arrays, resource bytes) stay valid until the next fb_run,
// fb_relogin or fb_close on that handle. Text is as the server sent it: UTF-8, without text macros removed.
//
// The fb_drain_* calls report what changed since they were last called: each fills up to `cap` records and returns how
// many. Call again while the result equals `cap`.
#pragma once
#include <stdint.h>

#if defined(_WIN32)
#define FB_API __declspec(dllexport)
#else
#define FB_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define FB_ABI_VERSION 13
// Set in an atom key that names a mob, clear for an obj. 0 is a valid key: the first obj.
#define FB_MOB 0x80000000u

typedef struct fb_client fb_client;

enum { FB_RUNNING = 0, FB_CLOSED = 1, FB_REBOOT = 2 };             // fb_run
enum { FB_SENT = 0, FB_REFUSED = 1, FB_NEEDS_DIALOG = 2 };         // fb_command
enum { FB_OVER_TURF = 0, FB_OVER_ATOM = 1, FB_OVER_NOTHING = 2 };  // fb_click, fb_drag
enum { FB_PRESS = 1, FB_RELEASE = 2, FB_CLICK = 4 };               // fb_click, together

typedef struct {
    int32_t max_x, max_y, icon_w, icon_h, view_w, view_h;
    int32_t eye_x, eye_y, z;  // the centre of the view, which stops at the map edge; 1-based, 0 = not known yet
    uint32_t self;            // the player's mob key, 0 = none yet
    uint32_t sight, see_invisible;
    int64_t tick_ns;
} fb_world;
typedef struct {
    int32_t x, y, z;  // 1-based
    uint32_t appid;   // 0 is a valid one
    int32_t removed;
} fb_tile;
typedef struct {
    uint32_t key, appid;
    // 1-based; 0 when the atom is not on the map. That is also all a client is told when an atom is deleted or leaves
    // the view: treat it as gone. The same key may come back later as another atom.
    int32_t x, y, z;
    // What the server sent for this atom itself. It is drawn at these offsets PLUS its appearance's, facing `dir`, or
    // its appearance's dir when this is 0.
    int32_t dir, pixel_x, pixel_y, pixel_w, pixel_z;
    int32_t removed;  // the record itself was dropped
} fb_atom;
typedef struct {
    uint32_t key, appid;
    int32_t removed;
} fb_screen;
// One of an atom's filters. What its type has no use for is 0.
typedef struct {
    int32_t type;
    uint32_t icon;  // a resource, 0xffffffff = none
    const char* render_source;
    float size, x, y, offset, repeat, falloff;  // offset: a ripple's radius
    uint32_t flags;                             // or a color filter's space
    uint32_t rgba;                              // or a bloom's threshold and alpha
    float matrix[20];                           // of color and layer
    int32_t blend;
} fb_filter;
typedef struct {
    uint32_t appid;
    uint32_t icon;  // a resource id (fb_resource), 0xffffffff = none
    const char *name, *icon_state, *maptext, *screen_loc, *render_source, *render_target;
    const uint32_t *overlays, *underlays;
    int32_t overlay_count, underlay_count;
    int32_t dir, pixel_x, pixel_y, pixel_w, pixel_z, plane, blend, invisibility, opaque, mouse_opacity;
    int32_t maptext_w, maptext_h, maptext_x, maptext_y;
    uint32_t flags;  // DM appearance_flags
    uint32_t rgba;   // r in the low byte
    int32_t vis_flags;
    int32_t fixed_dir;  // as an overlay, it faces its own dir and not its owner's
    float layer, glide_size;
    float transform[6];
    int32_t has_color_matrix;  // draws with color_matrix (5 rows of r, g, b, a) and not rgba
    float color_matrix[20];
    int32_t has_plane;    // 0: plane says FLOAT_PLANE, which holds for an overlay or image; anything else is on plane 0
    int32_t own_dir;      // as an image, it faces its own dir and not its target's
    int32_t is_override;  // as an image, it is drawn instead of its target
    const fb_filter* filters;  // valid until the next fb_get_appearance
    int32_t filter_count;
} fb_appearance_t;
// One of client.images, on an atom (key) or on a turf (x, y, z, 1-based; x is 0 for an atom).
typedef struct {
    uint32_t id, appid, key;
    int32_t x, y, z;
    int32_t removed;
} fb_image;
enum { FB_HOLDER_ATOM = 0, FB_HOLDER_TURF = 1, FB_HOLDER_IMAGE = 2 };
typedef struct {
    uint32_t key;     // an atom, which need not be on the map
    int32_t x, y, z;  // or a turf, 1-based; x is 0 for an atom
} fb_vis_member;
// Whether the player sees an atom (key; x is 0) or a turf (x, y, z, 1-based): it is in sight and lit.
typedef struct {
    uint32_t key;
    int32_t x, y, z;
    int32_t seen;
} fb_seen;
// The whole vis_contents of one holder, in order. None: it holds nothing any more.
typedef struct {
    int32_t holder;
    uint32_t key;  // the atom's, or the image's id
    int32_t x, y, z;
    int32_t count;
    const fb_vis_member* members;
} fb_vis;
// What the world asks the player's interface to do. Reported in order; the fields a kind does not name are unset.
enum {
    FB_ALERT = 1,         // id, title, text, choices (the buttons)
    FB_INPUT = 2,         // id, title, text, value (the default), types; choices when it picks from a list
    FB_WITHDRAWN = 3,     // id, value ("alert" or "input"): nothing will read an answer
    FB_BROWSE = 4,        // name (the window, "" = the default browser), text (the page), w and h (0 = not stated)
    FB_BROWSE_CLOSE = 5,  // name
    FB_BROWSE_FILE = 6,   // name, data: a file a page may load by that name
    FB_OUTPUT = 7,        // name (control:function), value (its arguments, joined with & and URL-encoded)
    FB_LINK = 8,          // value (a URL to open outside)
    FB_WINSET = 9,        // name (the control, may be ""), value (its parameters)
    FB_WINGET = 10,       // id, name (the control, "" = the client), value (the property): answer with fb_answer_winget
    FB_WINEXISTS = 11,    // id, name: the same, with the control's type, or "" when there is none
    FB_SAVE_FILE = 12,    // id, name, data: a file for the player to keep
};
typedef struct {
    int32_t kind;
    uint32_t id;
    const char *title, *text, *value, *name;
    uint32_t types;
    int32_t w, h, choice_count, is_list;
    const char* const* choices;
    const uint8_t* data;
    int32_t data_len;
} fb_event;
// Something that happens once and is not part of the world's state.
enum {
    FB_SOUND = 1,          // resource and the sound fields; reported once the file has arrived
    FB_SOUND_STOP = 2,     // channel, 0 = all
    FB_FLICK = 3,          // key, or x, y, z when that names a turf; resource, icon_state ("" = none given)
    FB_ANIMATE = 4,        // key, steps, replaces. No steps: the animation is over
    FB_ANIMATE_IMAGE = 5,  // the same; key is the id of an image, which may arrive only after this
};
typedef struct {
    uint32_t from, to;  // appearances, with the atom's own offsets already in them: do not add those of fb_atom
    float ms, delay_ms;
    int32_t loop;    // how often the whole runs, under 1 = for ever. The first step's counts.
    int32_t easing;  // DM's
} fb_step;
typedef struct {
    int32_t kind;
    uint32_t key, resource;
    int32_t x, y, z;  // 1-based, 0 = not a turf
    const char* icon_state;
    int32_t channel, repeat, wait, priority;  // channel 0 = any that is free
    int32_t update, paused;                   // update: changes what the channel is playing, and starts nothing
    float volume, pan, frequency;             // 0..1 and -1..1, with the sound's place worked in; DM's frequency
    int32_t replaces;                         // 0: these steps follow the ones the atom is still running
    int32_t step_count;
    const fb_step* steps;
} fb_effect;
typedef struct {
    const uint8_t* data;
    int32_t length, wav;  // wav 0 = Ogg Vorbis
    double seconds;
    void* handle;
} fb_sound;
typedef struct {
    const char *name, *value;
    uint32_t key;  // the atom a row names
    int32_t is_atom;
} fb_stat_line;
typedef struct {
    int32_t tab_count, selected, line_count;
    const char* const* tabs;
    const fb_stat_line* lines;  // of the selected tab only: a server sends no others
} fb_stat;
typedef struct {
    uint32_t id;
    const char *name, *desc, *category;
    int32_t hidden, no_popup, arg_count;
    const uint32_t* arg_types;
    int32_t src,
        range;  // `set src in`: 0 not set, 1 view, 2 oview, 3 usr.loc, 5 range, 6 orange, 8 usr.contents, 16 world,
                // 32 usr. The range is -1 for as far as the player sees.
} fb_verb;
typedef struct {
    const char* text;     // as a player would enter it in the argument's dialog, or the file's name; NULL is None
    const uint8_t* data;  // NULL unless it is a file
    int32_t length;
} fb_arg;
typedef struct {
    int32_t button;  // 0 left, 1 right, 2 middle
    int32_t ctrl, shift, alt;
    int32_t icon_x, icon_y;        // in the atom's icon, from 1
    int32_t screen_x, screen_y;    // tile of the view, from 1
    int32_t screen_px, screen_py;  // pixel within that tile, from 1
} fb_mouse;

// Whose connection this is, for a `within` that shares the secret (within/net/link.h). Without a name the player stays
// the guest this state_dir makes them.
typedef struct {
    const char* secret;    // at least 32 characters
    const char* name;      // NAME@REALM, or NULL
    const char* address;   // the player's own, IPv4 or IPv6
    uint32_t computer_id;  // with a name only; 0 = none
    uint32_t created_day;  // likewise: when the account was made, in days since 1970-01-01
} fb_link;

FB_API int32_t fb_abi_version(void);
// Connects and logs in as a guest, or with `link` as that player, also in each fb_relogin. Blocks for up to about 10 s.
// NULL on failure, with the reason in err. state_dir holds this player's identity and must not be shared between players.
// cache_dir holds the files of the worlds, one folder per server, and all players may use the same one.
FB_API fb_client* fb_connect(const char* host, uint16_t port, const char* state_dir, const char* cache_dir,
                             const fb_link* link, char* err, int32_t err_cap);
FB_API void fb_close(fb_client*);
// Gives memory that is no longer used back to the system. A login leaves some 15 MB of it. For any thread.
FB_API void fb_trim(void);
// The bytes of C++ memory in use and held, of the whole process. 0 where that is not known.
FB_API void fb_memory(int64_t* used, int64_t* held);
// Handles traffic for `ms` milliseconds, or up to 20 while there is more to read. FB_REBOOT: the world restarted, call fb_relogin.
FB_API int32_t fb_run(fb_client*, int32_t ms);
// Logs in again after FB_REBOOT, and forgets the old world: the drains then report the new one from the start, and
// report nothing as removed. 0, or -1 when refused.
FB_API int32_t fb_relogin(fb_client*);
FB_API const char* fb_end_reason(fb_client*);
FB_API const char* fb_world_name(fb_client*);  // world.name, "" until it is known

FB_API void fb_get_world(fb_client*, fb_world* out);
FB_API int32_t fb_drain_appearances(fb_client*, uint32_t* appids,
                                    int32_t cap);  // new or changed; drain before the rest
FB_API int32_t fb_drain_tiles(fb_client*, fb_tile* out, int32_t cap);
FB_API int32_t fb_drain_atoms(fb_client*, fb_atom* out, int32_t cap);
FB_API int32_t fb_drain_screen(fb_client*, fb_screen* out, int32_t cap);
FB_API int32_t fb_drain_images(fb_client*, fb_image* out, int32_t cap);
FB_API int32_t fb_drain_vis(fb_client*, fb_vis* out, int32_t cap);
// What came into the player's sight or left it. Nothing is seen until this says so. What is outside the view keeps what
// it had.
FB_API int32_t fb_drain_sight(fb_client*, fb_seen* out, int32_t cap);
FB_API int32_t fb_get_appearance(fb_client*, uint32_t appid, fb_appearance_t* out);  // 1 found, 0 not
FB_API const char* fb_next_chat(fb_client*);  // the next chat line, with its markup; NULL when there is none
FB_API const char* fb_skin(fb_client*);       // the world's DMF, "" = none known; NULL = named, still downloading
// A resource's bytes: returns the length, or -1 when it has not arrived. An icon the world put together comes as a
// DMI, an empty one when it cannot be made. The bytes stay valid until the next call that returns a file.
FB_API int32_t fb_resource(fb_client*, uint32_t id, const uint8_t** data);
// The whole world as Fugue's canonical JSON. For tests.
FB_API const char* fb_snapshot(fb_client*);

FB_API int32_t fb_move(fb_client*, int32_t dir);  // one step, as a skin's .north etc. send it
// The mouse on an atom (key) or a turf (x, y, 1-based). `what` adds up FB_PRESS, FB_RELEASE and FB_CLICK; of those, the
// world gets what it subscribed to.
FB_API int32_t fb_click(fb_client*, int32_t what, int32_t over, uint32_t key, int32_t x, int32_t y, const fb_mouse* m);
typedef struct {
    int32_t over;  // FB_OVER_*
    uint32_t key;
    int32_t x, y;  // the turf, or where the atom is; 0 for one on the screen
} fb_spot;
// `src`, pressed before, is dragged onto something else, or with `drop` let go of there. A drop follows the FB_RELEASE.
FB_API int32_t fb_drag(fb_client*, int32_t drop, const fb_spot* src, const fb_spot* over, const fb_mouse* m);
// A typed command line.
FB_API int32_t fb_command(fb_client*, const char* line, char* err, int32_t err_cap);
// The verbs the player can run, by id. Returns how many; -1 = not known yet.
FB_API int32_t fb_verbs(fb_client*, const fb_verb** out);
// The verbs of the thing that looks like this, whatever the player may do with it.
FB_API int32_t fb_atom_verbs(fb_client*, uint32_t appid, const fb_verb** out);
FB_API int32_t fb_carried(fb_client*, uint32_t key);  // is it in the contents of the player's mob?
// Runs a verb of the atom itself.
FB_API int32_t fb_verb_of(fb_client*, uint32_t verb, uint32_t key, const fb_arg* args, int32_t count);
// A verb by its command name with these arguments. A file is sent before the verb is, so keep polling; FB_SENT then
// only says that it is on its way. FB_NEEDS_DIALOG: several things have this verb.
FB_API int32_t fb_run_verb(fb_client*, const char* name, const fb_arg* args, int32_t count);
// One of those verbs with the atom (key) or turf (x, y, 1-based) as its first argument, as a right-click menu sends it,
// and these after it.
FB_API int32_t fb_verb_on(fb_client*, uint32_t verb, int32_t over, uint32_t key, int32_t x, int32_t y,
                          const fb_arg* args, int32_t count);
// The next event; 0 = none. Its pointers last until the next fb_next_event as well as the usual limits.
FB_API int32_t fb_next_event(fb_client*, fb_event* out);
// The next effect; 0 = none. Its pointers last until the next call of this. Drain the world first: an effect may name
// an atom or appearance that came with it.
FB_API int32_t fb_next_effect(fb_client*, fb_effect* out);
// How high OpenDream's client draws this maptext at that width, in pixels.
FB_API int32_t fb_text_height(const char* html, int32_t width);
// A sound file as Ogg or 16-bit WAV, with this frequency and pan worked in. Needs no client and may run on any thread.
// 1 made, 0 not of a kind that can be. Free what was made.
FB_API int32_t fb_make_sound(const uint8_t* file, int32_t length, float frequency, float pan, fb_sound* out);
FB_API void fb_free_sound(fb_sound*);
// Answers an FB_ALERT (a button's text) or FB_INPUT (the text, number or choice). NULL cancels, which only an input
// with the null type allows. 0, or -1 when nothing was sent.
FB_API int32_t fb_answer(fb_client*, int32_t alert, uint32_t id, const char* value);
// Answers an FB_INPUT whose types take a file (0x10), icon (0x200) or sound (0x400) and no text or number. The file is
// sent first, so keep polling. Without data the world gets null, whether or not it allows that. 0, or -1 when the
// question takes no file.
FB_API int32_t fb_answer_file(fb_client*, uint32_t id, const char* name, const uint8_t* data, int32_t length);
// The world's proc waits until each FB_WINGET and FB_WINEXISTS has its answer.
FB_API int32_t fb_answer_winget(fb_client*, uint32_t id, const char* value);
FB_API void fb_get_stat(fb_client*, fb_stat* out);
FB_API int32_t fb_select_stat(fb_client*, int32_t tab);
FB_API int32_t fb_click_stat(fb_client*, uint32_t key, const fb_mouse* m);  // a row that names an atom
FB_API int32_t fb_topic(fb_client*, const char* href);

#ifdef __cplusplus
}
#endif
