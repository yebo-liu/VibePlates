/**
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

#ifndef GPLATES_GUI_AGENTISSUECOMMANDS_H
#define GPLATES_GUI_AGENTISSUECOMMANDS_H

#include <QJsonObject>
#include <QString>
#include <QStringList>


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	/**
	 * Agent-channel command "get_issues": the issues of every registered ModelIssueProvider
	 * (the Problems panel's list) as JSON.
	 *
	 *   {"command": "get_issues"}                        current time
	 *   {"command": "get_issues", "begin": 200, "end": 0, "step": 10}
	 *                                                    a time-range scan (providers that support it)
	 *   optional "provider": "Topology"                  only that provider
	 *   optional "grid_spacing": 0.5                     topology gap/overlap grid (degrees; stays set)
	 *   optional "show_overlay": true                    View > Show Gaps and Overlaps on/off
	 *
	 * Result: "providers": [{"name", "issues": [...], "skipped"?}], "issue_count", and for the
	 * topology provider "topology_summaries": [{"time", "gap_km2", "rigid_gap_km2", "overlap_km2", "plate_polygons",
	 * "networks", "failed_topologies", "regions", "grid_spacing", "compute_seconds"}].
	 */
	namespace AgentIssueCommands
	{
		QStringList
		command_names();

		/**
		 * Runs @a command_name if it is one of @a command_names, filling in "ok" (and "error" or
		 * command-specific fields) in @a result. Returns false if it is not an issue command.
		 */
		bool
		execute(
				const QString &command_name,
				const QJsonObject &command,
				QJsonObject &result,
				GPlatesAppLogic::ApplicationState &application_state);
	}
}

#endif // GPLATES_GUI_AGENTISSUECOMMANDS_H
