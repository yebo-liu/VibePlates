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
#include <map>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QIntValidator>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QPointer>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStatusBar>
#include <QStandardItemModel>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWidget>

#include "PoleFitDock.h"

#include "DockLayout.h"
#include "ReconstructionViewWidget.h"
#include "SceneView.h"
#include "ViewportWindow.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/GeometryUtils.h"
#include "app-logic/ReconstructedFeatureGeometry.h"
#include "app-logic/ReconstructionGeometryUtils.h"

#include "gui/AgentCommandServer.h"
#include "gui/AnimationController.h"
#include "gui/Colour.h"
#include "gui/FeatureFocus.h"
#include "gui/PoleFitModel.h"

#include "maths/Centroid.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PolylineOnSphere.h"
#include "maths/SmallCircle.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayers.h"

#include "view-operations/RenderedGeometryFactory.h"
#include "view-operations/RenderedGeometryLayer.h"
#include "view-operations/RenderedGeometryUtils.h"


namespace
{
	namespace PoleFit = GPlatesAppLogic::PoleFit;

	const int SORT_ROLE = Qt::UserRole + 1;
	const int ROW_INDEX_ROLE = Qt::UserRole + 2;

	// Most useful first: in a narrow panel the columns on the right are scrolled out of view.
	enum Column
	{
		COLUMN_NAME,
		COLUMN_AGE,
		COLUMN_RATIO,
		COLUMN_MISFIT,
		COLUMN_A95,
		COLUMN_PLATE,

		NUM_COLUMNS
	};

	//! The name column never gets narrower than this many average characters.
	const int MIN_NAME_COLUMN_CHARACTERS = 12;

	//! Sort key of a missing number (sorts last in ascending order).
	const double MISSING = std::numeric_limits<double>::max();


	QColor
	get_fit_colour(
			PoleFit::FitClass fit_class)
	{
		switch (fit_class)
		{
		case PoleFit::INSIDE_A95:
			return QColor(40, 170, 60);
		case PoleFit::WITHIN_2_A95:
			return QColor(230, 150, 0);
		case PoleFit::OUTSIDE_2_A95:
			return QColor(215, 40, 40);
		default:
			break;
		}
		return QColor(140, 140, 140);
	}


	GPlatesGui::Colour
	to_colour(
			const QColor &colour)
	{
		return GPlatesGui::Colour(colour.redF(), colour.greenF(), colour.blueF(), colour.alphaF());
	}


	//! The colour of the model APWP on the globe and in the chart.
	QColor
	get_apwp_colour()
	{
		return QColor(170, 60, 220);
	}


	QString
	format_number(
			const double &value,
			int max_decimals)
	{
		// Up to max_decimals, without trailing zeros ("480", "494.5", "5.9").
		QString text = QString::number(value, 'f', max_decimals);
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
		return text;
	}


	QString
	format_lat_lon(
			const GPlatesMaths::PointOnSphere &point)
	{
		const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point);
		return QObject::tr("%1°%2, %3°%4")
				.arg(std::fabs(lat_lon.latitude()), 0, 'f', 1)
				.arg(lat_lon.latitude() < 0 ? QObject::tr("S") : QObject::tr("N"))
				.arg(std::fabs(lat_lon.longitude()), 0, 'f', 1)
				.arg(lat_lon.longitude() < 0 ? QObject::tr("W") : QObject::tr("E"));
	}


	QString
	get_frame_assumption_text(
			GPlatesModel::integer_plate_id_type anchor_plate_id)
	{
		return QObject::tr(
				"Misfit: each pole is rotated with its plate's total rotation at its average age, in the "
				"current anchor plate's frame (anchor %1), and its great-circle distance to the geographic "
				"north pole is measured.\n"
				"This tests the model against paleomagnetism only if the anchor plate is a paleomagnetic "
				"frame (for example anchor 4 in the Full Plate models). In a mantle or hotspot frame true "
				"polar wander moves the poles off the spin axis and the misfits mean little.")
				.arg(anchor_plate_id);
	}


	/**
	 * The plate's poles sorted by age (for the APWP drawing and the probe).
	 */
	std::vector<const GPlatesGui::PoleFitModel::Row *>
	get_plate_rows(
			const std::vector<GPlatesGui::PoleFitModel::Row> &rows,
			GPlatesModel::integer_plate_id_type plate_id)
	{
		std::vector<const GPlatesGui::PoleFitModel::Row *> plate_rows;
		for (const GPlatesGui::PoleFitModel::Row &row : rows)
		{
			if (row.pole.plate_id == plate_id)
			{
				plate_rows.push_back(&row);
			}
		}
		return plate_rows;
	}


	struct Summary
	{
		unsigned int num_poles = 0;
		unsigned int num_classed = 0;     // fitted, with A95
		unsigned int num_inside = 0;
		unsigned int num_within_2 = 0;
		unsigned int num_outside = 0;
		unsigned int num_not_fitted = 0;  // no age, or no rotation at the age
		boost::optional<double> median_ratio;
	};


	Summary
	compute_summary(
			const std::vector<GPlatesGui::PoleFitModel::Row> &rows,
			const boost::optional<GPlatesModel::integer_plate_id_type> &filter_plate)
	{
		Summary summary;
		std::vector<double> ratios;
		for (const GPlatesGui::PoleFitModel::Row &row : rows)
		{
			if (filter_plate && row.pole.plate_id != filter_plate.get())
			{
				continue;
			}
			++summary.num_poles;
			if (!row.fit.fitted)
			{
				++summary.num_not_fitted;
				continue;
			}
			switch (row.fit.fit_class)
			{
			case PoleFit::INSIDE_A95:
				++summary.num_inside;
				++summary.num_classed;
				break;
			case PoleFit::WITHIN_2_A95:
				++summary.num_within_2;
				++summary.num_classed;
				break;
			case PoleFit::OUTSIDE_2_A95:
				++summary.num_outside;
				++summary.num_classed;
				break;
			default:
				break;
			}
			if (row.fit.ratio)
			{
				ratios.push_back(row.fit.ratio.get());
			}
		}

		if (!ratios.empty())
		{
			std::sort(ratios.begin(), ratios.end());
			const std::size_t middle = ratios.size() / 2;
			summary.median_ratio = (ratios.size() % 2)
					? ratios[middle]
					: 0.5 * (ratios[middle - 1] + ratios[middle]);
		}

		return summary;
	}


	QJsonValue
	to_json(
			const boost::optional<double> &value)
	{
		return value ? QJsonValue(value.get()) : QJsonValue();
	}


	void
	add_small_circle(
			GPlatesViewOperations::RenderedGeometryLayer &layer,
			const GPlatesMaths::PointOnSphere &centre,
			const double &radius_degrees,
			const GPlatesGui::Colour &colour,
			float line_width)
	{
		if (radius_degrees <= 0 || radius_degrees >= 180)
		{
			return;
		}

		layer.add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_small_circle(
						GPlatesMaths::SmallCircle::create_colatitude(
								centre.position_vector(),
								GPlatesMaths::convert_deg_to_rad(radius_degrees)),
						colour,
						line_width));
	}


	void
	add_label(
			GPlatesViewOperations::RenderedGeometryLayer &layer,
			const GPlatesMaths::PointOnSphere &point,
			const QString &text,
			const GPlatesGui::Colour &colour)
	{
		QFont font;
		font.setPointSize(10);
		layer.add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_string(
						point,
						text,
						colour,
						GPlatesGui::Colour::get_black(),
						6,
						-4,
						font));
	}
}


