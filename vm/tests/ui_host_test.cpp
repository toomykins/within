// The client-UI builtins through vm::Host: a recording host plays the client. Every call reaches the host in the
// order the proc made it; winget, alert and input park the proc and resume it when the host answers, other
// procs running in between; a question nobody answers gives up when its budget is spent.
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/tests/test.h"
#include "host.h"
#include "interp.h"
#include "program.h"

using namespace within;

namespace {

struct RecordingHost : vm::Host {
    vm::Interp* interp = nullptr;
    std::vector<std::string> events;
    uint32_t next = 1;
    struct Q {
        int polls = 0;
        int answerAfter = 0;  // polls before the answer shows
        vm::QueryPoll answer;
    };
    std::map<uint32_t, Q> open;
    int defaultDelay = 2;
    std::function<vm::QueryPoll(const std::string&)> answerFor;  // by the event text of the question
    bool noPlayer = false;

    void output(const Value& r, const std::string& t) override {
        if (r.tag() == Tag::World && r.immediateId() == 1) return;  // world.log
        events.push_back("text " + t);
    }
    void link(const Value&, const std::string& u) override { events.push_back("link " + u); }
    void browse(const Value&, const Value& body, const std::string& p) override {
        events.push_back(std::string(body.isNull() ? "browse-close " : "browse ") + p);
    }
    void browseRsc(const Value&, const Value& f, const std::string& n) override {
        events.push_back("browse_rsc " + interp->toText(f) + " as " + n);
    }
    void outputControl(const Value&, const std::string& v, const std::string& c) override {
        events.push_back("output " + v + " -> " + c);
    }
    void winset(const Value&, const std::string& c, const std::string& p) override {
        events.push_back("winset " + c + " " + p);
    }
    void winclone(const Value&, const std::string& t, const std::string& c) override {
        events.push_back("winclone " + t + " " + c);
    }
    void winshow(const Value&, const std::string& w, bool s) override {
        events.push_back("winshow " + w + (s ? " 1" : " 0"));
    }
    std::string winexists(const Value&, const std::string& id) override { return id == "p" ? "MAIN" : ""; }

    uint32_t ask(const std::string& what) {
        if (noPlayer) return 0;
        events.push_back("ask " + what);
        uint32_t t = next++;
        Q q;
        q.answerAfter = defaultDelay;
        if (answerFor) q.answer = answerFor(what);
        open[t] = q;
        return t;
    }
    uint32_t askWinget(const Value&, const std::string& c, const std::string& p) override {
        return ask("winget " + c + " " + p);
    }
    uint32_t askAlert(const vm::AlertQuery& q) override {
        return ask("alert " + q.message + "|" + q.title + "|" + q.buttons[0] + "|" + q.buttons[1] + "|" + q.buttons[2]);
    }
    uint32_t askInput(const vm::InputQuery& q) override {
        return ask("input " + q.message + "|" + q.title + "|" + q.def + (q.hasChoices ? "|list" : ""));
    }
    vm::QueryPoll pollQuery(uint32_t t) override {
        auto it = open.find(t);
        if (it == open.end()) return {vm::QueryPoll::Refused, {}, {}};
        Q& q = it->second;
        if (q.polls++ < q.answerAfter) return {};
        vm::QueryPoll a = q.answer;
        open.erase(it);
        return a;
    }
};

struct World {
    Heap heap;
    std::unique_ptr<dmb::Dmb> d;
    std::unique_ptr<vm::Program> prog;
    std::unique_ptr<vm::Interp> in;
    RecordingHost host;
    std::vector<std::string> log;
    Value client, mob;

