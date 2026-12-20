/*
 * HippoPlayer
 * Copyright (C) 2026 HippoPlayer contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
#pragma once
#include <QString>
#include <QStringList>

class QWidget;

namespace MacWindow {
// Native macOS open panel. Unlike Windows, NSOpenPanel can select files and
// folders together, and it exposes /Volumes and cloud storage locations.
QStringList openFilesAndFolders(QWidget *parent, const QString &caption,
                                const QString &directory, QString *viewedDirectory = nullptr);
// Ensure the borderless custom-drawn window still has the native style bits
// needed for zoom and window management.
void prepare(QWidget *window);
// Send the window behind normal windows of other applications. AppKit keeps
// an active application's windows above inactive applications, so the window
// is temporarily placed at a lower window level and the app is deactivated.
void sendToBack(QWidget *window);
// Restore the normal window level when the window is activated or clicked.
void restoreLevel(QWidget *window);
} // namespace MacWindow
