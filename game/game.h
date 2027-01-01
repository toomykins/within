// The game layer: the seam between the interpreter and the wire. One thread owns the heap and runs both the
// DM scheduler and everything in this file; within/net's IO thread hands it events and takes frames, and
// nothing else touches interpreter state (docs/ARCHITECTURE.md, "Threads"). The interpreter reaches back
// out only through vm::Host.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <functional>
#include <optional>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

#include "core/heap.h"
#include "net/server.h"
#include "proto/messages.h"
#include "appr.h"
#include "bundle.h"
#include "keyed.h"
#include "names.h"
#include "vm/host.h"
#include "vm/interp.h"
#include "vm/program.h"
#include "dmb/dmb.h"
#include "dmb/rsc.h"
#include "wire.h"

namespace within::game {

constexpr uint8_t kRefFile = 5;       // a place in the resource list, as a verb argument or an input() answer
constexpr uint32_t kNoFile = 0xffff;  // the place of a file the server refused

// What the appearance-effect lift declined to put on the wire, by reason.
std::map<std::string, int> fxRefusals();
void resetFxRefusals();
// DM's expansion of a colour-matrix list (9/12/16/20 numbers or 3/4 colours) to the wire's 20 slots.
bool colorMatrix20(const std::vector<Value>& args, float (&m)[20]);

// Wall time spent per tick in each phase, in microseconds, since the last drain.
struct TickMetrics {
    std::vector<double> vm, broadcast, pump, total;
    std::vector<uint64_t> wire;  // bytes queued to clients per tick
    uint64_t overBudget = 0;     // ticks that took longer than tick_lag
    uint64_t ticks = 0;
};

struct OutFrame {
    uint16_t type = 0;
    Bytes body;
};

// Asked for from outside the game thread, as by a signal handler, whatever world is up at that moment.
struct Requests {
    std::atomic<bool> stop{false};
    std::atomic<bool> reboot{false};  // world.Reboot(3), which the world may refuse
};

// An object-array update as the frames it goes out in.
std::vector<Bytes> splitInView(proto::InView08 all);

struct Config {
    std::string dmbPath;  // the compiled world; its .rsc is the sibling with that extension
    std::string bindAddr;
    uint16_t port = 0;
    std::string guestCkey;                                       // pins every guest identity
    std::string linkSecret;                                      // see net::ServerConfig
    std::function<void(const std::string&, uint32_t)> onLinked;  // likewise; must outlive the Game
    std::string hubHost;
    uint16_t hubPort = 0;
    int tickMs = 0;                // 0 = the world's own tick_lag
    std::string rscPath;           // empty = the sibling of dmbPath
    std::string workDir;           // from the world's folder; empty = that folder
    std::vector<uint16_t> ports;   // tried in turn when `port` is 0; empty = any free one
    std::string params;            // what world.params starts as, as in a URL's query
    bool invisible = false;        // world.visibility is 0 once /world/New returns or sleeps
    Requests* requests = nullptr;  // looked at between ticks; must outlive the Game
    std::function<void()> onTick;  // called on the game thread after each tick
    vm::SecurityLevel security = vm::SecurityLevel::Ultrasafe;  // what the world's code may do to this machine
    bool logText = false;                                       // log every line of text sent to a client
    std::function<void(const std::string&)> log;
};

// What the burst for one session settled on, kept for the moves and view diffs that follow.
struct MobState {
    uint32_t wireAppid = 0;  // the appid the own mob is bound to on the wire
    Bytes mob26;             // its 0x26 body as sent at login
    uint32_t bound = 0;
    uint8_t lastDir = 2;  // the facing the client was last told for its own mob
    int selfRef = 0;
    uint16_t selfNetid = 0;
    int mobX = 1, mobY = 1, mobZ = 1;  // the turf the body stands on, through any containers (0 on none)
    int eyeX = 1, eyeY = 1;            // the eye tile as the client holds it (pinned on a map the view covers)
    int eyeTX = 1, eyeTY = 1;          // the tile the eye resolves to, before a small map pins it
    bool live = false;                 // the client holds a view (the eye reached a turf)
    bool cont = false;                 // the body is inside another atom
    bool selfHeld = true;              // the client holds the player's own mob record
    uint8_t eyeKind = 1;               // 1: the eye is the body on a turf; 0: an atom the eye block names
    uint8_t eyeType = 0;
    bool eyeContainer = false;  // the eye block names the container the body is in, not an eye the world set
    const void* eyeKey = nullptr;
};

// Where the player's view stands now: the turf the eye resolves to. The eye is client.eye when the world set it to
// another atom, else the body, which sees from the outermost turf it is on through its containers.
struct EyeSpot {
    bool turf = false;        // the eye reaches a turf
    int x = 0, y = 0, z = 0;  // that turf
    bool mapValid = false;    // the body reaches a turf of its own
    int mapX = 0, mapY = 0, mapZ = 0;
    bool cont = false;       // the body is inside another atom
    bool container = false;  // the eye block names the container the body is in
    uint8_t kind = 1;        // 1: the body on a turf; 0: an atom the eye block names
    uint8_t type = 0;        // the named atom's DM value tag: 1 turf, 2 obj, 3 mob
    Value atom;              // the named obj or mob
};

constexpr uint8_t kVisItemTurf = 1;

// One thing a holder's vis_contents names: a turf by its flat cell index (1) or an atom by its object slot (2).
struct VisItem {
    uint8_t type = 0;
    uint32_t value = 0;
    bool operator==(const VisItem& o) const { return type == o.type && value == o.value; }
};

// One in-view atom as the client last heard it: where it stood and which way it faced.
struct ViewEnt {
    Value obj;  // held for the life of the session
    uint32_t slot = 0;
    uint16_t ref = 0;
    int x = 0, y = 0, z = 1;
    uint8_t dir = 2;
    bool isMob = false;
    uint32_t appid = 0;
    uint64_t icon = 0;  // hashes of the icon_state (of a mob) and of the overlays last sent
    uint64_t ovSig = 0;
    uint64_t sig = 0;             // the appearance vars last sent (Game::atomSig)
    uint64_t poseAt = 0;          // Game::SigEntry::pose of the state all of those were read from
    const void* sigAt = nullptr;  // the SigEntry, good while sigGen is Game::sigGen_
    uint64_t sigGen = 0;
    uint64_t met = 0;               // the last walk of the view that found it there
    bool holds = false;             // its vis_contents names something
    std::vector<VisItem> vis = {};  // the vis_contents last sent
    uint64_t staleSince = 0;  // WITHIN_VIEW_AUDIT: the tick this entry was first found out of date, 0 when current
    int16_t px[4] = {0, 0, 0,
                     0};  // pixel_x, pixel_y, pixel_w, pixel_z last sent; they ride the record, not the appearance
};
inline const void* keyOf(const ViewEnt& e) { return e.obj.isHeap() ? e.obj.ptr() : nullptr; }

struct Session {
    net::ConnId id = 0;
    std::string ckey;
    // What the appearance bookkeeping files this client under. A ckey is not unique (a guest names its own id, an
    // account may log in twice), and two clients sharing one record would free definitions the other still holds.
    std::string apprId;
    const std::string& apprKey() const { return apprId.empty() ? ckey : apprId; }
    uint32_t major = 515;
    uint16_t buildMinor = 0;
    enum class Phase { AwaitBan, AwaitMob, AwaitProd, Drain, Live, Closed } phase = Phase::AwaitProd;
    bool admitted() const { return phase != Phase::Closed && phase != Phase::AwaitBan; }  // it has, or gets, a client
    uint32_t computerId = 0;
    std::string peerAddr;  // the client's IP, as client.address reads it
    uint32_t clientMajor = 516;
    // The build it announced in extra1's high half; 0 when it sent none.
    uint32_t clientBuild = net::kServerBuild;
    float clientZone = 0;  // hours ahead of UTC, as the client announced it
    Value client, mob;     // references into the interpreter heap, held for the life of the session
    // The atom the last hover report named and the arguments its MouseEntered got.
    struct Hover {
        Value object, loc, control, params;
    } hover;
    MobState ms;
    std::vector<OutFrame> burst;
    size_t iCD = 0, i38 = 0, tail = 0;
    bool ended = false;  // its client was deleted: it is sent what is queued, a goodbye, and closed
    bool sawB7 = false, sent6A = false;
    Bytes tail6A;
    Bytes ack09Tail;
    std::set<uint32_t> sent26;
    std::map<uint32_t, Bytes> held26;
    std::chrono::steady_clock::time_point prodDeadline, drainDeadline;
    std::vector<net::Event> queued;  // frames that arrived before the burst finished
    std::vector<net::Event> inbox;   // a live session's frames, answered at the next tick after its sleepers
    Keyed<ViewEnt> view;             // the placed movables the burst registered
    // What a ListResolve named that the wire cannot carry back by itself (an atom outside the view, a string): keyed
    // by (kind << 32 | value), the pair the verb's tag-0 argument then returns. Cleared by each ListResolve.
    std::unordered_map<uint64_t, Value> listResolved;
    uint32_t nextSlot = 0;
    // The ids an obj is announced under: its slot in the server's obj table and its creation number.
    struct CreatedId {
        uint32_t appid = 0, slot = 0;
        uint16_t ref = 0;
    };
    // Objs a flick() named before they came into view: the ids it used, taken by the obj's entry (or given back).
    std::map<const void*, CreatedId> flickIds;
    bool ownSeeded = false;
    Value eyeStale;  // the client.eye a change of body left behind: not an eye the world chose
    // The sight, see_in_dark and see_invisible the client last heard; a part is unknown until it is sent.
    struct SentVision {
        bool sightKnown = false, visionKnown = false;
        uint32_t sight = 0;
        uint8_t seeInDark = 0, seeInvisible = 0;
    } sentVision;
    // The tick and client-frame lengths (ms) the client last heard in a 0x0037; -1 until the burst sends them.
    struct SentMetric {
        int tick = -1, frame = -1;
    } sentMetric;
    bool ownNoTurf = false;  // the last transfer put the player's body on no turf: the next pose on one places it
    std::string lastOwnIcon;
    uint64_t lastOwnOvSig = 0, lastOwnPose = 0;
    std::pair<Bytes, uint32_t> burstOwn;  // the own mob's look as the login burst sent it, and its id there
    uint64_t lastOwnSig = 0;              // Game::atomSig of the own mob as last sent
    uint64_t lastOwnDir = 0;              // Game::dirSig within it
    int16_t lastOwnPx[4] = {0, 0, 0, 0};
    struct Win {
        bool set = false;
        int x0 = 0, y0 = 0, sx = 0, sy = 0, z = 1;
        int viewW = 0, viewH = 0;  // visible dimensions announced in the bounds record
        bool operator==(const Win&) const = default;
    } win;                           // the map window the client holds
    Win visWin;                      // the window whose turfs' vis_contents the client was told of
    std::vector<uint32_t> winCells;  // the appearance id of each cell of `win`, row by row
    // A file or a bundle for the client (transfer.cpp).
    struct Transfer {
        std::shared_ptr<Bundle> bundle;  // or, without one:
        RscFile file;
        std::string params;
        uint32_t sent = 0;  // packets, the offer the first
        bool ciphered = false;
        net::ResourceCipher cipher{0};
        uint32_t id() const { return bundle ? bundle->id : file.id; }
        uint64_t size() const { return bundle ? bundle->packed : file.size; }
        size_t words() const { return 8 + (bundle ? bundle->order.size() : 0); }
    };
    std::deque<Transfer> rscWaiting;  // only the first may have been offered
    std::deque<Transfer> rscActive;   // asked for
    size_t rscWords = 0;              // Transfer::words of rscWaiting
    uint32_t rscNow = 0;              // messages about files answered since the last pump
    bool rscRefused = false;          // the session is over for asking what cannot be given
    uint64_t rscDecls = 0, rscOffered = 0, rscRequests = 0, rscFrames = 0;  // what the client has asked for
    std::set<uint16_t> verbsSent;  // verb ids this client has been told; an id is defined once, before its first use
    // client.screen as the client last heard it, in list order. Raw pointers: the session holds no reference, so
    // an object the world drops dies when DM says it does; `tag` is the id word the pointer had when it was added.
    struct ScreenEnt {
        const void* key = nullptr;
        uint32_t tag = 0;
        uint32_t slot = 0, appid = 0;
        uint16_t ver = 0;
        std::vector<VisItem> vis = {};  // the vis_contents last sent
        uint64_t built = 0;             // Game::Look::stamp of the build the client last heard
        bool holds = false;             // it had a vis_contents then
        bool mints = false;             // it was told by a number that follows Game::mint_
        const void* sigAt = nullptr;    // same lifetime as ViewEnt::sigAt
        uint64_t sigGen = 0;
    };
    friend const void* keyOf(const ScreenEnt& e) { return e.key; }
    Keyed<ScreenEnt> screen;
    // Whether client.screen, or the look of a thing on it, may have changed since screenDrive() last went through it, and
    // the clocks it read then.
    struct ScreenSeen {
        bool stale = true;
        bool whole = false;  // it came to its end
        bool holds = true;   // a thing on it has a vis_contents
        bool mints = false;
        size_t mint = 0;
        uint64_t freed = 0, dirAt = 0;
    } screenSeen;
    // usr.contents as the client last heard it: the obj and the slot and appearance it was bound under.
    struct InvEnt {
        const void* key = nullptr;
        uint32_t tag = 0;
        uint32_t slot = 0, appid = 0;
        uint16_t ref = 0;
        int gone = 0;      // ticks since it left the contents without being seen in view
        uint64_t sig = 0;  // the appearance vars it was bound with
    };
    std::vector<InvEnt> inv;
    // client.images the client holds: wire image id, appearance and loc as last sent.
    struct ImgSent {
        const void* key = nullptr;
        uint32_t tag = 0;
        uint32_t id = 0, appid = 0;
        uint8_t locKind = 0;
        uint32_t loc = 0;
        uint64_t built = 0;  // Game::Look::stamp of the build the client last heard
    };
    friend const void* keyOf(const ImgSent& e) { return e.key; }
    Keyed<ImgSent> images;
    uint32_t nextImageId = 0;
    // client.images as Game::knownTo_ has it: what is in the list, and what left it since the client was last told.
    std::vector<uint64_t> imagesIn;
    std::vector<const void*> imagesLeft;
    // The turf cells of `win` as last heard, one signature each, row by row.
    std::vector<uint64_t> cellSig;
    // The cells a refresh gave a new appearance since `win` was sent, by their index in it: the id each now has.
    std::map<size_t, uint32_t> cellLive;
    std::vector<uint32_t> cellArea;  // the registry index of the area of each of those cells, as last heard
    // The areas the client holds, by registry index, and the look of each as last told: those of the window it has and
    // of the one before.
    std::map<uint32_t, uint64_t> areas;
    // animate() chains running on atoms this client sees, until the closing frame has gone out.
    struct AnimStep {
        float time = 0;
        int32_t loop = 1;
        uint8_t easing = 0;
        uint32_t flags = 0;
        uint16_t tag = 0;
        uint32_t from = 0, to = 0;
        // The first step of a sequence (a call that did not continue another): when it starts, in deciseconds after the
        // chain began, and how long one pass of the sequence takes.
        bool head = false;
        float at = 0, pass = 0;
    };
    struct AnimRun {
        const void* key = nullptr;
        uint32_t keyTag = 0;
        uint8_t kind = 0;
        uint32_t ref = 0;
        uint16_t ver = 0;
        std::vector<AnimStep> steps;
        long beganTick = 0, calledTick = -1;  // when it began, and when a call last changed it
        long closeTick = -1;                  // the tick the closing frame goes out; -1 for a chain that loops for ever
        bool dirty = false;                   // changed this tick; its frame has not gone out
        std::vector<OutFrame> frames;         // appearances the steps name
    };
    std::vector<AnimRun> anims;
    std::vector<AnimRun> animStops;  // stopped this tick: each is closed with the tick's frame
    // The chains it was told of when it joined, on its own body, and on the turfs in its window (chains.cpp).
    bool chainsMet = false;
    const void* chainSelf = nullptr;
    std::set<const void*> turfsMet;
    // vis_contents: atoms off the map that a holder shows, turfs a holder names, turfs whose list changed.
    struct VisObj {
        const void* key = nullptr;
        uint32_t tag = 0;
        uint32_t slot = 0, ver = 0, appid = 0;
        uint64_t sig = 0;
        bool isMob = false, seen = false;
        std::vector<VisItem> vis;  // what it shows itself, as last told
    };
    friend const void* keyOf(const VisObj& e) { return e.key; }
    Keyed<VisObj> visObjs;
    std::vector<uint32_t> visRemote;
    // What the client was told of a turf that shows something or is named by a holder, by flat cell. Such a turf is in
    // the window, where refreshTurfs() sees its changes, or in visRemote.
    struct VisTurf {
        std::vector<VisItem> items;
        uint64_t sig = 0;  // Game::turfSig then
    };
    std::map<uint32_t, VisTurf> visTurfItems;
    std::vector<uint32_t> visTurfCells;         // ordered keys of visTurfItems, rebuilt after a membership change
    std::unordered_set<uint32_t> visTurfNames;  // the slots of the objects visTurfItems names, when known
    bool visTurfNamesKnown = false;
    std::vector<uint32_t> visTurfPending;  // by flat cell
    std::vector<OutFrame> afterCells;      // frames that follow the tick's cell refresh
    bool emptyInView = false;              // an object flick leaves an empty object update on the tick after it
    // The last walk of the view, while `view` is what it left: from where, and the clocks it read. Game::viewDiff().
    struct Walk {
        bool stands = false;
        bool holds = false;  // something in view has a vis_contents
        const void* mob = nullptr;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, z = 0;
        uint64_t map = 0, at = 0, dirAt = 0;  // Game::tilesGen_, tileClock_ and dirSideGen_
        size_t mint = 0;                      // of Game::mint_
        bool sameEye(const Walk& o) const {
            return mob == o.mob && x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1 && z == o.z && map == o.map;
        }
    } walk;
    // What refreshTurfs() last compared: how far it had read Game::turfLog_, and the clocks. Good for the window it was
    // done on, with its areas and the areas' looks.
    struct Ground {
        bool done = false;                  // for every cell of `win`
        bool loose = false, mints = false;  // something cannot be kept, or follows mint_
        uint64_t at = 0, map = 0, areas = 0, areaLooks = 0, dirAt = 0;
        size_t mint = 0;
        long tick = -1;
    } ground;
    // The tiles nameTurfs() reads that name a turf outside of them, for the eye they were found for and with
    // Game::turfLog_ read up to `at`. Looked for once the eye has stood still for a tick.
    struct Naming {
        bool known = false;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, z = 0;
        long since = 0;  // the tick the eye came there
        uint64_t at = 0, map = 0;
        std::vector<uint32_t> out;
    } naming;
    // While a tick's diff runs, its frames wait here so the object-array updates can go out as one.
    bool hold = false;
    std::vector<OutFrame> held;
    MobTick mobTick;                                 // the changes of the tick to the mobs in view, until sendMobTick()
    std::vector<OutFrame> early;                     // what the world sent the client before the burst finished
    std::set<std::string> popups;                    // lowercased ids of the windows browse() opened for this client
    std::map<std::string, std::string> dynControls;  // controls winclone/winset made: lowercased id -> skin type
    uint32_t minted = 0;                // how many minted resources (Game::mint_) the client has been told of
    bool listSent = false;              // the compiled resource list has gone out, so minted ordinals can follow it
    const void* clientVerbs = nullptr;  // the verb set on the "client" appearance the client last heard
    // The file the client is giving (upload.cpp).
    struct Upload {
        uint32_t resId = 0;  // 0: none
        uint8_t kind = 0;
        uint32_t size = 0, got = 0, next = 0, packets = 0;
        std::string name, path;
    } upload;
    // The info panel as the client last heard it.
    struct StatState {
        bool seeded = false;  // the login binding went out
        std::vector<std::string> tabs;
        std::string active;        // the tab whose rows `rows` are
        std::vector<Bytes> rows;   // label and value of each row
        std::vector<Value> lists;  // the list of a row that shows one: the row is sent again for another list only
        // The atoms out of view that rows named, by (kind << 32 | ref): id and key.
        std::unordered_map<uint64_t, std::pair<uint32_t, uint16_t>> named;
        std::string selName;  // the tab the client picked; empty until it picks one
        uint16_t selIdx = 0;
        uint8_t token = 1;  // echoed in every frame
        bool switched = false, dueNow = false;
        // The mob the client drives was replaced: the rows it holds belong to the old one and the next frame starts
        // the panel over. pendingBind is the mob's binding frame, held back so that frame can carry the new rows.
        bool reset = false;
        Bytes pendingBind;
        std::chrono::steady_clock::time_point next;
    } stat;
};

// How far a view reaches from the viewer on each axis; a "WxH" view reaches W/2 one way and W-1-W/2 the other.
struct ViewExtent {
    int loX = 2, hiX = 2, loY = 2, hiY = 2;
    int width() const { return loX + hiX + 1; }
    int height() const { return loY + hiY + 1; }
    bool contains(int dx, int dy) const { return dx >= -loX && dx <= hiX && dy >= -loY && dy <= hiY; }
};

class Game final : public vm::Host {
public:
    Game();
    ~Game() override;

