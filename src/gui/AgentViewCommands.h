/* $Id$ */

/**
 * \file
 * The view commands of the agent command channel (see AgentCommandServer.h):
 * set_time, set_anchor, focus, get_view, reload and screenshot, and the view
 * fields that "info" and "get_view" report.
 *
 * $Revision$
 * $Date$
 *
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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

#ifndef GPLATES_GUI_AGENTVIEWCOMMANDS_H
#define GPLATES_GUI_AGENTVIEWCOMMANDS_H

#include <QJsonObject>
#include <QString>
#include <QStringList>


namespace GPlatesQtWidgets
{
	class ViewportWindow;
}

namespace GPlatesGui
{
	namespace AgentViewCommands
	{
		/**
		 * The names of the commands handled by @a execute.
		 */
		QStringList
		command_names();


		/**
		 * Runs @a command_name if it is one of @a command_names, filling in "ok" (and "error"
		 * or command-specific fields) in @a result. Returns false if it is not a view command.
		 */
		bool
		execute(
				const QString &command_name,
				const QJsonObject &command,
				QJsonObject &result,
				GPlatesQtWidgets::ViewportWindow &viewport_window);


		/**
		 * Adds the current view to @a result: "reconstruction_time", "anchor_plate_id",
		 * "view" ("globe" or "map"), "projection", "camera" ({"lat", "lon"}, or null when the
		 * map centre is off the map), "zoom" (percent), "viewport" ({"width", "height"}) and
		 * "focused_feature_id" (or null).
		 */
		void
		add_view_fields(
				QJsonObject &result,
				GPlatesQtWidgets::ViewportWindow &viewport_window);
	}
}

#endif // GPLATES_GUI_AGENTVIEWCOMMANDS_H
