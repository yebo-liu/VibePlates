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
#include <QAction>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QSettings>
#include <QToolTip>

#include "TimelineStrip.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"

#include "gui/AnimationController.h"
#include "gui/FeatureFocus.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayers.h"


namespace
{
	const char *const SETTINGS_KEY_VISIBLE = "gplates_cc/timeline/visible";
	const char *const SETTINGS_KEY_SHOW_POLE_TIMES = "gplates_cc/timeline/show_pole_times";
	const char *const SETTINGS_KEY_SHOW_HAND_OFF_AGES = "gplates_cc/timeline/show_hand_off_ages";

	//! Space at the left and right ends, so the current-time marker is never cut off.
	const int SIDE_MARGIN = 6;
	//! Height of the lane above the band where pole and hand-off ticks are drawn.
	const int MARKER_LANE_HEIGHT = 7;
	const int BAND_HEIGHT = 16;
	//! Length of the major age ticks below the band.
	const int AXIS_TICK_LENGTH = 3;

	//! Units narrower than this (median, in pixels) are too fine: use the next coarser level.
	const double MIN_MEDIAN_UNIT_WIDTH = 14.0;
	//! Age labels need at least this much room (pixels from one to the next).
	const int MIN_AXIS_LABEL_SPACING = 50;
	//! A click this close (pixels) to a pole or hand-off tick, in the tick lane, goes to that tick.
	const int MARKER_SNAP_DISTANCE = 4;
	//! The lane is a small target: clicks this far (pixels) into the band still count as on it.
	const int MARKER_LANE_SLACK = 3;
	//! A press that moves at most this far (pixels) is a click, not a drag (smaller than Qt's
	//! start-drag distance, which would make scrubbing feel stuck).
	const int CLICK_WOBBLE_DISTANCE = 2;

	//! Applying dragged times at most this often (ms), with the latest time, keeps scrubbing smooth.
	const int APPLY_INTERVAL_MS = 15;
	const int MARKER_REFRESH_DELAY_MS = 150;


	/**
	 * An age in Ma without trailing zeros (eg, "120", "52.2"), at most @a decimals decimals.
	 */
	QString
	format_age(
			const double &age,
			int decimals = 2)
	{
		QString text = QString::number(age, 'f', decimals);
		if (text.contains('.'))
		{
			while (text.endsWith('0'))
			{
				text.chop(1);
			}
			if (text.endsWith('.'))
			{
				text.chop(1);
			}
		}
		if (text == "-0")
		{
			text = "0";
		}
		return text;
	}


	/**
	 * Perceived lightness (0-1) of a colour, to choose black or white text over it.
	 */
	double
	get_lightness(
			const QColor &colour)
	{
		return (0.299 * colour.redF() + 0.587 * colour.greenF() + 0.114 * colour.blueF());
	}


	/**
	 * A "nice" step (1, 2, 5 times a power of ten) of at least @a minimum_step.
	 */
	double
	get_nice_step(
			const double &minimum_step)
	{
		if (!(minimum_step > 0))
		{
			return 1.0;
		}

		const double power = std::pow(10.0, std::floor(std::log10(minimum_step)));
		static const double MULTIPLES[] = { 1.0, 2.0, 5.0, 10.0 };
		for (const double multiple : MULTIPLES)
		{
			if (multiple * power >= minimum_step - 1e-9 * power)
			{
				return multiple * power;
			}
		}
		return 10.0 * power;
	}


	/**
	 * The macOS system blue (the default accent colour), for the current time and the tick under
	 * the mouse. Not QPalette::Highlight: on macOS that is the pale text-selection colour, and it
	 * turns grey in inactive windows - several windows side by side are the norm, and the current
	 * time should read the same in all of them.
	 */
	QColor
	get_accent_colour(
			const QPalette &palette)
	{
		const bool dark_mode = get_lightness(palette.color(QPalette::Window)) < 0.5;
		return dark_mode ? QColor(10, 132, 255) : QColor(0, 122, 255);
	}


	bool
	is_multiple_of(
			const double &value,
			const double &step)
	{
		const double ratio = value / step;
		return std::fabs(ratio - std::floor(ratio + 0.5)) < 1e-6;
	}
}