namespace GPlatesQtWidgets
{
	/**
	 * Small paleolatitude-versus-age chart for the probe: the model's paleolatitude of a site as a
	 * line, the paleolatitudes the plate's poles predict as points with A95 (and age-range) bars,
	 * and the current reconstruction time as a vertical line.
	 */
	class PaleolatitudeChart :
			public QWidget
	{
	public:

		struct Observation
		{
			double age;
			double latitude;
			double error;
			boost::optional<double> age_older;
			boost::optional<double> age_younger;
			QColor colour;
			QString tooltip;
		};

		explicit
		PaleolatitudeChart(
				QWidget *parent_) :
			QWidget(parent_),
			d_max_age(100),
			d_current_time(0)
		{
			setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			setFixedHeight(170);
		}

		void
		set_data(
				const std::vector<PoleFit::PaleolatitudePoint> &model,
				const std::vector<Observation> &observations,
				const double &max_age)
		{
			d_model = model;
			d_observations = observations;
			d_max_age = (std::max)(max_age, 1.0);
			update();
		}

		void
		set_current_time(
				const double &time)
		{
			if (std::fabs(time - d_current_time) > 1e-9)
			{
				d_current_time = time;
				update();
			}
		}

		QSize
		sizeHint() const override
		{
			return QSize(220, 170);
		}

	protected:

		bool
		event(
				QEvent *event_) override
		{
			if (event_->type() == QEvent::ToolTip)
			{
				QHelpEvent *help_event = static_cast<QHelpEvent *>(event_);
				const QRectF plot = get_plot_rect();
				const Range lat_range = get_latitude_range();
				int nearest = -1;
				double nearest_distance = 8.0;  // pixels
				for (unsigned int n = 0; n < d_observations.size(); ++n)
				{
					const QPointF point = to_pixel(plot, lat_range, d_observations[n].age, d_observations[n].latitude);
					const double distance = std::hypot(point.x() - help_event->pos().x(), point.y() - help_event->pos().y());
					if (distance < nearest_distance)
					{
						nearest_distance = distance;
						nearest = static_cast<int>(n);
					}
				}
				if (nearest >= 0)
				{
					QToolTip::showText(help_event->globalPos(), d_observations[nearest].tooltip, this);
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

		void
		paintEvent(
				QPaintEvent *) override
		{
			QPainter painter(this);
			painter.setRenderHint(QPainter::Antialiasing, true);

			const QPalette &pal = palette();
			painter.fillRect(rect(), pal.base());

			const QRectF plot = get_plot_rect();
			const Range lat_range = get_latitude_range();

			QFont small_font = font();
			small_font.setPointSizeF(small_font.pointSizeF() * 0.85);
			painter.setFont(small_font);

			QColor grid_colour = pal.text().color();
			grid_colour.setAlpha(40);
			QColor axis_text_colour = pal.text().color();
			axis_text_colour.setAlpha(170);

			// Latitude grid and labels.
			const double lat_step = (lat_range.max - lat_range.min > 90) ? 30 : ((lat_range.max - lat_range.min > 40) ? 20 : 10);
			for (double lat = std::ceil(lat_range.min / lat_step) * lat_step; lat <= lat_range.max + 1e-6; lat += lat_step)
			{
				const double y = to_pixel(plot, lat_range, 0, lat).y();
				QColor line_colour = grid_colour;
				if (std::fabs(lat) < 1e-6)
				{
					line_colour.setAlpha(110);  // the equator
				}
				painter.setPen(QPen(line_colour, 1));
				painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
				painter.setPen(axis_text_colour);
				painter.drawText(
						QRectF(0, y - 8, plot.left() - 4, 16),
						Qt::AlignRight | Qt::AlignVCenter,
						QString::number(lat) + QChar(0x00b0));
			}

			// Age grid and labels.
			const double age_step = get_nice_step(d_max_age / 5.0);
			for (double age = 0; age <= d_max_age + 1e-6; age += age_step)
			{
				const double x = to_pixel(plot, lat_range, age, 0).x();
				painter.setPen(QPen(grid_colour, 1));
				painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
				painter.setPen(axis_text_colour);
				painter.drawText(
						QRectF(x - 30, plot.bottom() + 2, 60, 14),
						Qt::AlignHCenter | Qt::AlignTop,
						QString::number(age));
			}
			painter.drawText(
					QRectF(plot.right() - 40, plot.bottom() + 2, 40, 14),
					Qt::AlignRight | Qt::AlignTop,
					QObject::tr("Ma"));

			painter.save();
			painter.setClipRect(plot.adjusted(-6, -6, 6, 6));

			// Current reconstruction time.
			if (d_current_time >= 0 && d_current_time <= d_max_age)
			{
				const double x = to_pixel(plot, lat_range, d_current_time, 0).x();
				QPen time_pen(pal.highlight().color(), 1, Qt::DashLine);
				painter.setPen(time_pen);
				painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
			}

			// Model paleolatitude (broken where the plate has no rotation).
			if (!d_model.empty())
			{
				QPainterPath path;
				const double age_gap = (d_model.size() > 1) ? 1.5 * (d_model[1].age - d_model[0].age) : 0;
				for (unsigned int n = 0; n < d_model.size(); ++n)
				{
					const QPointF point = to_pixel(plot, lat_range, d_model[n].age, d_model[n].latitude);
					if (n == 0 || d_model[n].age - d_model[n - 1].age > age_gap + 1e-6)
					{
						path.moveTo(point);
					}
					else
					{
						path.lineTo(point);
					}
				}
				painter.setPen(QPen(get_apwp_colour(), 2));
				painter.setBrush(Qt::NoBrush);
				painter.drawPath(path);
			}

			// Poles' paleolatitudes with A95 and age-range bars.
			for (const Observation &observation : d_observations)
			{
				const QPointF centre = to_pixel(plot, lat_range, observation.age, observation.latitude);
				painter.setPen(QPen(observation.colour, 1));
				if (observation.error > 0)
				{
					painter.drawLine(
							to_pixel(plot, lat_range, observation.age, observation.latitude - observation.error),
							to_pixel(plot, lat_range, observation.age, observation.latitude + observation.error));
				}
				if (observation.age_older && observation.age_younger)
				{
					painter.drawLine(
							to_pixel(plot, lat_range, observation.age_younger.get(), observation.latitude),
							to_pixel(plot, lat_range, observation.age_older.get(), observation.latitude));
				}
				painter.setBrush(observation.colour);
				painter.drawEllipse(centre, 3.0, 3.0);
			}

			painter.restore();

			// Frame.
			painter.setPen(QPen(grid_colour, 1));
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(plot);
		}

	private:

		struct Range
		{
			double min;
			double max;
		};

		QRectF
		get_plot_rect() const
		{
			return QRectF(36, 6, (std::max)(width() - 36 - 8, 10), (std::max)(height() - 6 - 18, 10));
		}

		Range
		get_latitude_range() const
		{
			double min_lat = 90, max_lat = -90;
			for (const PoleFit::PaleolatitudePoint &point : d_model)
			{
				min_lat = (std::min)(min_lat, point.latitude);
				max_lat = (std::max)(max_lat, point.latitude);
			}
			for (const Observation &observation : d_observations)
			{
				if (observation.age > d_max_age)
				{
					continue;
				}
				min_lat = (std::min)(min_lat, observation.latitude - observation.error);
				max_lat = (std::max)(max_lat, observation.latitude + observation.error);
			}
			if (min_lat > max_lat)
			{
				min_lat = -30;
				max_lat = 30;
			}

			Range range;
			range.min = (std::max)(-90.0, std::floor((min_lat - 5) / 10) * 10);
			range.max = (std::min)(90.0, std::ceil((max_lat + 5) / 10) * 10);
			if (range.max - range.min < 20)
			{
				range.max = (std::min)(90.0, range.min + 20);
				range.min = range.max - 20;
			}
			return range;
		}

		QPointF
		to_pixel(
				const QRectF &plot,
				const Range &lat_range,
				const double &age,
				const double &latitude) const
		{
			const double x = plot.left() + plot.width() * age / d_max_age;
			const double y = plot.bottom() - plot.height() * (latitude - lat_range.min) / (lat_range.max - lat_range.min);
			return QPointF(x, y);
		}

		static
		double
		get_nice_step(
				const double &rough_step)
		{
			const double magnitude = std::pow(10.0, std::floor(std::log10((std::max)(rough_step, 1e-6))));
			const double fraction = rough_step / magnitude;
			const double nice = (fraction <= 1) ? 1 : ((fraction <= 2) ? 2 : ((fraction <= 5) ? 5 : 10));
			return nice * magnitude;
		}


		std::vector<PoleFit::PaleolatitudePoint> d_model;
		std::vector<Observation> d_observations;
		double d_max_age;
		double d_current_time;
	};
}


GPlatesQtWidgets::PoleFitDock::PoleFitDock(
		GPlatesGui::DockState &dock_state,
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow &main_window) :
	DockWidget(tr("Pole Fit"), dock_state, main_window, QString("PoleFit")),
	d_application_state(application_state),
	d_view_state(view_state),
	d_main_window(main_window),
	d_model(new GPlatesGui::PoleFitModel(application_state, view_state, this)),
	d_plate_filter(NULL),
	d_either_pole_checkbox(NULL),
	d_table(NULL),
	d_table_model(NULL),
	d_summary_label(NULL),
	d_apwp_checkbox(NULL),
	d_paleo_positions_checkbox(NULL),
	d_max_age_spinbox(NULL),
	d_step_spinbox(NULL),
	d_apwp_label(NULL),
	d_probe_button(NULL),
	d_probe_widget(NULL),
	d_probe_lat(NULL),
	d_probe_lon(NULL),
	d_probe_plate(NULL),
	d_probe_label(NULL),
	d_probe_chart(NULL),
	d_update_timer(new QTimer(this)),
	d_highlight_age(0),
	d_table_generation(0),
	d_filling(false)
{
	GPlatesViewOperations::RenderedGeometryCollection &rendered_geometry_collection =
			d_view_state.get_rendered_geometry_collection();
	// Child layers are drawn in the order they are created: poles, then the path over them, then
	// the selected pole's highlight on top.
	d_apwp_poles_layer = rendered_geometry_collection.create_child_rendered_layer_and_transfer_ownership(
			GPlatesViewOperations::RenderedGeometryCollection::OVERLAY_LAYER);
	d_apwp_poles_layer->set_active(false);
	d_apwp_layer = rendered_geometry_collection.create_child_rendered_layer_and_transfer_ownership(
			GPlatesViewOperations::RenderedGeometryCollection::OVERLAY_LAYER);
	d_apwp_layer->set_active(false);
	d_highlight_layer = rendered_geometry_collection.create_child_rendered_layer_and_transfer_ownership(
			GPlatesViewOperations::RenderedGeometryCollection::OVERLAY_LAYER);
	d_highlight_layer->set_active(false);

	d_update_timer->setSingleShot(true);
	d_update_timer->setInterval(0);
	QObject::connect(d_update_timer, SIGNAL(timeout()), this, SLOT(update_now()));

	set_up_ui();

	QObject::connect(
			&d_application_state, SIGNAL(reconstructed(GPlatesAppLogic::ApplicationState &)),
			this, SLOT(handle_reconstructed()));

	// Layer visibility and enabling, and new or removed layers, change which poles are listed.
	GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();
	QObject::connect(&visual_layers, SIGNAL(layer_added(size_t)), this, SLOT(schedule_update()));
	QObject::connect(&visual_layers, SIGNAL(layer_removed(size_t)), this, SLOT(schedule_update()));
	QObject::connect(&visual_layers, SIGNAL(layer_modified(size_t)), this, SLOT(schedule_update()));
	QObject::connect(&visual_layers, SIGNAL(layer_order_changed(size_t, size_t)), this, SLOT(schedule_update()));

	QObject::connect(d_model, SIGNAL(rows_changed()), this, SLOT(handle_rows_changed()));

	// The APWP is drawn only while the panel is open (it may be behind another tab).
	QObject::connect(toggleViewAction(), SIGNAL(toggled(bool)), this, SLOT(update_apwp_overlay()));
	QObject::connect(toggleViewAction(), SIGNAL(toggled(bool)), this, SLOT(schedule_update()));

	// Agent channel: "pole_fit" drives this panel and returns the misfits.
	QPointer<PoleFitDock> self(this);
	GPlatesGui::AgentCommandServer::register_command(
			"pole_fit",
			[self](const QJsonObject &command, QJsonObject &result)
			{
				if (!self)
				{
					result["ok"] = false;
					result["error"] = "The Pole Fit panel is not available.";
					return;
				}
				self->execute_agent_command(command, result);
			});
}


GPlatesQtWidgets::PoleFitDock::~PoleFitDock()
{
	// The rendered layers are owned by the shared pointers (destroyed with us).
}


void
GPlatesQtWidgets::PoleFitDock::set_up_ui()
{
	QWidget *container = new QWidget(this);
	QVBoxLayout *outer = new QVBoxLayout(container);
	outer->setContentsMargins(6, 6, 6, 6);
	outer->setSpacing(4);

	//
	// Plate filter and polarity option.
	//
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);

		QLabel *plate_caption = new QLabel(tr("Plate"), container);
		row->addWidget(plate_caption);

		d_plate_filter = new QComboBox(container);
		d_plate_filter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		d_plate_filter->setMinimumContentsLength(6);
		d_plate_filter->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		d_plate_filter->setToolTip(tr("Show the poles of one plate (its model APWP is drawn when Model APWP is on)."));
		d_plate_filter->addItem(tr("All plates"));
		row->addWidget(d_plate_filter, 1);

		d_either_pole_checkbox = new QCheckBox(tr("Either pole"), container);
		d_either_pole_checkbox->setChecked(d_model->get_either_pole());
		d_either_pole_checkbox->setToolTip(
				tr("Compare each pole with whichever geographic pole is closer to it after reconstruction, "
					"for compilations that mix normal and reversed poles or list south poles "
					"(for example the *_rev.gpml files). Off: every pole is compared with the north pole."));
		row->addWidget(d_either_pole_checkbox);

		outer->addLayout(row);
	}

	//
	// Pole table.
	//
	d_table_model = new QStandardItemModel(0, NUM_COLUMNS, this);
	d_table_model->setSortRole(SORT_ROLE);
	for (const std::pair<int, QString> &header : std::vector<std::pair<int, QString>>{
			{ COLUMN_NAME, tr("Pole") }, { COLUMN_AGE, tr("Age") }, { COLUMN_RATIO, tr("/A95") },
			{ COLUMN_MISFIT, tr("Misfit") }, { COLUMN_A95, tr("A95") }, { COLUMN_PLATE, tr("Plate") } })
	{
		d_table_model->setHeaderData(header.first, Qt::Horizontal, header.second);
	}
	d_table_model->setHeaderData(COLUMN_NAME, Qt::Horizontal,
			tr("Pole name (the age range and pole position are left out; hover a name for all of it)"), Qt::ToolTipRole);
	d_table_model->setHeaderData(COLUMN_PLATE, Qt::Horizontal, tr("Reconstruction plate ID"), Qt::ToolTipRole);
	d_table_model->setHeaderData(COLUMN_AGE, Qt::Horizontal,
			tr("Average age (Ma), ± half the age range when the name starts with one (\"488-472 Ma ...\")"),
			Qt::ToolTipRole);
	d_table_model->setHeaderData(COLUMN_A95, Qt::Horizontal, tr("A95 (degrees)"), Qt::ToolTipRole);

	d_table = new QTableView(container);
	d_table->setModel(d_table_model);
	d_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d_table->setSelectionMode(QAbstractItemView::SingleSelection);
	d_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d_table->setSortingEnabled(true);
	d_table->sortByColumn(COLUMN_AGE, Qt::AscendingOrder);
	d_table->setWordWrap(false);
	d_table->setTextElideMode(Qt::ElideRight);
	d_table->setAlternatingRowColors(true);
	d_table->verticalHeader()->setVisible(false);
	d_table->verticalHeader()->setDefaultSectionSize(d_table->fontMetrics().height() + 4);
	// The name column takes the width the others leave (see fit_name_column()), but no less than
	// a dozen characters: in a narrow panel the table then scrolls sideways instead.
	d_table->horizontalHeader()->setSectionResizeMode(COLUMN_NAME, QHeaderView::Interactive);
	for (int column = 0; column < NUM_COLUMNS; ++column)
	{
		if (column != COLUMN_NAME)
		{
			d_table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
		}
	}
	d_table->viewport()->installEventFilter(this);
	QObject::connect(
			d_table->horizontalHeader(), &QHeaderView::sectionResized,
			this, [this](int logical_index, int, int)
			{
				if (logical_index != COLUMN_NAME)
				{
					fit_name_column();
				}
			});
	d_table->horizontalHeader()->setHighlightSections(false);
	d_table->setMinimumHeight(5 * d_table->verticalHeader()->defaultSectionSize());
	d_table->setToolTip(tr("Click a pole (or press Return) to go to its age and centre on it. "
			"Cmd+C copies the listed poles as tab-separated text."));
	d_table->installEventFilter(this);
	outer->addWidget(d_table, 1);

	//
	// Summary.
	//
	d_summary_label = new QLabel(container);
	d_summary_label->setWordWrap(true);
	d_summary_label->setTextFormat(Qt::RichText);
	d_summary_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_summary_label->setMinimumWidth(0);
	outer->addWidget(d_summary_label);

	//
	// Model APWP (two short rows, so that a narrow panel does not scroll sideways).
	//
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 6, 0, 0);

