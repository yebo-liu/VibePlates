/* $Id$ */

/**
 * \file Used to override methods in QApplication.
 * $Revision$
 * $Date$
 * 
 * Copyright (C) 2009, 2011 The University of Sydney, Australia
 * Modified for VibePlates by Yebo Liu (Curtin University), 2026.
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

#ifndef GPLATES_GUI_GPLATESQAPPLICATION_H
#define GPLATES_GUI_GPLATESQAPPLICATION_H

#include <QApplication>


namespace GPlatesGui
{
	class GPlatesQApplication :
			public QApplication
	{
	public:
		GPlatesQApplication(
				int &_argc,
				char **_argv);

		/**
		 * This Qt method is overridden in order to catch any uncaught exceptions in
		 * the Qt event handling thread.
		 * Pops up a dialog informing user of uncaught exception, records exception's
		 * call stack trace from the location at which it was thrown and logs this
		 * information with the currently installed Qt message handler.
		 */
		virtual
		bool
		notify(
				QObject *,
				QEvent *);

		/**
		 * Calls the main-like function @a main_function and handles any
		 * uncaught exceptions.
		 * Pops up a dialog informing user of uncaught exception, records exception's
		 * call stack trace from the location at which it was thrown and logs this
		 * information with the currently installed Qt message handler.
		 */
		static
		int
		call_main(
				int (*main_function)(int, char* []),
				int argc,
				char* argv[]);

		/**
		 * Call once the main window has been fully constructed and displayed.
		 *
		 * Until then, macOS "open document" events (Finder double-click on a project file,
		 * or 'open file.gplatesproj') are queued rather than handled, because they can arrive
		 * while the application and main window are still being constructed. Any queued
		 * project is opened by this call.
		 */
		void
		set_main_window_ready();

		/**
		 * Installs a @a std::terminate handler that logs the in-flight exception before aborting.
		 *
		 * This is the counterpart to @a call_main and @a notify for exceptions that those two
		 * cannot catch. An exception thrown from a destructor, or from any function that is
		 * (explicitly or implicitly) 'noexcept', invokes 'std::terminate' *immediately* - the stack
		 * is never unwound and no handler is ever searched for. Without this, such a failure shows
		 * up as a bare OS crash with an empty log, and adding a try/catch around the offending code
		 * makes no difference at all.
		 *
		 * The handler logs the exception type, message and (for GPlatesGlobal::Exception) its call
		 * stack trace with the currently installed Qt message handler, then aborts. It does not pop
		 * up a dialog, since no unwinding has taken place and we may not be on the Qt event thread.
		 *
		 * Note: Install this as early as possible in 'main()'. Anything logged before the Qt message
		 * handler adds its log file handler goes to stderr only.
		 */
		static
		void
		install_terminate_handler();

	protected:

		virtual
		bool
		event(
				QEvent *ev);

	private:

		bool d_main_window_ready;

		//! Project file from an "open document" event that arrived before the main window was ready.
		QString d_pending_project_filename;
	};
}

#endif  // GPLATES_GUI_GPLATESQAPPLICATION_H
