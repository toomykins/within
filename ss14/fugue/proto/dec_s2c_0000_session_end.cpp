// S2C::SessionEnd: session / version control ("session end").
//   body = [reason u16 LE] ++ optional [requiredVersion u32 LE] (read when the body is at least 6 bytes)
//   reason: 4/5 "Version %u is required" (requiredVersion follows), 6 reset, 9 virtual disconnect,
//   0x0b lock, >= 0x0c "Server closing connection".
#include "proto/registry.h"

namespace fugue::proto {

SessionEnd decodeSessionEnd(ByteSpan body) {
    if (body.size() < 2) throw DecodeError("short session");
    Reader r(body);
    SessionEnd m;
    m.reason = r.u16();
    if (body.size() >= 6) m.requiredVersion = r.u32();
    return m;
}

canon::Json toJson(const SessionEnd& m) {
    return canon::Object().u("reason", m.reason).u("requiredVersion", m.requiredVersion).build();
}

FUGUE_REGISTER_DECODER(Dir::S2C, S2C::SessionEnd, "cpp:stock-dd-wire", jsonOf<decodeSessionEnd>);

}  // namespace fugue::proto
