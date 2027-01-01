// Calls, object lifecycle, scheduling and output.
#include <optional>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "core/devenv.h"
#include "host.h"
#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

constexpr uint32_t kArglist = 0xffff;

// Pops `argc` arguments in push order, or spreads one list when the arglist sentinel is given.
// stale: the operand slots keep their references (a text template reads its arguments in place).
std::vector<Value> popArgs(Frame& f, uint32_t argc, Value* spread = nullptr, bool stale = false) {
    std::vector<Value> out;
    if (argc == kArglist) {
        Value l = f.pop();
        if (l.isList())
            for (const Value& v : *l.list()) out.push_back(v);
        if (spread) *spread = std::move(l);
        return out;
    }
    if (argc > f.sp) argc = f.sp;
    out.resize(argc);
    for (uint32_t k = argc; k-- > 0;) out[k] = stale ? f.popStale() : f.pop();
    return out;
}

// The arguments of a call on the way from the operand stack to the callee. What nobody took goes last to first.
struct CallArgs {
    static constexpr uint32_t kMost = 8;
    Value v[kMost];
    uint32_t n;
    CallArgs(Frame& f, uint32_t argc) : n(argc) {
        for (uint32_t k = n; k-- > 0;) v[k] = f.pop();
    }
    CallArgs(const Value* from, uint32_t argc) : n(argc) { std::copy(from, from + n, v); }
    CallArgs(const CallArgs&) = delete;
    CallArgs& operator=(const CallArgs&) = delete;
    ~CallArgs() {
        for (uint32_t k = n; k-- > 0;) v[k] = Value();
    }
    static bool fits(const Frame& f, uint32_t argc) { return argc <= kMost && argc <= f.sp; }
};

const char* kDepthMsg = kRecursionMsg;

}  // namespace

// An arglist may be associative: its text keys name the callee's parameters, whatever comes before them fills the
// positions in order.
Status bindNamed(Interp& in, Frame& f, ProcInfo* p, std::vector<Value>& args, const Value& spread) {
    if (!spread.isList() || !spread.list()->hasAssoc()) return Status::Ok;
    const List* l = spread.list();
    const std::vector<std::string> names = in.prog.paramNames(*p);
    if (names.size() < p->nargs) return Status::Ok;  // names unknown
    std::vector<Value> out(std::max<size_t>(names.size(), l->size()));
    size_t next = 0;
    bool named = false;
    for (const Value& e : *l) {
        if (e.isString() && l->assocHas(e)) {
            const auto it = std::find(names.begin(), names.end(), e.str()->view());
            if (it == names.end()) return in.raiseText(f, "bad arg name '" + std::string(e.str()->view()) + "'");
            out[static_cast<size_t>(it - names.begin())] = l->assocGet(e);
            named = true;
        } else if (named) {
            return in.raise(f, "positional parameters must precede all named args");
        } else {
            out[next++] = e;
        }
    }
    args = std::move(out);
    return Status::Ok;
}

// Runs `p` on its own: when it sleeps the caller goes on at once, with its `.` as of then.
static Status callDetached(Interp& in, Frame& f, ProcInfo* p, const Value& src, std::vector<Value> args,
                           const char* site) {
    if (in.overCap(site)) {
        f.push(Value());
        return Status::Ok;
    }
    in.sleptDot = Value();
    in.wantSleptDot = true;
    in.wantByName = std::exchange(in.nextByName, false);
    Value r = in.callFromNative(p, src, std::move(args), f.usr);  // usr carries over
    if (r.isNull()) r = std::move(in.sleptDot);
    in.sleptDot = Value();
    f.push(std::move(r));
    return Status::Ok;
}

// Starts `p` on top of `f`. A waitfor = 0 proc runs detached: the caller resumes at once.
static Status callProc(Interp& in, Frame& f, ProcInfo* p, const Value& src, Value* args, uint32_t argc) {
    const Code& c = in.prog.code(*p);
    if (c.ins.size() < 2) return in.defect(f, "proc %s has no body", p->path.c_str());
    if (!p->waitfor)
        return callDetached(in, f, p, src, {std::make_move_iterator(args), std::make_move_iterator(args + argc)},
                            "a waitfor = 0 call");
    Frame* callee = in.enter(&f, p, src, args, argc);
    callee->usr = f.usr;
    in.curTask->top = callee;
    if (callee->depth >= static_cast<uint32_t>(in.maxDepth)) {
        // The frame that crosses the limit is entered and faults at once, so it heads the trace; the whole chain then
        // unwinds.
        in.faultChain = true;
        return in.raise(*callee, "%s", kDepthMsg);
    }
    return Status::Call;
}

Status callProc(Interp& in, Frame& f, ProcInfo* p, const Value& src, std::vector<Value>& args) {
    return callProc(in, f, p, src, args.data(), static_cast<uint32_t>(args.size()));
}

Status begunByName(Interp& in, Frame& f, Status st) {
    in.nextByName = false;
    if (st == Status::Call && in.curTask->top->caller == &f) in.curTask->top->flags |= FF_BYNAME;
    return st;
}

Status callNoWait(Interp& in, Frame& f, ProcInfo* p, const Value& src, std::vector<Value>& args) {
    if (in.prog.code(*p).ins.size() < 2) return in.defect(f, "proc %s has no body", p->path.c_str());
    return callDetached(in, f, p, src, std::move(args), "a call()() by path");
}

