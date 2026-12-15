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
#include <QDebug>
#include <QFont>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QScrollArea>
#include <QSizePolicy>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <boost/foreach.hpp>

#include "AbsoluteFrameStatsDock.h"

#include "FrameStatsSweepWidget.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructLayerProxy.h"
#include "app-logic/ReconstructedFeatureGeometry.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructionGeometryUtils.h"
#include "app-logic/ResolvedTopologicalBoundary.h"
#include "app-logic/ResolvedTopologicalLine.h"
#include "app-logic/ResolvedTopologicalNetwork.h"
#include "app-logic/RotationUtils.h"
#include "app-logic/TopologyGeometryResolverLayerProxy.h"
#include "app-logic/TopologyNetworkResolverLayerProxy.h"
#include "app-logic/VelocityDeltaTime.h"

#include "gui/Colour.h"
#include "gui/FeatureFocus.h"
#include "gui/FrameStatsSweep.h"
#include "gui/PlateIdColourPalettes.h"

#include "maths/MathsUtils.h"
#include "maths/PointOnSphere.h"
#include "maths/PolylineOnSphere.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"


#include "view-operations/RenderedGeometryFactory.h"
#include "view-operations/RenderedGeometryLayer.h"
#include "view-operations/RenderedGeometryParameters.h"


namespace
{
	QString
	format_value_or_dash(
			double value,
			int precision,
			const QString &unit_suffix)
	{
		if (std::isnan(value))
		{
			return QObject::tr("—");
		}
		return QString::number(value, 'f', precision) + unit_suffix;
	}
}