GPlatesQtWidgets::TimelineStrip::TimelineStrip(
		GPlatesPresentation::ViewState &view_state,
		QWidget *parent_) :
	QWidget(parent_),
	d_view_state(view_state),
	d_application_state(view_state.get_application_state()),
	d_animation_controller(view_state.get_animation_controller()),
	d_show_action(new QAction(tr("Show &Timeline"), this)),
	d_show_pole_times(true),
	d_show_hand_off_ages(true),
	d_markers_out_of_date(true),
	d_dragging(false),
	d_drag_started(false),
	d_drag_time(0.0)
{
	setObjectName("TimelineStrip");
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	// Never take keyboard focus (plain-key shortcuts must keep working).
	setFocusPolicy(Qt::NoFocus);
	setMouseTracking(true);

	QSettings settings;
	d_show_pole_times = settings.value(SETTINGS_KEY_SHOW_POLE_TIMES, true).toBool();
	d_show_hand_off_ages = settings.value(SETTINGS_KEY_SHOW_HAND_OFF_AGES, true).toBool();
	const bool shown = settings.value(SETTINGS_KEY_VISIBLE, true).toBool();

	d_show_action->setObjectName("action_Show_Timeline");
	d_show_action->setCheckable(true);
	d_show_action->setChecked(shown);
	d_show_action->setStatusTip(
			tr("Show the geological timescale under the time bar: click or drag on it to set the "
				"reconstruction time"));
	QObject::connect(d_show_action, &QAction::toggled, this, &TimelineStrip::set_shown);
	setVisible(shown);

	d_marker_refresh_timer.setSingleShot(true);
	d_marker_refresh_timer.setInterval(MARKER_REFRESH_DELAY_MS);
	QObject::connect(&d_marker_refresh_timer, &QTimer::timeout, this, &TimelineStrip::refresh_markers);

	d_apply_timer.setSingleShot(true);
	d_apply_timer.setInterval(APPLY_INTERVAL_MS);
	QObject::connect(&d_apply_timer, &QTimer::timeout, this, &TimelineStrip::apply_pending_time);

	// Redraw when the time or the time range changes.
	QObject::connect(&d_animation_controller, SIGNAL(view_time_changed(double)), this, SLOT(update()));
	QObject::connect(&d_animation_controller, SIGNAL(start_time_changed(double)), this, SLOT(update()));
	QObject::connect(&d_animation_controller, SIGNAL(end_time_changed(double)), this, SLOT(update()));

	// The markers change with the selected plate, the loaded files and the visible topology layers,
	// and when rotations or topologies are edited (a reconstruction at an unchanged time).
	GPlatesGui::FeatureFocus &feature_focus = view_state.get_feature_focus();
	QObject::connect(&feature_focus, SIGNAL(focus_changed(GPlatesGui::FeatureFocus &)),
			this, SLOT(schedule_marker_refresh()));
	QObject::connect(&feature_focus, SIGNAL(focused_feature_modified(GPlatesGui::FeatureFocus &)),
			this, SLOT(schedule_marker_refresh()));
	QObject::connect(&d_application_state.get_feature_collection_file_state(),
			SIGNAL(file_state_changed(GPlatesAppLogic::FeatureCollectionFileState &)),
			this, SLOT(schedule_marker_refresh()));
	QObject::connect(&d_application_state, SIGNAL(reconstructed(GPlatesAppLogic::ApplicationState &)),
			this, SLOT(handle_reconstructed()));
	GPlatesPresentation::VisualLayers &visual_layers = view_state.get_visual_layers();
	QObject::connect(&visual_layers, SIGNAL(layer_added(size_t)), this, SLOT(schedule_marker_refresh()));
	QObject::connect(&visual_layers, SIGNAL(layer_removed(size_t)), this, SLOT(schedule_marker_refresh()));
	QObject::connect(&visual_layers, SIGNAL(layer_modified(size_t)), this, SLOT(schedule_marker_refresh()));
}


void
GPlatesQtWidgets::TimelineStrip::install_view_menu_action(
		QMainWindow &main_window)
{
	TimelineStrip *strip = main_window.findChild<TimelineStrip *>();
	QMenu *view_menu = main_window.findChild<QMenu *>("menu_View");
	if (!strip || !view_menu)
	{
		return;
	}

	// After View > Show Stars, else at the end.
	QAction *before = NULL;
	const QList<QAction *> actions = view_menu->actions();
	for (int n = 0; n + 1 < actions.size(); ++n)
	{
		if (actions[n]->objectName() == "action_Show_Stars")
		{
			before = actions[n + 1];
			break;
		}
	}
	view_menu->insertAction(before, strip->d_show_action);
}


QSize
GPlatesQtWidgets::TimelineStrip::sizeHint() const
{
	return QSize(300, get_geometry().bottom);
}


QSize
GPlatesQtWidgets::TimelineStrip::minimumSizeHint() const
{
	return QSize(60, get_geometry().bottom);
}


void
GPlatesQtWidgets::TimelineStrip::set_shown(
		bool shown)
{
	if (d_show_action->isChecked() != shown)
	{
		d_show_action->setChecked(shown);  // Comes back here.
		return;
	}

	setVisible(shown);
	QSettings().setValue(SETTINGS_KEY_VISIBLE, shown);
}


void
GPlatesQtWidgets::TimelineStrip::schedule_marker_refresh()
{
	d_markers_out_of_date = true;
	if (isVisible())
	{
		d_marker_refresh_timer.start();
	}
}


void
GPlatesQtWidgets::TimelineStrip::handle_reconstructed()
{
	const double time = d_application_state.get_current_reconstruction_time();
	if (d_last_reconstruction_time &&
		std::fabs(d_last_reconstruction_time.get() - time) < 1e-9)
	{
		schedule_marker_refresh();
	}
	d_last_reconstruction_time = time;
}