		d_apwp_checkbox = new QCheckBox(tr("Model APWP"), container);
		d_apwp_checkbox->setToolTip(
				tr("Draw the plate's model apparent polar wander path on the globe: the geographic north "
					"pole seen from the plate in present-day coordinates (rotated by the inverse of the "
					"plate's total rotation in the anchor frame), with the plate's poles and their A95 "
					"circles. The plate is the one chosen above, else the plate of the selected pole."));
		row->addWidget(d_apwp_checkbox);
		row->addSpacing(10);

		d_paleo_positions_checkbox = new QCheckBox(tr("Paleo positions"), container);
		d_paleo_positions_checkbox->setToolTip(
				tr("Instead of the present-day path, draw the plate's poles rotated to their ages "
					"(anchor frame): a perfect fit puts every pole on the geographic north pole."));
		row->addWidget(d_paleo_positions_checkbox);
		row->addStretch(1);
		outer->addLayout(row);

		QHBoxLayout *ages_row = new QHBoxLayout();
		ages_row->setContentsMargins(0, 0, 0, 0);
		ages_row->addWidget(new QLabel(tr("Ages to"), container));
		d_max_age_spinbox = new QSpinBox(container);
		d_max_age_spinbox->setRange(0, 4000);
		d_max_age_spinbox->setSingleStep(50);
		d_max_age_spinbox->setSpecialValueText(tr("auto"));
		d_max_age_spinbox->setSuffix(tr(" Ma"));
		d_max_age_spinbox->setValue(0);
		d_max_age_spinbox->setToolTip(tr("Oldest age of the path and the probe chart (auto: just past the plate's oldest pole)."));
		ages_row->addWidget(d_max_age_spinbox);

		ages_row->addSpacing(6);
		ages_row->addWidget(new QLabel(tr("step"), container));
		d_step_spinbox = new QSpinBox(container);
		d_step_spinbox->setRange(1, 100);
		d_step_spinbox->setValue(10);
		d_step_spinbox->setSuffix(tr(" Myr"));
		d_step_spinbox->setToolTip(tr("Time between path points (labels every 50 Myr)."));
		ages_row->addWidget(d_step_spinbox);
		ages_row->addStretch(1);
		outer->addLayout(ages_row);

		d_apwp_label = new QLabel(container);
		d_apwp_label->setWordWrap(true);
		d_apwp_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		d_apwp_label->setMinimumWidth(0);
		d_apwp_label->setStyleSheet("color: palette(mid);");
		outer->addWidget(d_apwp_label);
	}

	//
	// Paleolatitude probe (collapsed until opened).
	//
	{
		d_probe_button = new QToolButton(container);
		d_probe_button->setText(tr("Paleolatitude probe"));
		d_probe_button->setCheckable(true);
		d_probe_button->setChecked(false);
		d_probe_button->setArrowType(Qt::RightArrow);
		d_probe_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		d_probe_button->setAutoRaise(true);
		d_probe_button->setToolTip(tr("A site's model paleolatitude through time, with the paleolatitudes the plate's poles predict for it."));
		outer->addWidget(d_probe_button);

		d_probe_widget = new QWidget(container);
		QVBoxLayout *probe_layout = new QVBoxLayout(d_probe_widget);
		probe_layout->setContentsMargins(0, 0, 0, 0);
		probe_layout->setSpacing(4);

		QHBoxLayout *site_row = new QHBoxLayout();
		site_row->setContentsMargins(0, 0, 0, 0);
		site_row->addWidget(new QLabel(tr("Lat"), d_probe_widget));
		d_probe_lat = new QDoubleSpinBox(d_probe_widget);
		d_probe_lat->setRange(-90, 90);
		d_probe_lat->setDecimals(2);
		d_probe_lat->setKeyboardTracking(false);
		site_row->addWidget(d_probe_lat);
		site_row->addWidget(new QLabel(tr("Lon"), d_probe_widget));
		d_probe_lon = new QDoubleSpinBox(d_probe_widget);
		d_probe_lon->setRange(-180, 180);
		d_probe_lon->setDecimals(2);
		d_probe_lon->setKeyboardTracking(false);
		site_row->addWidget(d_probe_lon);
		site_row->addStretch(1);
		probe_layout->addLayout(site_row);

		QHBoxLayout *plate_row = new QHBoxLayout();
		plate_row->setContentsMargins(0, 0, 0, 0);
		plate_row->addWidget(new QLabel(tr("Plate"), d_probe_widget));
		d_probe_plate = new QLineEdit(d_probe_widget);
		d_probe_plate->setValidator(new QIntValidator(0, 999999999, d_probe_plate));
		d_probe_plate->setMaxLength(9);
		d_probe_plate->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		d_probe_plate->setMaximumWidth(8 * d_probe_plate->fontMetrics().averageCharWidth() + 12);
		plate_row->addWidget(d_probe_plate, 1);
		QPushButton *use_focus_button = new QPushButton(tr("Use Focused Feature"), d_probe_widget);
		use_focus_button->setToolTip(
				tr("Take the site and plate from the feature selected on the globe (its centre, at present day)."));
		plate_row->addWidget(use_focus_button);
		plate_row->addStretch(1);
		probe_layout->addLayout(plate_row);

		d_probe_chart = new PaleolatitudeChart(d_probe_widget);
		probe_layout->addWidget(d_probe_chart);

		d_probe_label = new QLabel(d_probe_widget);
		d_probe_label->setWordWrap(true);
		d_probe_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		d_probe_label->setMinimumWidth(0);
		d_probe_label->setStyleSheet("color: palette(mid);");
		probe_layout->addWidget(d_probe_label);

		d_probe_widget->setVisible(false);
		outer->addWidget(d_probe_widget);

		QObject::connect(d_probe_button, SIGNAL(toggled(bool)), this, SLOT(handle_probe_toggled(bool)));
		QObject::connect(use_focus_button, SIGNAL(clicked()), this, SLOT(use_focused_feature_as_probe_site()));
		QObject::connect(d_probe_lat, SIGNAL(valueChanged(double)), this, SLOT(update_probe()));
		QObject::connect(d_probe_lon, SIGNAL(valueChanged(double)), this, SLOT(update_probe()));
		QObject::connect(d_probe_plate, SIGNAL(editingFinished()), this, SLOT(update_probe()));
	}

	QObject::connect(d_plate_filter, SIGNAL(currentIndexChanged(int)), this, SLOT(handle_plate_filter_changed()));
	QObject::connect(d_either_pole_checkbox, SIGNAL(toggled(bool)), this, SLOT(handle_either_pole_toggled(bool)));
	QObject::connect(d_table, SIGNAL(clicked(const QModelIndex &)), this, SLOT(handle_table_clicked(const QModelIndex &)));
	QObject::connect(
			d_table->selectionModel(), SIGNAL(currentRowChanged(const QModelIndex &, const QModelIndex &)),
			this, SLOT(handle_current_row_changed()));
	QObject::connect(d_apwp_checkbox, SIGNAL(toggled(bool)), this, SLOT(update_apwp_overlay()));
	QObject::connect(d_paleo_positions_checkbox, SIGNAL(toggled(bool)), this, SLOT(update_apwp_overlay()));
	QObject::connect(d_max_age_spinbox, SIGNAL(valueChanged(int)), this, SLOT(update_apwp_overlay()));
	QObject::connect(d_max_age_spinbox, SIGNAL(valueChanged(int)), this, SLOT(update_probe()));
	QObject::connect(d_step_spinbox, SIGNAL(valueChanged(int)), this, SLOT(update_apwp_overlay()));
	QObject::connect(d_step_spinbox, SIGNAL(valueChanged(int)), this, SLOT(update_probe()));

	// No minimum width: the scroll area shows a scroll bar in a narrow (tiled) window instead.
	setWidget(wrap_in_scroll_area(container, this));
}