GPlatesQtWidgets::AbsoluteFrameStatsDock::AbsoluteFrameStatsDock(
		GPlatesGui::DockState &dock_state,
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow &main_window) :
	DockWidget(tr("Absolute Frame Stats"), dock_state, main_window, QString("AbsoluteFrameStats")),
	d_application_state(application_state),
	d_view_state(view_state),
	d_header_label(NULL),
	d_nr_value_label(NULL),
	d_pv_value_label(NULL),
	d_tm_abs_value_label(NULL),
	d_tm_mean_value_label(NULL),
	d_tm_std_value_label(NULL),
	d_spreading_value_label(NULL),
	d_subduction_length_value_label(NULL),
	d_ridge_length_value_label(NULL),
	d_frame_stats_sweep(new GPlatesGui::FrameStatsSweep(application_state, this)),
	d_sweep_widget(NULL),
	d_refresh_pending(false),
	d_plate_table(NULL),
	d_optgrad_table(NULL),
	d_arrows_checkbox(NULL),
	d_poles_checkbox(NULL),
	d_layer_combo(NULL),
	d_computing(false)
{
	// Use the embedded default RenderedGeometryLayer of RECONSTRUCTION_LAYER for
	// our arrows. The painter for RECONSTRUCTION_LAYER filters child layers
	// through VisualLayers (so any ad-hoc child we create gets skipped), but
	// the embedded default is always visited and is unused by anything else.
	d_arrows_layer =
			d_view_state.get_rendered_geometry_collection()
					.get_main_rendered_layer(
							GPlatesViewOperations::RenderedGeometryCollection::RECONSTRUCTION_LAYER);
	d_arrows_layer->set_active(false);

	set_up_ui();

	QObject::connect(
			&d_application_state,
			SIGNAL(reconstructed(GPlatesAppLogic::ApplicationState &)),
			this,
			SLOT(handle_reconstructed(GPlatesAppLogic::ApplicationState &)));

	// Mirror the VisualLayers list into the dropdown. Any add/remove/reorder/modify
	// triggers a rebuild — covers display-name renames, layer enable/disable, etc.
	GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();
	QObject::connect(&visual_layers, SIGNAL(layer_added(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_removed(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_modified(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_order_changed(size_t, size_t)),
			this, SLOT(rebuild_layer_combo()));

	// Click on a row in the per-plate table -> focus a feature with that plate id
	// in the chosen layer.
	QObject::connect(d_plate_table, SIGNAL(cellClicked(int, int)),
			this, SLOT(handle_table_cell_clicked(int, int)));

	QObject::connect(d_arrows_checkbox, SIGNAL(toggled(bool)),
			this, SLOT(handle_arrows_toggled(bool)));

	QObject::connect(d_poles_checkbox, SIGNAL(toggled(bool)),
			this, SLOT(handle_poles_toggled(bool)));

	// Stats are only computed while the panel is visible (or its globe overlays are on).
	QObject::connect(this, SIGNAL(visibilityChanged(bool)),
			this, SLOT(handle_visibility_changed(bool)));

	rebuild_layer_combo();

	// Run once now so the panel isn't blank before the first slider tick.
	refresh_now();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::set_up_ui()
{
	QWidget *container = new QWidget(this);
	QVBoxLayout *outer = new QVBoxLayout(container);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(8);

	// Layer dropdown (top of the dock). Used to scope plate-row clicks to a
	// specific layer when looking up matching features.
	{
		QHBoxLayout *layer_row = new QHBoxLayout();
		layer_row->setContentsMargins(0, 0, 0, 0);
		layer_row->setSpacing(6);

		QLabel *layer_caption = new QLabel(tr("Layer:"), container);
		layer_caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
		layer_row->addWidget(layer_caption);

		d_layer_combo = new QComboBox(container);
		d_layer_combo->setMinimumContentsLength(8);
		d_layer_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		d_layer_combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		layer_row->addWidget(d_layer_combo, /*stretch*/ 1);

		outer->addLayout(layer_row);
	}

	// Optimisation-arrows toggle. Off by default — turning on makes the
	// optimisation-direction arrows appear over each oceanic plate.
	d_arrows_checkbox = new QCheckBox(tr("Show optimisation arrows on globe"), container);
	d_arrows_checkbox->setChecked(false);
	outer->addWidget(d_arrows_checkbox);

	// Euler-pole markers toggle. Off by default — turning on draws a coloured
	// dot at each resolved plate's active Euler pole on the globe.
	d_poles_checkbox = new QCheckBox(tr("Show Euler poles on globe"), container);
	d_poles_checkbox->setChecked(false);
	outer->addWidget(d_poles_checkbox);

	// Heatmap legend — rich-text label with coloured filled squares so the
	// swatches render reliably regardless of Qt build / stylesheet support.
	{
		QLabel *legend = new QLabel(container);
		legend->setTextFormat(Qt::RichText);
		legend->setText(
				tr("Arrow colour: ")
				+ tr("<span style='color:#00b000;font-size:18px;'>■</span> &lt; 0.5  ")
				+ tr("<span style='color:#c8a000;font-size:18px;'>■</span> 0.5–3  ")
				+ tr("<span style='color:#cc0000;font-size:18px;'>■</span> &gt; 3 cm/yr"));
		legend->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		legend->setMinimumWidth(0);
		legend->setStyleSheet("color: #888; padding-left: 20px;");
		outer->addWidget(legend);
	}

	d_header_label = new QLabel(tr("at t = — Ma   anchor = —"), container);
	{
		QFont f = d_header_label->font();
		f.setPointSize(f.pointSize() - 1);
		d_header_label->setFont(f);
		d_header_label->setStyleSheet("color: #888;");
		d_header_label->setWordWrap(true);
		d_header_label->setMinimumWidth(0);
		d_header_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	}
	outer->addWidget(d_header_label);

	QFrame *sep = new QFrame(container);
	sep->setFrameShape(QFrame::HLine);
	sep->setFrameShadow(QFrame::Sunken);
	outer->addWidget(sep);

	// Metrics: caption on the left (wraps when narrow), value on the right.
	// (A QFormLayout with ignored-size captions showed no captions at all in a narrow panel.)
	QGridLayout *form = new QGridLayout();
	form->setContentsMargins(0, 0, 0, 0);
	form->setHorizontalSpacing(8);
	form->setVerticalSpacing(4);
	form->setColumnStretch(0, 1);
	form->setColumnStretch(1, 0);

	QFont value_font;
	value_font.setBold(true);

	const auto add_form_row =
			[&](const QString &caption_text, const QString &tooltip) -> QLabel *
			{
				const int row = form->rowCount();
				QLabel *caption = new QLabel(caption_text, container);
				caption->setWordWrap(true);
				QSizePolicy caption_size_policy(QSizePolicy::Ignored, QSizePolicy::Preferred);
				caption_size_policy.setHeightForWidth(true);  // wrap onto a second line when narrow
				caption->setSizePolicy(caption_size_policy);
				caption->setMinimumWidth(0);
				caption->setToolTip(tooltip);
				QLabel *value_label = new QLabel(tr("—"), container);
				value_label->setFont(value_font);
				value_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
				value_label->setToolTip(tooltip);
				value_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
				form->addWidget(caption, row, 0);
				form->addWidget(value_label, row, 1);
				return value_label;
			};

	d_nr_value_label = add_form_row(
			tr("Net rotation"),
			tr("Net lithospheric rotation of the rigid plates (area-weighted, 2\u00b0 grid), "
				"session anchor, 1 Myr stage."));
	d_pv_value_label = add_form_row(
			tr("RMS velocity"),
			tr("Area-weighted RMS plate speed over the rigid plates (2\u00b0 grid)."));

	// Trench and ridge stats.
	const QString tm_tooltip = tr(
			"Trench-orthogonal absolute migration TM\u22a5 along gpml:SubductionZone boundaries with a "
			"Left/Right subduction polarity: the trench line's own velocity (its plate ID, session anchor, "
			"1 Myr stage) projected on the trench normal.\n"
			"Positive = trench RETREAT (moving away from the overriding plate); negative = trench advance.\n"
			"Samples every 0.5\u00b0, weighted by length; rigid plates only (as gplately's "
			"tessellate_subduction_zones).");
	d_tm_abs_value_label = add_form_row(tr("Trench migration |TM\u22a5|"), tm_tooltip);
	d_tm_mean_value_label = add_form_row(tr("Mean TM\u22a5"), tm_tooltip);
	d_tm_std_value_label = add_form_row(tr("TM\u22a5 std dev"), tm_tooltip);
	d_spreading_value_label = add_form_row(
			tr("Spreading rate, median"),
			tr("Length-weighted median FULL spreading rate |v_right - v_left| along gpml:MidOceanRidge "
				"boundaries. Samples whose spreading direction is more than 70\u00b0 from the ridge normal "
				"(transform-like) are dropped, as in gplately's tessellate_mid_ocean_ridges."));
	d_subduction_length_value_label = add_form_row(
			tr("Subduction length"),
			tr("Total length of the gpml:SubductionZone boundaries used for TM\u22a5."));
	d_ridge_length_value_label = add_form_row(
			tr("Ridge length"),
			tr("Total length of the gpml:MidOceanRidge boundaries used for the spreading rate "
				"(transform-like parts excluded)."));

	outer->addLayout(form);

	// Time sweep: all the stats over a time range, charted.
	{
		QFrame *sweep_separator = new QFrame(container);
		sweep_separator->setFrameShape(QFrame::HLine);
		sweep_separator->setFrameShadow(QFrame::Sunken);
		outer->addWidget(sweep_separator);

		d_sweep_widget = new FrameStatsSweepWidget(
				*d_frame_stats_sweep,
				d_view_state.get_animation_controller(),
				container);
		outer->addWidget(d_sweep_widget);
	}

	// Per-plate breakdown table.
	d_plate_table = new QTableWidget(container);
	d_plate_table->setColumnCount(5);
	QStringList headers;
	headers << tr("Plate") << tr("Area %") << tr("|ω| (°/Myr)")
			<< tr("v_RMS (cm/yr)") << tr("Share %");
	d_plate_table->setHorizontalHeaderLabels(headers);
	d_plate_table->verticalHeader()->setVisible(false);
	d_plate_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d_plate_table->setSelectionMode(QAbstractItemView::SingleSelection);
	d_plate_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d_plate_table->setAlternatingRowColors(true);
	d_plate_table->setSortingEnabled(false);  // we sort in compute().
	d_plate_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	d_plate_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	d_plate_table->setMinimumHeight(160);

	// Column resize policy: plate id column fixed; numeric columns share the
	// remaining width via Stretch so the table always fills the dock and
	// columns never get truncated regardless of the user's dock width.
	QHeaderView *hh = d_plate_table->horizontalHeader();
	hh->setStretchLastSection(false);
	hh->setMinimumSectionSize(40);
	hh->setSectionResizeMode(0, QHeaderView::Interactive);
	hh->setSectionResizeMode(1, QHeaderView::Stretch);
	hh->setSectionResizeMode(2, QHeaderView::Stretch);
	hh->setSectionResizeMode(3, QHeaderView::Stretch);
	hh->setSectionResizeMode(4, QHeaderView::Stretch);
	hh->resizeSection(0, 60);   // Plate id — fixed-ish

	// Don't let the inner widget's sizeHint pin the dock to a wide minimum.
	container->setMinimumWidth(0);
	d_plate_table->setMinimumWidth(0);
	this->setMinimumWidth(0);
	// QDockWidget normally takes the inner layout's minimum size. Force a
	// small absolute minimum so the user can shrink the dock arbitrarily narrow.
	container->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

	outer->addWidget(d_plate_table, /*stretch*/ 1);

	// Optimisation gradient section.
	{
		QFrame *sep2 = new QFrame(container);
		sep2->setFrameShape(QFrame::HLine);
		sep2->setFrameShadow(QFrame::Sunken);
		outer->addWidget(sep2);

		QLabel *opt_caption = new QLabel(
				tr("Optimisation gradient (oceanic plates, subduction rule)"),
				container);
		QFont caption_font = opt_caption->font();
		caption_font.setBold(true);
		opt_caption->setFont(caption_font);
		opt_caption->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		opt_caption->setMinimumWidth(0);
		outer->addWidget(opt_caption);

		d_optgrad_table = new QTableWidget(container);
		d_optgrad_table->setColumnCount(4);
		QStringList opt_headers;
		opt_headers << tr("Plate") << tr("RMS viol. (cm/yr)")
				<< tr("Direction") << tr("Active samples");
		d_optgrad_table->setHorizontalHeaderLabels(opt_headers);
		d_optgrad_table->verticalHeader()->setVisible(false);
		d_optgrad_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		d_optgrad_table->setSelectionMode(QAbstractItemView::SingleSelection);
		d_optgrad_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		d_optgrad_table->setAlternatingRowColors(true);
		d_optgrad_table->setSortingEnabled(false);
		d_optgrad_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
		d_optgrad_table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		d_optgrad_table->setMinimumHeight(120);
		d_optgrad_table->setMinimumWidth(0);

		QHeaderView *oh = d_optgrad_table->horizontalHeader();
		oh->setStretchLastSection(false);
		oh->setMinimumSectionSize(40);
		oh->setSectionResizeMode(0, QHeaderView::Interactive);
		oh->setSectionResizeMode(1, QHeaderView::Stretch);
		oh->setSectionResizeMode(2, QHeaderView::Stretch);
		oh->setSectionResizeMode(3, QHeaderView::Stretch);
		oh->resizeSection(0, 60);   // Plate id — fixed-ish

		outer->addWidget(d_optgrad_table, /*stretch*/ 1);
	}

	// Wrap everything in a scroll area so the dock can be shrunk arbitrarily
	// narrow without truncating: a horizontal (or vertical) scrollbar appears
	// when the inner content's preferred size exceeds the dock's actual size.
	QScrollArea *scroll = new QScrollArea(this);
	scroll->setWidget(container);
	scroll->setWidgetResizable(true);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	scroll->setFrameShape(QFrame::NoFrame);
	setWidget(scroll);

	// No minimum width: a minimum adds to the main window's minimum width, and in a narrow
	// (tiled) window that left no room to drag the separator at all. The scroll area shows a
	// horizontal scroll bar instead. The dock's width is remembered by DockSizeKeeper.
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_reconstructed(
		GPlatesAppLogic::ApplicationState &)
{
	refresh_now();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_visibility_changed(
		bool visible)
{
	if (visible && d_refresh_pending)
	{
		refresh_now();
	}
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::refresh_now()
{
	if (d_computing)
	{
		return;
	}

	// Don't spend time on every reconstruction while nobody looks: compute when the panel is shown
	// again - unless the globe overlays (which follow the stats) are on.
	const bool overlays_on = (d_arrows_checkbox && d_arrows_checkbox->isChecked()) ||
			(d_poles_checkbox && d_poles_checkbox->isChecked());
	if (!isVisible() && !overlays_on)
	{
		d_refresh_pending = true;
		return;
	}
	d_refresh_pending = false;

	// Cached per (time, anchor, model state): rotation/topology edits clear the cache
	// (FrameStatsSweep tracks the topology layers' subject tokens), so scrubbing back to a
	// time already seen - or swept - is instant.
	d_computing = true;
	d_cached_stats = d_frame_stats_sweep->get_current_stats();
	d_computing = false;

	update_display(d_cached_stats);
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::update_display(
		const GPlatesAppLogic::AbsoluteFrameStatsResult &stats)
{
	const double current_time = d_application_state.get_current_reconstruction_time();
	const GPlatesModel::integer_plate_id_type current_anchor =
			d_application_state.get_current_anchored_plate_id();

	d_header_label->setText(
			tr("at t = %1 Ma   anchor = %2   plates = %3")
					.arg(QString::number(current_time, 'f', 1))
					.arg(current_anchor)
					.arg(stats.n_resolved_plates));

	d_nr_value_label->setText(
			format_value_or_dash(stats.net_rotation_deg_per_myr, 3, tr(" °/Myr")));
	// Display in cm/yr (stat is stored in mm/yr; 1 cm/yr = 10 mm/yr).
	const double pv_cm_per_yr = std::isnan(stats.surface_velocity_rms_mm_per_yr)
			? stats.surface_velocity_rms_mm_per_yr
			: stats.surface_velocity_rms_mm_per_yr / 10.0;
	d_pv_value_label->setText(
			format_value_or_dash(pv_cm_per_yr, 2, tr(" cm/yr")));

	const GPlatesAppLogic::FrameBoundaryStatsResult &boundary = stats.boundary;
	d_tm_abs_value_label->setText(
			format_value_or_dash(boundary.trench_migration_mean_abs_cm_per_yr, 2, tr(" cm/yr")));
	if (std::isnan(boundary.trench_migration_mean_cm_per_yr))
	{
		d_tm_mean_value_label->setText(tr("—"));
	}
	else
	{
		const double tm_mean = boundary.trench_migration_mean_cm_per_yr;
		d_tm_mean_value_label->setText(
				(tm_mean > 0 ? QString("+") : QString()) +
				QString::number(tm_mean, 'f', 2) +
				(tm_mean >= 0 ? tr(" cm/yr retreat") : tr(" cm/yr advance")));
	}
	d_tm_std_value_label->setText(
			format_value_or_dash(boundary.trench_migration_std_cm_per_yr, 2, tr(" cm/yr")));
	d_spreading_value_label->setText(
			format_value_or_dash(boundary.spreading_rate_median_cm_per_yr, 2, tr(" cm/yr")));
	const QLocale locale;
	d_subduction_length_value_label->setText(
			stats.n_resolved_plates == 0
					? tr("—")
					: locale.toString(qRound(boundary.subduction_length_km)) + tr(" km"));
	d_ridge_length_value_label->setText(
			stats.n_resolved_plates == 0
					? tr("—")
					: locale.toString(qRound(boundary.ridge_length_km)) + tr(" km"));

	d_header_label->setToolTip(
			tr("Computed in %1 s (%2 trench and %3 ridge samples).")
					.arg(QString::number(stats.compute_seconds, 'f', 3))
					.arg(boundary.num_trench_samples)
					.arg(boundary.num_ridge_samples));

	d_sweep_widget->set_current_stats(stats);

	// Repopulate the per-plate table.
	d_plate_table->clearContents();
	d_plate_table->setRowCount(static_cast<int>(stats.per_plate.size()));

	for (int row = 0; row < static_cast<int>(stats.per_plate.size()); ++row)
	{
		const GPlatesAppLogic::PerPlateContribution &p = stats.per_plate[row];

		// Plate id
		QTableWidgetItem *id_item = new QTableWidgetItem(QString::number(p.plate_id));
		id_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_plate_table->setItem(row, 0, id_item);

		// Area %
		QTableWidgetItem *area_item =
				new QTableWidgetItem(QString::number(100.0 * p.area_fraction, 'f', 1));
		area_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_plate_table->setItem(row, 1, area_item);

		// |omega| deg/Myr
		QTableWidgetItem *omega_item =
				new QTableWidgetItem(QString::number(p.angular_velocity_deg_per_myr, 'f', 3));
		omega_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_plate_table->setItem(row, 2, omega_item);

		// v_RMS cm/yr (stat is stored in mm/yr internally).
		QTableWidgetItem *vrms_item =
				new QTableWidgetItem(QString::number(p.surface_velocity_rms_mm_per_yr / 10.0, 'f', 2));
		vrms_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_plate_table->setItem(row, 3, vrms_item);

		// Share %
		QTableWidgetItem *share_item =
				new QTableWidgetItem(QString::number(100.0 * p.rms_squared_share, 'f', 1));
		share_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_plate_table->setItem(row, 4, share_item);
	}

	// Optimisation gradient table — recomputed inline because it shares the
	// same cache lifecycle as the rest of the dock (recompute on every resolve).
	d_cached_gradients = GPlatesAppLogic::compute_optimisation_gradients(d_application_state);

	d_optgrad_table->clearContents();
	d_optgrad_table->setRowCount(static_cast<int>(d_cached_gradients.per_plate.size()));

	for (int row = 0; row < static_cast<int>(d_cached_gradients.per_plate.size()); ++row)
	{
		const GPlatesAppLogic::OptimisationGradientPerPlate &g = d_cached_gradients.per_plate[row];

		QTableWidgetItem *id_item = new QTableWidgetItem(QString::number(g.plate_id));
		id_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_optgrad_table->setItem(row, 0, id_item);

		QTableWidgetItem *rms_item = new QTableWidgetItem(
				QString::number(g.rms_violation_cm_per_yr, 'f', 2));
		rms_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_optgrad_table->setItem(row, 1, rms_item);

		// Direction: format azimuth as geographer-style "N 35° E" / "S 12° W".
		QString dir_text;
		if (std::isnan(g.gradient_azimuth_deg))
		{
			dir_text = tr("—");
		}
		else
		{
			const double az = g.gradient_azimuth_deg;  // [0, 360)
			if (az < 90.0)
			{
				dir_text = tr("N %1° E").arg(QString::number(az, 'f', 0));
			}
			else if (az < 180.0)
			{
				dir_text = tr("S %1° E").arg(QString::number(180.0 - az, 'f', 0));
			}
			else if (az < 270.0)
			{
				dir_text = tr("S %1° W").arg(QString::number(az - 180.0, 'f', 0));
			}
			else
			{
				dir_text = tr("N %1° W").arg(QString::number(360.0 - az, 'f', 0));
			}
		}
		QTableWidgetItem *dir_item = new QTableWidgetItem(dir_text);
		dir_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_optgrad_table->setItem(row, 2, dir_item);

		QTableWidgetItem *n_item = new QTableWidgetItem(QString::number(g.n_active_samples));
		n_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		d_optgrad_table->setItem(row, 3, n_item);
	}

	// Render all on-globe overlays (arrows + Euler poles) so they stay in sync
	// with the latest resolved topology.
	render_overlays();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::render_overlays()
{
	GPlatesViewOperations::RenderedGeometryCollection::UpdateGuard update_guard;

	d_arrows_layer->clear_rendered_geometries();

	const bool show_arrows = d_arrows_checkbox && d_arrows_checkbox->isChecked();
	const bool show_poles = d_poles_checkbox && d_poles_checkbox->isChecked();

	if (show_arrows)
	{
		add_optimisation_arrows();
	}
	if (show_poles)
	{
		add_euler_poles();
	}

	d_arrows_layer->set_active(show_arrows || show_poles);
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::add_optimisation_arrows()
{

	// Arrow length scaling: linear in rms_violation_cm_per_yr (clearer ranking
	// than sqrt — small RMS plates get small arrows, big RMS plates get big
	// arrows). Ratio is "arrow length / globe radius (when globe fills viewport)".
	const double arrow_length_k = 0.012;
	const double arrow_min_ratio = 0.015;        // floor for nearly-compliant plates
	const double arrow_max_ratio = 0.30;         // clip cap

	int arrows_added = 0;

	for (const GPlatesAppLogic::OptimisationGradientPerPlate &g : d_cached_gradients.per_plate)
	{
		if (g.n_active_samples == 0 || std::isnan(g.gradient_azimuth_deg))
		{
			continue;
		}
		if (g.rms_violation_cm_per_yr <= 0.0)
		{
			continue;
		}

		// Centroid xyz unit vector.
		const double lat_rad = GPlatesMaths::convert_deg_to_rad(g.centroid_lat_deg);
		const double lon_rad = GPlatesMaths::convert_deg_to_rad(g.centroid_lon_deg);
		const double cos_lat = std::cos(lat_rad);
		const double sin_lat = std::sin(lat_rad);
		const double cos_lon = std::cos(lon_rad);
		const double sin_lon = std::sin(lon_rad);

		const GPlatesMaths::Vector3D centroid_xyz(
				cos_lat * cos_lon,
				cos_lat * sin_lon,
				sin_lat);

		// Local east + north tangent unit vectors at centroid.
		const GPlatesMaths::Vector3D north_unit(
				-sin_lat * cos_lon,
				-sin_lat * sin_lon,
				cos_lat);
		const GPlatesMaths::Vector3D east_unit(
				-sin_lon,
				cos_lon,
				0.0);

		// Compass azimuth (clockwise from north): tangent = sin(az)*east + cos(az)*north.
		const double az_rad = GPlatesMaths::convert_deg_to_rad(g.gradient_azimuth_deg);
		const GPlatesMaths::Vector3D tangent_unit =
				std::sin(az_rad) * east_unit + std::cos(az_rad) * north_unit;

		// Arrow length as a fraction of globe radius (linear in RMS).
		double length_ratio = arrow_length_k * g.rms_violation_cm_per_yr;
		if (length_ratio < arrow_min_ratio) length_ratio = arrow_min_ratio;
		if (length_ratio > arrow_max_ratio) length_ratio = arrow_max_ratio;

		try
		{
			const GPlatesMaths::PointOnSphere start_point((centroid_xyz).get_normalisation());

			// Heatmap colour by RMS violation magnitude.
			const GPlatesGui::Colour arrow_colour =
					(g.rms_violation_cm_per_yr < 0.5) ? GPlatesGui::Colour::get_green() :
					(g.rms_violation_cm_per_yr < 3.0) ? GPlatesGui::Colour::get_yellow() :
														 GPlatesGui::Colour::get_red();

			// create_rendered_tangential_arrow draws a proper arrow tangent to the
			// sphere with a real arrowhead that auto-scales with viewport zoom.
			// Length = magnitude(arrow_direction) * ratio_to_globe_radius.
			const GPlatesViewOperations::RenderedGeometry rg =
					GPlatesViewOperations::RenderedGeometryFactory::create_rendered_tangential_arrow(
							start_point,
							tangent_unit,                            // unit tangent at centroid
							static_cast<float>(length_ratio),        // length / globe radius
							arrow_colour);
			d_arrows_layer->add_rendered_geometry(rg);
			++arrows_added;
			qDebug() << "  arrow plate=" << g.plate_id
					<< "rms=" << g.rms_violation_cm_per_yr
					<< "length_ratio=" << length_ratio
					<< "centroid_lat=" << g.centroid_lat_deg
					<< "lon=" << g.centroid_lon_deg;
		}
		catch (...)
		{
			// Skip if the start point or direction is degenerate.
		}
	}

	qDebug() << "AbsoluteFrameStatsDock: arrows added =" << arrows_added
			<< "; layer active =" << d_arrows_layer->is_active()
			<< "; checkbox =" << (d_arrows_checkbox && d_arrows_checkbox->isChecked());
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::add_euler_poles()
{
	static const GPlatesGui::DefaultPlateIdColourPalette::non_null_ptr_type palette =
			GPlatesGui::DefaultPlateIdColourPalette::create();

	const double reconstruction_time = d_application_state.get_current_reconstruction_time();
	const GPlatesModel::integer_plate_id_type anchor_plate_id =
			d_application_state.get_current_anchored_plate_id();
	const GPlatesAppLogic::Reconstruction &reconstruction =
			d_application_state.get_current_reconstruction();

	// Velocity finite-difference window matches the other diagnostics in this
	// dock (1 Myr T_PLUS_DELTA_T_TO_T) so the pole shown reflects the same
	// stage rotation used elsewhere.
	const double velocity_delta_time = 1.0;
	const GPlatesAppLogic::VelocityDeltaTime::Type velocity_delta_time_type =
			GPlatesAppLogic::VelocityDeltaTime::T_PLUS_DELTA_T_TO_T;

	std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> topo_proxies;
	reconstruction.get_active_layer_outputs<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>(topo_proxies);

	std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_type> resolved_boundaries;
	for (const auto &proxy : topo_proxies)
	{
		proxy->get_resolved_topological_boundaries(resolved_boundaries, reconstruction_time);
	}

	// A plate id can appear in multiple resolved boundaries (e.g. layer overlap);
	// render only the first one we see.
	std::set<GPlatesModel::integer_plate_id_type> seen_pids;
	int poles_added = 0;

	for (const auto &rtb : resolved_boundaries)
	{
		boost::optional<GPlatesModel::integer_plate_id_type> pid = rtb->plate_id();
		if (!pid)
		{
			continue;
		}
		if (!seen_pids.insert(pid.get()).second)
		{
			continue;
		}

		const GPlatesMaths::FiniteRotation stage_pole =
				GPlatesAppLogic::calculate_plate_stage_rotation(
						rtb->get_reconstruction_tree_creator(),
						pid.get(),
						anchor_plate_id,
						reconstruction_time,
						velocity_delta_time,
						velocity_delta_time_type);

		if (GPlatesMaths::represents_identity_rotation(stage_pole.unit_quat()))
		{
			continue;  // No motion - no Euler pole defined.
		}

		const GPlatesMaths::UnitQuaternion3D::RotationParams params =
				stage_pole.unit_quat().get_rotation_params(boost::none);
		const GPlatesMaths::PointOnSphere pole_point(params.axis);

		boost::optional<GPlatesGui::Colour> palette_colour = palette->get_colour(pid.get());
		const GPlatesGui::Colour use_colour =
				palette_colour ? palette_colour.get() : GPlatesGui::Colour::get_white();

		const GPlatesViewOperations::RenderedGeometry rg =
				GPlatesViewOperations::RenderedGeometryFactory::create_rendered_point_on_sphere(
						pole_point, use_colour, /*point_size_hint*/ 10.0f);
		d_arrows_layer->add_rendered_geometry(rg);
		++poles_added;
	}

	qDebug() << "AbsoluteFrameStatsDock: euler poles added =" << poles_added;
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_arrows_toggled(
		bool /*checked*/)
{
	render_overlays();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_poles_toggled(
		bool /*checked*/)
{
	render_overlays();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::rebuild_layer_combo()
{
	GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();

	// Remember the layer that's currently selected (raw pointer used as identity)
	// so we can re-select it after the rebuild.
	GPlatesPresentation::VisualLayer *previously_selected = NULL;
	if (d_layer_combo)
	{
		const int idx = d_layer_combo->currentIndex();
		if (idx >= 0 && idx < static_cast<int>(d_combo_layers.size()))
		{
			boost::shared_ptr<GPlatesPresentation::VisualLayer> locked = d_combo_layers[idx].lock();
			if (locked)
			{
				previously_selected = locked.get();
			}
		}
	}

	// Block signals so the rebuild doesn't fire handle_layer_combo_changed for every
	// transient state.
	d_layer_combo->blockSignals(true);
	d_layer_combo->clear();
	d_combo_layers.clear();

	int new_index = -1;
	const size_t n = visual_layers.size();
	for (size_t i = 0; i < n; ++i)
	{
		boost::weak_ptr<GPlatesPresentation::VisualLayer> wp =
				visual_layers.visual_layer_at(i);
		boost::shared_ptr<GPlatesPresentation::VisualLayer> locked = wp.lock();
		if (!locked)
		{
			continue;
		}

		// Compose "<name> — <type>" so the user can disambiguate when two
		// visual layers share the same display name (e.g. one topology
		// resolver layer is "Resolved Topological Geometries" and another is
		// "Resolved Topological Networks", both bearing the source GPML's name).
		QString type_suffix;
		switch (locked->get_layer_type())
		{
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCTION:
				type_suffix = tr("Reconstruction Tree");
				break;
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCT:
				type_suffix = tr("Reconstructed Geometries");
				break;
			case GPlatesAppLogic::LayerTaskType::RASTER:
				type_suffix = tr("Raster");
				break;
			case GPlatesAppLogic::LayerTaskType::SCALAR_FIELD_3D:
				type_suffix = tr("Scalar Field 3D");
				break;
			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER:
				type_suffix = tr("Resolved Topological Geometries");
				break;
			case GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER:
				type_suffix = tr("Resolved Topological Networks");
				break;
			case GPlatesAppLogic::LayerTaskType::VELOCITY_FIELD_CALCULATOR:
				type_suffix = tr("Velocity Field");
				break;
			case GPlatesAppLogic::LayerTaskType::CO_REGISTRATION:
				type_suffix = tr("Co-Registration");
				break;
			case GPlatesAppLogic::LayerTaskType::RECONSTRUCT_SCALAR_COVERAGE:
				type_suffix = tr("Scalar Coverage");
				break;
			default:
				type_suffix = tr("Layer");
				break;
		}
		const QString display = locked->get_name() + tr(" — ") + type_suffix;
		d_layer_combo->addItem(display);
		d_combo_layers.push_back(wp);

		if (previously_selected != NULL && locked.get() == previously_selected)
		{
			new_index = static_cast<int>(d_combo_layers.size()) - 1;
		}
	}

	if (new_index >= 0)
	{
		d_layer_combo->setCurrentIndex(new_index);
	}
	else if (!d_combo_layers.empty())
	{
		d_layer_combo->setCurrentIndex(0);
	}

	d_layer_combo->blockSignals(false);
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_layer_combo_changed(
		int /*index*/)
{
	// Currently nothing — selection is read on demand in handle_table_cell_clicked().
}


namespace
{
	// Try each candidate ReconstructionGeometry in turn — if its plate id matches
	// @a target_plate_id, focus its source feature WITH the geometry attached, and
	// return true. Passing the geometry is essential: set_focus(feature_ref) alone
	// fails for topological features (gpml:TopologicalPolygon isn't a regular
	// geometry property and the no-geometry overload silently degrades to unset).
	template <typename RGType>
	bool
	try_focus_match(
			const std::vector<typename RGType::non_null_ptr_type> &candidates,
			GPlatesModel::integer_plate_id_type target_plate_id,
			GPlatesGui::FeatureFocus &feature_focus)
	{
		for (const auto &rg : candidates)
		{
			boost::optional<GPlatesModel::integer_plate_id_type> pid =
					GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(rg.get());
			if (!pid || pid.get() != target_plate_id)
			{
				continue;
			}
			boost::optional<GPlatesModel::FeatureHandle::weak_ref> feature_ref =
					GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(rg.get());
			if (!feature_ref || !feature_ref->is_valid())
			{
				continue;
			}
			feature_focus.set_focus(
					feature_ref.get(),
					GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type(rg));
			return true;
		}
		return false;
	}
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_table_cell_clicked(
		int row,
		int /*column*/)
{
	// Read plate id from column 0 of the clicked row.
	if (row < 0 || row >= d_plate_table->rowCount())
	{
		qDebug() << "AbsoluteFrameStatsDock::cellClicked: invalid row" << row;
		return;
	}
	QTableWidgetItem *id_item = d_plate_table->item(row, 0);
	if (!id_item)
	{
		qDebug() << "AbsoluteFrameStatsDock::cellClicked: no id_item at row" << row;
		return;
	}
	bool ok = false;
	const GPlatesModel::integer_plate_id_type target_plate_id =
			id_item->text().toULong(&ok);
	if (!ok)
	{
		qDebug() << "AbsoluteFrameStatsDock::cellClicked: cannot parse plate id from" << id_item->text();
		return;
	}

	// Resolve the dropdown's selected visual layer.
	const int layer_idx = d_layer_combo->currentIndex();
	if (layer_idx < 0 || layer_idx >= static_cast<int>(d_combo_layers.size()))
	{
		qDebug() << "AbsoluteFrameStatsDock::cellClicked: invalid layer idx" << layer_idx;
		return;
	}
	boost::shared_ptr<GPlatesPresentation::VisualLayer> visual_layer =
			d_combo_layers[layer_idx].lock();
	if (!visual_layer)
	{
		qDebug() << "AbsoluteFrameStatsDock::cellClicked: visual_layer locked weak_ptr is null";
		return;
	}
	qDebug() << "AbsoluteFrameStatsDock::cellClicked: target_pid=" << target_plate_id
			<< "layer=" << visual_layer->get_name();

	GPlatesAppLogic::Layer layer = visual_layer->get_reconstruct_graph_layer();
	if (!layer.is_valid())
	{
		qDebug() << "  -> layer.is_valid() == false";
		return;
	}

	GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();

	// Query the layer's output proxy for whatever reconstruction geometries it
	// produces (recon feature geoms, resolved boundaries, lines, networks) and
	// hunt for the first one whose plate id matches.
	bool found_proxy = false;
	if (boost::optional<GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> proxy =
			layer.get_layer_output<GPlatesAppLogic::ReconstructLayerProxy>())
	{
		found_proxy = true;
		std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type> rfgs;
		proxy.get()->get_reconstructed_feature_geometries(rfgs);
		qDebug() << "  -> ReconstructLayerProxy: rfgs.size=" << rfgs.size();
		if (try_focus_match<GPlatesAppLogic::ReconstructedFeatureGeometry>(
				rfgs, target_plate_id, feature_focus))
		{
			qDebug() << "  -> matched in reconstruct layer";
			return;
		}
	}
	if (boost::optional<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> proxy =
			layer.get_layer_output<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>())
	{
		found_proxy = true;
		std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_type> rtbs;
		proxy.get()->get_resolved_topological_boundaries(rtbs);
		qDebug() << "  -> TopologyGeometryResolverLayerProxy: rtbs.size=" << rtbs.size();
		if (try_focus_match<GPlatesAppLogic::ResolvedTopologicalBoundary>(
				rtbs, target_plate_id, feature_focus))
		{
			qDebug() << "  -> matched as ResolvedTopologicalBoundary";
			return;
		}
		std::vector<GPlatesAppLogic::ResolvedTopologicalLine::non_null_ptr_type> rtls;
		proxy.get()->get_resolved_topological_lines(rtls);
		qDebug() << "     rtls.size=" << rtls.size();
		if (try_focus_match<GPlatesAppLogic::ResolvedTopologicalLine>(
				rtls, target_plate_id, feature_focus))
		{
			qDebug() << "  -> matched as ResolvedTopologicalLine";
			return;
		}
	}
	if (boost::optional<GPlatesAppLogic::TopologyNetworkResolverLayerProxy::non_null_ptr_type> proxy =
			layer.get_layer_output<GPlatesAppLogic::TopologyNetworkResolverLayerProxy>())
	{
		found_proxy = true;
		std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_type> rtns;
		proxy.get()->get_resolved_topological_networks(rtns);
		qDebug() << "  -> TopologyNetworkResolverLayerProxy: rtns.size=" << rtns.size();
		if (try_focus_match<GPlatesAppLogic::ResolvedTopologicalNetwork>(
				rtns, target_plate_id, feature_focus))
		{
			qDebug() << "  -> matched as ResolvedTopologicalNetwork";
			return;
		}
	}

	if (!found_proxy)
	{
		qDebug() << "  -> no recognised layer proxy type (likely a reconstruction-tree or other non-feature layer)";
	}
	else
	{
		qDebug() << "  -> no feature with plate id" << target_plate_id
				<< "found in this layer's outputs";
	}

	// No match — clear focus so the user knows nothing was found in this layer.
	feature_focus.unset_focus();
}
