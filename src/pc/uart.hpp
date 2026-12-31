// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Minimal 8250/16450 UART for the DOS version's Head to Head mode, with a
// non-blocking byte-stream transport (TCP null-modem or in-memory loopback).
#pragma once

#include "state.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>

namespace pc {

// Non-blocking byte stream attached to the emulated COM port.
class SerialLink {
public:
  virtual ~SerialLink() = default;
  virtual void poll() {}
  virtual bool connected() const = 0;
  virtual bool send(uint8_t byte) = 0;
  virtual bool recv(uint8_t& byte) = 0;
};

// Cross-connected pair of in-memory links for deterministic tests.
struct LoopbackPair {
  std::unique_ptr<SerialLink> a;
  std::unique_ptr<SerialLink> b;
  static LoopbackPair create();
};

// Non-blocking TCP null-modem transport (Linux, Windows, R36S; stub on WASM).
class TcpSerialLink final : public SerialLink {
public:
  ~TcpSerialLink() override;

  TcpSerialLink(const TcpSerialLink&) = delete;
  TcpSerialLink& operator=(const TcpSerialLink&) = delete;

  // spec is "PORT" or "HOST:PORT" for listen, "HOST:PORT" for connect.
  static std::unique_ptr<TcpSerialLink> listen(const std::string& spec, std::string& error);
  static std::unique_ptr<TcpSerialLink> connect(const std::string& spec, std::string& error);
  static bool parse_endpoint(const std::string& spec, bool allow_port_only, std::string& host, uint16_t& port);

  // Bound listening port (useful when listening on port 0).
  uint16_t local_port() const { return local_port_; }

  void poll() override;
  bool connected() const override { return connected_; }
  bool send(uint8_t byte) override;
  bool recv(uint8_t& byte) override;

private:
  TcpSerialLink() = default;
  void close_peer();
  void close_listener();

  intptr_t listen_fd_ = -1;
  intptr_t peer_fd_ = -1;
  uint16_t local_port_ = 0;
  bool connecting_ = false;
  bool connected_ = false;
  std::deque<uint8_t> tx_queue_;
  std::deque<uint8_t> rx_queue_;
};

// Single 8250/16450 UART mapped to COM1..COM4.
class Uart {
public:
  // 0 = disabled, 1 = COM1 (3F8/IRQ4), 2 = COM2 (2F8/IRQ3),
  // 3 = COM3 (3E8/IRQ4), 4 = COM4 (2E8/IRQ3).
  void configure(int com_port);
  int com_port() const { return com_port_; }
  uint16_t base_port() const { return base_; }
  int irq() const { return irq_; }
  bool enabled() const { return com_port_ >= 1 && com_port_ <= 4; }
  bool handles(uint16_t port) const { return enabled() && port >= base_ && port < base_ + 8; }

  void set_link(std::unique_ptr<SerialLink> link) { link_ = std::move(link); }
  SerialLink* link() const { return link_.get(); }

  uint8_t in(uint16_t port);
  void out(uint16_t port, uint8_t v);
  // Advances shift timing by `us` microseconds and polls the attached link.
  void advance(double us);
  bool irq_asserted() const;

  void serialize(State& s);

  static uint16_t port_base(int com_port);
  static int port_irq(int com_port);

private:
  double byte_time_us() const;
  bool dlab() const { return (lcr_ & 0x80) != 0; }
  bool modem_status_changed() const;
  void refresh_modem_status();

  int com_port_ = 0;
  uint16_t base_ = 0;
  int irq_ = -1;
  std::unique_ptr<SerialLink> link_;

  uint8_t dll_ = 12;  // 9600 baud default
  uint8_t dlm_ = 0;
  uint8_t ier_ = 0;
  uint8_t lcr_ = 0x03;  // 8N1
  uint8_t mcr_ = 0;
  uint8_t scr_ = 0;
  uint8_t rbr_ = 0;
  uint8_t msr_ = 0;

  bool rx_ready_ = false;
  bool thr_empty_ = true;
  bool thre_pending_ = false;
  bool ms_pending_ = false;
  bool tx_active_ = false;
  double tx_timer_us_ = 0;
  double rx_timer_us_ = 0;
  bool last_connected_ = false;
};

}  // namespace pc
