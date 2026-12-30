// /database on SQLite.
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/tests/test.h"
#include "interp.h"
#include "program.h"
#include "sqlitedb.h"

using namespace within;
namespace fs = std::filesystem;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool kept(const std::string& l) { return l.rfind("R:", 0) == 0 || l.rfind("[Migrations]", 0) == 0; }

struct Out {
    std::string lines;
    uint64_t defects = 0;
    size_t liveDatums = 0, heldDatums = 0, liveLists = 0;
};

// Boots data/NAME.dmb in the current directory; `engine` null boots with no SQL engine plugged in.
Out boot(const std::string& name, bool withEngine) {
    Out r;
    std::string err;
    auto d = dmb::Dmb::load(std::string(WITHIN_SQLITEDB_DATA) + "/" + name + ".dmb", &err);
    if (!d) {
        std::printf("  cannot load %s: %s\n", name.c_str(), err.c_str());
        ++wt::failures();
        return r;
    }
    Heap heap;
    {
        vm::Program prog(heap, *d);
        auto engine = sqlitedb::makeEngine();
        {
            vm::Interp in(prog);
            in.security = vm::SecurityLevel::Trusted;
            if (withEngine) in.sql = engine.get();
            std::string cur;
            in.logSink = [&](std::string_view s) {
                std::string l(s);
                if (kept(l)) r.lines += l + "\n";
            };
            in.boot(100000);
            r.defects = in.stats.defects;
        }
        r.liveDatums = heap.liveDatums();
        r.heldDatums = heap.heldDatums();
        r.liveLists = heap.liveLists();
    }
    return r;
}

// A scratch directory that is the working directory for the length of one test.
struct Scratch {
    fs::path home = fs::current_path(), dir;
    explicit Scratch(const char* tag) {
        dir = fs::temp_directory_path() / (std::string("within_sqlitedb_") + tag + "_" + std::to_string(getpid()));
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        fs::current_path(dir);
    }
    ~Scratch() {
        std::error_code ec;
        fs::current_path(home);
        fs::remove_all(dir, ec);
    }
};

void diffAgainstStock(const std::string& name, const Out& got) {
    std::string want = slurp(std::string(WITHIN_SQLITEDB_DATA) + "/" + name + ".expected");
    std::istringstream a(want), b(got.lines);
    std::string x, y;
    for (int line = 1;; ++line) {
        bool ha = static_cast<bool>(std::getline(a, x)), hb = static_cast<bool>(std::getline(b, y));
        if (!ha && !hb) break;
        if (ha != hb || x != y) {
            std::printf("  %s differs from stock at line %d\n    stock : %s\n    within: %s\n", name.c_str(), line,
                        ha ? x.c_str() : "<end>", hb ? y.c_str() : "<end>");
            ++wt::failures();
            return;
        }
    }
    CHECK_EQ(got.defects, uint64_t(0));
    if (got.liveLists || got.liveDatums || got.heldDatums)
        std::printf("  %s leaked: lists=%zu datums live=%zu held=%zu\n", name.c_str(), got.liveLists, got.liveDatums,
                    got.heldDatums);
    CHECK_EQ(got.liveLists, size_t(0));
    CHECK_EQ(got.liveDatums, size_t(0));
    CHECK_EQ(got.heldDatums, size_t(0));
}

}  // namespace

TEST(probe_and_reader_match_stock) {
    Scratch s("probe");
    diffAgainstStock("database_probe", boot("database_probe", true));
    diffAgainstStock("database_reader", boot("database_reader", true));
}

TEST(release_and_close_match_stock) {
    {
        Scratch s("release");
        diffAgainstStock("database_release", boot("database_release", true));
    }
    {
        Scratch s("close");
        diffAgainstStock("database_close", boot("database_close", true));
    }
}

// An Execute() that names no database goes to the last one named.
TEST(execute_without_a_database_matches_stock) {
    Scratch s("reuse");
    diffAgainstStock("database_reuse", boot("database_reuse", true));
}

TEST(files_in_a_blob_match_stock) {
    Scratch s("blob");
    diffAgainstStock("database_blob", boot("database_blob", true));
}

