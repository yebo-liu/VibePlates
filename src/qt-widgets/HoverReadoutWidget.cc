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

#include <QEvent>
#include <QFontMetrics>
#include <QResizeEvent>
#include <QShowEvent>

#include "HoverReadoutWidget.h"

#include "app-logic/ApplicationState.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayers.h"


GPlatesQtWidgets::HoverReadoutWidget::HoverReadoutWidget(
		GPlatesPresentation::ViewState &view_state,
		QWidget *parent_) :
	QLabel(parent_),
	d_point_readout(view_state),
	d_out_of_date(false),
	d_coordinates_widget(nullptr)
{
	setObjectName("HoverReadout");
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	setTextFormat(Qt::PlainText);
	setContentsMargins(2, 0, 2, 0);

	// Throttle: the first mouse move after a pause starts the timer, and the readout is updated
	// (for the latest position) when it fires - so at most one update per interval, and none
	// while the mouse is still.
	d_update_timer.setSingleShot(true);
	d_update_timer.setInterval(UPDATE_INTERVAL_MS);
	QObject::connect(&d_update_timer, &QTimer::timeout, this, &HoverReadoutWidget::update_readout);

	// The plates, velocities and raster change with each reconstruction (time, anchor, edits).
	QObject::connect(
			&view_state.get_application_state(),
			&GPlatesAppLogic::ApplicationState::reconstructed,
			this,
			&HoverReadoutWidget::handle_reconstructed);
	QObject::connect(
			&view_state.get_visual_layers(),
			&GPlatesPresentation::VisualLayers::changed,
			this,
			&HoverReadoutWidget::handle_layers_changed);
}


QSize
GPlatesQtWidgets::HoverReadoutWidget::minimumSizeHint() const
{
	// Enough for a plate ID and a speed ("801 · 6.9 cm/yr"); longer texts are shortened to fit.
	const QFontMetrics font_metrics = fontMetrics();
	return QSize(
			font_metrics.horizontalAdvance(QString("0000 ") + QChar(0x00B7) + " 00.0 cm/yr") + 6,
			QLabel::minimumSizeHint().height());
}


QSize
GPlatesQtWidgets::HoverReadoutWidget::sizeHint() const
{
	const QFontMetrics font_metrics = fontMetrics();
	return QSize(
			font_metrics.horizontalAdvance(
					QString("801 Australia ") + QChar(0x00B7) + " 10.00 cm/yr " + QChar(0x2192) + " 359" +
							QChar(0x00B0) + " " + QChar(0x00B7) + " 1234.5") + 6,
			QLabel::sizeHint().height());
}


void
GPlatesQtWidgets::HoverReadoutWidget::set_coordinates_widget(
		QWidget *coordinates_widget)
{
	d_coordinates_widget = coordinates_widget;
	if (d_coordinates_widget)
	{
		d_coordinates_widget->installEventFilter(this);
	}
}


bool
GPlatesQtWidgets::HoverReadoutWidget::are_coordinates_hidden() const
{
	// Hidden explicitly (by the view bar, when the window is narrow).
	return d_coordinates_widget && d_coordinates_widget->isHidden();
}


bool
GPlatesQtWidgets::HoverReadoutWidget::eventFilter(
		QObject *watched,
		QEvent *event)
{
	// The mouse coordinates were shown or hidden (a narrow window): add or drop the position.
	if (watched == d_coordinates_widget &&
		(event->type() == QEvent::Show || event->type() == QEvent::Hide))
	{
		request_update();
	}

	return QLabel::eventFilter(watched, event);
}


void
GPlatesQtWidgets::HoverReadoutWidget::set_globe_pointer_position(
		const GPlatesMaths::PointOnSphere &position,
		bool is_on_globe)
{
	// Off the globe the position is the nearest point on its horizon - not under the mouse.
	set_pointer_position(is_on_globe ? boost::make_optional(position) : boost::none);
}


