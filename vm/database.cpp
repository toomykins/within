// BUILT-IN /database and /database/query, the SQLite family (the `_dm_db_*` MySQL opcodes are a different one).
//
//   - /database objects opened on the same path string share one connection, and a TEXT path passed to Execute
//     joins it too. A path resolves against the world directory, and missing parent directories are created.
//   - Add(text, items...) splices each item over the next `?` as SQL literal text: a string quoted with ' doubled,
//     a number printed as an integer when it fits 32 bits, a resource or an /icon as a BLOB, anything else NULL.
//     After an Execute the next Add starts a new query.
//   - Execute prepares the first statement and steps it once; on success the statement is reset, so NextRow starts
//     from the first row (and re-runs an INSERT). It answers 1 whenever preparing succeeded, even when the step
//     failed.
//   - GetColumn(n) and Columns(n) are 1-based. Errors land on the query and on its /database.
//   - Only /database objects hold a connection, and a connection opened by a text path is never closed. A query
//     holds the /database object it last executed against (so dropping the variable does not close it) until its
//     next Execute; closing or deleting that /database ends every statement prepared on it.
//
// No SQLite statement outlives one of these calls: the first NextRow after Execute or Reset re-prepares the text and
// reads the whole result into the query. A query abandoned mid-result therefore holds no read transaction, and a query
// or database freed at refcount zero drops what it holds on the spot.
#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

// ErrorMsg() after an Execute with no engine plugged in.
constexpr const char* kNoEngineMsg = "within: no SQL engine is linked; /database/query/Execute cannot run statements";
// What SQLite reports for a statement run against a closed or never-opened handle.
constexpr const char* kNoHandle = "out of memory";

DbState* stateOf(Interp& in, const Value& v) {
    if (in.dbObjs.empty() || !v.isHeap() || v.isString() || v.isList()) return nullptr;
    auto it = in.dbObjs.find(v.datum());
    return it == in.dbObjs.end() ? nullptr : it->second.get();
}

DbState& stateFor(Interp& in, const Value& obj, bool query) {
    auto& slot = in.dbObjs[obj.datum()];
    if (!slot) {
        slot = std::make_unique<DbState>();
        slot->query = query;
    }
    return *slot;
}

// A path joined onto the world directory (the working directory) without cleaning it: "t.db" and "./t.db" are
// different connections, and "[D]" prints the joined form.
std::string filePath(const std::string& nameIn) {
    std::string name = nameIn;
    for (char& c : name)
        if (c == '\\') c = '/';
    if (name.empty() || name[0] == '/') return name;
    char buf[4096];
    std::string root = getcwd(buf, sizeof buf) ? buf : ".";
    return root + "/" + name;
}

SqlConnRef acquire(Interp& in, const std::string& path, int& rc, std::string& msg) {
    rc = 0;
    if (!in.sql) return nullptr;
    if (!path.empty()) {
        auto it = in.sqlConns.find(path);
        if (it != in.sqlConns.end()) {
            if (SqlConnRef r = it->second.lock()) return r;
            in.sqlConns.erase(it);
        }
    }
    if (size_t i = path.rfind('/'); i != std::string::npos && i > 0) {
        std::error_code ec;
        std::filesystem::create_directories(path.substr(0, i), ec);
    }
    std::unique_ptr<SqlConn> c = in.sql->open(path, rc, msg);
    if (!c) return nullptr;
    SqlConnRef r(std::move(c));
    if (!path.empty()) in.sqlConns[path] = r;
    return r;
}

void rewind(DbState& st) {
    st.fetched = false;
    st.rows.clear();
    st.next = 0;
    st.cur.clear();
    st.hasRowErr = false;
}

void finalize(DbState& st) {
    st.qconn.reset();
    st.prepared = false;
    st.cols.clear();
    rewind(st);
    st.hasResetErr = false;
}

const Datum* dbOf(const DbState& st) { return st.dbRef.isHeap() ? st.dbRef.datum() : nullptr; }

// Every statement prepared on d's connection ends with it.
void endQueriesOf(Interp& in, const Datum* d) {
    for (auto& [k, other] : in.dbObjs)
        if (other->query && other->prepared && dbOf(*other) == d) finalize(*other);
}