namespace {

Status opCall(Interp& in, Frame& f, const Ins& i) {
    if (i.a < in.prog.procs.size() && CallArgs::fits(f, i.b)) {
        CallArgs args(f, i.b);
        return callProc(in, f, in.prog.procs[i.a].get(), Value(), args.v, args.n);
    }
    Value spread;
    std::vector<Value> args = popArgs(f, i.b, &spread);
    if (i.a >= in.prog.procs.size()) {
        std::string nm = in.prog.builtinName(i.a);
        return in.defect(f, "built-in proc %s is not implemented", nm.empty() ? "?" : nm.c_str());
    }
    ProcInfo* p = in.prog.procs[i.a].get();
    if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
    return callProc(in, f, p, Value(), args);
}

// Resolves the proc a member call names. Axis 0/1: a name string id. Axis 2/3: a global proc index.
const DmString* memberName(Interp& in, uint32_t axis, uint32_t id) {
    if (axis < 2) return in.prog.codeString(id);
    return in.prog.globalProcName(id);
}

static bool isClientMouseProc(std::string_view n) {
    return n == "Click" || n == "DblClick" || n == "MouseDown" || n == "MouseUp" || n == "MouseDrag" ||
           n == "MouseDrop" || n == "MouseEntered" || n == "MouseExited" || n == "MouseMove" || n == "MouseWheel";
}

// A bare call (`Moved(...)`) names its proc but not its receiver, and the receiver register still holds whatever the
// last member access left there. When that cannot own the proc and src can, the call was meant for src.
static bool registerCannotOwn(Interp& in, const Value& recv, const DmString* name) {
    if (recv.isList()) {
        std::string_view n = name->view();
        for (const char* m : {"Add", "Copy", "Cut", "Find", "Insert", "Join", "Remove", "RemoveAll", "Splice", "Swap"})
            if (n == m) return false;
        return true;
    }
    if (recv.isHeap() && !recv.isString())
        return !in.prog.findProc(in.typeOf(recv), name) && !in.prog.findVerb(in.typeOf(recv), name);
    return false;
}

// Sends the call on, to src when a bare name was meant for it.
Status sendMember(Interp& in, Frame& f, const VRNode& rn, Value recv, const DmString* name, std::vector<Value>& args,
                  const Value& spread) {
    if (rn.kind == VK::BareMember && !recv.identical(f.src) && (f.src.isHeap() || f.src.tag() == Tag::Turf) &&
        !f.src.isString() && !f.src.isList() && registerCannotOwn(in, recv, name) &&
        (in.prog.findProc(in.typeOf(f.src), name) || in.prog.findVerb(in.typeOf(f.src), name)))
        recv = f.src;
    return callMember(in, f, std::move(recv), name, args, spread);
}

// Arguments nobody took go last to first.
struct DropArgs {
    std::vector<Value>& args;
    ~DropArgs() {
        while (!args.empty()) args.pop_back();
    }
};

bool isMemberMark(const VRNode& n) { return n.kind == VK::Field && !n.name && n.sub >= 0; }

// `x.contents.Add(...)` or `.Remove(...)`, by the node of x.contents; null for any other call.
const VRNode* contentsCall(const Interp& in, const Code& c, const VRNode& rn, const DmString* name) {
    const VRNode& cn = isMemberMark(rn) ? c.vr[static_cast<size_t>(rn.sub)] : rn;
    if (cn.kind != VK::Field || cn.name != in.prog.nm.contents || !name) return nullptr;
    return name->view() == "Add" || name->view() == "Remove" ? &cn : nullptr;
}

// Any member call, its arguments in a vector.
Status memberCall(Interp& in, Frame& f, const Ins& i, const DmString* name) {
    const VRNode& rn = f.code->vr[i.a];
    Value spread;
    std::vector<Value> args = popArgs(f, i.c, &spread);
    const DropArgs drop{args};
    const std::string_view pname = name ? name->view() : std::string_view("?");
    Value recv;
    if (rn.kind == VK::BareMember) {
        // The receiver register: whatever last set it, with a bracketed expression's changes undone (0x142/0x143).
        recv = receiverOf(f);
    } else {
        if (const VRNode* cn = contentsCall(in, *f.code, rn, name)) {
            // area.contents.Add/Remove without composing the whole list (it is O(turfs), once per call)
            Value base;
            Status s = in.loadRef(f, *f.code, cn->sub, base);
            if (s != Status::Ok) return s;
            if (Atom* area = in.atomOf(base); area && area->tag() == Tag::Area) {
                if (pname == "Remove")
                    contentsRemove(in, area, args);
                else if (s = contentsAdd(in, f, area, args); s != Status::Ok)
                    return s;
                Value stub = in.heap.newList();  // the receiver register now holds the list, as it would have
                stub.list()->setView(List::kAreaContents, base);
                f.cached = std::move(stub);
                f.push(Value());
                return Status::Ok;
            }
            if (base.isNull()) return in.raise(f, "Cannot read null.contents");
            f.cached = base;
            s = in.getField(f, base, cn->name, recv);
            if (s != Status::Ok) return s;
        } else {
            Status s = in.loadRef(f, *f.code, static_cast<int32_t>(i.a), recv);
            if (s != Status::Ok) return s;
        }
        if (recv.isNull()) return in.raise(f, "Cannot execute null.%s().", std::string(pname).c_str());
    }
    if (!name) return in.defect(f, "member call names an unknown proc (axis %u, id %u)", i.aux, i.b);
    if (i.aux == 1 || i.aux == 3) {  // the verb form of a name call: a type without that verb does nothing
        Value to = recv;
        if (in.pointed(recv))
            if (Status s = in.derefLoad(f, recv, to); s != Status::Ok) return s;
        const int t = in.typeOf(to);
        if (t >= 0 && !to.isList()) {
            if (ProcInfo* vp = in.prog.findVerb(t, name)) {
                if (Status s = bindNamed(in, f, vp, args, spread); s != Status::Ok) return s;
                return callProc(in, f, vp, to, args);
            }
            f.push(Value());
            return Status::Ok;
        }
    }
    return sendMember(in, f, rn, std::move(recv), name, args, spread);
}

// The call as compiled code mostly has it: a few arguments for a proc of the receiver's type.
Status opMemberCall(Interp& in, Frame& f, const Ins& i) {
    const VRNode& rn = f.code->vr[i.a];
    const DmString* name = memberName(in, i.aux, i.b);
    if (!name || i.aux == 1 || i.aux == 3 || !CallArgs::fits(f, i.c) || contentsCall(in, *f.code, rn, name))
        return memberCall(in, f, i, name);
    CallArgs args(f, i.c);
    Value recv;
    if (rn.kind == VK::BareMember) {
        recv = receiverOf(f);
    } else {
        if (Status s = in.loadRef(f, *f.code, static_cast<int32_t>(i.a), recv); s != Status::Ok) return s;
        if (recv.isNull()) return in.raise(f, "Cannot execute null.%s().", std::string(name->view()).c_str());
    }
    if (recv.isHeap() && !recv.isString() && !recv.isList()) {
        const uint32_t t = recv.datum()->vmFlags;
        if (!in.prog.isOwnType(t))
            if (ProcInfo* p = in.prog.findProc(static_cast<int>(t), name); p && !p->ofIcon)
                return callProc(in, f, p, recv, args.v, args.n);
    }
    std::vector<Value> rest(std::make_move_iterator(args.v), std::make_move_iterator(args.v + args.n));
    const DropArgs drop{rest};
    return sendMember(in, f, rn, std::move(recv), name, rest, Value());
}

// What /client's own procs do, reached by `..()` or by a call of one the world has no override of.
static std::optional<Status> clientBase(Interp& in, Frame& f, const Value& client, const DmString* name,
                                        std::vector<Value>& args) {
    const std::string_view n = name->view();
    if (n == "AllowUpload") {  // the base takes every file
        f.push(Value::number(1));
        return Status::Ok;
    }
    // The base /client/Topic() hands the link to the datum it names: hsrc.Topic(href, href_list).
    if (n == "Topic") {
        Value hsrc = args.size() > 2 ? args[2] : Value();
        if (hsrc.isHeap() && !hsrc.isString() && !hsrc.isList() && !hsrc.identical(client)) {
            if (ProcInfo* tp = in.prog.findProc(in.typeOf(hsrc), name)) {
                args.resize(2);
                return callProc(in, f, tp, hsrc, args);
            }
        }
        f.push(Value());
        return Status::Ok;
    }
    // The base /client/Click() and the other mouse procs run the atom's own, with the client's arguments after the
    // object: client.Click(object, location, control, params) -> object.Click(location, control, params).
    if (isClientMouseProc(n)) {
        Value target = args.empty() ? Value() : args[0];
        if (in.atomOf(target))
            if (ProcInfo* mp = in.prog.findProc(in.typeOf(target), name)) {
                args.erase(args.begin());
                return callProc(in, f, mp, target, args);
            }
        f.push(Value());
        return Status::Ok;
    }
    // The base /client/Move(loc, dir) moves the mob: src.mob.Move(loc, dir).
    if (n == "Move") {
        int dir = args.size() > 1 && args[1].isNumber() ? int(args[1].num()) : 0;
        f.push(in.clientMoveDefault(client, args.empty() ? Value() : args[0], dir, f.usr));
        return Status::Ok;
    }
    // The base /client/North() and the other direction procs step the mob: src.Move(get_step(mob, dir), dir).
    if (int dir = Interp::clientDirOfProc(n)) {
        f.push(in.clientStepDefault(client, dir, f.usr));
        return Status::Ok;
    }
    return std::nullopt;
}

bool badMove(Interp& in, Frame& f, const Atom* self, const DmString* name, const std::vector<Value>& args, Status& st) {
    if (args.empty() || args[0].isNull() || in.atomOf(args[0]) || name->view() != "Move") return false;
    if (!in.prog.types[self->vmFlags]->movable || isPixloc(in, args[0]) || isVector(in, args[0])) return false;
    st = in.raise(f, "Cannot execute %s.Enter().", in.dmOperand(args[0]).c_str());
    return true;
}

// `..()`: the next override up the chain, with this frame's live arguments.
Status opSuper(Interp& in, Frame& f, const Ins& i) {
    ProcInfo* parent = in.prog.parentProc(f.proc);
    const uint32_t nloc = f.proc->nlocals;
    if (parent && i.op == OP_SUPERARGS && CallArgs::fits(f, i.a)) {
        CallArgs args(f, i.a);
        return callProc(in, f, parent, f.src, args.v, args.n);
    }
    if (parent && i.op != OP_SUPERARGS && std::min(f.argc, f.nslots - nloc) <= CallArgs::kMost) {
        CallArgs args(f.slots() + nloc, std::min(f.argc, f.nslots - nloc));
        return callProc(in, f, parent, f.src, args.v, args.n);
    }
    std::vector<Value> args;
    if (i.op == OP_SUPERARGS) {
        args = popArgs(f, i.a);
    } else {
        for (uint32_t k = 0; k < f.nslots - nloc; ++k) args.push_back(f.slots()[nloc + k]);
        if (f.argc < args.size()) args.resize(f.argc);
    }
    if (parent) return callProc(in, f, parent, f.src, args);
    if (Status st; saveHook(in, f, f.src, f.proc->name, args, st)) {
        if (st == Status::Ok) f.push(Value());
        return st;
    }
    if (f.src.tag() == Tag::Datum && f.proc->name->view() == "operator>>") return in.raise(f, "bad input src");
    if (f.src.tag() == Tag::Datum && f.proc->name->view() == "operator<<") {  // the first argument to the second
        args.resize(std::max<size_t>(args.size(), 2));
        f.push(Value());
        return outputTo(in, f, args[1], args[0]);
    }
    // The base /client/New() is what gives the client its mob, so the player has one while New() goes on.
    if (f.src.tag() == Tag::Client && f.proc->name->view() == "New") {
        f.push(in.clientDefaultNew(f.src));
        return Status::Ok;
    }
    if (f.src.tag() == Tag::Client)
        if (const std::optional<Status> done = clientBase(in, f, f.src, f.proc->name, args)) return *done;
    // The base /client/Stat() is what runs the mob's.
    if (in.stat.running && f.src.tag() == Tag::Client && f.proc->name->view() == "Stat" && f.usr.isHeap()) {
        if (ProcInfo* mp = in.prog.findProc(in.typeOf(f.usr), f.proc->name)) return callProc(in, f, mp, f.usr, args);
    }
    if (f.src.tag() == Tag::World && f.proc->name->view() == "Reboot") in.rebootDefault();
    if (f.src.tag() == Tag::World && f.proc->name->view() == "Error") {
        in.worldErrorDefault();
        f.push(Value());
        return Status::Ok;
    }
    if (Atom* a = in.atomOf(f.src)) {
        Value out;
        if (Status s; badMove(in, f, a, f.proc->name, args, s)) return s;
        if (in.atomNative(f, a, f.proc->name, args, out)) {
            f.push(std::move(out));
            return Status::Ok;
        }
    }
    const DmString* del = in.heap.strings().find("Del");
    if (del && f.proc->name == del && f.src.tag() != Tag::Client && f.src.tag() != Tag::Turf && f.src.isHeap() &&
        f.src.tag() != Tag::String && f.src.tag() != Tag::List) {
        in.destroyDatum(f.src.datum());
        f.dot = Value();
        f.ip = static_cast<uint32_t>(f.code->ins.size()) - 1;
        if (f.code->ins[f.ip - 1].op == OP_END) --f.ip;
    }
    f.push(Value());
    return Status::Ok;
}

// `..(name = value, ...)`: the parent proc, its parameters filled by name from one association list.
Status opSuperNamed(Interp& in, Frame& f, const Ins&) {
    Value al = f.pop();
    ProcInfo* parent = in.prog.parentProc(f.proc);
    if (!parent) {
        f.push(Value());
        return Status::Ok;
    }
    std::vector<Value> args;
    if (al.isList()) args.assign(al.list()->begin(), al.list()->end());
    if (Status s = bindNamed(in, f, parent, args, al); s != Status::Ok) return s;
    return callProc(in, f, parent, f.src, args);
}

// `.()` and `.(a, b)`: the same proc again.
Status opSelfCall(Interp& in, Frame& f, const Ins& i) {
    std::vector<Value> args;
    if (i.op == OP_SELF) {
        args = popArgs(f, i.a);
    } else {
        uint32_t nloc = f.proc->nlocals;
        for (uint32_t k = 0; k < f.argc; ++k) args.push_back(f.slots()[nloc + k]);
    }
    return callProc(in, f, f.proc, f.src, args);
}

// The same in a proc begun by name, which passes that on. Its `..()` needs a src.
template <OpFn Op, bool Super>
Status opAgain(Interp& in, Frame& f, const Ins& i) {
    if (!(f.flags & FF_BYNAME)) [[likely]]
        return Op(in, f, i);
    if (Super && (f.src.isNull() || f.src.tag() == Tag::Gone))
        return in.raise(f, "Cannot execute null.%s().", std::string(f.proc->name->view()).c_str());
    in.nextByName = true;
    return begunByName(in, f, Op(in, f, i));
}

}  // namespace

