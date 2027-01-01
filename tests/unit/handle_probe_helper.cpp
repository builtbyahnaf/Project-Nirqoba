// S12 handle-inheritance probe: exits 0 only when the numeric pipe read
// handle passed on the command line refers to an inherited pipe that contains
// the expected marker bytes. A numeric value reused by an unrelated handle in
// the child process does not match.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
  if (argc < 2) return 2;
  const unsigned long long value = std::strtoull(argv[1], nullptr, 10);
  HANDLE handle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(value));
  const char expected[] = "nirqoba-s12-inherited-marker";
  char buffer[sizeof(expected)] = {};
  DWORD available = 0;
  DWORD flags = 0;
  const BOOL info = GetHandleInformation(handle, &flags);
  if (!PeekNamedPipe(handle, buffer, sizeof(expected) - 1, nullptr,
                     &available, nullptr)) {
    std::printf("INFO=%lu ERR=%lu PEEKFAIL\n", (unsigned long)info,
                (unsigned long)GetLastError());
    return 1;
  }
  if (available < sizeof(expected) - 1) return 1;
  if (std::memcmp(buffer, expected, sizeof(expected) - 1) != 0) return 1;
  return 0;
#else
  (void)argc;
  (void)argv;
  return 1;
#endif
}
