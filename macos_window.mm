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
#include "macos_window.h"
#import <AppKit/AppKit.h>
#include <QWidget>

static NSWindow *nativeWindow(QWidget *window) {
    if (!window || !window->windowHandle())
        return nil;
    // On macOS, QWidget::winId() is the native NSView pointer.
    NSView *view = reinterpret_cast<NSView *>(window->winId());
    return [view window];
}

void MacWindow::prepare(QWidget *window) {
    NSWindow *ns = nativeWindow(window);
    if (!ns)
        return;
    // Qt's borderless window supports our custom-painted title bar, but these
    // style bits allow the standard zoom/minimize/resize machinery to work.
    ns.styleMask |= NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
                    NSWindowStyleMaskResizable;
    ns.releasedWhenClosed = NO;
}

void MacWindow::sendToBack(QWidget *window) {
    NSWindow *ns = nativeWindow(window);
    if (!ns)
        return;
    // orderBack: alone only reorders within this application. Normal-level
    // windows of the active app are always drawn above inactive apps, so use a
    // level just below normal and deactivate the app. Activating or clicking
    // the window restores NSNormalWindowLevel again.
    ns.level = NSNormalWindowLevel - 1;
    [ns orderBack:nil];
    [NSApp deactivate];
}

void MacWindow::restoreLevel(QWidget *window) {
    NSWindow *ns = nativeWindow(window);
    if (!ns)
        return;
    if (ns.level != NSNormalWindowLevel) {
        ns.level = NSNormalWindowLevel;
        [ns orderFront:nil];
    }
}
