// The interpreter: frames as plain data, one run() loop, tasks that survive a sleep by staying allocated.
// See docs/ARCHITECTURE.md, "Frames and tasks" and "Errors".
#pragma once

#include <cstdio>

#include "database.h"
#include "netengine.h"
#include "savefile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <string>
#include <string_view>
#include <vector>

#include "core/atom.h"
#include "core/datum.h"
#include "core/heap.h"
#include "core/list.h"
#include "icon.h"
#include "security.h"
#include "memstats.h"
#include "program.h"

namespace within::vm {

class Interp;
class Host;
struct Frame;

// What a handler tells the loop. A C++ exception that escapes one is caught by run() and fails the proc.
enum class Status : uint8_t {
    Ok,      // continue with the next instruction (a jump has already set f.ip)
    Fault,   // a DM runtime error was recorded with Interp::raise: the faulting proc dies
    Defect,  // an engine gap, recorded with Interp::defect: same rule as a fault, counted separately
    Call,    // a handler pushed a callee frame: reload the top frame
    Yield,   // the task slept: its frames stay allocated
};

using OpFn = Status (*)(Interp&, Frame&, const Ins&);

enum FrameFlag : uint8_t {
    FF_BOUNDARY = 1,     // returns to native code: finish the task
    FF_NEWOBJ = 2,       // `new`: the return value is the object in retOverride
    FF_DEL = 4,          // a Del() run from a zero count
    FF_NOWAIT = 8,       // waitfor = 0 split point
    FF_BACKGROUND = 16,  // a loop check moved this activation to the background
    FF_SPAWNED = 32,     // the body of a spawn() that runs at once, on the stack of the proc around it
    FF_BYNAME = 64,      // begun by call(o, "name")(), or by the `..()` of one that was
};

// An open `try`: where its catch block is and the depths to restore when something is thrown.
struct Scope {
    uint32_t startW, catchW;  // the try region in bytecode words: [startW, catchW)
    uint32_t catchIdx;        // the catch block, as an instruction index
    uint32_t sp, enums;       // value-stack and enumerator depths at SCOPE time
};

struct Enum {
    std::vector<Value> items;
    size_t pos = 0;
    std::vector<Value> vals;  // the values of `items` when the first was asked for; empty when there were none
    bool valued = false;      // vals is set
    Value assoc;              // the list, for `for(k, v in L)`; the type, for `for(var/client/C)` without `in`
    bool liveWorld = false;   // `in world`: walks the live tables, so an atom made during the loop is visited
    uint8_t stage = 0;        // liveWorld: 0 mobs, 1 objs, 2 areas, 3 turfs
    uint32_t cursor = 0;      // liveWorld: next id in the stage's table, or next turf of the grid
    uint32_t flag = 0;        // the loop variable's coarse class mask
};

// One proc activation. A header, then `nslots` Values (locals then args), then the operand stack, with room for as much
// as the proc's code puts there. The block never moves, so a suspended activation is just an allocation that stays. A
// block that waits in the pool holds no references and has none of the parts that few frames need.
struct Frame {
    Frame* caller = nullptr;
    Frame* traceParent = nullptr;  // the frame a native call came from, for the trace only
    ProcInfo* proc = nullptr;
    const Code* code = nullptr;
    uint32_t ip = 0, sp = 0, cap = 0, nslots = 0, argc = 0;
    uint32_t blockWords = 0, depth = 0;
    uint8_t flags = 0;
    uint32_t loops = 0;      // backward jumps taken, for the infinite-loop check
    uint32_t goneIp = 0;     // its src is gone (srcgone.cpp): where it was then, or goes on
    uint32_t serial = 0;     // names the frame to `callee` values and pointers; 0 until one is made
    Value* stack = nullptr;  // inline after the slots, or malloc'd once it outgrows them
    bool stackOwned = false;
    Value src, usr, dot;
    Value cached;   // the receiver register: what the last `a.` or `L[` read left; null until the first, and then src
    Value elemIdx;  // the index register of `L[k] op= v`
    Value retOverride, argsList;
    bool condFlag = false;
    std::vector<Enum>* enums = nullptr;
    std::vector<uint32_t>* enumSaves = nullptr;
    std::vector<Value>* regSaves = nullptr;  // registers saved by 0x142 and 0x15b, put back by 0x143 and 0x15c
    std::vector<Scope>* scopes = nullptr;

    Value* slots() { return reinterpret_cast<Value*>(this + 1); }
    void push(Value v) {
        if (sp == cap) [[unlikely]]
            growStack();
        stack[sp++] = std::move(v);
    }
    Value pop() { return std::move(stack[--sp]); }
    // A store's pop: the slot keeps its reference until something overwrites it or the frame ends.
    Value popStale() { return stack[--sp]; }
    Value& top() { return stack[sp - 1]; }
    void growStack();
    // Whether it has any of the parts few frames need.
    bool extras() const {
        return enums || enumSaves || regSaves || scopes || stackOwned || serial || !argsList.isNull();
    }
};

// A walk, walk_to, walk_towards, walk_away or walk_rand loop installed on an atom (ops_move.cpp).
struct WalkLoop {
    enum Kind : uint8_t { Dir, To, Towards, Away, Rand };
    Atom* ref = nullptr;
    Kind kind = Dir;
    int dir = 0;
    Atom* trg = nullptr;  // weak: the loop is dropped when either end is destroyed
    int min = 0, max = 0;
    int64_t lag = 1;
    float speed = 0;        // pixels a step, for what moves by pixels; 0 for its step_size
    bool byVector = false;  // Dir: by these pixels instead of a direction
    float byX = 0, byY = 0;
};

struct Task {
    Frame* top = nullptr;
    std::shared_ptr<WalkLoop> walk;  // set on a walk loop's task, which has no frames
    int64_t wake = 0;
    uint64_t seq = 0;
    bool movement = false;
    bool finished = false;
    bool hooked = false;  // a finish hook waits in Interp::finishHooks_
    bool detached = false;
    Value result;
    // A question this task asked a client and is waiting on (host.h): the host's ticket.
    uint32_t ticket = 0;
    // The question was asked by a native proc (client.MeasureText), whose call has already left the stack: the
    // answer is pushed onto the top frame when the task resumes.
    bool nativeWait = false;
    // world.Export waits on the host's network (netengine.h): the request id, and its answer once it is in.
    uint32_t netId = 0;
    bool netWait = false;
    std::shared_ptr<NetReply> netReply;
};

struct RunStats {
    uint64_t instrs = 0, calls = 0, faults = 0, defects = 0, sleeps = 0;
};

inline constexpr double kMaxListLen = 268435456.0;
inline constexpr size_t kMaxTextLen = 0x7fffffffu;

inline constexpr const char* kRecursionMsg =
    "Maximum recursion level reached (perhaps there is an infinite loop)\n"
    "To avoid this safety check, set world.loop_checks=0.";

inline constexpr const char* kLoopMsg =
    "Infinite loop suspected--switching proc to background.\n"
    "If it is not an infinite loop, either do 'set background=1' or set world.loop_checks=0.";
inline constexpr uint32_t kLoopLimit = (1u << 20) - 1;  // loop jumps, since the activation started or slept

// How a world ends. del(world) and shutdown() let the tick run out; world.Reboot() does too, and then the host starts
// the world again.
enum class Ending : uint8_t { None, Shutdown, Reboot };

// Thrown by the base world.Reboot() to end every activation of its task but the outermost, through native calls and
// past any `try`. A `del` stops it: the Del() ends and what called del goes on.
struct RebootUnwind {};

class Interp {
public:
    explicit Interp(Program& prog);
    ~Interp();
    Interp(const Interp&) = delete;
    Interp& operator=(const Interp&) = delete;