void
GPlatesQtWidgets::PoleFitDock::showEvent(
		QShowEvent *event_)
{
	DockWidget::showEvent(event_);
	schedule_update();
}


bool
GPlatesQtWidgets::PoleFitDock::eventFilter(
		QObject *watched,
		QEvent *event_)
{
	if (d_table && watched == d_table->viewport() && event_->type() == QEvent::Resize)
	{
		fit_name_column();
	}

	// Return / Enter in the table goes to the selected pole (like a click).
	if (watched == d_table &&
		event_->type() == QEvent::KeyPress)
	{
		QKeyEvent *key_event = static_cast<QKeyEvent *>(event_);
		if (key_event->matches(QKeySequence::Copy))
		{
			copy_table_to_clipboard();
			return true;
		}
		if (key_event->key() == Qt::Key_Return || key_event->key() == Qt::Key_Enter)
		{
			const boost::optional<std::size_t> row_index = get_current_row_index();
			if (row_index)
			{
				jump_to_row(row_index.get());
			}
			return true;
		}
	}

	return DockWidget::eventFilter(watched, event_);
}


void
GPlatesQtWidgets::PoleFitDock::fit_name_column()
{
	int other_columns_width = 0;
	for (int column = 0; column < NUM_COLUMNS; ++column)
	{
		if (column != COLUMN_NAME)
		{
			other_columns_width += d_table->horizontalHeader()->sectionSize(column);
		}
	}

	const int min_width = MIN_NAME_COLUMN_CHARACTERS * d_table->fontMetrics().averageCharWidth();
	d_table->horizontalHeader()->resizeSection(
			COLUMN_NAME,
			(std::max)(min_width, d_table->viewport()->width() - other_columns_width));
}


void
GPlatesQtWidgets::PoleFitDock::copy_table_to_clipboard()
{
	// The listed poles, in the table's order, as tab-separated text (pastes into a spreadsheet).
	QStringList lines;
	lines << QStringList({ "name", "plate_id", "age_ma", "age_older_ma", "age_younger_ma", "a95",
			"pole_lat", "pole_lon", "misfit_deg", "misfit_over_a95", "compared_with", "anchor_plate_id",
			"feature_id" }).join('\t');
	for (int table_row = 0; table_row < d_table_model->rowCount(); ++table_row)
	{
		const boost::optional<std::size_t> row_index = get_row_index(table_row);
		if (!row_index)
		{
			continue;
		}
		const GPlatesGui::PoleFitModel::Row &row = d_model->get_rows()[row_index.get()];
		const GPlatesMaths::LatLonPoint pole = GPlatesMaths::make_lat_lon_point(row.pole.pole);
		QString name = row.pole.name;
		name.replace('\t', ' ');
		lines << QStringList({
				name,
				QString::number(row.pole.plate_id),
				row.pole.age ? QString::number(row.pole.age.get()) : QString(),
				row.pole.age_older ? QString::number(row.pole.age_older.get()) : QString(),
				row.pole.age_younger ? QString::number(row.pole.age_younger.get()) : QString(),
				row.pole.a95 ? QString::number(row.pole.a95.get()) : QString(),
				QString::number(pole.latitude(), 'f', 4),
				QString::number(pole.longitude(), 'f', 4),
				row.fit.fitted ? QString::number(row.fit.misfit, 'f', 3) : QString(),
				row.fit.ratio ? QString::number(row.fit.ratio.get(), 'f', 3) : QString(),
				row.fit.fitted ? (row.fit.reversed ? QString("south") : QString("north")) : QString(),
				QString::number(d_model->get_anchor_plate_id()),
				row.pole.feature_id }).join('\t');
	}

	QApplication::clipboard()->setText(lines.join('\n') + '\n');
	d_main_window.statusBar()->showMessage(tr("Copied %1 poles to the clipboard.").arg(lines.size() - 1), 3000);
}


void
GPlatesQtWidgets::PoleFitDock::handle_reconstructed()
{
	// A clicked pole stays highlighted only while the time is its age.
	if (d_highlight_feature_id &&
		std::fabs(d_application_state.get_current_reconstruction_time() - d_highlight_age) > 1e-3)
	{
		clear_highlight();
	}

	if (d_probe_chart && d_probe_widget->isVisible())
	{
		d_probe_chart->set_current_time(d_application_state.get_current_reconstruction_time());
	}

	// Misfits do not depend on the time: this only checks (cheaply) whether the anchor, the pole
	// layers or the rotations changed.
	schedule_update();
}


void
GPlatesQtWidgets::PoleFitDock::schedule_update()
{
	if (!toggleViewAction()->isChecked())
	{
		return;
	}

	d_update_timer->start();
}


void
GPlatesQtWidgets::PoleFitDock::update_now()
{
	if (!toggleViewAction()->isChecked())
	{
		return;
	}

	d_model->update();

	// The rows may have been recomputed elsewhere (e.g. for the Problems panel) while we were closed.
	if (d_table_generation != d_model->get_generation())
	{
		handle_rows_changed();
	}
}


void
GPlatesQtWidgets::PoleFitDock::handle_rows_changed()
{
	d_table_generation = d_model->get_generation();

	fill_plate_filter();
	fill_table();
	update_summary();
	update_apwp_overlay();
	update_highlight();
	update_probe();
}


void
GPlatesQtWidgets::PoleFitDock::fill_plate_filter()
{
	const boost::optional<GPlatesModel::integer_plate_id_type> filter_plate = get_filter_plate();

	std::map<GPlatesModel::integer_plate_id_type, unsigned int> num_poles_per_plate;
	for (const GPlatesGui::PoleFitModel::Row &row : d_model->get_rows())
	{
		++num_poles_per_plate[row.pole.plate_id];
	}

	d_filling = true;
	d_plate_filter->clear();
	d_plate_filter->addItem(tr("All plates"));
	for (const auto &plate : num_poles_per_plate)
	{
		d_plate_filter->addItem(
				tr("%1  (%2)").arg(plate.first).arg(plate.second),
				QVariant(static_cast<uint>(plate.first)));
	}

	int index = 0;
	if (filter_plate)
	{
		index = d_plate_filter->findData(QVariant(static_cast<uint>(filter_plate.get())));
		if (index < 0)
		{
			// Keep the user's choice even if its poles are gone for now (e.g. a layer is hidden).
			d_plate_filter->addItem(
					tr("%1  (0)").arg(filter_plate.get()),
					QVariant(static_cast<uint>(filter_plate.get())));
			index = d_plate_filter->count() - 1;
		}
	}
	d_plate_filter->setCurrentIndex(index);
	d_filling = false;
}


