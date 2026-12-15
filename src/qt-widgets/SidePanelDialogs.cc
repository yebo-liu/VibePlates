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

#include <QAbstractScrollArea>
#include <QAction>
#include <QDialog>
#include <QDockWidget>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMainWindow>
#include <QPointer>
#include <QScrollArea>
#include <QSizePolicy>
#include <QTabBar>
#include <QTimer>
#include <QVariant>

#include "SidePanelDialogs.h"

#include "DockLayout.h"

#include "gui/MacOSWindowUtils.h"


namespace
{
	const char *const TAB_TITLE_PROPERTY = "vibeplates_side_panel_title";
	const char *const OBJECT_NAME_PROPERTY = "vibeplates_side_panel_object_name";
	const char *const DOCK_SIZE_KEEPER_NAME = "vibeplates_side_panel_dock_size_keeper";
	const char *const COMPACT_DOCK_TABS_NAME = "vibeplates_side_panel_compact_dock_tabs";


	/**
	 * Lets the tab bars of a main window's tabbed docks get narrower than their tabs (eliding the
	 * titles, then scroll arrows). On macOS a tab bar is otherwise as wide as all its tabs, so a
	 * column with many tabs would set the window's minimum width (see "Side panels" in CLAUDE.md).
	 * QMainWindow creates these tab bars when docks are tabbed, so new ones are caught as they are
	 * polished.
	 */
	class CompactDockTabs :
			public QObject
	{
	public:

		explicit
		CompactDockTabs(
				QMainWindow &main_window) :
			QObject(&main_window)
		{
			setObjectName(COMPACT_DOCK_TABS_NAME);
			for (QTabBar *tab_bar : main_window.findChildren<QTabBar *>(QString(), Qt::FindDirectChildrenOnly))
			{
				make_compact(*tab_bar);
			}
			main_window.installEventFilter(this);
		}

	protected:

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override
		{
			if (event->type() == QEvent::ChildPolished)
			{
				if (QTabBar *tab_bar = qobject_cast<QTabBar *>(static_cast<QChildEvent *>(event)->child()))
				{
					make_compact(*tab_bar);
				}
			}
			return QObject::eventFilter(watched, event);
		}

	private:

		static
		void
		make_compact(
				QTabBar &tab_bar)
		{
			tab_bar.setElideMode(Qt::ElideRight);
			tab_bar.setUsesScrollButtons(true);
		}
	};


	/**
	 * Keeps a side-panel dialog showing in its dock, so the dock is never left empty: Escape and
	 * close() (both of which a QDialog turns into reject(), ie, hide()) are ignored, and if code
	 * hides the dialog anyway (eg, an old "Close" path) it is shown again. Hiding the dock or
	 * switching tabs hides the dialog only implicitly, which this leaves alone (no HideToParent
	 * event). The panel is closed by closing its tab.
	 */
	class KeepShownInDock :
			public QObject
	{
	public:

		explicit
		KeepShownInDock(
				QWidget &dialog) :
			QObject(&dialog)
		{  }

	protected:

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override
		{
			if (event->type() == QEvent::KeyPress &&
				static_cast<QKeyEvent *>(event)->matches(QKeySequence::Cancel))
			{
				return true;  // Escape: QDialog would reject() (hide)
			}
			if (event->type() == QEvent::Close)
			{
				event->ignore();  // close(): QDialog would reject() (hide)
				return true;
			}
			if (event->type() == QEvent::HideToParent)
			{
				QWidget *dialog = qobject_cast<QWidget *>(watched);
				if (dialog)
				{
					QTimer::singleShot(
							0,
							dialog,
							[dialog]()
							{
								if (dialog->isHidden() &&
									GPlatesQtWidgets::SidePanelDialogs::find_dock(dialog))
								{
									dialog->show();
								}
							});
				}
			}
			return QObject::eventFilter(watched, event);
		}
	};


	QMainWindow *
	find_main_window(
			QWidget *widget)
	{
		for (QWidget *ancestor = widget->parentWidget(); ancestor; ancestor = ancestor->parentWidget())
		{
			if (QMainWindow *main_window = qobject_cast<QMainWindow *>(ancestor))
			{
				return main_window;
			}
		}
		return nullptr;
	}


	/**
	 * The DockSizeKeeper of the side-panel docks of @a main_window (created on first use). Its
	 * remembered right-hand width is the one the other right-hand panels use (same QSettings key).
	 */
	GPlatesQtWidgets::DockSizeKeeper &
	get_dock_size_keeper(
			QMainWindow &main_window)
	{
		for (QObject *child : main_window.children())
		{
			if (child->objectName() == DOCK_SIZE_KEEPER_NAME)
			{
				if (GPlatesQtWidgets::DockSizeKeeper *keeper =
						dynamic_cast<GPlatesQtWidgets::DockSizeKeeper *>(child))
				{
					return *keeper;
				}
			}
		}

		GPlatesQtWidgets::DockSizeKeeper *keeper = new GPlatesQtWidgets::DockSizeKeeper(main_window);
		keeper->setObjectName(DOCK_SIZE_KEEPER_NAME);
		return *keeper;
	}


