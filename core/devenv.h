// Settings for debugging and tests. Only a build with WITHIN_DEV reads them; any other takes each as not set.
#pragma once
#include <cstdlib>

namespace within {

#ifdef WITHIN_DEV
inline const char* devEnv(const char* name) { return std::getenv(name); }
#else
constexpr const char* devEnv(const char*) { return nullptr; }
#endif

}  // namespace within
