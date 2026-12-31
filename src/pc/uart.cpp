// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pc/uart.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace pc {

namespace {

// ---- Loopback ----------------------------------------------------------------

struct LoopbackQueue {
  std::deque<uint8_t> a_to_b;
  std::deque<uint8_t> b_to_a;
};

class LoopbackEnd final : public SerialLink {
public:
  LoopbackEnd(std::shared_ptr<LoopbackQueue> q, bool is_a) : q_(std::move(q)), is_a_(is_a) {}
  bool connected() const override { return true; }
  bool send(uint8_t byte) override {
    auto& out = is_a_ ? q_->a_to_b : q_->b_to_a;
    if (out.size() >= 4096) return false;
    out.push_back(byte);
    return true;
  }
  bool recv(uint8_t& byte) override {
    auto& in = is_a_ ? q_->b_to_a : q_->a_to_b;
    if (in.empty()) return false;
    byte = in.front();
    in.pop_front();
    return true;
  }
private:
  std::shared_ptr<LoopbackQueue> q_;
  bool is_a_;
};

// ---- Socket helpers ----------------------------------------------------------

#ifndef __EMSCRIPTEN__

#ifdef _WIN32
using sock_t = SOCKET;
constexpr sock_t BAD_SOCK = INVALID_SOCKET;
void close_sock(sock_t s) { closesocket(s); }
bool sock_would_block() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
bool sock_in_progress() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
std::string last_sock_err() { return "WinSock error " + std::to_string(WSAGetLastError()); }
bool init_sockets() {
  static const bool ok = [] {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
  }();
  return ok;
}
void set_nonblocking(sock_t s) {
  u_long mode = 1;
  ioctlsocket(s, FIONBIO, &mode);
}
void set_nodelay(sock_t s) {
  const BOOL yes = TRUE;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof yes);
}
void set_reuseaddr(sock_t s) {
  const BOOL yes = TRUE;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof yes);
}
#else
using sock_t = int;
constexpr sock_t BAD_SOCK = -1;
void close_sock(sock_t s) { ::close(s); }
bool sock_would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }
bool sock_in_progress() { return errno == EINPROGRESS; }
std::string last_sock_err() { return std::strerror(errno); }
bool init_sockets() { return true; }
void set_nonblocking(sock_t s) {
  const int flags = ::fcntl(s, F_GETFL, 0);
  if (flags >= 0) ::fcntl(s, F_SETFL, flags | O_NONBLOCK);
}
void set_nodelay(sock_t s) {
  const int yes = 1;
  ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
}
void set_reuseaddr(sock_t s) {
  const int yes = 1;
  ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
}
#endif

sock_t from_handle(intptr_t h) { return static_cast<sock_t>(h); }
intptr_t to_handle(sock_t s) { return static_cast<intptr_t>(s); }

bool has_handle(intptr_t h) { return h != -1; }

#endif  // !__EMSCRIPTEN__

constexpr size_t MAX_TCP_QUEUE = 4096;

}  // namespace

// ---- LoopbackPair ------------------------------------------------------------

LoopbackPair LoopbackPair::create() {
  auto q = std::make_shared<LoopbackQueue>();
  return {std::make_unique<LoopbackEnd>(q, true), std::make_unique<LoopbackEnd>(q, false)};
}

// ---- TcpSerialLink -----------------------------------------------------------

bool TcpSerialLink::parse_endpoint(const std::string& spec, bool allow_port_only, std::string& host, uint16_t& port) {
  if (spec.empty()) return false;
  std::string port_str;
  if (spec.front() == '[') {
    const size_t close = spec.find(']');
    if (close == std::string::npos || close + 2 > spec.size() || spec[close + 1] != ':') return false;
    host = spec.substr(1, close - 1);
    port_str = spec.substr(close + 2);
  } else {
    const size_t colon = spec.rfind(':');
    if (colon == std::string::npos) {
      if (!allow_port_only) return false;
      host.clear();
      port_str = spec;
    } else {
      host = spec.substr(0, colon);
      port_str = spec.substr(colon + 1);
    }
  }
  if (port_str.empty()) return false;
  char* end = nullptr;
  const long p = std::strtol(port_str.c_str(), &end, 10);
  const long min_port = allow_port_only ? 0 : 1;
  if (*end != '\0' || p < min_port || p > 65535) return false;
  port = uint16_t(p);
  return allow_port_only || !host.empty();
}

TcpSerialLink::~TcpSerialLink() {
  close_peer();
  close_listener();
}

