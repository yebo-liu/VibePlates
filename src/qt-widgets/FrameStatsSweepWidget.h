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

#ifndef GPLATES_QT_WIDGETS_FRAMESTATSSWEEPWIDGET_H
#define GPLATES_QT_WIDGETS_FRAMESTATSSWEEPWIDGET_H

#include <boost/optional.hpp>
#include <QWidget>

#include "app-logic/AbsoluteFrameStats.h"


class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace GPlatesGui
{
	class AnimationController;
	class FrameStatsSweep;
}

namespace GPlatesQtWidgets
{
	class FrameStatsChartsWidget;

	/**
	 * The "time sweep" part of the Absolute Frame Stats panel: range/step controls, Sweep/Stop,
	 * Export CSV, and small stacked charts of every metric over time. Clicking a chart sets the
	 * reconstruction time.
	 *
	 * From and step are remembered (QSettings); "to" follows the model's oldest topology time
	 * whenever that changes (eg, another project is loaded).
	 */
	class FrameStatsSweepWidget :
			public QWidget
	{
		Q_OBJECT

	public:

		FrameStatsSweepWidget(
				GPlatesGui::FrameStatsSweep &frame_stats_sweep,
				GPlatesGui::AnimationController &animation_controller,
				QWidget *parent_ = nullptr);

		/**
		 * The live stats at the current reconstruction time (shown as dots on the current-time marker).
		 */
		void
		set_current_stats(
				const GPlatesAppLogic::AbsoluteFrameStatsResult &current_stats);

	public Q_SLOTS:

		/**
		 * Writes the swept times and all their stats to @a filename (CSV).
		 * Returns false if there are no results or the file cannot be written.
		 */
		bool
		export_csv_file(
				const QString &filename);

	private Q_SLOTS:

		void
		handle_sweep_button_clicked();

		void
		handle_export_button_clicked();

		void
		handle_sweep_progressed();

		void
		handle_sweep_stopped(
				bool completed);

		void
		handle_model_changed();

		void
		handle_chart_time_clicked(
				double time);

		void
		handle_range_changed();

	private:

		void
		update_charts();

		void
		update_status();

		void
		update_to_time_from_model();


		GPlatesGui::FrameStatsSweep &d_frame_stats_sweep;
		GPlatesGui::AnimationController &d_animation_controller;

		QDoubleSpinBox *d_from_spinbox;
		QDoubleSpinBox *d_to_spinbox;
		QDoubleSpinBox *d_step_spinbox;
		QPushButton *d_sweep_button;
		QPushButton *d_export_button;
		QLabel *d_status_label;
		QLabel *d_hint_label;
		FrameStatsChartsWidget *d_charts_widget;

		boost::optional<GPlatesAppLogic::AbsoluteFrameStatsResult> d_current_stats;

		//! The model's oldest time last used to set the "to" time.
		boost::optional<double> d_model_oldest_time;

		//! Status after the last sweep stopped (shown until the next sweep or model change).
		QString d_stopped_status;
	};
}

#endif // GPLATES_QT_WIDGETS_FRAMESTATSSWEEPWIDGET_H
