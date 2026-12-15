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
#include <limits>
#include <utility>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include "FrameStatsChartsWidget.h"


namespace
{
	bool
	is_finite(
			const double &value)
	{
		return std::isfinite(value);
	}

	/**
	 * The y range of a chart (padded a little), from all its values including the live values.
	 *
	 * A few far-off spikes (eg, a 1 Myr stage rotation going the long way round, hundreds of cm/yr)
	 * would flatten everything else, so values far outside the interquartile range are left off
	 * the scale - they are drawn as a small triangle at the edge (the hover readout has the value).
	 */
	std::pair<double, double>
	get_value_range(
			const GPlatesQtWidgets::FrameStatsChartsWidget::Chart &chart)
	{
		std::vector<double> values;
		for (const auto &line : chart.lines)
		{
			for (const double &value : line.values)
			{
				if (is_finite(value))
				{
					values.push_back(value);
				}
			}
			if (line.current_value && is_finite(line.current_value.get()))
			{
				values.push_back(line.current_value.get());
			}
		}
		if (values.empty())
		{
			return std::make_pair(0.0, 1.0);
		}
		std::sort(values.begin(), values.end());

		double min_value = values.front();
		double max_value = values.back();
		if (values.size() >= 8)
		{
			const double q1 = values[values.size() / 4];
			const double q3 = values[(3 * values.size()) / 4];
			const double median = values[values.size() / 2];
			const double spread = (std::max)({ q3 - q1, 0.05 * std::fabs(median), std::pow(10.0, -chart.decimals) });
			const double lower_fence = q1 - 6 * spread;
			const double upper_fence = q3 + 6 * spread;
			min_value = *std::lower_bound(values.begin(), values.end(), lower_fence);
			max_value = *(std::upper_bound(values.begin(), values.end(), upper_fence) - 1);
		}

		if (chart.include_zero)
		{
			min_value = (std::min)(min_value, 0.0);
			max_value = (std::max)(max_value, 0.0);
		}

		double span = max_value - min_value;
		if (span < std::pow(10.0, -chart.decimals))
		{
			const double pad = (std::max)(0.1 * std::fabs(max_value), std::pow(10.0, -chart.decimals));
			return std::make_pair(min_value - pad, max_value + pad);
		}

		const double pad = 0.06 * span;
		// Don't pad a non-negative quantity below zero.
		const double padded_min = (min_value >= 0 && min_value - pad < 0) ? 0.0 : min_value - pad;
		return std::make_pair(padded_min, max_value + pad);
	}

	QString
	format_value(
			const double &value,
			const GPlatesQtWidgets::FrameStatsChartsWidget::Chart &chart)
	{
		if (!is_finite(value))
		{
			return QString::fromUtf8("—");
		}
		QString text = QString::number(value, 'f', chart.decimals);
		if (chart.signed_values && value > 0)
		{
			text.prepend('+');
		}
		return text;
	}

	QString
	format_time(
			const double &time)
	{
		return QString::number(time, 'g', 6);
	}

	//! A "nice" tick step for the time axis so that ticks are at least @a min_spacing_time apart.
	double
	get_tick_step(
			const double &min_spacing_time)
	{
		static const double steps[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000 };
		for (const double step : steps)
		{
			if (step >= min_spacing_time)
			{
				return step;
			}
		}
		return 10000;
	}
}


