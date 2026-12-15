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

#ifndef GPLATES_QT_WIDGETS_FRAMESTATSCHARTSWIDGET_H
#define GPLATES_QT_WIDGETS_FRAMESTATSCHARTSWIDGET_H

#include <vector>
#include <boost/optional.hpp>
#include <QColor>
#include <QString>
#include <QWidget>


namespace GPlatesQtWidgets
{
	/**
	 * Small stacked line charts sharing one time axis (oldest on the left), drawn with QPainter so
	 * they stay readable in a narrow side panel.
	 *
	 * A vertical marker shows the current reconstruction time (with a dot at each line's live value).
	 * Hovering shows a crosshair and the values at the nearest sampled time; clicking (or Left/Right
	 * when focused) emits @a time_clicked with that sampled time.
	 */
	class FrameStatsChartsWidget :
			public QWidget
	{
		Q_OBJECT

	public:

		enum LineStyle
		{
			PRIMARY,     // first series colour
			SECONDARY,   // second series colour
			PREVIOUS     // grey, thinner (results before the last model change)
		};

		struct Line
		{
			Line() : style(PRIMARY) {  }

			std::vector<double> times;   // ascending
			std::vector<double> values;  // NaN breaks the line
			LineStyle style;
			QString name;                // legend label (empty = not in the legend)
			boost::optional<double> current_value;  // live value at the current time
		};

		struct Chart
		{
			Chart() : decimals(2), include_zero(false), signed_values(false) {  }

			QString title;
			QString tooltip;
			int decimals;
			bool include_zero;    // always show y = 0 (and a zero line)
			bool signed_values;   // show a '+' on positive values
			std::vector<Line> lines;
		};


		explicit
		FrameStatsChartsWidget(
				QWidget *parent_ = nullptr);

		//! Sets the charts and the time axis range [@a min_time, @a max_time].
		void
		set_charts(
				const std::vector<Chart> &charts,
				const double &min_time,
				const double &max_time);

		void
		set_current_time(
				const double &time);

		QSize
		sizeHint() const override;

		QSize
		minimumSizeHint() const override;

	Q_SIGNALS:

		void
		time_clicked(
				double time);

	protected:

		void
		paintEvent(
				QPaintEvent *event) override;

		void
		mouseMoveEvent(
				QMouseEvent *event) override;

		void
		mousePressEvent(
				QMouseEvent *event) override;

		void
		leaveEvent(
				QEvent *event) override;

		void
		keyPressEvent(
				QKeyEvent *event) override;

		bool
		event(
				QEvent *event_) override;

	private:

		int
		get_row_height() const;

		int
		get_axis_height() const;

		int
		get_left_margin() const;

		double
		time_to_x(
				const double &time) const;

		double
		x_to_time(
				const double &x) const;

		//! The sampled time (of the first chart's lines) nearest @a time, if any.
		boost::optional<double>
		get_nearest_sample_time(
				const double &time) const;

		//! All sampled times (ascending, unique).
		std::vector<double>
		get_sample_times() const;

		QColor
		get_line_colour(
				LineStyle style) const;

		QFont
		get_small_font() const;

		boost::optional<int>
		get_chart_at(
				int y) const;


		std::vector<Chart> d_charts;
		double d_min_time;
		double d_max_time;
		boost::optional<double> d_current_time;
		boost::optional<double> d_hover_time;
	};
}

#endif // GPLATES_QT_WIDGETS_FRAMESTATSCHARTSWIDGET_H