    // ---- the registry: one handler per opcode, a double registration is a startup failure ----
    static void registerOp(uint16_t op, OpFn fn, const char* name);
    static void initRegistry();
    // Replaces a registered handler and returns the old one: how a test makes the engine fail inside a proc.
    static OpFn swapOp(uint16_t op, OpFn fn);
    static constexpr size_t kOpSpace = 0x200;
    static OpFn handlers[kOpSpace];
    static bool dispatched(uint16_t op);
    static size_t dispatchedCount();
    static const char* opName(uint16_t op);

    Program& prog;
    Heap& heap;
    std::function<void(std::string_view)> logSink;  // one world.log line, no newline
    // The text \icon[v] expands to; the host owns the resource table its ordinals index. Unset, v names no icon.
    std::function<std::string(const Value&)> iconMacro;

    // ---- running ----
    // Runs the task until it finishes or sleeps. Frames of a task that sleeps stay allocated.
    enum class RunResult { Finished, Yielded };
    // run() is the proc-execution boundary: an exception or a fatal signal inside the loop kills the running proc
    // as a defect (a runtime error with its trace) and the task carries on with the caller.
    RunResult run(Task* t);
    // A proc called from native code: runs on a boundary frame; if it sleeps its frames become a task and
    // the caller sees null.
    // The `.` of the proc a callFromNative left asleep: what a waitfor = 0 caller receives.
    Value sleptDot;
    bool wantSleptDot = false;  // set by the caller, consumed on entry
    bool nextByName = false;    // the proc that callDetached() begins next is FF_BYNAME
    bool wantByName = false;    // the same for callFromNative(), consumed on entry
    Value callFromNative(ProcInfo* p, Value src, std::vector<Value> args, Value usr = Value());
    // Boots /world/New and drives the scheduler until idle, the world ends, or maxTicks pass.
    void boot(int64_t maxTicks);
    bool bootHitTickCap = false;  // boot() stopped at maxTicks with procs still asleep
    // The same loop one tick at a time for a host that owns the clock (step.cpp): startWorld() builds the world and
    // queues /world/New; stepTick() runs every ready task, then advances the clock one tick. False once the world is
    // ending, when its last tick has run. bootDone turns true when /world/New has returned.
    void startWorld();
    bool stepTick(const std::function<void()>* commands = nullptr);
    Task* bootTask = nullptr;
    bool bootDone = false;
    Host* host = nullptr;  // where output to a client goes (host.h); null drops it
    // The creation number of each obj and mob made once the map is loaded, counted from netSeqStart; kept in the
    // atom's aflags above bit 15 (Atom::netSeq).
    uint32_t netSeqStart = 1;
    // The target of the last animate() that named one: a call that names none continues its chain. Weak, so it
    // never counts as a reference to the thing animated.
    Datum* animTarget = nullptr;
    // What the last animate() with a target was given, what wears it (itself, or a filter's holder), and when. Another
    // part of the same thing animated in the same tick goes on with that chain.
    const Datum *animFocus = nullptr, *animWearer = nullptr;
    int64_t animTick = -1;
    Ending ending() const { return ending_; }
    void endWorld() { end(Ending::Shutdown); }
    // True once nothing more of the world runs. What is ready when it is told to end still does, with all that queues
    // meanwhile; but told by a proc that was not run from the queue (world.New(), a player's input), with nothing in the
    // queue, it is over as soon as that proc returns or sleeps.
    bool ended() const { return ending_ != Ending::None && (endNow_ || ready_.empty()); }
    // The base world.Reboot(): runs world.Del(), and once that has returned (it may sleep) the world is ending.
    [[noreturn]] void rebootDefault();
    void reboot(Value reason);  // the host's own request: world.Reboot(reason), which the world may override
    void runWorldDel();         // once, whatever ends the world

    // ---- scheduler ----
    Task* newTask(Frame* top);
    void sleepTask(Task* t, int64_t ticks);
    bool loopChecks_ = true;  // the infinite-loop check; WITHIN_LOOP_CHECKS=0 at construction turns it off
    void spawnAfter(Task* t, int64_t ticks);
    // A spawn() delay of at least one whole tick in the past: the body runs now on the caller's stack until it sleeps
    // or ends, then the caller resumes.
    bool spawnRunsNow(double ds) const { return ds * 100.0 / double(tickLagMs_) <= -1.0; }
    void spawnNow(Task* t, Frame& caller);
    bool spawnNowOn = true;     // WITHIN_SPAWN_NOW=0 queues such a spawn like spawn(0), as within did before
    bool worldNewFirst = true;  // WITHIN_WORLD_NEW_FIRST=0 queues /world/New behind the map's tasks
    void queueWorldNew(Task* t);
    int64_t ticksForDelay(double ds) const;
    void advance(int64_t n);
    // At a tick boundary no proc is running, so the empty lists vars hold can be made pending and spare list room
    // trimmed (Heap::compactLists). Done at tick 200, then at 4x the interval each time.
    int64_t nextCompactTick_ = 200;
    Heap::CompactStats runCompact;  // totals of those later passes
    void runReady();
    bool schedulerIdle() const;
    int64_t now() const { return ticks_; }
    double worldTime() const { return double(timeMs_) / 100.0; }
    double tickUsage() const;
    double cpuAverage() const;
    double wallDs() const;
    double timeOfDay() const { return double(float(std::fmod(wallDs(), 864000.0))); }
    // world.tick_lag.
    double tickLag() const { return double(float(tickLagMs_) * 0.01f); }
    int tickLagMs() const { return tickLagMs_; }
    void setTickLagMs(int ms) { tickLagMs_ = std::max(1, ms); }
    static constexpr double kVirtNsPerInstr = 25.0;
    static constexpr double kBootTickUsage = 13438300454912.0;
    bool virtualTickClock = false;
    // Wall milliseconds each finished tick took (the first tick, which runs /world/New, apart), capped at 2^20.
    std::vector<float> tickWallMs;
    double bootTickMs = 0;
    size_t pending() const;
    // TaskCap bounds the tasks that may exist at once (0 = unbounded): the backstop for a runaway chain of
    // spawn() or waitfor = 0 calls. A refused task is dropped and counted, with one log line.
    size_t taskCap = 0;
    uint64_t taskCapHits = 0;
    bool overCap(const char* site);

