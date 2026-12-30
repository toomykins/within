// `callee` and `caller` (516), a proc's `args` list, and the pointers to what a running proc holds.
#include "ops.h"

namespace within::vm {

uint32_t Interp::frameSerial(Frame* f) {
    while (!f->serial) {  // 24 bits: a serial still in use is passed over
        frameSerials_ = frameSerials_ % 0xffffff + 1;
        if (namedFrames_.emplace(frameSerials_, f).second) f->serial = frameSerials_;
    }
    return f->serial;
}

Frame* Interp::frameBySerial(uint32_t serial) const {
    auto it = namedFrames_.find(serial);
    return it == namedFrames_.end() ? nullptr : it->second;
}

Value Interp::calleeOf(Frame* f) { return f ? Value::immediate(kCalleeTag, frameSerial(f)) : Value(); }

std::string Interp::calleeText(const Value& v) const {
    const Frame* fr = frameBySerial(v.immediateId());
    return fr ? "proc<" + fr->proc->path + "," + std::to_string(v.immediateId()) + ">" : std::string();
}

Status Interp::calleeField(Frame& f, const Value& recv, const DmString* name, Value& out) {
    Frame* fr = frameBySerial(recv.immediateId());
    if (!fr) return raise(f, "bad proc");
    const ProcInfo& p = *fr->proc;
    const std::string_view n = name->view();
    const DmString* file = nullptr;
    uint32_t line = 0;
    out = Value();
    if (n == "args") {
        out = argsListOf(*fr);
    } else if (n == "caller") {
        out = calleeOf(fr->caller ? fr->caller : fr->traceParent);
    } else if (n == "proc") {
        if (prog.procAt(p.gid)) out = Value::immediate(Tag(0x26), p.gid);
    } else if (n == "name") {
        if (p.name) out = Value::of(const_cast<DmString*>(p.name));
    } else if (n == "src") {
        out = fr->src;
    } else if (n == "usr") {
        out = fr->usr;
    } else if (n == "line") {
        sourceLine(fr, file, line);
        out = Value::number(static_cast<float>(line));
    } else if (n == "file") {
        if (sourceLine(fr, file, line)) out = Value::of(const_cast<DmString*>(file));
    } else if (n == "category" || n == "desc") {
        const std::string text = n == "desc" ? prog.descOf(p) : prog.categoryOf(p);
        if (!text.empty()) out = str(text);
    } else if (name == prog.nm.type) {
        out = typeValue(prog.calleeType);
    } else {
        return raise(f, "undefined variable proc/var/%s", std::string(n).c_str());
    }
    return Status::Ok;
}

// `args` stands for the proc's own arguments while it runs, and is empty after it.
Value Interp::argsListOf(Frame& f) {
    if (f.argsList.isNull()) {
        const uint32_t nloc = f.proc->nlocals;
        f.argsList = heap.newList(f.nslots - nloc);
        for (uint32_t i = nloc; i < f.nslots; ++i) f.argsList.list()->append(f.slots()[i]);
        f.argsList.list()->setRole(List::kArgs);
    }
    return f.argsList;
}

void Interp::argStored(Frame& f, uint32_t at) {
    if (f.argsList.isList() && at < f.argsList.list()->size())
        f.argsList.list()->set(at, f.slots()[f.proc->nlocals + at]);
}

// Carries a store into an args list to the argument itself.
void Interp::argsStored(const List* l, uint32_t at) {
    auto put = [&](Frame* fr) {
        for (; fr; fr = fr->caller ? fr->caller : fr->traceParent)
            if (fr->argsList.isList() && fr->argsList.list() == l) {
                fr->slots()[fr->proc->nlocals + at] = l->at(at);
                return true;
            }
        return false;
    };
    if (curTask && put(curTask->top)) return;
    for (const auto& t : tasks_)
        if (!t->finished && put(t->top)) return;
}

void Interp::frameGone(Frame* f) {
    if (f->serial) namedFrames_.erase(f->serial);
    if (f->argsList.isList()) f->argsList.list()->resize(0);
}

}  // namespace within::vm