void
GPlatesQtWidgets::TimelineStrip::refresh_markers()
{
	d_markers_out_of_date = false;

	d_plate_id = boost::none;
	d_pole_times.clear();
	if (d_show_pole_times)
	{
		const GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
		if (feature_focus.is_valid())
		{
			d_plate_id = GPlatesGui::RotationNavigation::get_reconstruction_plate_id(
					feature_focus.focused_feature());
			if (d_plate_id)
			{
				d_pole_times = GPlatesGui::RotationNavigation::get_pole_times(
						d_application_state.get_feature_collection_file_state(),
						d_plate_id.get());
			}
		}
	}

	d_hand_off_ages.clear();
	if (d_show_hand_off_ages)
	{
		d_hand_off_ages = GPlatesGui::RotationNavigation::get_hand_off_ages(d_view_state.get_visual_layers());
	}

	update();
}


GPlatesQtWidgets::TimelineStrip::Geometry
GPlatesQtWidgets::TimelineStrip::get_geometry() const
{
	const QFontMetrics axis_font_metrics(get_axis_font());

	Geometry geometry;
	geometry.left = SIDE_MARGIN;
	geometry.right = (std::max)(geometry.left + 1, width() - SIDE_MARGIN);
	geometry.lane_top = 0;
	geometry.lane_bottom = geometry.lane_top + MARKER_LANE_HEIGHT;
	geometry.band_top = geometry.lane_bottom;
	geometry.band_bottom = geometry.band_top + BAND_HEIGHT;
	geometry.axis_top = geometry.band_bottom;
	geometry.bottom = geometry.axis_top + AXIS_TICK_LENGTH + axis_font_metrics.height() + 1;
	return geometry;
}


void
GPlatesQtWidgets::TimelineStrip::get_time_range(
		double &left_time,
		double &right_time) const
{
	// Like the time slider: the start time is on the left.
	left_time = d_animation_controller.start_time();
	right_time = d_animation_controller.end_time();
	if (std::fabs(left_time - right_time) < 1e-6)
	{
		left_time += 1.0;
		right_time -= 1.0;
	}
}


double
GPlatesQtWidgets::TimelineStrip::time_to_x(
		const double &time,
		const Geometry &geometry) const
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	return geometry.left + (time - left_time) / (right_time - left_time) * (geometry.right - geometry.left);
}


double
GPlatesQtWidgets::TimelineStrip::x_to_time(
		const double &x,
		const Geometry &geometry) const
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	return left_time + (x - geometry.left) / (geometry.right - geometry.left) * (right_time - left_time);
}


double
GPlatesQtWidgets::TimelineStrip::get_time_per_pixel(
		const Geometry &geometry) const
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	return std::fabs(right_time - left_time) / (std::max)(1, geometry.right - geometry.left);
}


GPlatesGui::GeologicalTimescale::Level
GPlatesQtWidgets::TimelineStrip::choose_level(
		const Geometry &geometry) const
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);
	const double pixels_per_myr = 1.0 / get_time_per_pixel(geometry);

	static const GPlatesGui::GeologicalTimescale::Level FINEST_FIRST[] =
	{
		GPlatesGui::GeologicalTimescale::EPOCH_LEVEL,
		GPlatesGui::GeologicalTimescale::PERIOD_LEVEL
	};
	for (const GPlatesGui::GeologicalTimescale::Level level : FINEST_FIRST)
	{
		std::vector<double> widths;
		for (const GPlatesGui::GeologicalTimescale::Unit &unit : GPlatesGui::GeologicalTimescale::get_units(level))
		{
			if (unit.begin > min_time && unit.end < max_time)
			{
				widths.push_back((unit.begin - unit.end) * pixels_per_myr);
			}
		}
		if (widths.empty())
		{
			// Eg, only the future is shown.
			return level;
		}

		std::nth_element(widths.begin(), widths.begin() + widths.size() / 2, widths.end());
		if (widths[widths.size() / 2] >= MIN_MEDIAN_UNIT_WIDTH)
		{
			return level;
		}
	}

	return GPlatesGui::GeologicalTimescale::ERA_LEVEL;
}


