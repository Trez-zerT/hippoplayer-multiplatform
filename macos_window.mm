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

@interface HippoOpenPanelDelegate : NSObject <NSOpenSavePanelDelegate> {
@public
    QString browsedDirectory;
}
@end

@implementation HippoOpenPanelDelegate
- (void)panel:(id)sender didChangeToDirectoryURL:(NSURL *)url {
    Q_UNUSED(sender);
    if (url.path)
        browsedDirectory = QString::fromUtf8(url.path.UTF8String);
}
@end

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

QStringList MacWindow::openFilesAndFolders(QWidget *parent, const QString &caption,
                                           const QString &directory, QString *viewedDirectory) {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.title = [NSString stringWithUTF8String:caption.toUtf8().constData()];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = YES;
    panel.resolvesAliases = YES;
    panel.treatsFilePackagesAsDirectories = NO;
    if (!directory.isEmpty()) {
        const QByteArray dir = directory.toUtf8();
        panel.directoryURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:dir.constData()]
                                        isDirectory:YES];
    }
    // Capture navigation, independently of the URL chosen when Open closes the panel.
    HippoOpenPanelDelegate *tracker = [[HippoOpenPanelDelegate alloc] init];
    if (panel.directoryURL.path)
        tracker->browsedDirectory = QString::fromUtf8(panel.directoryURL.path.UTF8String);
    panel.delegate = tracker;
    NSWindow *ns = nativeWindow(parent);
    if (ns)
        [ns makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    const NSModalResponse response = [panel runModal];
    if (viewedDirectory) {
        *viewedDirectory = tracker->browsedDirectory;
        if (viewedDirectory->isEmpty() && panel.directoryURL.path)
            *viewedDirectory = QString::fromUtf8(panel.directoryURL.path.UTF8String);
    }
    panel.delegate = nil;
#if !__has_feature(objc_arc)
    [tracker release];
#endif
    QStringList paths;
    if (response == NSModalResponseOK) {
        for (NSURL *url in panel.URLs) {
            NSString *path = url.path;
            if (path)
                paths << QString::fromUtf8(path.UTF8String);
        }
    }
    return paths;
}