void TcpSerialLink::close_peer() {
#ifndef __EMSCRIPTEN__
  if (has_handle(peer_fd_)) {
    close_sock(from_handle(peer_fd_));
    peer_fd_ = -1;
  }
#endif
  connecting_ = false;
  connected_ = false;
  tx_queue_.clear();
}

void TcpSerialLink::close_listener() {
#ifndef __EMSCRIPTEN__
  if (has_handle(listen_fd_)) {
    close_sock(from_handle(listen_fd_));
    listen_fd_ = -1;
  }
#endif
}

std::unique_ptr<TcpSerialLink> TcpSerialLink::listen(const std::string& spec, std::string& error) {
#ifdef __EMSCRIPTEN__
  (void)spec;
  error = "TCP serial links are not supported in the browser build";
  return nullptr;
#else
  std::string host;
  uint16_t port = 0;
  if (!parse_endpoint(spec, true, host, port)) {
    error = "expected PORT or HOST:PORT, got '" + spec + "'";
    return nullptr;
  }
  if (!init_sockets()) {
    error = "could not initialize sockets";
    return nullptr;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  const std::string port_str = std::to_string(port);
  addrinfo* res = nullptr;
  const int gai = getaddrinfo(host.empty() ? "0.0.0.0" : host.c_str(), port_str.c_str(), &hints, &res);
  if (gai != 0) {
    error = std::string("resolve failed: ") + gai_strerror(gai);
    return nullptr;
  }
  sock_t fd = BAD_SOCK;
  for (addrinfo* p = res; p; p = p->ai_next) {
    fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd == BAD_SOCK) continue;
    set_reuseaddr(fd);
    if (bind(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen)) == 0 && ::listen(fd, 1) == 0) break;
    close_sock(fd);
    fd = BAD_SOCK;
  }
  freeaddrinfo(res);
  if (fd == BAD_SOCK) {
    error = "could not listen on " + spec + ": " + last_sock_err();
    return nullptr;
  }
  set_nonblocking(fd);
  sockaddr_storage addr{};
  socklen_t len = sizeof addr;
  uint16_t bound_port = port;
  if (getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
    if (addr.ss_family == AF_INET) bound_port = ntohs(reinterpret_cast<sockaddr_in*>(&addr)->sin_port);
    else if (addr.ss_family == AF_INET6) bound_port = ntohs(reinterpret_cast<sockaddr_in6*>(&addr)->sin6_port);
  }
  auto link = std::unique_ptr<TcpSerialLink>(new TcpSerialLink());
  link->listen_fd_ = to_handle(fd);
  link->local_port_ = bound_port;
  std::fprintf(stderr, "serial: listening on %s:%u\n", host.empty() ? "0.0.0.0" : host.c_str(), bound_port);
  return link;
#endif
}

std::unique_ptr<TcpSerialLink> TcpSerialLink::connect(const std::string& spec, std::string& error) {
#ifdef __EMSCRIPTEN__
  (void)spec;
  error = "TCP serial links are not supported in the browser build";
  return nullptr;
#else
  std::string host;
  uint16_t port = 0;
  if (!parse_endpoint(spec, false, host, port)) {
    error = "expected HOST:PORT, got '" + spec + "'";
    return nullptr;
  }
  if (!init_sockets()) {
    error = "could not initialize sockets";
    return nullptr;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  const std::string port_str = std::to_string(port);
  addrinfo* res = nullptr;
  const int gai = getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
  if (gai != 0) {
    error = std::string("resolve failed: ") + gai_strerror(gai);
    return nullptr;
  }
  sock_t fd = BAD_SOCK;
  bool connected = false;
  bool connecting = false;
  for (addrinfo* p = res; p; p = p->ai_next) {
    fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd == BAD_SOCK) continue;
    set_nonblocking(fd);
    set_nodelay(fd);
    const int rc = ::connect(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen));
    if (rc == 0) {
      connected = true;
      break;
    }
    if (sock_in_progress()) {
      connecting = true;
      break;
    }
    close_sock(fd);
    fd = BAD_SOCK;
  }
  freeaddrinfo(res);
  if (fd == BAD_SOCK) {
    error = "could not connect to " + spec + ": " + last_sock_err();
    return nullptr;
  }
  auto link = std::unique_ptr<TcpSerialLink>(new TcpSerialLink());
  link->peer_fd_ = to_handle(fd);
  link->connected_ = connected;
  link->connecting_ = connecting;
  if (connected) std::fprintf(stderr, "serial: connected to %s:%u\n", host.c_str(), port);
  else std::fprintf(stderr, "serial: connecting to %s:%u\n", host.c_str(), port);
  return link;
