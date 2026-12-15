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

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonValue>

#include "ProblemsAgentCommands.h"

#include "app-logic/ReviewListIssueProvider.h"

#include "qt-widgets/ProblemsDock.h"
#include "qt-widgets/ViewportWindow.h"


namespace
{
	void
	fail(
			QJsonObject &result,
			const QString &error)
	{
		result["ok"] = false;
		result["error"] = error;
	}


	GPlatesQtWidgets::ProblemsDock *
	find_problems_dock(
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		return viewport_window.findChild<GPlatesQtWidgets::ProblemsDock *>();
	}


	void
	execute_load_review_list(
			const QJsonObject &command,
			QJsonObject &result,
			GPlatesQtWidgets::ViewportWindow &viewport_window)
	{
		const QString path = command.value("path").toString();
		if (path.isEmpty() || !QFileInfo(path).isAbsolute())
		{
			fail(result, "load_review_list needs an absolute \"path\" (a .json or .csv review list).");
			return;
		}
		if (command.contains("show") && !command.value("show").isBool())
		{
			fail(result, "\"show\" must be true or false.");
			return;
		}

		GPlatesQtWidgets::ProblemsDock *problems_dock = find_problems_dock(viewport_window);
		if (!problems_dock)
		{
			fail(result, "This window has no Problems panel.");
			return;
		}

		QString error;
		QStringList warnings;
		if (!problems_dock->load_review_list(path, error, warnings, command.value("show").toBool(true)))
		{
			fail(result, error);
			return;
		}

		const GPlatesAppLogic::ReviewListIssueProvider &review_list = problems_dock->get_review_list();
		result["ok"] = true;
		result["path"] = review_list.get_path();
		result["title"] = review_list.get_title();
		result["item_count"] = static_cast<int>(review_list.get_items().size());
		result["reviewed_count"] = static_cast<int>(review_list.get_num_reviewed());
		result["verdicts_path"] = review_list.get_verdicts_path();
		if (!warnings.isEmpty())
		{
			result["warnings"] = QJsonArray::fromStringList(warnings);
		}
	}
}


QStringList
GPlatesGui::ProblemsAgentCommands::command_names()
{
	return QStringList() << "load_review_list";
}


bool
GPlatesGui::ProblemsAgentCommands::execute(
		const QString &command_name,
		const QJsonObject &command,
		QJsonObject &result,
		GPlatesQtWidgets::ViewportWindow &viewport_window)
{
	if (command_name == "load_review_list")
	{
		execute_load_review_list(command, result, viewport_window);
	}
	else
	{
		return false;
	}
	return true;
}