    explicit World(const char* name) {
        std::string err;
        d = dmb::Dmb::load(std::string(WITHIN_VM_DATA) + "/" + name + ".dmb", &err);
        if (!d) {
            std::printf("  cannot load %s: %s\n", name, err.c_str());
            ++wt::failures();
            return;
        }
        prog = std::make_unique<vm::Program>(heap, *d);
        in = std::make_unique<vm::Interp>(*prog);
        in->logSink = [this](std::string_view s) { log.emplace_back(s); };
        in->host = &host;
        host.interp = in.get();
        in->boot(10);
        client = in->connectClient("Guest");
        mob = in->heap.strings().find("mob") ? Value() : Value();
        // the client's mob
        Datum* c = client.datum();
        uint16_t s = c->type()->slotOf(in->heap.strings().find("mob"));
        if (s != ObjType::kNoSlot) mob = c->get(s);
    }
    ~World() {
        host.open.clear();
        client = Value();
        mob = Value();
    }
    // Calls a proc of the mob the way a verb would.
    void call(const char* proc) {
        const DmString* n = in->heap.strings().find(proc);
        vm::ProcInfo* p = n ? prog->findProc(in->typeOf(mob), n) : nullptr;
        CHECK(p != nullptr);
        if (p) in->callFromNative(p, mob, {}, mob);
    }
    void ticks(int n) {
        for (int i = 0; i < n; i++) in->stepTick();
    }
    bool saw(const std::string& line) const {
        for (const auto& l : log)
            if (l == line) return true;
        return false;
    }
    bool did(const std::string& e) const {
        for (const auto& l : host.events)
            if (l == e) return true;
        return false;
    }
};

void matchesLog(const char* name, int ticks = 0) {
    World w(name);
    if (!w.in) return;
    w.ticks(ticks);
    std::ifstream f(std::string(WITHIN_VM_DATA) + "/" + name + ".expected");
    std::vector<std::string> exp, got;
    for (std::string l; std::getline(f, l);) exp.push_back(l);
    for (const std::string& entry : w.log) {  // one entry may be several lines
        size_t at = 0;
        for (size_t nl; (nl = entry.find('\n', at)) != std::string::npos; at = nl + 1)
            got.push_back(entry.substr(at, nl - at));
        got.push_back(entry.substr(at));
    }
    CHECK_EQ(got.size(), exp.size());
    for (size_t i = 0; i < got.size() && i < exp.size(); i++)
        if (got[i] != exp[i]) {
            std::printf("  %s line %zu: got '%s' want '%s'\n", name, i, got[i].c_str(), exp[i].c_str());
            ++wt::failures();
            break;
        }
}

}  // namespace

TEST(every_call_reaches_the_host_in_order) {
    World w("ui_host");
    if (!w.in) return;
    w.call("tell");
    std::vector<std::string> got;
    for (auto& e : w.host.events) got.push_back(e);
    std::vector<std::string> exp = {
        "text hi",       "browse window=w", "browse-close window=w", "browse_rsc f.txt as f", "output v -> c.d",
        "link http://x", "winset c a=b",    "winclone window p",     "winshow p 0",           "winshow p 1",
    };
    CHECK_EQ(got.size(), exp.size());
    for (size_t i = 0; i < got.size() && i < exp.size(); i++) CHECK_EQ(got[i], exp[i]);
    CHECK(w.saw("exists MAIN"));
}

TEST(winget_parks_the_proc_until_the_client_answers) {
    World w("ui_host");
    if (!w.in) return;
    w.host.answerFor = [](const std::string&) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Answered;
        q.text = "size=1x1";
        return q;
    };
    w.call("twice");
    CHECK(w.did("ask winget map size"));
    CHECK(!w.saw("twice size=1x1"));  // not yet: the proc sleeps
    w.ticks(10);
    CHECK(w.saw("twice size=1x1"));
}

TEST(a_proc_parked_on_a_question_does_not_stop_the_others) {
    World w("ui_host");
    if (!w.in) return;
    w.host.defaultDelay = 5;
    w.host.answerFor = [](const std::string&) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Answered;
        q.text = "ok";
        return q;
    };
    w.call("twice");
    w.call("tell");  // runs to the end while the first waits
    CHECK(w.saw("exists MAIN"));
    CHECK(!w.saw("twice ok"));
    w.ticks(12);
    CHECK(w.saw("twice ok"));
}

TEST(alert_and_input_resume_with_what_the_client_sent) {
    World w("ui_host");
    if (!w.in) return;
    w.host.answerFor = [&](const std::string& what) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Answered;
        if (what.rfind("winget", 0) == 0)
            q.text = "size=9x9;pos=0%2c0";
        else if (what.rfind("alert", 0) == 0)
            q.text = "No";
        else if (what.find("N?") != std::string::npos)
            q.value = Value::number(7);
        else
            q.value = w.in->str("y");
        return q;
    };
    w.call("ask");
    for (int i = 0; i < 40; i++) w.ticks(1);
    CHECK(w.saw("before"));
    CHECK(w.saw("winget size=9x9;pos=0%2c0"));
    CHECK(w.saw("alert No"));
    CHECK(w.saw("num 7"));
    CHECK(w.saw("pick y"));
    CHECK(w.saw("done"));
    CHECK(w.did("ask alert Sure?|T|Yes|No|"));
    CHECK(w.did("ask input N?|T|3"));
    CHECK(w.did("ask input Pick|||list"));
}

TEST(a_question_waits_however_late_the_answer_comes) {
    World w("ui_host");
    if (!w.in) return;
    w.host.defaultDelay = 2000;
    w.host.answerFor = [](const std::string&) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Answered;
        q.text = "late";
        return q;
    };
    w.call("twice");
    w.ticks(1500);
    CHECK(!w.saw("twice late"));
    w.ticks(600);
    CHECK(w.saw("twice late"));
}