void
GPlatesQtWidgets::PoleFitDock::fill_table()
{
	// Keep the selected pole selected.
	boost::optional<QString> selected_feature_id;
	{
		const QModelIndex current = d_table->currentIndex();
		if (current.isValid())
		{
			const QVariant feature_id = d_table_model->item(current.row(), COLUMN_NAME)->data(Qt::UserRole + 3);
			if (feature_id.isValid())
			{
				selected_feature_id = feature_id.toString();
			}
		}
	}

	d_filling = true;
	d_table->setUpdatesEnabled(false);
	d_table_model->removeRows(0, d_table_model->rowCount());

	const boost::optional<GPlatesModel::integer_plate_id_type> filter_plate = get_filter_plate();
	const QString frame_text = get_frame_assumption_text(d_model->get_anchor_plate_id());
	d_table_model->setHeaderData(COLUMN_MISFIT, Qt::Horizontal,
			tr("Misfit in degrees.\n\n") + frame_text, Qt::ToolTipRole);
	d_table_model->setHeaderData(COLUMN_RATIO, Qt::Horizontal,
			tr("Misfit / A95: green ≤ 1, amber ≤ 2, red beyond.\n\n") + frame_text, Qt::ToolTipRole);

	const std::vector<GPlatesGui::PoleFitModel::Row> &rows = d_model->get_rows();
	for (std::size_t n = 0; n < rows.size(); ++n)
	{
		const GPlatesGui::PoleFitModel::Row &row = rows[n];
		if (filter_plate && row.pole.plate_id != filter_plate.get())
		{
			continue;
		}

		QList<QStandardItem *> items;
		for (int column = 0; column < NUM_COLUMNS; ++column)
		{
			QStandardItem *item = new QStandardItem();
			item->setEditable(false);
			if (column != COLUMN_NAME)
			{
				item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
			}
			items.append(item);
		}

		// Name.
		const QString short_name = PoleFit::get_short_name(row.pole.name);
		items[COLUMN_NAME]->setText(short_name.isEmpty() ? row.pole.feature_id : short_name);
		items[COLUMN_NAME]->setData(short_name.toLower(), SORT_ROLE);
		items[COLUMN_NAME]->setData(static_cast<qulonglong>(n), ROW_INDEX_ROLE);
		items[COLUMN_NAME]->setData(row.pole.feature_id, Qt::UserRole + 3);
		QString name_tooltip = row.pole.name.isEmpty() ? tr("(no name)") : row.pole.name;
		name_tooltip += tr("\nPole %1").arg(format_lat_lon(row.pole.pole));
		if (row.pole.site)
		{
			name_tooltip += tr(", site %1").arg(format_lat_lon(row.pole.site.get()));
		}
		name_tooltip += tr("\nLayer: %1\nFeature ID: %2").arg(row.layer_name, row.pole.feature_id);
		items[COLUMN_NAME]->setToolTip(name_tooltip);

		// Plate.
		items[COLUMN_PLATE]->setText(row.pole.has_plate_id ? QString::number(row.pole.plate_id) : tr("0?"));
		items[COLUMN_PLATE]->setData(static_cast<double>(row.pole.plate_id), SORT_ROLE);
		if (!row.pole.has_plate_id)
		{
			items[COLUMN_PLATE]->setToolTip(tr("No reconstruction plate ID: reconstructed as plate 0, as the VGP layer does."));
		}

		// Age.
		if (row.pole.age)
		{
			QString age_text = format_number(row.pole.age.get(), 1);
			if (row.pole.age_older && row.pole.age_younger)
			{
				const double half_range = 0.5 * (row.pole.age_older.get() - row.pole.age_younger.get());
				if (half_range > 0)
				{
					age_text += QString(" ± %1").arg(format_number(half_range, 1));
				}
				items[COLUMN_AGE]->setToolTip(tr("%1–%2 Ma, average %3 Ma")
						.arg(format_number(row.pole.age_older.get(), 1))
						.arg(format_number(row.pole.age_younger.get(), 1))
						.arg(format_number(row.pole.age.get(), 1)));
			}
			items[COLUMN_AGE]->setText(age_text);
			items[COLUMN_AGE]->setData(row.pole.age.get(), SORT_ROLE);
		}
		else
		{
			items[COLUMN_AGE]->setText(QString::fromUtf8("—"));
			items[COLUMN_AGE]->setData(MISSING, SORT_ROLE);
			items[COLUMN_AGE]->setToolTip(tr("No gpml:averageAge"));
		}

		// A95.
		if (row.pole.a95)
		{
			items[COLUMN_A95]->setText(format_number(row.pole.a95.get(), 1));
			items[COLUMN_A95]->setData(row.pole.a95.get(), SORT_ROLE);
		}
		else
		{
			items[COLUMN_A95]->setText(QString::fromUtf8("—"));
			items[COLUMN_A95]->setData(MISSING, SORT_ROLE);
			items[COLUMN_A95]->setToolTip(tr("No gpml:poleA95"));
		}

		// Misfit and misfit / A95.
		if (row.fit.fitted)
		{
			items[COLUMN_MISFIT]->setText(QString::number(row.fit.misfit, 'f', 1));
			items[COLUMN_MISFIT]->setData(row.fit.misfit, SORT_ROLE);

			QString misfit_tooltip = tr("Reconstructed pole at %1 Ma: %2\n%3° from the geographic %4 pole")
					.arg(format_number(row.pole.age.get(), 1))
					.arg(format_lat_lon(row.fit.reversed
							? GPlatesMaths::get_antipodal_point(row.fit.reconstructed_pole)
							: row.fit.reconstructed_pole))
					.arg(row.fit.misfit, 0, 'f', 1)
					.arg(row.fit.reversed ? tr("south") : tr("north"));
			if (row.fit.reversed)
			{
				QFont italic_font = items[COLUMN_MISFIT]->font();
				italic_font.setItalic(true);
				items[COLUMN_MISFIT]->setFont(italic_font);
				misfit_tooltip += tr(" (reversed polarity: closer to the south pole)");
			}
			items[COLUMN_MISFIT]->setToolTip(misfit_tooltip);

			if (row.fit.ratio)
			{
				items[COLUMN_RATIO]->setText(QString::number(row.fit.ratio.get(), 'f', 1));
				items[COLUMN_RATIO]->setData(row.fit.ratio.get(), SORT_ROLE);
			}
			else
			{
				items[COLUMN_RATIO]->setText(QString::fromUtf8("—"));
				items[COLUMN_RATIO]->setData(MISSING, SORT_ROLE);
			}

			if (row.fit.fit_class != PoleFit::NO_A95)
			{
				QColor background = get_fit_colour(row.fit.fit_class);
				background.setAlpha(90);
				items[COLUMN_MISFIT]->setBackground(background);
				items[COLUMN_RATIO]->setBackground(background);

				// A swatch by the name too, so the fit shows however narrow the panel is.
				items[COLUMN_NAME]->setData(get_fit_colour(row.fit.fit_class), Qt::DecorationRole);
			}
		}
		else
		{
			const QString reason = row.pole.age
					? tr("Plate %1 has no rotation at %2 Ma (anchor %3)")
							.arg(row.pole.plate_id)
							.arg(format_number(row.pole.age.get(), 1))
							.arg(d_model->get_anchor_plate_id())
					: tr("No age (gpml:averageAge)");
			for (int column : { int(COLUMN_MISFIT), int(COLUMN_RATIO) })
			{
				items[column]->setText(QString::fromUtf8("—"));
				items[column]->setData(MISSING, SORT_ROLE);
				items[column]->setToolTip(reason);
			}
		}

		d_table_model->appendRow(items);
	}

	// Re-apply the user's sort.
	d_table_model->sort(
			d_table->horizontalHeader()->sortIndicatorSection(),
			d_table->horizontalHeader()->sortIndicatorOrder());

	if (selected_feature_id)
	{
		for (int table_row = 0; table_row < d_table_model->rowCount(); ++table_row)
		{
			if (d_table_model->item(table_row, COLUMN_NAME)->data(Qt::UserRole + 3).toString() == selected_feature_id.get())
			{
				d_table->setCurrentIndex(d_table_model->index(table_row, COLUMN_NAME));
				d_table->scrollTo(d_table_model->index(table_row, COLUMN_NAME));
				break;
			}
		}
	}

	d_table->setUpdatesEnabled(true);
	d_filling = false;
}


void
GPlatesQtWidgets::PoleFitDock::update_summary()
{
	const GPlatesModel::integer_plate_id_type anchor_plate_id = d_model->get_anchor_plate_id();
	const Summary summary = compute_summary(d_model->get_rows(), get_filter_plate());

	d_summary_label->setToolTip(get_frame_assumption_text(anchor_plate_id));

	if (d_model->get_rows().empty())
	{
		d_summary_label->setText(
				tr("No paleomagnetic poles in the visible layers. Load a GPML file of "
					"gpml:VirtualGeomagneticPole features (pole position, A95, average age, plate ID) "
					"and make its layer visible."));
		return;
	}

	const QString square = "<span style='color:%1;'>\u25a0</span>";
	QString text = tr("<b>%1 / %2</b> inside A95 &nbsp; %3 %4 &nbsp; %5 %6 beyond&nbsp;2\u00d7 &nbsp; median&nbsp;%7&nbsp;\u00d7&nbsp;A95")
			.arg(summary.num_inside)
			.arg(summary.num_classed)
			.arg(square.arg(get_fit_colour(PoleFit::WITHIN_2_A95).name()))
			.arg(summary.num_within_2)
			.arg(square.arg(get_fit_colour(PoleFit::OUTSIDE_2_A95).name()))
			.arg(summary.num_outside)
			.arg(summary.median_ratio ? QString::number(summary.median_ratio.get(), 'f', 2) : QString::fromUtf8("\u2014"));

	QStringList notes;
	notes << tr("anchor %1").arg(anchor_plate_id);
	if (summary.num_not_fitted)
	{
		notes << tr("%1 not fitted (no age or no rotation)").arg(summary.num_not_fitted);
	}
	const unsigned int num_without_a95 = summary.num_poles - summary.num_not_fitted - summary.num_classed;
	if (num_without_a95)
	{
		notes << tr("%1 without A95").arg(num_without_a95);
	}
	if (d_model->get_either_pole())
	{
		notes << tr("either pole");
	}
	text += "<br><span style='color:gray;'>" + notes.join(" \u00b7 ") + "</span>";

	d_summary_label->setText(text);
}


boost::optional<std::size_t>
GPlatesQtWidgets::PoleFitDock::get_row_index(
		int table_row) const
{
	if (table_row < 0 || table_row >= d_table_model->rowCount())
	{
		return boost::none;
	}

	const QVariant row_index = d_table_model->item(table_row, COLUMN_NAME)->data(ROW_INDEX_ROLE);
	if (!row_index.isValid() ||
		row_index.toULongLong() >= d_model->get_rows().size())
	{
		return boost::none;
	}

	return static_cast<std::size_t>(row_index.toULongLong());
}


boost::optional<std::size_t>
GPlatesQtWidgets::PoleFitDock::get_current_row_index() const
{
	const QModelIndex current = d_table->currentIndex();
	if (!current.isValid())
	{
		return boost::none;
	}

	return get_row_index(current.row());
}


boost::optional<GPlatesModel::integer_plate_id_type>
GPlatesQtWidgets::PoleFitDock::get_filter_plate() const
{
	const QVariant data = d_plate_filter->currentData();
	if (!data.isValid())
	{
		return boost::none;
	}

	return static_cast<GPlatesModel::integer_plate_id_type>(data.toUInt());
}


boost::optional<GPlatesModel::integer_plate_id_type>
GPlatesQtWidgets::PoleFitDock::get_apwp_plate() const
{
	const boost::optional<GPlatesModel::integer_plate_id_type> filter_plate = get_filter_plate();
	if (filter_plate)
	{
		return filter_plate;
	}

	const boost::optional<std::size_t> row_index = get_current_row_index();
	if (row_index)
	{
		return d_model->get_rows()[row_index.get()].pole.plate_id;
	}

	return boost::none;
}


