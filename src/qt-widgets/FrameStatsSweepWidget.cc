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

#include <cmath>
#include <vector>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QTextStream>
#include <QVBoxLayout>

#include "FrameStatsSweepWidget.h"

#include "FrameStatsChartsWidget.h"

#include "gui/AnimationController.h"
#include "gui/FrameStatsSweep.h"

#include "maths/MathsUtils.h"


namespace
{
	const char *SETTINGS_SWEEP_FROM = "gplates_cc/frame_stats/sweep_from";
	const char *SETTINGS_SWEEP_STEP = "gplates_cc/frame_stats/sweep_step";
	const char *SETTINGS_SWEEP_TO = "gplates_cc/frame_stats/sweep_to";
	const char *SETTINGS_EXPORT_DIRECTORY = "gplates_cc/frame_stats/export_directory";

	enum Metric
	{
		NET_ROTATION,          // deg/Myr
		RMS_VELOCITY,          // cm/yr
		TRENCH_MIGRATION_MEAN_ABS,   // cm/yr
		TRENCH_MIGRATION_MEAN,       // cm/yr, + = retreat
		TRENCH_MIGRATION_STD,        // cm/yr
		SPREADING_RATE_MEDIAN, // cm/yr
		SUBDUCTION_LENGTH,     // km
		RIDGE_LENGTH           // km
	};

	double
	get_metric(
			const GPlatesAppLogic::AbsoluteFrameStatsResult &stats,
			Metric metric)
	{
		// No plates at this time (eg, older than the model): no values at all.
		if (stats.n_resolved_plates == 0)
		{
			return GPlatesMaths::quiet_nan<double>();
		}

		switch (metric)
		{
		case NET_ROTATION:
			return stats.net_rotation_deg_per_myr;
		case RMS_VELOCITY:
			return stats.surface_velocity_rms_mm_per_yr / 10.0;
		case TRENCH_MIGRATION_MEAN_ABS:
			return stats.boundary.trench_migration_mean_abs_cm_per_yr;
		case TRENCH_MIGRATION_MEAN:
			return stats.boundary.trench_migration_mean_cm_per_yr;
		case TRENCH_MIGRATION_STD:
			return stats.boundary.trench_migration_std_cm_per_yr;
		case SPREADING_RATE_MEDIAN:
			return stats.boundary.spreading_rate_median_cm_per_yr;
		case SUBDUCTION_LENGTH:
			return stats.boundary.subduction_length_km;
		case RIDGE_LENGTH:
			return stats.boundary.ridge_length_km;
		}

		return GPlatesMaths::quiet_nan<double>();
	}

	struct LineSpec
	{
		Metric metric;
		GPlatesQtWidgets::FrameStatsChartsWidget::LineStyle style;
		QString name;
	};

	struct ChartSpec
	{
		QString title;
		QString tooltip;
		int decimals;
		bool include_zero;
		double scale;   // chart value = metric * scale
		std::vector<LineSpec> lines;
	};

	std::vector<ChartSpec>
	get_chart_specs()
	{
		typedef GPlatesQtWidgets::FrameStatsChartsWidget FSCW;
		const QString trench_migration_tooltip = QObject::tr(
				"Trench-orthogonal absolute migration TM⊥ of gpml:SubductionZone boundaries "
				"(trench-line velocity in the anchor frame, projected on the trench normal).\n"
				"Positive = trench RETREAT (moving away from the overriding plate); negative = advance.\n"
				"Length-weighted over 0.5° samples; rigid plates only.");

		std::vector<ChartSpec> specs;
		specs.push_back({ QObject::tr("Net rotation (°/Myr)"),
				QObject::tr("Net lithospheric rotation (rigid plates, 2° grid)."),
				3, false, 1.0,
				{ { NET_ROTATION, FSCW::PRIMARY, QString() } } });
		specs.push_back({ QObject::tr("RMS velocity (cm/yr)"),
				QObject::tr("Area-weighted RMS plate speed (rigid plates, 2° grid)."),
				2, false, 1.0,
				{ { RMS_VELOCITY, FSCW::PRIMARY, QString() } } });
		specs.push_back({ QObject::tr("TM⊥ (cm/yr)"),
				trench_migration_tooltip,
				2, true, 1.0,
				{ { TRENCH_MIGRATION_MEAN_ABS, FSCW::PRIMARY, QObject::tr("mean |·|") },
				  { TRENCH_MIGRATION_MEAN, FSCW::SECONDARY, QObject::tr("mean, + retreat") } } });
		specs.push_back({ QObject::tr("TM⊥ std dev (cm/yr)"),
				trench_migration_tooltip,
				2, false, 1.0,
				{ { TRENCH_MIGRATION_STD, FSCW::PRIMARY, QString() } } });
		specs.push_back({ QObject::tr("Spreading rate, median (cm/yr)"),
				QObject::tr("Median full spreading rate of gpml:MidOceanRidge boundaries "
						"(length-weighted; transform-like samples, > 70° from the ridge normal, dropped)."),
				2, false, 1.0,
				{ { SPREADING_RATE_MEDIAN, FSCW::PRIMARY, QString() } } });
		specs.push_back({ QObject::tr("Subduction length (10³ km)"),
				QObject::tr("Total length of the sampled gpml:SubductionZone boundaries (with a Left/Right polarity)."),
				1, false, 1e-3,
				{ { SUBDUCTION_LENGTH, FSCW::PRIMARY, QString() } } });
		specs.push_back({ QObject::tr("Ridge length (10³ km)"),
				QObject::tr("Total length of the gpml:MidOceanRidge boundaries without their transform-like parts."),
				1, false, 1e-3,
				{ { RIDGE_LENGTH, FSCW::PRIMARY, QString() } } });
		return specs;
	}

