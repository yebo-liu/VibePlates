/**
 * Copyright (C) 2026 The University of Sydney, Australia
 *
 * This file is part of GPlates.
 *
 * GPlates is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License, version 2, as published by
 * the Free Software Foundation.
 *
 * GPlates is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "MacOSWindowUtils.h"

#include <QWidget>
#include <QWindow>

// Import only the specific Cocoa headers we need rather than the AppKit umbrella
// header. The umbrella drags in CoreVideo which fails to compile under the
// current SDK + compiler combination because CGL types aren't pre-imported.
#import <AppKit/NSWindow.h>
#import <AppKit/NSView.h>
#import <AppKit/NSRunningApplication.h>


void
GPlatesGui::MacOSWindowUtils::exclude_from_window_cycle(
		QWidget *widget)
{
	if (!widget)
	{
		return;
	}

	// On Qt for macOS, QWidget::winId() returns an NSView*. Get its NSWindow
	// and union NSWindowCollectionBehaviorIgnoresCycle into the existing flags.
	WId wid = widget->winId();
	if (!wid)
	{
		return;
	}
	NSView *view = reinterpret_cast<NSView *>(wid);
	NSWindow *window = [view window];
	if (!window)
	{
		return;
	}
	NSWindowCollectionBehavior cb = [window collectionBehavior];
	cb |= NSWindowCollectionBehaviorIgnoresCycle;
	[window setCollectionBehavior:cb];
}


bool
GPlatesGui::MacOSWindowUtils::activate_process_by_pid(
		qint64 pid)
{
	NSRunningApplication *app =
			[NSRunningApplication runningApplicationWithProcessIdentifier:static_cast<pid_t>(pid)];
	if (app == nil)
	{
		return false;
	}
	return [app activateWithOptions:(NSApplicationActivateAllWindows |
				NSApplicationActivateIgnoringOtherApps)];
}
