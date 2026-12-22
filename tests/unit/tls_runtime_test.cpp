#include "test_harness.h"

#if defined(__linux__)

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <netinet/in.h>
#include <thread>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/ssl.h>

#include "nirqoba/runtime/net.h"

namespace {

std::string cert_fixture(const char* name) {
  const std::string path = std::string(NIRQOBA_TEST_SOURCE_DIR) +
                           "/tests/integration/fixtures/networking/certs/" +
                           name;
  std::ifstream input(path, std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

// Minimal loopback OpenSSL server used to exercise Linux runtime behaviour
// without external processes or ports.
class TlsRuntimeServer {
 public:
  enum class Behavior { kHold, kEchoCloseNotify };

  TlsRuntimeServer(const char* cert_name, const char* key_name,
                   Behavior behavior)
      : behavior_(behavior) {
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
    ASSERT_EQ(SSL_CTX_use_PrivateKey_file(context_, key_file.c_str(),
                                          SSL_FILETYPE_PEM),
              1);
    ASSERT_EQ(SSL_CTX_check_private_key(context_), 1);
    thread_ = std::thread([this] { run(); });
  }

  ~TlsRuntimeServer() { stop(); }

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
        if (behavior_ == Behavior::kEchoCloseNotify) {
          char request[4]{};
          int got = 0;
          while (got < 4) {
            const int chunk = SSL_read(ssl, request + got, 4 - got);
            if (chunk <= 0) break;
            got += chunk;
          }
          if (got == 4) {
            SSL_write(ssl, "pong", 4);
            SSL_shutdown(ssl);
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
};

void* connect_with_custom_ca(uint16_t port, const std::string& ca_pem) {
  void* handle = nullptr;
  int32_t detail = 0;
  const int32_t status = nrq_tls_connect(
      "localhost", port, 3000, NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
      static_cast<int64_t>(ca_pem.size()), &handle, &detail);
  ASSERT_EQ(status, NRQ_NET_OK);
  ASSERT_NE(handle, nullptr);
  return handle;
}

}  // namespace

TEST(TlsRuntimeTest, ZeroLengthIoRequiresLiveHandle) {
  const std::string ca_pem = cert_fixture("test_ca.pem");
  ASSERT_TRUE(!ca_pem.empty());
  TlsRuntimeServer server("server.pem", "server.key",
                          TlsRuntimeServer::Behavior::kHold);
  void* handle = connect_with_custom_ca(server.port(), ca_pem);

  int32_t count = -1;
  int32_t detail = -1;
  ASSERT_EQ(nrq_tls_read(handle, nullptr, 0, 100, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);
  ASSERT_EQ(nrq_tls_write(handle, nullptr, 0, 100, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);

  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);

  // A zero-length operation on a closed or stale handle still reports Closed,
  // matching the Windows backend.
  count = 7;
  ASSERT_EQ(nrq_tls_read(handle, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(count, 0);
  ASSERT_EQ(nrq_tls_write(handle, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(count, 0);
  void* stale = reinterpret_cast<void*>(0xdeadbeef);
  ASSERT_EQ(nrq_tls_read(stale, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);
  ASSERT_EQ(nrq_tls_write(stale, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_CLOSED);

  ASSERT_EQ(nrq_tls_read(handle, nullptr, -1, 100, &count, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_tls_write(handle, nullptr, -1, 100, &count, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_tls_read(nullptr, nullptr, 0, 100, &count, &detail),
            NRQ_NET_ERR_INVALID);
  ASSERT_EQ(nrq_tls_close(nullptr), NRQ_NET_ERR_INVALID);
  server.stop();
}

TEST(TlsRuntimeTest, CleanCloseNotifyProducesStableEof) {
  const std::string ca_pem = cert_fixture("test_ca.pem");
  ASSERT_TRUE(!ca_pem.empty());
  TlsRuntimeServer server("server.pem", "server.key",
                          TlsRuntimeServer::Behavior::kEchoCloseNotify);
  void* handle = connect_with_custom_ca(server.port(), ca_pem);

  int32_t count = 0;
  int32_t detail = 0;
  ASSERT_EQ(nrq_tls_write(handle, "ping", 4, 2000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);

  char buffer[16]{};
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 3000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 4);
  ASSERT_EQ(std::memcmp(buffer, "pong", 4), 0);

  // The peer's close_notify is a clean EOF and remains EOF on later reads
  // instead of turning into a reset or TLS I/O error.
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 2000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);
  ASSERT_EQ(nrq_tls_read(handle, buffer, sizeof(buffer), 2000, &count, &detail),
            NRQ_NET_OK);
  ASSERT_EQ(count, 0);
  ASSERT_EQ(nrq_tls_close(handle), NRQ_NET_OK);
  server.stop();
}

TEST(TlsRuntimeTest, FailedOperationsDrainOpenSslErrorQueue) {
  const std::string ca_pem = cert_fixture("test_ca.pem");
  ASSERT_TRUE(!ca_pem.empty());

  // Malformed custom CA material fails verification and leaves no stale error.
  ERR_clear_error();
  void* handle = reinterpret_cast<void*>(1);
  int32_t detail = 0;
  const char invalid_ca[] = "not a certificate";
  ASSERT_EQ(nrq_tls_connect("127.0.0.1", 1, 100,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, invalid_ca,
                            static_cast<int64_t>(sizeof(invalid_ca) - 1),
                            &handle, &detail),
            NRQ_NET_ERR_TLS_VERIFY);
  ASSERT_EQ(handle, nullptr);
  ASSERT_TRUE(detail != 0);
  ASSERT_EQ(ERR_peek_error(), 0UL);

  // Hostname verification failure is reported with a nonzero detail and does
  // not leave the OpenSSL error queue populated for the caller.
  TlsRuntimeServer server("wrong_host.pem", "wrong_host.key",
                          TlsRuntimeServer::Behavior::kHold);
  handle = reinterpret_cast<void*>(1);
  detail = 0;
  ERR_clear_error();
  ASSERT_EQ(nrq_tls_connect("localhost", server.port(), 3000,
                            NRQ_TLS_TRUST_CUSTOM_ONLY, ca_pem.data(),
                            static_cast<int64_t>(ca_pem.size()), &handle,
                            &detail),
            NRQ_NET_ERR_TLS_VERIFY);
  ASSERT_EQ(handle, nullptr);
  ASSERT_TRUE(detail != 0);
  ASSERT_EQ(ERR_peek_error(), 0UL);
  server.stop();
}

#endif  // __linux__
