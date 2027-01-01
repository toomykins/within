#include "proto/registry.h"

namespace fugue::proto {

// Other variants and kinds (4 and 13 exist) are refused rather than guessed.
FlickState decodeFlickState(ByteSpan body) {
    Reader r(body);
    FlickState m;
    m.variant = r.u8();
    if (m.variant > 2) throw DecodeError("0x6c variant " + std::to_string(m.variant) + " not decoded");
    if (m.variant != 1) {
        m.iconState = r.cstr();
        if (m.iconState.size() > 4096) throw DecodeError("0x6c: icon_state too long");
    }
    if (m.variant != 0) m.iconResIndex = r.u32();
    m.loc.kind = r.u8();
    if (m.loc.kind > 2) throw DecodeError("0x6c AtomLoc kind " + std::to_string(m.loc.kind) + " not decoded");
    if (r.remaining() != (m.variant == 0 ? 8u : 4u) + (m.loc.kind == 1 ? 0u : 2u))
        throw DecodeError("0x6c invalid tail");
    m.loc.ref = r.u32();
    if (m.loc.ref & 0x80000000u) throw DecodeError("0x6c invalid ref");
    if (m.variant == 0) m.iconResIndex = r.u32();
    if (m.loc.kind != 1) m.loc.aux = r.u16();
    return m;
}

canon::Json toJson(const FlickState& m) {
    return canon::Object()
        .u("variant", m.variant)
        .str("iconState", m.iconState)
        .set("loc", canon::Object().u("kind", m.loc.kind).u("ref", m.loc.ref).u("aux", m.loc.aux).build())
        .u("iconResIndex", m.iconResIndex)
        .build();
}

FUGUE_REGISTER_DECODER(Dir::S2C, S2C::FlickState, "cpp:stock-dd-wire", jsonOf<decodeFlickState>);

}  // namespace fugue::proto