boost::optional<GPlatesQtWidgets::TimelineStrip::Marker>
GPlatesQtWidgets::TimelineStrip::find_marker_at(
		const QPoint &pos,
		const Geometry &geometry) const
{
	if (pos.y() > geometry.lane_bottom + MARKER_LANE_SLACK)
	{
		return boost::none;
	}

	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);

	boost::optional<Marker> nearest;
	double nearest_distance = MARKER_SNAP_DISTANCE + 0.5;

	// Poles win over hand-offs within reach (they are fewer, drawn darker, and matter more).
	if (d_show_pole_times)
	{
		for (std::size_t n = 0; n < d_pole_times.size(); ++n)
		{
			const double pole_time = d_pole_times[n];
			const double distance = std::fabs(time_to_x(pole_time, geometry) - pos.x());
			if (pole_time >= min_time && pole_time <= max_time &&
				distance < nearest_distance)
			{
				nearest_distance = distance;
				nearest = Marker{ Marker::POLE, pole_time, pole_time, n };
			}
		}
	}
	if (d_show_hand_off_ages && !nearest)
	{
		for (std::size_t n = 0; n < d_hand_off_ages.size(); ++n)
		{
			const double age = d_hand_off_ages[n].age;
			const double distance = std::fabs(time_to_x(age, geometry) - pos.x());
			if (age >= min_time && age <= max_time &&
				distance < nearest_distance)
			{
				nearest_distance = distance;
				nearest = Marker{
						Marker::HAND_OFF,
						age,
						age + GPlatesGui::RotationNavigation::HAND_OFF_AGE_PROBE_OFFSET,
						n };
			}
		}
	}

	return nearest;
}


double
GPlatesQtWidgets::TimelineStrip::get_time_at(
		int x,
		const Geometry &geometry) const
{
	double left_time, right_time;
	get_time_range(left_time, right_time);

	// Round to a step you can still hit with the mouse.
	const double time_per_pixel = get_time_per_pixel(geometry);
	double step;
	if (time_per_pixel < 0.2)
	{
		step = 0.1;
	}
	else if (time_per_pixel <= 1.0)
	{
		step = 1.0;
	}
	else
	{
		step = get_nice_step(time_per_pixel);
	}

	double time = x_to_time(x, geometry);
	time = step * std::floor(time / step + 0.5);

	return (std::max)((std::min)(left_time, right_time), (std::min)(time, (std::max)(left_time, right_time)));
}


void
GPlatesQtWidgets::TimelineStrip::request_time(
		const double &time)
{
	d_drag_time = time;
	d_pending_time = time;
	update();
	if (!d_apply_timer.isActive())
	{
		d_apply_timer.start();
	}
}


void
GPlatesQtWidgets::TimelineStrip::apply_pending_time()
{
	d_apply_timer.stop();
	if (!d_pending_time)
	{
		return;
	}

	const double time = d_pending_time.get();
	d_pending_time = boost::none;
	// Reconstructs (synchronously). Mouse moves that arrive meanwhile only update d_pending_time.
	d_animation_controller.set_view_time(time);
}


void
GPlatesQtWidgets::TimelineStrip::mousePressEvent(
		QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton)
	{
		QWidget::mousePressEvent(event);
		return;
	}

	const Geometry geometry = get_geometry();
	const boost::optional<Marker> marker = find_marker_at(event->pos(), geometry);
	const double time = marker ? marker->target_time : get_time_at(event->pos().x(), geometry);

	d_dragging = true;
	// A click that wobbles by a pixel or two must not leave the tick it went to.
	d_drag_started = false;
	d_press_pos = event->pos();
	request_time(time);
	apply_pending_time();
	event->accept();
}