// Runs New() on an object just made, when its type has one; the object is the result either way. Without `waits` a
// New() that sleeps gives it back at once.
Status callNew(Interp& in, Frame& f, int t, Value obj, std::vector<Value>& args, const Value& spread, bool waits) {
    const DmString* nn = in.heap.strings().find("New");
    ProcInfo* p = nn ? in.prog.findProc(t, nn) : nullptr;
    if (!p) {
        if (spread.isList() && obj.tag() == Tag::Datum && !isBuiltinType(in, t))
            return in.raise(f, "illegal use of list2args() or named parameters");
        f.push(std::move(obj));
        return Status::Ok;
    }
    in.prog.code(*p);
    if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
    const Value usr = obj.tag() == Tag::Mob ? obj : f.usr;  // a new mob is the usr of its own New()
    if (!waits) {
        if (!in.overCap("a waitfor = 0 call")) in.callFromNative(p, obj, std::move(args), usr);
        f.push(std::move(obj));
        return Status::Ok;
    }
    Frame* callee = in.enter(&f, p, obj, args.data(), static_cast<uint32_t>(args.size()));
    callee->usr = usr;
    callee->flags |= FF_NEWOBJ;
    callee->retOverride = std::move(obj);
    in.curTask->top = callee;
    if (callee->depth >= static_cast<uint32_t>(in.maxDepth)) {
        in.faultChain = true;
        return in.raise(*callee, "%s", kDepthMsg);
    }
    return Status::Call;
}

