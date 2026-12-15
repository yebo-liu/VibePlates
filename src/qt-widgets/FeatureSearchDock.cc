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

#include <set>
#include <vector>
#include <boost/optional.hpp>
#include <boost/tuple/tuple.hpp>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSizePolicy>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include "FeatureSearchDock.h"
#include "DockLayout.h"


namespace
{
	/**
	 * QListWidget subclass that forces keyboard focus on mouse press BEFORE
	 * the base class processes selection. The default behaviour on macOS for
	 * a docked QListWidget that doesn't yet have focus is: first click moves
	 * focus to the widget without selecting an item, second click selects.
	 * Forcing focus up front collapses that into a single click.
	 */
	class ClickFocusListWidget :
			public QListWidget
	{
	public:
		using QListWidget::QListWidget;

	protected:
		void mousePressEvent(QMouseEvent *event) override
		{
			if (!hasFocus())
			{
				setFocus(Qt::MouseFocusReason);
			}
			QListWidget::mousePressEvent(event);
		}
	};
}

#include "app-logic/ApplicationState.h"
#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"

#include "model/PropertyValueFinder.h"

#include "file-io/File.h"
#include "file-io/FileInfo.h"

#include "gui/FeatureFocus.h"

#include "maths/Real.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/PropertyName.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"

#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlPlateId.h"
#include "property-values/XsString.h"


namespace
{
	GPlatesMaths::Real
	geo_time_to_real(
			const GPlatesPropertyValues::GeoTimeInstant &time)
	{
		if (time.is_distant_past())
		{
			return GPlatesMaths::Real::positive_infinity();
		}
		if (time.is_distant_future())
		{
			return GPlatesMaths::Real::negative_infinity();
		}
		return GPlatesMaths::Real(time.value());
	}


	/**
	 * The (begin, end) of a feature's gml:validTime: distant past is +infinity, distant future is
	 * -infinity, and a feature without one gives (0, 0) - as the utils/FeatureUtils helper that
	 * upstream removed did.
	 */
	boost::tuple<GPlatesMaths::Real, GPlatesMaths::Real>
	get_valid_time_begin_end(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		static const GPlatesModel::PropertyName GML_VALID_TIME =
				GPlatesModel::PropertyName::create_gml("validTime");
		boost::optional<GPlatesPropertyValues::GmlTimePeriod::non_null_ptr_to_const_type> valid_time =
				GPlatesModel::get_property_value<GPlatesPropertyValues::GmlTimePeriod>(
						feature, GML_VALID_TIME);
		if (!valid_time)
		{
			return boost::make_tuple(GPlatesMaths::Real(0.0), GPlatesMaths::Real(0.0));
		}
		return boost::make_tuple(
				geo_time_to_real(valid_time.get()->begin()->get_time_position()),
				geo_time_to_real(valid_time.get()->end()->get_time_position()));
	}

	// Mirror AbsoluteFrameStatsDock::rebuild_layer_combo()'s type-name labelling
	// so visual layers that share a name (e.g. resolved-geometry vs resolved-
	// network from the same source file) are still disambiguated in the dropdown.
	QString
	layer_type_label(
			GPlatesAppLogic::LayerTaskType::Type type)
	{
		switch (type)
		{
		case GPlatesAppLogic::LayerTaskType::RECONSTRUCTION:
			return QObject::tr("Reconstruction Tree");
		case GPlatesAppLogic::LayerTaskType::RECONSTRUCT:
			return QObject::tr("Reconstructed Geometries");
		case GPlatesAppLogic::LayerTaskType::RASTER:
			return QObject::tr("Raster");
		case GPlatesAppLogic::LayerTaskType::SCALAR_FIELD_3D:
			return QObject::tr("Scalar Field 3D");
		case GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER:
			return QObject::tr("Resolved Topological Geometries");
		case GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER:
			return QObject::tr("Resolved Topological Networks");
		case GPlatesAppLogic::LayerTaskType::VELOCITY_FIELD_CALCULATOR:
			return QObject::tr("Velocity Field");
		case GPlatesAppLogic::LayerTaskType::CO_REGISTRATION:
			return QObject::tr("Co-Registration");
		case GPlatesAppLogic::LayerTaskType::RECONSTRUCT_SCALAR_COVERAGE:
			return QObject::tr("Scalar Coverage");
		default:
			return QObject::tr("Layer");
		}
	}


