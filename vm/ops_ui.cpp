// The client-facing builtins: browse, browse_rsc, output to a control, link, winset, winget, winexists, winclone,
// winshow, alert and input. Each hands the receiver and the text to vm::Host and does nothing else; the three that need
// an answer (winget, alert, input) ask the host for a ticket and park the task, one tick at a time, until the player
// replies or the budget runs out.
#include <algorithm>
#include <cstdlib>

#include "host.h"
#include "ops.h"

namespace within::vm {

namespace {

// How long a task waits for a client before it gives up, in ticks.
constexpr int64_t kWingetTimeoutTicks = 100;
constexpr int64_t kPromptTimeoutTicks = 600;

std::string trimmed(std::string s) {
    auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    size_t a = 0, b = s.size();
    while (a < b && ws(s[a])) ++a;
    while (b > a && ws(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// A /client, or a mob whose `client` var holds one; null otherwise.
Value clientOf(Interp& in, const Value& v) {
    if (!v.isHeap() || v.isString() || v.isList()) return Value();
    if (v.tag() == Tag::Client) return v;
    Datum* d = v.datum();
    uint16_t s = d->type()->slotOf(in.heap.strings().find("client"));
    if (s == ObjType::kNoSlot) return Value();
    Value c = d->get(s);
    return c.tag() == Tag::Client ? c : Value();
}

std::string textOf(Interp& in, const Value& v) { return v.isNull() ? std::string() : in.toText(v); }

bool isFileLike(Interp& in, const Value& v) { return in.isFileValue(v) || v.tag() == Tag(0x0c); }

// `target << browse(body[, name])`: stack [target][body][name?]. A null name is the default window.
Status opBrowse(Interp& in, Frame& f, const Ins& i) {
    Value name = i.op == 0xab ? f.pop() : Value();
    Value body = f.pop();
    Value target = f.pop();
    if (in.host) in.host->browse(target, body, textOf(in, name));
    return Status::Ok;
}

Status opBrowseRsc(Interp& in, Frame& f, const Ins&) {
    Value name = f.pop();
    Value file = f.pop();
    Value target = f.pop();
    if (file.isString()) file = in.fileValue(std::string(file.str()->view()));
    // browse_rsc also accepts a live /icon, without an explicit fcopy_rsc.
    if (!isFileLike(in, file) && !iconIsIcon(in, file)) return in.raise(f, "bad resource file");
    if (in.host) in.host->browseRsc(target, file, textOf(in, name));
    return Status::Ok;
}

// output(value, control): a null value sends nothing, a file is offered to the control as its page.
Status opOutputControl(Interp& in, Frame& f, const Ins&) {
    Value ctrl = f.pop();
    Value val = f.pop();
    Value recv = f.pop();
    if (val.tag() == Tag::World && val.immediateId() == 0) {
        const auto log = [&](const Value& e) { return isLogTarget(in, e); };
        if (log(recv) || (recv.isList() && std::any_of(recv.list()->begin(), recv.list()->end(), log)))
            return in.raise(f, "bad output value");
    }
    if (!in.host || val.isNull()) return Status::Ok;
    if (isFileLike(in, val))
        in.host->outputFile(recv, val, textOf(in, ctrl));
    else
        in.host->outputControl(recv, textOf(in, val), textOf(in, ctrl));
    return Status::Ok;
}

Status opLink(Interp& in, Frame& f, const Ins&) {
    Value url = f.pop();
    Value recv = f.pop();
    if (url.isNull()) return Status::Ok;
    if (!url.isString()) return in.raise(f, "bad url");
    if (in.host) in.host->link(recv, std::string(url.str()->view()));
    return Status::Ok;
}

Status opWinset(Interp& in, Frame& f, const Ins&) {
    Value params = f.pop();
    Value ctrl = f.pop();
    Value target = f.pop();
    if (clientOf(in, target).isNull()) return in.raise(f, "bad client");
    if (in.host) in.host->winset(target, textOf(in, ctrl), textOf(in, params));
    return Status::Ok;
}

Status opWinclone(Interp& in, Frame& f, const Ins&) {
    Value clone = f.pop();
    Value templ = f.pop();
    Value target = f.pop();
    if (clientOf(in, target).isNull()) return in.raise(f, "bad client");
    if (in.host) in.host->winclone(target, textOf(in, templ), textOf(in, clone));
    return Status::Ok;
}

Status opWinshow(Interp& in, Frame& f, const Ins&) {
    Value show = f.pop();
    Value win = f.pop();
    Value target = f.pop();
    if (clientOf(in, target).isNull()) return in.raise(f, "bad client");
    if (in.host) in.host->winshow(target, textOf(in, win), truthy(show));
    return Status::Ok;
}

// Parks the running task for another tick. The instruction runs again when it wakes, with its operands
// still on the stack.
Status park(Interp& in, Frame& f) {
    --f.ip;
    in.sleepTask(in.curTask, 1);
    return Status::Yield;
}

// winexists(target, id): stack [target][id]. The client is asked for the control's type and its answer is the
// result. A target no client can be asked about, or one that does not answer in time, gets the host's own
// answer from the skin and the windows the world made.
Status opWinexists(Interp& in, Frame& f, const Ins&) {
    Task* t = in.curTask;
    auto finish = [&](const std::string& v) {
        t->ticket = 0;
        f.pop();
        f.pop();
        f.push(in.str(v));
        return Status::Ok;
    };
    auto local = [&]() {
        return in.host ? in.host->winexists(f.stack[f.sp - 2], textOf(in, f.stack[f.sp - 1])) : std::string();
    };
    if (t->ticket == 0) {
        const Value& target = f.stack[f.sp - 2];
        if (clientOf(in, target).isNull()) return in.raise(f, "bad client");
        uint32_t tk = in.host ? in.host->askWinexists(target, textOf(in, f.stack[f.sp - 1])) : 0;
        if (!tk) return finish(local());
        t->ticket = tk;
        t->budget = kWingetTimeoutTicks;
    }
    QueryPoll q = in.host->pollQuery(t->ticket);
    if (q.state == QueryPoll::Answered) return finish(q.text);
    if (q.state == QueryPoll::Refused) return finish(local());
    if (t->budget-- <= 0) {
        in.host->dropQuery(t->ticket);
        return finish(local());
    }
    return park(in, f);
}

// winget(target, control, params): stack [target][control][params]; pushes the player's answer.
Status opWinget(Interp& in, Frame& f, const Ins&) {
    Task* t = in.curTask;
    auto finish = [&](Value v) {
        t->ticket = 0;
        f.pop();
        f.pop();
        f.pop();
        f.push(std::move(v));
        return Status::Ok;
    };
    if (t->ticket == 0) {
        const Value& params = f.stack[f.sp - 1];
        const Value& ctrl = f.stack[f.sp - 2];
        const Value& target = f.stack[f.sp - 3];
        if (clientOf(in, target).isNull()) return in.raise(f, "bad client");
        uint32_t tk = in.host ? in.host->askWinget(target, textOf(in, ctrl), trimmed(textOf(in, params))) : 0;
        if (!tk) return finish(Value());
        t->ticket = tk;
        t->budget = kWingetTimeoutTicks;
    }
    QueryPoll q = in.host->pollQuery(t->ticket);
    if (q.state == QueryPoll::Answered) return finish(in.str(q.text));
    if (q.state == QueryPoll::Refused) return finish(in.str(""));  // answered with nothing: DM's empty string
    if (t->budget-- <= 0) {
        in.host->dropQuery(t->ticket);
        return finish(Value());
    }
    return park(in, f);
}

bool shiftsUsr(const Value& first) { return first.isString() || first.isNumber() || first.isList(); }

// alert(usr, message, title, b1, b2, b3): six slots, the unused ones null.
Status opAlert(Interp& in, Frame& f, const Ins&) {
    Task* t = in.curTask;
    const Value* a = &f.stack[f.sp - 6];
    auto finish = [&](Value v) {
        t->ticket = 0;
        for (int k = 0; k < 6; ++k) f.pop();
        f.push(std::move(v));
        return Status::Ok;
    };
    if (t->ticket == 0) {
        AlertQuery q;
        bool shift = shiftsUsr(a[0]);
        q.client = shift ? f.usr : a[0];
        const Value* m = shift ? a : a + 1;  // message, title, b1, b2, b3
        q.message = textOf(in, m[0]);
        q.title = textOf(in, m[1]);
        for (int k = 0; k < 3; ++k) q.buttons[k] = textOf(in, m[2 + k]);
        if (q.buttons[0].empty() && q.buttons[1].empty() && q.buttons[2].empty()) q.buttons[0] = "OK";
        uint32_t tk = in.host && !clientOf(in, q.client).isNull() ? in.host->askAlert(q) : 0;
        // No player to ask: the first button.
        if (!tk) return finish(in.str(q.buttons[0]));
        t->ticket = tk;
        t->budget = kPromptTimeoutTicks;
    }
    QueryPoll q = in.host->pollQuery(t->ticket);
    if (q.state == QueryPoll::Answered) return finish(in.str(q.text));
    if (q.state == QueryPoll::Refused) return finish(in.str(""));
    if (t->budget-- <= 0) {
        in.host->dropQuery(t->ticket);
        return finish(in.str(""));
    }
    return park(in, f);
}

// input(usr, message, title, default) as <type> [in <list>]. The operands are the type mask and the filter
// kind; with an `in` clause the list sits below the four.
Status opInput(Interp& in, Frame& f, const Ins& i) {
    Task* t = in.curTask;
    uint32_t mask = i.a | (i.b << 16);
    uint8_t filterKind = static_cast<uint8_t>(i.c);
    uint32_t n = (filterKind & 0x40) ? 5 : 4;
    if (f.sp < n) return in.defect(f, "input wants %u args but the stack has %u", n, f.sp);
    const Value* a = &f.stack[f.sp - n];
    bool list = n == 5;
    const Value* args = list ? a + 1 : a;
    auto finish = [&](Value v) {
        t->ticket = 0;
        for (uint32_t k = 0; k < n; ++k) f.pop();
        f.push(std::move(v));
        return Status::Ok;
    };
    if (t->ticket == 0) {
        InputQuery q;
        bool shift = shiftsUsr(args[0]);
        q.client = shift ? f.usr : args[0];
        const Value* m = shift ? args : args + 1;  // message, title, default
        q.message = textOf(in, m[0]);
        q.title = textOf(in, m[1]);
        q.def = textOf(in, m[2]);
        q.typeMask = mask;
        q.filterKind = filterKind;
        bool player = !clientOf(in, q.client).isNull();
        // No player to ask: the default stands in for the answer, and with none there is nothing to give.
        if (!player && m[2].isNull()) return in.raise(f, "bad client");
        if (list) {
            q.hasChoices = true;
            if (a[0].isList()) {
                for (const Value& e : *a[0].list()) {
                    q.choiceValues.push_back(e);
                    q.choices.push_back(textOf(in, e));
                }
            }
        }
        uint32_t tk = in.host && player ? in.host->askInput(q) : 0;
        // A host that cannot ask answers with the default.
        if (!tk) {
            Value d = m[2];
            if ((mask & 0x0008) && d.isString()) {
                std::string s = trimmed(std::string(d.str()->view()));
                char* end = nullptr;
                double v = std::strtod(s.c_str(), &end);
                if (!s.empty() && end == s.c_str() + s.size()) d = in.num(v);
            }
            return finish(d);
        }
        t->ticket = tk;
        t->budget = kPromptTimeoutTicks;
    }
    QueryPoll q = in.host->pollQuery(t->ticket);
    if (q.state == QueryPoll::Answered) return finish(q.value);
    if (q.state == QueryPoll::Refused) return finish(Value());
    if (t->budget-- <= 0) {
        in.host->dropQuery(t->ticket);
        return finish(Value());
    }
    return park(in, f);
}

}  // namespace

void registerUiOps() {
    reg(0x07, opLink, "LINK");
    reg(0x27, opBrowseRsc, "BROWSE_RSC");
    reg(0xaa, opBrowse, "BROWSE1");
    reg(0xab, opBrowse, "BROWSE");
    reg(0x10b, opOutputControl, "OUTPUTCTL");
    reg(0x10c, opWinset, "WINSET");
    reg(0x10d, opWinget, "WINGET");
    reg(0x10e, opWinclone, "WINCLONE");
    reg(0x10f, opWinshow, "WINSHOW");
    reg(0x118, opWinexists, "WINEXISTS");
    reg(0x18, opAlert, "ALERT");
    reg(0xc1, opInput, "INPUT");
}

}  // namespace within::vm