    // Loads the world and builds the interpreter; the world is started by run() or startWorld().
    bool load(const Config& cfg, std::string& err);
    bool listen(std::string& err);
    uint16_t port() const { return server_ ? server_->port() : 0; }
    // The tick loop. Returns when asked to stop or the world ends, with its players told. After a Reboot the host hands
    // what outlives the world to a new Game and runs that.
    vm::Ending run();
    struct Carried {
        std::unique_ptr<net::Server> server;
        std::vector<net::Event> connects;  // logins the old world never got to
        std::deque<net::Event> topics;
        std::string logFile;
    };
    Carried handOver();
    void takeOver(Carried c);
    // Advances every pump and tick; a watchdog reads it to see the game thread stuck in one call.
    std::atomic<uint64_t> heartbeat{0};

    // ---- the pieces run() is made of, public so a test can drive them without a socket ----
    void startWorld();
    void pump();       // one poll of the network; advances each session's own state
    void stepClock();  // one tick of the world, then the per-client view diff
    // The world-init burst a fresh guest would be sent, with the mob it was bound to. Test seam.
    std::vector<OutFrame> buildBurstFor(Session& s);
    // Connects a guest to the running world (no socket) and returns the burst it would be sent.
    std::vector<OutFrame> burstForGuest(const std::string& ckey, uint32_t major);
    bool booted() const { return booted_; }
    // Every frame sent to a session, as it is sent. Test seam; the socket is optional while it is set.
    std::function<void(const std::string& ckey, uint16_t type, const Bytes& body)> frameTap;
    // A live session with no socket behind it: the burst is built and kept, nothing is sent. Test seam.
    Session* addLocalGuest(const std::string& ckey, uint32_t build = net::kServerBuild);
    // Test seam: delivers a Topic as the first live session's client, "@mob" standing for \ref of its mob.
    bool injectTopic(std::string href);
    // Test seam: delivers a raw c2s frame to the first live session through the same inbox a socket frame takes,
    // `copies` times before the inbox is answered once, under the fault guard. False with no live session.
    bool injectFrame(uint16_t type, Bytes body, size_t copies = 1);
    // Test seam: disconnects every session the way a closed socket would.
    void dropAllSessions();
    // Test seam: delivers a c2s 0x000b/0x000c/0x003d/0x0073 as the first live session's client.
    bool injectResync(uint16_t type, const std::vector<uint32_t>& ids);
    // Test seam: delivers a mouse command as the first live session's client.
    bool injectClick(const proto::Click& c);
    bool injectMouseExt(const proto::MouseExt& m);
    bool injectHover(const proto::MouseHover& m);
    bool injectSet(const std::string& spec);
    // Takes the timings gathered since the last call.
    TickMetrics drainMetrics();
    int tickLagMs() const;
    size_t sessionCount() const { return sessions_.size(); }
    std::string describeSessions();
    const net::ServerStats* netStats() const { return server_ ? &server_->stats() : nullptr; }