static Atom* firstArea(Interp& in, int type) {
    IdTable& tab = in.heap.table(Tag::Area);
    for (uint32_t id = 0, end = tab.bound(); id < end; ++id)
        if (auto* a = static_cast<Atom*>(tab.get(id)); a && !a->deleted() && int(a->vmFlags) == type) return a;
    return nullptr;
}

namespace {
// `new type(args)`. pos are the positional arguments only and named the `name = value` ones: the built-in
// types are constructed from those, a user New() from args (named values included, bound by name).
Status newCall(Interp& in, Frame& f, const Value& type, std::vector<Value>& args, const std::vector<Value>& pos,
               const std::vector<std::pair<std::string, Value>>& named, const Value& spread) {
    if (type.tag() == Tag(0x28)) {  // /list
        Value l = makeList(in);
        bool dims = !args.empty() && std::all_of(args.begin(), args.end(), [](const Value& v) { return v.isNumber(); });
        if (dims) {  // new /list(2, 3): two lists of three; one number is that many nulls
            if (std::any_of(args.begin(), args.end(), [](const Value& a) { return a.num() >= kMaxListLen; })) {
                in.outOfMemory();
                f.push(Value());
                return Status::Ok;
            }
            auto build = [&](auto&& self, size_t d) -> Value {
                Value r = makeList(in);
                r.list()->resize(static_cast<uint32_t>(std::max(0.0f, args[d].num())));
                if (d + 1 < args.size())
                    for (uint32_t k = 0; k < r.list()->size(); ++k) r.list()->set(k, self(self, d + 1));
                return r;
            };
            l = build(build, 0);
        } else {
            for (const Value& a : args) l.list()->append(a);
        }
        f.push(std::move(l));
        return Status::Ok;
    }
    if (type.tag() == Tag(0x26)) {  // new /obj/x/proc/p(loc, name, desc): a verb for loc, named only by position
        const bool byPosition = named.empty() && !spread.isList();
        auto arg = [&](size_t k) { return k < pos.size() ? pos[k] : Value(); };
        Value loc = arg(0);
        if (pos.empty())
            for (const auto& [k, v] : named)
                if (k == "loc") loc = v;
        return newVerb(in, f, type, loc, byPosition ? arg(1) : Value(), byPosition ? arg(2) : Value());
    }
    int t = -1;
    if (type.tag() == Tag::DatumType && in.prog.alistType >= 0 && in.typeOf(type) == in.prog.alistType) {
        if (!spread.isList() && !pos.empty()) return in.raise(f, "arglist required in new /alist()");
        Value l = makeList(in);
        l.list()->setRole(List::kAlist);
        if (spread.isList())
            for (const Value& k : *spread.list()) alistSet(l.list(), k, spread.list()->assocGet(k));
        else
            for (const auto& [k, v] : named) alistSet(l.list(), in.str(k), v);
        f.push(std::move(l));
        return Status::Ok;
    }
    const dmb::MapPopEntry* mod = nullptr;
    if (type.tag() == Tag(0x27)) {  // new /file(path), which is file(path)
        if (args.empty() || args[0].isNull())
            f.push(Value());
        else if (in.isFileValue(args[0]) || in.prog.resourceOf(args[0]))  // a resource is its own file
            f.push(args[0]);
        else
            f.push(in.fileValue(in.toText(args[0])));
        return Status::Ok;
    }
    if (type.tag() == Tag::DatumType)
        t = static_cast<int>(type.immediateId());
    else if (type.isString())
        t = in.prog.typeByPath(type.str()->view());
    else if (type.tag() == Tag(0x24))
        t = in.prog.saveType;            // /savefile
    else if (type.tag() == Tag(0x29)) {  // `new /T{var = value}`: a type constant carrying overrides
        mod = in.prog.dmb.modType(static_cast<int>(type.immediateId()));
        if (mod) t = mod->global;
    }
    if (t < 0 && devEnv("WITHIN_DEBUG_CALL"))
        std::fprintf(stderr, "[new] type tag=%#x bits=%#llx\n", unsigned(type.tag()), (unsigned long long)type.bits());
    if (t < 0 && (type.isList() || (type.isHeap() && !type.isString())))
        return in.raise(f, "new() called with an object of type %s instead of the type path itself",
                        in.typePath(type).c_str());
    if (t < 0) return in.raise(f, "Cannot create objects of type null.");
    Value obj;
    if (t == in.prog.pixlocType) {  // null without arguments
        Status s = pixlocConstruct(in, f, args, obj);
        if (s == Status::Ok) f.push(std::move(obj));
        return s;
    }
    Atom* at = !args.empty() ? in.atomOf(args[0]) : nullptr;
    const TypeInfo& ti = *in.prog.types[static_cast<size_t>(t)];
    if (ti.atomKind == 1 && at && at->tag() == Tag::Turf && in.retypeTurf(at, t)) {
        // `new /turf/T(existingTurf)` changes the cell's type in place.
        obj = Value::of(at);
        in.applyPlan(obj, t);
    } else if (Atom* area = ti.tag == Tag::Area && at && at->tag() == Tag::Turf ? firstArea(in, t) : nullptr) {
        // `new /area/T(turf)` puts the turf in the T there is, and calls its New() only for a type with edits.
        obj = Value::of(area);
        in.setLoc(at, area);
        if (!mod) {
            f.push(std::move(obj));
            return Status::Ok;
        }
    } else {
        try {
            obj = in.instantiate(t);
        } catch (const std::length_error&) {
            in.logLine("BUG: Maximum number of user types exceeded (16777215)!");
            return in.raise(f, "Cannot execute null.New().");
        }
        if (ti.movable && at) in.setLoc(static_cast<Atom*>(obj.datum()), at);
        if (ti.tag == Tag::Area && at && at->tag() == Tag::Turf) in.setLoc(at, static_cast<Atom*>(obj.datum()));
        if (PixelSpot spot; ti.movable && !at && !args.empty() && isPixloc(in, args[0]) &&
                            pixelTarget(in, static_cast<Atom*>(obj.datum()), args[0], spot)) {
            in.setLoc(static_cast<Atom*>(obj.datum()), spot.turf);
            putSteps(in, static_cast<Atom*>(obj.datum()), spot);
        }
    }
    if (mod) in.applyMapOverride(obj.datum(), *mod);
    const bool image = in.prog.types[static_cast<size_t>(t)]->visFamily == kVisImage;
    std::vector<Value> slots;
    if (image)
        if (Status s = imageNewArgs(in, f, pos, named, spread.isList(), slots); s != Status::Ok) return s;
    if (isBuiltinType(in, t)) {
        Status s = builtinConstruct(in, f, t, obj, pos, named);
        if (s != Status::Ok) return s;
    }
    return callNew(in, f, t, std::move(obj), image ? slots : args, image ? Value() : spread);
}

Status opNew(Interp& in, Frame& f, const Ins& i) {
    std::vector<Value> args = popArgs(f, i.a);
    Value type = f.pop();
    return newCall(in, f, type, args, args, {}, Value());
}

// NEWVAR: the arguments arrive as one list, a named one as an association.
Status opNewVariant(Interp& in, Frame& f, const Ins&) {
    Value al = f.pop();
    Value type = f.pop();
    std::vector<Value> args, pos;
    std::vector<std::pair<std::string, Value>> named;
    if (al.isList()) {
        const List* l = al.list();
        for (const Value& e : *l) {
            if (l->hasAssoc() && l->assocHas(e)) {
                Value v = l->assocGet(e);
                args.push_back(v);
                if (e.isString())
                    named.emplace_back(std::string(e.str()->view()), v);
                else
                    pos.push_back(v);
                continue;
            }
            args.push_back(e);
            pos.push_back(e);
        }
    }
    return newCall(in, f, type, args, pos, named, al);
}

Status opDel(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.tag() == Tag::World) {
        in.endWorld();
        return Status::Ok;
    }
    if (v.tag() == Tag::Gone) in.logLine("BUG: Del(ref type=34)");
    if (v.tag() == Tag::Gone || (v.isHeap() && v.tag() == Tag::Image && v.datum()->frozen()))
        return in.raise(f, "bad del");
    if (in.isFilter(v)) return Status::Ok;  // it stays where it is
    const Atom* a = in.atomOf(v);           // what is in it holds it too
    const bool looks = !v.isHeap() || v.ptr()->rc > 1 || (a && a->contents.isList() && a->contents.list()->size());
    in.delObject(std::move(v), f.usr);
    if (f.goneIp && looks) [[unlikely]]
        in.endGone(f);
    return Status::Ok;
}