void
GPlatesQtWidgets::TimelineStrip::mouseMoveEvent(
		QMouseEvent *event)
{
	d_hover_pos = event->pos();

	if (d_dragging && (event->buttons() & Qt::LeftButton))
	{
		if (!d_drag_started &&
			(event->pos() - d_press_pos).manhattanLength() > CLICK_WOBBLE_DISTANCE)
		{
			d_drag_started = true;
		}
		if (d_drag_started)
		{
			request_time(get_time_at(event->pos().x(), get_geometry()));
		}
	}
	else
	{
		setCursor(find_marker_at(event->pos(), get_geometry()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
		update();
	}

	event->accept();
}


void
GPlatesQtWidgets::TimelineStrip::mouseReleaseEvent(
		QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && d_dragging)
	{
		d_dragging = false;
		apply_pending_time();
		update();
		event->accept();
		return;
	}

	QWidget::mouseReleaseEvent(event);
}


void
GPlatesQtWidgets::TimelineStrip::leaveEvent(
		QEvent *event)
{
	d_hover_pos = boost::none;
	update();
	QWidget::leaveEvent(event);
}


void
GPlatesQtWidgets::TimelineStrip::contextMenuEvent(
		QContextMenuEvent *event)
{
	QMenu menu(this);

	QAction *pole_times_action = menu.addAction(
			d_plate_id
					? tr("Pole Times of Selected Plate (%1)").arg(d_plate_id.get())
					: tr("Pole Times of Selected Plate"));
	pole_times_action->setCheckable(true);
	pole_times_action->setChecked(d_show_pole_times);
	pole_times_action->setStatusTip(tr("Ticks at the times of the selected plate's poles (keys [ and ])"));

	QAction *hand_off_ages_action = menu.addAction(tr("Topology Hand-off Ages"));
	hand_off_ages_action->setCheckable(true);
	hand_off_ages_action->setChecked(d_show_hand_off_ages);
	hand_off_ages_action->setStatusTip(
			tr("Fainter ticks where topologies of the visible topology layers begin or end (keys { and })"));

	menu.addSeparator();
	QAction *hide_action = menu.addAction(tr("Hide Timeline"));
	menu.addSeparator();
	QAction *source_action = menu.addAction(
			tr("Timescale: %1").arg(GPlatesGui::GeologicalTimescale::get_chart_version()));
	source_action->setEnabled(false);

	QAction *chosen = menu.exec(event->globalPos());
	if (chosen == pole_times_action || chosen == hand_off_ages_action)
	{
		d_show_pole_times = pole_times_action->isChecked();
		d_show_hand_off_ages = hand_off_ages_action->isChecked();
		QSettings settings;
		settings.setValue(SETTINGS_KEY_SHOW_POLE_TIMES, d_show_pole_times);
		settings.setValue(SETTINGS_KEY_SHOW_HAND_OFF_AGES, d_show_hand_off_ages);
		refresh_markers();
	}
	else if (chosen == hide_action)
	{
		set_shown(false);
	}
}


void
GPlatesQtWidgets::TimelineStrip::showEvent(
		QShowEvent *event)
{
	QWidget::showEvent(event);
	if (d_markers_out_of_date)
	{
		d_marker_refresh_timer.start();
	}
}


void
GPlatesQtWidgets::TimelineStrip::changeEvent(
		QEvent *event)
{
	if (event->type() == QEvent::FontChange ||
		event->type() == QEvent::StyleChange)
	{
		updateGeometry();
	}
	if (event->type() == QEvent::PaletteChange ||
		event->type() == QEvent::FontChange ||
		event->type() == QEvent::StyleChange)
	{
		update();
	}
	QWidget::changeEvent(event);
}


bool
GPlatesQtWidgets::TimelineStrip::event(
		QEvent *event)
{
	if (event->type() == QEvent::ToolTip)
	{
		QHelpEvent *help_event = static_cast<QHelpEvent *>(event);
		QRect tool_tip_rect;
		const QString text = get_tool_tip(help_event->pos(), tool_tip_rect);
		if (text.isEmpty())
		{
			QToolTip::hideText();
			event->ignore();
		}
		else
		{
			QToolTip::showText(help_event->globalPos(), text, this, tool_tip_rect);
		}
		return true;
	}

	return QWidget::event(event);
}


QString
GPlatesQtWidgets::TimelineStrip::get_marker_description(
		const Marker &marker) const
{
	if (marker.type == Marker::POLE)
	{
		return tr("Plate %1: pole at %2 Ma (%3 of %4)")
				.arg(d_plate_id ? d_plate_id.get() : 0)
				.arg(format_age(marker.age, 4))
				.arg(marker.index + 1)
				.arg(d_pole_times.size());
	}

	const GPlatesGui::RotationNavigation::HandOffAge &hand_off_age = d_hand_off_ages[marker.index];
	QStringList counts;
	if (hand_off_age.num_begin > 0)
	{
		counts << ((hand_off_age.num_begin == 1)
				? tr("1 topology begins")
				: tr("%1 topologies begin").arg(hand_off_age.num_begin));
	}
	if (hand_off_age.num_end > 0)
	{
		// "5 topologies begin, 16 end" rather than repeating "topologies".
		counts << (!counts.isEmpty()
				? tr("%1 end").arg(hand_off_age.num_end)
				: (hand_off_age.num_end == 1)
						? tr("1 topology ends")
						: tr("%1 topologies end").arg(hand_off_age.num_end));
	}
	return tr("Hand-off at %1 Ma: %2")
			.arg(format_age(marker.age, 4))
			.arg(counts.join(", "));
}


QString
GPlatesQtWidgets::TimelineStrip::get_tool_tip(
		const QPoint &pos,
		QRect &tool_tip_rect) const
{
	const Geometry geometry = get_geometry();

	const boost::optional<Marker> marker = find_marker_at(pos, geometry);
	if (marker)
	{
		const int x = static_cast<int>(std::floor(time_to_x(marker->age, geometry) + 0.5));
		tool_tip_rect = QRect(x - MARKER_SNAP_DISTANCE, 0, 2 * MARKER_SNAP_DISTANCE + 1,
				geometry.lane_bottom + MARKER_LANE_SLACK + 1);
		return get_marker_description(*marker) + "<br>" +
				((marker->type == Marker::POLE)
						? tr("Click to go there.")
						: tr("Click to go to %1 Ma, just older.").arg(format_age(marker->target_time, 4)));
	}

	const double age = x_to_time(pos.x(), geometry);
	const GPlatesGui::GeologicalTimescale::Unit *unit =
			GPlatesGui::GeologicalTimescale::find_unit(choose_level(geometry), age);
	if (!unit)
	{
		return QString();
	}

	const double x0 = time_to_x(unit->begin, geometry);
	const double x1 = time_to_x(unit->end, geometry);
	tool_tip_rect = QRect(
			QPoint(static_cast<int>(std::floor((std::min)(x0, x1))), 0),
			QPoint(static_cast<int>(std::ceil((std::max)(x0, x1))), height()));

	QString text = QString("<b>%1</b>").arg(unit->name.toHtmlEscaped());
	text += QString(" &nbsp;<span style='color:gray'>%1</span>").arg(
			unit->parents.isEmpty()
					? unit->rank.toHtmlEscaped()
					: tr("%1 of the %2").arg(unit->rank, unit->parents).toHtmlEscaped());
	text += "<br>" + tr("%1 to %2 Ma").arg(
			GPlatesGui::GeologicalTimescale::format_boundary_age(
					unit->begin, unit->begin_uncertainty, unit->begin_is_approximate),
			GPlatesGui::GeologicalTimescale::format_boundary_age(
					unit->end, unit->end_uncertainty, unit->end_is_approximate)).toHtmlEscaped();
	text += QString("<br><span style='color:gray'>%1</span>").arg(
			tr("Click or drag to set the time. %1").arg(GPlatesGui::GeologicalTimescale::get_chart_version())
					.toHtmlEscaped());
	return text;
}


QFont
GPlatesQtWidgets::TimelineStrip::get_band_font() const
{
	// 80% of the widget's font (macOS: about 10 pt), so that unit names fit the thin band.
	QFont band_font = font();
	if (band_font.pointSizeF() > 0)
	{
		band_font.setPointSizeF(band_font.pointSizeF() * 0.8);
	}
	else if (band_font.pixelSize() > 0)
	{
		band_font.setPixelSize((std::max)(8, static_cast<int>(band_font.pixelSize() * 0.8 + 0.5)));
	}
	return band_font;
}


QFont
GPlatesQtWidgets::TimelineStrip::get_axis_font() const
{
	return get_band_font();
}


void
GPlatesQtWidgets::TimelineStrip::paintEvent(
		QPaintEvent *event)
{
	QPainter painter(this);
	const Geometry geometry = get_geometry();

	const double current_time = d_dragging ? d_drag_time : d_animation_controller.view_time();

	paint_band(painter, geometry);
	paint_axis(painter, geometry, current_time);
	paint_markers(painter, geometry);

	// The hover line: where a click would go.
	if (d_hover_pos && !d_dragging &&
		!find_marker_at(d_hover_pos.get(), geometry))
	{
		QColor hover_colour = palette().color(QPalette::WindowText);
		hover_colour.setAlpha(110);
		painter.setPen(QPen(hover_colour, 1));
		const int x = d_hover_pos->x();
		if (x >= geometry.left && x <= geometry.right)
		{
			painter.drawLine(x, geometry.band_top, x, geometry.band_bottom - 1);
		}
	}

	paint_current_time(painter, geometry, current_time);
}


void
GPlatesQtWidgets::TimelineStrip::paint_band(
		QPainter &painter,
		const Geometry &geometry)
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);

	const QRectF band_rect(
			geometry.left, geometry.band_top,
			geometry.right - geometry.left, geometry.band_bottom - geometry.band_top);

	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	QPainterPath band_path;
	band_path.addRoundedRect(band_rect, 3, 3);
	painter.setClipPath(band_path);

	// Times outside the timescale (the future): the window colour, slightly darker.
	painter.fillRect(band_rect, palette().color(QPalette::Window).darker(108));
	painter.setRenderHint(QPainter::Antialiasing, false);

	const GPlatesGui::GeologicalTimescale::Level level = choose_level(geometry);
	const std::vector<GPlatesGui::GeologicalTimescale::Unit> &units = GPlatesGui::GeologicalTimescale::get_units(level);

	// Boundaries of the next coarser level are drawn darker.
	std::vector<double> coarser_boundaries;
	if (level != GPlatesGui::GeologicalTimescale::ERA_LEVEL)
	{
		const GPlatesGui::GeologicalTimescale::Level coarser_level =
				static_cast<GPlatesGui::GeologicalTimescale::Level>(level - 1);
		for (const GPlatesGui::GeologicalTimescale::Unit &unit : GPlatesGui::GeologicalTimescale::get_units(coarser_level))
		{
			coarser_boundaries.push_back(unit.begin);
		}
	}

	const QFont band_font = get_band_font();
	const QFontMetrics band_font_metrics(band_font);
	painter.setFont(band_font);

	for (const GPlatesGui::GeologicalTimescale::Unit &unit : units)
	{
		if (unit.begin <= min_time || unit.end >= max_time)
		{
			continue;
		}

		const double x_begin = time_to_x(unit.begin, geometry);
		const double x_end = time_to_x(unit.end, geometry);
		const double x0 = (std::max)(band_rect.left(), (std::min)(x_begin, x_end));
		const double x1 = (std::min)(band_rect.right(), (std::max)(x_begin, x_end));
		if (x1 <= x0)
		{
			continue;
		}

		const QRectF unit_rect(x0, band_rect.top(), x1 - x0, band_rect.height());
		painter.fillRect(unit_rect, unit.colour);

		// The older boundary of each unit (the younger one is the next unit's older boundary).
		if (unit.begin < max_time)
		{
			bool is_coarser_boundary = false;
			for (const double boundary : coarser_boundaries)
			{
				if (std::fabs(boundary - unit.begin) < 1e-6)
				{
					is_coarser_boundary = true;
					break;
				}
			}
			const int x = static_cast<int>(std::floor(x_begin + 0.5));
			painter.setPen(QPen(QColor(0, 0, 0, is_coarser_boundary ? 120 : 45), 1));
			painter.drawLine(x, geometry.band_top, x, geometry.band_bottom - 1);
		}

		// The name, the short name or the symbol: the longest that fits the visible part.
		const double available = x1 - x0 - 4;
		QString label;
		const QString *candidates[] = { &unit.name, &unit.short_name, &unit.symbol };
		for (const QString *candidate : candidates)
		{
			if (band_font_metrics.horizontalAdvance(*candidate) <= available)
			{
				label = *candidate;
				break;
			}
		}
		if (!label.isEmpty())
		{
			painter.setPen(get_lightness(unit.colour) < 0.5 ? QColor(255, 255, 255) : QColor(30, 30, 30));
			painter.drawText(unit_rect, Qt::AlignCenter, label);
		}
	}

	painter.restore();

	// A thin outline, as macOS draws around controls.
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	QColor outline = palette().color(QPalette::WindowText);
	outline.setAlpha(60);
	painter.setPen(QPen(outline, 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(band_rect.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
	painter.restore();
}


void
GPlatesQtWidgets::TimelineStrip::paint_axis(
		QPainter &painter,
		const Geometry &geometry,
		const double &current_time)
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);

	const QFont axis_font = get_axis_font();
	const QFontMetrics axis_font_metrics(axis_font);
	painter.setFont(axis_font);

	// Labelled ticks every 1, 2 or 5 times a power of ten Myr, far enough apart for their labels.
	const double time_per_pixel = get_time_per_pixel(geometry);
	const int widest_label =
			axis_font_metrics.horizontalAdvance(format_age(-(std::max)(std::fabs(min_time), std::fabs(max_time)), 1));
	const double step = get_nice_step((std::max)(MIN_AXIS_LABEL_SPACING, widest_label + 16) * time_per_pixel);
	// Unlabelled ticks between them.
	const double minor_step = is_multiple_of(step / std::pow(10.0, std::floor(std::log10(step))), 5.0)
			? step / 5.0
			: step / 2.0;

	QColor tick_colour = palette().color(QPalette::WindowText);
	tick_colour.setAlpha(130);
	QColor minor_tick_colour = tick_colour;
	minor_tick_colour.setAlpha(60);
	QColor label_colour = palette().color(QPalette::WindowText);
	label_colour.setAlpha(170);

	// The current time's label (drawn later) covers age labels.
	const QString current_label = format_age(current_time);
	QFont current_font = axis_font;
	current_font.setBold(true);
	const int current_label_width = QFontMetrics(current_font).horizontalAdvance(current_label) + 10;
	const double current_x = time_to_x(
			(std::max)(min_time, (std::min)(current_time, max_time)), geometry);
	const double current_label_left = (std::max)(0.0, (std::min)(
			current_x - current_label_width / 2.0, double(width() - current_label_width)));
	const double current_label_right = current_label_left + current_label_width;

	const long long first = static_cast<long long>(std::ceil(min_time / minor_step - 1e-9));
	const long long last = static_cast<long long>(std::floor(max_time / minor_step + 1e-9));
	if (last - first > 2000)
	{
		return;  // Never happens with a nice step; just a guard.
	}
	for (long long n = first; n <= last; ++n)
	{
		const double age = n * minor_step;
		const int x = static_cast<int>(std::floor(time_to_x(age, geometry) + 0.5));
		const bool major = is_multiple_of(age, step);

		painter.setPen(QPen(major ? tick_colour : minor_tick_colour, 1));
		painter.drawLine(x, geometry.axis_top, x, geometry.axis_top + (major ? AXIS_TICK_LENGTH : AXIS_TICK_LENGTH - 1));

		if (!major)
		{
			continue;
		}

		const QString label = format_age(age, 1);
		const int label_width = axis_font_metrics.horizontalAdvance(label);
		const int label_left = (std::max)(0, (std::min)(x - label_width / 2, width() - label_width));
		if (label_left < current_label_right + 2 && label_left + label_width > current_label_left - 2)
		{
			continue;
		}

		painter.setPen(label_colour);
		painter.drawText(
				QRect(label_left, geometry.axis_top + AXIS_TICK_LENGTH, label_width, axis_font_metrics.height()),
				Qt::AlignCenter, label);
	}
}


