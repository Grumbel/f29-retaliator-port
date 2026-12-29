// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_view.hpp"
#include "pc/machine.hpp"

namespace {

class PcView final : public NativeView {
public:
  explicit PcView(pc::Machine& machine) : NativeView(machine), m_(machine) {}
  did::Guest guest() const override { return did::Guest(nullptr, 0); }

private:
  uint32_t shown_screen() const override { return 0; }
  std::array<uint32_t, 16> palette(size_t) const override { return m_.vga().palette(); }
  pc::Machine& m_;
};

}  // namespace

std::unique_ptr<NativeView> make_pc_view(Computer& machine) {
  return std::make_unique<PcView>(dynamic_cast<pc::Machine&>(machine));
}
