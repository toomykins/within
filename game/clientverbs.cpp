// The verbs of a thing as its players hear of them. A client finds the thing that carries a verb by the verb section of
// that thing's appearance, and the client's own verbs by the appearance named "client". A thing whose `verbs` DM has
// never asked for has its type's set; any other has what its list holds. Sets are shared by what is in them.
#include <algorithm>

#include "game.h"
#include "dmb/procverb.h"

namespace within::game {

// A verb by its proc-path value; null when no client can be told of it.
const Game::VerbDef* Game::verbDef(uint32_t proc) {
    auto [it, fresh] = verbDefs_.try_emplace(proc);
    VerbDef& def = it->second;
    if (fresh) {
        const vm::Program& prog = interp_->prog;
        const vm::ProcInfo* p = prog.procAt(proc);
        if (!p) return nullptr;
        const vm::ProcInfo* body = p->renamed ? p->renamed : p;
        const int gid = body->d ? body->d->gid : 0x10000;
        std::optional<dmb::VerbInfo> vi = gid <= 0xffff ? dmb::procAsVerb(*dmb_, uint16_t(gid)) : std::nullopt;
        if (!vi || vi->path != body->path) return nullptr;
        if (p->renamed) {
            // A renamed verb is numbered after every proc of the world.
            const uint32_t id = uint32_t(dmb_->procCount()) + proc - uint32_t(prog.procs.size());
            if (id >= 0xffff) return nullptr;
            vi->wireId = uint16_t(id);
            vi->name = std::string(p->name->view());
            vi->desc = std::string(p->desc->view());
        }
        def.info = std::move(*vi);
        def.proc = proc;
        def.told = true;
        verbByWire_[def.info.wireId] = &def;
    }
    return def.told ? &def : nullptr;
}

const Game::VerbDef* Game::verbByWire(uint16_t id) const {
    auto it = verbByWire_.find(id);
    return it == verbByWire_.end() ? nullptr : it->second;
}

// Of verbs under one display name the first is the one a client hears of.
const Game::VerbSet& Game::verbSetOf(const std::vector<uint32_t>& procs) {
    const VerbSet*& known = verbSetBy_[procs];
    if (known) return *known;
    std::vector<uint16_t> ids;
    std::unordered_set<std::string_view> names;
    for (uint32_t proc : procs)
        if (const VerbDef* def = verbDef(proc); def && names.insert(def->info.name).second)
            ids.push_back(def->info.wireId);
    auto [it, fresh] = verbSets_.try_emplace(std::move(ids));
    if (fresh) it->second = std::make_unique<VerbSet>(VerbSet{it->first, verbSectionIds(it->first, true)});
    return *(known = it->second.get());
}

const Game::VerbSet& Game::verbsOfType(int type) {
    if (type < 0) return verbSetOf({});
    if (typeVerbSets_.empty()) typeVerbSets_.resize(interp_->prog.types.size());
    const VerbSet*& set = typeVerbSets_[size_t(type)];
    if (!set) set = &verbSetOf(interp_->prog.typeVerbs(type));
    return *set;
}

const Game::VerbSet& Game::verbsOf(const Value& obj) {
    const int type = interp_->typeOf(obj);
    noteRead(obj);
    const List* l = interp_->verbsListOf(obj);
    if (!l) return verbsOfType(type);
    noteRead(Value::of(const_cast<List*>(l)));
    std::vector<uint32_t> procs;
    procs.reserve(l->size());
    for (const Value& v : *l) procs.push_back(v.immediateId());
    return verbSetOf(procs);
}

// The definitions of the verbs `look`, the body of an appearance, names and this client has not been told of.
std::vector<Bytes> Game::freshVerbs(Session& s, const Bytes& look) {
    std::vector<Bytes> out;
    for (uint16_t id : verbIdsIn(look))
        if (s.verbsSent.insert(id).second)
            if (const VerbDef* def = verbByWire(id)) out.push_back(verbEntryFrame(def->info));
    return out;
}

Bytes Game::clientAppearance(const VerbSet& verbs, uint32_t appid) const {
    ApprArgs ca;
    ca.appid = appid;
    ca.marker = 0;
    ca.flags = kFlagsClient;
    ca.name = "client";
    ca.w = ca.h = 0x20;
    ca.iconRef = 0xffff;
    ca.dir = 2;
    ca.layer = 0.0f;
    ca.iconResId = 0xffff;
    ca.verbSection = verbs.section;
    if (const dmb::Appearance* ap = appearanceForType("/client")) ca.attrs.mouseProcBits = ap->mouseProcBits;
    return atomAppearance(ca);
}

// Binds the client to its verbs again when they are not those it was last told of.
void Game::clientVerbDrive(Session& s) {
    if (!s.client.isHeap()) return;
    const VerbSet& verbs = verbsOf(s.client);
    if (&verbs == s.clientVerbs) return;
    s.clientVerbs = &verbs;
    Bytes body = clientAppearance(verbs, 0);
    Bytes content(body.begin() + 4, body.end());
    uint32_t id = appr_.alloc(content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(id >> (8 * i));
    if (!appr_.wasSent(s.apprKey(), id)) {
        sendFrame(s, ft::Appearance, body);
        appr_.markSent(s.apprKey(), id);
    }
    Bytes bind(12, 0);
    for (int i = 0; i < 4; i++) bind[size_t(i)] = uint8_t(id >> (8 * i));
    sendFrame(s, ft::Bind38, bind);
}

}  // namespace within::game