    // vm::Host
    void output(const Value& recv, const std::string& text) override;
    void outputSound(const Value& recv, const Value& sound) override;
    void animateBegin(const Value& target) override;
    void animate(const Value& arglist, const Value& target, bool named) override;
    void animateStop(const Value& target) override;
    void flick(const Value& atom, const Value& state) override;
    void link(const Value& recv, const std::string& url) override;
    void browse(const Value& recv, const Value& body, const std::string& params) override;
    void browseRsc(const Value& recv, const Value& file, const std::string& name) override;
    uint32_t fileOrdinal(const Value& file) override;
    void outputControl(const Value& recv, const std::string& value, const std::string& control) override;
    void outputFile(const Value& recv, const Value& file, const std::string& control) override;
    void winset(const Value& recv, const std::string& control, const std::string& params) override;
    void winclone(const Value& recv, const std::string& templ, const std::string& clone) override;
    void winshow(const Value& recv, const std::string& window, bool show) override;
    void sendFile(const Value& recv, const Value& file, bool named, const std::string& name, bool run) override;
    uint32_t askWinexists(const Value& target, const std::string& id) override;
    std::string winexists(const Value& player, const std::string& id) override;
    uint32_t askWinget(const Value& target, const std::string& control, const std::string& params) override;
    uint32_t askAlert(const vm::AlertQuery& q) override;
    uint32_t askMeasureText(const Value& client, const std::string& text, const std::string& style,
                            uint16_t width) override;
    uint32_t askInput(const vm::InputQuery& q) override;
    vm::QueryPoll pollQuery(uint32_t ticket) override;
    void dropQuery(uint32_t ticket) override;
    void clientEnded(const Value& client) override;

