// Verbs and their arguments.
#include <algorithm>

#include "procverb.h"

#include "loader.h"

namespace within::dmb {

VerbInfo Dmb::makeVerb(int gid) const {
    VerbInfo vi;
    Reader r(raw_, procAt_[size_t(gid)], wide);
    const ProcRecord p = readProc(r, header.version);
    vi.wireId = uint16_t(gid);
    vi.gid = gid;
    if (p.path != kNone) vi.path = codeString(p.path);
    if (p.name != kNone) vi.name = codeString(p.name);
    if (p.desc != kNone) vi.desc = codeString(p.desc);
    if (p.category != kNone) vi.category = codeString(p.category);
    vi.head = p.head, vi.src = p.src;
    vi.flags.assign(raw_.begin() + p.flagsAt, raw_.begin() + p.flagsAt + p.flagsLen);
    const List args = list(p.args);
    for (int i = 0; i + 4 <= args.size; i += 4) {
        const uint32_t fill = args[i + 1];
        vi.args.push_back(ArgSpec{args[i], uint8_t(fill >> 8), uint8_t(fill)});
    }
    return vi;
}

const std::map<std::string, std::vector<VerbInfo>>& Dmb::verbsByOwnerType() const {
    if (verbsDone_) return verbsByOwner_;
    verbsDone_ = true;
    for (int gid = 0; gid < procCount(); gid++) {
        const std::string path = procByGlobalIndex(gid)->first;
        const size_t i = path.rfind("/verb/");
        if (i != std::string::npos) verbsByOwner_[path.substr(0, i)].push_back(makeVerb(gid));
    }
    for (auto& kv : verbsByOwner_)
        std::sort(kv.second.begin(), kv.second.end(),
                  [](const VerbInfo& a, const VerbInfo& b) { return a.wireId > b.wireId; });
    for (const auto& kv : verbsByOwner_)
        for (const VerbInfo& v : kv.second) verbByGid_[v.gid] = &v;
    return verbsByOwner_;
}

std::vector<VerbInfo> Dmb::typeVerbInfo(const std::string& path) const {
    if (!typeByPath(path)) return {};
    const auto& byOwner = verbsByOwnerType();  // one pass over the proc table, shared by every type
    auto it = byOwner.find(path);
    return it == byOwner.end() ? std::vector<VerbInfo>{} : it->second;
}

std::optional<VerbInfo> procAsVerb(const Dmb& d, uint16_t gid) {
    auto entry = d.procByGlobalIndex(gid);
    if (!entry) return std::nullopt;
    return d.makeVerb(gid);
}

const VerbInfo* Dmb::verbByWireId(uint16_t id) const {
    verbsByOwnerType();
    auto it = verbByGid_.find(int(id));
    return it == verbByGid_.end() ? nullptr : it->second;
}

}  // namespace within::dmb