#endif
}

void TcpSerialLink::poll() {
#ifndef __EMSCRIPTEN__
  if (!has_handle(peer_fd_) && has_handle(listen_fd_)) {
    sock_t cfd = accept(from_handle(listen_fd_), nullptr, nullptr);
    if (cfd != BAD_SOCK) {
      set_nonblocking(cfd);
      set_nodelay(cfd);
      peer_fd_ = to_handle(cfd);
      connected_ = true;
      connecting_ = false;
      std::fprintf(stderr, "serial: peer connected on port %u\n", local_port_);
    }
  }
  if (!has_handle(peer_fd_)) return;
  sock_t fd = from_handle(peer_fd_);
  if (connecting_) {
    fd_set wfds, efds;
    FD_ZERO(&wfds);
    FD_ZERO(&efds);
    FD_SET(fd, &wfds);
    FD_SET(fd, &efds);
    timeval tv{0, 0};
    const int ready = select(int(fd) + 1, nullptr, &wfds, &efds, &tv);
    if (ready > 0) {
      int err = 0;
      socklen_t len = sizeof err;
      if (getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) == 0 && err == 0) {
        connecting_ = false;
        connected_ = true;
        std::fprintf(stderr, "serial: connected\n");
      } else {
        std::fprintf(stderr, "serial: connection failed (%s)\n", err ? std::strerror(err) : "error");
        close_peer();
        return;
      }
    } else if (ready < 0) {
      close_peer();
      return;
    } else {
      return;
    }
  }
  if (!connected_) return;
  while (!tx_queue_.empty()) {
    uint8_t buf[256];
    const size_t n = std::min(sizeof buf, tx_queue_.size());
    for (size_t i = 0; i < n; ++i) buf[i] = tx_queue_[i];
    const auto sent = ::send(fd, reinterpret_cast<const char*>(buf), static_cast<int>(n),
#ifdef MSG_NOSIGNAL
                             MSG_NOSIGNAL
#else
                             0
#endif
    );
    if (sent > 0) {
      for (int i = 0; i < static_cast<int>(sent); ++i) tx_queue_.pop_front();
    } else if (sent < 0 && sock_would_block()) {
      break;
    } else {
      std::fprintf(stderr, "serial: peer disconnected\n");
      close_peer();
      return;
    }
  }
  while (rx_queue_.size() < MAX_TCP_QUEUE) {
    uint8_t buf[256];
    const size_t space = std::min(sizeof buf, MAX_TCP_QUEUE - rx_queue_.size());
    const auto got = ::recv(fd, reinterpret_cast<char*>(buf), static_cast<int>(space), 0);
    if (got > 0) {
      for (int i = 0; i < static_cast<int>(got); ++i) rx_queue_.push_back(buf[i]);
    } else if (got == 0) {
      std::fprintf(stderr, "serial: peer disconnected\n");
      close_peer();
      return;
    } else if (sock_would_block()) {
      break;
    } else {
      std::fprintf(stderr, "serial: receive error (%s)\n", last_sock_err().c_str());
      close_peer();
      return;
    }
  }
#endif
}

bool TcpSerialLink::send(uint8_t byte) {
  if (!connected_ || tx_queue_.size() >= MAX_TCP_QUEUE) return false;
  tx_queue_.push_back(byte);
  return true;
}

bool TcpSerialLink::recv(uint8_t& byte) {
  if (rx_queue_.empty()) return false;
  byte = rx_queue_.front();
  rx_queue_.pop_front();
  return true;
}

// ---- Uart --------------------------------------------------------------------

uint16_t Uart::port_base(int com_port) {
  switch (com_port) {
    case 1: return 0x3F8;
    case 2: return 0x2F8;
    case 3: return 0x3E8;
    case 4: return 0x2E8;
    default: return 0;
  }
}

int Uart::port_irq(int com_port) {
  switch (com_port) {
    case 1: case 3: return 4;
    case 2: case 4: return 3;
    default: return -1;
  }
}

void Uart::configure(int com_port) {
  com_port_ = (com_port >= 1 && com_port <= 4) ? com_port : 0;
  base_ = port_base(com_port_);
  irq_ = port_irq(com_port_);
  dll_ = 12;
  dlm_ = 0;
  ier_ = 0;
  lcr_ = 0x03;
  mcr_ = 0;
  scr_ = 0;
  rbr_ = 0;
  msr_ = 0;
  rx_ready_ = false;
  thr_empty_ = true;
  thre_pending_ = false;
  ms_pending_ = false;
  tx_active_ = false;
  tx_timer_us_ = 0;
  rx_timer_us_ = 0;
  last_connected_ = false;
}

