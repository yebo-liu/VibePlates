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

#include <QAction>
#include <QMenu>

#include "FeaturePanelDock.h"

#include "DockLayout.h"
#include "TaskPanel.h"
#include "ViewportWindow.h"


namespace
{
	/**
	 * Whether @a dock is shown and is the front tab of its tab group (docks behind other tabs stay
	 * "visible" to Qt but are moved out of the main window, so nothing of them can be seen).
	 */
	bool
	is_in_front(
			const QDockWidget *dock)
	{
		return dock && dock->isVisible() && !dock->visibleRegion().isEmpty();
	}
}


GPlatesQtWidgets::FeaturePanelDock::FeaturePanelDock(
		GPlatesGui::DockState &dock_state,
		TaskPanel &task_panel,
		GPlatesGui::CanvasToolWorkflows &canvas_tool_workflows,
		ViewportWindow &main_window) :
	DockWidget(tr("Feature"), dock_state, main_window, QString("Feature")),
	d_main_window(main_window),
	d_showing_for_tool(false),
	d_was_hidden_before_tool(false)
{
	// In a scroll area so the panel can be narrower than a Task Panel page's minimum width
	// (scroll bars appear instead of the dock refusing to shrink).
	setWidget(wrap_in_scroll_area(&task_panel, this));
	dock_at_right();
	hide();  // shown when a tool needs it, or via Window > Show Feature Panel

	// Window > Show Feature Panel, above Show Layers. Opening it brings its tab to the front.
	QAction *show_action = toggleViewAction();
	show_action->setText(tr("Show Fea&ture Panel"));
	show_action->setObjectName("action_Show_Feature_Panel");
	QObject::connect(
			show_action, &QAction::triggered,
			this,
			[this](bool checked) { if (checked) raise(); });
	if (QMenu *window_menu = main_window.findChild<QMenu *>("menu_Window"))
	{
		QAction *show_layers_action = main_window.findChild<QAction *>("action_Show_Layers");
		if (show_layers_action && window_menu->actions().contains(show_layers_action))
		{
			window_menu->insertAction(show_layers_action, show_action);
		}
		else
		{
			window_menu->addAction(show_action);
		}
	}

	QObject::connect(
			&canvas_tool_workflows,
			SIGNAL(canvas_tool_activated(
					GPlatesGui::CanvasToolWorkflows::WorkflowType,
					GPlatesGui::CanvasToolWorkflows::ToolType)),
			this,
			SLOT(handle_canvas_tool_activated(
					GPlatesGui::CanvasToolWorkflows::WorkflowType,
					GPlatesGui::CanvasToolWorkflows::ToolType)));
}


GPlatesQtWidgets::FeaturePanelDock::ToolPanelUse
GPlatesQtWidgets::FeaturePanelDock::get_tool_panel_use(
		GPlatesGui::CanvasToolWorkflows::ToolType tool)
{
	switch (tool)
	{
	// Tools whose controls (Create Feature, Apply, Add/Remove sections, the measured distance, ...)
	// are on their Task Panel page.
	case GPlatesGui::CanvasToolWorkflows::TOOL_DIGITISE_NEW_POLYLINE:
	case GPlatesGui::CanvasToolWorkflows::TOOL_DIGITISE_NEW_MULTIPOINT:
	case GPlatesGui::CanvasToolWorkflows::TOOL_DIGITISE_NEW_POLYGON:
	case GPlatesGui::CanvasToolWorkflows::TOOL_MANIPULATE_POLE:
	case GPlatesGui::CanvasToolWorkflows::TOOL_MOVE_POLE:
	case GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_LINE_TOPOLOGY:
	case GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_BOUNDARY_TOPOLOGY:
	case GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_NETWORK_TOPOLOGY:
	case GPlatesGui::CanvasToolWorkflows::TOOL_EDIT_TOPOLOGY:
	case GPlatesGui::CanvasToolWorkflows::TOOL_MEASURE_DISTANCE:
	case GPlatesGui::CanvasToolWorkflows::TOOL_CREATE_SMALL_CIRCLE:
		return SHOW_PANEL;

	// The default tool: its "Current Feature" page repeats what the Clicked table shows.
	case GPlatesGui::CanvasToolWorkflows::TOOL_CLICK_GEOMETRY:
		return RESTORE_PANEL;

	// Navigation, the vertex tools (also used while digitising) and the Hellinger tools (which
	// have a dialog, not a page).
	default:
		return KEEP_PANEL;
	}
}


void
GPlatesQtWidgets::FeaturePanelDock::handle_canvas_tool_activated(
		GPlatesGui::CanvasToolWorkflows::WorkflowType /*workflow*/,
		GPlatesGui::CanvasToolWorkflows::ToolType tool)
{
	switch (get_tool_panel_use(tool))
	{
	case SHOW_PANEL:
		show_for_tool();
		break;

	case RESTORE_PANEL:
		restore_after_tool();
		break;

	default:
		break;
	}
}


QDockWidget *
GPlatesQtWidgets::FeaturePanelDock::get_front_tab_other_than_this() const
{
	const QList<QDockWidget *> tab_mates =
			d_main_window.tabifiedDockWidgets(const_cast<FeaturePanelDock *>(this));
	for (QDockWidget *dock : tab_mates)
	{
		if (is_in_front(dock))
		{
			return dock;
		}
	}
	return NULL;
}


void
GPlatesQtWidgets::FeaturePanelDock::show_for_tool()
{
	// Remember how things were before the first of a run of tools that need the panel.
	if (!d_showing_for_tool)
	{
		d_showing_for_tool = true;
		d_was_hidden_before_tool = isHidden();
		d_front_tab_before_tool = is_in_front(this) ? NULL : get_front_tab_other_than_this();
	}

	show();
	raise();  // selects the Feature tab in the right-hand column
}


void
GPlatesQtWidgets::FeaturePanelDock::restore_after_tool()
{
	if (!d_showing_for_tool)
	{
		return;
	}
	d_showing_for_tool = false;

	// Only put back the previous tab if the user has not picked another one meanwhile.
	const bool feature_tab_in_front = is_in_front(this);

	if (d_was_hidden_before_tool && !isHidden())
	{
		hide();
	}

	if (feature_tab_in_front &&
		d_front_tab_before_tool &&
		!d_front_tab_before_tool->isHidden())
	{
		d_front_tab_before_tool->raise();
	}
	d_front_tab_before_tool = NULL;
}
