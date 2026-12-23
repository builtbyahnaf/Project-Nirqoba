#pragma once

// Internal process-environment synchronization shared by runtime components
// that call getenv/setenv/unsetenv or traverse `environ`. POSIX does not
// guarantee those calls are thread-safe against each other; every runtime
// access must hold this mutex. Mutations made by foreign code outside the
// runtime cannot be synchronized.
#include <mutex>

namespace nirq::runtime {

inline std::mutex& environment_mutex() {
    static std::mutex mutex;
    return mutex;
}

}  // namespace nirq::runtime
