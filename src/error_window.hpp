// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

// Shows why the port cannot start in a window of its own, until the user closes
// it: stderr is out of sight on Windows and handhelds.
void show_error_window(const std::string& message, int width, int height, bool fullscreen);