TEST(a_new_file_gets_the_header_stock_writes) {
    Scratch s("header");
    boot("database_probe", true);
    std::string b = slurp("t.db");
    CHECK(b.size() >= 100);
    CHECK(b.compare(0, 16, std::string("SQLite format 3\0", 16)) == 0);
    CHECK_EQ(int(static_cast<unsigned char>(b[16])), 4);  // page size 1024 = 0x0400
    CHECK_EQ(int(static_cast<unsigned char>(b[17])), 0);
    CHECK_EQ(int(static_cast<unsigned char>(b[18])), 2);  // WAL
    CHECK_EQ(int(static_cast<unsigned char>(b[19])), 2);
}

// Nothing is written and nothing runs when the host plugs in no engine: every Execute fails, naming the gap.
TEST(without_an_engine_execute_fails_loudly) {
    Scratch s("noengine");
    Out r = boot("database_reader", false);
    CHECK(r.lines.find("R:read_exec=n:0") != std::string::npos);
    CHECK(r.lines.find("no SQL engine") != std::string::npos);
    CHECK(!fs::exists("t.db"));
}

// The engine alone: error codes and the 3.7.12 wording of each message.
TEST(legacy_messages) {
    Scratch s("legacy");
    auto engine = sqlitedb::makeEngine();
    int rc = 0;
    std::string msg;
    auto conn = engine->open("x.db", rc, msg);
    CHECK(conn != nullptr);
    if (!conn) return;
    auto run = [&](const std::string& sql, std::string& m) {
        std::unique_ptr<vm::SqlStmt> st;
        int c = conn->prepare(sql, st, m);
        if (!st) return c;
        return st->step(m);
    };
    std::string m;
    run("CREATE TABLE t(i INTEGER PRIMARY KEY, tp TEXT, u1, u2, nn NOT NULL DEFAULT 0, ck CHECK(ck > 0), UNIQUE(u1, "
        "u2))",
        m);
    run("CREATE TABLE p(k TEXT PRIMARY KEY)", m);
    run("INSERT INTO t(i, u1, u2) VALUES (1, 1, 1)", m);
    run("INSERT INTO p VALUES ('a')", m);
    struct Case {
        const char* sql;
        int code;
        const char* msg;
    } cases[] = {
        {"INSERT INTO t(i) VALUES (1)", 19, "PRIMARY KEY must be unique"},
        {"INSERT INTO t(rowid) VALUES (1)", 19, "PRIMARY KEY must be unique"},
        {"INSERT INTO p VALUES ('a')", 19, "column k is not unique"},
        {"INSERT INTO t(u1, u2) VALUES (1, 1)", 19, "columns u1, u2 are not unique"},
        {"INSERT INTO t(nn) VALUES (NULL)", 19, "t.nn may not be NULL"},
        {"INSERT INTO t(ck) VALUES (-1)", 19, "constraint failed"},
        {"SELEKT", 1, "near \"SELEKT\": syntax error"},
        {"SELECT abs(-9223372036854775808)", 1, "integer overflow"},
        {"SELECT 1", vm::sqlcode::kRow, ""},
    };
    for (const Case& c : cases) {
        std::string got;
        int code = run(c.sql, got);
        if (code != c.code || got != c.msg) {
            std::printf("  %s: got %d \"%s\", want %d \"%s\"\n", c.sql, code, got.c_str(), c.code, c.msg);
            ++wt::failures();
        }
    }
}

// A blob is no value a query hands back, and an INTEGER keeps its integer text.
TEST(column_types) {
    Scratch s("types");
    auto engine = sqlitedb::makeEngine();
    int rc = 0;
    std::string msg;
    auto conn = engine->open("x.db", rc, msg);
    CHECK(conn != nullptr);
    if (!conn) return;
    std::unique_ptr<vm::SqlStmt> st;
    conn->prepare("SELECT 7, 7.25, 'txt', x'41420043', NULL", st, msg);
    CHECK(st != nullptr);
    if (!st) return;
    CHECK_EQ(st->step(msg), vm::sqlcode::kRow);
    CHECK_EQ(st->columnCount(), 5);
    CHECK_EQ(st->column(0).type, vm::sqlcode::kInteger);
    CHECK_EQ(st->column(1).type, vm::sqlcode::kFloat);
    CHECK_EQ(st->column(2).text, std::string("txt"));
    CHECK_EQ(st->column(3).type, vm::sqlcode::kBlob);
    CHECK_EQ(st->column(4).type, vm::sqlcode::kNull);
}

TEST_MAIN
