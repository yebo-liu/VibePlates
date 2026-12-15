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

#ifndef GPLATES_QTWIDGETS_TOPOLOGYHEALTHOVERLAY_H
#define GPLATES_QTWIDGETS_TOPOLOGYHEALTHOVERLAY_H

#include <memory>
#include <QObject>

class QAction;

namespace GPlatesAppLogic
{
	class ApplicationState;
	class TopologyHealthProvider;
}

namespace GPlatesViewOperations
{
	class RenderedGeometryCollection;
}

namespace GPlatesQtWidgets
{
	class ViewportWindow;

	/**
	 * View > Show Gaps and Overlaps: draws, at the current time, the regions where no plate polygon
	 * covers the globe (red) or more than one does (orange; overlapping deforming networks in
	 * yellow), semi-transparent, in a rendered geometry layer of its own (TOPOLOGY_HEALTH_LAYER),
	 * and shows the totals in the status bar. View > Fine Gap and Overlap Grid samples at 0.5°
	 * instead of 1°.
	 *
	 * Also owns the topology health provider and registers it with the ModelIssueRegistry, so the
	 * Problems panel lists the same issues. Other panels can share the actions: find them by their
	 * object names (SHOW_ACTION_OBJECT_NAME, FINE_GRID_ACTION_OBJECT_NAME) among the main window's
	 * children.
	 */
	class TopologyHealthOverlay :
			public QObject
	{
		Q_OBJECT

	public:

		static const char *const SHOW_ACTION_OBJECT_NAME;       // "action_Show_Gaps_And_Overlaps"
		static const char *const FINE_GRID_ACTION_OBJECT_NAME;  // "action_Fine_Gap_And_Overlap_Grid"

		/**
		 * Creates the provider and the overlay (a child of @a viewport_window), registers the
		 * provider and adds the actions to the View menu.
		 */
		static
		TopologyHealthOverlay *
		install(
				ViewportWindow &viewport_window);

		QAction *
		show_action() const
		{
			return d_show_action;
		}

		QAction *
		fine_grid_action() const
		{
			return d_fine_grid_action;
		}

		const std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> &
		get_provider() const
		{
			return d_provider;
		}

	private:

		TopologyHealthOverlay(
				ViewportWindow &viewport_window);

		void
		handle_reconstructed();

		void
		set_overlay_visible(
				bool visible);

		void
		set_fine_grid(
				bool fine);

		void
		update_overlay();

		ViewportWindow &d_viewport_window;
		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesViewOperations::RenderedGeometryCollection &d_rendered_geometry_collection;
		std::shared_ptr<GPlatesAppLogic::TopologyHealthProvider> d_provider;

		QAction *d_show_action;
		QAction *d_fine_grid_action;
	};
}

#endif // GPLATES_QTWIDGETS_TOPOLOGYHEALTHOVERLAY_H
