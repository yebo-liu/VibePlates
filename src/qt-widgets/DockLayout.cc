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

#include <algorithm>
#include <QColor>
#include <QDockWidget>
#include <QEvent>
#include <QFrame>
#include <QMainWindow>
#include <QPainter>
#include <QScrollArea>
#include <QSettings>
#include <QStyleOption>
#include <QTimer>

#include "DockLayout.h"


namespace
{
	const Qt::DockWidgetArea AREAS[] =
	{
		Qt::LeftDockWidgetArea, Qt::RightDockWidgetArea, Qt::TopDockWidgetArea, Qt::BottomDockWidgetArea
	};

	bool
	is_side_area(
			Qt::DockWidgetArea area)
	{
		return area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
	}

	QString
	settings_key(
			Qt::DockWidgetArea area)
	{
		switch (area)
		{
		case Qt::LeftDockWidgetArea: return "gplates_cc/dock_size/left";
		case Qt::RightDockWidgetArea: return "gplates_cc/dock_size/right";
		case Qt::TopDockWidgetArea: return "gplates_cc/dock_size/top";
		default: return "gplates_cc/dock_size/bottom";
		}
	}
}


GPlatesQtWidgets::DockSizeKeeper::DockSizeKeeper(
		QMainWindow &main_window) :
	QObject(&main_window),
	d_main_window(main_window),
	d_apply_pending(false)
{
	d_main_window.installEventFilter(this);
}


void
GPlatesQtWidgets::DockSizeKeeper::track(
		QDockWidget *dock)
{
	if (!dock)
	{
		return;
	}
	d_docks.append(dock);

	QObject::connect(
			dock, &QDockWidget::visibilityChanged,
			this,
			[this](bool visible) { if (visible) schedule_apply(); });
	QObject::connect(
			dock, &QDockWidget::topLevelChanged,
			this,
			[this](bool floating) { if (!floating) schedule_apply(); });
}


bool
GPlatesQtWidgets::DockSizeKeeper::eventFilter(
		QObject *watched,
		QEvent *event)
{
	if (watched == &d_main_window)
	{
		switch (event->type())
		{
		case QEvent::Show:
			schedule_apply();
			break;

		case QEvent::MouseButtonPress:
			// Separators belong to the main window itself, so a separator drag starts and ends
			// with mouse events on the main window.
			d_sizes_at_press = current_sizes();
			break;

		case QEvent::MouseButtonRelease:
			save_changed_sizes();
			break;

		default:
			break;
		}
	}

	return QObject::eventFilter(watched, event);
}


void
GPlatesQtWidgets::DockSizeKeeper::schedule_apply()
{
	if (d_apply_pending)
	{
		return;
	}
	d_apply_pending = true;

	// Let the main window lay out the newly shown/docked panel first.
	QTimer::singleShot(0, this, [this]() { apply(); });
}


void
GPlatesQtWidgets::DockSizeKeeper::apply()
{
	d_apply_pending = false;
	if (!d_main_window.isVisible())
	{
		return;
	}

	QSettings settings;
	for (const Qt::DockWidgetArea area : AREAS)
	{
		const QVariant saved = settings.value(settings_key(area));
		int size;
		if (saved.isValid())
		{
			size = saved.toInt();
		}
		else if (area == Qt::RightDockWidgetArea)
		{
			size = DEFAULT_SIDE_WIDTH;
		}
		else if (area == Qt::BottomDockWidgetArea)
		{
			size = DEFAULT_BOTTOM_HEIGHT;  // the Clicked / Topology Sections tables: a few rows
		}
		else
		{
			continue;  // keep Qt's choice until the user sizes this area
		}

		const bool side = is_side_area(area);
		const Qt::Orientation orientation = side ? Qt::Horizontal : Qt::Vertical;

		QList<QDockWidget *> docks;
		int current_size = 0;
		for (const QPointer<QDockWidget> &dock : d_docks)
		{
			if (dock &&
				dock->isVisible() &&
				!dock->isFloating() &&
				d_main_window.dockWidgetArea(dock) == area)
			{
				docks.append(dock.data());
				current_size = (std::max)(current_size, side ? dock->width() : dock->height());
			}
		}
		if (docks.isEmpty())
		{
			continue;
		}

		// Not more than a fraction of the window, and not more than the central widget can give up
		// (QMainWindow::resizeDocks() ignores a size it can't honour, rather than clamping it).
		const int window_extent = side ? d_main_window.width() : d_main_window.height();
		size = (std::min)(size, static_cast<int>(MAX_WINDOW_FRACTION * window_extent));
		if (QWidget *central = d_main_window.centralWidget())
		{
			const int slack = side
					? central->width() - central->minimumSizeHint().width()
					: central->height() - central->minimumSizeHint().height();
			size = (std::min)(size, current_size + (std::max)(0, slack));
		}
		if (size <= 0 || size == current_size)
		{
			continue;
		}

		QList<int> sizes;
		for (int n = 0; n < docks.size(); ++n)
		{
			sizes.append(size);
		}
		d_main_window.resizeDocks(docks, sizes, orientation);
	}
}


