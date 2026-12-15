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

#ifndef GPLATES_QT_WIDGETS_DOCKLAYOUT_H
#define GPLATES_QT_WIDGETS_DOCKLAYOUT_H

#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QProxyStyle>
#include <QScrollArea>


class QDockWidget;
class QMainWindow;
class QWidget;

namespace GPlatesQtWidgets
{
	/**
	 * Keeps the size of the main window's dock panels predictable (gplates_cc).
	 *
	 * Each dock area (left/right/top/bottom) has one remembered size - the width of the right
	 * column, the height of the bottom strip, ... - stored in QSettings, so it is shared by all
	 * GPlates instances. It is saved when the user finishes dragging a separator, and applied
	 * whenever a tracked dock is shown or re-docked (and when the main window is first shown).
	 * Without a remembered size the right column opens DEFAULT_SIDE_WIDTH wide and the bottom panel
	 * DEFAULT_BOTTOM_HEIGHT high. A size is never applied larger than MAX_WINDOW_FRACTION of the
	 * window, so a panel sized in a wide window doesn't swallow a narrow (tiled) one.
	 */
	class DockSizeKeeper :
			public QObject
	{
	public:

		static const int DEFAULT_SIDE_WIDTH = 320;
		static const int DEFAULT_BOTTOM_HEIGHT = 200;
		static constexpr double MAX_WINDOW_FRACTION = 0.45;

		explicit
		DockSizeKeeper(
				QMainWindow &main_window);

		/**
		 * Remember and restore the size of @a dock's area while @a dock is docked there.
		 * Docks with a fixed size (eg, the canvas tool bar) should not be tracked.
		 */
		void
		track(
				QDockWidget *dock);

	protected:

		bool
		eventFilter(
				QObject *watched,
				QEvent *event) override;

	private:

		QMainWindow &d_main_window;
		QList< QPointer<QDockWidget> > d_docks;
		bool d_apply_pending;

		//! Area sizes when the mouse was pressed on the main window (ie, a separator).
		QMap<int, int> d_sizes_at_press;

		void
		schedule_apply();

		void
		apply();

		/**
		 * Current size of each area that has a visible, docked, tracked dock.
		 */
		QMap<int, int>
		current_sizes() const;

		void
		save_changed_sizes();
	};


	/**
	 * Main-window style that makes the separators between docks and the central widget easy to
	 * grab: macOS uses a 1 pixel separator, this uses SEPARATOR_EXTENT pixels, painted as a thin
	 * centred line (highlighted on hover). Set only on the QMainWindow (QWidget::setStyle does not
	 * propagate to children).
	 */
	class DockSeparatorStyle :
			public QProxyStyle
	{
	public:

		static const int SEPARATOR_EXTENT = 7;

		int
		pixelMetric(
				PixelMetric metric,
				const QStyleOption *option = nullptr,
				const QWidget *widget = nullptr) const override;

		void
		drawPrimitive(
				PrimitiveElement element,
				const QStyleOption *option,
				QPainter *painter,
				const QWidget *widget = nullptr) const override;
	};


	/**
	 * Wraps @a widget in a frameless, resizable scroll area, so a dock holding it can be made
	 * narrower (or shorter) than the widget's minimum size - scroll bars appear instead of the
	 * dock refusing to shrink.
	 */
	QScrollArea *
	wrap_in_scroll_area(
			QWidget *widget,
			QWidget *parent);
}

#endif // GPLATES_QT_WIDGETS_DOCKLAYOUT_H
