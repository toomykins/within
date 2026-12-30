// vm::SqlEngine over libsqlite3. Messages are reworded the way SQLite 3.7.12 words them.
#include "sqlitedb.h"

#include <sqlite3.h>

#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace within::sqlitedb {
namespace {

using namespace vm;

const char* const kLegacyErrStr[] = {
    "not an error",
    "SQL logic error or missing database",
    "internal logic error",
    "access permission denied",
    "callback requested query abort",
    "database is locked",
    "database table is locked",
    "out of memory",
    "attempt to write a readonly database",
    "interrupted",
    "disk I/O error",
    "database disk image is malformed",
    "unknown operation",
    "database or disk is full",
    "unable to open database file",
    "locking protocol",
    "table contains no data",
    "database schema has changed",
    "string or blob too big",
    "constraint failed",
    "datatype mismatch",
    "library routine called out of sequence",
    "large file support is disabled",
    "authorization denied",
    "auxiliary database format error",
    "bind or column index out of range",
    "file is encrypted or is not a database",
};
constexpr int kLegacyCount = static_cast<int>(std::size(kLegacyErrStr));

bool startsWith(const std::string& s, const char* p, std::string* rest = nullptr) {
    size_t n = std::strlen(p);
    if (s.compare(0, n, p) != 0) return false;
    if (rest) *rest = s.substr(n);
    return true;
}

std::vector<std::string> splitComma(const std::string& s) {
    std::vector<std::string> out;
    size_t at = 0;
    while (true) {
        size_t c = s.find(", ", at);
        if (c == std::string::npos) {
            out.push_back(s.substr(at));
            return out;
        }
        out.push_back(s.substr(at, c - at));
        at = c + 2;
    }
}

std::string afterLastDot(const std::string& s) {
    size_t d = s.rfind('.');
    return d == std::string::npos ? s : s.substr(d + 1);
}

// A current SQLite error message reworded as 3.7.12 words it. pk is set when a primary-key conflict was on the
// table's rowid.
std::string legacyMessage(int rc, const std::string& msg, bool pk) {
    if (rc < 0 || rc >= kLegacyCount) {
        if (rc == SQLITE_ROW || rc == SQLITE_DONE) return "unknown error";
        return msg;
    }
    if (msg == sqlite3_errstr(rc)) return kLegacyErrStr[rc];
    if (pk) return "PRIMARY KEY must be unique";
    std::string rest;
    if (startsWith(msg, "UNIQUE constraint failed: ", &rest)) {
        std::vector<std::string> names = splitComma(rest);
        for (std::string& n : names) n = afterLastDot(n);
        if (names.size() == 1) return "column " + names[0] + " is not unique";
        std::string j;
        for (size_t i = 0; i < names.size(); ++i) j += (i ? ", " : "") + names[i];
        return "columns " + j + " are not unique";
    }
    if (startsWith(msg, "NOT NULL constraint failed: ", &rest)) return rest + " may not be NULL";
    if (startsWith(msg, "CHECK constraint failed")) return "constraint failed";
    if (msg == "FOREIGN KEY constraint failed") return "foreign key constraint failed";
    return msg;
}

std::string quote(const std::string& s) {
    std::string o = "'";
    for (char c : s) {
        if (c == '\'') o += '\'';
        o += c;
    }
    return o + "'";
}

std::string text(const unsigned char* p, int n) {
    return p && n > 0 ? std::string(reinterpret_cast<const char*>(p), static_cast<size_t>(n)) : std::string();
}

class Conn;

class Stmt final : public SqlStmt {
public:
    Stmt(Conn& c, sqlite3_stmt* p) : c_(c), p_(p) {}
    ~Stmt() override { sqlite3_finalize(p_); }
    int step(std::string& msg) override;
    int columnCount() override { return sqlite3_column_count(p_); }
    std::string columnName(int i) override {
        const char* n = sqlite3_column_name(p_, i);
        return n ? n : "";
    }
    SqlValue column(int i) override {
        SqlValue v;
        v.type = sqlite3_column_type(p_, i);
        switch (v.type) {
            case SQLITE_INTEGER: v.num = static_cast<double>(sqlite3_column_int64(p_, i)); break;
            case SQLITE_FLOAT: v.num = sqlite3_column_double(p_, i); break;
            case SQLITE_TEXT: v.text = text(sqlite3_column_text(p_, i), sqlite3_column_bytes(p_, i)); break;
            case SQLITE_BLOB: {
                const auto* p = static_cast<const unsigned char*>(sqlite3_column_blob(p_, i));
                v.text = text(p, sqlite3_column_bytes(p_, i));
                break;
            }
            default: break;
        }
        return v;
    }

private:
    Conn& c_;
    sqlite3_stmt* p_;
};

class Conn final : public SqlConn {
public:
    explicit Conn(sqlite3* db) : db_(db) {}
    ~Conn() override { sqlite3_close_v2(db_); }