void
GPlatesQtWidgets::TimelineStrip::paint_markers(
		QPainter &painter,
		const Geometry &geometry)
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);

	const boost::optional<Marker> hovered_marker =
			(d_hover_pos && !d_dragging) ? find_marker_at(d_hover_pos.get(), geometry) : boost::optional<Marker>();

	const QColor text_colour = palette().color(QPalette::WindowText);

	// Hand-off ages: faint ticks at the bottom of the lane, taller where more topologies begin or end
	// (summed per pixel, so a model with hand-offs every Myr reads as a histogram, not a smear).
	if (d_show_hand_off_ages && !d_hand_off_ages.empty())
	{
		const int num_columns = width() + 1;
		std::vector<unsigned int> counts(num_columns, 0);
		for (const GPlatesGui::RotationNavigation::HandOffAge &hand_off_age : d_hand_off_ages)
		{
			if (hand_off_age.age < min_time || hand_off_age.age > max_time)
			{
				continue;
			}
			const int x = static_cast<int>(std::floor(time_to_x(hand_off_age.age, geometry) + 0.5));
			if (x >= 0 && x < num_columns)
			{
				counts[x] += (std::max)(1u, hand_off_age.num_begin + hand_off_age.num_end);
			}
		}

		for (int x = 0; x < num_columns; ++x)
		{
			if (counts[x] == 0)
			{
				continue;
			}
			// 1 topology: 1 pixel, 2-3: 2, 4-7: 3, 8 or more: 4.
			int tick_height = 1;
			while (tick_height < 4 && (1u << tick_height) <= counts[x])
			{
				++tick_height;
			}
			QColor colour = text_colour;
			colour.setAlpha(45 + 15 * tick_height);
			painter.fillRect(QRect(x, geometry.lane_bottom - tick_height, 1, tick_height), colour);
		}
	}

	// Pole times: dark ticks, full lane height and 2 pixels wide.
	if (d_show_pole_times)
	{
		QColor colour = text_colour;
		colour.setAlpha(230);
		for (const double pole_time : d_pole_times)
		{
			if (pole_time < min_time || pole_time > max_time)
			{
				continue;
			}
			const int x = static_cast<int>(std::floor(time_to_x(pole_time, geometry)));
			painter.fillRect(QRect(x, geometry.lane_top, 2, geometry.lane_bottom - geometry.lane_top), colour);
		}
	}

	// The tick under the mouse: wider, and continued across the band.
	if (hovered_marker &&
		hovered_marker->age >= min_time && hovered_marker->age <= max_time)
	{
		const QColor highlight = get_accent_colour(palette());
		const int x = static_cast<int>(std::floor(time_to_x(hovered_marker->age, geometry)));
		painter.fillRect(QRect(x - 1, geometry.lane_top, 4, geometry.lane_bottom - geometry.lane_top), highlight);
		QColor across = highlight;
		across.setAlpha(170);
		painter.setPen(QPen(across, 1));
		painter.drawLine(x, geometry.band_top, x, geometry.band_bottom - 1);
	}
}


