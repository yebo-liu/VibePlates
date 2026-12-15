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

#ifndef GPLATES_GUI_PROBLEMSAGENTCOMMANDS_H
#define GPLATES_GUI_PROBLEMSAGENTCOMMANDS_H

#include <QJsonObject>
#include <QString>
#include <QStringList>


namespace GPlatesQtWidgets
{
	class ViewportWindow;
}

namespace GPlatesGui
{
	/**
	 * Agent-channel command of the Problems panel (see AgentCommandServer):
	 *
	 *   load_review_list  {"path": "/abs/list.json|.csv", "show"?: bool (default true)}
	 *                     -> "path", "title", "item_count", "reviewed_count", "verdicts_path",
	 *                        "warnings" (non-fatal problems in the list).
	 *
	 * The items then show in the Problems panel (category "Review"); verdicts given there are
	 * written to "verdicts_path". "get_issues" (AgentIssueCommands) lists them with the other issues.
	 */
	namespace ProblemsAgentCommands
	{
		QStringList
		command_names();

		/**
		 * Runs @a command_name if it is one of @a command_names, filling in @a result.
		 * Returns false if it is not one of these commands.
		 */
		bool
		execute(
				const QString &command_name,
				const QJsonObject &command,
				QJsonObject &result,
				GPlatesQtWidgets::ViewportWindow &viewport_window);
	}
}

#endif // GPLATES_GUI_PROBLEMSAGENTCOMMANDS_H