    // ---- frames ----
    Frame* newFrame(ProcInfo* p, const Code& c, uint32_t nslots) {
        // A body whose operands cannot be counted gets room for a few, and more when it runs out.
        const uint32_t cap = c.regular ? c.maxStack : 12;
        const uint32_t words = uint32_t(sizeof(Frame) / 8) + nslots + cap;
        Frame* f = words < kPooledWords ? framePool_[words].head : nullptr;
        if (f) [[likely]] {
            framePool_[words].head = f->caller;
            --framePool_[words].count;
        } else {
            f = makeFrame(words);
        }
        f->caller = f->traceParent = nullptr;
        f->proc = p;
        f->code = &c;
        f->ip = f->sp = 0;
        f->cap = cap;
        f->nslots = nslots;
        f->loops = f->goneIp = 0;
        f->flags = 0;
        f->condFlag = false;
        Value* s = f->slots();
        std::memset(static_cast<void*>(s), 0, (nslots + cap) * sizeof(Value));
        f->stack = s + nslots;
        return f;
    }
    void freeFrame(Frame* f) {
        const bool more = f->extras();
        if (more) [[unlikely]]
            dropExtras(f);
        unwindFrame(f);
        if (more) [[unlikely]]
            dropStorage(f);
        keepFrame(f);
    }
    void unwindFrame(Frame* f) {
        Value* s = f->slots();
        const uint32_t nloc = std::min(f->proc->nlocals, f->nslots);
        for (uint32_t i = nloc; i-- > 0;) drop(s[i]);
        while (f->sp) f->pop();
        clear(f->cached);
        for (uint32_t i = f->cap; i-- > 0;) drop(f->stack[i]);
        clear(f->elemIdx);
        clear(f->usr);
        clear(f->src);
        for (uint32_t i = f->nslots; i-- > nloc;) drop(s[i]);
        clear(f->argsList);
        clear(f->retOverride);
        clear(f->dot);
    }
    static void drop(Value& v) {  // a number stays
        if (v.isHeap()) Value::fromBits(v.releaseBits());
    }
    static void clear(Value& v) { Value::fromBits(v.releaseBits()); }
    // Pushes a callee for `p` on top of `caller` with the given args; null if the depth limit is hit.
    Frame* enter(Frame* caller, ProcInfo* p, const Value& src, Value* args, uint32_t argc);

