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

#ifndef GPLATES_QT_WIDGETS_BOTTOMPANELAUTOSHOW_H
#define GPLATES_QT_WIDGETS_BOTTOMPANELAUTOSHOW_H

#include <QObject>
#include <QPointer>

#include "gui/CanvasToolWorkflows.h"


class QAction;
class QDockWidget;
class QMainWindow;

namespace GPlatesGui
{
	class FeatureTableModel;
}

namespace GPlatesQtWidgets
{
	/**
	 * Shows the bottom panel (the Clicked / Topology Sections tables, @a SearchResultsDockWidget)
	 * only while it has something to show (VibePlates).
	 *
	 * The panel opens when something is clicked or selected (rows are added to the Clicked table)
	 * and when a topology tool (Build Line/Boundary/Network Topology, Edit Topology) is activated -
	 * those tools use the Topology Sections table. It closes when the Clicked table becomes empty
	 * and no topology tool is active. Changes are applied once per event-loop turn, so a new click
	 * (which empties the table and then fills it) does not close and re-open the panel.
	 *
	 * "Keep Bottom Panel Open" (Window menu, and a small "Keep open" button beside the panel's tabs;
	 * QSettings `gplates_cc/bottom_panel/keep_open`, shared by all instances) turns the closing off.
	 * The user can still close the panel (Window > Show Bottom Panel, or its close button); it then
	 * stays closed until the next click or topology tool. Its height is remembered by
	 * DockSizeKeeper.
	 */
	class BottomPanelAutoShow :
			public QObject
	{
		Q_OBJECT

	public:

		BottomPanelAutoShow(
				QDockWidget &bottom_panel,
				GPlatesGui::FeatureTableModel &clicked_table_model,
				GPlatesGui::CanvasToolWorkflows &canvas_tool_workflows,
				QMainWindow &main_window);

		QAction *
		keep_open_action() const
		{
			return d_keep_open_action;
		}

	private Q_SLOTS:

		void
		handle_canvas_tool_activated(
				GPlatesGui::CanvasToolWorkflows::WorkflowType workflow,
				GPlatesGui::CanvasToolWorkflows::ToolType tool);

	private:

		static
		bool
		is_topology_tool(
				GPlatesGui::CanvasToolWorkflows::ToolType tool);

		/**
		 * Update the panel's visibility on the next event-loop turn; @a show_requested is true for
		 * events that should open the panel (a click, a topology tool).
		 */
		void
		schedule_update(
				bool show_requested);

		void
		update();

		void
		handle_keep_open_toggled(
				bool keep_open);


		QPointer<QDockWidget> d_bottom_panel;
		GPlatesGui::FeatureTableModel &d_clicked_table_model;
		QAction *d_keep_open_action;

		bool d_topology_tool_active;
		bool d_show_requested;
		bool d_update_pending;
	};
}

#endif // GPLATES_QT_WIDGETS_BOTTOMPANELAUTOSHOW_H