void
GPlatesQtWidgets::HoverReadoutWidget::set_map_pointer_position(
		const boost::optional<GPlatesMaths::LatLonPoint> &position,
		bool is_on_map)
{
	if (!position || !is_on_map)
	{
		set_pointer_position(boost::none);
		return;
	}

	set_pointer_position(GPlatesMaths::make_point_on_sphere(position.get()));
}


void
GPlatesQtWidgets::HoverReadoutWidget::set_pointer_position(
		const boost::optional<GPlatesMaths::PointOnSphere> &position)
{
	if (position == d_pointer_position)
	{
		return;
	}

	d_pointer_position = position;
	request_update();
}


void
GPlatesQtWidgets::HoverReadoutWidget::request_update()
{
	d_out_of_date = true;

	// Not shown (eg, a narrow window hides it): catch up when shown again.
	if (!isVisible())
	{
		return;
	}

	if (!d_update_timer.isActive())
	{
		d_update_timer.start();
	}
}


void
GPlatesQtWidgets::HoverReadoutWidget::handle_reconstructed(
		GPlatesAppLogic::ApplicationState &)
{
	d_point_readout.invalidate();

	// Only re-read if something is shown for a point (a still mouse over the globe while the
	// time changes still shows the right plate).
	if (d_pointer_position)
	{
		request_update();
	}
}


void
GPlatesQtWidgets::HoverReadoutWidget::handle_layers_changed()
{
	d_point_readout.invalidate();

	if (d_pointer_position)
	{
		request_update();
	}
}


void
GPlatesQtWidgets::HoverReadoutWidget::update_readout()
{
	if (!d_out_of_date)
	{
		return;
	}
	d_out_of_date = false;

	if (!d_pointer_position)
	{
		d_compact_texts.clear();
		show_compact_text();
		setToolTip(QString());
		return;
	}

	const GPlatesGui::PointReadout::Result result = d_point_readout.query(d_pointer_position.get());

	d_compact_texts = GPlatesGui::PointReadout::get_compact_texts(result);
	if (d_compact_texts.isEmpty() && result.has_sources)
	{
		d_compact_texts << QString(QChar(0x2014));  // em dash: nothing here
	}

	// No room for the mouse coordinates: show the position here too, while it fits - but not at
	// the cost of the velocity (the shortest text, the plate ID alone, never gets the position).
	if (are_coordinates_hidden())
	{
		const QString position = GPlatesGui::PointReadout::format_lat_lon(d_pointer_position.get());
		QStringList with_position;
		const int count = (d_compact_texts.size() > 1) ? d_compact_texts.size() - 1 : d_compact_texts.size();
		for (int n = 0; n < count; ++n)
		{
			with_position << position + "  " + d_compact_texts[n];
		}
		if (with_position.isEmpty())
		{
			with_position << position;
		}
		d_compact_texts = with_position + d_compact_texts;
	}

	show_compact_text();

	setToolTip(result.has_sources ? d_point_readout.get_full_text(result, d_pointer_position.get()) : QString());
}


void
GPlatesQtWidgets::HoverReadoutWidget::show_compact_text()
{
	if (d_compact_texts.isEmpty())
	{
		setText(QString());
		return;
	}

	const QFontMetrics font_metrics = fontMetrics();
	const int available_width = contentsRect().width();
	for (const QString &text : d_compact_texts)
	{
		if (font_metrics.horizontalAdvance(text) <= available_width)
		{
			setText(text);
			return;
		}
	}

	setText(font_metrics.elidedText(d_compact_texts.back(), Qt::ElideRight, available_width));
}


void
GPlatesQtWidgets::HoverReadoutWidget::resizeEvent(
		QResizeEvent *resize_event)
{
	QLabel::resizeEvent(resize_event);
	show_compact_text();
}


void
GPlatesQtWidgets::HoverReadoutWidget::showEvent(
		QShowEvent *show_event)
{
	QLabel::showEvent(show_event);

	if (d_out_of_date && !d_update_timer.isActive())
	{
		d_update_timer.start();
	}
}
