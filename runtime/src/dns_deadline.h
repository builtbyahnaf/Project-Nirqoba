// Deadline-aware hostname resolution for the Linux network runtime.
//
// A finite operation deadline cannot interrupt the platform resolver, so the
// lookup runs on a bounded pool of worker threads. The caller waits only until
// its deadline; a lookup that outlives the caller is marked abandoned and its
// result is freed when the worker eventually returns.
#pragma once

#include <netdb.h>

#include <cstdint>

namespace nirq::net_internal {

struct DnsLookupResult {
  bool timed_out = false;
  bool busy = false;
  int lookup_error = 0;
  addrinfo* results = nullptr;
};

// Resolves `host`/`service` with `hints`. `deadline_at_ms` is an absolute
// steady-clock millisecond deadline, or a negative value for no deadline.
// The caller owns `results` on success and must release it with
// freeaddrinfo. The pointed-to result list is heap-allocated by getaddrinfo.
DnsLookupResult resolve_with_deadline(const char* host, const char* service,
                                      const addrinfo& hints,
                                      int64_t deadline_at_ms);

}  // namespace nirq::net_internal
