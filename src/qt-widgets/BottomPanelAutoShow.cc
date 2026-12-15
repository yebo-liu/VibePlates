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
#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>

#include "BottomPanelAutoShow.h"

#include "gui/FeatureTableModel.h"


namespace
{
	const char *const KEEP_OPEN_SETTINGS_KEY = "gplates_cc/bottom_panel/keep_open";
}


GPlatesQtWidgets::BottomPanelAutoShow::BottomPanelAutoShow(
		QDockWidget &bottom_panel,
		GPlatesGui::FeatureTableModel &clicked_table_model,
		GPlatesGui::CanvasToolWorkflows &canvas_tool_workflows,
		QMainWindow &main_window) :
	QObject(&bottom_panel),
	d_bottom_panel(&bottom_panel),
	d_clicked_table_model(clicked_table_model),
	d_keep_open_action(new QAction(tr("&Keep Bottom Panel Open"), this)),
	d_topology_tool_active(false),
	d_show_requested(false),
	d_update_pending(false)
{
	d_keep_open_action->setObjectName("action_Keep_Bottom_Panel_Open");
	d_keep_open_action->setIconText(tr("Keep open"));
	d_keep_open_action->setToolTip(
			tr("Keep the bottom panel open. Otherwise it opens when you click a feature or use a "
				"topology tool, and closes when the Clicked table is empty."));
	d_keep_open_action->setCheckable(true);
	d_keep_open_action->setChecked(QSettings().value(KEEP_OPEN_SETTINGS_KEY, false).toBool());
	QObject::connect(
			d_keep_open_action, &QAction::toggled,
			this, &BottomPanelAutoShow::handle_keep_open_toggled);

	// Window menu: just after Show Bottom Panel.
	if (QMenu *window_menu = main_window.findChild<QMenu *>("menu_Window"))
	{
		const QList<QAction *> window_actions = window_menu->actions();
		const int show_index = window_actions.indexOf(
				main_window.findChild<QAction *>("action_Show_Bottom_Panel"));
		if (show_index >= 0 && show_index + 1 < window_actions.size())
		{
			window_menu->insertAction(window_actions[show_index + 1], d_keep_open_action);
		}
		else
		{
			window_menu->addAction(d_keep_open_action);
		}
	}

	// A small toggle beside the panel's tabs.
	if (QTabWidget *tabs = bottom_panel.findChild<QTabWidget *>("tab_widget_search_results"))
	{
		QToolButton *keep_open_button = new QToolButton(tabs);
		keep_open_button->setDefaultAction(d_keep_open_action);
		keep_open_button->setAutoRaise(true);
		keep_open_button->setFocusPolicy(Qt::NoFocus);
		tabs->setCornerWidget(keep_open_button, Qt::TopRightCorner);
	}

	// Rows added = something was clicked or selected (eg, from Feature Search); the other changes
	// can leave the table empty.
	QObject::connect(
			&d_clicked_table_model, &QAbstractItemModel::rowsInserted,
			this, [this]() { schedule_update(true); });
	QObject::connect(
			&d_clicked_table_model, &QAbstractItemModel::rowsRemoved,
			this, [this]() { schedule_update(false); });
	QObject::connect(
			&d_clicked_table_model, &QAbstractItemModel::layoutChanged,
			this, [this]() { schedule_update(false); });
	QObject::connect(
			&d_clicked_table_model, &QAbstractItemModel::modelReset,
			this, [this]() { schedule_update(false); });

	QObject::connect(
			&canvas_tool_workflows,
			SIGNAL(canvas_tool_activated(
					GPlatesGui::CanvasToolWorkflows::WorkflowType,
					GPlatesGui::CanvasToolWorkflows::ToolType)),
			this,
			SLOT(handle_canvas_tool_activated(
					GPlatesGui::CanvasToolWorkflows::WorkflowType,
					GPlatesGui::CanvasToolWorkflows::ToolType)));

	// Start closed (nothing clicked yet), or open if the user keeps it open - now, so the panel
	// does not flash up when the main window is first shown.
	d_show_requested = d_keep_open_action->isChecked();
	update();
}


bool
GPlatesQtWidgets::BottomPanelAutoShow::is_topology_tool(
		GPlatesGui::CanvasToolWorkflows::ToolType tool)
{
	return tool == GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_LINE_TOPOLOGY ||
			tool == GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_BOUNDARY_TOPOLOGY ||
			tool == GPlatesGui::CanvasToolWorkflows::TOOL_BUILD_NETWORK_TOPOLOGY ||
			tool == GPlatesGui::CanvasToolWorkflows::TOOL_EDIT_TOPOLOGY;
}


void
GPlatesQtWidgets::BottomPanelAutoShow::handle_canvas_tool_activated(
		GPlatesGui::CanvasToolWorkflows::WorkflowType /*workflow*/,
		GPlatesGui::CanvasToolWorkflows::ToolType tool)
{
	d_topology_tool_active = is_topology_tool(tool);
	schedule_update(d_topology_tool_active);
}


void
GPlatesQtWidgets::BottomPanelAutoShow::handle_keep_open_toggled(
		bool keep_open)
{
	QSettings().setValue(KEEP_OPEN_SETTINGS_KEY, keep_open);
	schedule_update(keep_open);
}


void
GPlatesQtWidgets::BottomPanelAutoShow::schedule_update(
		bool show_requested)
{
	d_show_requested = d_show_requested || show_requested;
	if (d_update_pending)
	{
		return;
	}
	d_update_pending = true;

	// A click empties the Clicked table and then fills it again - act on the end result only.
	QTimer::singleShot(0, this, [this]() { update(); });
}


void
GPlatesQtWidgets::BottomPanelAutoShow::update()
{
	const bool show_requested = d_show_requested;
	d_show_requested = false;
	d_update_pending = false;

	if (!d_bottom_panel)
	{
		return;
	}

	// Full Screen mode (Window > Full Screen) hides the bottom panel; don't bring it back.
	if (QWidget *main_window = d_bottom_panel->parentWidget())
	{
		if (QAction *full_screen_action = main_window->findChild<QAction *>("action_Full_Screen"))
		{
			if (full_screen_action->isChecked())
			{
				return;
			}
		}
	}

	const bool keep_open = d_keep_open_action->isChecked();
	const bool needed = d_topology_tool_active || d_clicked_table_model.rowCount() > 0;

	if (show_requested && (needed || keep_open))
	{
		if (d_bottom_panel->isHidden())
		{
			d_bottom_panel->show();
		}
	}
	else if (!needed && !keep_open)
	{
		if (!d_bottom_panel->isHidden())
		{
			d_bottom_panel->hide();
		}
	}
}