	/**
	 * Adds @a panel to @a main_window in a new dock that is a tab of the right-hand column (hidden).
	 */
	QDockWidget *
	add_side_panel_dock(
			QMainWindow &main_window,
			QWidget *panel,
			const QString &title,
			const QString &object_name)
	{
		if (!main_window.findChild<QObject *>(COMPACT_DOCK_TABS_NAME, Qt::FindDirectChildrenOnly))
		{
			new CompactDockTabs(main_window);
		}

		QDockWidget *dock = new QDockWidget(title, &main_window);
		dock->setObjectName(QString("Dock_%1").arg(object_name));
		dock->setWidget(panel);
		main_window.addDockWidget(Qt::RightDockWidgetArea, dock);

		// A tab of the right-hand column: join a panel that is docked there (Layers, ...).
		for (QDockWidget *other : main_window.findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
		{
			if (other != dock &&
				!other->isFloating() &&
				main_window.dockWidgetArea(other) == Qt::RightDockWidgetArea)
			{
				main_window.tabifyDockWidget(other, dock);
				break;
			}
		}
		dock->hide();

		// Showing it from its toggle action brings its tab to the front (Qt's only shows it).
		QObject::connect(
				dock->toggleViewAction(), &QAction::triggered,
				dock,
				[dock](bool checked) { if (checked) dock->raise(); });

		// Its width is the right-hand column's remembered width.
		get_dock_size_keeper(main_window).track(dock);

		// Dragged out to float, keep macOS's Cmd+` from cycling to it (as for the Layers dock).
		QObject::connect(
				dock, &QDockWidget::topLevelChanged,
				dock,
				[dock](bool floating)
				{
					if (floating)
					{
						GPlatesGui::MacOSWindowUtils::exclude_from_window_cycle(dock);
					}
				});

		return dock;
	}


	/**
	 * Moves @a dialog (until now a hidden top-level window) into a new side-panel dock.
	 */
	QDockWidget *
	embed_in_dock(
			QMainWindow &main_window,
			QWidget &dialog)
	{
		const QString tab_title = dialog.property(TAB_TITLE_PROPERTY).toString();
		const QString object_name = dialog.property(OBJECT_NAME_PROPERTY).toString();

		// A plain child widget from now on (no window of its own, so a tiling window manager
		// never sees it); in a scroll area so the column can be narrower than the dialog.
		dialog.setWindowFlags(Qt::Widget);
		if (QDialog *qdialog = qobject_cast<QDialog *>(&dialog))
		{
			qdialog->setSizeGripEnabled(false);
		}

		// Tables, trees and lists scroll sideways rather than set the panel's minimum width (some
		// are laid out with a "Minimum" or "Fixed" width policy, ie, never narrower than their
		// size hint).
		for (QAbstractScrollArea *view : dialog.findChildren<QAbstractScrollArea *>())
		{
			QSizePolicy size_policy = view->sizePolicy();
			if (size_policy.horizontalPolicy() == QSizePolicy::Minimum ||
				size_policy.horizontalPolicy() == QSizePolicy::Fixed)
			{
				size_policy.setHorizontalPolicy(QSizePolicy::Expanding);
				view->setSizePolicy(size_policy);
			}
		}

		QScrollArea *scroll_area = GPlatesQtWidgets::wrap_in_scroll_area(&dialog, nullptr);

		QDockWidget *dock = add_side_panel_dock(main_window, scroll_area, tab_title, object_name);
		dialog.show();  // shown inside its (still hidden) dock
		dialog.installEventFilter(new KeepShownInDock(dialog));

		return dock;
	}
}


void
GPlatesQtWidgets::SidePanelDialogs::mark_as_side_panel(
		QDialog &dialog,
		const QString &tab_title,
		const QString &object_name)
{
	dialog.setProperty(TAB_TITLE_PROPERTY, tab_title);
	dialog.setProperty(OBJECT_NAME_PROPERTY, object_name);
}


bool
GPlatesQtWidgets::SidePanelDialogs::is_side_panel(
		const QWidget &dialog)
{
	return dialog.property(TAB_TITLE_PROPERTY).isValid();
}


bool
GPlatesQtWidgets::SidePanelDialogs::pop_up(
		QWidget *widget)
{
	if (!widget || !is_side_panel(*widget))
	{
		return false;
	}

	QDockWidget *dock = find_dock(widget);
	if (!dock)
	{
		QMainWindow *main_window = find_main_window(widget);
		if (!main_window)
		{
			return false;  // not (yet) under the main window: show it as a window, as before
		}
		dock = embed_in_dock(*main_window, *widget);
	}

	if (widget->isHidden())
	{
		widget->show();
	}
	dock->show();
	dock->raise();  // selects its tab in the right-hand column (or raises it if floating)
	if (dock->isFloating())
	{
		dock->activateWindow();
	}

	return true;
}


QDockWidget *
GPlatesQtWidgets::SidePanelDialogs::find_dock(
		const QWidget *widget)
{
	// Up to the widget's own window only: a dialog that is still a window of its own is not in a
	// dock even if its parent is (eg, Draw Style is parented on the Layers panel).
	for (const QWidget *ancestor = widget; ancestor; ancestor = ancestor->parentWidget())
	{
		if (QDockWidget *dock = qobject_cast<QDockWidget *>(const_cast<QWidget *>(ancestor)))
		{
			return dock;
		}
		if (ancestor->isWindow())
		{
			break;
		}
	}
	return nullptr;
}
