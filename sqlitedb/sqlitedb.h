// The SQLite engine behind /database: vm::SqlEngine over libsqlite3.
#pragma once

#include <memory>

#include "vm/sqlengine.h"

namespace within::sqlitedb {

std::unique_ptr<vm::SqlEngine> makeEngine();

}  // namespace within::sqlitedb