void setErr(Interp& in, DbState& st, int n, const std::string& s) {
    st.errN = n;
    st.errS = s;
    if (const Datum* d = dbOf(st))
        if (auto it = in.dbObjs.find(d); it != in.dbObjs.end()) {
            it->second->errN = n;
            it->second->errS = s;
        }
}

Value columnValue(Interp& in, const SqlValue& c) {
    switch (c.type) {
        case sqlcode::kInteger:
        case sqlcode::kFloat: return Value::number(static_cast<float>(c.num));
        case sqlcode::kText: return in.str(c.text);
        case sqlcode::kBlob: return fileOfBlob(in, c.text);
    }
    return Value();
}

// Runs the statement again and reads every row of the result.
void fetch(Interp& in, DbState& st) {
    rewind(st);
    st.fetched = true;
    st.hasResetErr = false;
    std::unique_ptr<SqlStmt> stmt;
    std::string msg;
    SqlConnRef conn = st.qconn.lock();
    int rc = conn ? conn->prepare(st.sql, stmt, msg) : sqlcode::kMisuse;
    if (rc != sqlcode::kOk) {
        st.hasRowErr = true;
        st.rowErr = {rc, conn ? msg : std::string(kNoHandle)};
        return;
    }
    if (!stmt) return;
    for (;;) {
        rc = stmt->step(msg);
        if (rc == sqlcode::kRow) {
            std::vector<Value> row(st.cols.size());
            for (size_t i = 0; i < row.size(); ++i) row[i] = columnValue(in, stmt->column(static_cast<int>(i)));
            st.rows.push_back(std::move(row));
        } else if (rc == sqlcode::kDone) {
            return;
        } else {
            st.hasRowErr = true;
            st.rowErr = {rc, msg};
            return;
        }
    }
}

Value columnAt(const DbState& st, size_t i) { return i < st.cur.size() ? st.cur[i] : Value(); }

std::string sqlText(std::string_view text) {
    std::string o = "'";
    for (char c : text) {
        if (c == '\'') o += '\'';
        o += c;
    }
    return o + "'";
}

// The SQL literal Add() splices over a `?`.
std::string paramText(Interp& in, const Value& v) {
    if (v.isString()) return sqlText(v.str()->view());
    if (in.prog.isResource(v) || iconIsIcon(in, v) || in.isFileValue(v)) {
        // file() itself goes as its path; what fcopy_rsc() made of it, a resource and an /icon as a BLOB.
        if (in.isFileValue(v) && !in.givenName(v) && !in.copiedFiles.count(v.immediateId()))
            return sqlText(in.filePath(v));
        static const char kHex[] = "0123456789ABCDEF";
        std::string o = "x'";
        for (const char c : blobOf(in, v)) (o += kHex[uint8_t(c) >> 4]) += kHex[uint8_t(c) & 15];
        return o + "'";
    }
    if (v.isNumber()) {
        double d = static_cast<double>(v.num());
        if (std::trunc(d) == d && d >= -2147483648.0 && d <= 2147483647.0)
            return std::to_string(static_cast<long long>(d));
        return formatNum(v.num());
    }
    return "NULL";
}

void add(Interp& in, DbState& st, const std::vector<Value>& args) {
    if (st.executed) {
        finalize(st);
        st.sql.clear();
        st.executed = false;
        st.errN = 0;
        st.errS.clear();
    }
    if (args.empty()) return;
    if (args[0].isNumber()) {
        st.sql += formatNum(args[0].num());
    } else if (args[0].isString()) {
        std::string_view text = args[0].str()->view();
        size_t item = 1;
        for (char c : text) {
            if (c == '?' && item < args.size()) {
                st.sql += paramText(in, args[item++]);
                continue;
            }
            st.sql += c;
        }
    }
}

void openFile(Interp& in, DbState& st, const std::string& name) {
    st.conn.reset();
    st.path = filePath(name);
    st.hasFile = true;
    int rc;
    std::string msg;
    if (SqlConnRef r = acquire(in, st.path, rc, msg))
        st.conn = r;
    else if (in.sql) {
        st.errN = rc;
        st.errS = msg;
    }
}

