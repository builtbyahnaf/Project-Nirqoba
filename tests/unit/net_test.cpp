#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/socket.h"

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#endif

#if defined(__linux__)
#  include <arpa/inet.h>
#  include <dirent.h>
#  include <netinet/in.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <unistd.h>

#  include <chrono>
#  include <csignal>
#  include <fstream>
#  include <sstream>

#  include <openssl/err.h>
#  include <openssl/ssl.h>
#endif

namespace {

struct Listener {
  void* handle = nullptr;
  uint16_t port = 0;
};

Listener make_listener() {
  Listener listener;
  int32_t detail = 0;
  const int32_t status = nrq_net_tcp_listen(
      "127.0.0.1", 0, 8, &listener.handle, &listener.port, &detail);
  EXPECT_EQ(status, NRQ_NET_OK);
  EXPECT_NE(listener.handle, nullptr);
  EXPECT_TRUE(listener.port != 0);
  return listener;
}

struct StreamPair {
  void* client = nullptr;
  void* server = nullptr;
};

StreamPair connect_pair(const Listener& listener) {
  StreamPair pair;
  std::atomic<int32_t> connect_status{NRQ_NET_ERR_IO};
  void* client_handle = nullptr;
  std::thread connector([&] {
    int32_t detail = 0;
    connect_status.store(nrq_net_tcp_connect(
        "127.0.0.1", listener.port, 2000, &client_handle, &detail));
  });
  int32_t accept_detail = 0;
  void* server_handle = nullptr;
  const int32_t accept_status = nrq_net_tcp_accept(
      listener.handle, 2000, &server_handle, &accept_detail);
  connector.join();
  EXPECT_EQ(accept_status, NRQ_NET_OK);
  EXPECT_NE(server_handle, nullptr);
  EXPECT_EQ(connect_status.load(), NRQ_NET_OK);
  EXPECT_NE(client_handle, nullptr);
  pair.client = client_handle;
  pair.server = server_handle;
  return pair;
}

std::string read_exact(void* handle, size_t expected, int32_t timeout_ms) {
  std::string result;
  std::vector<uint8_t> buffer(4096);
  while (result.size() < expected) {
    int32_t count = 0;
    int32_t detail = 0;
    const int32_t status = nrq_net_tcp_read(
        handle, buffer.data(), static_cast<int32_t>(buffer.size()),
        timeout_ms, &count, &detail);
    if (status != NRQ_NET_OK || count <= 0) break;
    result.append(reinterpret_cast<const char*>(buffer.data()),
                  static_cast<size_t>(count));
  }
  return result;
}

}  // namespace