double
GPlatesQtWidgets::PoleFitDock::get_max_age(
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id) const
{
	if (d_max_age_spinbox->value() > 0)
	{
		return d_max_age_spinbox->value();
	}

	// Auto: a step past the plate's oldest pole (at least 100 Ma).
	const double step = d_step_spinbox->value();
	double oldest = 0;
	bool has_pole = false;
	if (plate_id)
	{
		for (const GPlatesGui::PoleFitModel::Row &row : d_model->get_rows())
		{
			if (row.pole.plate_id == plate_id.get() && row.pole.age)
			{
				oldest = (std::max)(oldest, row.pole.age_older ? row.pole.age_older.get() : row.pole.age.get());
				has_pole = true;
			}
		}
	}
	if (!has_pole)
	{
		return 600;
	}

	return (std::max)(100.0, (std::floor(oldest / step) + 1) * step);
}


void
GPlatesQtWidgets::PoleFitDock::handle_plate_filter_changed()
{
	if (d_filling)
	{
		return;
	}

	fill_table();
	update_summary();
	update_apwp_overlay();
}


void
GPlatesQtWidgets::PoleFitDock::handle_either_pole_toggled(
		bool checked)
{
	d_model->set_either_pole(checked);  // recomputes and emits rows_changed
}


void
GPlatesQtWidgets::PoleFitDock::handle_table_clicked(
		const QModelIndex &index)
{
	const boost::optional<std::size_t> row_index = get_row_index(index.row());
	if (row_index)
	{
		jump_to_row(row_index.get());
	}
}


void
GPlatesQtWidgets::PoleFitDock::handle_current_row_changed()
{
	if (d_filling)
	{
		return;
	}

	// With "All plates" the APWP follows the selected pole's plate.
	if (!get_filter_plate())
	{
		update_apwp_overlay();
	}
}


void
GPlatesQtWidgets::PoleFitDock::jump_to_row(
		std::size_t row_index)
{
	if (row_index >= d_model->get_rows().size())
	{
		return;
	}

	// A copy: changing the time can recompute the rows.
	const GPlatesGui::PoleFitModel::Row row = d_model->get_rows()[row_index];
	if (!row.pole.age)
	{
		return;
	}

	d_highlight_feature_id = row.pole.feature_id;
	d_highlight_age = row.pole.age.get();

	d_view_state.get_animation_controller().set_view_time(row.pole.age.get());

	// Centre on the reconstructed site, else the reconstructed pole as the VGP layer draws it.
	GPlatesMaths::PointOnSphere centre = row.pole.pole;
	if (row.fit.fitted)
	{
		centre = row.fit.reconstructed_site
				? row.fit.reconstructed_site.get()
				: (row.fit.reversed
						? GPlatesMaths::get_antipodal_point(row.fit.reconstructed_pole)
						: row.fit.reconstructed_pole);
	}
	d_main_window.reconstruction_view_widget().active_view().set_camera_viewpoint(
			GPlatesMaths::make_lat_lon_point(centre));

	// Select the pole feature (Feature panel, focus highlight) if it is drawn at this time.
	if (row.pole.feature.is_valid())
	{
		GPlatesViewOperations::RenderedGeometryUtils::reconstruction_geom_seq_type reconstruction_geometries;
		if (GPlatesViewOperations::RenderedGeometryUtils::get_unique_reconstruction_geometries_observing_feature(
				reconstruction_geometries,
				d_view_state.get_rendered_geometry_collection(),
				row.pole.feature))
		{
			d_view_state.get_feature_focus().set_focus(row.pole.feature, reconstruction_geometries.front());
		}
	}

	update_highlight();
}


void
GPlatesQtWidgets::PoleFitDock::clear_highlight()
{
	d_highlight_feature_id = boost::none;

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_highlight_layer->clear_rendered_geometries();
	d_highlight_layer->set_active(false);
}


void
GPlatesQtWidgets::PoleFitDock::update_highlight()
{
	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_highlight_layer->clear_rendered_geometries();

	const GPlatesGui::PoleFitModel::Row *highlighted_row = NULL;
	if (d_highlight_feature_id)
	{
		for (const GPlatesGui::PoleFitModel::Row &row : d_model->get_rows())
		{
			if (row.pole.feature_id == d_highlight_feature_id.get())
			{
				highlighted_row = &row;
				break;
			}
		}
	}

	if (!highlighted_row ||
		!highlighted_row->fit.fitted)
	{
		d_highlight_layer->set_active(false);
		return;
	}

	const GPlatesGui::PoleFitModel::Row &row = *highlighted_row;
	const GPlatesGui::Colour colour = to_colour(get_fit_colour(row.fit.fit_class));

	// Cyan: no other overlay uses it, so the selected pole stands out among the APWP's poles.
	const GPlatesGui::Colour highlight_colour(0.0f, 0.85f, 1.0f);

	// The reconstructed pole as the VGP layer draws it, and the geographic pole it is compared with.
	const GPlatesMaths::PointOnSphere pole = row.fit.reversed
			? GPlatesMaths::get_antipodal_point(row.fit.reconstructed_pole)
			: row.fit.reconstructed_pole;
	const GPlatesMaths::PointOnSphere geographic_pole = row.fit.reversed
			? GPlatesMaths::PointOnSphere::south_pole
			: GPlatesMaths::PointOnSphere::north_pole;

	if (row.pole.a95)
	{
		add_small_circle(*d_highlight_layer, pole, row.pole.a95.get(), highlight_colour, 3.0f);
	}
	d_highlight_layer->add_rendered_geometry(
			GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(pole, colour, 9.0f));

	if (row.fit.misfit > 0.01 && row.fit.misfit < 179.0)
	{
		const std::vector<GPlatesMaths::PointOnSphere> arc = { pole, geographic_pole };
		d_highlight_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_polyline_on_sphere(
						GPlatesMaths::PolylineOnSphere::create(arc), highlight_colour, 2.0f));
	}
	d_highlight_layer->add_rendered_geometry(
			GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
					geographic_pole, GPlatesGui::Colour::get_white(), 7.0f));

	add_label(
			*d_highlight_layer,
			pole,
			row.fit.ratio
					? tr("%1° = %2×A95").arg(row.fit.misfit, 0, 'f', 1).arg(row.fit.ratio.get(), 0, 'f', 1)
					: tr("%1°").arg(row.fit.misfit, 0, 'f', 1),
			GPlatesGui::Colour::get_white());

	if (row.fit.reconstructed_site)
	{
		d_highlight_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_square_symbol(
						row.fit.reconstructed_site.get(), highlight_colour, 2, false, 2.0f));
	}

	d_highlight_layer->set_active(true);
}


void
GPlatesQtWidgets::PoleFitDock::update_apwp_overlay()
{
	if (!d_apwp_checkbox)
	{
		return;
	}

	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;
	d_apwp_layer->clear_rendered_geometries();
	d_apwp_poles_layer->clear_rendered_geometries();

	const boost::optional<GPlatesModel::integer_plate_id_type> plate_id = get_apwp_plate();
	const bool paleo_positions = d_paleo_positions_checkbox->isChecked();

	if (!plate_id)
	{
		d_apwp_label->setText(tr("Choose a plate above, or select a pole, to draw its model APWP."));
	}

	if (!d_apwp_checkbox->isChecked() ||
		!toggleViewAction()->isChecked() ||
		!plate_id)
	{
		if (plate_id)
		{
			d_apwp_label->setText(tr("Plate %1.").arg(plate_id.get()));
		}
		d_apwp_layer->set_active(false);
		d_apwp_poles_layer->set_active(false);
		return;
	}

	const GPlatesModel::integer_plate_id_type anchor_plate_id = d_application_state.get_current_anchored_plate_id();
	const double step = d_step_spinbox->value();
	const double max_age = get_max_age(plate_id);
	const std::vector<const GPlatesGui::PoleFitModel::Row *> plate_rows =
			get_plate_rows(d_model->get_rows(), plate_id.get());

	const GPlatesGui::Colour apwp_colour = to_colour(get_apwp_colour());
	const GPlatesGui::Colour label_colour = GPlatesGui::Colour::get_white();

	if (!paleo_positions)
	{
		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				d_model->get_reconstruction_layer_proxy(plate_id);
		const std::vector<PoleFit::ApwpPoint> path = PoleFit::compute_model_apwp(
				*reconstruction_layer_proxy, plate_id.get(), anchor_plate_id, max_age, step);

		// The path, broken where the plate has no rotation.
		std::vector<GPlatesMaths::PointOnSphere> segment;
		for (std::size_t n = 0; n <= path.size(); ++n)
		{
			const bool gap = (n == path.size()) || (n > 0 && path[n].age - path[n - 1].age > 1.5 * step);
			if (gap)
			{
				if (segment.size() >= 2)
				{
					d_apwp_layer->add_rendered_geometry(
							GPlatesViewOperations::RenderedGeometryFactory::create_rendered_polyline_on_sphere(
									GPlatesMaths::PolylineOnSphere::create(segment), apwp_colour, 3.0f));
				}
				segment.clear();
			}
			if (n < path.size())
			{
				segment.push_back(path[n].pole);
			}
		}

		// Dots, and age labels every 50 Myr (or every point if the step is coarser) and at the end.
		const double label_interval = (std::max)(50.0, step);
		for (std::size_t n = 0; n < path.size(); ++n)
		{
			d_apwp_layer->add_rendered_geometry(
					GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
							path[n].pole, apwp_colour, 9.0f));

			const double remainder = std::fmod(path[n].age + 1e-6, label_interval);
			if (remainder < 1e-3 || n + 1 == path.size())
			{
				add_label(*d_apwp_layer, path[n].pole, format_number(path[n].age, 1), label_colour);
			}
		}

		// The plate's poles (present-day coordinates; reversed ones as their antipode) with A95 circles.
		for (const GPlatesGui::PoleFitModel::Row *row : plate_rows)
		{
			const GPlatesGui::Colour colour = to_colour(get_fit_colour(row->fit.fitted ? row->fit.fit_class : PoleFit::NOT_FITTED));
			const GPlatesMaths::PointOnSphere pole = PoleFit::get_effective_pole(row->pole, row->fit);
			if (row->pole.a95)
			{
				add_small_circle(*d_apwp_poles_layer, pole, row->pole.a95.get(), colour, 1.0f);
			}
			d_apwp_poles_layer->add_rendered_geometry(
					GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(pole, colour, 5.0f));
		}

		if (path.empty())
		{
			d_apwp_label->setText(tr("Plate %1 has no rotation from 0 to %2 Ma (anchor %3).")
					.arg(plate_id.get()).arg(max_age).arg(anchor_plate_id));
		}
		else
		{
			d_apwp_label->setText(
					tr("Plate %1: model APWP %2–%3 Ma (purple, labels in Ma) and %4 poles with A95, "
						"present-day coordinates, anchor %5.")
							.arg(plate_id.get())
							.arg(format_number(path.front().age, 1))
							.arg(format_number(path.back().age, 1))
							.arg(plate_rows.size())
							.arg(anchor_plate_id));
		}
	}
	else
	{
		// Reconstructed poles around the spin axis (where a perfect fit puts them).
		d_apwp_layer->add_rendered_geometry(
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
						GPlatesMaths::PointOnSphere::north_pole, label_colour, 8.0f));

		unsigned int num_drawn = 0;
		for (const GPlatesGui::PoleFitModel::Row *row : plate_rows)
		{
			if (!row->fit.fitted)
			{
				continue;
			}
			const GPlatesGui::Colour colour = to_colour(get_fit_colour(row->fit.fit_class));
			if (row->pole.a95)
			{
				add_small_circle(*d_apwp_poles_layer, row->fit.reconstructed_pole, row->pole.a95.get(), colour, 1.0f);
			}
			d_apwp_poles_layer->add_rendered_geometry(
					GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
							row->fit.reconstructed_pole, colour, 5.0f));
			add_label(*d_apwp_layer, row->fit.reconstructed_pole, format_number(row->pole.age.get(), 1), colour);
			++num_drawn;
		}

		d_apwp_label->setText(
				tr("Plate %1: %2 poles rotated to their ages (anchor %3, labels in Ma); a perfect fit puts "
					"each on the north pole (white).")
						.arg(plate_id.get())
						.arg(num_drawn)
						.arg(anchor_plate_id));
	}

	d_apwp_layer->set_active(true);
	d_apwp_poles_layer->set_active(true);
}