    // Time spent deciding which cells of the clients' windows changed, summed over every tick since the last reset.
    uint64_t cellRefreshNs() const { return cellRefreshNs_; }
    void resetCellRefreshNs() { cellRefreshNs_ = 0; }

    vm::Interp& interp() { return *interp_; }
    const dmb::Dmb& dmb() const { return *dmb_; }

private:
    friend struct Init;
    // ---- init.cpp ----
    struct Layout;
    struct SigEntry;
    void loadSkin();
    uint64_t turfKindSig(Atom* t);
    Bytes turfFlyweight(uint32_t appid, int type, Atom* rep,
                        const std::function<uint32_t(const Bytes&)>* sink = nullptr);
    uint32_t ownApprId(const Session& s, const Bytes& content);
    uint32_t turfCellAppid(Session& s, int x, int y, int z, std::map<std::pair<int, uint64_t>, uint32_t>& memo);
    void slideWindow(Session& s, int eyeX, int eyeY, int mobZ);
    struct PlacedType {
        std::string path;
        bool movable = false, isMob = false;
        size_t first = 0;  // the first ordinal of this path
    };
    std::vector<PlacedType> placedTypes_;                      // by type ordinal
    Layout makeLayout(int x0, int y0, int sx, int sy, int z);  // of the map window at 0-based (x0, y0)
    // The view of `s`'s client (client.view as it stands), or the world's when there is no session.
    ViewExtent viewExtent(const Session* s = nullptr) const;
    bool clientViewOverride(int& radius) const;
    // Whether the view is the one a world that declares none gives a map of up to 21 by 21 tiles: all of it.
    bool showsWholeMap(const ViewExtent& e) const;
    int iconSize() const;
    std::string worldName() const;
    std::string worldMobPath() const;
    const dmb::Appearance* appearanceForTruePath(std::string path) const;
    const dmb::Appearance* appearanceForType(std::string path) const;
    const dmb::Appearance* findApprTrue(std::string path) const;
    const dmb::Appearance* findApprType(std::string path) const;
    Bytes floorAppearance(uint32_t appid) const;
    Atom* registryArea() const;
    uint64_t areaSig(Atom* area, const SigEntry** from = nullptr);
    uint64_t areaSigRaw(Atom* area);
    uint32_t areaIndexAt(int x, int y, int z) const;
    Atom* areaByIndex(uint32_t index);
    AreaBinds bindAreas(Session& s, const std::set<uint32_t>& which, std::vector<Bytes>& looks);
    void watchArea(uint32_t index);
    Bytes areaAppearance(uint32_t appid, const std::function<uint32_t(const Bytes&)>* sink, Atom* area = nullptr);
    ApprAttrs attrsFor(const dmb::Appearance* a) const;
    void liveLook(const Value& obj, const dmb::Appearance* ap, ApprArgs& a);
    // ---- fx.cpp ----
    void applyRuntimeFx(const Value& obj, ApprAttrs& attrs);
    bool isType(const Value& v, const char* path) const;
    Value keyOf(const char* s) const;
    bool transformOf(const Value& v, float (&m)[6]);
    bool colorMatrixOf(const Value& v, float (&m)[20]);
    bool wireFilter(const Value& arglist, ApprFilter& out);
    std::vector<ApprFilter> filtersOf(const Value& v);
    int placedCount(bool mobsOnly) const;
    std::string typeDefaultName(int type) const;
    Bytes movableFlyweight(uint32_t appid, const std::string& path, bool isMob, const Value& obj,
                           const std::function<uint32_t(const Bytes&)>* sink = nullptr, bool withPixel = false);
    void readPixels(const Value& obj, int16_t (&px)[4]) const;
    Atom* placedObjAt(int x, int y, int z, const std::string& path);
    bool movablePath(const std::string& p) const;
    static Bytes verbEntryFrame(const dmb::VerbInfo& v);
    // ---- game.cpp ----
    void onEvent(net::Event& e);
    void queueTopic(net::Event& e);
    void runTopics();
    void runTopic(const net::Event& e);
    void onConnected(net::Event& e);
    void askBan(Session& s, bool linked);
    void answerBan(Session& s, const Value& banned);
    void startSession(Session& s);
    void beginSession(Session& s);
    void adoptClientMob(Session& s);
    void bindMob(Session& s);
    void onFrame(Session& s, net::Event& e);
    void tickSession(Session& s);
    void answerInbox(Session& s);
    void answerInbox();
    void sendPhase(Session& s, size_t from, size_t to);
    void sendFrame(Session& s, uint16_t type, const Bytes& body);
    void deliver(Session& s, uint16_t type, const Bytes& body);
    void sendReply(Session& s, uint16_t type, const Bytes& body);
    void send6ATail(Session& s);
    void answerQueued(Session& s);
    void send26(Session& s, const Bytes& body);
    void flush26(Session& s, uint32_t appid);
    void finishBurst(Session& s);
    void handleMove(Session& s, uint8_t dir);
    void handleResync(Session& s, uint16_t type, const std::vector<uint32_t>& ids);
    // ---- input.cpp ----
    void handleVerb(Session& s, const proto::VerbInvoke& v);
    void handleClick(Session& s, const proto::Click& c);
    void handleMouseExt(Session& s, const proto::MouseExt& m);
    void handleHover(Session& s, const proto::MouseHover& m);
    void runMouseProc(Session& s, const char* kind, std::vector<Value> args);
    int viewZ(Session& s);
    Value mouseAtom(Session& s, const proto::MouseRef& r, bool anyOpacity = false);
    Value mouseValue(Session& s, const proto::MouseValue& v);
    Value screenObject(Session& s, uint32_t slot);
    Value objBySlot(Session& s, uint32_t slot);
    bool argInScope(const Session& s, const dmb::ArgSpec& spec, Atom* usr, Atom* t);
    const char* verbArgsRefused(const Session& s, const dmb::VerbInfo& vi, const std::vector<Value>& args);
    void handleTopic(Session& s, std::string href);
    Value resolveVerbSrc(Session& s, uint8_t kind, uint32_t ref);
    Value verbArgValue(Session& s, const proto::VerbArg& a);
    void onListResolve(Session& s, const Bytes& body, bool choices);
    bool verbSrcAdmits(const Session& s, uint8_t head, uint8_t src, const Value& usr, const Value& target);
    bool isTypePath(const Value& v, const char* root) const;
    bool inContentsOf(const Value& usr, const Value& target) const;
    Value clickableOn(Atom* turf);
    void handleResourceAnnounce(Session& s, const Bytes& body);
    void handleResourceRequest(Session& s, const Bytes& body);
    bool roomFor(const Session& s, size_t files) const;
    Session::Transfer unqueue(Session& s, std::deque<Session::Transfer>::iterator at);
    void queueTransfer(Session& s, Session::Transfer t);
    void offerNext(Session& s);
    bool sendOffer(Session& s, Session::Transfer& t);
    bool sendPacket(Session& s, Session::Transfer& t);
    void refuseClient(Session& s, const std::string& why);
    struct Minted;
    RscFile fileOf(const dmb::RscResource& r) const;
    RscFile fileOf(const Minted& m) const;
    bool fileAt(uint32_t ordinal, RscFile& f) const;
    bool fileById(uint32_t id, RscFile& f) const;
    void sendFiles(const std::vector<Session*>& live);
    static Bytes givenBytes(const std::string& path);
    void viewDiff(Session& s);
    void visionDiff(Session& s);
    void metricDiff(Session& s);
    std::pair<int, int> metricNow(const Session& s);
    // ---- ui.cpp ----
    struct Pending {
        net::ConnId sess = 0;
        enum Kind : uint8_t { Winget, Alert, Input, Measure } kind = Winget;
        uint32_t wireId = 0;
        vm::QueryPoll poll;
        bool hasChoices = false;
        std::vector<std::string> choices;
        std::vector<Value> choiceValues;
        bool hasResolved = false;  // a 0x0063 named a member; the kind-0 answer that follows means it
        Value resolved;
        std::chrono::steady_clock::time_point asked;
    };
    Session* sessionFor(const Value& v);
    std::vector<Session*> sessionsFor(const Value& recv);
    void sendUi(Session& s, uint16_t type, const Bytes& body);
    void flushEarly(Session& s);
    bool fileBytes(const Value& file, std::string& name, Bytes& data, uint32_t& resId, uint8_t& kind, bool& compiled,
                   std::string* large = nullptr);
    bool largeFile(const std::string& path, RscFile& f);
    bool largeCopy(const std::string& path, Minted& m);
    bool pushFile(const Value& recv, const Value& file, const std::string& params, const std::string* name = nullptr);
    uint32_t askControl(const Value& target, const std::string& control, const std::string& params, bool exists);
    bool resourceOrdinal(const Value& file, std::string& defName, uint32_t& ord, uint32_t& resId, uint8_t& kind,
                         size_t& size);
    struct FileNote {
        struct Stamp {
            uint64_t inode = 0;
            int64_t size = 0, sec = 0, nsec = 0, changed = 0;
            bool operator==(const Stamp&) const = default;
        } stamp;
        uint32_t ord = 0, resId = 0;
        uint8_t kind = 0;
        size_t size = 0;
    };
    static FileNote::Stamp stampOf(const struct stat& f);
    struct LargeFile {
        FileNote::Stamp stamp;
        bool stands = false;  // the file was old enough for its stamp to be trusted
        uint32_t id = 0;
        std::weak_ptr<const OpenFile> open;
    };
    std::unordered_map<std::string, LargeFile> large_;     // the large files the world pushed, by path
    std::unordered_map<std::string, FileNote> fileNotes_;  // what resourceOrdinal() found, by file name
    std::unordered_map<uint32_t, uint32_t> refAt_;         // resource id -> its first place in resourceRefs
    std::unordered_map<uint32_t, uint32_t> mintAt_;        // resource id -> its place in mint_
    uint32_t mintKnown(uint32_t resId, const Bytes& data, uint8_t kind, const std::string& name);
    bool readOrdinal(const Value& file, std::string& name, uint32_t& ord, uint32_t& resId, uint8_t& kind, size_t& size);
    uint32_t mintBytes(const Bytes& data, uint8_t kind, const std::string& name);
    // The ids of the open questions of one family: ticket[id] is the question holding it unless the id is in freed.
    struct AskIds {
        std::vector<uint32_t> ticket;
        std::set<uint32_t> freed;
    };
    static size_t askFamily(Pending::Kind k);
    Pending& openPending(uint32_t ticket, const Session& s, Pending::Kind kind);
    std::map<uint32_t, Pending>::iterator closePending(std::map<uint32_t, Pending>::iterator it);
    Pending* openQuestion(const Session& s, Pending::Kind kind, uint32_t id);
    void sendMintExtension(Session& s);
    const std::map<std::string, std::string>& skinControls();
    void onWingetReply(Session& s, const proto::WingetReply& r);
    void onAlertReply(Session& s, const proto::AlertReply& r);
    void onInputReply(Session& s, const proto::InputReply& r);
    void onMeasureReply(Session& s, const proto::MeasureTextReply& r);
    void onPendingInput(Session& s);
    // ---- upload.cpp ----
    void onUpload(Session& s, const Bytes& body);
    void uploadDone(Session& s, uint32_t ordinal);
    void uploadDrop(Session& s);
    Value givenValue(const Session& s, uint32_t ordinal);
    void dropGiven();
    // ----
    void onInputResolve(Session& s, const Bytes& body);
    void dropPending(const Session& s);
    void sweepPending();
    // ---- overlay.cpp ----
    struct OvNode;
    using OvSink = std::function<uint32_t(const Bytes&)>;
    std::vector<OvNode> overlayNodes(const Value& obj, bool under, int depth);
    std::optional<OvNode> overlayNodeFromObject(const Value& o, int depth);
    // What a frozen look comes to as an overlay, kept for as long as the look is.
    struct Worn {
        bool shown = false;
        float layer = 0;
        std::string key;        // OvNode::contentKey
        bool numbered = false;  // the ids below are of the present ApprAlloc::freed()
        uint64_t freed = 0;
        std::vector<uint32_t> ids;  // of its appearance frames, its own last
    };
    struct WornEntry;
    Worn buildWorn(const Value& look);
    std::shared_ptr<Worn> wornOf(const Value& look);
    std::vector<WornEntry> wornEntries(const Value& obj, bool under);
    uint32_t emitEntry(WornEntry& e, const OvSink& sink);
    uint32_t emitOverlayTree(const OvNode& n, const OvSink& sink);
    OvNode textLook(const Value& state);
    std::optional<OvNode> pointerNode(const Value& v);
    // Sends what obj wears, and the pointers it brings, and names them in a.
    void emitWorn(const Value& obj, const OvSink& sink, ApprArgs& a);
    std::string overlaySig(const Value& obj);
    std::string overlaySigRaw(const Value& obj);
    OvSink sinkFor(Session& s, std::vector<Bytes>& frames);
    // ---- media.cpp: client.screen, client.images, sound and live turf changes ----
    void mediaTick(Session& s);
    void flushHeld(Session& s);
    void sendRun(Session& s, Session::AnimRun& r);
    // ---- clientverbs.cpp ----
    struct VerbDef {
        dmb::VerbInfo info;
        uint32_t proc = 0;  // its proc-path value
        bool told = false;  // a client can be told of it
    };
    struct VerbSet {
        std::vector<uint16_t> ids;  // in the order the thing's `verbs` has them
        Bytes section;              // as an appearance carries them
    };
    const VerbDef* verbDef(uint32_t proc);
    const VerbDef* verbByWire(uint16_t id) const;
    const VerbSet& verbSetOf(const std::vector<uint32_t>& procs);
    const VerbSet& verbsOfType(int type);
    const VerbSet& verbsOf(const Value& obj);
    std::vector<Bytes> freshVerbs(Session& s, const Bytes& look);
    Bytes clientAppearance(const VerbSet& verbs, uint32_t appid) const;
    void clientVerbDrive(Session& s);
    std::unordered_map<uint32_t, VerbDef> verbDefs_;
    std::unordered_map<uint16_t, const VerbDef*> verbByWire_;
    std::map<std::vector<uint16_t>, std::unique_ptr<VerbSet>> verbSets_;
    std::map<std::vector<uint32_t>, const VerbSet*> verbSetBy_;  // by the proc-path values of a `verbs`
    std::vector<const VerbSet*> typeVerbSets_;                   // by type index, on first use
    // ---- stat.cpp: the info panel ----
    void statValue(Session& s, const Value& v, Bytes& out, int depth);
    bool statStart(Session& s, const std::string& selected);
    // The one Stat() run that may be open across ticks, for the session named: the capture belongs to it.
    struct StatFlight {
        net::ConnId sess = 0;
        bool pending = false, finished = false;
        long start = 0;
        std::string selected;
        uint64_t gen = 0;  // a finish hook of an older run, or of a session that has gone, does nothing
    } statFlight_;
    uint64_t statGen_ = 0;
    void statDrop();
    Bytes statSplice(Session& s, const Bytes& base);
    void statDrive(Session& s);
    void statDriveRun(Session& s, Bytes& bind);
    void sendMobBind(Session& s, const Bytes& body);
    void onStatTab(Session& s, const proto::StatTabSelect& m);
    // ---- vis.cpp ----
    void visDrive(Session& s);
    uint16_t visSlotOf(const ObjType* type);
    const List* visContents(const Datum* holder);
    bool holdsVis(Atom* t) { return visContents(t) != nullptr; }
    std::vector<VisItem> visItemsOf(Session& s, const Value& holder, proto::InView08& m,
                                    std::vector<proto::CellRefreshRec>& d8);
    bool visWindow(Session& s, proto::InView08& m, std::vector<proto::CellRefreshRec>& d8);
    void visRestateTurfs(Session& s, const std::vector<uint32_t>& cells);
    bool visForgetTurfs(Session& s, std::vector<proto::CellRefreshRec>& d8);
    void visNamed(Session& s);
    void visTurfRecord(Session& s, Atom* t, proto::InView08& m, std::vector<proto::CellRefreshRec>& d8);
    std::unordered_map<const ObjType*, uint16_t> visSlots_;
    void animPrelude(Session& s);
    static void animTrim(Session::AnimRun& r, float now, bool parallel);
    void sendClose(Session& s, const Session::AnimRun& r);
    bool turfBears(const Session& s, const Session::AnimRun& r);
    void animFlush(Session& s);
    void animClose(Session& s, uint8_t kind, bool only);
    bool heldByClient(const Session& s, uint32_t ref, uint16_t ver) const;
    enum class SeenSrc { Obj, Own, Turf, Image, Screen, Vis };
    struct Seen {
        bool ok = false;
        uint8_t kind = 0;
        uint32_t ref = 0;
        uint16_t key = 0;
        uint32_t appid = 0;
        ViewEnt* ent = nullptr;
        SeenSrc src = SeenSrc::Obj;
    };
    bool animBody(Session& s, const Seen& seen, const Value& target, std::vector<OutFrame>& frames, uint32_t& appid,
                  bool withPixel = true);
    Seen flickUnseen(Session& s, const Value& atom, Atom* a, ViewEnt& pending, bool reuse = false);
    Seen seenOrUnseen(Session& s, const Value& target, ViewEnt& pending);
    void releaseFlickIds(Session& s);
    Bytes turfLiveBody(Session& s, Atom* t, const OvSink* sink);
    Bytes turfLook(Atom* t, const OvSink* sink);
    // ---- chains.cpp ----
    struct Chain {
        const ObjType* type = nullptr;
        std::vector<Session::AnimRun> runs;  // one; its steps' from and to index `looks`
        std::vector<ApprArgs> looks;         // overlays and underlays index the entries before
        bool image = false;
    };
    using ChainAdd = std::function<void(std::vector<Session::AnimRun>& runs, uint32_t from, uint32_t to)>;
    uint32_t chainLook(const Value& target, std::vector<ApprArgs>& looks);
    void chainDrain();
    Chain* chainOf(const Value& target);
    bool chainable(const Value& target);
    void chainCall(const Value& target, bool named, const ChainAdd& add);
    void chainStop(const Value& target);
    static void chainTrimLooks(Chain& c);
    bool chainMeet(Session& s, const Value& target, uint8_t kind, uint32_t ref, uint16_t ver);
    void chainDrive(Session& s);
    void chainSweep();
    std::unordered_map<const void*, Chain> chains_;
    std::set<const void*> turfChains_;
    std::vector<ApprArgs> chainPre_;  // the target before animate() set its vars
    Seen seenBy(Session& s, const Value& atom);
    void flickOn(Session& s, const Seen& seen, const Value& atom, const Value& what);
    void screenDrive(Session& s);
    std::vector<Value> screenThings(const Value& list);
    // The object an entry of `screen` or `visObjs` is about, or null when it is gone.
    template <typename Ent>
    Value liveKey(const Ent& e) {
        HeapObject* at = heap_.byId(Tag(e.tag >> 24), e.tag & 0xffffff);
        return at && at == e.key ? Value::of(at) : Value();
    }
    void contentsDrive(Session& s);
    void imageDrive(Session& s, bool creates);
    Session::ImgSent imageEmit(Session& s, const Value& img, const Session::ImgSent* prev);
    bool imageAdopt(Session& s, const Value& img);
    void refreshTurfs(Session& s);
    struct CellLook {
        uint32_t index, appid, area;
    };
    void sendCells(Session& s, const std::vector<CellLook>& cells, const AreaBinds& binds);
    void seedCells(Session& s);
    // The appearance id the client holds for the turf at (x, y, z), sending it when it holds none.
    uint32_t turfRowAppid(Session& s, Atom* t, int x, int y, int z);
    uint32_t rowAppid(Session& s, const Value& v);
    Value rowAtom(Session& s, uint8_t kind, uint32_t ref);
    uint64_t turfSig(Atom* t);
    bool turfWears(Atom* t);
    uint64_t turfSigRaw(Atom* t);
    struct TurfSeen;
    uint64_t turfSigCached(Atom* t, TurfSeen& seen);
    uint64_t atomSig(const Value& obj, bool withPixel = true, bool withVis = false);
    uint64_t atomSigRaw(const Value& obj, bool withPixel, bool withVis);
    static uint64_t dirSig(const Datum* d);
    Bytes screenFlyweight(const Value& obj, const OvSink* sink);
    Bytes imageFlyweight(const Value& img, const OvSink* sink);
    uint32_t liveIconResId(const Value& obj, uint32_t typeRes);
    bool textWearsMint(const Bytes& body) const;
    uint32_t iconValueOrd(const Value& iv, uint32_t typeRes);
    std::string iconMacroText(const Value& v);
    std::string ownIconKey(const Value& mob);
    void imageLoc(Session& s, const Value& img, uint8_t& kind, uint32_t& id);
    bool soundBody(const Value& snd, Bytes& out);
    // ---- view.cpp ----
    bool isSessionMob(const Value& v) const;
    std::vector<Value> otherPlayersInView(const Session& s, int eyeX, int eyeY, int z);
    uint8_t dirOf(const Value& obj) const;
    void setDir(const Value& obj, uint8_t dir);
    std::string iconStateOf(const Value& obj) const;
    void mobWindow(const Session& s, int eyeX, int eyeY, int& x0, int& y0, int& x1, int& y1);
    std::vector<Value> viewSet(const Session& s, int eyeX, int eyeY, int cz, const Atom* exclude);
    struct Placed {
        Atom* atom = nullptr;
        int x = 0, y = 0;
        bool mob = false;
        int z = 0;
    };
    // The turfs outside the eye's view that a vis_contents names, for the walk under way.
    struct Named {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0, z = 0;  // the eye's view
        std::vector<uint32_t> cells;                // each once, in the order met
        std::unordered_set<uint32_t> known;
        std::unordered_set<const Atom*> through;  // the movables shown by others that were looked into
        bool near(int x, int y, int lz) const { return lz == z && x >= x0 && x <= x1 && y >= y0 && y <= y1; }
    } named_;
    void nameFrom(Atom* holder);
    void nameTurfs(Session& s, int eyeX, int eyeY, int cz, bool screenTold = false);
    bool turfsNameNone(Session& s);
    bool namesOut(uint32_t cell);
    std::vector<const Atom*> namesOfRaw(const Value& holder);
    Atom* turfOfCell(uint32_t cell) const;
    // An eye that is on nothing keeps the place it had, which can be on a level the map no longer has, and world.maxx or
    // world.maxy of 0 leaves a map without tiles.
    bool onLevel(int z) const { return z >= 1 && z <= interp_->maxZ() && interp_->maxX() >= 1 && interp_->maxY() >= 1; }
    void placedAround(const Session& s, int eyeX, int eyeY, int cz, const Atom* exclude, std::vector<Placed>& out);
    void placedOn(Atom* turf, int x, int y, int z, const Atom* exclude, std::vector<Placed>& out);
    std::vector<Placed> placed_;  // the walk under way, kept for its storage
    // When what stands on a tile last changed: its contents, or what the client is told of a thing there (its
    // SigEntry). All the clients share it, and a walk of a view that did not move looks only at the tiles that changed
    // since the one before. A change is seen once; the next walk over the tile watches it again.
    struct TileMark {
        uint64_t changed : 62;  // tileClock_ then
        uint64_t watched : 1;
        uint64_t mint : 1;  // a thing there is told by a number that follows mint_
    };
    struct FreeMarks {
        void operator()(TileMark* m) const { std::free(m); }
    };
    std::unique_ptr<TileMark[], FreeMarks> tiles_;  // by flat cell; the pages of places no one has seen stay untouched
    size_t tilesN_ = 0;
    uint64_t tilesOf_ = 0;   // Interp::gridGen() then
    uint64_t tilesGen_ = 0;  // moves when the map's size was changed
    uint64_t tileClock_ = 1;
    // Watched tiles that never held a thing: they have no list to watch, and are looked at when one was made somewhere.
    std::vector<uint32_t> bareTiles_;
    uint64_t bareAt_ = 0;  // List::hooks then
    void tileChanged(uint32_t cell) {
        tiles_[cell].watched = 0;
        tiles_[cell].changed = ++tileClock_ & (~0ull >> 2);
    }
    // The tiles whose turf's look, or what it names by way of vis_contents, may be another, in the order that was
    // reported. Each client reads on from where it was; what all have read goes before the next tick.
    std::vector<uint32_t> turfLog_;
    uint64_t turfLogFrom_ = 0;         // the number of its first entry
    std::vector<uint32_t> turfAgain_;  // turfSig() had answered for these already: reported again in the next tick
    uint64_t areasMoved_ = 1;          // moves when a turf goes from one area to another
    uint64_t areaLooks_ = 1;           // moves when the look of an area may have changed
    uint64_t turfLogEnd() const { return turfLogFrom_ + turfLog_.size(); }
    long served_ = -1;  // the tick refreshTurfs() last ran in
    void turfChanged(uint32_t cell);
    void turfLogStep();
    void mapSync();
    void tilesSync();
    void tileWatch(uint32_t cell);
    void tileThing(uint32_t cell, const SigEntry* e);
    std::vector<uint8_t> dirty_;  // the tiles of the window a walk looks at, by row
    EyeMobRec introduceMob(Session& s, const Value& o);
    void eyeJump(Session& s, int x, int y, int z, bool reset, std::vector<std::pair<uint32_t, uint16_t>>& gone,
                 std::vector<EyeMobRec>& recs);
    void enterMob(Session& s, const Value& o);
    void leaveMob(Session& s, const ViewEnt& e);
    void sendMobTick(Session& s);
    void poseUpdate(Session& s, ViewEnt& e, int x, int y, int z);
    void enterObj(Session& s, const Value& o);
    Session::CreatedId objIdFor(const Atom* a);
    Bytes ownMobBody(Session& s, uint32_t appid, const OvSink* sink, bool withPixel = false);
    void ownRemint(Session& s);
    bool syncMob(Session& s);
    ActEnv ownEnv(const Session& s, const Value& mob);
    void fillVision(const Value& mob, ActEnv& env);
    void eyeFor(const Session& s, int x, int y, int& eyeX, int& eyeY);
    EyeSpot eyeSpot(Session& s);
    EyeSel eyeSel(Session& s, const EyeSpot& sp, const ViewEnt*& named);
    void clearView(Session& s, bool objs);
    void sendNewObjects(Session& s, size_t first);
    Session* sessionOfMob(const Value& recv);
    Value varOf(const Value& obj, Name name) const;
    Value varOfText(const Value& obj, const char* name) const;  // a name known only at run time
    const DmString* interned(Name name) const;
    void setVarOf(const Value& obj, const char* name, Value v);
    void log(const std::string& s) const {
        if (cfg_.log) cfg_.log(s);
    }
    int mobOrdFor(const Value& mob);
    uint16_t netidFor(const Value& mob);
    void closeSession(Session& s);
    void sayGoodbye(Session& s);
    vm::Ending endWorld();
    bool askedToStop() const { return cfg_.requests && cfg_.requests->stop.load(); }

