#pragma once

#include "dmb.h"

namespace within::dmb {
// What a client is told of any proc of the world as a verb, by its place in the global proc table: a `verbs` list may
// hold a plain proc or an override as well as a declared verb.
std::optional<VerbInfo> procAsVerb(const Dmb& d, uint16_t gid);
}  // namespace within::dmb