Status opSleep(Interp& in, Frame& f, const Ins&) {
    Value d = f.pop();
    if (numOf(d) < 0) return Status::Ok;
    in.sleepTask(in.curTask, in.ticksForDelay(numOf(d)));
    return Status::Yield;
}

Status opSpawn(Interp& in, Frame& f, const Ins& i) {
    Value d = f.pop();
    int64_t ticks = in.ticksForDelay(numOf(d));
    if (in.overCap("spawn()")) {  // dropped: reads as a block that ran and returned at once
        f.ip = i.a;
        return Status::Ok;
    }
    Frame* c = in.newFrame(f.proc, *f.code, f.nslots);
    c->ip = f.ip;  // the block starts at the next instruction
    c->argc = f.argc;
    c->depth = 1;
    Value* s = f.slots();
    Value* t = c->slots();
    for (uint32_t k = 0; k < f.nslots; ++k) t[k] = s[k];
    for (uint32_t k = 0; k < f.sp; ++k) c->push(f.stack[k]);  // where a `for(i = 1 to 3)` around the block has got to
    c->src = f.src;
    c->usr = f.usr;
    c->cached = f.cached;
    c->elemIdx = f.elemIdx;
    c->condFlag = f.condFlag;
    c->flags = f.flags & FF_BYNAME;
    if (f.enums) c->enums = new std::vector<Enum>(*f.enums);
    Task* nt = in.newTask(c);
    f.ip = i.a;
    if (in.spawnNowOn && in.spawnRunsNow(numOf(d))) {
        in.spawnNow(nt, f);
        return Status::Ok;
    }
    in.spawnAfter(nt, ticks);
    return Status::Ok;
}

