// Test helper executable for S7 isolated-execution lifecycle tests.
//
// The capability-mediated isolated run accepts only a program path (no
// arguments), so this helper blocks for a fixed interval to give revocation
// and lease-expiry tests a live process tree to terminate.

#include <chrono>
#include <thread>

int main() {
  std::this_thread::sleep_for(std::chrono::seconds(30));
  return 0;
}
