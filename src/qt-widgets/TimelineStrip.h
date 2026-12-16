/**
 * \file
 * A thin timeline under the time bar: the geological timescale (ICS chart colours) over the
 * animation's time range, age ticks, the current time, and the selected plate's pole times and
 * the topology hand-off ages as ticks. Clicking or dragging on it sets the reconstruction time.
 *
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

#ifndef GPLATES_QTWIDGETS_TIMELINESTRIP_H
#define GPLATES_QTWIDGETS_TIMELINESTRIP_H

#include <vector>
#include <boost/optional.hpp>
#include <QPoint>
#include <QTimer>
#include <QWidget>

#include "gui/GeologicalTimescale.h"
#include "gui/RotationNavigation.h"

#include "model/types.h"


class QAction;
class QMainWindow;

namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	class AnimationController;
}

namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesQtWidgets
{
	/**
	 * The timeline strip. It sits under the time bar of the ReconstructionViewWidget; its age
	 * range is the animation range (start time on the left, like the time slider).
	 *
	 * Shown or hidden with View > Show Timeline (remembered in QSettings). Right-click to choose
	 * which markers are drawn.
	 */
	class TimelineStrip :
			public QWidget
	{
		Q_OBJECT

	public:

		TimelineStrip(
				GPlatesPresentation::ViewState &view_state,
				QWidget *parent_ = NULL);

		/**
		 * Adds View > Show Timeline to @a main_window's View menu (after Show Stars), if
		 * @a main_window contains a TimelineStrip. Call after the menus are set up.
		 */
		static
		void
		install_view_menu_action(
				QMainWindow &main_window);

		QSize
		sizeHint() const override;

		QSize
		minimumSizeHint() const override;

	protected:

		void
		paintEvent(
				QPaintEvent *event) override;

		void
		mousePressEvent(
				QMouseEvent *event) override;

		void
		mouseMoveEvent(
				QMouseEvent *event) override;

		void
		mouseReleaseEvent(
				QMouseEvent *event) override;

		void
		leaveEvent(
				QEvent *event) override;

		void
		contextMenuEvent(
				QContextMenuEvent *event) override;

		void
		showEvent(
				QShowEvent *event) override;

		void
		changeEvent(
				QEvent *event) override;

		bool
		event(
				QEvent *event) override;

	private Q_SLOTS:

		void
		schedule_marker_refresh();

		void
		handle_reconstructed();

	private:

		//! A marker (tick) on the strip.
		struct Marker
		{
			enum Type { POLE, HAND_OFF };

			Type type;
			//! The age the tick is drawn at.
			double age;
			//! The time a click on the tick goes to (a hand-off: just older than its age).
			double target_time;
			//! Index in d_pole_times or d_hand_off_ages.
			std::size_t index;
		};

		//! Where things are drawn (recomputed from the widget's size and fonts).
		struct Geometry
		{
			int left;
			int right;
			int lane_top;
			int lane_bottom;
			int band_top;
			int band_bottom;
			int axis_top;
			int bottom;
		};

		void
		set_shown(
				bool shown);

		void
		refresh_markers();

		Geometry
		get_geometry() const;

		//! The age at the left edge (the animation start time) and at the right edge.
		void
		get_time_range(
				double &left_time,
				double &right_time) const;

		double
		time_to_x(
				const double &time,
				const Geometry &geometry) const;

		double
		x_to_time(
				const double &x,
				const Geometry &geometry) const;

		//! Myr per pixel.
		double
		get_time_per_pixel(
				const Geometry &geometry) const;

		//! The timescale level whose units are wide enough to read at the current range and width.
		GPlatesGui::GeologicalTimescale::Level
		choose_level(
				const Geometry &geometry) const;

		//! The marker (shown markers only) within snapping distance of @a pos, if any.
		boost::optional<Marker>
		find_marker_at(
				const QPoint &pos,
				const Geometry &geometry) const;

		//! The time a click or drag at @a x sets (rounded to a step that suits the zoom).
		double
		get_time_at(
				int x,
				const Geometry &geometry) const;

		void
		request_time(
				const double &time);

		void
		apply_pending_time();

		QString
		get_tool_tip(
				const QPoint &pos,
				QRect &tool_tip_rect) const;

		QString
		get_marker_description(
				const Marker &marker) const;

		QFont
		get_band_font() const;

		QFont
		get_axis_font() const;

		void
		paint_band(
				QPainter &painter,
				const Geometry &geometry);

		void
		paint_axis(
				QPainter &painter,
				const Geometry &geometry,
				const double &current_time);

		void
		paint_markers(
				QPainter &painter,
				const Geometry &geometry);

		void
		paint_current_time(
				QPainter &painter,
				const Geometry &geometry,
				const double &current_time);


		GPlatesPresentation::ViewState &d_view_state;
		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesGui::AnimationController &d_animation_controller;

		//! View > Show Timeline.
		QAction *d_show_action;

		bool d_show_pole_times;
		bool d_show_hand_off_ages;

		//! The selected plate (if any) and its pole times (ascending).
		boost::optional<GPlatesModel::integer_plate_id_type> d_plate_id;
		std::vector<double> d_pole_times;

		std::vector<GPlatesGui::RotationNavigation::HandOffAge> d_hand_off_ages;

		//! Coalesces the triggers of a marker refresh.
		QTimer d_marker_refresh_timer;
		bool d_markers_out_of_date;

		//! The reconstruction time at the last reconstruction (a reconstruction at the same time
		//! means something other than the time changed, eg a rotation was edited).
		boost::optional<double> d_last_reconstruction_time;

		//! While dragging: the time the strip shows, and the latest time not yet applied.
		bool d_dragging;
		//! Whether the mouse has moved far enough from where it was pressed to drag.
		bool d_drag_started;
		QPoint d_press_pos;
		double d_drag_time;
		boost::optional<double> d_pending_time;
		QTimer d_apply_timer;

		//! The mouse position while it is over the strip (for the hover line and marker highlight).
		boost::optional<QPoint> d_hover_pos;
	};
}

#endif // GPLATES_QTWIDGETS_TIMELINESTRIP_H
