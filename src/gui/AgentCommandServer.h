/* $Id$ */

/**
 * \file
 * Per-instance file-based command channel for local automation.
 *
 * Each GPlates process watches
 *   <AppDataLocation>/agent-commands/<PID>/command.json
 * (a sibling of the InstanceRegistry's "instances" directory). Local tooling
 * (eg, an AI agent driving GPlates for the user) discovers running instances
 * via the InstanceRegistry, writes a small JSON command file into the target
 * instance's directory, and reads the outcome back from result.json in the
 * same directory.
 *
 * Protocol (all files UTF-8 JSON):
 *
 *   command.json:  { "id": "<any string>",
 *                    "command": "info" | "save_project_manifest" | "load_project_manifest",
 *                    "path": "/absolute/path.gplatesproj",    // for save/load
 *                    "make_current": bool }                   // for save (optional)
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

#ifndef GPLATES_GUI_AGENTCOMMANDSERVER_H
#define GPLATES_GUI_AGENTCOMMANDSERVER_H

#include <QJsonObject>
#include <QObject>
#include <QString>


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
		 * Returns the absolute path of the command directory used by the process with
		 * the given PID (the directory is not created). Empty if it cannot be determined.
		 */
		static
		QString
		command_directory_for_pid(
				qint64 pid);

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
		cleanup();

		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesPresentation::ViewState &d_view_state;

		//! Empty if the command directory could not be created (server then inactive).
		QString d_command_dir;

		QFileSystemWatcher *d_watcher;
	};
}

#endif // GPLATES_GUI_AGENTCOMMANDSERVER_H