double Uart::byte_time_us() const {
  const uint32_t divisor = std::max<uint32_t>(1, uint32_t(dlm_) << 8 | dll_);
  // 10 bit times per 8N1 byte at 115200 / divisor baud.
  return double(divisor) * 1e6 / 11520.0;
}

bool Uart::irq_asserted() const {
  if (!enabled() || !(mcr_ & 0x08)) return false;  // OUT2 gates the IRQ line
  return (rx_ready_ && (ier_ & 0x01)) || (thre_pending_ && (ier_ & 0x02)) || (ms_pending_ && (ier_ & 0x08));
}

void Uart::refresh_modem_status() {
  const bool now = link_ && link_->connected();
  if (now != last_connected_) {
    last_connected_ = now;
    // Delta CTS, DSR, and DCD bits.
    msr_ |= 0x0B;
    ms_pending_ = true;
  }
  msr_ = uint8_t((msr_ & 0x0F) | (now ? 0xB0 : 0x00));  // CTS | DSR | DCD
}

uint8_t Uart::in(uint16_t port) {
  switch (port - base_) {
    case 0:
      if (dlab()) return dll_;
      rx_ready_ = false;
      return rbr_;
    case 1:
      return dlab() ? dlm_ : ier_;
    case 2: {  // IIR (highest-priority pending interrupt)
      if (rx_ready_ && (ier_ & 0x01)) return 0x04;
      if (thre_pending_ && (ier_ & 0x02)) {
        thre_pending_ = false;  // cleared by reading IIR
        return 0x02;
      }
      if (ms_pending_ && (ier_ & 0x08)) return 0x00;
      return 0x01;
    }
    case 3: return lcr_;
    case 4: return mcr_;
    case 5: {  // LSR: DR (bit 0), THRE (bit 5), TEMT (bit 6)
      uint8_t v = 0;
      if (rx_ready_) v |= 0x01;
      if (thr_empty_) v |= 0x20;
      if (thr_empty_ && !tx_active_) v |= 0x40;
      return v;
    }
    case 6: {  // MSR: reading clears delta bits and modem-status IRQ
      refresh_modem_status();
      const uint8_t v = msr_;
      msr_ &= 0xF0;
      ms_pending_ = false;
      return v;
    }
    case 7: return scr_;
  }
  return 0xFF;
}

void Uart::out(uint16_t port, uint8_t v) {
  switch (port - base_) {
    case 0:
      if (dlab()) { dll_ = v; return; }
      thr_empty_ = false;
      thre_pending_ = false;
      tx_active_ = true;
      tx_timer_us_ = byte_time_us();
      if (link_) link_->send(v);
      return;
    case 1:
      if (dlab()) { dlm_ = v; return; }
      {
        const uint8_t prev = ier_;
        ier_ = uint8_t(v & 0x0F);
        // Enabling ETBEI while THR is already empty raises a THRE interrupt.
        if ((ier_ & 0x02) && !(prev & 0x02) && thr_empty_) thre_pending_ = true;
        if (!(ier_ & 0x02)) thre_pending_ = false;
        if (!(ier_ & 0x08)) ms_pending_ = false;
      }
      return;
    case 2: return;  // FCR ignored (16450 behavior)
    case 3: lcr_ = v; return;
    case 4: mcr_ = uint8_t(v & 0x1F); return;
    case 5: return;  // LSR is read-only
    case 6: return;  // MSR is read-only
    case 7: scr_ = v; return;
  }
}

void Uart::advance(double us) {
  if (!enabled()) return;
  if (link_) link_->poll();
  refresh_modem_status();
  if (tx_active_) {
    tx_timer_us_ -= us;
    if (tx_timer_us_ <= 0) {
      tx_active_ = false;
      thr_empty_ = true;
      if (ier_ & 0x02) thre_pending_ = true;
    }
  }
  if (rx_timer_us_ > 0) rx_timer_us_ -= us;
  if (!rx_ready_ && rx_timer_us_ <= 0 && link_) {
    uint8_t byte = 0;
    if (link_->recv(byte)) {
      rbr_ = byte;
      rx_ready_ = true;
      rx_timer_us_ = byte_time_us();
    }
  }
}

void Uart::serialize(State& s) {
  s(dll_, dlm_, ier_, lcr_, mcr_, scr_, rbr_, msr_);
  s(rx_ready_, thr_empty_, thre_pending_, ms_pending_, tx_active_, tx_timer_us_, rx_timer_us_, last_connected_);
}

}  // namespace pc