void
GPlatesQtWidgets::PoleFitDock::handle_probe_toggled(
		bool checked)
{
	d_probe_button->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
	d_probe_widget->setVisible(checked);
	if (checked)
	{
		update_probe();
	}
}


void
GPlatesQtWidgets::PoleFitDock::use_focused_feature_as_probe_site()
{
	GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
	if (!feature_focus.is_valid())
	{
		d_probe_label->setText(tr("Select a feature on the globe first (Choose Feature tool)."));
		return;
	}

	const GPlatesModel::FeatureHandle::weak_ref feature = feature_focus.focused_feature();

	boost::optional<GPlatesMaths::PointOnSphere> site;
	boost::optional<GPlatesModel::integer_plate_id_type> plate_id;

	const boost::optional<PoleFit::Pole> pole = PoleFit::read_pole(feature);
	if (pole)
	{
		// A paleomagnetic pole: its sampling site (its own geometry is the pole, not a place).
		if (!pole->site)
		{
			d_probe_label->setText(tr("This pole has no site location (gpml:averageSampleSitePosition)."));
			return;
		}
		site = pole->site.get();
		plate_id = pole->plate_id;
	}
	else
	{
		// Any other feature: the centre of its geometry as drawn now, rotated back to present day.
		const GPlatesAppLogic::ReconstructionGeometry::maybe_null_ptr_to_const_type reconstruction_geometry =
				feature_focus.associated_reconstruction_geometry();
		if (!reconstruction_geometry)
		{
			d_probe_label->setText(tr("The focused feature has no geometry at this time."));
			return;
		}

		boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;
		boost::optional<const GPlatesAppLogic::ReconstructedFeatureGeometry *> rfg =
				GPlatesAppLogic::ReconstructionGeometryUtils::get_reconstruction_geometry_derived_type<
						const GPlatesAppLogic::ReconstructedFeatureGeometry *>(reconstruction_geometry.get());
		if (rfg)
		{
			geometry = rfg.get()->reconstructed_geometry();
		}
		else
		{
			geometry = GPlatesAppLogic::ReconstructionGeometryUtils::get_resolved_topological_boundary_or_line_geometry(
					reconstruction_geometry.get(), false);
		}
		plate_id = GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(reconstruction_geometry.get());

		if (!geometry || !plate_id)
		{
			d_probe_label->setText(tr("The focused feature has no plate ID or no geometry at this time."));
			return;
		}

		std::vector<GPlatesMaths::PointOnSphere> points;
		GPlatesAppLogic::GeometryUtils::get_geometry_points(*geometry.get(), points);
		if (points.empty())
		{
			return;
		}
		const GPlatesMaths::PointOnSphere reconstructed_centre(
				GPlatesMaths::Centroid::calculate_points_centroid(points.begin(), points.end()));

		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				d_model->get_reconstruction_layer_proxy(plate_id);
		const boost::optional<GPlatesMaths::FiniteRotation> rotation = PoleFit::get_plate_rotation(
				*reconstruction_layer_proxy,
				d_application_state.get_current_reconstruction_time(),
				plate_id.get(),
				d_application_state.get_current_anchored_plate_id());
		if (!rotation)
		{
			d_probe_label->setText(tr("Plate %1 has no rotation at the current time.").arg(plate_id.get()));
			return;
		}
		site = GPlatesMaths::get_reverse(rotation.get()) * reconstructed_centre;
	}

	const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(site.get());

	d_probe_lat->blockSignals(true);
	d_probe_lon->blockSignals(true);
	d_probe_lat->setValue(lat_lon.latitude());
	d_probe_lon->setValue(lat_lon.longitude());
	d_probe_plate->setText(QString::number(plate_id.get()));
	d_probe_lat->blockSignals(false);
	d_probe_lon->blockSignals(false);

	update_probe();
}


void
GPlatesQtWidgets::PoleFitDock::update_probe()
{
	if (!d_probe_widget || !d_probe_button->isChecked())
	{
		return;
	}

	bool plate_ok = false;
	const GPlatesModel::integer_plate_id_type plate_id = d_probe_plate->text().toUInt(&plate_ok);
	if (!plate_ok)
	{
		d_probe_chart->set_data(std::vector<PoleFit::PaleolatitudePoint>(),
				std::vector<PaleolatitudeChart::Observation>(), 100);
		d_probe_label->setText(tr("Enter a present-day site and its plate, or use the focused feature."));
		return;
	}

	const GPlatesMaths::PointOnSphere site = GPlatesMaths::make_point_on_sphere(
			GPlatesMaths::LatLonPoint(d_probe_lat->value(), d_probe_lon->value()));
	const GPlatesModel::integer_plate_id_type anchor_plate_id = d_application_state.get_current_anchored_plate_id();
	const double max_age = get_max_age(plate_id);
	const double step = d_step_spinbox->value();

	GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
			d_model->get_reconstruction_layer_proxy(plate_id);
	const std::vector<PoleFit::PaleolatitudePoint> model = PoleFit::compute_model_paleolatitudes(
			*reconstruction_layer_proxy, plate_id, anchor_plate_id, site, max_age, step);

	std::vector<PaleolatitudeChart::Observation> observations;
	for (const GPlatesGui::PoleFitModel::Row *row : get_plate_rows(d_model->get_rows(), plate_id))
	{
		if (!row->pole.age)
		{
			continue;
		}

		PaleolatitudeChart::Observation observation;
		observation.age = row->pole.age.get();
		observation.latitude = PoleFit::get_observed_paleolatitude(site, PoleFit::get_effective_pole(row->pole, row->fit));
		observation.error = row->pole.a95 ? row->pole.a95.get() : 0;
		observation.age_older = row->pole.age_older;
		observation.age_younger = row->pole.age_younger;
		observation.colour = get_fit_colour(row->fit.fitted ? row->fit.fit_class : PoleFit::NOT_FITTED);
		observation.tooltip = tr("%1\n%2 Ma: paleolatitude %3° ± %4°")
				.arg(PoleFit::get_short_name(row->pole.name))
				.arg(format_number(observation.age, 1))
				.arg(observation.latitude, 0, 'f', 1)
				.arg(observation.error, 0, 'f', 1);
		observations.push_back(observation);
	}

	d_probe_chart->set_data(model, observations, max_age);
	d_probe_chart->set_current_time(d_application_state.get_current_reconstruction_time());

	d_probe_label->setText(
			tr("Plate %1 at %2 (present day), anchor %3: model paleolatitude (line) and the "
				"paleolatitudes its %4 poles predict there (dots, ± A95).")
					.arg(plate_id)
					.arg(format_lat_lon(site))
					.arg(anchor_plate_id)
					.arg(observations.size()));
}