// What `<<` writes of a value into a log or a file: text, a number or null (an empty line). A list or a datum
// writes nothing.
bool writesText(const Value& v) { return v.isNull() || v.isString() || v.isNumber(); }

// Neither the log nor a file takes styling (0xff and its selector byte).
std::string unstyled(std::string_view text) {
    std::string plain;
    for (size_t k = 0; k < text.size(); ++k) {
        if (static_cast<unsigned char>(text[k]) == kFmtMarker && k + 1 < text.size())
            ++k;
        else
            plain += text[k];
    }
    return plain;
}

// `F << v` on a file(). A file with no name writes to the world log.
bool fileWrite(Interp& in, const Value& recv, const Value& v) {
    if (in.givenName(recv)) return true;  // what fcopy_rsc() copied, or a player gave, does not change
    const std::string& path = in.filePath(recv);
    if (writesText(v)) {
        std::string t = v.isNull() ? std::string() : unstyled(in.toText(v));
        if (path.empty()) {
            in.logLine(t);
        } else {
            in.appendFileLine(path, t);
            if (in.echoFileWrites()) in.logLine(t);
        }
    }
    return true;
}

void emit(Interp& in, const Value& recv, const std::string& text) {
    if (recv.tag() == Tag::World) { in.logLine(unstyled(text)); }
    if (in.host) in.host->output(recv, text);
}

bool isSoundDatum(Interp& in, const Value& v) {
    if (!v.isHeap() || v.isString() || v.isList()) return false;
    for (int t = in.typeOf(v); t >= 0; t = in.prog.types[static_cast<size_t>(t)]->parent)
        if (in.prog.types[static_cast<size_t>(t)]->path == "/sound") return true;
    return false;
}

}  // namespace

bool isLogTarget(Interp& in, const Value& v) {
    return in.isFileValue(v) || (v.tag() == Tag::World && v.immediateId() == 1);
}

