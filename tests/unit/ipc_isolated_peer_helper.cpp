// S8 isolated peer helper. Receives the 32-byte channel key as hexadecimal text
// and the endpoint name on stdin (never argv), connects with the S8 runtime,
// sends one message, waits for the parent's acknowledgment, and prints OK.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "nirqoba/runtime/ipc.h"

namespace {

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

int main() {
  std::string input;
  char buffer[512];
  for (;;) {
    const size_t n = std::fread(buffer, 1, sizeof(buffer), stdin);
    if (n == 0) break;
    input.append(buffer, n);
  }
  const size_t newline = input.find('\n');
  if (newline == std::string::npos) return 2;
  const std::string key_hex = input.substr(0, newline);
  size_t endpoint_end = input.find('\n', newline + 1);
  if (endpoint_end == std::string::npos) endpoint_end = input.size();
  const std::string endpoint =
      input.substr(newline + 1, endpoint_end - newline - 1);
  if (key_hex.size() != 64 || endpoint.empty() || endpoint.size() > 96)
    return 3;
  uint8_t key[32];
  for (size_t i = 0; i < 32; ++i) {
    const int hi = hex_value(key_hex[2 * i]);
    const int lo = hex_value(key_hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return 4;
    key[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  void* trust = nullptr;
  if (nrq_ipc_trust_create(key, NRQ_IPC_TRUST_SAME_USER, 0, nullptr, nullptr,
                           &trust) != 0)
    return 5;
  void* session = nullptr;
  int32_t rc = nrq_ipc_connect(endpoint.c_str(), trust, 5000, &session);
  nrq_ipc_trust_free(trust);
  if (rc != 0 || session == nullptr) return 6;
  const char message[] = "hello-from-isolated";
  rc = nrq_ipc_session_send(session, reinterpret_cast<const uint8_t*>(message),
                            sizeof(message) - 1, 5000);
  if (rc != 0) {
    nrq_ipc_session_free(session);
    return 7;
  }
  uint8_t* reply = nullptr;
  size_t reply_len = 0;
  rc = nrq_ipc_session_receive(session, &reply, &reply_len, 8000);
  if (rc != 0 || reply == nullptr || reply_len != 10 ||
      std::memcmp(reply, "parent-ack", 10) != 0) {
    nrq_ipc_free(reply);
    nrq_ipc_session_free(session);
    return 8;
  }
  nrq_ipc_free(reply);
  rc = nrq_ipc_session_close(session);
  nrq_ipc_session_free(session);
  if (rc != 0) return 9;
  std::fputs("OK", stdout);
  std::fflush(stdout);
  return 0;
}
