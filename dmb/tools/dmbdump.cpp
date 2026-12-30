// Canonical text dump of every loader table and each proc's decoded instruction stream.
//   dmbdump [-noinstr] world.dmb      dmbdump -rsc file.rsc
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "dump.h"

using namespace within::dmb;

int main(int argc, char** argv) {
    bool noInstr = false, rsc = false, loadOnly = false;
    const char* path = nullptr;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "-noinstr"))
            noInstr = true;
        else if (!std::strcmp(argv[i], "-rsc"))
            rsc = true;
        else if (!std::strcmp(argv[i], "-load-only"))
            loadOnly = true;
        else
            path = argv[i];
    }
    if (!path) {
        std::fprintf(stderr, "usage: dmbdump [-noinstr|-rsc] file\n");
        return 2;
    }
    std::string out;
    if (rsc) {
        FILE* f = std::fopen(path, "rb");
        if (!f) {
            std::fprintf(stderr, "read %s failed\n", path);
            return 1;
        }
        std::vector<uint8_t> buf;
        uint8_t tmp[65536];
        size_t n;
        while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + n);
        std::fclose(f);
        out = dumpRsc({buf.data(), buf.size()});
    } else {
        std::string err;
        auto d = Dmb::load(path, &err);
        if (!d) {
            std::printf("DMB error\n");
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        if (loadOnly) {
            std::printf("loaded types=%zu procs=%zu strings=%zu\n", d->types.size(), d->procs.size(),
                        d->codeStringsSize());
            return 0;
        }
        out = dumpDmb(*d, !noInstr);
    }
    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}