    Config cfg_;
    Heap heap_;
    std::unique_ptr<dmb::Dmb> dmb_;
    std::unique_ptr<dmb::Rsc> rsc_;
    size_t filesTurn_ = 0;
    std::unique_ptr<vm::Program> prog_;
    std::unique_ptr<vm::Interp> interp_;
    // kNames resolved against this world's strings; a pinned string never dies, so it is kept once found.
    mutable std::array<const DmString*, kNameCount> names_{};
    std::unique_ptr<net::Server> server_;
    std::map<net::ConnId, std::unique_ptr<Session>> sessions_;
    std::vector<net::Event> pendingConnects_;
    std::string logFile_;            // taken over from the world before a reboot
    std::deque<net::Event> topicQ_;  // world-topic queries from connections that never logged in
    // The appearance-id allocator the moves draw from.
    ApprAlloc appr_;
    std::map<const void*, uint8_t>
        dirSide_;  // facings of atoms whose type has no `dir` var  // the appearance id a mob is known by to observers
    std::map<const void*, int> mobOrd_;
    std::map<const void*, uint16_t> netid_;
    int nextMobOrd_ = 0;
    uint16_t nextNetid_ = 1;
    uint16_t animTag_ = 0;  // the tag each animate() step carries
    uint16_t contTag_ =
        12152;  // the tag a step that continues a chain carries: that of the last parallel or appended step
    long tick_ = 0;
    uint64_t cellRefreshNs_ = 0;
    char areaGlyph_ = 0;

public:
    static constexpr size_t kMaxSigVars = 48;

private:
    struct SigSlots {
        uint16_t slot[kMaxSigVars];
        bool pixel[kMaxSigVars];
        bool vis[kMaxSigVars];
        uint16_t verbs;
    };
    const SigSlots& sigSlotsOf(const ObjType* type);
    std::map<const ObjType*, SigSlots> sigSlots_;
    // Per turf: its signature and the tick that was taken on, + 1; whether it follows mint_, or cannot be kept at all.
    struct TurfSeen {
        uint64_t at : 62;
        uint64_t mint : 1, loose : 1;
        uint64_t sig;
    };
    uint64_t seenAt() const { return uint64_t(tick_ + 1); }
    std::vector<TurfSeen> sigCache_;

