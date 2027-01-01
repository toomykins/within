#include "proto/g2_mapview.h"

namespace fugue::proto {

VisTurfs decodeVisTurfs(ByteSpan body) {
    Reader r(body);
    VisTurfs m;
    unsigned n = r.u16();
    for (unsigned i = 0; i < n; i++) m.cells.push_back(r.u32());
    m.looks = g2::readRle(r, n);
    m.areas = g2::readRle(r, n);
    if (r.more())
        for (unsigned k = r.u16(), i = 0; i < k; i++) {
            AreaGrid::Bind b;
            b.index = r.u32();
            b.appid = r.u32();
            m.binds.push_back(b);
        }
    return m;
}

}  // namespace fugue::proto