Status execute(Interp& in, Frame& f, const Value& recv, DbState& st, std::vector<Value>& args, Value& out) {
    auto bad = [&]() -> Status {
        out = Value();
        return in.raiseNative(f, recv, "Execute", args, {}, "Bad database");
    };
    SqlConnRef ref;
    Value dbo;
    // Without a database, the one it ran on last.
    const Value target = !args.empty() && (args[0].isString() || stateOf(in, args[0])) ? args[0]
                         : st.dbPath.isString()                                        ? st.dbPath
                                                                                       : st.dbRef;
    if (target.isNull()) return bad();
    if (target.isString()) {
        int rc;
        std::string msg;
        Status refused;
        if (in.diskRefusedNative(f, recv, "Execute", args, {}, std::string(target.str()->view()), refused))
            return refused;
        std::string path = filePath(std::string(target.str()->view()));
        if (SqlConnRef r = acquire(in, path, rc, msg)) {
            ref = std::move(r);
            in.sqlPinned[path] = ref;
        } else if (in.sql) {
            finalize(st);
            st.executed = true;
            st.dbRef = Value();
            st.dbPath = target;
            setErr(in, st, rc, msg);
            out = Value::number(0);
            return Status::Ok;
        }
    } else {
        DbState* d = stateOf(in, target);
        if (!d || d->query || !d->hasFile) return bad();
        dbo = target;
        ref = d->conn;
    }
    finalize(st);
    st.executed = true;
    st.dbPath = target.isString() ? target : Value();
    st.dbRef = std::move(dbo);
    out = Value::number(0);
    if (st.sql.empty()) return Status::Ok;
    if (!in.sql) {
        setErr(in, st, 1, kNoEngineMsg);
        return Status::Ok;
    }
    if (!ref) {
        setErr(in, st, sqlcode::kMisuse, kNoHandle);
        return Status::Ok;
    }
    std::unique_ptr<SqlStmt> stmt;
    std::string msg;
    int rc = ref->prepare(st.sql, stmt, msg);
    if (rc != sqlcode::kOk) {
        setErr(in, st, rc, msg);
        return Status::Ok;
    }
    if (!stmt) {
        setErr(in, st, sqlcode::kMisuse, ref->errMsg());
        out = Value::number(1);
        return Status::Ok;
    }
    st.prepared = true;
    st.qconn = ref;
    st.cols.resize(static_cast<size_t>(stmt->columnCount()));
    for (size_t i = 0; i < st.cols.size(); ++i) st.cols[i] = stmt->columnName(static_cast<int>(i));
    rc = stmt->step(msg);
    stmt.reset();
    if (rc == sqlcode::kRow || rc == sqlcode::kDone) {
        setErr(in, st, 0, st.errS);  // the message stays
    } else {
        setErr(in, st, rc, msg);
        st.hasResetErr = true;
        st.resetErr = {rc, msg};
    }
    out = Value::number(1);
    return Status::Ok;
}

}  // namespace

Status dbConstruct(Interp& in, Frame& f, const Value& obj, bool query, const std::vector<Value>& pos) {
    DbState& st = stateFor(in, obj, query);
    if (query) {
        add(in, st, pos);
    } else if (!pos.empty() && pos[0].isString() && pos[0].str()->len()) {
        std::string name(pos[0].str()->view());
        Status refused;
        if (in.diskRefusedNative(f, obj, "Open", {pos[0]}, {}, name, refused, &pos)) return refused;
        openFile(in, st, name);
    }
    return Status::Ok;
}

bool dbText(Interp& in, const Value& v, std::string& out) {
    DbState* st = stateOf(in, v);
    if (!st) return false;
    out = st->query ? st->sql : st->path;
    return true;
}

void dbDestroyed(Interp& in, const Datum* d) {
    auto it = in.dbObjs.find(d);
    if (it == in.dbObjs.end()) return;
    std::unique_ptr<DbState> st = std::move(it->second);
    in.dbObjs.erase(it);
    // Dropping st may release a /database and re-enter here, so it dies after the map is consistent.
    if (!st->query) endQueriesOf(in, d);
}

