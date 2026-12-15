/* $Id$ */

/**
 * \file
 * Cross-process registry of running GPlates instances.
 *
 * Each GPlates process writes a small JSON file at
 *   ~/Library/Application Support/GPlates/instances/<PID>.json
 * (location resolved via QStandardPaths::AppDataLocation) on startup and
 * removes it on clean shutdown. Sibling instances can be discovered by
 * scanning that directory.
 *
 * This module deliberately avoids Objective-C: process activation is
 * delegated to `osascript` via QProcess::startDetached.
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

#ifndef GPLATES_GUI_INSTANCEREGISTRY_H
#define GPLATES_GUI_INSTANCEREGISTRY_H

#include <vector>
#include <boost/optional.hpp>

#include <QJsonObject>
#include <QJsonValue>
#include <QString>


namespace GPlatesGui
{
	namespace InstanceRegistry
	{
		/**
		 * Metadata for a single running GPlates process.
		 */
		struct InstanceInfo
		{
			qint64 pid;
			QString started_at;                 //!< ISO 8601 UTC, e.g. "2026-05-20T14:30:00Z".
			boost::optional<QString> project_path;
		};


		/**
		 * Returns the absolute path of the directory used to store per-process
		 * registry JSON files. Creates the directory if it does not yet exist.
		 *
		 * Returns an empty string if the path cannot be determined.
		 */
		QString
		registry_directory();


		/**
		 * Returns the absolute path of the JSON file for the given PID.
		 */
		QString
		registry_file_for_pid(
				qint64 pid);


		/**
		 * Writes (or rewrites) this process's JSON registry file.
		 *
		 * Safe to call multiple times — e.g. when the open project changes
		 * @a project_path is updated in place.
		 */
		void
		write_self_entry(
				const boost::optional<QString> &project_path = boost::none);


		/**
		 * Sets an extra field (eg, "agent_channel": false) in this process's
		 * registry entry and, if @a write is true, rewrites the entry (otherwise
		 * it is written with the next rewrite). Extra fields are kept across
		 * later calls to @a write_self_entry (eg, when the project changes).
		 */
		void
		set_self_entry_field(
				const QString &key,
				const QJsonValue &value,
				bool write = true);


		/**
		 * Returns the registry entry (all fields) of the process with the
		 * given PID, or boost::none if it has no entry or is no longer alive.
		 */
		boost::optional<QJsonObject>
		read_entry(
				qint64 pid);


		/**
		 * Removes this process's JSON registry file. No-op if the file does
		 * not exist. Safe to call from QCoreApplication::aboutToQuit.
		 */
		void
		remove_self_entry();


		/**
		 * Scans the registry directory, parses every JSON file, filters out
		 * stale PIDs (any file whose process is no longer alive is unlinked),
		 * and returns the surviving entries sorted by @a started_at ascending.
		 */
		std::vector<InstanceInfo>
		list_running_instances();


		/**
		 * Returns the 1-based rank of the current process within the list of
		 * running instances (sorted by @a started_at ascending), or
		 * boost::none if the current PID is not yet registered.
		 */
		boost::optional<int>
		current_process_rank();


		/**
		 * Brings the GPlates process with the given PID to the foreground on
		 * macOS via `osascript`. No-op on other platforms.
		 *
		 * Returns true if the activation command was successfully launched
		 * (not whether activation itself succeeded).
		 */
		bool
		activate_process_by_pid(
				qint64 pid);
	}
}

#endif // GPLATES_GUI_INSTANCEREGISTRY_H
