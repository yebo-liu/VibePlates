/**
 * Copyright (C) 2026 The University of Sydney, Australia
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
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSizePolicy>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <boost/foreach.hpp>

#include "AbsoluteFrameStatsDock.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"

#include "gui/FeatureFocus.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"

#include "utils/FeatureUtils.h"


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
	d_plate_table(NULL),
	d_layer_combo(NULL),
	d_computing(false)
{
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

	QFormLayout *form = new QFormLayout();
	form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
	form->setHorizontalSpacing(12);
	form->setVerticalSpacing(6);

	QFont value_font;
	value_font.setBold(true);
	value_font.setPointSize(value_font.pointSize() + 2);

	d_nr_value_label = new QLabel(tr("—"), container);
	d_nr_value_label->setFont(value_font);
	d_nr_value_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_nr_value_label->setMinimumWidth(0);
	QLabel *nr_caption = new QLabel(tr("Net rotation"), container);
	nr_caption->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	nr_caption->setMinimumWidth(0);
	form->addRow(nr_caption, d_nr_value_label);

	d_pv_value_label = new QLabel(tr("—"), container);
	d_pv_value_label->setFont(value_font);
	d_pv_value_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d_pv_value_label->setMinimumWidth(0);
	QLabel *pv_caption = new QLabel(tr("Surface RMS velocity"), container);
	pv_caption->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	pv_caption->setMinimumWidth(0);
	form->addRow(pv_caption, d_pv_value_label);

	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setRowWrapPolicy(QFormLayout::WrapLongRows);

	outer->addLayout(form);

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

	// Use Interactive column resizing so the user can drag column dividers and so the
	// dock itself can be shrunk smaller than the natural content width. ResizeToContents
	// makes the dock fight the user when the content is wider than the requested width.
	QHeaderView *hh = d_plate_table->horizontalHeader();
	hh->setSectionResizeMode(QHeaderView::Interactive);
	hh->setStretchLastSection(false);
	hh->resizeSection(0, 60);   // Plate
	hh->resizeSection(1, 60);   // Area %
	hh->resizeSection(2, 90);   // |ω|
	hh->resizeSection(3, 100);  // v_RMS
	hh->resizeSection(4, 70);   // Share %

	// Don't let the inner widget's sizeHint pin the dock to a wide minimum.
	container->setMinimumWidth(0);
	d_plate_table->setMinimumWidth(0);
	this->setMinimumWidth(0);
	// QDockWidget normally takes the inner layout's minimum size. Force a
	// small absolute minimum so the user can shrink the dock arbitrarily narrow.
	container->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

	outer->addWidget(d_plate_table, /*stretch*/ 1);

	setWidget(container);
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_reconstructed(
		GPlatesAppLogic::ApplicationState &)
{
	refresh_now();
}


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::refresh_now()
{
	if (d_computing)
	{
		return;
	}

	// Always recompute when the reconstruction is resolved. We can't safely cache
	// per (time, anchor) because rotation/topology edits at the same age don't
	// change those keys but DO change the underlying stats. compute() is ~100-500 ms
	// on a typical Phanerozoic model, which is fine for slider scrubbing.
	d_computing = true;
	d_cached_stats = GPlatesAppLogic::compute_absolute_frame_stats(d_application_state);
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

		const QString display = locked->get_name();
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


void
GPlatesQtWidgets::AbsoluteFrameStatsDock::handle_table_cell_clicked(
		int row,
		int /*column*/)
{
	// Read plate id from column 0 of the clicked row.
	if (row < 0 || row >= d_plate_table->rowCount())
	{
		return;
	}
	QTableWidgetItem *id_item = d_plate_table->item(row, 0);
	if (!id_item)
	{
		return;
	}
	bool ok = false;
	const GPlatesModel::integer_plate_id_type target_plate_id =
			id_item->text().toULong(&ok);
	if (!ok)
	{
		return;
	}

	// Resolve the dropdown's selected visual layer.
	const int layer_idx = d_layer_combo->currentIndex();
	if (layer_idx < 0 || layer_idx >= static_cast<int>(d_combo_layers.size()))
	{
		return;
	}
	boost::shared_ptr<GPlatesPresentation::VisualLayer> visual_layer =
			d_combo_layers[layer_idx].lock();
	if (!visual_layer)
	{
		return;
	}

	GPlatesAppLogic::Layer layer = visual_layer->get_reconstruct_graph_layer();
	if (!layer.is_valid())
	{
		return;
	}

	// Walk the layer's input feature collections and focus the first feature
	// whose gpml:reconstructionPlateId matches the clicked plate id.
	const std::vector<GPlatesAppLogic::Layer::InputConnection> inputs = layer.get_all_inputs();
	BOOST_FOREACH(const GPlatesAppLogic::Layer::InputConnection &conn, inputs)
	{
		if (!conn.is_valid())
		{
			continue;
		}
		const boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = conn.get_input_file();
		if (!input_file)
		{
			// Input is the output of another layer (no source feature collection here).
			continue;
		}
		GPlatesModel::FeatureCollectionHandle::weak_ref fc = input_file->get_feature_collection();
		if (!fc.is_valid())
		{
			continue;
		}

		for (GPlatesModel::FeatureCollectionHandle::iterator it = fc->begin();
				it != fc->end(); ++it)
		{
			GPlatesModel::FeatureHandle *feature_ptr = (*it).get();
			boost::optional<GPlatesModel::integer_plate_id_type> pid =
					GPlatesUtils::get_recon_plate_id_as_int(feature_ptr);
			if (!pid || pid.get() != target_plate_id)
			{
				continue;
			}

			d_view_state.get_feature_focus().set_focus(feature_ptr->reference());
			return;
		}
	}

	// No match — clear focus so the user knows nothing was found in this layer.
	d_view_state.get_feature_focus().unset_focus();
}
