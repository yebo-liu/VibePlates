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

#ifndef GPLATES_QTWIDGETS_SIDEPANELDIALOGS_H
#define GPLATES_QTWIDGETS_SIDEPANELDIALOGS_H

#include <QString>


class QDialog;
class QDockWidget;
class QWidget;

namespace GPlatesQtWidgets
{
	/**
	 * Dialogs that are tabs of the main window's right-hand column instead of separate windows.
	 *
	 * Under a tiling window manager each separate window becomes a tile and reflows the others, so
	 * the dialogs a user keeps open while working (Draw Style, Total Reconstruction Sequences and
	 * Poles, Feature Properties, Manage Feature Collections, Log, Animate) live in docks, like the Layers
	 * panel. A dialog is marked with mark_as_side_panel() when it is created, and is moved into its
	 * dock the first time it pops up (QtWidgetUtils::pop_up_dialog(), hence GPlatesDialog::pop_up(),
	 * calls pop_up()) - by then the main window is complete. After that, popping the dialog up
	 * shows its dock and brings its tab to the front.
	 *
	 * In the dock the dialog is a plain child widget (in a scroll area, so the column can be
	 * narrower than the dialog). Escape and close() are ignored, so they cannot leave an empty dock;
	 * if code hides the dialog anyway, it is shown again (the panel is closed by closing its tab).
	 * The docks' width is remembered with the other right-hand panels' (DockSizeKeeper).
	 */
	namespace SidePanelDialogs
	{
		/**
		 * Marks @a dialog to be shown as the side panel @a tab_title (short: the column has many
		 * tabs). @a object_name names the dock ("Dock_<object_name>").
		 */
		void
		mark_as_side_panel(
				QDialog &dialog,
				const QString &tab_title,
				const QString &object_name);

		/**
		 * Whether @a dialog was marked with mark_as_side_panel().
		 */
		bool
		is_side_panel(
				const QWidget &dialog);

		/**
		 * If @a widget is a side-panel dialog: moves it into its dock (the first time), shows the
		 * dock and raises its tab, and returns true. Otherwise returns false.
		 */
		bool
		pop_up(
				QWidget *widget);

		/**
		 * The dock that @a widget is in (it, or one of its ancestors), if any.
		 */
		QDockWidget *
		find_dock(
				const QWidget *widget);
	}
}

#endif // GPLATES_QTWIDGETS_SIDEPANELDIALOGS_H
