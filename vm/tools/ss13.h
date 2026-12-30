// Reports on a Space Station 13 world: how far its subsystems got, its round state and its lobby. They read the
// variables the codebases share by name and change nothing, except for -ready, which follows a lobby link.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

#include "interp.h"
#include "ops.h"
#include "program.h"
#include "text.h"

namespace within::ss13 {

// After a boot: the Master controller's `subsystems` list, each one's `initialized` and `times_fired`, how many can
// fire at all (flag bits per game shape, can_fire) and Master.iteration. Without a Master it falls back to every live
// subsystem datum; a world that has neither gets no report.
inline void probeSubsystems(vm::Interp& in) {
    IdTable& tab = in.heap.table(Tag::Datum);
    auto var = [&](Datum* d, const char* nm) -> Value {
        const DmString* n = in.heap.strings().find(nm);
        uint16_t sl = n ? d->type()->slotOf(n) : ObjType::kNoSlot;
        return sl == ObjType::kNoSlot ? Value() : d->get(sl);
    };
    auto descends = [&](Datum* d, const char* a, const char* b) {
        if (d->vmFlags >= static_cast<uint32_t>(in.prog.typeCount())) return false;
        for (int t = static_cast<int>(d->vmFlags); t >= 0; t = in.prog.types[size_t(t)]->parent) {
            const std::string& p = in.prog.types[size_t(t)]->path;
            if (p == a || (b && p == b)) return true;
        }
        return false;
    };
    std::vector<Datum*> ss;
    Datum* master = nullptr;
    for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
        auto* d = static_cast<Datum*>(tab.get(id));
        if (!d || d->deleted() || d->vmFlags >= static_cast<uint32_t>(in.prog.typeCount())) continue;
        if (!master && descends(d, "/datum/controller/master", nullptr)) master = d;
    }
    bool viaMaster = false;
    if (master) {
        Value l = var(master, "subsystems");
        if (l.isList() && l.list()->size() > 0) {
            viaMaster = true;
            for (const Value& e : *l.list())
                if (e.isHeap() && !e.isString() && !e.isList()) ss.push_back(e.datum());
        }
    }
    if (!viaMaster)
        for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
            auto* d = static_cast<Datum*>(tab.get(id));
            if (d && !d->deleted() && descends(d, "/datum/subsystem", "/datum/controller/subsystem")) ss.push_back(d);
        }
    if (!master && ss.empty()) return;
    auto initializeNeverRan = [&](Datum* d) {
        const DmString* nm = in.heap.strings().find("Initialize");
        if (!nm) return true;
        for (int t = static_cast<int>(d->vmFlags); t >= 0; t = in.prog.types[size_t(t)]->parent) {
            const auto& procs = in.prog.types[size_t(t)]->procs;
            auto it = procs.find(nm);
            if (it == procs.end()) continue;
            bool root = in.prog.types[size_t(t)]->parent < 0 || in.prog.types[size_t(t)]->path == "/datum/subsystem" ||
                        in.prog.types[size_t(t)]->path == "/datum/controller/subsystem";
            return !it->second->code || root;
        }
        return true;
    };
    int fired = 0, inited = 0, fireable = 0;
    std::vector<std::string> silent, uninit;
    for (Datum* d : ss) {
        bool vgShape = in.prog.types[d->vmFlags]->path.rfind("/datum/subsystem", 0) == 0;
        Value fl = var(d, "ss_flags");
        int noFire = 2;
        if (!fl.isNumber()) {
            fl = var(d, "flags");
            noFire = vgShape ? 4 : 2;
        }
        Value cf = var(d, "can_fire");
        bool noFireSet = fl.isNumber() && (static_cast<int>(fl.num()) & noFire) != 0;
        bool canFire = !(cf.isNumber() && cf.num() == 0);
        bool isFireable = !noFireSet && canFire;
        if (isFireable) ++fireable;
        Value tf = var(d, "times_fired");
        if (tf.isNumber() && tf.num() > 0)
            ++fired;
        else if (isFireable)
            silent.push_back(in.prog.types[d->vmFlags]->path);
        if (truthy(var(d, "initialized"))) {
            ++inited;
        } else {
            Value nfl = var(d, "ss_flags");
            int noInit = 1;
            if (!nfl.isNumber()) {
                nfl = var(d, "flags");
                noInit = vgShape ? 2 : 1;
            }
            if (!(nfl.isNumber() && (static_cast<int>(nfl.num()) & noInit)) && initializeNeverRan(d))
                uninit.push_back(in.prog.types[d->vmFlags]->path);
        }
    }
    Value it = master ? var(master, "iteration") : Value();
    std::fprintf(stderr,
                 "subsystems: %zu objects (%s), %d initialized, %d fireable, %d have fired, Master.iteration=%g\n",
                 ss.size(), viaMaster ? "Master.subsystems" : "live datums, no Master", inited, fireable, fired,
                 it.isNumber() ? double(it.num()) : -1.0);
    if (!uninit.empty() && uninit.size() <= 60) {
        std::fprintf(stderr, "  should initialize but did not:");
        for (const auto& n : uninit) std::fprintf(stderr, " %s", n.c_str());
        std::fprintf(stderr, "\n");
    }
    if (!silent.empty() && silent.size() <= 60) {
        std::fprintf(stderr, "  fireable but silent:");
        for (const auto& n : silent) std::fprintf(stderr, " %s", n.c_str());
        std::fprintf(stderr, "\n");
    }
}