GPlatesQtWidgets::FrameStatsChartsWidget::FrameStatsChartsWidget(
		QWidget *parent_) :
	QWidget(parent_),
	d_min_time(0),
	d_max_time(1)
{
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);
	setCursor(Qt::PointingHandCursor);
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	setMinimumWidth(0);
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::set_charts(
		const std::vector<Chart> &charts,
		const double &min_time,
		const double &max_time)
{
	const bool num_charts_changed = (charts.size() != d_charts.size());

	d_charts = charts;
	d_min_time = (std::min)(min_time, max_time);
	d_max_time = (std::max)(min_time, max_time);

	if (num_charts_changed)
	{
		updateGeometry();
	}
	update();
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::set_current_time(
		const double &time)
{
	d_current_time = time;
	update();
}


QFont
GPlatesQtWidgets::FrameStatsChartsWidget::get_small_font() const
{
	QFont small_font = font();
	if (small_font.pointSizeF() > 0)
	{
		small_font.setPointSizeF((std::max)(9.0, small_font.pointSizeF() - 2.0));
	}
	return small_font;
}


int
GPlatesQtWidgets::FrameStatsChartsWidget::get_row_height() const
{
	return QFontMetrics(get_small_font()).height() + 48;
}


int
GPlatesQtWidgets::FrameStatsChartsWidget::get_axis_height() const
{
	return QFontMetrics(get_small_font()).height() + 6;
}


int
GPlatesQtWidgets::FrameStatsChartsWidget::get_left_margin() const
{
	const QFontMetrics font_metrics(get_small_font());

	int max_width = font_metrics.horizontalAdvance("0.0");
	for (const Chart &chart : d_charts)
	{
		const std::pair<double, double> range = get_value_range(chart);
		max_width = (std::max)(max_width, font_metrics.horizontalAdvance(format_value(range.first, chart)));
		max_width = (std::max)(max_width, font_metrics.horizontalAdvance(format_value(range.second, chart)));
	}

	return max_width + 6;
}


QSize
GPlatesQtWidgets::FrameStatsChartsWidget::sizeHint() const
{
	return QSize(280, static_cast<int>(d_charts.size()) * get_row_height() + get_axis_height());
}


QSize
GPlatesQtWidgets::FrameStatsChartsWidget::minimumSizeHint() const
{
	return QSize(0, static_cast<int>(d_charts.size()) * get_row_height() + get_axis_height());
}


double
GPlatesQtWidgets::FrameStatsChartsWidget::time_to_x(
		const double &time) const
{
	const double left = get_left_margin();
	const double right = width() - 8;
	if (d_max_time - d_min_time <= 0)
	{
		return 0.5 * (left + right);
	}
	// Oldest on the left.
	return left + (d_max_time - time) / (d_max_time - d_min_time) * (right - left);
}


double
GPlatesQtWidgets::FrameStatsChartsWidget::x_to_time(
		const double &x) const
{
	const double left = get_left_margin();
	const double right = width() - 8;
	if (right - left <= 0)
	{
		return d_min_time;
	}
	return d_max_time - (x - left) / (right - left) * (d_max_time - d_min_time);
}


std::vector<double>
GPlatesQtWidgets::FrameStatsChartsWidget::get_sample_times() const
{
	std::vector<double> times;
	for (const Chart &chart : d_charts)
	{
		for (const Line &line : chart.lines)
		{
			if (line.style != PREVIOUS)
			{
				times.insert(times.end(), line.times.begin(), line.times.end());
			}
		}
	}
	std::sort(times.begin(), times.end());
	times.erase(std::unique(times.begin(), times.end()), times.end());
	return times;
}


boost::optional<double>
GPlatesQtWidgets::FrameStatsChartsWidget::get_nearest_sample_time(
		const double &time) const
{
	const std::vector<double> times = get_sample_times();
	if (times.empty())
	{
		return boost::none;
	}

	const auto iter = std::lower_bound(times.begin(), times.end(), time);
	if (iter == times.end())
	{
		return times.back();
	}
	if (iter == times.begin())
	{
		return times.front();
	}
	const double after = *iter;
	const double before = *(iter - 1);
	return (after - time < time - before) ? after : before;
}


QColor
GPlatesQtWidgets::FrameStatsChartsWidget::get_line_colour(
		LineStyle style) const
{
	const bool dark = palette().color(QPalette::Window).lightness() < 128;
	switch (style)
	{
	case PRIMARY:
		return dark ? QColor("#338ced") : QColor("#257de0");   // blue
	case SECONDARY:
		return dark ? QColor("#e76624") : QColor("#f47230");   // orange
	case PREVIOUS:
	default:
		{
			QColor grey = palette().color(QPalette::WindowText);
			grey.setAlphaF(0.4);
			return grey;
		}
	}
}


boost::optional<int>
GPlatesQtWidgets::FrameStatsChartsWidget::get_chart_at(
		int y) const
{
	const int row_height = get_row_height();
	if (y < 0 || row_height <= 0)
	{
		return boost::none;
	}
	const int index = y / row_height;
	if (index >= static_cast<int>(d_charts.size()))
	{
		return boost::none;
	}
	return index;
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::paintEvent(
		QPaintEvent *)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);

	const QFont small_font = get_small_font();
	const QFontMetrics font_metrics(small_font);
	painter.setFont(small_font);

	const QColor text_colour = palette().color(QPalette::WindowText);
	QColor secondary_text_colour = text_colour;
	secondary_text_colour.setAlphaF(0.65);
	QColor grid_colour = text_colour;
	grid_colour.setAlphaF(0.15);
	const QColor surface_colour = palette().color(QPalette::Window);
	const QColor marker_colour = palette().color(QPalette::Highlight);

	const int row_height = get_row_height();
	const int title_height = font_metrics.height();
	const double left = get_left_margin();
	const double right = width() - 8;

	boost::optional<double> hover_x;
	if (d_hover_time)
	{
		hover_x = time_to_x(d_hover_time.get());
	}

	double first_plot_top = 0;
	double last_plot_bottom = 0;

	for (unsigned int chart_index = 0; chart_index < d_charts.size(); ++chart_index)
	{
		const Chart &chart = d_charts[chart_index];
		const int top = chart_index * row_height;

		const QRectF plot_rect(left, top + title_height + 3, right - left, row_height - title_height - 9);
		if (chart_index == 0)
		{
			first_plot_top = plot_rect.top();
		}
		last_plot_bottom = plot_rect.bottom();

		// Hover readout (right-aligned) - values of the non-previous lines at the hover time.
		QString readout;
		if (d_hover_time)
		{
			for (const Line &line : chart.lines)
			{
				if (line.style == PREVIOUS)
				{
					continue;
				}
				for (unsigned int n = 0; n < line.times.size(); ++n)
				{
					if (std::fabs(line.times[n] - d_hover_time.get()) < 1e-6)
					{
						if (!readout.isEmpty())
						{
							readout += QString::fromUtf8(" · ");
						}
						readout += format_value(line.values[n], chart);
						break;
					}
				}
			}
		}
		const int readout_width = readout.isEmpty() ? 0 : font_metrics.horizontalAdvance(readout) + 4;
		if (!readout.isEmpty())
		{
			painter.setPen(text_colour);
			painter.drawText(
					QRectF(right - readout_width, top, readout_width, title_height),
					Qt::AlignRight | Qt::AlignVCenter,
					readout);
		}

		// Title, then a legend for named lines (a swatch in the line colour, the name in text colour).
		double x = 2;
		const double title_space = (std::max)(0.0, right - readout_width - x);
		const QString title = font_metrics.elidedText(chart.title, Qt::ElideRight, static_cast<int>(title_space));
		painter.setPen(text_colour);
		painter.drawText(QRectF(x, top, title_space, title_height), Qt::AlignLeft | Qt::AlignVCenter, title);
		x += font_metrics.horizontalAdvance(title) + 8;
		for (const Line &line : chart.lines)
		{
			if (line.name.isEmpty())
			{
				continue;
			}
			const double entry_width = 14 + font_metrics.horizontalAdvance(line.name) + 8;
			if (x + entry_width > right - readout_width)
			{
				break;
			}
			painter.setPen(QPen(get_line_colour(line.style), 2, Qt::SolidLine, Qt::RoundCap));
			painter.drawLine(QPointF(x, top + 0.5 * title_height), QPointF(x + 10, top + 0.5 * title_height));
			painter.setPen(secondary_text_colour);
			painter.drawText(
					QRectF(x + 14, top, entry_width, title_height),
					Qt::AlignLeft | Qt::AlignVCenter,
					line.name);
			x += entry_width;
		}

		// Recessive frame: top and bottom lines.
		painter.setPen(QPen(grid_colour, 1));
		painter.drawLine(plot_rect.topLeft(), plot_rect.topRight());
		painter.drawLine(plot_rect.bottomLeft(), plot_rect.bottomRight());

		const std::pair<double, double> range = get_value_range(chart);
		// Off-scale values sit just outside the plot (see get_value_range()).
		const auto value_to_y =
				[&](const double &value)
				{
					if (value > range.second)
					{
						return plot_rect.top() - 3;
					}
					if (value < range.first)
					{
						return plot_rect.bottom() + 3;
					}
					return plot_rect.bottom() - (value - range.first) / (range.second - range.first) * plot_rect.height();
				};

		// Zero line.
		if (chart.include_zero && range.first < 0 && range.second > 0)
		{
			painter.setPen(QPen(grid_colour, 1, Qt::DashLine));
			painter.drawLine(QPointF(left, value_to_y(0)), QPointF(right, value_to_y(0)));
		}

		// Y labels (top and bottom of the range).
		painter.setPen(secondary_text_colour);
		painter.drawText(
				QRectF(0, plot_rect.top() - 0.5 * title_height, left - 4, title_height),
				Qt::AlignRight | Qt::AlignVCenter,
				format_value(range.second, chart));
		painter.drawText(
				QRectF(0, plot_rect.bottom() - 0.5 * title_height, left - 4, title_height),
				Qt::AlignRight | Qt::AlignVCenter,
				format_value(range.first, chart));

		// Lines: previous first (underneath), then the others in reverse so the first line is on top.
		std::vector<const Line *> draw_order;
		for (const Line &line : chart.lines)
		{
			if (line.style == PREVIOUS)
			{
				draw_order.push_back(&line);
			}
		}
		for (auto iter = chart.lines.rbegin(); iter != chart.lines.rend(); ++iter)
		{
			if (iter->style != PREVIOUS)
			{
				draw_order.push_back(&*iter);
			}
		}

		painter.save();
		painter.setClipRect(plot_rect.adjusted(-4, -4, 4, 4));
		for (const Line *line : draw_order)
		{
			const QColor colour = get_line_colour(line->style);
			const double pen_width = (line->style == PREVIOUS) ? 1.5 : 2.0;

			QPainterPath path;
			bool pen_down = false;
			std::vector<QPointF> isolated_points;
			std::vector<QPointF> off_scale_points;
			for (unsigned int n = 0; n < line->times.size(); ++n)
			{
				if (!is_finite(line->values[n]))
				{
					pen_down = false;
					continue;
				}
				const QPointF point(time_to_x(line->times[n]), value_to_y(line->values[n]));
				if (line->values[n] > range.second || line->values[n] < range.first)
				{
					off_scale_points.push_back(point);
				}
				if (pen_down)
				{
					path.lineTo(point);
				}
				else
				{
					path.moveTo(point);
					pen_down = true;

					// A point with no finite neighbours is drawn as a dot.
					const bool next_finite = (n + 1 < line->times.size()) && is_finite(line->values[n + 1]);
					if (!next_finite)
					{
						isolated_points.push_back(point);
					}
				}
			}
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(colour, pen_width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			painter.drawPath(path);

			painter.setPen(Qt::NoPen);
			painter.setBrush(colour);
			for (const QPointF &point : isolated_points)
			{
				painter.drawEllipse(point, 2.5, 2.5);
			}

			// Off-scale values: a triangle pointing out of the plot.
			for (const QPointF &point : off_scale_points)
			{
				const double direction = (point.y() < plot_rect.center().y()) ? -1 : 1;
				const double tip_y = point.y() + direction * 1;
				const QPointF triangle[3] = {
						QPointF(point.x(), tip_y),
						QPointF(point.x() - 4, tip_y - direction * 6),
						QPointF(point.x() + 4, tip_y - direction * 6) };
				painter.drawPolygon(triangle, 3);
			}
		}
		painter.restore();

		// Hover dots.
		if (d_hover_time)
		{
			for (const Line &line : chart.lines)
			{
				if (line.style == PREVIOUS)
				{
					continue;
				}
				for (unsigned int n = 0; n < line.times.size(); ++n)
				{
					if (std::fabs(line.times[n] - d_hover_time.get()) < 1e-6 && is_finite(line.values[n]))
					{
						painter.setPen(QPen(surface_colour, 2));
						painter.setBrush(get_line_colour(line.style));
						painter.drawEllipse(QPointF(time_to_x(line.times[n]), value_to_y(line.values[n])), 4, 4);
						break;
					}
				}
			}
		}

		// Live values at the current time.
		if (d_current_time &&
			d_current_time.get() >= d_min_time - 1e-9 &&
			d_current_time.get() <= d_max_time + 1e-9)
		{
			for (const Line &line : chart.lines)
			{
				if (line.current_value && is_finite(line.current_value.get()))
				{
					painter.setPen(QPen(surface_colour, 1.5));
					painter.setBrush(get_line_colour(line.style));
					painter.drawEllipse(
							QPointF(time_to_x(d_current_time.get()), value_to_y(line.current_value.get())),
							3.5, 3.5);
				}
			}
		}
	}

	if (d_charts.empty())
	{
		return;
	}

	// Current-time marker (under the dots would be nicer, but it is thin and translucent).
	if (d_current_time &&
		d_current_time.get() >= d_min_time - 1e-9 &&
		d_current_time.get() <= d_max_time + 1e-9)
	{
		QColor colour = marker_colour;
		colour.setAlphaF(0.7);
		painter.setPen(QPen(colour, 1.5));
		const double x = time_to_x(d_current_time.get());
		painter.drawLine(QPointF(x, first_plot_top), QPointF(x, last_plot_bottom));
	}

	// Hover crosshair.
	if (hover_x)
	{
		QColor colour = text_colour;
		colour.setAlphaF(0.35);
		painter.setPen(QPen(colour, 1));
		painter.drawLine(QPointF(hover_x.get(), first_plot_top), QPointF(hover_x.get(), last_plot_bottom));
	}

	// Time axis (oldest on the left).
	const int axis_top = static_cast<int>(d_charts.size()) * row_height;
	const double min_label_spacing_pixels = font_metrics.horizontalAdvance("0000") + 14;
	const double pixels_per_time = (d_max_time - d_min_time > 0) ? (right - left) / (d_max_time - d_min_time) : 0;
	painter.setPen(secondary_text_colour);
	if (pixels_per_time > 0)
	{
		const double tick_step = get_tick_step(min_label_spacing_pixels / pixels_per_time);
		for (double tick = std::ceil(d_min_time / tick_step - 1e-9) * tick_step; tick <= d_max_time + 1e-9; tick += tick_step)
		{
			const double x = time_to_x(tick);
			painter.setPen(QPen(grid_colour, 1));
			painter.drawLine(QPointF(x, last_plot_bottom), QPointF(x, last_plot_bottom + 3));
			// Units on the oldest (leftmost) label.
			const QString label = format_time(tick) +
					((tick + tick_step > d_max_time + 1e-9) ? tr(" Ma") : QString());
			const double label_width = font_metrics.horizontalAdvance(label);
			const double label_x = (std::min)((std::max)(x - 0.5 * label_width, 0.0), width() - label_width);
			painter.setPen(secondary_text_colour);
			painter.drawText(QRectF(label_x, axis_top + 2, label_width + 1, title_height), Qt::AlignLeft | Qt::AlignVCenter, label);
		}
	}
	else
	{
		painter.drawText(
				QRectF(left, axis_top + 2, right - left, title_height),
				Qt::AlignHCenter | Qt::AlignVCenter,
				format_time(d_min_time));
	}

	// The hovered time, boxed over the axis labels.
	if (hover_x)
	{
		const QString label = format_time(d_hover_time.get()) + tr(" Ma");
		const double label_width = font_metrics.horizontalAdvance(label) + 8;
		const double label_x = (std::min)((std::max)(hover_x.get() - 0.5 * label_width, 0.0), width() - label_width);
		const QRectF label_rect(label_x, axis_top + 1, label_width, title_height + 2);
		painter.setPen(QPen(grid_colour, 1));
		painter.setBrush(surface_colour);
		painter.drawRoundedRect(label_rect, 3, 3);
		painter.setPen(text_colour);
		painter.drawText(label_rect, Qt::AlignCenter, label);
	}

	// Keyboard focus hint.
	if (hasFocus())
	{
		QColor colour = marker_colour;
		colour.setAlphaF(0.5);
		painter.setPen(QPen(colour, 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(QRectF(0.5, 0.5, width() - 1, height() - 1));
	}
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::mouseMoveEvent(
		QMouseEvent *mouse_event)
{
	const boost::optional<double> time = get_nearest_sample_time(x_to_time(mouse_event->pos().x()));
	if (time != d_hover_time)
	{
		d_hover_time = time;
		update();
	}
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::mousePressEvent(
		QMouseEvent *mouse_event)
{
	if (mouse_event->button() != Qt::LeftButton)
	{
		QWidget::mousePressEvent(mouse_event);
		return;
	}

	const boost::optional<double> time = get_nearest_sample_time(x_to_time(mouse_event->pos().x()));
	if (time)
	{
		Q_EMIT time_clicked(time.get());
	}
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::leaveEvent(
		QEvent *event_)
{
	d_hover_time = boost::none;
	update();
	QWidget::leaveEvent(event_);
}


void
GPlatesQtWidgets::FrameStatsChartsWidget::keyPressEvent(
		QKeyEvent *key_event)
{
	// Left = older (the oldest time is on the left), Right = younger.
	if ((key_event->key() == Qt::Key_Left || key_event->key() == Qt::Key_Right) &&
		key_event->modifiers() == Qt::NoModifier)
	{
		const std::vector<double> times = get_sample_times();
		if (!times.empty())
		{
			const double current = d_current_time ? d_current_time.get() : times.front();
			boost::optional<double> next;
			if (key_event->key() == Qt::Key_Left)
			{
				const auto iter = std::upper_bound(times.begin(), times.end(), current + 1e-6);
				if (iter != times.end())
				{
					next = *iter;
				}
			}
			else
			{
				auto iter = std::lower_bound(times.begin(), times.end(), current - 1e-6);
				if (iter != times.begin())
				{
					next = *(iter - 1);
				}
			}
			if (next)
			{
				Q_EMIT time_clicked(next.get());
			}
		}
		key_event->accept();
		return;
	}

	QWidget::keyPressEvent(key_event);
}


bool
GPlatesQtWidgets::FrameStatsChartsWidget::event(
		QEvent *event_)
{
	// Claim Left/Right (stepping through the sampled times) before any menu shortcut does.
	if (event_->type() == QEvent::ShortcutOverride)
	{
		QKeyEvent *key_event = static_cast<QKeyEvent *>(event_);
		if ((key_event->key() == Qt::Key_Left || key_event->key() == Qt::Key_Right) &&
			key_event->modifiers() == Qt::NoModifier)
		{
			event_->accept();
			return true;
		}
	}

	if (event_->type() == QEvent::ToolTip)
	{
		QHelpEvent *help_event = static_cast<QHelpEvent *>(event_);
		const boost::optional<int> chart_index = get_chart_at(help_event->pos().y());
		// Only over the title row (the plot area has its own hover readout).
		if (chart_index &&
			help_event->pos().y() - chart_index.get() * get_row_height() < QFontMetrics(get_small_font()).height() + 2 &&
			!d_charts[chart_index.get()].tooltip.isEmpty())
		{
			QToolTip::showText(help_event->globalPos(), d_charts[chart_index.get()].tooltip, this);
		}
		else
		{
			QToolTip::hideText();
			event_->ignore();
		}
		return true;
	}

	return QWidget::event(event_);
}
