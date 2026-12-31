// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// 8250/16450 UART behavior (probe, TX/RX IRQs, OUT2 gate, loopback, TCP link).
#include "pc/uart.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int fail(const char* what) {
  std::fprintf(stderr, "uart_test: %s\n", what);
  return 1;
}

void init_9600_8n1(pc::Uart& u) {
  const uint16_t b = u.base_port();
  u.out(uint16_t(b + 3), 0x80);  // DLAB = 1
  u.out(b, 0x0C);                // DLL = 12 (9600 baud)
  u.out(uint16_t(b + 1), 0x00);  // DLM = 0
  u.out(uint16_t(b + 3), 0x03);  // 8N1, DLAB = 0
  u.out(uint16_t(b + 4), 0x0B);  // DTR | RTS | OUT2
  u.out(uint16_t(b + 1), 0x07);  // ERBFI | ETBEI | ELSI
}

}  // namespace

int main() {
  // Disabled UART claims no ports.
  pc::Uart disabled;
  if (disabled.enabled() || disabled.handles(0x3F8) || disabled.handles(0x2F8))
    return fail("disabled UART handled a port");

  // Port base / IRQ mapping.
  if (pc::Uart::port_base(1) != 0x3F8 || pc::Uart::port_irq(1) != 4) return fail("COM1 mapping");
  if (pc::Uart::port_base(2) != 0x2F8 || pc::Uart::port_irq(2) != 3) return fail("COM2 mapping");
  if (pc::Uart::port_base(3) != 0x3E8 || pc::Uart::port_irq(3) != 4) return fail("COM3 mapping");
  if (pc::Uart::port_base(4) != 0x2E8 || pc::Uart::port_irq(4) != 3) return fail("COM4 mapping");

  // F-29 presence probe (DLAB + 0xAA loopback).
  pc::Uart u;
  u.configure(3);
  if (!u.handles(0x3E8) || !u.handles(0x3EF) || u.handles(0x3F8)) return fail("COM3 address range");
  u.out(0x3EB, 0x80);
  u.out(0x3E8, 0xAA);
  if (u.in(0x3E8) != 0xAA) return fail("DLAB 0xAA probe failed");

  // OUT2 gates interrupts; enabling ETBEI while THR empty raises THRE IRQ.
  u.out(0x3EB, 0x03);
  u.out(0x3E9, 0x02);  // ETBEI
  if (u.irq_asserted()) return fail("IRQ asserted without OUT2");
  u.out(0x3EC, 0x08);  // OUT2
  if (!u.irq_asserted()) return fail("THRE IRQ not raised when ETBEI enabled");
  if (u.in(0x3EA) != 0x02) return fail("IIR did not report THRE");
  if (u.irq_asserted()) return fail("reading IIR did not clear THRE");

  // Loopback exchange of F-29 handshake escape + 48-byte packet.
  auto pair = pc::LoopbackPair::create();
  pc::Uart a, b;
  a.configure(1);
  b.configure(3);
  a.set_link(std::move(pair.a));
  b.set_link(std::move(pair.b));
  init_9600_8n1(a);
  init_9600_8n1(b);
  (void)a.in(0x3FA);  // clear initial THRE
  (void)b.in(0x3EA);

  std::vector<uint8_t> sent = {0xAC, 0x1D, 0x1E, 0x5C};
  for (int i = 0; i < 48; ++i) sent.push_back(uint8_t(i ^ 0xA5));
  std::vector<uint8_t> got;

  size_t tx = 0;
  // Kickstart first byte just like 0810:cbd1.
  a.out(a.base_port(), sent[tx++]);
  if ((a.in(uint16_t(a.base_port() + 5)) & 0x20) != 0) return fail("THRE stayed set right after THR write");

  for (int step = 0; step < 2000 && got.size() < sent.size(); ++step) {
    a.advance(100.0);
    b.advance(100.0);
    while (a.irq_asserted()) {
      const uint8_t iir = a.in(uint16_t(a.base_port() + 2));
      if (iir & 1) break;
      if ((iir & 6) == 2 && tx < sent.size()) a.out(a.base_port(), sent[tx++]);
    }
    while (b.irq_asserted()) {
      const uint8_t iir = b.in(uint16_t(b.base_port() + 2));
      if (iir & 1) break;
      if ((iir & 6) == 4) got.push_back(b.in(b.base_port()));
    }
  }
  if (got != sent) return fail("loopback bytes did not match");

  // Savestate serialization round-trip.
  u.out(0x3EB, 0x03);
  u.out(0x3EF, 0x5A);
  State out_s;
  u.serialize(out_s);
  u.out(0x3EF, 0x00);
  State in_s(out_s.take());
  u.serialize(in_s);
  if (!in_s.complete() || u.in(0x3EF) != 0x5A) return fail("serialize round-trip failed");

  // Endpoint parsing.
  std::string host;
  uint16_t port = 0;
  if (!pc::TcpSerialLink::parse_endpoint("5000", true, host, port) || !host.empty() || port != 5000)
    return fail("parse port-only");
  if (pc::TcpSerialLink::parse_endpoint("5000", false, host, port))
    return fail("connect accepted port-only");
  if (!pc::TcpSerialLink::parse_endpoint("127.0.0.1:4321", false, host, port) || host != "127.0.0.1" || port != 4321)
    return fail("parse IPv4:port");
  if (!pc::TcpSerialLink::parse_endpoint("[::1]:9999", false, host, port) || host != "::1" || port != 9999)
    return fail("parse IPv6:port");
  if (pc::TcpSerialLink::parse_endpoint("bad:99999", false, host, port))
    return fail("accepted invalid port");

#ifndef __EMSCRIPTEN__
  // TCP listen/connect round-trip on localhost ephemeral port.
  std::string err;
  auto server = pc::TcpSerialLink::listen("127.0.0.1:0", err);
  if (!server) return fail(err.c_str());
  auto client = pc::TcpSerialLink::connect("127.0.0.1:" + std::to_string(server->local_port()), err);
  if (!client) return fail(err.c_str());
  for (int i = 0; i < 100 && (!server->connected() || !client->connected()); ++i) {
    server->poll();
    client->poll();
  }
  if (!server->connected() || !client->connected()) return fail("TCP loopback failed to connect");

  const std::vector<uint8_t> msg = {0xAC, 0x1D, 0x1E, 0x4D, 'H', 'I', 0x0D};
  for (uint8_t byte : msg) if (!client->send(byte)) return fail("TCP send failed");
  std::vector<uint8_t> received;
  for (int i = 0; i < 200 && received.size() < msg.size(); ++i) {
    client->poll();
    server->poll();
    uint8_t ch = 0;
    while (server->recv(ch)) received.push_back(ch);
  }
  if (received != msg) return fail("TCP loopback bytes did not match");
#endif
  return 0;
}
