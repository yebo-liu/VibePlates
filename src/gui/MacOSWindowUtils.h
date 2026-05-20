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

#ifndef GPLATES_GUI_MACOSWINDOWUTILS_H
#define GPLATES_GUI_MACOSWINDOWUTILS_H

#include <QtGlobal>

class QWidget;


namespace GPlatesGui
{
	namespace MacOSWindowUtils
	{
		/**
		 * Set NSWindowCollectionBehaviorIgnoresCycle on the underlying NSWindow
		 * of @a widget so that macOS Cmd+` ("cycle through windows of the
		 * frontmost application") skips this window. Must be called AFTER the
		 * widget has been shown at least once, otherwise the NSWindow may not
		 * yet exist. No-op on non-macOS.
		 */
		void
		exclude_from_window_cycle(
				QWidget *widget);

		/**
		 * Bring the process with the given PID to the foreground (raise + focus
		 * its main window). Uses Cocoa NSRunningApplication on macOS — much
		 * faster than shelling out to osascript (~10 ms vs ~500 ms). Returns
		 * false on non-macOS or if no running process with that PID exists.
		 */
		bool
		activate_process_by_pid(
				qint64 pid);
	}
}

#endif // GPLATES_GUI_MACOSWINDOWUTILS_H