    // ---- sigcache.cpp: signatures kept while what they were read from stands ----
    // An atom's signatures, built by reading its vars and the lists, datums and icons they reach. Every object
    // read is watched (Datum::watch, List::watch); a change to any of them, or its free, erases the entries
    // built from it before the next lookup trusts them.
    // An object's appearance as it is now, built once for all the clients it is shown to: its id and those of the
    // appearances it is made of, which a client must hold first.
    enum LookKind { kLookAtom, kLookAtomPx, kLookScreen, kLookImage };  // kLookAtomPx keeps the pixel offset
    struct Look {
        uint64_t stamp = 0;  // names this build; 0 when it cannot be kept
        uint64_t freed = 0;  // ApprAlloc::freed() then
        uint32_t appid = 0;
        std::vector<uint32_t> kids;
    };
    const Look& lookOf(const Value& obj, LookKind kind);
    Look buildLook(const Value& obj, LookKind kind);
    // Gives `put` each appearance frame of the look that the client lacks, the look's own last and with `own` true.
    template <typename Put>
    void eachMissing(Session& s, const Look& l, Put put) {
        for (uint32_t id : l.kids)
            if (appr_.markSent(s.apprKey(), id)) put(apprFrame(id), false);
        if (appr_.markSent(s.apprKey(), l.appid)) put(apprFrame(l.appid), true);
    }
    void sendMissing(Session& s, const Look& l) {
        eachMissing(s, l, [&](Bytes f, bool) { sendFrame(s, ft::Appearance, f); });
    }
    Bytes apprFrame(uint32_t id) const;
    Look scratchLook_;
    // The look animate() has just built of its target for the clients, when that wears nothing: chainLook() takes it.
    struct {
        const void* of = nullptr;
        LookKind kind = kLookAtom;
        bool wanted = false;
        ApprArgs args;
    } fresh_;
    struct SigEntry {
        uint16_t have = 0;  // kHave* bits: which of the parts below are built
        std::string ov;
        uint64_t sig[4] = {};            // atomSig, by withPixel | withVis << 1
        uint64_t turf = 0;               // turfSig, or areaSig of an area
        std::vector<const Atom*> names;  // the turfs its vis_contents names, itself or by way of what it shows
        uint64_t pose = 0;    // a stamp naming the state the facing, offset, overlays and sig[0] were read from
        uint64_t ovHash = 0;  // of ov, and of the icon_state
        uint64_t iconHash = 0;
        bool holds = false;  // holdsVis
        std::unique_ptr<Look> look[4];
        std::shared_ptr<Worn> worn;
        uint8_t dir = 2;     // dirOf
        int16_t px[4] = {};  // readPixels
        // What to tell of a change: the TileMark of the tile it stands on, turfLog_ for a turf's own tile (`cell` is
        // either, + 1), or areaLooks_.
        enum class Is : uint8_t { Thing, Turf, Area } is = Is::Thing;
        uint32_t cell = 0;
        bool shown = false;  // it was built for a screen: knownTo_ has the sessions to tell of a change
        bool mintDep = false;
        size_t mintAt = 0;
        uint64_t dirAt = 0;
        bool bare() const { return have == 0 && !look[0] && !look[1] && !look[2] && !look[3] && !worn; }
        void reset() {
            have = 0, pose = 0, mintDep = false;
            for (auto& l : look) l.reset();
            worn.reset();
        }
    };
    // kHaveSig << (withPixel | withVis << 1) for the four atomSigs
    static constexpr uint16_t kHaveOv = 1, kHaveSig = 2, kHaveTurf = 32, kHavePose = 64, kHaveArea = 128,
                              kHaveNames = 256;
    struct SigBuild;
    SigEntry* sigEntry(const Value& obj);
    SigEntry* sigParts(const Value& obj, uint16_t parts);
    void sigBuildPart(const Value& obj, SigEntry& e, uint16_t part);
    void sigVerifyPart(const Value& obj, const SigEntry& e, uint16_t part);
    void entryChanged(const void* key, const SigEntry& e);
    void sigDrain() {
        if (!heap_.watchLog().empty()) sigDrainLog();
    }
    void sigDrainLog();
    bool sigCommit(SigBuild& b, const void* key, SigEntry& e);
    bool sigVerifying();
    struct Pose {
        uint8_t dir = 2;
        int16_t px[4] = {};
        uint64_t sig = 0, ov = 0, icon = 0, stamp = 0;
        bool holds = false;
        const SigEntry* entry = nullptr;
    };
    Pose poseNow(const Value& obj);
    bool holdsVisNow(const Value& obj) const;
    void remember(ViewEnt& e);  // takes the look of e.obj as the one the client was sent
    // Whether the entry still stands for what it was built from.
    bool sigStands(const SigEntry& e) const {
        return e.dirAt == dirSideGen_ && (!e.mintDep || e.mintAt == mint_.size());
    }
    void sigSweep();
    // How many clients' screens each thing is on, by its id word.
    std::unordered_map<uint32_t, uint32_t> onScreens_;
    void screenGain(Session& s, const Value& obj);
    void screenLose(Session& s, const Session::ScreenEnt& e);
    uint64_t sigGen_ = 1;  // moves when entries are erased from sigEntries_; a change alone resets one in place
    uint64_t walkNo_ = 0;
    void noteRead(const Value& v) const {
        if (!sigRec_ || !v.isHeap() || v.isString()) return;
        if (v.tag() == Tag::Image && v.datum()->frozen()) return;  // never changes
        sigRec_->push_back(v.ptr());
    }
    void sigMismatch(const char* what, const Value& obj);
    void watchFor(const HeapObject* o, const void* key);
    // The sessions that may know a thing other than by its place on the map, by the thing's address: an entry for each
    // that has it in `screen` or `visObjs`, and for each whose client.images holds it or did when the client was last
    // told. It only says whom to ask: an entry too many is harmless, one too few leaves a client out.
    std::unordered_multimap<const void*, Session*> knownTo_;
    void knownLose(const void* key, const Session& s);
    void knownForget(Session& s);
    void imagesSync();
    void imagesSettle(Session& s);
    void mayKnow(const Value& atom, std::vector<Session*>& out);
    std::unordered_map<const void*, Session*> imagesOf_;   // the sessions whose client.images is followed
    std::unordered_map<const void*, Session*> screensOf_;  // the sessions by the address of their `screen`
    void screenStale(const void* thing);
    std::vector<Session*> imagesStale_;  // those whose list may differ from `imagesIn`
    void auditView(Session& s);  // WITHIN_VIEW_AUDIT=1: compares what each tracked atom was sent with a fresh build
    int audit_ = -1;
    uint64_t auditCount_[4] = {0, 0, 0, 0};
    std::unordered_map<const void*, SigEntry> sigEntries_;
    std::unordered_map<const HeapObject*, std::vector<const void*>> sigUsers_;  // watched object -> entry keys
    std::vector<const HeapObject*>* sigRec_ = nullptr;                          // what the build under way has read
    bool sigRecMint_ = false;  // it read an icon whose ordinal follows mint_.size()
    uint64_t dirSideGen_ = 0, screenStamp_ = 0;
    int sigVerify_ = -1;  // WITHIN_SIG_VERIFY=1: every hit is rebuilt and compared
    uint64_t sigMismatches_ = 0;
    struct PreState {
        Session* s = nullptr;
        const void* key = nullptr;
        uint32_t appid = 0;
        std::vector<OutFrame> frames;
    };
    bool chainSpent(const Session::AnimRun& r) const;
    std::vector<PreState> pre_;    // what animate() found, taken before it set the target's vars
    std::vector<Session*> seers_;  // the sessions it found seeing the target, in session order
    const HeapObject* begunFor_ = nullptr;
    double tickSec() const;
    // The world's compiled interface: the resource id the 0xef frame names and the .dmf text 0xaf carries.
    uint32_t skinResId_ = 0xffffffffu;
    std::string skinDmf_;
    std::map<uint32_t, Bytes> wi26_;  // appid -> the world-init 0x26 body, for reply-time flushes
    bool booted_ = false;

