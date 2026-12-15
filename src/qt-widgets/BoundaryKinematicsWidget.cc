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
#include <cmath>
#include <QClipboard>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "BoundaryKinematicsWidget.h"

#include "GlobeAndMapWidget.h"
#include "GlobeCanvas.h"
#include "MapCanvas.h"
#include "MapView.h"
#include "ReconstructionViewWidget.h"
#include "ViewportWindow.h"

#include "gui/FeatureFocus.h"
#include "gui/Map.h"
#include "gui/MapProjection.h"

#include "maths/LatLonPoint.h"

#include "presentation/ViewState.h"

#include "utils/Earth.h"


namespace
{
	/**
	 * A click on a plate polygon counts as a click on its boundary if it is within this many
	 * times the canvas's click tolerance (3 pixels) of the polygon's edge.
	 */
	const double PLATE_EDGE_PROXIMITY_FACTOR = 3.0;

	/**
	 * The plain text as HTML: the first line (the boundary) in bold.
	 */
	QString
	to_html(
			const QString &plain_text)
	{
		QStringList lines = plain_text.split('\n');
		for (QString &line : lines)
		{
			line = line.toHtmlEscaped();
		}
		if (!lines.isEmpty())
		{
			lines.front() = "<b>" + lines.front() + "</b>";
		}
		return lines.join("<br>");
	}
}


