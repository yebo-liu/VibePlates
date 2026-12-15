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

#ifndef GPLATES_QT_WIDGETS_FEATUREPANELDOCK_H
#define GPLATES_QT_WIDGETS_FEATUREPANELDOCK_H

#include <QPointer>

#include "DockWidget.h"

#include "gui/CanvasToolWorkflows.h"


namespace GPlatesGui
{
	class DockState;
}

namespace GPlatesQtWidgets
{
	class TaskPanel;
	class ViewportWindow;


	/**
	 * The Task Panel as the "Feature" tab of the right-hand column (VibePlates).
	 *
	 * Upstream put the Task Panel in a column beside the globe, where its mostly empty "Current
	 * Feature" page took width from the globe all the time. Here it is a dock (object name
	 * "Dock_Feature", in a scroll area so it has no minimum width), hidden until it is needed:
	 *  - activating a canvas tool whose controls are on its Task Panel page (digitise, modify or
	 *    move reconstruction pole, build or edit topology, measure distance, small circle) shows
	 *    the dock and brings its tab to the front;
	 *  - going back to Choose Feature undoes that: the dock is hidden again if it was shown for
	 *    the tool, and the tab that was in front before comes back (if the Feature tab is still in
	 *    front);
	 *  - the other tools (drag/zoom globe, the vertex tools, ...) leave it as it is, so eg moving
	 *    a vertex while digitising keeps the panel;
	 *  - Window > Show Feature Panel (@a toggleViewAction) shows or hides it at any time.
	 */
	class FeaturePanelDock :
			public DockWidget
	{
		Q_OBJECT

	public:

		FeaturePanelDock(
				GPlatesGui::DockState &dock_state,
				TaskPanel &task_panel,
				GPlatesGui::CanvasToolWorkflows &canvas_tool_workflows,
				ViewportWindow &main_window);

		//! What activating a canvas tool does to the Feature panel.
		enum ToolPanelUse
		{
			SHOW_PANEL,    //!< The tool's controls are on its Task Panel page.
			KEEP_PANEL,    //!< Leave the panel as it is.
			RESTORE_PANEL  //!< Undo what the last SHOW_PANEL tool did.
		};

		static
		ToolPanelUse
		get_tool_panel_use(
				GPlatesGui::CanvasToolWorkflows::ToolType tool);

	private Q_SLOTS:

		void
		handle_canvas_tool_activated(
				GPlatesGui::CanvasToolWorkflows::WorkflowType workflow,
				GPlatesGui::CanvasToolWorkflows::ToolType tool);

	private:

		/**
		 * The dock in front in this dock's tab group (other than this one), if any.
		 */
		QDockWidget *
		get_front_tab_other_than_this() const;

		void
		show_for_tool();

		void
		restore_after_tool();


		ViewportWindow &d_main_window;

		//! True while a tool that needs the Task Panel is active.
		bool d_showing_for_tool;

		//! True if this dock was hidden when it was shown for the current tool.
		bool d_was_hidden_before_tool;

		//! The tab that was in front before this dock was raised for the current tool.
		QPointer<QDockWidget> d_front_tab_before_tool;
	};
}

#endif // GPLATES_QT_WIDGETS_FEATUREPANELDOCK_H