    // ---- ui.cpp state ----
    std::map<uint32_t, Pending> pending_;
    AskIds askIds_[3];
    uint32_t nextTicket_ = 1;
    std::set<std::string> worldPopups_;  // windows `world << browse(...)` opened
    std::map<std::string, std::string> skinIndex_;
    bool skinIndexed_ = false;
    // Files the world pushed that are not in the compiled .rsc, given ordinals past the compiled list.
    struct Minted {
        uint32_t resId = 0;
        uint8_t kind = 0;
        std::string name;
        Bytes data;
        std::string given = {};                     // a player's file: where its bytes are, `data` stays empty
        size_t size = 0;                            // and how many
        uint32_t made = 0;                          // when it was added
        std::shared_ptr<const OpenFile> open = {};  // a large file: the copy that has its bytes, `size` of them
    };
    std::vector<Minted> mint_;
    std::string givenDir_;  // made for the first file a player gives, gone with the world
    size_t givenBytes_ = 0;
    uint32_t givenSeq_ = 0;
    std::unordered_map<uint64_t, uint32_t> iconOrd_;  // a run-time icon value -> its wire ordinal, or ~0u for none
    std::unordered_map<uint64_t, uint32_t> iconByContent_;  // an /icon datum's sheet hash -> its minted ordinal
    size_t iconMintBytes_ = 0;
    std::vector<Minted> pushed_;  // files offered by output(file): served by id, with no ordinal
    size_t mintedBytes_ = 0;
    // The loaded .dmb never changes, so a lookup by type path is made once.
    mutable std::unordered_map<std::string, const dmb::Appearance*> apprTypeCache_, apprTrueCache_;
    uint32_t objSlotShift_ = 0;              // added to an obj's table id to get its slot (startWorld)
    mutable int placedCount_[2] = {-1, -1};  // placedCount(false/true): the map is fixed once loaded
    TickMetrics metrics_;
    double pumpUs_ = 0;
    uint64_t lastBytesOut_ = 0;
    std::map<uint32_t, size_t> rscIndex_;  // resId -> index into rsc_->resources
    std::unique_ptr<Bundles> bundles_;     // reads rsc_, mint_ and the files players gave: it goes before them
};

std::string choiceText(const std::string& c);

}  // namespace within::game