void
GPlatesQtWidgets::TimelineStrip::paint_current_time(
		QPainter &painter,
		const Geometry &geometry,
		const double &current_time)
{
	double left_time, right_time;
	get_time_range(left_time, right_time);
	const double min_time = (std::min)(left_time, right_time);
	const double max_time = (std::max)(left_time, right_time);

	const double clamped_time = (std::max)(min_time, (std::min)(current_time, max_time));
	const double x = std::floor(time_to_x(clamped_time, geometry)) + 0.5;
	const QColor accent = get_accent_colour(palette());

	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);

	// A line across the band, with a light edge so it shows on any colour.
	painter.setPen(QPen(QColor(255, 255, 255, 200), 4));
	painter.drawLine(QPointF(x, geometry.band_top + 1), QPointF(x, geometry.band_bottom - 1));
	painter.setPen(QPen(accent, 2));
	painter.drawLine(QPointF(x, geometry.lane_top + 2), QPointF(x, geometry.band_bottom));

	// A handle above it, in the tick lane.
	QPolygonF handle;
	handle << QPointF(x - 5, geometry.lane_top) << QPointF(x + 5, geometry.lane_top)
			<< QPointF(x, geometry.lane_bottom);
	painter.setPen(Qt::NoPen);
	painter.setBrush(accent);
	painter.drawPolygon(handle);

	// The current time under it, on a pill.
	QFont current_font = get_axis_font();
	current_font.setBold(true);
	const QFontMetrics current_font_metrics(current_font);
	const QString label = format_age(current_time);
	const int label_width = current_font_metrics.horizontalAdvance(label) + 10;
	const double label_left = (std::max)(0.0, (std::min)(x - label_width / 2.0, double(width() - label_width)));
	const QRectF label_rect(
			label_left, geometry.axis_top + 1,
			label_width, geometry.bottom - geometry.axis_top - 1);
	painter.setBrush(accent);
	painter.drawRoundedRect(label_rect, label_rect.height() / 2, label_rect.height() / 2);
	painter.setFont(current_font);
	painter.setPen(Qt::white);
	painter.drawText(label_rect, Qt::AlignCenter, label);

	painter.restore();
}
