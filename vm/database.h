// /database and /database/query: the state behind each object. The state lives in Interp::dbObjs and is dropped when
// the datum is, which releases the connection at once.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/value.h"
#include "sqlengine.h"

namespace within::vm {

// One open SQLite connection, shared by every /database opened on the same path. It closes when the last
// /database object holding it lets go or is closed. A query never holds one: it runs on the connection of the
// /database it last executed against, and is finalized when that closes.
using SqlConnRef = std::shared_ptr<SqlConn>;

struct DbError {
    int n = 0;
    std::string s;
};

struct DbState {
    bool query = false;

    // /database
    std::string path;  // the resolved file path, which is also "[D]"
    bool hasFile = false;
    SqlConnRef conn;

    // /database/query
    std::string sql;
    bool executed = false;  // the next Add replaces sql
    bool prepared = false;  // the last Execute compiled a statement
    std::vector<std::string> cols;
    std::weak_ptr<SqlConn> qconn;
    Value dbRef;   // the /database the last Execute ran against, held until the next Execute; null for a text path
    Value dbPath;  // or the name of the file, when it was given that
    bool fetched = false;  // rows holds the rest of the current pass over the result
    std::vector<std::vector<Value>> rows;
    size_t next = 0;         // the next row of rows to hand out
    std::vector<Value> cur;  // the current row; empty before the first row and after the last
    bool hasRowErr = false;
    DbError rowErr;  // the error that ends the current pass
    bool hasResetErr = false;
    DbError resetErr;  // what Reset reports: the error of the last step, if it failed

    int errN = 0;
    std::string errS;
};

}  // namespace within::vm