void
GPlatesQtWidgets::PoleFitDock::execute_agent_command(
		const QJsonObject &command,
		QJsonObject &result)
{
	// Check the arguments before changing anything.
	for (const char *key : { "show", "either_pole", "apwp", "paleo_positions" })
	{
		if (command.contains(key) && !command.value(key).isBool())
		{
			result["ok"] = false;
			result["error"] = QString("\"%1\" must be true or false.").arg(key);
			return;
		}
	}
	for (const char *key : { "max_age", "step" })
	{
		if (command.contains(key) && !command.value(key).isDouble())
		{
			result["ok"] = false;
			result["error"] = QString("\"%1\" must be a number.").arg(key);
			return;
		}
	}
	const QJsonValue plate_value = command.value("plate_id");
	if (command.contains("plate_id") &&
		!plate_value.isNull() &&
		!(plate_value.isDouble() && plate_value.toDouble() >= 0) &&
		plate_value.toString() != "all")
	{
		result["ok"] = false;
		result["error"] = "\"plate_id\" must be a plate ID, or null / \"all\" for all plates.";
		return;
	}
	for (const char *key : { "screenshot", "window_screenshot" })
	{
		if (command.contains(key) &&
			!(command.value(key).isString() && QFileInfo(command.value(key).toString()).isAbsolute()))
		{
			result["ok"] = false;
			result["error"] = QString("\"%1\" must be an absolute path of a .png file.").arg(key);
			return;
		}
	}
	if (command.contains("select") && !command.value("select").isString())
	{
		result["ok"] = false;
		result["error"] = "\"select\" must be a pole's feature ID.";
		return;
	}
	const QJsonValue probe_value = command.value("probe");
	if (command.contains("probe") &&
		!probe_value.isBool() &&
		!(probe_value.isObject() &&
			probe_value.toObject().value("lat").isDouble() &&
			probe_value.toObject().value("lon").isDouble() &&
			probe_value.toObject().value("plate_id").isDouble()))
	{
		result["ok"] = false;
		result["error"] = "\"probe\" must be false or {\"lat\", \"lon\", \"plate_id\"}.";
		return;
	}

	if (command.contains("show"))
	{
		if (command.value("show").toBool())
		{
			if (!toggleViewAction()->isChecked())
			{
				toggleViewAction()->trigger();
			}
			raise();
		}
		else if (toggleViewAction()->isChecked())
		{
			toggleViewAction()->trigger();
		}
	}

	if (command.contains("either_pole"))
	{
		d_either_pole_checkbox->setChecked(command.value("either_pole").toBool());
	}

	// Up to date with the current anchor and layers (also when the panel is closed).
	d_model->update();
	if (d_table_generation != d_model->get_generation())
	{
		handle_rows_changed();
	}

	if (command.contains("plate_id"))
	{
		int index = 0;
		if (plate_value.isDouble())
		{
			index = d_plate_filter->findData(QVariant(static_cast<uint>(plate_value.toDouble())));
			if (index < 0)
			{
				result["ok"] = false;
				result["error"] = QString("No listed pole is on plate %1.").arg(plate_value.toDouble());
				return;
			}
		}
		d_plate_filter->setCurrentIndex(index);
	}

	if (command.contains("max_age"))
	{
		d_max_age_spinbox->setValue(static_cast<int>(command.value("max_age").toDouble()));
	}
	if (command.contains("step"))
	{
		d_step_spinbox->setValue(static_cast<int>(command.value("step").toDouble()));
	}
	if (command.contains("paleo_positions"))
	{
		d_paleo_positions_checkbox->setChecked(command.value("paleo_positions").toBool());
	}
	if (command.contains("apwp"))
	{
		d_apwp_checkbox->setChecked(command.value("apwp").toBool());
	}

	if (command.contains("select"))
	{
		const QString feature_id = command.value("select").toString();
		bool found = false;
		for (int table_row = 0; table_row < d_table_model->rowCount(); ++table_row)
		{
			if (d_table_model->item(table_row, COLUMN_NAME)->data(Qt::UserRole + 3).toString() == feature_id)
			{
				d_table->setCurrentIndex(d_table_model->index(table_row, COLUMN_NAME));
				d_table->scrollTo(d_table_model->index(table_row, COLUMN_NAME));
				const boost::optional<std::size_t> row_index = get_row_index(table_row);
				if (row_index)
				{
					jump_to_row(row_index.get());
				}
				found = true;
				break;
			}
		}
		if (!found)
		{
			result["ok"] = false;
			result["error"] = QString("No listed pole has feature ID \"%1\" (check the plate filter).").arg(feature_id);
			return;
		}
	}

	if (command.contains("probe"))
	{
		if (probe_value.isObject())
		{
			const QJsonObject probe = probe_value.toObject();
			d_probe_lat->blockSignals(true);
			d_probe_lon->blockSignals(true);
			d_probe_lat->setValue(probe.value("lat").toDouble());
			d_probe_lon->setValue(probe.value("lon").toDouble());
			d_probe_plate->setText(QString::number(static_cast<qulonglong>(probe.value("plate_id").toDouble())));
			d_probe_lat->blockSignals(false);
			d_probe_lon->blockSignals(false);
			d_probe_button->setChecked(true);
			update_probe();
		}
		else
		{
			d_probe_button->setChecked(probe_value.toBool());
		}
	}

	// Images of the panel and of the whole window (rendered by Qt, so they work whatever the
	// window's place on screen).
	for (const char *key : { "screenshot", "window_screenshot" })
	{
		if (!command.contains(key))
		{
			continue;
		}
		QCoreApplication::processEvents();
		const QString path = command.value(key).toString();
		const QPixmap pixmap = (QString(key) == "screenshot")
				? grab()
				: d_main_window.grab();
		if (!pixmap.save(path, "PNG"))
		{
			result["ok"] = false;
			result["error"] = QString("Could not write \"%1\".").arg(path);
			return;
		}
		result[key] = path;
	}

	//
	// Result: the listed poles in the table's order, the summary, the APWP and probe if shown.
	//
	const boost::optional<GPlatesModel::integer_plate_id_type> filter_plate = get_filter_plate();
	const Summary summary = compute_summary(d_model->get_rows(), filter_plate);

	result["ok"] = true;
	result["shown"] = toggleViewAction()->isChecked();
	result["anchor_plate_id"] = static_cast<double>(d_model->get_anchor_plate_id());
	result["either_pole"] = d_model->get_either_pole();
	result["plate_id"] = filter_plate ? QJsonValue(static_cast<double>(filter_plate.get())) : QJsonValue();
	result["recompute_ms"] = d_model->get_last_recompute_milliseconds();
	result["recompute_count"] = static_cast<double>(d_model->get_generation());

	QJsonObject summary_json;
	summary_json["poles"] = static_cast<int>(summary.num_poles);
	summary_json["with_a95"] = static_cast<int>(summary.num_classed);
	summary_json["inside_a95"] = static_cast<int>(summary.num_inside);
	summary_json["within_2_a95"] = static_cast<int>(summary.num_within_2);
	summary_json["beyond_2_a95"] = static_cast<int>(summary.num_outside);
	summary_json["not_fitted"] = static_cast<int>(summary.num_not_fitted);
	summary_json["median_misfit_over_a95"] = to_json(summary.median_ratio);
	result["summary"] = summary_json;

	QJsonArray poles_json;
	for (int table_row = 0; table_row < d_table_model->rowCount(); ++table_row)
	{
		const boost::optional<std::size_t> row_index = get_row_index(table_row);
		if (!row_index)
		{
			continue;
		}
		const GPlatesGui::PoleFitModel::Row &row = d_model->get_rows()[row_index.get()];
		const GPlatesMaths::LatLonPoint pole = GPlatesMaths::make_lat_lon_point(row.pole.pole);

		QJsonObject pole_json;
		pole_json["feature_id"] = row.pole.feature_id;
		pole_json["name"] = row.pole.name;
		pole_json["layer"] = row.layer_name;
		pole_json["plate_id"] = static_cast<double>(row.pole.plate_id);
		pole_json["age"] = to_json(row.pole.age);
		pole_json["age_older"] = to_json(row.pole.age_older);
		pole_json["age_younger"] = to_json(row.pole.age_younger);
		pole_json["a95"] = to_json(row.pole.a95);
		pole_json["pole_lat"] = pole.latitude();
		pole_json["pole_lon"] = pole.longitude();
		pole_json["fitted"] = row.fit.fitted;
		pole_json["misfit"] = row.fit.fitted ? QJsonValue(row.fit.misfit) : QJsonValue();
		pole_json["misfit_over_a95"] = to_json(row.fit.ratio);
		pole_json["compared_with"] = row.fit.fitted
				? QJsonValue(row.fit.reversed ? "south" : "north")
				: QJsonValue();
		poles_json.push_back(pole_json);
	}
	result["poles"] = poles_json;

	const boost::optional<GPlatesModel::integer_plate_id_type> apwp_plate = get_apwp_plate();
	if (d_apwp_checkbox->isChecked() && apwp_plate)
	{
		QJsonObject apwp_json;
		apwp_json["plate_id"] = static_cast<double>(apwp_plate.get());
		apwp_json["paleo_positions"] = d_paleo_positions_checkbox->isChecked();
		QJsonArray path_json;
		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				d_model->get_reconstruction_layer_proxy(apwp_plate);
		for (const PoleFit::ApwpPoint &point : PoleFit::compute_model_apwp(
				*reconstruction_layer_proxy,
				apwp_plate.get(),
				d_application_state.get_current_anchored_plate_id(),
				get_max_age(apwp_plate),
				d_step_spinbox->value()))
		{
			const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point.pole);
			QJsonObject point_json;
			point_json["age"] = point.age;
			point_json["lat"] = lat_lon.latitude();
			point_json["lon"] = lat_lon.longitude();
			path_json.push_back(point_json);
		}
		apwp_json["path"] = path_json;
		result["apwp"] = apwp_json;
	}

	bool probe_plate_ok = false;
	const GPlatesModel::integer_plate_id_type probe_plate = d_probe_plate->text().toUInt(&probe_plate_ok);
	if (d_probe_button->isChecked() && probe_plate_ok)
	{
		const GPlatesMaths::PointOnSphere site = GPlatesMaths::make_point_on_sphere(
				GPlatesMaths::LatLonPoint(d_probe_lat->value(), d_probe_lon->value()));
		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				d_model->get_reconstruction_layer_proxy(probe_plate);

		QJsonObject probe_json;
		probe_json["plate_id"] = static_cast<double>(probe_plate);
		probe_json["lat"] = d_probe_lat->value();
		probe_json["lon"] = d_probe_lon->value();
		QJsonArray model_json;
		for (const PoleFit::PaleolatitudePoint &point : PoleFit::compute_model_paleolatitudes(
				*reconstruction_layer_proxy,
				probe_plate,
				d_application_state.get_current_anchored_plate_id(),
				site,
				get_max_age(probe_plate),
				d_step_spinbox->value()))
		{
			QJsonObject point_json;
			point_json["age"] = point.age;
			point_json["paleolatitude"] = point.latitude;
			model_json.push_back(point_json);
		}
		probe_json["model"] = model_json;
		QJsonArray observed_json;
		for (const GPlatesGui::PoleFitModel::Row *row : get_plate_rows(d_model->get_rows(), probe_plate))
		{
			if (!row->pole.age)
			{
				continue;
			}
			QJsonObject point_json;
			point_json["feature_id"] = row->pole.feature_id;
			point_json["age"] = row->pole.age.get();
			point_json["paleolatitude"] = PoleFit::get_observed_paleolatitude(
					site, PoleFit::get_effective_pole(row->pole, row->fit));
			point_json["a95"] = to_json(row->pole.a95);
			observed_json.push_back(point_json);
		}
		probe_json["poles"] = observed_json;
		result["probe"] = probe_json;
	}
}