GPlatesQtWidgets::BoundaryKinematicsWidget::BoundaryKinematicsWidget(
		ViewportWindow &viewport_window,
		QWidget *parent_) :
	QWidget(parent_),
	d_view_state(viewport_window.get_view_state()),
	d_globe_and_map_widget(viewport_window.reconstruction_view_widget().globe_and_map_widget()),
	d_point_readout(viewport_window.get_view_state()),
	d_click_proximity(0.0),
	d_update_pending(false),
	d_contents(new QWidget(this)),
	d_text_label(new QLabel(d_contents)),
	d_copy_button(new QToolButton(d_contents))
{
	setObjectName("BoundaryKinematicsWidget");

	QVBoxLayout *outer_layout = new QVBoxLayout(this);
	outer_layout->setContentsMargins(0, 0, 0, 0);
	outer_layout->addWidget(d_contents);

	// A smaller font: the Task Panel is narrow and short.
	QFont small_font = font();
	if (small_font.pointSizeF() > 0)
	{
		small_font.setPointSizeF((std::max)(9.0, small_font.pointSizeF() - 2));
	}
	QFont title_font = small_font;
	title_font.setBold(true);

	QLabel *title_label = new QLabel(tr("Boundary kinematics"), d_contents);
	title_label->setFont(title_font);

	d_copy_button->setFont(small_font);
	d_copy_button->setText(tr("Copy"));
	d_copy_button->setToolTip(tr("Copy the boundary kinematics as text"));
	d_copy_button->setAutoRaise(true);
	d_copy_button->setFocusPolicy(Qt::NoFocus);

	QHBoxLayout *title_layout = new QHBoxLayout();
	title_layout->setContentsMargins(0, 0, 0, 0);
	title_layout->setSpacing(2);
	title_layout->addWidget(title_label, 1);
	title_layout->addWidget(d_copy_button);

	d_text_label->setFont(small_font);
	d_text_label->setTextFormat(Qt::RichText);
	d_text_label->setWordWrap(true);
	d_text_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d_text_label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	d_text_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_text_label->setToolTip(
			tr("At the point on the boundary nearest the click. Converging/diverging: the motion of the "
				"right plate relative to the left plate, across the boundary; parallel: along it; "
				"obliquity: its angle from the boundary normal. Plate velocities are absolute (relative "
				"to the anchor plate), from 1 Myr stage rotations (t+1 to t). Overriding and subducting "
				"plates come from the subduction zone's polarity."));

	QVBoxLayout *contents_layout = new QVBoxLayout(d_contents);
	contents_layout->setContentsMargins(2, 6, 2, 2);
	contents_layout->setSpacing(2);
	contents_layout->addLayout(title_layout);
	contents_layout->addWidget(d_text_label);

	d_contents->hide();

	QObject::connect(d_copy_button, &QToolButton::clicked, this, &BoundaryKinematicsWidget::copy_text);

	// Remember where the user clicks, before the Choose Feature tool changes the focus (it is
	// connected later) - and recalculate afterwards, as a click on another part of the same
	// boundary does not change the focus.
	QObject::connect(
			&d_globe_and_map_widget.get_globe_canvas(),
			&GlobeCanvas::mouse_clicked,
			this,
			&BoundaryKinematicsWidget::handle_globe_clicked);
	QObject::connect(
			&d_globe_and_map_widget.get_map_view(),
			&MapView::mouse_clicked,
			this,
			&BoundaryKinematicsWidget::handle_map_clicked);

	// The focus also changes when the reconstruction does (a new geometry for the same feature).
	GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
	QObject::connect(
			&feature_focus,
			&GPlatesGui::FeatureFocus::focus_changed,
			this,
			&BoundaryKinematicsWidget::handle_focus_changed);
	QObject::connect(
			&feature_focus,
			&GPlatesGui::FeatureFocus::focused_feature_modified,
			this,
			&BoundaryKinematicsWidget::handle_focus_changed);
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::handle_globe_clicked(
		const GPlatesMaths::PointOnSphere &click_pos_on_globe,
		const GPlatesMaths::PointOnSphere &oriented_click_pos_on_globe,
		bool is_on_globe,
		Qt::MouseButton button,
		Qt::KeyboardModifiers)
{
	if (button != Qt::LeftButton ||
		!is_on_globe)
	{
		return;
	}

	set_click_point(
			oriented_click_pos_on_globe,
			d_globe_and_map_widget.get_globe_canvas().current_proximity_inclusion_threshold(click_pos_on_globe));
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::handle_map_clicked(
		const QPointF &click_point_on_scene,
		bool is_on_surface,
		Qt::MouseButton button,
		Qt::KeyboardModifiers)
{
	if (button != Qt::LeftButton ||
		!is_on_surface)
	{
		return;
	}

	// The same conversion as the map's canvas tools.
	MapView &map_view = d_globe_and_map_widget.get_map_view();
	const boost::optional<GPlatesMaths::LatLonPoint> click_lat_lon =
			map_view.map_canvas().map().projection().inverse_transform(click_point_on_scene);
	if (!click_lat_lon)
	{
		return;
	}

	const GPlatesMaths::PointOnSphere click_point = GPlatesMaths::make_point_on_sphere(click_lat_lon.get());
	set_click_point(click_point, map_view.current_proximity_inclusion_threshold(click_point));
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::set_click_point(
		const GPlatesMaths::PointOnSphere &click_point,
		const double &proximity_inclusion_threshold)
{
	d_click_point = click_point;

	// The threshold is the cosine of the click tolerance angle.
	const double tolerance = std::acos((std::max)(-1.0, (std::min)(1.0, proximity_inclusion_threshold)));
	d_click_proximity = PLATE_EDGE_PROXIMITY_FACTOR * tolerance;

	request_update();
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::handle_focus_changed(
		GPlatesGui::FeatureFocus &)
{
	request_update();
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::request_update()
{
	if (d_update_pending)
	{
		return;
	}
	d_update_pending = true;

	// The Current Feature page is not showing: update when it is.
	if (!isVisible())
	{
		return;
	}

	// Next event-loop turn: after the click has changed the focus, and only once for several
	// signals (eg, a click that also changes the focus).
	QTimer::singleShot(0, this, &BoundaryKinematicsWidget::update_kinematics);
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::showEvent(
		QShowEvent *show_event)
{
	QWidget::showEvent(show_event);

	if (d_update_pending)
	{
		QTimer::singleShot(0, this, &BoundaryKinematicsWidget::update_kinematics);
	}
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::update_kinematics()
{
	if (!d_update_pending)
	{
		return;
	}
	d_update_pending = false;

	const GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
	if (!feature_focus.is_valid() ||
		!d_click_point)
	{
		d_plain_text.clear();
		d_contents->hide();
		return;
	}

	const boost::optional<GPlatesAppLogic::PointKinematics::BoundaryKinematics> kinematics =
			d_point_readout.calculate_boundary_kinematics(
					feature_focus.focused_feature(),
					d_click_point.get(),
					d_click_proximity);
	if (!kinematics)
	{
		d_plain_text.clear();
		d_contents->hide();
		return;
	}

	d_plain_text = d_point_readout.get_boundary_kinematics_text(kinematics.get());

	// Eg, the feature was chosen in Feature Search, long after a click somewhere else.
	const double far_from_click = (std::max)(5 * d_click_proximity, 0.02/*radians, ~130 km*/);
	if (kinematics->distance_from_click > far_from_click)
	{
		d_plain_text += "\n" + tr("(the point nearest the last click, %1 km away)")
				.arg(static_cast<int>(kinematics->distance_from_click * GPlatesUtils::Earth::EQUATORIAL_RADIUS_KMS + 0.5));
	}

	d_text_label->setText(to_html(d_plain_text));
	d_contents->show();
}


void
GPlatesQtWidgets::BoundaryKinematicsWidget::copy_text()
{
	if (!d_plain_text.isEmpty())
	{
		QGuiApplication::clipboard()->setText(d_plain_text);
	}
}
