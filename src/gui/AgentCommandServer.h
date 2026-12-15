/* $Id$ */

/**
 * \file
 * Per-instance file-based command channel for local automation.
 *
 * Opt-in: the channel is off unless "Allow AI Agents to Control This Window" (Window menu)
 * is checked. Its state is saved as the QSettings key "agent/command_channel_enabled"
 * (default false) and used by windows opened later; toggling it acts on this window at once.
 * While it is off the command directory below does not exist (nothing is watched or
 * consumed) and the InstanceRegistry entry says "agent_channel": false.
 *
 * While on, the GPlates process watches
 *   <AppDataLocation>/agent-commands/<PID>/command.json
 * (a sibling of the InstanceRegistry's "instances" directory). Local tooling
 * (eg, an AI agent driving GPlates for the user) discovers running instances
 * via the InstanceRegistry, writes a small JSON command file into the target
 * instance's directory, and reads the outcome back from result.json in the
 * same directory.
 *
 * Protocol (all files UTF-8 JSON; every path must be absolute):
 *
 *   command.json:  { "id": "<any string>", "command": "<name>", ...arguments... }
 *
 *     info                                   state: files, layers, trees, project, view, links
 *     save_project_manifest {"path", "make_current"?}
 *     load_project_manifest {"path"}
 *     set_time      {"time": Ma}
 *     set_anchor    {"plate_id": N}
 *     focus         {"feature_id": "GPlates-..."} | {"plate_id": N} | {"lat", "lon"},
 *                   optional "zoom" (percent, 100..100000)
 *     get_view                               time, anchor, camera, zoom, projection, globe/map
 *     reload        {"path"} | {"all": true}, optional "force" (discard unsaved edits)
 *     screenshot    {"path": "/abs/file.png", "width"?, "height"?}  (pixels of the image)
 *     link          {"time"?: bool, "view"?: bool}   (Window > Link Time/View Across Windows)
 *     load_review_list {"path", "show"?}   a review list for the Problems panel (ProblemsAgentCommands.h)
 *     ...plus commands registered by panels with register_command() (e.g. "pole_fit").
 *
 * A load makes the instance known by the loaded manifest (its name is shown in the
 * window title and reported as "project_path"). A save is a side-effect-free snapshot
 * unless "make_current" is true, in which case it acts like "Save Project As".
 *
 *   result.json:   { "id": ..., "command": ..., "ok": bool,
 *                    "error": "...",            // when ok is false
 *                    "warnings": [ ... ],       // non-fatal issues
 *                    ... command-specific fields ... }
 *
 * The command file is deleted as soon as it has been read; writers should
 * create it atomically (write to a temporary name, then rename) and then
 * poll result.json for a matching "id".
 *
 * $Revision$
 * $Date$
 *
 * Copyright (C) 2026 Curtin University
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

#ifndef GPLATES_GUI_AGENTCOMMANDSERVER_H
#define GPLATES_GUI_AGENTCOMMANDSERVER_H

#include <functional>
#include <QJsonObject>
#include <QObject>
#include <QString>


class QAction;
class QFileSystemWatcher;

namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesGui
{
	class LinkedWindows;

	class AgentCommandServer :
			public QObject
	{
		Q_OBJECT

	public:

		AgentCommandServer(
				GPlatesAppLogic::ApplicationState &application_state,
				GPlatesPresentation::ViewState &view_state,
				QObject *parent_ = NULL);

		virtual
		~AgentCommandServer();


		/**
		 * A command handled outside this class: fills @a result (at least "ok", and "error" when
		 * not ok) from the @a command arguments.
		 */
		typedef std::function<void (const QJsonObject &command, QJsonObject &result)> command_handler_type;

		/**
		 * Adds a command (e.g. a panel's "pole_fit"). Process-wide; register once, at startup.
		 */
		static
		void
		register_command(
				const QString &command_name,
				command_handler_type handler);


		/**
		 * Returns the absolute path of the command directory used by the process with
		 * the given PID (the directory is not created). Empty if it cannot be determined.
		 */
		static
		QString
		command_directory_for_pid(
				qint64 pid);


		//! Checkable "Allow AI Agents to Control This Window" action (for the Window menu).
		QAction *
		enable_action() const
		{
			return d_enable_action;
		}


		bool
		is_enabled() const
		{
			return !d_command_dir.isEmpty();
		}


		/**
		 * Lets the "link" command and "info" reach the window links (optional).
		 */
		void
		set_linked_windows(
				LinkedWindows *linked_windows)
		{
			d_linked_windows = linked_windows;
		}

	public Q_SLOTS:

		/**
		 * Turns the channel on or off for this window now. If @a remember is true the choice
		 * is also saved as the default for windows opened later.
		 */
		void
		set_enabled(
				bool enabled,
				bool remember = true);

	private Q_SLOTS:

		void
		process_pending_command();

	private:

		void
		execute_command(
				const QJsonObject &command,
				QJsonObject &result);

		void
		write_result(
				const QJsonObject &result);

		void
		start();

		void
		cleanup();

		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		//! Empty while the channel is off (or if the command directory could not be created).
		QString d_command_dir;

		QFileSystemWatcher *d_watcher;

		QAction *d_enable_action;

		LinkedWindows *d_linked_windows;
	};
}

#endif // GPLATES_GUI_AGENTCOMMANDSERVER_H