    // ---- faults ----
    // Records a DM runtime error for the running frame and returns Status::Fault.
    Status raise(Frame& f, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    Status raiseText(Frame& f, std::string msg);
    // What the world may do to the host.
    SecurityLevel security = SecurityLevel::Ultrasafe;
    Status checkDisk(Frame& f, const std::string& path);
    Status checkFiles(Frame& f, const Value& v);  // checkDisk for a file(), or for each one in a list
    // The same question asked from inside a built-in's own proc: when it is refused the fault ends that proc, and
    // `st` is what the caller of the built-in goes on with (Ok, or Fault when the error is being caught).
    bool diskRefusedNative(Frame& f, const Value& recv, const char* member, const std::vector<Value>& args,
                           const std::vector<Value>& defaults, const std::string& path, Status& st,
                           const std::vector<Value>* viaNew = nullptr);
    Status checkShell(Frame& f);
    Status checkCallExt(Frame& f);
    void outOfMemory() {
        if (oomLogged_) return;
        oomLogged_ = true;
        logLine("BUG: Out of memory.");
    }
    Status defect(Frame& f, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    // A built-in member that fails reports from its own frame, above the DM caller's: `proc name: Blend
    // (/icon/proc/Blend)` and a call-stack line spelling its arguments padded to its declared parameters.
    struct NativeFault {
        bool on = false;
        const Frame* top = nullptr;  // the DM caller's frame
        std::string name, path, line, srcText;
        Value usrSrc;
    } nativeFault;
    // `viaNew`, when given, is the argument list of the New() the member was called from: the trace then has that
    // line below the member's own.
    Status raiseNative(Frame& f, const Value& recv, const char* member, const std::vector<Value>& args,
                       const std::vector<Value>& defaults, const char* fmt, const std::vector<Value>* viaNew = nullptr);
    RunStats stats;
    std::vector<std::string> defects;  // distinct defect messages

    // ---- values ----
    std::string toText(const Value& v);
    std::string nameText(const Value& v);           // the same without the object's operator""()
    bool operatorText(const Value& v, Value& out);  // what its operator""() returned, if that was text
    static constexpr int kMaxTextDepth = 8;         // an error inside one names its src, which asks for its text again
    int textDepth_ = 0;
    std::string dmOperand(const Value& v);
    std::string typePath(const Value& v);
    bool equal(const Value& a, const Value& b);
    bool equivalent(const Value& a, const Value& b);
    Value str(std::string_view s) { return heap.str(s); }
    Value num(double d) { return Value::number(static_cast<float>(d)); }
    Value typeValue(int type) { return Value::immediate(Tag::DatumType, static_cast<uint32_t>(type)); }
    int typeOf(const Value& v);  // type index of a datum or a type value, else -1
    Value world() { return Value::immediate(Tag::World, 0); }
    Value worldLog() { return Value::immediate(Tag::World, 1); }

    // ---- var access, resolver in vars.cpp ----
    Status loadRef(Frame& f, const Code& c, int32_t node, Value& out);
    Status loadRare(Frame& f, const Code& c, const VRNode& n, Value& out);
    Status addrOf(Frame& f, const Code& c, const VRNode& n, Value& out);
    // Whether `v` is a `&x` pointer. (A savefile's F["dir"] has the same type, and is not one.)
    bool pointed(const Value& v) const {
        return v.isHeap() && !v.isString() && !v.isList() &&
               v.datum()->vmFlags == static_cast<uint32_t>(prog.ptrType) && isPointer(v);
    }
    bool isPointer(const Value& v) const;
    Status derefLoad(Frame& f, const Value& p, Value& out);
    Status derefFully(Frame& f, const Value& p, Value& out);
    Status derefStore(Frame& f, const Value& p, Value v);
    Status elemLoad(Frame& f, const Value& recv, const Value& key, Value& out);  // recv[key]
    Status elemStore(Frame& f, const Value& recv, const Value& key, Value v);
    Status pointedField(Frame& f, const Value& ptr, const DmString* name, Value& out);
    Status globalNamed(Frame& f, const DmString* name, Value& out);
    std::string pointerText(const Value& p);

    // ---- callee.cpp ----
    static constexpr Tag kCalleeTag = Tag(0x58);
    static bool isCallee(const Value& v) { return v.tag() == kCalleeTag; }
    uint32_t frameSerial(Frame* f);
    Frame* frameBySerial(uint32_t serial) const;  // null once the proc has ended
    Value calleeOf(Frame* f);
    std::string calleeText(const Value& v) const;
    Status calleeField(Frame& f, const Value& recv, const DmString* name, Value& out);
    Value argsListOf(Frame& f);
    void argStored(Frame& f, uint32_t at);  // the argument was written: its args list follows
    void argsStored(const List* l, uint32_t at);
    void frameGone(Frame* f);
    Status storeRef(Frame& f, const Code& c, int32_t node, Value v);
    void fillVerbs(List* l, int type) const;  // the verbs `type` has, for the list its `verbs` starts as
    List* verbsListOf(const Value& v) const;  // the `verbs` of an atom or a client, once DM has asked for it
    // What its `verbs` hold under that name, or else that path leaf.
    ProcInfo* grantedVerb(const Value& v, const DmString* name) const;
    Value transformCopy(const Value& stored);
    Value lazyList(Datum* d, uint16_t slot, const DmString* name);
    Status getField(Frame& f, const Value& recv, const DmString* name, Value& out);
    // The same through what the node keeps from one receiver to the next.
    Status siteField(Frame& f, const Value& recv, const VRNode& n, Value& out) {
        if (recv.isHeap() && !recv.isString() && !recv.isList()) {
            const Datum* d = recv.datum();
            if (d->type() == n.cacheType && !d->frozen()) [[likely]] {
                const Value* v = d->at(n.cacheSlot, n.hint);
                out = v ? *v : d->get(n.cacheSlot);
                return Status::Ok;
            }
        }
        return siteFieldMiss(f, recv, n, out);
    }
    Status siteFieldMiss(Frame& f, const Value& recv, const VRNode& n, Value& out);
    // loc, x, y, z and type of a thing without a slot called so; false when its type has one.
    bool computedVar(Datum* d, const VRNode& n, Value& out);
    Status siteStore(Frame& f, const Value& recv, const VRNode& n, Value v);
    bool siteSlot(const Datum* d, const VRNode& n);  // whether the node now holds d's type and slot
    uint8_t nameTraits(const DmString* name) const;
    Status initialOf(Frame& f, const Value& recv, const DmString* name, Value& out);
    Status setField(Frame& f, const Value& recv, const DmString* name, Value v);
    std::vector<Value> globals;
    void storeWorldVar(const DmString* name, Value v);
    Value worldVar(const DmString* name);
    bool worldHas(const DmString* name) const;
    bool sleepsOffline() const;
    int worldPort = 0;         // where the server listens
    std::string startParams;   // what world.params starts as, as in a URL's query
    bool startHidden = false;  // world.visibility is 0 once /world/New returns or sleeps

    // The user-defined operator proc `name` on a datum receiver, or null.
    ProcInfo* userOperator(const Value& recv, const char* name);

    // ---- objects ----
    Value newDatumOf(int type);
    // newDatumOf plus the type's init plan (fresh lists, init thunks), no New(): applyVarInits.
    Value instantiate(int type);
    void applyPlan(const Value& v, int type);
    void initWorld();

    // ---- atoms and the map (objects.cpp) ----
    Atom* atomOf(const Value& v) const;   // obj, mob, turf or area; else null
    int atomKindOf(const Atom* a) const;  // 1 turf, 2 area, 3 obj, 4 mob
    Atom* turfAt(int x, int y, int z) const;
    Atom* turfValueAt(const Value& v) const;
    void coordsOf(const Atom* a, int& x, int& y, int& z) const;  // 0 0 0 off the map or inside a container
    // Whether view(dist, from) reaches the tile dx,dy away: what is opaque in between hides it.
    bool tileInSight(Atom* from, int dist, int dx, int dy);
    List* contentsOf(Atom* a, bool create);
    // What `atom.contents` reads: the stored list, or for an area its turfs each followed by the movables standing on
    // it.
    Value contentsView(Atom* a);
    int iconSize();
    Value locsOf(Atom* a);

    // ---- movement tasks (ops_move.cpp) ----
    std::unordered_map<Atom*, std::shared_ptr<WalkLoop>> walkLoops;
    void startWalk(std::shared_ptr<WalkLoop> w);
    void cancelWalk(Atom* ref);
    void walkForget(const Datum* d);
    RunResult walkTick(Task* t);
    __attribute__((noinline)) RunResult runLoop(Task* t);
    enum class Try { Done, Failed, Unwound };
    Try runTry(Task* t, RunResult& out, std::string& what);
    void keepOutermost(Task* t);
    ProcInfo* worldProc(const char* name);
    bool ownStack_ = false;  // the next run() is of a task whose stack is its own, though another one is running
    bool recoverFault(Task* t, Task* outer, std::string msg, RunResult& out);
    bool failTop(Task* t);
    void dropFrames(Task* t);

    // ---- /icon pixels (builtins_icon.cpp) ----
    std::unordered_map<const Datum*, std::shared_ptr<icon::Data>> iconData;  // each /icon's cells
    std::unordered_map<uint32_t, std::shared_ptr<icon::Data>>
        iconCache;                             // icons derived from icon files, by resource id
    std::unordered_set<uint32_t> copiedIcons;  // the ones fcopy_rsc() made, which isfile() takes for files
    std::unordered_map<uint64_t, std::weak_ptr<icon::Data>> iconCacheByKey;  // their sheets by content
    // filter() values (filters.cpp). makeFilter gives null for a type that is none, with `error` set for a bad argument.
    bool isFilter(const Value& v) const;
    Value makeFilter(const List* args, std::string& error);
    Value copyFilter(const Value& v, const List* into);  // into: the `filters` list the copy hangs in, or null
    Datum* filterHolder(const Datum* flt);
    void noteFilterList(const Datum* d, const List* l);
    Value filterShown(const Value& v);
    bool filterHas(const Datum* flt, std::string_view name);  // whether its type takes this argument
    Datum* filterWearer(const List* l);
    std::string filterText(const Value& v);
    std::vector<Value> filterCopies(const List* l, const List* into);
    // `datum.vars` and the vars worked out from others (varlist.cpp).
    const std::vector<Value>& varNames(const Datum* d);
    Value varsOf(const Value& recv);
    Value varsEntry(const List* l, const Value& key);
    bool isSavedVar(const Value& recv, const DmString* name) const;
    static bool sameVars(const Value& a, const Value& b);
    bool derivedVar(const Value& recv, const DmString* name, Value& out);
    bool setDerivedVar(Frame& f, const Value& recv, const DmString* name, const Value& v, Status& st);
    std::string filterListText(const List* l);
    Value filterMatch(const List* l, const Value& v);  // what a removal takes: by name, or one that reads the same
    Datum* filterEntry(const Datum* flt);              // the one in the list that a read one stands for, or null
    Value filterHandle(const List* l, const Value& e);
    Value filterName(const Datum* flt) const;
    void hangFilter(List* l, const Value& v, int64_t at = -1);
    void dropDoubledFilters(std::vector<Value>& items) const;
    void dropDoubledFilters(Datum* holder);
    Value filterNamed(const List* l, const Value& name) const;
    Status filterGetVar(Frame& f, const Datum* flt, std::string_view name, Value& out);
    Status filterSetVar(Frame& f, Datum* flt, std::string_view name, const Value& v);
    std::unordered_map<uint32_t, uint32_t> filterLists_;   // a `filters` list's id -> the tag and id of what wears it
    std::unordered_map<uint64_t, uint32_t> iconSnapshots;  // ids iconAsResource gave, by content
    std::unordered_map<uint32_t, std::shared_ptr<const icon::Data>> iconFiles;  // parsed .dmi files by .rsc ordinal
    // `resource <op> operand` results by (source resource, op, operand), all of them immutable: the sheet the
    // operation made last time, already deduplicated in iconCacheByKey. Bounded; it starts over when full.
    struct IconOpKey {
        uint64_t src, operand;
        int kind;
        bool operator==(const IconOpKey& o) const { return src == o.src && operand == o.operand && kind == o.kind; }
    };
    struct IconOpHash {
        size_t operator()(const IconOpKey& k) const {
            return std::hash<uint64_t>()(k.src * 0x9E3779B97F4A7C15ull ^ k.operand) ^ size_t(k.kind);
        }
    };
    std::unordered_map<IconOpKey, std::shared_ptr<icon::Data>, IconOpHash> iconOpMemo;
    // Prints who owns the resident bytes, and how much of the process's RSS that explains (memstats.cpp).
    void memoryReport(FILE* out, const MemPhases& ph);
    int iconTypeId = -2;  // the /icon type, found on first use
    Value opacityName;    // the interned "opacity", once it exists (sight reads it on every tile)
    // Whether a tile blocks sight, by tile: the low 30 bits of Datum::watchEpoch << 2 | 1
    // clear, 2 opaque; stale under any other epoch, and all of it once the epoch leaves the 2^30 window opqWindow names.
    // A move clears its two tiles and a write to opacity its tile; any other change to a turf's contents bumps the epoch.
    std::vector<uint32_t> opqTile;
    uint64_t opqWindow = ~0ull;
    // The light a tile gives off, by tile, kept the same way: the low 24 bits of that epoch << 8 | the light + 1.
    std::vector<uint32_t> lumTile;
    uint64_t lumWindow = ~0ull;
    void forgetTile(const Atom* t) {  // what both know of a turf
        if (!t || t->tag() != Tag::Turf || !t->tile) return;
        if (t->tile <= opqTile.size()) opqTile[t->tile - 1] = 0;
        if (t->tile <= lumTile.size()) lumTile[t->tile - 1] = 0;
    }
    bool opqInSetLoc = false;
    bool opqVerify = false;  // WITHIN_SIGHT_VERIFY=1: compare every cached answer with a fresh one
    uint64_t opqMismatches = 0;
    size_t iconFilesBytes = 0;  // their pixels, bounded
    // Either a drawn one (kind, a, b, randType) or an operation on others: + - * /, 'n' (negated) or 't' (turned). The
    // right side is another generator or `by`: 1, 3 or 20 (a colour matrix) numbers, or 4 of a colour.
    struct GeneratorState {
        std::string kind;
        Value a, b;
        int randType = 0;
        char op = 0;
        std::shared_ptr<const GeneratorState> left, right;
        std::vector<float> by;
        std::string shown;  // `by` as text
        uint32_t nodes = 1;
    };
    std::unordered_map<const Datum*, GeneratorState> generators;  // each /generator's constructor arguments
    Value methodSpread;  // the arglist of the built-in member call being made, for named arguments
    // ---- file() values: an immediate of tag 0x27 naming a path in a table that is never freed ----
    Value fileValue(std::string_view path);
    bool isFileValue(const Value& v) const { return v.tag() == Tag(0x27); }
    const std::string& filePath(const Value& v) const;
    // A file a player gave: DM sees `name`, its bytes are at `path`, which the security level does not guard.
    Value givenFile(const std::string& path, const std::string& name);
    const std::string* givenName(const Value& v) const;

    // ---- the info panel (ops_std.cpp) ----
    // What one Stat() run put on the panels. statpanel(name) opens or finds a panel, stat() adds a row to the
    // panel last named that way, and only the panel the client has selected is the "active" one. Nothing is
    // recorded outside a run (`stat.running`); a run that sleeps keeps the capture open until it returns.
    struct StatRow {
        std::string label;
        Value value;
    };
    struct StatPanelRows {
        std::string name;
        std::vector<StatRow> rows;
    };
    struct StatRun {
        bool running = false;
        std::string selected;  // the tab the client chose; empty means the first one
        std::vector<StatPanelRows> panels;
        int cur = -1;
        // The task of the run the capture belongs to. A run that was given up while asleep carries on in the
        // scheduler, and what it puts on a panel after it wakes is not the new run's.
        const Task* owner = nullptr;
        bool claim = false;  // the next task callFromNative starts is the run's
        void clear() {
            panels.clear();
            cur = -1;
        }
    } stat;
    bool statRecords() const { return stat.running && (!stat.owner || curTask == stat.owner); }
    int statOpen(const std::string& name);  // the panel's index, registering it on first use; `cur` is not moved
    bool statActive(int idx) const;

    // ---- clients (client.cpp): a /client and its mob, with no wire ----
    // address/major: what the connection told the server; they are written to the /client before its New() runs.
    // A New() that sleeps leaves the client without a mob; the mob is made and logged in when it returns.
    Value connectClient(const std::string& key, const std::string& address = "", int major = 516, int build = 1684,
                        float zone = 0, uint32_t computerId = 0);
    // The base /client/New(): puts the client in the mob that still holds its ckey (the body its player left),
    // else in a new world.mob, logs it in, and returns it.
    Value clientDefaultNew(const Value& client);
    Status setClientMob(const Value& client, Value mob);
    // The bases of client/Move() and of the direction procs client/North() .. client/Southwest() (dir 1 2 4 8 5 9 6 10;
    // clientDirOfProc is 0 for any other name).
    static int clientDirOfProc(std::string_view name);
    Value clientMoveDefault(const Value& client, const Value& dest, int dir, const Value& usr);
    Value clientStepDefault(const Value& client, int dir, const Value& usr);
    Value clientStepDefault(const Value& client, const Value& mob, int dir, const Value& usr);
    Value mobMoveDefault(const Value& mob, const Value& dest, int dir, const Value& usr);
    // client.bound_x/bound_y/bound_width/bound_height/bounds/virtual_eye: derived from the eye, the view and the
    // client's pixel offsets on every read. False for any other name.
    bool clientDerivedVar(const Value& client, std::string_view name, Value& out);
    // The player left: the mob loses its client but keeps key and ckey, so a reconnect finds it.
    void endClient(Value client);
    void endPlayerOf(Atom* mob);
    void disconnectClient(const Value& client);
    std::vector<Value> endingClients_;  // those whose Del() or Logout() is running
    // mob.key = K / mob.ckey = K: the connected client of that key moves onto the mob (Logout, Login), as
    // client.mob = mob does. False for anything else, which is a plain store: not a mob, no such player, or
    // the player is already there.
    bool keyTransfer(const Value& mob, const Value& key);
    std::vector<Value> clients;
    void endIfNoMob(const Value& client);
    std::vector<std::string> pendingLogins;  // connected once /world/New has returned
    // boot() stops when this returns true (a wall-clock budget); checked between tasks.
    std::function<bool()> stopRequested;
    std::function<void()> afterWorldInit;  // called once the map is built, before /world/New
    Heap::CompactStats worldCompact;       // what compactLists() found once the map was built
    // Runs fn(result) when a task that slept inside a native call finishes.
    Task* lastSlept = nullptr;  // the task callFromNative left asleep, else null
    void onFinish(Task* t, std::function<void(Value)> fn);
    void runFinishHook(Task* t);
    // Raw relocation: no Enter/Exit/Entered/Exited (`atom.loc = x`, new with a loc, coordinate assignment).
    void setLoc(Atom* a, Atom* loc);
    Atom* contentsOwner(const List* l);  // whose `contents` l is; null for the world's
    struct {
        Tag kind = Tag::Obj;
        uint32_t id = 0;
    } emptyContents_;  // whose empty `contents` was read last
    Atom* placementTurf(Atom* area,
                        Atom* mover);  // where a movable put in the area lands: its first turf that lets it Enter
    Value moveAtom(Atom* a, Atom* newloc, int dir, float stepX = 0, float stepY = 0);
    enum class MoveProc { Enter, Exit, Entered, Exited, Cross, Uncross, Crossed, Uncrossed, Bump };
    ProcInfo* moveProc(const Atom* a, MoveProc p);  // the world's own, else null
    int moveMode() const;                           // world.movement_mode
    struct BoxSlots {
        uint16_t stepX = ObjType::kNoSlot, stepY = 0, boundX = 0, boundY = 0, width = 0, height = 0, stepSize = 0,
                 flags = 0;
    };
    const BoxSlots& boxSlots();
    bool isBoxSlot(uint16_t slot);
    bool movesByTile(const Atom* a);
    bool wholeTiles(uint16_t slot, double v);
    bool fillsTile(const Atom* a);  // its box is just the tile it stands on
    bool anyOverhang() const { return !overhangs_.empty(); }
    bool reachesOver(Atom* a) const { return !overhangs_.empty() && overhangs_.count(a); }  // other turfs too
    void boxChanged(Atom* a);  // keeps it in the contents of the turfs it reaches over
    struct UsrScope {
        Interp& in;
        const Value* was;
        UsrScope(Interp& i, const Value& v) : in(i), was(std::exchange(i.moveUsr_, &v)) {}
        ~UsrScope() { in.moveUsr_ = was; }
        UsrScope(const UsrScope&) = delete;
    };
    Value moveUsr() const;
    // Native bases of the movement procs, for `..()` and for a call no override intercepts.
    bool atomNative(Frame& f, Atom* self, const DmString* name, std::vector<Value>& args, Value& out);
    void defaultLogin(Atom* mob);
    bool enterAllowed(Atom* loc, Atom* mover, const Value& from = Value());
    bool exitAllowed(Atom* loc, Atom* mover, const Value& to = Value());
    bool crossAllowed(Atom* mover, Atom* obstacle);
    bool baseCross(Atom* mover, Atom* obstacle);
    void baseBump(Atom* mover, Atom* obstacle);
    void basePassed(Atom* loc, MoveProc what, std::vector<Value> args);
    // Retypes a map cell in place (`new /turf/T(existingTurf)`).
    bool retypeTurf(Atom* turf, int type);
    Atom* vivifyArea(int type);
    size_t gridSize() const { return grid_.size(); }
    Atom* gridAt(size_t i) const { return grid_[i]; }
    int maxX() const { return maxX_; }
    int maxY() const { return maxY_; }
    int maxZ() const { return maxZ_; }
    uint64_t gridGen() const { return gridGen_; }  // moves when the map gets another size
    void resizeGrid(int nx, int ny, int nz);
    bool cutTiles(int nx, int ny, int nz);
    void dropTurfs(std::vector<Value> cut);
    Value locateTag(const DmString* tag) const;
    void setTag(Datum* d, const Value& oldTag, const Value& tag);
    // Named lists an atom serves lazily: overlays, underlays, vis_contents, vis_locs, verbs.
    bool isLazyListName(const DmString* n) const;
    void refreshVisLocs(Datum* d, const Value& list);
    void visHoldersOf(const Datum* d, std::vector<Datum*>& hs);
    void visUnshow(Datum* d);
    void clientsUnshow(Datum* d);
    bool visReaches(Datum* d, const Datum* target);
    bool visTakes(const List* l, const Value& e);
    // The live vis_contents lists made so far (only their atoms can hold anything): list -> its holder, with bit 0 set
    // while the list has changed since it was last counted. A list counts only while its holder's var still holds it.
    std::unordered_map<const List*, uintptr_t> visHolders_;
    std::vector<const List*> visDirty_;
    size_t visFreedSince_ =
        0;  // lists gone since the index was rebuilt: the index rebuilds once they outnumber the rest
    void addVisHolder(Datum* d, List* l);
    void visTouched(const List* l);
    void visFreed(const List* l);
    void visCount(const List* l);
    bool visShows(const List* l, uintptr_t holder, const Datum* d);
    // held atom -> the lists that have held it since they were last counted, a superset a read checks one by one. Past
    // 32 lists the atom is crowded ({nullptr}: one gas overlay can be in every turf of a zone) and a read checks them all.
    std::unordered_map<const Datum*, std::vector<const List*>> visIndex_;
    bool visStale_ = true;  // rebuilt from every holder at the next read
    Status undefinedVar(Frame& f, const Value& recv, const DmString* name);
    Value* staticCell(Datum* d, const DmString* name);
    Status setVarsEntry(Frame& f, List* l, const Value& key, Value v);
    void applyEntries(Datum* d, const std::vector<dmb::TypeVar>& vars);
    void applyMapOverride(Datum* d, const dmb::MapPopEntry& e);
    Value worldDatum() { return worldDatum_; }
    int globalSlot(uint32_t idx) const { return static_cast<int>(idx); }
    Status newObject(Frame& f, const Value& type, Value* args, uint32_t argc, bool& pushedFrame);
    void datumZero(Datum* d);
    void datumDestroying(Datum* d);
    // What becomes of the procs that have d as src or usr when it goes (srcgone.cpp).
    void killProcsOf(const Datum* d);
    bool inCall(const Frame* fr) const;
    void dropQuestion(Task* t);
    void resumeGone(Frame& f, uint32_t ip);
    void caughtGone(Frame& f);
    void endGone(Frame& f);  // ends it at its next instruction, if it still has no other src
    Status runGone(Frame& f);
    // `del x`: Del() with the real count, or the engine half when none is declared.
    void delObject(Value v, const Value& usr = Value());  // usr: that of an atom's Del()
    void destroyDatum(Datum* d, uint32_t own = 0);        // own: references of the caller's
    uint32_t engineHolds(const Datum* d, uint32_t own);
    bool queued(const Task* t) const;
    uint32_t netSeq_ = 0;

    // ---- state shared with handlers ----
    Task* curTask = nullptr;
    Frame* faultFrame = nullptr;
    std::string faultMsg;
    bool faultChain = false;  // `Maximum recursion level`: unwinds the whole chain
    void end(Ending e);
    void runNext();  // the first in the queue
    Ending ending_ = Ending::None;
    bool endNow_ = false;
    Task* worldNewTask_ = nullptr;  // until it has first run
    bool fromQueue_ = false;        // a task out of the queue runs; world.New() does not count as one before it slept
    bool worldDelRun_ = false;
    bool rebooting_ = false;  // from the base world.Reboot() on, when shutdown() no longer counts
    bool delAsleep_ = false;  // the reboot waits for world.Del()
    int maxDepth = 400;

    // The innermost frame on the task's chain with an open try, or null.
    Frame* findCatchFrame(Task* t);
    // Transfers control to that frame's catch block with `v` as the exception, freeing the frames above it.
    void deliverCatch(Task* t, Frame* cf, Value v);
    Value makeException(Frame* origin, const std::string& msg);
    bool faultThrown = false;  // an uncaught `throw`: the log gets the first line only
    Value faultThrownValue;    // what it threw, for /world/Error
    void reportFault(Frame* origin, const std::string& msg);
    // Measurement only (WITHIN_FAULT_HIST=1): every fault, caught or logged, counted by source line, proc and
    // digit-folded message. faultHistText() renders it, most frequent first.
    void noteFault(Frame* origin, const std::string& msg, bool caught);
    bool faultHistOn_ = false;
    bool echoFileWrites_ = false;  // WITHIN_ECHO_FILE_WRITES=1: file writes also reach the log sink (measurement)
    std::string logFile_;
    std::unordered_map<std::string, uint64_t> faultHist_;

    std::string faultHistText() const;
    // The source file and line a frame is at, from the debug ops before its instruction; false without them.
    bool sourceLine(const Frame* fr, const DmString*& file, uint32_t& line) const;
    // The base /world/Error(): the report of the error being handled, as it would have been logged.
    void worldErrorDefault();
    bool loopYield(Frame& f);
    std::string traceBlock(Frame* top, const std::string& msg, bool brief = false);
    bool shortTrace() { return ++errorsTraced_ > 19; }
    uint64_t errorsTraced_ = 0;
    // The DM call stack of every task that is still alive, for a world that is running but not getting anywhere.
    std::string liveStacks(size_t maxTasks = 12);
    std::string frameLine(const Frame* fr);
    std::string atomText(const Value& v);
    std::string argText(const Value& v);

    // Subtypes of a type by ordinal, for typesof().
    const std::vector<int>& typeKids(int t);
    // Compiled /regex objects, by datum; the entry outlives the datum (a seam).
    std::unordered_map<const Datum*, std::shared_ptr<void>> regexes;
    std::unordered_map<std::string, std::shared_ptr<void>> regexCache;  // by flags and pattern
    // /savefile trees, by datum (savefile.cpp).
    std::unordered_map<const Datum*, SaveStore> savefiles;
    std::unordered_map<std::string, std::weak_ptr<SaveTree>> saveTrees;  // the open ones, by file
    std::vector<std::shared_ptr<SaveTree>> saveDirty;                    // the ones their files are behind of
    std::unordered_map<uint64_t, Value> savedFiles;                      // files read from savefiles, by content
    std::string savedDir;                                                // the folder of those that are not icons
    // /database and /database/query objects (database.cpp), and the open connections by file path. The engine
    // is plugged in by the host; without one every Execute fails with an error naming it.
    SqlEngine* sql = nullptr;
    // world.Export's network (netengine.h). Without one an http address answers as an unreachable host.
    NetEngine* net = nullptr;
    // Moves the waiting tasks whose request has finished back to the scheduler; boot() and advance() call it.
    void pollNet();
    // The value world.Export returns for a finished request.
    Value exportResult(const NetReply& r);
    std::unordered_map<const Datum*, std::unique_ptr<DbState>> dbObjs;
    std::unordered_map<std::string, std::weak_ptr<SqlConn>> sqlConns;
    // A connection a query opened by a text path is never closed.
    std::unordered_map<std::string, std::shared_ptr<SqlConn>> sqlPinned;

    Value randomFloat();
    uint32_t randomWord();
    void seedRandom(uint32_t seed);
    bool isAtomType(int type) const;
    std::string rawName(const Value& v);
    bool isAtomValue(const Value& v);
    Value formatTemplate(const DmString* tmpl, Value* args, uint32_t argc);
    // \ref's word: refWord, with a type path filed under its atom kind's tag.
    uint32_t refWordOf(const Value& v) const;
    uint8_t ownRefKind(const Value& v) const;
    static constexpr uint8_t kAppearanceRef = 0x3a;  // the tag \ref gives a static appearance
    void logBlock(const std::string& blk);
    // X.appearance = src on an atom, image or mutable_appearance.
    void setAppearance(const Value& dst, const Value& src);
    struct LookMap {
        struct Var {
            uint16_t from, to;
            const DmString* name;
            bool box;  // maptext_width or maptext_height
        };
        uint16_t count = 0;  // the source type's slots when this was worked out
        std::vector<Var> slots;
    };
    const LookMap& lookMap(const ObjType* src);
    void placeLook(uint32_t entry);
    void growLooks();
    std::unordered_map<const ObjType*, LookMap> lookMaps_;
    std::vector<const Datum*> settling_;          // whose parts settleParts is at
    std::vector<uint32_t> lookTable_, lookHash_;  // open addressing by hash: image id + 1; the hash of each id
    size_t lookUsed_ = 0;                         // slots of the table that are not free
    // Where the appearance vars of one type are and where another keeps them, in appearanceVarNames' order.
    struct LookPair {
        struct Var {
            uint16_t from, to;
            bool plain;  // neither a list nor a matrix
        };
        uint16_t fromCount = 0, toCount = 0;  // the types' slots when this was worked out
        std::vector<Var> slots;
    };
    struct TypePairHash {
        size_t operator()(const std::pair<const ObjType*, const ObjType*>& p) const {
            return (reinterpret_cast<uintptr_t>(p.first) >> 4) * 31 + (reinterpret_cast<uintptr_t>(p.second) >> 4);
        }
    };
    std::unordered_map<std::pair<const ObjType*, const ObjType*>, LookPair, TypePairHash> lookPairs;
    std::vector<const DmString*> appearanceVarNames;  // builtins.cpp's appearance var names, resolved on first use
    // Turns v into what d's visual var `name` stores for it (visual.cpp), along with what the write does to a
    // neighbour: "#rrggbbaa" sets alpha, and alpha goes into a colour matrix. False when the var itself must not be
    // written; *error is then set if the write is a runtime error.
    Status lookField(Frame& f, const Value& look, const DmString* name, uint16_t slot, Value& out);
    void face(Datum* d, int dir);  // turns a movable, as a step does
    bool storeVisual(Datum* d, const DmString* name, Value& v, const char** error = nullptr);
    // A colour list as an atom or image keeps it.
    void settleColor(Datum* d, Value& v);
    int visualKindOf(const DmString* name);
    std::vector<std::pair<const DmString*, uint8_t>> visualKinds_;  // the visual var names, hashed by pointer
    static size_t visualHash(const DmString* s) {
        return (reinterpret_cast<uintptr_t>(s) >> 4) * 0x9E3779B1u >> 7 & 255;
    }
    // The type whose compiled appearance a datum wears: an /image or /mutable_appearance made from an atom, a type
    // or another image keeps that source's (its mouse-proc bits), as does a datum given a mutable_appearance's
    // appearance; anything else is its own type.
    int appearanceSourceType(const Value& v) const;
    // looks.cpp: the static appearance of an atom, an image, a mutable_appearance or a type, one object for each look.
    Value lookOf(const Value& src);
    void settleParts(Datum* d);
    Value lookOfPart(const Value& v);
    Value overlayEntry(const List* l, const Value& e);
    Value overlayMatch(const List* l, const Value& probe);
    void lookGone(const Datum* d);
    // vmAux of a datum that wears the appearance of a text (`X.appearance = "state"`).
    static constexpr uint32_t kTextAppearance = 0xffffffffu;
    bool textAppearance(const Value& v) const;
    void logLine(std::string_view s) {
        if (!logFile_.empty()) {
            appendFileLine(logFile_, s);
            if (echoFileWrites_ && logSink) logSink(s);
            return;
        }
        if (logSink) logSink(s);
    }
    // `F << text` on a file(): appends the text and a newline, creating missing directories. False when the file cannot
    // be opened (a directory, an unwritable path); the write is then dropped.
    bool appendFileLine(const std::string& path, std::string_view text);
    // `world.log = file(path)`: the log lines go to that file until world.log is set to anything else.
    const std::string& logFile() const { return logFile_; }
    void setLogFile(std::string path) { logFile_ = std::move(path); }
    bool echoFileWrites() const { return echoFileWrites_; }

private:
    std::deque<Task*> ready_;
    std::vector<Task*> netWaiters_;
    std::map<int64_t, std::vector<Task*>> sleeping_;
    std::vector<std::unique_ptr<Task>> tasks_;
    std::unordered_map<Task*, std::function<void(Value)>> finishHooks_;
    std::vector<Task*> freeTasks_;
    const Datum* goneOf_ = nullptr;  // what is being deleted, and the frames that name it
    std::vector<std::pair<Task*, Frame*>> goneFrames_;
    std::vector<Value> goneHeld_;  // what frames had as usr and is gone; let go of at the next tick
    uint64_t seq_ = 0;
    int64_t ticks_ = 0, timeMs_ = 0;
    int tickLagMs_ = 100;
    // Tick-time model state: the tick began at tickStartNs_ (instruction count tickStartInstrs_), and the last
    // kCpuWindow ticks' final usage feed world.cpu. bootTick_ holds until the first tick boundary.
    static constexpr size_t kCpuWindow = 16;
    bool bootTick_ = true;
    int64_t tickStartNs_ = 0;
    int64_t idleSkippedMs_ = 0;  // game time boot() jumped over because nothing was ready (vmrun runs unpaced)
    uint64_t tickStartInstrs_ = 0;
    std::array<double, kCpuWindow> cpuRing_{};
    size_t cpuAt_ = 0;
    void beginTick();
    static int64_t wallNs();
    // Frames that wait to be used again, by the words of their block, linked by `caller`.
    static constexpr uint32_t kPooledWords = 256;
    struct FreeFrames {
        Frame* head = nullptr;
        uint32_t count = 0;
    };
    std::array<FreeFrames, kPooledWords> framePool_;
    static Frame* makeFrame(uint32_t words);
    void dropExtras(Frame* f);
    void dropStorage(Frame* f);
    void keepFrame(Frame* f) {
#ifndef WITHIN_NO_POOL
        if (const uint32_t w = f->blockWords; w < kPooledWords && framePool_[w].count < 256) [[likely]] {
            f->caller = framePool_[w].head;
            framePool_[w].head = f;
            ++framePool_[w].count;
            return;
        }
#endif
        std::free(static_cast<void*>(f));
    }
    std::unordered_map<uint32_t, Frame*> namedFrames_;  // by serial
    uint32_t frameSerials_ = 0;
    std::vector<std::vector<int>> typeKids_;
    std::vector<std::string> filePaths_;
    std::unordered_map<std::string, std::string> given_;  // path -> the name DM sees
    std::unordered_map<std::string, uint32_t> fileIdx_;
    std::vector<Atom*> grid_;   // turfs, flat: ((z-1)*maxY + (y-1))*maxX + (x-1)
    std::vector<Atom*> areas_;  // area instances in creation order
    void dropOverhang(Atom* a);
    void appendOwn(Atom* loc, const Value& v);
    std::unordered_map<Atom*, std::vector<Atom*>> overhangs_;  // a movable -> the turfs it reaches over besides its loc
    BoxSlots boxSlots_;
    std::array<const DmString*, 9> moveNames_{};
    bool moveNamesKnown_ = false;
    int maxX_ = 0, maxY_ = 0, maxZ_ = 0;
    uint64_t gridGen_ = 0;
    std::vector<Value> cutTurfs_;  // deleted with their tiles in this tick, as native code under way may name them
    Value worldDatum_;
    bool worldNameCleared_ = false, worldMobCleared_ = false;  // set to null, so the compiled value no longer shows
    Value worldParams_;                                        // world.params
    // A compiled /world/Error() gets each runtime error the log would; one it raises itself is logged as is.
    ProcInfo* worldError_ = nullptr;
    bool worldErrorLooked_ = false, inWorldError_ = false;
    std::string pendingErrorBlock_;  // the report the handler's ..() writes
    bool wantsWorldError(const Frame* origin);
    void callWorldError(Frame* origin, Value e, const std::string& blk);
    Value exceptionOf(Frame* origin, const std::string& msg, const std::string& blk);
    std::unordered_map<Atom*, Value> areaViews_;  // each area's composed contents list, reused until the map changes
    void touchArea(Atom* container);

public:
    // area.contents.Add(x) puts x in the area (a movable on its first turf); Remove leaves that to the next Add.
    void areaContentsOp(Atom* area, bool add, const std::vector<Value>& args);

private:
    std::unordered_map<const DmString*, Value> tags_;  // the tag table owns one reference per tagged datum
    bool worldInitDone_ = false;
    bool tick5Seen_ = false;
    uint32_t mtState_[624];
    int mtIdx_ = 625;
    uint32_t nestBase_ = 0;  // depth of the frame that called into native code, so nested runs keep counting
    void dropEnums(Frame* f);

public:
    uint64_t internalFaults = 0;               // exceptions and fatal signals the proc boundary turned into a defect
    std::unordered_set<uint32_t> copiedFiles;  // file() values that fcopy_rsc() has returned
    Value connecting_;                         // the client whose New() runs, not yet in the list
    // The usr of what a native move runs: the mob that moves, else that of the code that asked for the move.
    const Value* moveUsr_ = nullptr;

private:
    bool oomLogged_ = false;
};

// Out-of-line op families, registered once from the Interp constructor.
void registerCoreOps();
void registerFlowOps();
void registerCallOps();
void registerTextOps();
void registerListOps();
void registerMathOps();
void registerAtomOps();
void registerMoveOps();
void registerFileOps();
void registerJsonOps();
void registerStdOps();
void registerGradientOps();
void registerJsonDecodeOps();
void registerCallExtOps();
void registerBuiltinOps();
void registerUiOps();

}  // namespace within::vm