TEST(NetTest, ValidatesArgumentsAndResolvesLocalNames) {
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  uint16_t port = 7;
  ASSERT_EQ(nrq_net_tcp_connect(nullptr, 80, 100, &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_net_tcp_connect("127.0.0.1", 0, 100, &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  ASSERT_EQ(nrq_net_tcp_read(nullptr, &port, 1, 0, nullptr, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_tcp_write(nullptr, "x", 1, 0, nullptr, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_tcp_listen("127.0.0.1", 0, 4, nullptr, &port, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_udp_open(5, &handle, &detail), NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  ASSERT_EQ(nrq_net_udp_receive_from(nullptr, &port, 1, 0, nullptr, nullptr,
                                     nullptr, &detail),
            NRQ_NET_ERR_INVALID);

  void* text = nullptr;
  ASSERT_EQ(nrq_net_resolve("127.0.0.1", 4, &text, &detail), NRQ_NET_OK);
  ASSERT_NE(text, nullptr);
  const std::string v4(nrq_net_cstr_view(text));
  ASSERT_NE(v4.find("4|127.0.0.1\n"), std::string::npos);
  nrq_net_free_text(text);
  text = nullptr;

  ASSERT_EQ(nrq_net_resolve("localhost", 0, &text, &detail), NRQ_NET_OK);
  ASSERT_NE(text, nullptr);
  const std::string local(nrq_net_cstr_view(text));
  ASSERT_TRUE(local.find("4|127.0.0.1\n") != std::string::npos ||
              local.find("6|::1\n") != std::string::npos);
  nrq_net_free_text(text);
  text = nullptr;

  detail = 0;
  ASSERT_EQ(nrq_net_resolve("not a valid host name", 0, &text, &detail),
            NRQ_NET_ERR_DNS);
  ASSERT_EQ(text, nullptr);
  ASSERT_TRUE(detail != 0);
  ASSERT_EQ(nrq_net_resolve("localhost", 7, &text, &detail),
            NRQ_NET_ERR_INVALID);
}

TEST(NetTest, TcpEchoEofAndTimeout) {
  Listener listener = make_listener();
  StreamPair pair = connect_pair(listener);

  int32_t count = 0;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_tcp_write(pair.client, "ping", 4, 1000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  std::vector<uint8_t> buffer(16);
  ASSERT_EQ(nrq_net_tcp_read(pair.server, buffer.data(), 16, 1000, &count,
                             &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  ASSERT_EQ(std::memcmp(buffer.data(), "ping", 4), 0);
  ASSERT_EQ(nrq_net_tcp_write(pair.server, "pong", 4, 1000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_read(pair.client, buffer.data(), 16, 1000, &count,
                             &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  ASSERT_EQ(std::memcmp(buffer.data(), "pong", 4), 0);

  ASSERT_EQ(nrq_net_tcp_read(pair.client, buffer.data(), 16, 30, &count,
                             &detail),
            NRQ_NET_ERR_TIMEOUT);

  ASSERT_EQ(nrq_net_tcp_close(pair.server), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_close(pair.server), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_net_tcp_read(pair.client, buffer.data(), 16, 1000, &count,
                             &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);

  ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_ERR_CLOSED);
}

TEST(NetTest, TcpLargeTransferAndAcceptTimeout) {
  Listener listener = make_listener();
  int32_t detail = 0;
  void* accepted = nullptr;
  ASSERT_EQ(nrq_net_tcp_accept(listener.handle, 30, &accepted, &detail),
            NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(accepted, nullptr);

  StreamPair pair = connect_pair(listener);
  const size_t total = 131072;
  std::vector<uint8_t> payload(total);
  for (size_t i = 0; i < total; ++i) {
    payload[i] = static_cast<uint8_t>((i * 31 + 7) & 0xff);
  }
  std::atomic<bool> server_ok{true};
  std::string server_received;
  bool server_sent = false;
  std::thread server([&] {
    server_received = read_exact(pair.server, total, 5000);
    int32_t sent = 0;
    int32_t write_detail = 0;
    const int32_t status = nrq_net_tcp_write(
        pair.server, payload.data(), static_cast<int32_t>(payload.size()),
        5000, &sent, &write_detail);
    server_sent = status == NRQ_NET_OK &&
                  sent == static_cast<int32_t>(payload.size());
    if (server_received.size() != total) server_ok.store(false);
  });

  int32_t sent = 0;
  const int32_t write_status = nrq_net_tcp_write(
      pair.client, payload.data(), static_cast<int32_t>(payload.size()), 5000,
      &sent, &detail);
  std::vector<uint8_t> received;
  received.reserve(total);
  std::vector<uint8_t> buffer(8192);
  while (received.size() < total) {
    int32_t got = 0;
    const int32_t read_status = nrq_net_tcp_read(
        pair.client, buffer.data(), static_cast<int32_t>(buffer.size()), 5000,
        &got, &detail);
    if (read_status != NRQ_NET_OK || got <= 0) break;
    received.insert(received.end(), buffer.begin(), buffer.begin() + got);
  }
  server.join();

  ASSERT_EQ(write_status, NRQ_NET_OK);
  ASSERT_EQ(sent, static_cast<int32_t>(total));
  ASSERT_TRUE(server_ok.load());
  ASSERT_TRUE(server_sent);
  ASSERT_EQ(server_received.size(), total);
  ASSERT_EQ(std::memcmp(server_received.data(), payload.data(), total), 0);
  ASSERT_EQ(received.size(), total);
  ASSERT_EQ(std::memcmp(received.data(), payload.data(), total), 0);

  ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_close(pair.server), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
}

TEST(NetTest, ConnectionRefusedAndRepeatedLifecycle) {
  Listener closed_listener = make_listener();
  const uint16_t unused_port = closed_listener.port;
  ASSERT_EQ(nrq_net_tcp_listener_close(closed_listener.handle), NRQ_NET_OK);
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  // Windows loopback refuses a closed port after roughly two seconds, so
  // allow a wider timeout than the earlier read/accept checks.
  const int32_t status = nrq_net_tcp_connect(
      "127.0.0.1", unused_port, 5000, &handle, &detail);
  ASSERT_EQ(handle, nullptr);
  ASSERT_EQ(status, NRQ_NET_ERR_CONNECT);
  ASSERT_TRUE(detail != 0);

  for (int round = 0; round < 24; ++round) {
    Listener listener = make_listener();
    StreamPair pair = connect_pair(listener);
    int32_t count = 0;
    ASSERT_EQ(nrq_net_tcp_write(pair.client, "x", 1, 1000, &count, &detail),
              NRQ_NET_OK);
    std::vector<uint8_t> byte(1);
    ASSERT_EQ(nrq_net_tcp_read(pair.server, byte.data(), 1, 1000, &count,
                               &detail),
              NRQ_NET_OK);
    ASSERT_EQ(count, 1);
    ASSERT_EQ(byte[0], 'x');
    ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_OK);
    ASSERT_EQ(nrq_net_tcp_close(pair.server), NRQ_NET_OK);
    ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
  }
}

TEST(NetTest, UdpDatagramsAndTimeouts) {
  void* receiver = nullptr;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_udp_open(4, &receiver, &detail), NRQ_NET_OK);
  uint16_t receiver_port = 0;
  ASSERT_EQ(nrq_net_udp_bind(receiver, "127.0.0.1", 0, &receiver_port, &detail),
            NRQ_NET_OK);
  ASSERT_TRUE(receiver_port != 0);

  void* sender = nullptr;
  ASSERT_EQ(nrq_net_udp_open(4, &sender, &detail), NRQ_NET_OK);
  uint16_t sender_port = 0;
  ASSERT_EQ(nrq_net_udp_bind(sender, "127.0.0.1", 0, &sender_port, &detail),
            NRQ_NET_OK);
  int32_t sent = 0;
  const char payload[] = "udp-payload";
  ASSERT_EQ(nrq_net_udp_send_to(sender, "127.0.0.1", receiver_port, payload,
                                static_cast<int32_t>(sizeof(payload) - 1), 1000,
                                &sent, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(sent, static_cast<int32_t>(sizeof(payload) - 1));

  std::vector<uint8_t> buffer(128);
  int32_t length = 0;
  uint16_t source_port = 0;
  void* source_address = nullptr;
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, buffer.data(), 128, 1000,
                                     &length, &source_address, &source_port,
                                     &detail),
            NRQ_NET_OK);
  ASSERT_NE(source_address, nullptr);
  ASSERT_EQ(std::string(nrq_net_cstr_view(source_address)), "127.0.0.1");
  nrq_net_free_text(source_address);
  ASSERT_EQ(source_port, sender_port);
  ASSERT_EQ(length, static_cast<int32_t>(sizeof(payload) - 1));
  ASSERT_EQ(std::memcmp(buffer.data(), payload,
                        static_cast<size_t>(length)),
            0);

  source_address = nullptr;
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, buffer.data(), 128, 30, &length,
                                     &source_address, &source_port, &detail),
            NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(source_address, nullptr);
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, buffer.data(), 128, 0, nullptr,
                                     &source_address, &source_port, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, buffer.data(), 128, 0, &length,
                                     &source_address, nullptr, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, nullptr, 4, 0, &length,
                                     &source_address, &source_port, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_net_udp_receive_from(receiver, buffer.data(), -1, 0, &length,
                                     &source_address, &source_port, &detail),
            NRQ_NET_ERR_INVALID);

  std::vector<uint8_t> oversized(65508, 0);
  ASSERT_EQ(nrq_net_udp_send_to(sender, "127.0.0.1", receiver_port,
                                oversized.data(),
                                static_cast<int32_t>(oversized.size()), 1000,
                                &sent, &detail),
            NRQ_NET_ERR_INVALID);
  uint16_t unused = 0;
  ASSERT_EQ(nrq_net_udp_bind(receiver, "127.0.0.1", 0, &unused, &detail),
            NRQ_NET_ERR_BIND);

  ASSERT_EQ(nrq_net_udp_close(sender), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_udp_close(sender), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_net_udp_close(receiver), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_udp_close(receiver), NRQ_NET_ERR_CLOSED);
}

TEST(NetTest, LegacySocketAbiSharesLifecycle) {
  Listener listener = make_listener();
  void* server_handle = nullptr;
  int32_t detail = 0;
  int32_t accept_status = NRQ_NET_ERR_IO;
  std::thread accepter([&] {
    accept_status = nrq_net_tcp_accept(listener.handle, 2000, &server_handle,
                                       &detail);
  });
  void* legacy = nrq_socket_connect("127.0.0.1", listener.port);
  accepter.join();
  ASSERT_NE(legacy, nullptr);
  ASSERT_EQ(accept_status, NRQ_NET_OK);
  ASSERT_NE(server_handle, nullptr);
  ASSERT_EQ(nrq_socket_send_text(legacy, "ping"), int64_t{4});
  std::vector<uint8_t> buffer(8);
  int32_t count = 0;
  ASSERT_EQ(nrq_net_tcp_read(server_handle, buffer.data(), 8, 1000, &count,
                             &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  ASSERT_EQ(std::memcmp(buffer.data(), "ping", 4), 0);
  ASSERT_EQ(nrq_net_tcp_write(server_handle, "pong", 4, 1000, &count, &detail),
            NRQ_NET_OK);
  char received[8]{};
  ASSERT_EQ(nrq_socket_receive(legacy, received, 4), int64_t{4});
  ASSERT_EQ(std::memcmp(received, "pong", 4), 0);
  ASSERT_EQ(nrq_socket_close_handle(legacy), int32_t{0});
  ASSERT_TRUE(nrq_socket_close_handle(legacy) != 0);
  ASSERT_EQ(nrq_net_tcp_close(server_handle), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
}

TEST(NetTest, ZeroLengthIoStillChecksHandleState) {
  Listener listener = make_listener();
  StreamPair pair = connect_pair(listener);

  // Zero-length operations on a live handle succeed regardless of pointer.
  int32_t count = 123;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_tcp_write(pair.client, nullptr, 0, 100, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);
  ASSERT_EQ(nrq_net_tcp_read(pair.client, nullptr, 0, 100, &count, &detail),
            NRQ_NET_OK);

  ASSERT_EQ(nrq_net_tcp_close(pair.server), NRQ_NET_OK);
  count = 123;
  ASSERT_EQ(nrq_net_tcp_write(pair.client, nullptr, 0, 100, &count, &detail),
            NRQ_NET_OK);

  // Closed and unknown handles must not be masked by the zero-length fast path.
  ASSERT_EQ(nrq_net_tcp_write(pair.server, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_net_tcp_read(pair.server, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  void* bogus = reinterpret_cast<void*>(static_cast<uintptr_t>(0xdead1));
  ASSERT_EQ(nrq_net_tcp_write(bogus, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_net_tcp_read(bogus, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);

  ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
}

#if defined(__linux__)
TEST(NetTest, UdpBindWildcardAddressMustMatchSocketFamily) {
  // "0.0.0.0" is an IPv4 literal; an IPv6 UDP socket must not silently treat
  // it as a family-neutral wildcard, and vice versa. Windows keeps its legacy
  // family-neutral handling of explicit wildcard literals.
  void* v6 = nullptr;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_udp_open(6, &v6, &detail), NRQ_NET_OK);
  uint16_t port = 0;
  ASSERT_EQ(nrq_net_udp_bind(v6, "0.0.0.0", 0, &port, &detail),
            NRQ_NET_ERR_DNS);
  ASSERT_EQ(nrq_net_udp_close(v6), NRQ_NET_OK);

  void* v4 = nullptr;
  ASSERT_EQ(nrq_net_udp_open(4, &v4, &detail), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_udp_bind(v4, "::", 0, &port, &detail), NRQ_NET_ERR_DNS);
  ASSERT_EQ(nrq_net_udp_close(v4), NRQ_NET_OK);
}
#endif

TEST(NetTest, TlsAvailabilityAndArgumentValidation) {
#if defined(_WIN32) || defined(__linux__)
  ASSERT_EQ(nrq_tls_supported(), 1);
#else
  ASSERT_EQ(nrq_tls_supported(), 0);
#endif
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  ASSERT_EQ(nrq_tls_connect(nullptr, 443, 100, NRQ_TLS_TRUST_SYSTEM, nullptr, 0,
                            &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_tls_connect("localhost", 0, 100, NRQ_TLS_TRUST_SYSTEM, nullptr,
                            0, &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_tls_connect("localhost", 443, 100, 9, nullptr, 0, &handle,
                            &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_tls_connect("localhost", 443, 100, NRQ_TLS_TRUST_CUSTOM_ONLY,
                            nullptr, 0, &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
#if !defined(_WIN32) && !defined(__linux__)
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_tls_connect("localhost", 443, 100, NRQ_TLS_TRUST_SYSTEM,
                            nullptr, 0, &handle, &detail),
            NRQ_NET_ERR_UNSUPPORTED);
  ASSERT_EQ(handle, nullptr);
#endif
}

TEST(NetTest, TlsHandshakeTimeoutFailsCleanly) {
  Listener listener = make_listener();
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  const int32_t status = nrq_tls_connect(
      "127.0.0.1", listener.port, 200, NRQ_TLS_TRUST_SYSTEM, nullptr, 0,
      &handle, &detail);
  ASSERT_EQ(status, NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(handle, nullptr);
  ASSERT_TRUE(detail != 0);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
}

TEST(NetTest, TlsRefusedConnectFailsCleanly) {
  Listener listener = make_listener();
  const uint16_t unused_port = listener.port;
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  const int32_t status = nrq_tls_connect(
      "127.0.0.1", unused_port, 5000, NRQ_TLS_TRUST_SYSTEM, nullptr, 0,
      &handle, &detail);
  ASSERT_EQ(status, NRQ_NET_ERR_CONNECT);
  ASSERT_EQ(handle, nullptr);
  ASSERT_TRUE(detail != 0);
}

#if defined(__linux__)
TEST(NetTest, LinuxTlsRejectsMalformedCustomCa) {
  const char invalid_ca[] = "not a certificate";
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  ASSERT_EQ(nrq_tls_connect("127.0.0.1", 1, 100,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, invalid_ca,
                            static_cast<int64_t>(sizeof(invalid_ca) - 1),
                            &handle, &detail),
            NRQ_NET_ERR_TLS_VERIFY);
  ASSERT_EQ(handle, nullptr);
  ASSERT_TRUE(detail != 0);
  ASSERT_EQ(nrq_tls_connect("127.0.0.1", 1, 100,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, invalid_ca, -1,
                            &handle, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(handle, nullptr);
}
#endif

#if defined(__linux__)
namespace {

std::string cert_fixture(const char* name) {
  const std::string path =
      std::string(NIRQOBA_TEST_SOURCE_DIR) +
      "/tests/integration/fixtures/networking/certs/" + name;
  std::ifstream file(path, std::ios::binary);
  std::ostringstream contents;
  contents << file.rdbuf();
  return contents.str();
}

size_t open_fd_count() {
  DIR* directory = ::opendir("/proc/self/fd");
  if (!directory) return 0;
  size_t count = 0;
  while (dirent* entry = ::readdir(directory)) {
    if (std::strcmp(entry->d_name, ".") == 0 ||
        std::strcmp(entry->d_name, "..") == 0) {
      continue;
    }
    ++count;
  }
  ::closedir(directory);
  return count;
}

// Minimal in-process OpenSSL TLS server bound to loopback. It exists so the
// Linux TLS client tests can exercise verified handshakes, certificate
// rejection and close-during-read without external processes or ports.
class TlsTestServer {
 public:
  enum class Behavior { kEcho, kHold };

  TlsTestServer(const char* cert_name, const char* key_name, Behavior behavior)
      : behavior_(behavior) {
    // OpenSSL's default socket BIO (used by this test server) writes with the
    // plain socket write path, which raises SIGPIPE when a client has already
    // closed. The runtime uses MSG_NOSIGNAL; the fixture simply ignores it.
    std::signal(SIGPIPE, SIG_IGN);
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_TRUE(listen_fd_ >= 0);
    int one = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    ASSERT_EQ(::bind(listen_fd_, reinterpret_cast<sockaddr*>(&address),
                     sizeof(address)),
              0);
    ASSERT_EQ(::listen(listen_fd_, 8), 0);
    socklen_t length = sizeof(address);
    ASSERT_EQ(::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&address),
                            &length),
              0);
    port_ = ntohs(address.sin_port);

    context_ = SSL_CTX_new(TLS_server_method());
    ASSERT_NE(context_, nullptr);
    const std::string cert_file =
        std::string(NIRQOBA_TEST_SOURCE_DIR) +
        "/tests/integration/fixtures/networking/certs/" + cert_name;
    const std::string key_file =
        std::string(NIRQOBA_TEST_SOURCE_DIR) +
        "/tests/integration/fixtures/networking/certs/" + key_name;
    ASSERT_EQ(SSL_CTX_use_certificate_chain_file(context_, cert_file.c_str()),
              1);
    ASSERT_EQ(
        SSL_CTX_use_PrivateKey_file(context_, key_file.c_str(), SSL_FILETYPE_PEM),
        1);
    ASSERT_EQ(SSL_CTX_check_private_key(context_), 1);
    thread_ = std::thread([this] { run(); });
  }

  ~TlsTestServer() { stop(); }

  uint16_t port() const { return port_; }

  void stop() {
    stop_.store(true);
    if (thread_.joinable()) thread_.join();
    if (context_) {
      SSL_CTX_free(context_);
      context_ = nullptr;
    }
    if (listen_fd_ >= 0) {
      ::close(listen_fd_);
      listen_fd_ = -1;
    }
  }

 private:
  void run() {
    while (!stop_.load()) {
      pollfd entry{};
      entry.fd = listen_fd_;
      entry.events = POLLIN;
      const int ready = ::poll(&entry, 1, 50);
      if (ready <= 0) continue;
      const int peer = ::accept(listen_fd_, nullptr, nullptr);
      if (peer < 0) continue;
      timeval timeout{3, 0};
      ::setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
      ::setsockopt(peer, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
      SSL* ssl = SSL_new(context_);
      if (!ssl) {
        ::close(peer);
        continue;
      }
      SSL_set_fd(ssl, peer);
      if (SSL_accept(ssl) == 1) {
        handshakes_.fetch_add(1);
        if (behavior_ == Behavior::kEcho) {
          char request[4]{};
          int got = 0;
          while (got < 4) {
            const int chunk = SSL_read(ssl, request + got, 4 - got);
            if (chunk <= 0) break;
            got += chunk;
          }
          if (got == 4) SSL_write(ssl, "pong", 4);
          // Keep the TLS connection open until the client closes it so the
          // client can observe an idle read timeout rather than an abrupt
          // transport reset.
          for (int i = 0; i < 60 && !stop_.load(); ++i) {
            pollfd readable{};
            readable.fd = peer;
            readable.events = POLLIN;
            if (::poll(&readable, 1, 50) > 0) break;
          }
        } else {
          for (int i = 0; i < 60 && !stop_.load(); ++i) {
            pollfd readable{};
            readable.fd = peer;
            readable.events = POLLIN;
            if (::poll(&readable, 1, 50) > 0) break;
          }
        }
      } else {
        failed_accepts_.fetch_add(1);
        ERR_clear_error();
      }
      SSL_free(ssl);
      ::close(peer);
    }
  }

  Behavior behavior_;
  int listen_fd_ = -1;
  uint16_t port_ = 0;
  SSL_CTX* context_ = nullptr;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  std::atomic<int> handshakes_{0};
  std::atomic<int> failed_accepts_{0};
};

}  // namespace

TEST(NetTest, LinuxTlsCustomCaPemAndDerRoundTrip) {
  TlsTestServer server("server.pem", "server.key",
                       TlsTestServer::Behavior::kEcho);
  const std::string ca_pem = cert_fixture("test_ca.pem");
  ASSERT_TRUE(!ca_pem.empty());
  void* handle = nullptr;
  int32_t detail = 0;
  ASSERT_EQ(nrq_tls_connect("localhost", server.port(), 3000,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
                            static_cast<int64_t>(ca_pem.size()), &handle,
                            &detail),
            NRQ_NET_OK);
  ASSERT_NE(handle, nullptr);
  int32_t count = 0;
  ASSERT_EQ(nrq_tls_write(handle, "ping", 4, 2000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  char buffer[16]{};
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 3000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  ASSERT_EQ(std::memcmp(buffer, "pong", 4), 0);
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 50, &count, &detail),
            NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);
  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 50, &count, &detail),
            NRQ_NET_ERR_CLOSED);

  // DER-encoded CA material and an IP-literal host use the same verifier.
  const std::string ca_der = cert_fixture("test_ca.der");
  ASSERT_TRUE(!ca_der.empty());
  handle = nullptr;
  ASSERT_EQ(nrq_tls_connect("127.0.0.1", server.port(), 3000,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, ca_der.data(),
                            static_cast<int64_t>(ca_der.size()), &handle,
                            &detail),
            NRQ_NET_OK);
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);
  server.stop();
}

TEST(NetTest, LinuxTlsRejectsVerificationFailures) {
  const std::string ca_pem = cert_fixture("test_ca.pem");
  ASSERT_TRUE(!ca_pem.empty());

  auto expect_verify_failure = [&](const char* cert, const char* key,
                                   const char* host, bool custom) {
    TlsTestServer server(cert, key, TlsTestServer::Behavior::kHold);
    void* handle = reinterpret_cast<void*>(1);
    int32_t detail = 0;
    const int32_t status = nrq_tls_connect(
        host, server.port(), 3000,
        custom ? NRQ_TLS_TRUST_CUSTOM_ONLY : NRQ_TLS_TRUST_SYSTEM,
        custom ? ca_pem.data() : nullptr,
        custom ? static_cast<int64_t>(ca_pem.size()) : 0, &handle, &detail);
    ASSERT_EQ(status, NRQ_NET_ERR_TLS_VERIFY);
    ASSERT_EQ(handle, nullptr);
    ASSERT_TRUE(detail != 0);
    server.stop();
  };

  expect_verify_failure("wrong_host.pem", "wrong_host.key", "localhost",
                        true);
  expect_verify_failure("expired.pem", "expired.key", "localhost", true);
  expect_verify_failure("untrusted.pem", "untrusted.key", "localhost", true);
  expect_verify_failure("server.pem", "server.key", "localhost", false);
}

TEST(NetTest, LinuxTlsCloseWakesBlockedInfiniteRead) {
  TlsTestServer server("server.pem", "server.key",
                       TlsTestServer::Behavior::kHold);
  const std::string ca_pem = cert_fixture("test_ca.pem");
  void* handle = nullptr;
  int32_t detail = 0;
  ASSERT_EQ(nrq_tls_connect("localhost", server.port(), 3000,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
                            static_cast<int64_t>(ca_pem.size()), &handle,
                            &detail),
            NRQ_NET_OK);
  ASSERT_NE(handle, nullptr);
  std::atomic<bool> finished{false};
  std::atomic<int32_t> read_status{NRQ_NET_ERR_IO};
  std::thread reader([&] {
    char byte = 0;
    int32_t count = 0;
    int32_t read_detail = 0;
    read_status.store(
        nrq_tls_read(handle, &byte, 1, -1, &count, &read_detail));
    finished.store(true);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);
  for (int i = 0; i < 300 && !finished.load(); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  const bool completed = finished.load();
  EXPECT_TRUE(completed);
  if (completed) {
    reader.join();
  } else {
    reader.detach();
  }
  ASSERT_EQ(read_status.load(), NRQ_NET_ERR_CLOSED);
  server.stop();
}

TEST(NetTest, LinuxTcpCloseWakesBlockedInfiniteRead) {
  Listener listener = make_listener();
  StreamPair pair = connect_pair(listener);
  struct ReadState {
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};
    std::atomic<int32_t> status{NRQ_NET_ERR_IO};
    std::atomic<bool> closed{false};
    std::atomic<int32_t> close_status{NRQ_NET_ERR_IO};
  };
  auto state = std::make_shared<ReadState>();
  void* server_handle = pair.server;
  std::thread reader([state, server_handle] {
    char byte = 0;
    int32_t count = 0;
    int32_t detail = 0;
    state->started.store(true);
    state->status.store(
        nrq_net_tcp_read(server_handle, &byte, 1, -1, &count, &detail));
    state->finished.store(true);
  });
  while (!state->started.load()) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  std::thread closer([state, server_handle] {
    state->close_status.store(nrq_net_tcp_close(server_handle));
    state->closed.store(true);
  });
  for (int i = 0; i < 300 && (!state->finished.load() || !state->closed.load());
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  const bool read_done = state->finished.load();
  const bool close_done = state->closed.load();
  if (read_done) reader.join(); else reader.detach();
  if (close_done) closer.join(); else closer.detach();
  EXPECT_TRUE(read_done);
  EXPECT_TRUE(close_done);
  ASSERT_EQ(state->status.load(), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(state->close_status.load(), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_close(pair.client), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener.handle), NRQ_NET_OK);
}

TEST(NetTest, LinuxListenerCloseWakesBlockedInfiniteAccept) {
  Listener listener = make_listener();
  struct AcceptState {
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};
    std::atomic<int32_t> status{NRQ_NET_ERR_IO};
    std::atomic<bool> closed{false};
    std::atomic<int32_t> close_status{NRQ_NET_ERR_IO};
  };
  auto state = std::make_shared<AcceptState>();
  void* listener_handle = listener.handle;
  std::thread accepter([state, listener_handle] {
    void* accepted = nullptr;
    int32_t detail = 0;
    state->started.store(true);
    state->status.store(
        nrq_net_tcp_accept(listener_handle, -1, &accepted, &detail));
    state->finished.store(true);
  });
  while (!state->started.load()) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  std::thread closer([state, listener_handle] {
    state->close_status.store(nrq_net_tcp_listener_close(listener_handle));
    state->closed.store(true);
  });
  for (int i = 0; i < 300 && (!state->finished.load() || !state->closed.load());
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  const bool accept_done = state->finished.load();
  const bool close_done = state->closed.load();
  if (accept_done) accepter.join(); else accepter.detach();
  if (close_done) closer.join(); else closer.detach();
  EXPECT_TRUE(accept_done);
  EXPECT_TRUE(close_done);
  ASSERT_EQ(state->status.load(), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(state->close_status.load(), NRQ_NET_OK);
}

TEST(NetTest, LinuxUdpCloseWakesBlockedInfiniteReceive) {
  void* receiver = nullptr;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_udp_open(4, &receiver, &detail), NRQ_NET_OK);
  struct ReceiveState {
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};
    std::atomic<int32_t> status{NRQ_NET_ERR_IO};
    std::atomic<bool> closed{false};
    std::atomic<int32_t> close_status{NRQ_NET_ERR_IO};
  };
  auto state = std::make_shared<ReceiveState>();
  void* receiver_handle = receiver;
  std::thread receiver_thread([state, receiver_handle] {
    uint8_t byte = 0;
    int32_t length = 0;
    int32_t read_detail = 0;
    uint16_t source_port = 0;
    void* source_address = nullptr;
    state->started.store(true);
    state->status.store(nrq_net_udp_receive_from(
        receiver_handle, &byte, 1, -1, &length, &source_address,
        &source_port, &read_detail));
    if (source_address) nrq_net_free_text(source_address);
    state->finished.store(true);
  });
  while (!state->started.load()) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  std::thread closer([state, receiver_handle] {
    state->close_status.store(nrq_net_udp_close(receiver_handle));
    state->closed.store(true);
  });
  for (int i = 0; i < 300 && (!state->finished.load() || !state->closed.load());
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  const bool receive_done = state->finished.load();
  const bool close_done = state->closed.load();
  if (receive_done) receiver_thread.join(); else receiver_thread.detach();
  if (close_done) closer.join(); else closer.detach();
  EXPECT_TRUE(receive_done);
  EXPECT_TRUE(close_done);
  ASSERT_EQ(state->status.load(), NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(state->close_status.load(), NRQ_NET_OK);
}

TEST(NetTest, LinuxListenRespectsExplicitIpv6Wildcard) {
  void* listener = nullptr;
  uint16_t port = 0;
  int32_t detail = 0;
  const int32_t status =
      nrq_net_tcp_listen("::", 0, 8, &listener, &port, &detail);
  if (status != NRQ_NET_OK) {
    // The environment has no IPv6 support; nothing to verify.
    return;
  }
  ASSERT_NE(listener, nullptr);
  ASSERT_TRUE(port != 0);
  std::atomic<int32_t> connect_status{NRQ_NET_ERR_IO};
  void* client = nullptr;
  std::thread connector([&] {
    int32_t connect_detail = 0;
    connect_status.store(nrq_net_tcp_connect("::1", port, 2000, &client,
                                             &connect_detail));
  });
  void* accepted = nullptr;
  int32_t accept_detail = 0;
  const int32_t accept_status =
      nrq_net_tcp_accept(listener, 2000, &accepted, &accept_detail);
  connector.join();
  ASSERT_EQ(connect_status.load(), NRQ_NET_OK);
  ASSERT_EQ(accept_status, NRQ_NET_OK);
  ASSERT_NE(client, nullptr);
  ASSERT_NE(accepted, nullptr);
  ASSERT_EQ(nrq_net_tcp_close(client), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_close(accepted), NRQ_NET_OK);
  ASSERT_EQ(nrq_net_tcp_listener_close(listener), NRQ_NET_OK);
}

TEST(NetTest, LinuxTlsCleanupLeavesNoOpenDescriptors) {
  const size_t baseline_fds = open_fd_count();
  {
    TlsTestServer echo("server.pem", "server.key",
                       TlsTestServer::Behavior::kEcho);
    const std::string ca_pem = cert_fixture("test_ca.pem");
    for (int round = 0; round < 8; ++round) {
      void* handle = nullptr;
      int32_t detail = 0;
      ASSERT_EQ(nrq_tls_connect("localhost", echo.port(), 3000,
                                NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
                                static_cast<int64_t>(ca_pem.size()), &handle,
                                &detail),
                NRQ_NET_OK);
      ASSERT_NE(handle, nullptr);
      int32_t count = 0;
      ASSERT_EQ(nrq_tls_write(handle, "ping", 4, 2000, &count, &detail),
                NRQ_NET_OK);
      char reply[8]{};
      ASSERT_EQ(
          nrq_tls_read(handle, reply, sizeof(reply), 3000, &count, &detail),
          NRQ_NET_OK);
      ASSERT_EQ(count, 4);
      ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);
    }
    echo.stop();

    TlsTestServer rejecting("untrusted.pem", "untrusted.key",
                            TlsTestServer::Behavior::kHold);
    for (int round = 0; round < 16; ++round) {
      void* handle = reinterpret_cast<void*>(1);
      int32_t detail = 0;
      ASSERT_EQ(nrq_tls_connect("localhost", rejecting.port(), 3000,
                                NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
                                static_cast<int64_t>(ca_pem.size()), &handle,
                                &detail),
                NRQ_NET_ERR_TLS_VERIFY);
      ASSERT_EQ(handle, nullptr);
    }
    rejecting.stop();
  }
  ASSERT_EQ(open_fd_count(), baseline_fds);
}
#endif  // defined(__linux__)

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" {
void nrq_debug_set_dns_resolve_hook(void (*hook)(void));
int64_t nrq_debug_dns_pending_count(void);
int64_t nrq_debug_dns_queue_capacity(void);
}

namespace {

struct DnsHookState {
  std::atomic<bool> entered{false};
  std::atomic<int> entered_count{0};
  std::atomic<bool> release{false};
};

std::atomic<DnsHookState*> g_dns_hook_state{nullptr};

#if defined(_WIN32)
constexpr int32_t kDnsTimeoutDetail = WSAETIMEDOUT;
#else
constexpr int32_t kDnsTimeoutDetail = ETIMEDOUT;
#endif

void blocking_dns_hook() {
  auto* state = g_dns_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  state->entered_count.fetch_add(1, std::memory_order_acq_rel);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

bool wait_for_dns_count(int64_t expected, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (nrq_debug_dns_pending_count() == expected) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return nrq_debug_dns_pending_count() == expected;
}

bool wait_for_dns_hook_entries(DnsHookState& state, int count,
                               int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (state.entered_count.load(std::memory_order_acquire) >= count) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return state.entered_count.load(std::memory_order_acquire) >= count;
}

struct DnsTimeoutOutcome {
  int32_t status = NRQ_NET_ERR_IO;
  int64_t elapsed_ms = 0;
  bool hook_entered = false;
  int64_t pending_after_release = -1;
};

template <typename Operation>
DnsTimeoutOutcome run_blocked_dns_operation(Operation operation) {
  DnsHookState state;
  g_dns_hook_state.store(&state, std::memory_order_release);
  nrq_debug_set_dns_resolve_hook(&blocking_dns_hook);
  const auto started = std::chrono::steady_clock::now();
  DnsTimeoutOutcome outcome;
  outcome.status = operation();
  outcome.elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  outcome.hook_entered = state.entered.load(std::memory_order_acquire);
  nrq_debug_set_dns_resolve_hook(nullptr);
  g_dns_hook_state.store(nullptr, std::memory_order_release);
  state.release.store(true, std::memory_order_release);
  for (int i = 0; i < 2000; ++i) {
    outcome.pending_after_release = nrq_debug_dns_pending_count();
    if (outcome.pending_after_release == 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return outcome;
}

}  // namespace

TEST(NetTest, DeadlineLookupsCoverBlockedDnsResolution) {
  int32_t detail = 0;
  void* tcp_handle = reinterpret_cast<void*>(1);
  const DnsTimeoutOutcome tcp = run_blocked_dns_operation([&] {
    return nrq_net_tcp_connect("dns-deadline.invalid", 80, 200, &tcp_handle,
                               &detail);
  });
  ASSERT_EQ(tcp.status, NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(tcp_handle, nullptr);
  ASSERT_EQ(detail, kDnsTimeoutDetail);
  ASSERT_TRUE(tcp.hook_entered);
  ASSERT_TRUE(tcp.elapsed_ms >= 150);
  ASSERT_TRUE(tcp.elapsed_ms < 2500);
  ASSERT_EQ(tcp.pending_after_release, int64_t{0});

  void* udp = nullptr;
  detail = 0;
  ASSERT_EQ(nrq_net_udp_open(4, &udp, &detail), NRQ_NET_OK);
  int32_t sent = -1;
  const DnsTimeoutOutcome udp_send = run_blocked_dns_operation([&] {
    return nrq_net_udp_send_to(udp, "dns-deadline.invalid", 53, "x", 1, 200,
                               &sent, &detail);
  });
  ASSERT_EQ(udp_send.status, NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(sent, 0);
  ASSERT_EQ(detail, kDnsTimeoutDetail);
  ASSERT_TRUE(udp_send.hook_entered);
  ASSERT_TRUE(udp_send.elapsed_ms >= 150);
  ASSERT_TRUE(udp_send.elapsed_ms < 2500);
  ASSERT_EQ(udp_send.pending_after_release, int64_t{0});
  ASSERT_EQ(nrq_net_udp_close(udp), NRQ_NET_OK);

  void* tls_handle = reinterpret_cast<void*>(1);
  detail = 0;
  const DnsTimeoutOutcome tls = run_blocked_dns_operation([&] {
    return nrq_tls_connect("dns-deadline.invalid", 443, 200,
                           NRQ_TLS_TRUST_SYSTEM, nullptr, 0, &tls_handle,
                           &detail);
  });
  ASSERT_EQ(tls.status, NRQ_NET_ERR_TIMEOUT);
  ASSERT_EQ(tls_handle, nullptr);
  ASSERT_EQ(detail, kDnsTimeoutDetail);
  ASSERT_TRUE(tls.hook_entered);
  ASSERT_TRUE(tls.elapsed_ms >= 150);
  ASSERT_TRUE(tls.elapsed_ms < 2500);
  ASSERT_EQ(tls.pending_after_release, int64_t{0});
}

TEST(NetTest, DnsPoolBoundsQueueAndRecoversAfterSaturation) {
  const int64_t capacity = nrq_debug_dns_queue_capacity();
  ASSERT_TRUE(capacity > 0);
  ASSERT_TRUE(capacity <= 128);
  ASSERT_EQ(nrq_debug_dns_pending_count(), int64_t{0});

  DnsHookState state;
  g_dns_hook_state.store(&state, std::memory_order_release);
  nrq_debug_set_dns_resolve_hook(&blocking_dns_hook);

  // Occupy all four workers with finite deadlines long enough to outlast the
  // queue checks below.
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([] {
      void* handle = reinterpret_cast<void*>(1);
      int32_t detail = 0;
      (void)nrq_net_tcp_connect("dns-saturation.invalid", 80, 5000, &handle,
                                &detail);
      EXPECT_EQ(handle, nullptr);
    });
  }
  ASSERT_TRUE(wait_for_dns_hook_entries(state, 4, 5000));

  // A request queued behind the blocked workers must time out on its own
  // deadline and release its pending slot while the workers stay occupied.
  void* queued_handle = reinterpret_cast<void*>(1);
  int32_t queued_detail = 0;
  const auto queued_start = std::chrono::steady_clock::now();
  const int32_t queued_status = nrq_net_tcp_connect(
      "dns-queued-timeout.invalid", 80, 120, &queued_handle, &queued_detail);
  const int64_t queued_elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - queued_start)
          .count();
  EXPECT_EQ(queued_status, NRQ_NET_ERR_TIMEOUT);
  EXPECT_EQ(queued_handle, nullptr);
  EXPECT_TRUE(queued_elapsed >= 80);
  EXPECT_TRUE(queued_elapsed < 2500);
  ASSERT_TRUE(wait_for_dns_count(4, 2000));

  // Fill the wait queue. Since no worker can dequeue, admission must reject
  // the next request immediately instead of queueing until its deadline.
  std::vector<std::thread> fillers;
  fillers.reserve(static_cast<size_t>(capacity));
  for (int64_t i = 0; i < capacity; ++i) {
    fillers.emplace_back([] {
      void* handle = reinterpret_cast<void*>(1);
      int32_t detail = 0;
      (void)nrq_net_tcp_connect("dns-queue-fill.invalid", 80, 5000, &handle,
                                &detail);
    });
  }
  ASSERT_TRUE(wait_for_dns_count(4 + capacity, 5000));

  void* busy_handle = reinterpret_cast<void*>(1);
  int32_t busy_detail = -1;
  const auto busy_start = std::chrono::steady_clock::now();
  const int32_t busy_status = nrq_net_tcp_connect(
      "dns-busy.invalid", 80, 5000, &busy_handle, &busy_detail);
  const int64_t busy_elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - busy_start)
          .count();
  EXPECT_EQ(busy_status, NRQ_NET_ERR_BUSY);
  EXPECT_EQ(busy_handle, nullptr);
  EXPECT_EQ(busy_detail, 0);
  EXPECT_TRUE(busy_elapsed < 500);
  EXPECT_EQ(nrq_debug_dns_pending_count(), 4 + capacity);

  // Release every blocked worker. Queued callers then run their lookups and
  // the pool returns to an empty, usable state.
  nrq_debug_set_dns_resolve_hook(nullptr);
  g_dns_hook_state.store(nullptr, std::memory_order_release);
  state.release.store(true, std::memory_order_release);
  for (auto& thread : fillers) thread.join();
  for (auto& thread : workers) thread.join();
  ASSERT_TRUE(wait_for_dns_count(0, 5000));

  // A later finite-deadline connect is admitted normally and resolves to a
  // listening local socket, proving the pool drained and recovered.
  void* listener = nullptr;
  uint16_t port = 0;
  int32_t listen_detail = 0;
  ASSERT_EQ(nrq_net_tcp_listen("127.0.0.1", 0, 4, &listener, &port,
                               &listen_detail),
            NRQ_NET_OK);
  void* recovered_handle = nullptr;
  int32_t recovered_detail = 0;
  const int32_t recovered_status = nrq_net_tcp_connect(
      "127.0.0.1", port, 2000, &recovered_handle, &recovered_detail);
  EXPECT_EQ(recovered_status, NRQ_NET_OK);
  if (recovered_handle != nullptr) nrq_net_tcp_close(recovered_handle);
  if (listener != nullptr) nrq_net_tcp_listener_close(listener);
  ASSERT_TRUE(wait_for_dns_count(0, 2000));
}
#endif
