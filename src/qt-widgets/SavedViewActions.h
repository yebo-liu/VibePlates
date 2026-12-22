/* $Id$ */

/**
 * \file
 * The View > Saved Views menu.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef GPLATES_QT_WIDGETS_SAVEDVIEWACTIONS_H
#define GPLATES_QT_WIDGETS_SAVEDVIEWACTIONS_H

#include <vector>
#include <boost/optional.hpp>
#include <QObject>
#include <QString>

#include "presentation/SavedView.h"

class QJsonObject;
class QMenu;

namespace GPlatesPresentation
{
	class SessionManagement;
}

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * Views with a name (time, anchored plate, projection, position, zoom): save the current one, go back to one,
	 * rename, order and delete them. Each is an item of the menu, so the command palette finds it by name.
	 *
	 * In a '.vproj' project they are written to the project file at once (only its "views"). That file is then
	 * what counts: views that another window added to it are kept.
	 *
	 * Also the agent command "views".
	 */
	class SavedViewActions :
			public QObject
	{
		Q_OBJECT

	public:

		static
		SavedViewActions *
		install(
				ViewportWindow &viewport_window);


		//! The view as it is now. None if the centre of the map view is not on the map.
		boost::optional<GPlatesPresentation::SavedView>
		get_current_view(
				const QString &name) const;

		void
		show_view(
				const GPlatesPresentation::SavedView &view);

	private:

		explicit
		SavedViewActions(
				ViewportWindow &viewport_window);

		GPlatesPresentation::SessionManagement &
		session_management() const;

		//! The project file, if it is a '.vproj'.
		boost::optional<QString>
		get_manifest_filename() const;

		/**
		 * The views, read again from the project file if there is one.
		 */
		bool
		get_views(
				std::vector<GPlatesPresentation::SavedView> &views,
				QString &error) const;

		bool
		set_views(
				const std::vector<GPlatesPresentation::SavedView> &views,
				QString &error);

		//! Adds a view, or replaces the one with its name.
		bool
		add_view(
				const GPlatesPresentation::SavedView &view,
				QString &error);

		void
		save_current_view();

		void
		edit_views();

		void
		fill_menu();

		void
		execute_agent_command(
				const QJsonObject &command,
				QJsonObject &result);

		ViewportWindow &d_viewport_window;
		QMenu *d_menu;
	};
}

#endif // GPLATES_QT_WIDGETS_SAVEDVIEWACTIONS_H
