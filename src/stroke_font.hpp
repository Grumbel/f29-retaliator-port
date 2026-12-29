// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The font of the port's menu and help: squared letters with cut corners, in the
// manner of the game's displays, but drawn for this port. They are strokes, so
// they are sharp at any size.
#pragma once

#include <string_view>

namespace stroke_font {

// Capitals are 12 units high. Small letters begin at 4, descenders end at 16.
constexpr int CAP = 12, DESCENT = 4, GAP = 4, SPACE = 6;

// ASCII 33..126. Each word is a line through points of two digits, x and y, in
// units from the top left; A to G are 10 to 16.
constexpr std::string_view GLYPHS[94] = {
    "4048 4B4C", "2024 6064", "301C 705C 0484 0888", "82602002042666888A6C2C0A 404C",  // ! " # $
    "800C 1030331310 59797C5C59", "8C24223050626307 0A07 0A2C5C88", "2023", "40222A4C",  // % & ' (
    "20424A2C", "4248 1377 1773", "4349 1676", "3B3C2E", "1676", "2B2C", "701C",         // ) * + , - . /
    "2060828A6C2C0A0220", "22404C 1C7C", "02206082840A0C8C",                             // 0 1 2
    "022060828466 2666 66888A6C2C0A", "6C600888", "80000565878A6C2C0A",                  // 3 4 5
    "826020020A2C6C8A876505", "0080823C", "2060828466888A6C2C0A0826040220 2666",         // 6 7 8
    "0A2C6C8A82602002052787", "2526 2B2C", "3536 3B3C2E", "72167A", "1575 1979",         // 9 : ; < =
    "12761A", "02206082844748 4B4C", "7C2C0A022060828838345458",                         // > ? @
    "0C022060828C 0787", "0C0060828466 0666888A6C0C", "826020020A2C6C8A",                // A B C
    "0060828A6C0C00", "80000C8C 0666", "80000C 0666", "826020020A2C6C8A8747",            // D E F G
    "000C 808C 0686", "202C", "808A6C2C0A08", "000C 80268C 0626", "000C8C",              // H I J K L
    "0C0045808C", "0C008C80", "2060828A6C2C0A0220", "0C006082856707",                    // M N O P
    "2060828A6C2C0A0220 588C", "0C006082856707 478C", "82602002042666888A6C2C0A",        // Q R S
    "0080 404C", "000A2C6C8A80", "004C80", "000C478C80", "008C 800C", "004680 464C",     // T U V W X Y
    "00800C8C", "40202C4C", "107C", "20404C2C", "144074", "0E8E", "2042",                // Z [ \ ] ^ _ `
    "1454767C2C0A2878", "000C5C7A765404", "6424060A2C6C", "707C2C0A062474",              // a b c d
    "0878765424060A2C6C", "5040222C 0454", "7C2C0A0624747E5G1G", "000C 0454767C",        // e f g h
    "242C 2021", "444E2G1G 4041", "000C 64286C 0828", "202A4C",                          // i j k l
    "0C0484A6AC 545C", "0C0454767C", "2454767A5C2C0A0624", "0G0454767A5C0C",             // m n o p
    "7G7424060A2C7C", "0C04 062454", "64240628587A5C0C", "202A4C5C 0454",                // q r s t
    "040A2C7C74", "043C64", "042C568CA4", "047C 740C", "040A2C7C 747E5G1G", "04740C7C",  // u v w x y z
    "5032351637 373A5C", "202E", "1032355637 373A1C", "0725456785",                      // { | } ~
};

constexpr int digit(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }

constexpr std::string_view glyph(char c) { return GLYPHS[(c > 32 && c < 127 ? c : '?') - 33]; }

struct Extent { int left, right; };

// Without the space beside it. Digits are all as wide as each other.
constexpr Extent extent(char c) {
  if (c == ' ') return {0, SPACE};
  if (c >= '0' && c <= '9') return {0, 8};
  Extent e{99, 0};
  const std::string_view g = glyph(c);
  for (size_t i = 0; i + 1 < g.size(); i += g[i] == ' ' ? 1 : 2) {
    if (g[i] == ' ') continue;
    const int x = digit(g[i]);
    if (x < e.left) e.left = x;
    if (x > e.right) e.right = x;
  }
  return e;
}

}  // namespace stroke_font
