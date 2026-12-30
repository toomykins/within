// The SQL engine behind /database and /database/query. The engine libraries take no dependencies, so the host plugs one
// in (Interp::sql); within/sqlitedb is the implementation over libsqlite3. The contract is a thin slice of the SQLite C
// API: result codes are SQLite's primary codes, and messages are worded as SQLite 3.7.12 words them. Destroying a
// statement finalizes it; destroying a connection closes it.
#pragma once

#include <memory>
#include <string>

namespace within::vm {

namespace sqlcode {
constexpr int kOk = 0, kMisuse = 21, kRow = 100, kDone = 101;
constexpr int kInteger = 1, kFloat = 2, kText = 3, kBlob = 4, kNull = 5;
}  // namespace sqlcode

// One column of the current row. num holds INTEGER and FLOAT values, text holds TEXT and a BLOB's bytes.
struct SqlValue {
    int type = sqlcode::kNull;
    double num = 0;
    std::string text;
};

class SqlStmt {
public:
    virtual ~SqlStmt() = default;
    // kRow, kDone, or an error code with its message.
    virtual int step(std::string& msg) = 0;
    virtual int columnCount() = 0;
    virtual std::string columnName(int i) = 0;
    virtual SqlValue column(int i) = 0;
};

class SqlConn {
public:
    virtual ~SqlConn() = default;
    // Compiles the first statement in sql. A null stmt with code 0 means sql held no statement.
    virtual int prepare(const std::string& sql, std::unique_ptr<SqlStmt>& stmt, std::string& msg) = 0;
    virtual int changes() = 0;         // sqlite3_changes
    virtual std::string errMsg() = 0;  // sqlite3_errmsg, in the legacy wording
};

class SqlEngine {
public:
    virtual ~SqlEngine() = default;
    // Opens or creates the database file at path. On failure it returns null with the code and message.
    virtual std::unique_ptr<SqlConn> open(const std::string& path, int& rc, std::string& msg) = 0;
};

}  // namespace within::vm