// What a logged-in client ended up with, read the way the lobby reads it: the client's mob, whether its preferences
// finished loading (Declare Ready refuses until they have), and the mob's `ready` after the lobby link is followed.
inline void probeClients(vm::Interp& in, bool declareReady) {
    auto var = [&](const Value& v, const char* nm) -> Value {
        if (!v.isHeap() || v.isString() || v.isList()) return Value();
        Datum* d = v.datum();
        const DmString* n = in.heap.strings().find(nm);
        uint16_t sl = n ? d->type()->slotOf(n) : ObjType::kNoSlot;
        return sl == ObjType::kNoSlot ? Value() : d->get(sl);
    };
    auto show = [&](const Value& v) -> std::string {
        if (v.isNull()) return "null";
        if (v.isNumber()) return vm::formatNum(v.num());
        return in.toText(v);
    };
    in.stopRequested = nullptr;
    for (const Value& c : in.clients) {
        Value mob = var(c, "mob"), prefs = var(c, "prefs");
        std::fprintf(stderr, "client %s: mob=%s prefs=%s saveloaded=%s ready=%s\n", show(var(c, "key")).c_str(),
                     mob.isHeap() ? in.typePath(mob).c_str() : "none",
                     prefs.isHeap() ? in.typePath(prefs).c_str() : "none", show(var(prefs, "saveloaded")).c_str(),
                     show(var(mob, "ready")).c_str());
        if (!declareReady || !mob.isHeap()) continue;
        const DmString* tn = in.heap.strings().find("Topic");
        vm::ProcInfo* p = tn ? in.prog.findProc(static_cast<int>(mob.datum()->vmFlags), tn) : nullptr;
        if (!p) {
            std::fprintf(stderr, "client %s: its mob has no Topic\n", show(var(c, "key")).c_str());
            continue;
        }
        Value href = in.str("ready=1"), list = vm::makeList(in), k = in.str("ready");
        list.list()->append(k);
        list.list()->assocSet(k, in.str("1"));
        Value ret = in.callFromNative(p, mob, {href, list}, mob);
        std::fprintf(stderr, "client %s: after Topic(ready=1) -> %s: ready=%s (mob.client %s)\n",
                     show(var(c, "key")).c_str(), show(ret).c_str(), show(var(mob, "ready")).c_str(),
                     var(mob, "client").isHeap() ? "set" : "null");
    }
}

// The round state, read off the ticker datum. Empty in a world that has none.
inline std::string probeTicker(vm::Interp& in) {
    IdTable& tab = in.heap.table(Tag::Datum);
    for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
        auto* d = static_cast<Datum*>(tab.get(id));
        if (!d || d->deleted() || d->vmFlags >= static_cast<uint32_t>(in.prog.typeCount())) continue;
        const std::string& p = in.prog.types[d->vmFlags]->path;
        if (p != "/datum/controller/gameticker") continue;
        std::string out = " ticker";
        for (const char* nm : {"current_state", "going", "pregame_timeleft"}) {
            const DmString* n = in.heap.strings().find(nm);
            uint16_t sl = n ? d->type()->slotOf(n) : ObjType::kNoSlot;
            if (sl == ObjType::kNoSlot) continue;
            Value v = d->get(sl);
            char b[64];
            if (v.isNumber())
                std::snprintf(b, sizeof b, " %s=%g", nm, double(v.num()));
            else
                std::snprintf(b, sizeof b, " %s=?", nm);
            out += b;
        }
        return out;
    }
    return {};
}

}  // namespace within::ss13
