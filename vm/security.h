#pragma once
#include <string>
#include <string_view>

namespace within::vm {

enum class SecurityLevel : unsigned char { Ultrasafe, Safe, Trusted };

bool parseSecurityFlag(std::string_view flag, SecurityLevel& out);
const char* securityName(SecurityLevel l);

// The runtime error text for using `path` on disk at this level, empty when it is allowed. A relative path is taken
// from the working directory; at -safe a path is allowed when what it resolves to is that directory or lies under it.
std::string diskViolation(SecurityLevel l, const std::string& path);

// The value of an environment variable that holds a secret, erased from this process's environment: a world reads the
// environment with world.GetConfig("env"), and everything it starts inherits it. Call it before the world is loaded
// and before any thread starts.
std::string takeSecretEnv(const char* name);
// Overwrites the characters of `s` and empties it.
void wipe(std::string& s);

inline constexpr const char* kShellViolation = "Safety violation: tried to use shell()";
inline constexpr const char* kCallExtViolation = "Safety violation: tried to use external call_ext() or load_ext()";

}  // namespace within::vm