Status dbMethod(Interp& in, Frame& f, const Value& recv, bool query, const std::string& name, std::vector<Value>& args,
                Value& out, bool& handled) {
    handled = true;
    out = Value();
    DbState& st = stateFor(in, recv, query);
    auto num = [](double n) { return Value::number(static_cast<float>(n)); };
    if (!query) {
        if (name == "Open") {
            if (!args.empty() && args[0].isString() && args[0].str()->len()) {
                std::string file(args[0].str()->view());
                Status refused;
                if (in.diskRefusedNative(f, recv, "Open", args, {}, file, refused)) return refused;
                openFile(in, st, file);
            }
        } else if (name == "Close") {
            st.conn.reset();
            endQueriesOf(in, recv.datum());
        } else if (name == "Error") {
            out = num(st.errN);
        } else if (name == "ErrorMsg") {
            if (st.hasFile) out = in.str(st.errS);
        } else {
            handled = false;
        }
        return Status::Ok;
    }
    if (name == "Add") {
        add(in, st, args);
    } else if (name == "Clear") {
        finalize(st);
        st.sql.clear();
        st.executed = false;
        st.errN = 0;
        st.errS.clear();
    } else if (name == "Close") {
        finalize(st);
    } else if (name == "Reset") {
        out = num(0);
        if (!st.prepared) return Status::Ok;
        rewind(st);
        if (st.hasResetErr) {
            st.hasResetErr = false;
            setErr(in, st, st.resetErr.n, st.resetErr.s);
            return Status::Ok;
        }
        setErr(in, st, 0, "");
        out = num(1);
    } else if (name == "Error") {
        out = num(st.errN);
    } else if (name == "ErrorMsg") {
        out = in.str(st.errS);
    } else if (name == "NextRow") {
        out = num(0);
        if (!st.prepared) return Status::Ok;
        if (!st.fetched) fetch(in, st);
        if (st.next < st.rows.size()) {
            st.cur = std::move(st.rows[st.next++]);
            out = num(1);
            return Status::Ok;
        }
        if (st.hasRowErr) {
            DbError e = st.rowErr;
            setErr(in, st, e.n, e.s);
            st.hasResetErr = true;
            st.resetErr = e;
        }
        rewind(st);
    } else if (name == "GetRowData") {
        if (!st.prepared) return Status::Ok;
        Value l = makeList(in);
        for (size_t i = 0; i < st.cols.size(); ++i) {
            Value k = in.str(st.cols[i]);
            l.list()->append(k);
            l.list()->assocSet(k, columnAt(st, i));
        }
        out = std::move(l);
    } else if (name == "Columns") {
        if (!args.empty() && args[0].isNumber()) {
            long i = static_cast<long>(args[0].num() - 1);
            out = in.str(i >= 0 && static_cast<size_t>(i) < st.cols.size() ? st.cols[static_cast<size_t>(i)]
                                                                           : std::string());
            return Status::Ok;
        }
        if (!st.prepared) return Status::Ok;
        Value l = makeList(in);
        for (const std::string& c : st.cols) l.list()->append(in.str(c));
        out = std::move(l);
    } else if (name == "GetColumn") {
        float n = 0;
        if (!args.empty()) {
            if (args[0].isNumber()) {
                n = args[0].num();
            } else if (args[0].isString()) {
                std::string msg = "type mismatch: \"" + std::string(args[0].str()->view()) + "\" - 1";
                return in.raiseNative(f, recv, "GetColumn", args, {}, msg.c_str());
            } else if (!args[0].isNull()) {
                return Status::Ok;
            }
        }
        long i = static_cast<long>(n - 1);
        if (i >= 0 && static_cast<size_t>(i) < st.cols.size()) out = columnAt(st, static_cast<size_t>(i));
    } else if (name == "RowsAffected") {
        SqlConnRef c = st.prepared ? st.qconn.lock() : nullptr;
        out = num(c ? c->changes() : 0);
    } else if (name == "Execute") {
        return execute(in, f, recv, st, args, out);
    } else {
        handled = false;
    }
    return Status::Ok;
}

}  // namespace within::vm
