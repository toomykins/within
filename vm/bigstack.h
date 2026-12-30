#pragma once
#include <cstddef>
#include <type_traits>

namespace within::vm {

// Runs fn(arg) on a stack of about `bytes`. False, without running it, when that is more than is offered
// (or the platform has no such stack): the caller treats the work as failed. An exception from fn is rethrown.
bool runOnBigStack(size_t bytes, void (*fn)(void*), void* arg);

// Whether this build can offer one (not under a sanitizer, not off Linux).
bool bigStackAvailable();

// The native stack the thread already has is enough below this many bytes.
inline constexpr size_t kPlainStackBytes = 128 * 1024;

template <class F>
bool withStackFor(size_t bytes, F&& f) {
    if (bytes <= kPlainStackBytes) {
        f();
        return true;
    }
    return runOnBigStack(bytes, [](void* p) { (*static_cast<std::remove_reference_t<F>*>(p))(); }, &f);
}

}  // namespace within::vm