namespace {

// `D << v` on a datum of the world's own runs its operator<<; what that returns is not used.
bool userOutput(Interp& in, const Value& recv, const Value& v) {
    if (recv.tag() != Tag::Datum) return false;
    ProcInfo* p = in.userOperator(recv, "operator<<");
    if (p) in.callFromNative(p, recv, {v});
    return p;
}

// Each log or file of a list gets the value; the list's players get it from the host.
Status outputToLogs(Interp& in, Frame& f, const List* l, const Value& v) {
    const std::vector<Value> to(l->begin(), l->end());
    for (const Value& e : to)
        if (isLogTarget(in, e)) {
            if (v.tag() == Tag::World && v.immediateId() == 0) return in.raise(f, "bad output value");
            if (in.isFileValue(e)) {
                if (!in.filePath(e).empty())
                    if (Status s = in.checkDisk(f, in.filePath(e)); s != Status::Ok) return s;
                fileWrite(in, e, v);
            } else if (writesText(v)) {
                emit(in, e, in.toText(v));
            }
        }
    return Status::Ok;
}

}  // namespace

// `recv << v`
Status outputTo(Interp& in, Frame& f, const Value& recv, const Value& v) {
    if (v.tag() == Tag::World && v.immediateId() == 0 && isLogTarget(in, recv)) return in.raise(f, "bad output value");
    if (v.tag() == Tag::World && v.immediateId() == 0 && recv.tag() == Tag::World) return Status::Ok;
    if (userOutput(in, recv, v)) return Status::Ok;
    if (recv.isList())
        if (Status s = outputToLogs(in, f, recv.list(), v); s != Status::Ok) return s;
    if (in.isFileValue(recv)) {
        if (!in.filePath(recv).empty())
            if (Status s = in.checkDisk(f, in.filePath(recv)); s != Status::Ok) return s;
        if (fileWrite(in, recv, v)) return Status::Ok;
    }
    if (Status s; savefileStore(in, f, recv, v, s)) return s;
    if (isSoundDatum(in, v)) {
        if (in.host) in.host->outputSound(recv, v);
        return Status::Ok;
    }
    if (recv.tag() == Tag::World && recv.immediateId() == 1 && !writesText(v) && (v.isList() || v.isHeap()))
        return Status::Ok;
    emit(in, recv, in.toText(v));
    return Status::Ok;
}

namespace {

Status opOutput(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value recv = f.pop();
    return outputTo(in, f, recv, v);
}

Status opFormat(Interp& in, Frame& f, const Ins& i) {
    const DmString* tmpl = in.prog.codeString(i.a);
    if (!tmpl) return in.defect(f, "format template #%u not found", i.a);
    std::vector<Value> args = popArgs(f, i.b);
    f.push(in.formatTemplate(tmpl, args.data(), static_cast<uint32_t>(args.size())));
    return Status::Ok;
}

Status opOutputFormat(Interp& in, Frame& f, const Ins& i) {
    const DmString* tmpl = in.prog.codeString(i.a);
    if (!tmpl) return in.defect(f, "format template #%u not found", i.a);
    std::vector<Value> args = popArgs(f, i.b);
    Value s = in.formatTemplate(tmpl, args.data(), static_cast<uint32_t>(args.size()));
    Value recv = f.pop();
    if (userOutput(in, recv, s)) return Status::Ok;
    if (recv.isList())
        if (Status st = outputToLogs(in, f, recv.list(), s); st != Status::Ok) return st;
    if (in.isFileValue(recv)) {
        if (!in.filePath(recv).empty())
            if (Status st = in.checkDisk(f, in.filePath(recv)); st != Status::Ok) return st;
        if (fileWrite(in, recv, s)) return Status::Ok;
    }
    if (Status st; savefileStore(in, f, recv, s, st)) return st;
    emit(in, recv, std::string(s.str()->view()));
    return Status::Ok;
}

}  // namespace

// recv.name(args): a user proc, a built-in list proc, a built-in datum proc, or an atom's native proc.
Status callMember(Interp& in, Frame& f, Value recv, const DmString* name, std::vector<Value>& args, const Value& spread,
                  bool byText) {
    auto pn = [&] { return std::string(name->view()); };
    if (recv.isString() || recv.isNumber() || recv.tag() == Tag::DatumType || recv.tag() == Tag::MobType ||
        recv.tag() == Tag::ObjType || recv.tag() == Tag::TurfType || recv.tag() == Tag::AreaType)
        return in.raise(f, "Cannot execute %s.%s().", in.dmOperand(recv).c_str(), pn().c_str());
    if (recv.isList()) {
        Value out;
        bool handled = false;
        Status s = listMethod(in, f, name, recv, args, out, handled);
        if (s != Status::Ok) return s;
        if (!handled) {
            if (devEnv("WITHIN_DEBUG_CALL")) {
                std::string els;
                for (uint32_t k = 0; k < recv.list()->size() && k < 6; ++k)
                    els += " | " + in.toText(recv.list()->at(k));
                std::fprintf(stderr, "[call] %s on a list of %u:%s\n", pn().c_str(), recv.list()->size(), els.c_str());
            }
            return in.raise(f, "undefined proc or verb /list/%s().\n", pn().c_str());
        }
        f.push(std::move(out));
        return Status::Ok;
    }
    if (in.pointed(recv)) {  // a pointer sends it to what it points to
        Value at;
        if (Status s = in.derefFully(f, recv, at); s != Status::Ok) return s;
        return callMember(in, f, std::move(at), name, args, spread, byText);
    }
    int t = in.typeOf(recv);
    ProcInfo* p = byText ? in.grantedVerb(recv, name) : nullptr;
    if (!p && t >= 0) p = byText ? in.prog.findCallable(t, name) : in.prog.findProc(t, name);
    if (p && isIconBuiltinStub(in, recv, p)) p = nullptr;
    if (!p) {
        if (recv.isNull()) return in.raise(f, "Cannot execute null.%s().", pn().c_str());
        if (recv.tag() == Tag::Client)
            if (const std::optional<Status> done = clientBase(in, f, recv, name, args)) return *done;
        Value out;
        bool handled = false;
        // The compiled name of a built-in proc with an underscore (Find_char) is held as its display text.
        const DmString* bname = name;
        Value holder;
        if (name->view().find(' ') != std::string_view::npos) {
            std::string us(name->view());
            for (char& c : us)
                if (c == ' ') c = '_';
            holder = in.str(us);
            bname = holder.str();
        }
        if (Status st; saveHook(in, f, recv, name, args, st)) {
            if (st == Status::Ok) f.push(Value());
            return st;
        }
        in.methodSpread = spread;
        Status s = builtinMethod(in, f, recv, bname, args, out, handled);
        in.methodSpread = Value();
        if (s != Status::Ok) return s;
        if (handled) {
            f.push(std::move(out));
            return Status::Ok;
        }
        Atom* a = in.atomOf(recv);
        if (Status st; a && badMove(in, f, a, name, args, st)) return st;
        if (a && in.atomNative(f, a, name, args, out)) {
            f.push(std::move(out));
            return Status::Ok;
        }
        if (devEnv("WITHIN_DEBUG_CALL"))
            std::fprintf(stderr, "[call] %s on tag=%#x type=%d (%s) bits=%#llx\n", pn().c_str(), unsigned(recv.tag()),
                         t, t >= 0 ? in.prog.types[size_t(t)]->path.c_str() : "-", (unsigned long long)recv.bits());
        if (recv.isHeap() && !recv.isString()) {
            if (recv.tag() == Tag::Image && recv.datum()->frozen())
                return in.raise(f, "Cannot execute .%s().", pn().c_str());
            const bool bare = in.isFilter(recv) || recv.tag() == Tag::Image || isVector(in, recv) || isPixloc(in, recv);
            return in.raise(f, "undefined proc or verb %s/%s().\n", bare ? "" : in.typePath(recv).c_str(),
                            pn().c_str());
        }
        if (recv.tag() == Tag::World && recv.immediateId() != 1)
            return in.raise(f, "undefined proc or verb /%s().\n", pn().c_str());
        return in.raise(f, "Cannot execute %s.%s().", in.dmOperand(recv).c_str(), pn().c_str());
    }
    if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
    return callProc(in, f, p, recv, args);
}

