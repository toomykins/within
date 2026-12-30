#pragma once

#include <memory>

#include "vm/netengine.h"

namespace within::netclient {

std::unique_ptr<vm::NetEngine> makeEngine();

// The pieces the tests reach: header blocks as curl dumps them, and the name a fetched body is filed under.
std::vector<std::vector<std::pair<std::string, std::string>>> parseHeaderBlocks(const std::string& dump, int& status);
std::string bodyName(const std::string& url, int status, const std::string& contentType);

}  // namespace within::netclient