	// Collect input feature collections of @a layer (i.e. file-backed inputs on
	// all input channels). De-duplicated since the same file can be wired into
	// more than one channel.
	void
	collect_layer_feature_collections(
			GPlatesAppLogic::Layer layer,
			std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> &out,
			std::vector<QString> &out_paths)
	{
		if (!layer.is_valid())
		{
			return;
		}
		std::set<GPlatesModel::FeatureCollectionHandle *> seen;

		const std::vector<GPlatesAppLogic::Layer::InputConnection> inputs = layer.get_all_inputs();
		for (const auto &conn : inputs)
		{
			if (!conn.is_valid())
			{
				continue;
			}
			boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = conn.get_input_file();
			if (!input_file || !input_file->is_valid())
			{
				continue;
			}
			GPlatesModel::FeatureCollectionHandle::weak_ref fc =
					input_file->get_feature_collection();
			if (!fc.is_valid())
			{
				continue;
			}
			if (!seen.insert(fc.handle_ptr()).second)
			{
				continue;
			}
			out.push_back(fc);
			out_paths.push_back(input_file->get_file_info().get_qfileinfo().fileName());
		}
	}


	// Build a single lowercase haystack covering every searchable field for a
	// feature. We also return the parsed numeric plate id (if any) so callers
	// can do an exact match against numeric tokens.
	struct FeatureFields
	{
		QString feature_type;
		QString name;
		QString plate_id_str;
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		QString feature_id;
		QString description;
		boost::optional<GPlatesMaths::Real> begin_time;
		boost::optional<GPlatesMaths::Real> end_time;

		QString haystack;  // lowercase concatenation of all of the above
	};


	QString
	format_time_endpoint(
			const GPlatesMaths::Real &t)
	{
		if (t.is_positive_infinity())
		{
			return QObject::tr("∞");
		}
		if (t.is_negative_infinity())
		{
			return QObject::tr("-∞");
		}
		return QString::number(t.dval(), 'f', 1);
	}


	FeatureFields
	collect_fields(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		FeatureFields f;
		if (!feature.is_valid())
		{
			return f;
		}

		// Feature type: "gpml:Coastline" etc.
		f.feature_type =
				feature->feature_type().build_aliased_name().qstring();

		// gml:name
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name_value =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(
						feature, GPlatesModel::PropertyName::create_gml("name"));
		if (name_value)
		{
			f.name = name_value.get()->get_value().get().qstring();
		}

		// gpml:reconstructionPlateId
		boost::optional<GPlatesPropertyValues::GpmlPlateId::non_null_ptr_to_const_type> pid_value =
				GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlPlateId>(
						feature, GPlatesModel::PropertyName::create_gpml("reconstructionPlateId"));
		if (pid_value)
		{
			f.plate_id = pid_value.get()->get_value();
			f.plate_id_str = QString::number(f.plate_id.get());
		}

		// Feature ID (ICU unicode string -> QString).
		f.feature_id = feature->feature_id().get().qstring();

		// gml:description (optional).
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> desc_value =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(
						feature, GPlatesModel::PropertyName::create_gml("description"));
		if (desc_value)
		{
			f.description = desc_value.get()->get_value().get().qstring();
		}

		// gml:validTime endpoints (begin, end).
		boost::tuple<GPlatesMaths::Real, GPlatesMaths::Real> times =
				get_valid_time_begin_end(feature);
		f.begin_time = boost::get<0>(times);
		f.end_time = boost::get<1>(times);

		QStringList parts;
		parts << f.feature_type << f.name << f.plate_id_str
				<< f.feature_id << f.description;
		f.haystack = parts.join(QLatin1Char(' ')).toLower();

		return f;
	}