// A proc named by path: `/proc/foo` (global) or `/mob/proc/foo` (that type's proc, run with no src).
// The key a proc is filed under: a name with an underscore is held as its display text, spaces for underscores.
static const DmString* procKey(Interp& in, std::string_view name) {
    if (name.find('_') != std::string_view::npos && name.rfind("operator", 0) != 0) {
        std::string disp(name);
        for (char& c : disp)
            if (c == '_') c = ' ';
        if (const DmString* d = in.heap.strings().find(disp)) return d;
    }
    return in.heap.strings().find(name);
}

ProcInfo* procByPath(Interp& in, std::string_view path) {
    size_t k = path.find("/proc/");
    if (k == std::string_view::npos) k = path.find("/verb/");
    if (k == std::string_view::npos) {
        if (path.rfind("proc/", 0) == 0)
            path.remove_prefix(5);
        else if (!path.empty() && path[0] == '/')
            path.remove_prefix(1);
        const DmString* n = procKey(in, path);
        return n ? in.prog.globalProc(n) : nullptr;
    }
    std::string_view type = path.substr(0, k), name = path.substr(k + 6);
    const DmString* n = procKey(in, name);
    if (!n) return nullptr;
    if (type.empty()) return in.prog.globalProc(n);
    int t = in.prog.typeByPath(type);
    return t < 0 ? nullptr : in.prog.findProc(t, n);
}

Status callGlobal(Interp& in, Frame& f, const Value& name, std::vector<Value>& args, const Value& spread) {
    ProcInfo* p =
        name.isString() && name.str()->view().substr(0, 1) == "/" ? procByPath(in, name.str()->view()) : nullptr;
    if (name.tag() == Tag(0x26)) p = in.prog.procAt(name.immediateId());
    if (!p) return in.raise(f, "bad proc");
    if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
    return callProc(in, f, p, Value(), args);
}

std::vector<Value> takeArgs(Frame& f, uint32_t argc, Value* spread) { return popArgs(f, argc, spread); }

void registerCallOps() {
    reg(OP_CALL, opCall, "CALL");
    // CALL1C: a call whose arguments are one arglist (the compiler's form for a named-argument call).
    reg(
        OP_CALL1C,
        [](Interp& in, Frame& f, const Ins& i) {
            Value spread;
            std::vector<Value> args = popArgs(f, kArglist, &spread);
            if (i.a >= in.prog.procs.size()) return in.defect(f, "built-in proc #%u is not implemented", i.a);
            ProcInfo* p = in.prog.procs[i.a].get();
            if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
            return callProc(in, f, p, Value(), args);
        },
        "CALL1C");
    reg(OP_MEMBERCALLK, opMemberCall, "MEMBERCALLK");
    reg(OP_MEMBERCALL, opMemberCall, "MEMBERCALL");
    reg(OP_SUPER, opAgain<opSuper, true>, "SUPER");
    reg(OP_SUPERARGS, opAgain<opSuper, true>, "SUPERARGS");
    reg(0xc9, opAgain<opSuperNamed, true>, "SUPERNAMED");
    reg(OP_SELFFWD, opAgain<opSelfCall, false>, "SELFFWD");
    reg(OP_SELF, opAgain<opSelfCall, false>, "SELF");
    reg(OP_NEW, opNew, "NEW");
    reg(0xcf, opNewVariant, "NEWVAR");
    reg(OP_DEL, opDel, "DEL");
    reg(OP_SLEEP, opSleep, "SLEEP");
    reg(OP_SPAWN, opSpawn, "SPAWN");
    reg(OP_OUTPUT, opOutput, "OUTPUT");
    reg(OP_FORMAT, opFormat, "FORMAT");
    reg(OP_OUTPUTFMT, opOutputFormat, "OUTPUTFMT");
}

}  // namespace within::vm
