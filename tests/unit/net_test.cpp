#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/socket.h"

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

TEST(NetTest, TlsAvailabilityAndArgumentValidation) {
#ifdef _WIN32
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
#ifndef _WIN32
  handle = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_tls_connect("localhost", 443, 100, NRQ_TLS_TRUST_SYSTEM,
                            nullptr, 0, &handle, &detail),
            NRQ_NET_ERR_UNSUPPORTED);
  ASSERT_EQ(handle, nullptr);
#endif
}