QMap<int, int>
GPlatesQtWidgets::DockSizeKeeper::current_sizes() const
{
	QMap<int, int> sizes;
	for (const QPointer<QDockWidget> &dock : d_docks)
	{
		if (!dock || !dock->isVisible() || dock->isFloating())
		{
			continue;
		}
		const Qt::DockWidgetArea area = d_main_window.dockWidgetArea(dock);
		if (area == Qt::NoDockWidgetArea || sizes.contains(area))
		{
			continue;
		}
		sizes[area] = is_side_area(area) ? dock->width() : dock->height();
	}
	return sizes;
}


void
GPlatesQtWidgets::DockSizeKeeper::save_changed_sizes()
{
	const QMap<int, int> sizes = current_sizes();

	QSettings settings;
	for (auto it = sizes.constBegin(); it != sizes.constEnd(); ++it)
	{
		if (d_sizes_at_press.contains(it.key()) &&
			d_sizes_at_press.value(it.key()) != it.value())
		{
			settings.setValue(settings_key(static_cast<Qt::DockWidgetArea>(it.key())), it.value());
		}
	}
	d_sizes_at_press.clear();
}


int
GPlatesQtWidgets::DockSeparatorStyle::pixelMetric(
		PixelMetric metric,
		const QStyleOption *option,
		const QWidget *widget) const
{
	if (metric == PM_DockWidgetSeparatorExtent)
	{
		return SEPARATOR_EXTENT;
	}
	return QProxyStyle::pixelMetric(metric, option, widget);
}


void
GPlatesQtWidgets::DockSeparatorStyle::drawPrimitive(
		PrimitiveElement element,
		const QStyleOption *option,
		QPainter *painter,
		const QWidget *widget) const
{
	if (element != PE_IndicatorDockWidgetResizeHandle)
	{
		QProxyStyle::drawPrimitive(element, option, painter, widget);
		return;
	}

	// A thin line down the middle of the (wide, easy to grab) separator; stronger on hover.
	const QRect rect = option->rect;
	const bool hover = option->state & State_MouseOver;
	QColor colour = hover ? option->palette.color(QPalette::Highlight) : QColor(128, 128, 128, 90);
	const int thickness = hover ? 3 : 1;

	painter->save();
	painter->fillRect(rect, option->palette.window());
	if (rect.width() <= rect.height())
	{
		painter->fillRect(
				QRect(rect.center().x() - thickness / 2, rect.top(), thickness, rect.height()),
				colour);
	}
	else
	{
		painter->fillRect(
				QRect(rect.left(), rect.center().y() - thickness / 2, rect.width(), thickness),
				colour);
	}
	painter->restore();
}


QScrollArea *
GPlatesQtWidgets::wrap_in_scroll_area(
		QWidget *widget,
		QWidget *parent)
{
	QScrollArea *scroll = new QScrollArea(parent);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	scroll->setWidget(widget);
	return scroll;
}
