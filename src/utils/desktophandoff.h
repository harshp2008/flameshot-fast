// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QString>

/// Handing things over to the desktop before a short-lived Flameshot process
/// exits: a clipboard that outlives it, and time for messages to get out.
namespace DesktopHandoff {

/// Puts text on the clipboard through `wl-copy` (Wayland), which keeps a
/// background process alive as clipboard owner. A Flameshot process that sets
/// the clipboard itself loses it when it exits on GNOME Wayland. Returns false
/// when wl-copy is unavailable (caller falls back to the Qt clipboard).
bool copyTextPersistent(const QString& text);

/// Spins the event loop for `ms` (lets D-Bus messages and the compositor
/// catch up without blocking the GUI thread)
void pause(int ms);

}