TEST(a_refused_input_is_null_and_a_refused_alert_is_empty) {
    World w("ui_host");
    if (!w.in) return;
    w.host.answerFor = [](const std::string&) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Refused;
        return q;
    };
    w.call("ask");
    w.ticks(40);
    CHECK(w.saw("winget "));  // winget: an answer with nothing is the empty string
    CHECK(w.saw("alert "));   // alert: the empty string
    CHECK(w.saw("num "));     // input: null, which reads as nothing
    CHECK(w.saw("done"));
}

TEST(a_first_argument_that_is_text_moves_the_arguments_up_and_asks_usr) {
    World w("ui_host");
    if (!w.in) return;
    w.host.answerFor = [&](const std::string&) {
        vm::QueryPoll q;
        q.state = vm::QueryPoll::Answered;
        q.text = "A";
        q.value = w.in->str("typed");
        return q;
    };
    w.call("shifted");
    w.ticks(20);
    CHECK(w.did("ask alert shifted|T|A||"));
    CHECK(w.did("ask input shifted|T|dd"));
    CHECK(w.saw("shifted A typed"));
}

TEST(with_no_player_alert_gives_the_first_button_and_input_its_default) {
    World w("ui_host");
    if (!w.in) return;
    w.host.noPlayer = true;
    w.call("nobody");
    CHECK(w.saw("nobody First dd"));
}

// A player who reconnects comes back to the body they left: one MOBNEW, a Logout that still sees the key, the second
// Login on the same mob.
TEST(a_reconnecting_player_gets_the_body_they_left) {
    World w("reconnect");
    if (!w.in) return;
    Value first = w.mob;
    CHECK(first.isHeap());
    w.in->disconnectClient(w.client);
    CHECK(w.in->clients.empty());
    Value again = w.in->connectClient("Guest");
    Datum* c = again.datum();
    Value back = c->get(c->type()->slotOf(w.in->heap.strings().find("mob")));
    CHECK(back.bits() == first.bits());
    std::vector<std::string> got;
    for (const auto& l : w.log)
        if (l.rfind("MOBNEW", 0) == 0 || l.rfind("LOGIN", 0) == 0 || l.rfind("LOGOUT", 0) == 0) got.push_back(l);
    std::vector<std::string> exp = {"MOBNEW [0x3000000]", "LOGIN [0x3000000] key=Guest",
                                    "LOGOUT [0x3000000] key=Guest client=0", "LOGIN [0x3000000] key=Guest"};
    CHECK_EQ(got.size(), exp.size());
    for (size_t i = 0; i < got.size() && i < exp.size(); i++) CHECK_EQ(got[i], exp[i]);
}

// The default mob/Login() places a mob that has no loc: New and the Login entry see loc null, `..()` walks the turfs
// asking Enter, the area's Enter and the Entered family. 1 is the plain world, 2 a Login that skips `..()`, 5 a map of
// dense turfs, 9 a mob that moves itself in New, 10 Enter refusing the first two turfs.
TEST(default_login_places_the_mob_the_way_stock_does) {
    for (const char* name : {"loginplace_1", "loginplace_2", "loginplace_5", "loginplace_9", "loginplace_10"})
        matchesLog(name);
}

// A client among the receivers of one access site and one call site (varsites_client.dm).
TEST(sites_that_meet_a_client_match_stock) { matchesLog("varsites_client"); }

// client.screen and client.images take each thing of an assigned list once, and only what is theirs.
TEST(client_lists_take_what_stock_takes) { matchesLog("client_lists", 3); }

// A player who comes back to the body they left is not placed again.
TEST(default_login_leaves_a_reconnecting_body_where_it_is) {
    World w("loginplace_1");
    if (!w.in) return;
    size_t before = w.log.size();
    w.in->disconnectClient(w.client);
    Value again = w.in->connectClient("Guest");
    (void)again;
    bool moved = false;
    for (size_t i = before; i < w.log.size(); i++)
        if (w.log[i].rfind("Enter ", 0) == 0 || w.log[i].rfind("Entered ", 0) == 0) moved = true;
    CHECK(!moved);
}

TEST(client_bounds_and_defaults_match_stock) {
    World w("client_bounds");
    if (!w.in) return;
    std::ifstream f(std::string(WITHIN_VM_DATA) + "/client_bounds.expected");
    std::vector<std::string> exp, got;
    for (std::string l; std::getline(f, l);) exp.push_back(l);
    for (const auto& l : w.log)
        if (l.rfind("CB ", 0) == 0) got.push_back(l);
    CHECK_EQ(got.size(), exp.size());
    for (size_t i = 0; i < got.size() && i < exp.size(); i++) CHECK_EQ(got[i], exp[i]);
    CHECK_EQ(w.in->stats.defects, uint64_t(0));
}

TEST_MAIN