	QString
	format_csv_value(
			const double &value)
	{
		return std::isfinite(value) ? QString::number(value, 'g', 8) : QString();
	}

	QDoubleSpinBox *
	create_time_spinbox(
			QWidget *parent,
			double minimum,
			double maximum)
	{
		QDoubleSpinBox *spinbox = new QDoubleSpinBox(parent);
		spinbox->setDecimals(0);
		spinbox->setRange(minimum, maximum);
		spinbox->setKeyboardTracking(false);
		spinbox->setButtonSymbols(QAbstractSpinBox::NoButtons);
		spinbox->setAlignment(Qt::AlignRight);
		spinbox->setMinimumWidth(0);
		spinbox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		return spinbox;
	}

	QLabel *
	create_label(
			const QString &text,
			QWidget *parent)
	{
		QLabel *label = new QLabel(text, parent);
		label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
		return label;
	}
}


GPlatesQtWidgets::FrameStatsSweepWidget::FrameStatsSweepWidget(
		GPlatesGui::FrameStatsSweep &frame_stats_sweep,
		GPlatesGui::AnimationController &animation_controller,
		QWidget *parent_) :
	QWidget(parent_),
	d_frame_stats_sweep(frame_stats_sweep),
	d_animation_controller(animation_controller),
	d_from_spinbox(nullptr),
	d_to_spinbox(nullptr),
	d_step_spinbox(nullptr),
	d_sweep_button(nullptr),
	d_export_button(nullptr),
	d_status_label(nullptr),
	d_hint_label(nullptr),
	d_charts_widget(nullptr)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	// Range row: "Time sweep [0] – [540] Ma, step [5]"
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(4);

		QLabel *caption = create_label(tr("Time sweep"), this);
		QFont caption_font = caption->font();
		caption_font.setBold(true);
		caption->setFont(caption_font);
		row->addWidget(caption);
		row->addSpacing(4);

		d_from_spinbox = create_time_spinbox(this, 0, 4600);
		d_from_spinbox->setToolTip(tr("Youngest time of the sweep (Ma)."));
		row->addWidget(d_from_spinbox, 1);
		row->addWidget(create_label(QString::fromUtf8("–"), this));
		d_to_spinbox = create_time_spinbox(this, 0, 4600);
		d_to_spinbox->setToolTip(tr("Oldest time of the sweep (Ma). Follows the model's oldest topology time "
				"when another model is loaded."));
		row->addWidget(d_to_spinbox, 1);
		row->addWidget(create_label(tr("Ma, step"), this));
		d_step_spinbox = create_time_spinbox(this, 1, 500);
		d_step_spinbox->setToolTip(tr("Time step of the sweep (Myr)."));
		row->addWidget(d_step_spinbox, 1);

		layout->addLayout(row);
	}

	// Buttons row: [Sweep 0–540 Ma] [Export CSV…]
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(6);

		d_sweep_button = new QPushButton(this);
		d_sweep_button->setToolTip(tr(
				"Compute all the stats over the time range in the background, without changing the "
				"reconstruction time. Results are kept until the model or anchor changes; "
				"then the old curves stay as grey lines for comparison."));
		row->addWidget(d_sweep_button);

		d_export_button = new QPushButton(tr("Export CSV..."), this);
		d_export_button->setToolTip(tr("Save the swept times and all their stats as a CSV file."));
		row->addWidget(d_export_button);
		row->addStretch(1);

		layout->addLayout(row);
	}

	d_status_label = new QLabel(this);
	d_status_label->setWordWrap(true);
	d_status_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_status_label->setMinimumWidth(0);
	d_status_label->setStyleSheet("color: #888;");
	layout->addWidget(d_status_label);

	d_hint_label = new QLabel(
			tr("Sweep computes every stat over the time range in the background and charts them here. "
				"Click a chart (or use Left/Right in it) to go to that time."),
			this);
	d_hint_label->setWordWrap(true);
	d_hint_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_hint_label->setMinimumWidth(0);
	d_hint_label->setStyleSheet("color: #888;");
	layout->addWidget(d_hint_label);

	d_charts_widget = new FrameStatsChartsWidget(this);
	layout->addWidget(d_charts_widget);

	// Remembered settings; "to" is limited to the model's oldest time (see update_to_time_from_model()).
	QSettings settings;
	d_from_spinbox->setValue(settings.value(SETTINGS_SWEEP_FROM, 0.0).toDouble());
	d_step_spinbox->setValue(settings.value(SETTINGS_SWEEP_STEP, 5.0).toDouble());
	d_to_spinbox->setValue(540);
	update_to_time_from_model();

	QObject::connect(d_sweep_button, SIGNAL(clicked()), this, SLOT(handle_sweep_button_clicked()));
	QObject::connect(d_export_button, SIGNAL(clicked()), this, SLOT(handle_export_button_clicked()));
	QObject::connect(d_from_spinbox, SIGNAL(valueChanged(double)), this, SLOT(handle_range_changed()));
	QObject::connect(d_to_spinbox, SIGNAL(valueChanged(double)), this, SLOT(handle_range_changed()));
	QObject::connect(d_step_spinbox, SIGNAL(valueChanged(double)), this, SLOT(handle_range_changed()));
	QObject::connect(&d_frame_stats_sweep, SIGNAL(sweep_progressed()), this, SLOT(handle_sweep_progressed()));
	QObject::connect(&d_frame_stats_sweep, SIGNAL(sweep_stopped(bool)), this, SLOT(handle_sweep_stopped(bool)));
	QObject::connect(&d_frame_stats_sweep, SIGNAL(model_changed()), this, SLOT(handle_model_changed()));
	QObject::connect(d_charts_widget, SIGNAL(time_clicked(double)), this, SLOT(handle_chart_time_clicked(double)));

	update_status();
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::set_current_stats(
		const GPlatesAppLogic::AbsoluteFrameStatsResult &current_stats)
{
	d_current_stats = current_stats;
	d_charts_widget->set_current_time(current_stats.reconstruction_time);
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_sweep_button_clicked()
{
	if (d_frame_stats_sweep.is_sweeping())
	{
		d_frame_stats_sweep.cancel_sweep();
		return;
	}

	QSettings settings;
	settings.setValue(SETTINGS_SWEEP_FROM, d_from_spinbox->value());
	settings.setValue(SETTINGS_SWEEP_STEP, d_step_spinbox->value());
	settings.setValue(SETTINGS_SWEEP_TO, d_to_spinbox->value());

	d_stopped_status.clear();
	d_frame_stats_sweep.start_sweep(d_from_spinbox->value(), d_to_spinbox->value(), d_step_spinbox->value());
	update_status();
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_export_button_clicked()
{
	const std::vector<double> &sweep_times = d_frame_stats_sweep.get_sweep_times();
	std::vector<const GPlatesAppLogic::AbsoluteFrameStatsResult *> results;
	for (const double &time : sweep_times)
	{
		if (const GPlatesAppLogic::AbsoluteFrameStatsResult *stats = d_frame_stats_sweep.find(time))
		{
			results.push_back(stats);
		}
	}
	if (results.empty())
	{
		return;
	}

	QSettings settings;
	const QString directory = settings.value(SETTINGS_EXPORT_DIRECTORY, QDir::homePath()).toString();
	const QString default_name = QString("frame_stats_%1-%2Ma_anchor%3.csv")
			.arg(QString::number(sweep_times.front(), 'g', 6))
			.arg(QString::number(sweep_times.back(), 'g', 6))
			.arg(results.front()->anchor_plate_id);
	const QString filename = QFileDialog::getSaveFileName(
			this,
			tr("Export Frame Stats"),
			QDir(directory).filePath(default_name),
			tr("CSV files (*.csv)"));
	if (filename.isEmpty())
	{
		return;
	}
	settings.setValue(SETTINGS_EXPORT_DIRECTORY, QFileInfo(filename).absolutePath());

	if (!export_csv_file(filename))
	{
		QMessageBox::warning(this, tr("Export Frame Stats"), tr("Cannot write %1.").arg(filename));
		return;
	}

	d_status_label->setText(tr("Exported %1 times to %2").arg(results.size()).arg(QFileInfo(filename).fileName()));
	d_status_label->show();
}


bool
GPlatesQtWidgets::FrameStatsSweepWidget::export_csv_file(
		const QString &filename)
{
	std::vector<const GPlatesAppLogic::AbsoluteFrameStatsResult *> results;
	for (const double &time : d_frame_stats_sweep.get_sweep_times())
	{
		if (const GPlatesAppLogic::AbsoluteFrameStatsResult *stats = d_frame_stats_sweep.find(time))
		{
			results.push_back(stats);
		}
	}
	if (results.empty())
	{
		return false;
	}

	QSaveFile file(filename);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		return false;
	}

	QTextStream out(&file);
	out << "age_Ma,anchor_plate_id,net_rotation_deg_per_Myr,rms_velocity_cm_per_yr,"
			"tm_perp_mean_abs_cm_per_yr,tm_perp_mean_cm_per_yr_retreat_positive,tm_perp_std_cm_per_yr,"
			"spreading_rate_median_full_cm_per_yr,subduction_length_km,ridge_length_km,"
			"num_plates,num_trench_samples,num_ridge_samples\n";
	for (const GPlatesAppLogic::AbsoluteFrameStatsResult *stats : results)
	{
		out << format_csv_value(stats->reconstruction_time) << ','
				<< stats->anchor_plate_id << ','
				<< format_csv_value(get_metric(*stats, NET_ROTATION)) << ','
				<< format_csv_value(get_metric(*stats, RMS_VELOCITY)) << ','
				<< format_csv_value(get_metric(*stats, TRENCH_MIGRATION_MEAN_ABS)) << ','
				<< format_csv_value(get_metric(*stats, TRENCH_MIGRATION_MEAN)) << ','
				<< format_csv_value(get_metric(*stats, TRENCH_MIGRATION_STD)) << ','
				<< format_csv_value(get_metric(*stats, SPREADING_RATE_MEDIAN)) << ','
				<< format_csv_value(get_metric(*stats, SUBDUCTION_LENGTH)) << ','
				<< format_csv_value(get_metric(*stats, RIDGE_LENGTH)) << ','
				<< stats->n_resolved_plates << ','
				<< stats->boundary.num_trench_samples << ','
				<< stats->boundary.num_ridge_samples << '\n';
	}
	out.flush();

	return file.commit();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_sweep_progressed()
{
	update_status();
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_sweep_stopped(
		bool completed)
{
	const int num_times = static_cast<int>(d_frame_stats_sweep.get_sweep_times().size());
	const int num_done = d_frame_stats_sweep.get_num_sweep_times_done();
	const QString seconds = QString::number(d_frame_stats_sweep.get_sweep_elapsed_seconds(), 'f', 1);
	if (completed)
	{
		d_stopped_status = tr("%1 times in %2 s").arg(num_times).arg(seconds);
	}
	else
	{
		d_stopped_status = tr("Stopped after %1 of %2 times (%3 s)").arg(num_done).arg(num_times).arg(seconds);
	}

	update_status();
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_model_changed()
{
	if (!d_frame_stats_sweep.get_previous_sweep().empty())
	{
		d_stopped_status = tr("Model or anchor changed - Sweep again to update (grey: before the change)");
	}
	else
	{
		d_stopped_status.clear();
	}

	update_to_time_from_model();
	update_status();
	update_charts();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_chart_time_clicked(
		double time)
{
	d_animation_controller.set_view_time(time);
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::handle_range_changed()
{
	update_status();
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::update_to_time_from_model()
{
	const boost::optional<double> oldest_time = d_frame_stats_sweep.get_model_oldest_time();
	if (oldest_time &&
		(!d_model_oldest_time || std::fabs(oldest_time.get() - d_model_oldest_time.get()) > 1e-6))
	{
		d_model_oldest_time = oldest_time;

		// The remembered "to" time if the model goes back that far, else the model's oldest time.
		const double model_to_time = std::floor(oldest_time.get() + 1e-6);
		const QVariant remembered_to_time = QSettings().value(SETTINGS_SWEEP_TO);
		const double to_time = (remembered_to_time.isValid() && remembered_to_time.toDouble() <= model_to_time)
				? remembered_to_time.toDouble()
				: model_to_time;

		d_to_spinbox->blockSignals(true);
		d_to_spinbox->setValue(to_time);
		d_to_spinbox->blockSignals(false);
	}
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::update_status()
{
	const double from_time = (std::min)(d_from_spinbox->value(), d_to_spinbox->value());
	const double to_time = (std::max)(d_from_spinbox->value(), d_to_spinbox->value());

	if (d_frame_stats_sweep.is_sweeping())
	{
		d_sweep_button->setText(tr("Stop"));
		d_status_label->setText(tr("Sweeping... %1 of %2 times (%3 s)")
				.arg(d_frame_stats_sweep.get_num_sweep_times_done())
				.arg(d_frame_stats_sweep.get_sweep_times().size())
				.arg(QString::number(d_frame_stats_sweep.get_sweep_elapsed_seconds(), 'f', 0)));
	}
	else
	{
		d_sweep_button->setText(tr("Sweep %1–%2 Ma")
				.arg(QString::number(from_time, 'g', 6))
				.arg(QString::number(to_time, 'g', 6)));
		d_status_label->setText(d_stopped_status);
	}
	d_status_label->setVisible(!d_status_label->text().isEmpty());

	bool have_results = false;
	for (const double &time : d_frame_stats_sweep.get_sweep_times())
	{
		if (d_frame_stats_sweep.find(time))
		{
			have_results = true;
			break;
		}
	}
	d_export_button->setEnabled(have_results);
}


void
GPlatesQtWidgets::FrameStatsSweepWidget::update_charts()
{
	const std::vector<double> &sweep_times = d_frame_stats_sweep.get_sweep_times();
	const std::vector<GPlatesAppLogic::AbsoluteFrameStatsResult> &previous_sweep = d_frame_stats_sweep.get_previous_sweep();

	std::vector<double> times;
	std::vector<const GPlatesAppLogic::AbsoluteFrameStatsResult *> results;
	for (const double &time : sweep_times)
	{
		if (const GPlatesAppLogic::AbsoluteFrameStatsResult *stats = d_frame_stats_sweep.find(time))
		{
			times.push_back(time);
			results.push_back(stats);
		}
	}

	if (times.empty() && previous_sweep.empty())
	{
		d_charts_widget->hide();
		d_hint_label->show();
		return;
	}
	d_hint_label->hide();
	d_charts_widget->show();

	double min_time = 1e30;
	double max_time = -1e30;
	if (!sweep_times.empty())
	{
		min_time = sweep_times.front();
		max_time = sweep_times.back();
	}
	if (!previous_sweep.empty())
	{
		min_time = (std::min)(min_time, previous_sweep.front().reconstruction_time);
		max_time = (std::max)(max_time, previous_sweep.back().reconstruction_time);
	}

	std::vector<FrameStatsChartsWidget::Chart> charts;
	for (const ChartSpec &spec : get_chart_specs())
	{
		FrameStatsChartsWidget::Chart chart;
		chart.title = spec.title;
		chart.tooltip = spec.tooltip + tr(
				"\n\nClick (or Left/Right) to go to a time. A value far off the scale (a spike) is drawn "
				"as a triangle at the edge; hover over it for the value.");
		chart.decimals = spec.decimals;
		chart.include_zero = spec.include_zero;

		// Previous sweep (grey, underneath).
		if (!previous_sweep.empty())
		{
			for (const LineSpec &line_spec : spec.lines)
			{
				FrameStatsChartsWidget::Line line;
				line.style = FrameStatsChartsWidget::PREVIOUS;
				for (const GPlatesAppLogic::AbsoluteFrameStatsResult &stats : previous_sweep)
				{
					line.times.push_back(stats.reconstruction_time);
					line.values.push_back(spec.scale * get_metric(stats, line_spec.metric));
				}
				chart.lines.push_back(line);
			}
		}

		for (const LineSpec &line_spec : spec.lines)
		{
			FrameStatsChartsWidget::Line line;
			line.style = line_spec.style;
			line.name = line_spec.name;
			line.times = times;
			for (const GPlatesAppLogic::AbsoluteFrameStatsResult *stats : results)
			{
				line.values.push_back(spec.scale * get_metric(*stats, line_spec.metric));
			}
			if (d_current_stats)
			{
				line.current_value = spec.scale * get_metric(d_current_stats.get(), line_spec.metric);
			}
			chart.lines.push_back(line);
		}

		charts.push_back(chart);
	}

	d_charts_widget->set_charts(charts, min_time, max_time);
}