	// AND-of-tokens match. Each token must appear somewhere in @a fields.haystack
	// (case-insensitive); numeric tokens additionally try an exact plate-id match.
	// "plate:101" (or "p:101") matches only features whose plate id is exactly 101.
	bool
	matches(
			const FeatureFields &fields,
			const QStringList &lowercase_tokens)
	{
		for (const QString &tok : lowercase_tokens)
		{
			if (tok.isEmpty())
			{
				continue;
			}
			if (tok.startsWith("plate:") || tok.startsWith("p:"))
			{
				bool is_numeric = false;
				const unsigned long parsed = tok.mid(tok.indexOf(':') + 1).toULong(&is_numeric);
				if (is_numeric)
				{
					if (!fields.plate_id || fields.plate_id.get() != parsed)
					{
						return false;
					}
					continue;
				}
			}
			bool token_matched = fields.haystack.contains(tok);
			if (!token_matched)
			{
				// Numeric token? try exact plate id match.
				bool is_numeric = false;
				const unsigned long parsed = tok.toULong(&is_numeric);
				if (is_numeric && fields.plate_id && fields.plate_id.get() == parsed)
				{
					token_matched = true;
				}
			}
			if (!token_matched)
			{
				return false;
			}
		}
		return true;
	}
}


GPlatesQtWidgets::FeatureSearchDock::FeatureSearchDock(
		GPlatesGui::DockState &dock_state,
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		ViewportWindow &main_window) :
	DockWidget(tr("Feature Search"), dock_state, main_window, QString("FeatureSearch")),
	d_application_state(application_state),
	d_view_state(view_state),
	d_layer_combo(NULL),
	d_search_edit(NULL),
	d_results_list(NULL),
	d_status_label(NULL),
	d_debounce_timer(NULL)
{
	set_up_ui();

	// Mirror the VisualLayers list into the dropdown — same trigger set as
	// AbsoluteFrameStatsDock so the combo always reflects the layer panel.
	GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();
	QObject::connect(&visual_layers, SIGNAL(layer_added(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_removed(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_modified(size_t)),
			this, SLOT(rebuild_layer_combo()));
	QObject::connect(&visual_layers, SIGNAL(layer_order_changed(size_t, size_t)),
			this, SLOT(rebuild_layer_combo()));

	// Debounce keystrokes — search is fast enough for typical model sizes but
	// we still don't want a roundtrip on every character.
	d_debounce_timer = new QTimer(this);
	d_debounce_timer->setSingleShot(true);
	d_debounce_timer->setInterval(150);
	QObject::connect(d_debounce_timer, SIGNAL(timeout()),
			this, SLOT(perform_search()));

	QObject::connect(d_search_edit, SIGNAL(textChanged(const QString &)),
			this, SLOT(handle_text_changed(const QString &)));

	// Toggling the "active only" filter re-runs the current search.
	QObject::connect(d_active_only_checkbox, SIGNAL(toggled(bool)),
			this, SLOT(perform_search()));

	// Use itemPressed (fires on mouse press, before any focus changes) so the
	// handler runs immediately even if focusing the target feature later in
	// the slot would otherwise interrupt the selection model. itemClicked
	// fires only after press+release AND selection model updates, which
	// makes the first click feel unresponsive on some platforms.
	QObject::connect(d_results_list, SIGNAL(itemPressed(QListWidgetItem *)),
			this, SLOT(handle_result_clicked(QListWidgetItem *)));

	rebuild_layer_combo();
}


void
GPlatesQtWidgets::FeatureSearchDock::set_up_ui()
{
	QWidget *container = new QWidget(this);
	QVBoxLayout *outer = new QVBoxLayout(container);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(6);

	// Layer scope dropdown.
	{
		QHBoxLayout *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		row->setSpacing(6);

		QLabel *caption = new QLabel(tr("Layer:"), container);
		caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
		row->addWidget(caption);

		d_layer_combo = new QComboBox(container);
		d_layer_combo->setMinimumContentsLength(8);
		d_layer_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		d_layer_combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		row->addWidget(d_layer_combo, /*stretch*/ 1);

		outer->addLayout(row);
	}

	// Search line edit.
	d_search_edit = new QLineEdit(container);
	d_search_edit->setPlaceholderText(tr("Type tokens — e.g. \"Gondwana 701\""));
	d_search_edit->setToolTip(tr("Every word must match the type, name, plate ID or file.\n"
			"plate:701 lists only features whose plate ID is exactly 701."));
	d_search_edit->setClearButtonEnabled(true);
	outer->addWidget(d_search_edit);

	// "Only features active at current age" filter checkbox.
	d_active_only_checkbox = new QCheckBox(tr("Only active at current age"), container);
	d_active_only_checkbox->setToolTip(tr("Only list features that exist at the current reconstruction age"));
	d_active_only_checkbox->setChecked(false);
	outer->addWidget(d_active_only_checkbox);

	// Results list — use ClickFocusListWidget so the first click on a row
	// both focuses the widget and selects, rather than needing two clicks.
	d_results_list = new ClickFocusListWidget(container);
	d_results_list->setUniformItemSizes(true);
	d_results_list->setSelectionMode(QAbstractItemView::SingleSelection);
	d_results_list->setMinimumHeight(160);
	d_results_list->setMinimumWidth(0);
	outer->addWidget(d_results_list, /*stretch*/ 1);

	// Status label.
	d_status_label = new QLabel(tr("0 matches"), container);
	{
		QFont f = d_status_label->font();
		f.setPointSize(f.pointSize() - 1);
		d_status_label->setFont(f);
		d_status_label->setStyleSheet("color: #888;");
	}
	outer->addWidget(d_status_label);

	// In a scroll area, so the dock has (almost) no minimum width: a minimum adds to the main
	// window's minimum width, and in a narrow (tiled) window that left no room to drag the
	// separator at all. The dock's width is remembered by DockSizeKeeper.
	setWidget(wrap_in_scroll_area(container, this));
}


void
GPlatesQtWidgets::FeatureSearchDock::focus_search_field()
{
	if (d_search_edit)
	{
		d_search_edit->setFocus(Qt::ShortcutFocusReason);
		d_search_edit->selectAll();
	}
}


void
GPlatesQtWidgets::FeatureSearchDock::search_for(
		const QString &query)
{
	if (!d_search_edit)
	{
		return;
	}
	d_search_edit->setText(query);  // Starts the debounce timer...
	d_debounce_timer->stop();       // ...but search now instead.
	perform_search();
	focus_search_field();
}


void
GPlatesQtWidgets::FeatureSearchDock::rebuild_layer_combo()
{
	GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();

	// Remember the layer that's currently selected so we can re-select it.
	GPlatesPresentation::VisualLayer *previously_selected = NULL;
	if (d_layer_combo)
	{
		const int idx = d_layer_combo->currentIndex();
		// Index 0 = "All loaded layers" -> nothing to remember.
		const int layer_idx = idx - 1;
		if (layer_idx >= 0 && layer_idx < static_cast<int>(d_combo_layers.size()))
		{
			boost::shared_ptr<GPlatesPresentation::VisualLayer> locked = d_combo_layers[layer_idx].lock();
			if (locked)
			{
				previously_selected = locked.get();
			}
		}
	}

	d_layer_combo->blockSignals(true);
	d_layer_combo->clear();
	d_combo_layers.clear();

	d_layer_combo->addItem(tr("All loaded layers"));

	int new_index = 0;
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

		const QString display =
				locked->get_name() + tr(" — ") + layer_type_label(locked->get_layer_type());
		d_layer_combo->addItem(display);
		d_combo_layers.push_back(wp);

		if (previously_selected != NULL && locked.get() == previously_selected)
		{
			new_index = static_cast<int>(d_combo_layers.size());  // +1 for the "All" entry
		}
	}

	d_layer_combo->setCurrentIndex(new_index);
	d_layer_combo->blockSignals(false);
}


boost::weak_ptr<GPlatesPresentation::VisualLayer>
GPlatesQtWidgets::FeatureSearchDock::current_scope_layer() const
{
	const int idx = d_layer_combo->currentIndex();
	const int layer_idx = idx - 1;
	if (layer_idx < 0 || layer_idx >= static_cast<int>(d_combo_layers.size()))
	{
		return boost::weak_ptr<GPlatesPresentation::VisualLayer>();
	}
	return d_combo_layers[layer_idx];
}


void
GPlatesQtWidgets::FeatureSearchDock::handle_text_changed(
		const QString &)
{
	// Empty query — clear immediately so the user gets feedback that the
	// search has been "released".
	if (d_search_edit->text().trimmed().isEmpty())
	{
		d_debounce_timer->stop();
		d_results_list->clear();
		d_result_features.clear();
		d_status_label->setText(tr("0 matches"));
		return;
	}
	d_debounce_timer->start();  // restart 150 ms countdown
}


void
GPlatesQtWidgets::FeatureSearchDock::perform_search()
{
	const QString query = d_search_edit->text().trimmed();
	d_results_list->clear();
	d_result_features.clear();

	if (query.isEmpty())
	{
		d_status_label->setText(tr("0 matches"));
		return;
	}

	const QStringList tokens = query.toLower().split(
			QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
			Qt::SkipEmptyParts
#else
			QString::SkipEmptyParts
#endif
			);
	if (tokens.isEmpty())
	{
		d_status_label->setText(tr("0 matches"));
		return;
	}

	// Build the set of (feature collection, source-file basename) pairs to scan.
	std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> collections;
	std::vector<QString> source_basenames;

	boost::shared_ptr<GPlatesPresentation::VisualLayer> scope = current_scope_layer().lock();
	if (scope)
	{
		collect_layer_feature_collections(
				scope->get_reconstruct_graph_layer(),
				collections,
				source_basenames);
	}
	else
	{
		// "All loaded layers" -> every loaded file. Use the non-const overload
		// of get_loaded_files() so we get non-const FeatureHandle weak_refs from
		// the underlying feature collections (FeatureFocus::set_focus needs one).
		const std::vector<GPlatesAppLogic::FeatureCollectionFileState::file_reference> files =
				d_application_state.get_feature_collection_file_state().get_loaded_files();
		for (const auto &file_ref : files)
		{
			GPlatesModel::FeatureCollectionHandle::weak_ref fc =
					file_ref.get_file().get_feature_collection();
			if (!fc.is_valid())
			{
				continue;
			}
			collections.push_back(fc);
			source_basenames.push_back(file_ref.get_file().get_file_info().get_qfileinfo().fileName());
		}
	}

	const int kResultLimit = 200;
	int total_scanned = 0;
	int found = 0;

	for (size_t i = 0; i < collections.size(); ++i)
	{
		GPlatesModel::FeatureCollectionHandle::weak_ref fc = collections[i];
		if (!fc.is_valid())
		{
			continue;
		}
		const QString &source = source_basenames[i];

		GPlatesModel::FeatureCollectionHandle::iterator feature_iter = fc->begin();
		GPlatesModel::FeatureCollectionHandle::iterator feature_end = fc->end();
		for ( ; feature_iter != feature_end; ++feature_iter)
		{
			++total_scanned;
			const GPlatesModel::FeatureHandle::weak_ref feature_ref =
					(*feature_iter)->reference();
			if (!feature_ref.is_valid())
			{
				continue;
			}

			const FeatureFields fields = collect_fields(feature_ref);
			if (!matches(fields, tokens))
			{
				continue;
			}

			// "Only features active at current age" filter — skip features
			// whose valid time interval doesn't contain the current
			// reconstruction time. Features with no parseable valid time
			// (e.g. distant-past/distant-future) are kept; we err on the
			// side of showing them.
			if (d_active_only_checkbox && d_active_only_checkbox->isChecked() &&
				fields.begin_time && fields.end_time)
			{
				const double cur = d_application_state.get_current_reconstruction_time();
				const double b = fields.begin_time.get().dval();
				const double e = fields.end_time.get().dval();
				const double lo = std::min(b, e);
				const double hi = std::max(b, e);
				if (cur < lo || cur > hi)
				{
					continue;
				}
			}

			// Format the row:
			// [<feature_type>]  <name>  •  plate <pid>  •  valid <begin>→<end> Ma  •  <source>
			const QString name_part = fields.name.isEmpty() ? tr("(unnamed)") : fields.name;
			QString plate_part;
			if (fields.plate_id)
			{
				plate_part = tr("plate %1").arg(fields.plate_id.get());
			}
			else
			{
				plate_part = tr("plate —");
			}
			QString valid_part;
			if (fields.begin_time && fields.end_time)
			{
				valid_part = tr("valid %1→%2 Ma")
						.arg(format_time_endpoint(fields.begin_time.get()))
						.arg(format_time_endpoint(fields.end_time.get()));
			}
			else
			{
				valid_part = tr("valid —");
			}

			const QString row_text = tr("[%1]  %2  •  %3  •  %4  •  %5")
					.arg(fields.feature_type)
					.arg(name_part)
					.arg(plate_part)
					.arg(valid_part)
					.arg(source);

			QListWidgetItem *item = new QListWidgetItem(row_text, d_results_list);
			item->setToolTip(row_text);
			d_result_features.push_back(feature_ref);

			++found;
			if (found >= kResultLimit)
			{
				break;
			}
		}
		if (found >= kResultLimit)
		{
			break;
		}
	}

	if (found >= kResultLimit)
	{
		d_status_label->setText(
				tr("%1 matches (showing first %2 of %3+ scanned)")
						.arg(found).arg(kResultLimit).arg(total_scanned));
	}
	else
	{
		d_status_label->setText(tr("%1 matches").arg(found));
	}
}


void
GPlatesQtWidgets::FeatureSearchDock::handle_result_clicked(
		QListWidgetItem *item)
{
	if (!item)
	{
		return;
	}
	const int row = d_results_list->row(item);
	if (row < 0 || row >= static_cast<int>(d_result_features.size()))
	{
		return;
	}

	GPlatesModel::FeatureHandle::weak_ref feature_ref = d_result_features[row];
	if (!feature_ref.is_valid())
	{
		return;
	}

	// Force the clicked row to be the current selection AND ensure the list
	// widget has keyboard focus so the highlight renders in the active
	// (vivid) colour rather than the inactive (gray) colour. Use the
	// selection model directly because setCurrentItem on its own sometimes
	// gets visually overridden by subsequent set_focus side effects.
	d_results_list->setFocus(Qt::MouseFocusReason);
	const QModelIndex idx = d_results_list->model()->index(row, 0);
	d_results_list->selectionModel()->setCurrentIndex(idx,
			QItemSelectionModel::ClearAndSelect);

	GPlatesGui::FeatureFocus &feature_focus = d_view_state.get_feature_focus();
	feature_focus.set_focus(feature_ref);

	// If the current reconstruction time falls outside the feature's valid-time
	// interval, jump to the begin (older / start) edge so the user sees the
	// feature at its earliest valid moment. If begin is "distant past"
	// (positive_infinity), fall back to the end (younger) edge if that's
	// finite, otherwise leave the time alone.
	boost::tuple<GPlatesMaths::Real, GPlatesMaths::Real> times =
			get_valid_time_begin_end(feature_ref);
	const GPlatesMaths::Real begin = boost::get<0>(times);  // older
	const GPlatesMaths::Real end = boost::get<1>(times);    // younger

	const double current_time = d_application_state.get_current_reconstruction_time();
	double target_time;
	if (begin.is_finite() && end.is_finite())
	{
		const double lo = std::min(begin.dval(), end.dval());
		const double hi = std::max(begin.dval(), end.dval());
		if (current_time >= lo && current_time <= hi)
		{
			return;  // already inside the interval — leave time alone.
		}
		target_time = std::max(begin.dval(), end.dval());  // older edge
	}
	else if (end.is_finite())
	{
		target_time = end.dval();
	}
	else
	{
		return;  // no finite time to jump to
	}
	d_application_state.set_reconstruction_time(target_time);
}