    sqlite3* db() const { return db_; }

    // The code and 3.7.12 wording of the connection's current error.
    std::string fail(int rc) {
        std::string msg = sqlite3_errmsg(db_);
        bool pk = false;
        int ext = sqlite3_extended_errcode(db_);
        if (ext == SQLITE_CONSTRAINT_PRIMARYKEY || ext == SQLITE_CONSTRAINT_ROWID) pk = rowidAlias(msg);
        return legacyMessage(rc, msg, pk);
    }

    int prepare(const std::string& sql, std::unique_ptr<SqlStmt>& stmt, std::string& msg) override {
        stmt.reset();
        sqlite3_stmt* p = nullptr;
        int rc = sqlite3_prepare_v2(db_, sql.c_str(), static_cast<int>(sql.size()), &p, nullptr);
        if (rc != SQLITE_OK) {
            msg = fail(rc);
            return rc;
        }
        if (p) stmt = std::make_unique<Stmt>(*this, p);
        return 0;
    }
    int changes() override { return sqlite3_changes(db_); }
    std::string errMsg() override { return legacyMessage(sqlite3_errcode(db_), sqlite3_errmsg(db_), false); }

    void exec(const char* sql) { sqlite3_exec(db_, sql, nullptr, nullptr, nullptr); }

    int pageCount() {
        sqlite3_stmt* p = nullptr;
        if (sqlite3_prepare_v2(db_, "PRAGMA page_count", -1, &p, nullptr) != SQLITE_OK) return -1;
        int n = sqlite3_step(p) == SQLITE_ROW ? sqlite3_column_int(p, 0) : -1;
        sqlite3_finalize(p);
        return n;
    }

private:
    // Whether a primary-key conflict message names the rowid: an explicit rowid or the table's INTEGER PRIMARY KEY.
    bool rowidAlias(const std::string& msg) {
        std::string ref;
        if (!startsWith(msg, "UNIQUE constraint failed: ", &ref)) return false;
        size_t dot = ref.rfind('.');
        if (dot == std::string::npos || ref.find(", ") != std::string::npos) return false;
        std::string tbl = ref.substr(0, dot), col = ref.substr(dot + 1);
        if (col == "rowid") return true;
        std::string sql = "SELECT count(*) = 1 AND max(name = " + quote(col) +
                          " AND upper(type) = 'INTEGER') FROM pragma_table_info(" + quote(afterLastDot(tbl)) +
                          ") WHERE pk > 0";
        sqlite3_stmt* p = nullptr;
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &p, nullptr) != SQLITE_OK) return false;
        bool yes = sqlite3_step(p) == SQLITE_ROW && sqlite3_column_int(p, 0) == 1;
        sqlite3_finalize(p);
        return yes;
    }

    sqlite3* db_;
};

int Stmt::step(std::string& msg) {
    int rc = sqlite3_step(p_);
    if (rc == SQLITE_OK || rc == SQLITE_ROW || rc == SQLITE_DONE) return rc;
    msg = c_.fail(rc);
    return rc;
}

class Engine final : public SqlEngine {
public:
    std::unique_ptr<SqlConn> open(const std::string& path, int& rc, std::string& msg) override {
        sqlite3* db = nullptr;
        rc = sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
        if (rc != SQLITE_OK) {
            msg = legacyMessage(rc, db ? sqlite3_errmsg(db) : sqlite3_errstr(rc), false);
            sqlite3_close_v2(db);
            return nullptr;
        }
        auto c = std::make_unique<Conn>(db);
        c->exec("PRAGMA page_size=1024");
        if (c->pageCount() == 0) c->exec("PRAGMA user_version=0");
        c->exec("PRAGMA journal_mode=WAL");
        rc = 0;
        return c;
    }
};

}  // namespace

std::unique_ptr<vm::SqlEngine> makeEngine() { return std::make_unique<Engine>(); }

}  // namespace within::sqlitedb
