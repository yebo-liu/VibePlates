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
#include <memory>
#include <set>
#include <boost/shared_ptr.hpp>
#include <QElapsedTimer>
#include <QPointer>
#include <QSettings>

#include "PoleFitModel.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ModelIssues.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructLayerProxy.h"

#include "maths/LatLonPoint.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"


namespace
{
	const char *const EITHER_POLE_SETTINGS_KEY = "pole_fit/either_pole";


	/**
	 * The visible, active reconstruct layers (top of the Layers panel first).
	 */
	std::vector<std::pair<boost::shared_ptr<const GPlatesPresentation::VisualLayer>,
			GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> >
	get_visible_reconstruct_layers(
			const GPlatesPresentation::VisualLayers &visual_layers)
	{
		std::vector<std::pair<boost::shared_ptr<const GPlatesPresentation::VisualLayer>,
				GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> > layers;

		const unsigned int num_layers = visual_layers.size();
		for (unsigned int n = 0; n < num_layers; ++n)
		{
			boost::shared_ptr<const GPlatesPresentation::VisualLayer> visual_layer =
					visual_layers.visual_layer_at(n).lock();
			if (!visual_layer ||
				!visual_layer->is_visible() ||
				visual_layer->get_layer_type() != static_cast<unsigned int>(GPlatesAppLogic::LayerTaskType::RECONSTRUCT))
			{
				continue;
			}

			const GPlatesAppLogic::Layer &layer = visual_layer->get_reconstruct_graph_layer();
			if (!layer.is_valid() ||
				!layer.is_active())
			{
				continue;
			}

			boost::optional<GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> layer_proxy =
					layer.get_layer_output<GPlatesAppLogic::ReconstructLayerProxy>();
			if (!layer_proxy)
			{
				continue;
			}

			layers.push_back(std::make_pair(visual_layer, layer_proxy.get()));
		}

		return layers;
	}


	QString
	format_age(
			const double &age)
	{
		return QString::number(age, 'f', (std::fabs(age - std::floor(age)) < 1e-6) ? 0 : 1);
	}


	/**
	 * Problems-panel provider: poles the model misses by more than 2 x A95.
	 */
	class PoleFitIssueProvider :
			public GPlatesAppLogic::ModelIssueProvider
	{
	public:

		explicit
		PoleFitIssueProvider(
				GPlatesGui::PoleFitModel *model) :
			d_model(model)
		{  }

		QString
		name() const override
		{
			return QObject::tr("Paleomagnetic poles");
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		collect_issues(
				GPlatesAppLogic::ApplicationState &application_state,
				double reconstruction_time) override
		{
			std::vector<GPlatesAppLogic::ModelIssue> issues;
			if (!d_model)
			{
				return issues;
			}

			d_model->update(false/*notify_issue_registry*/);

			for (const GPlatesGui::PoleFitModel::Row &row : d_model->get_rows())
			{
				if (!row.fit.fitted ||
					row.fit.fit_class != GPlatesAppLogic::PoleFit::OUTSIDE_2_A95 ||
					!row.fit.ratio)
				{
					continue;
				}

				const QString name = GPlatesAppLogic::PoleFit::get_short_name(row.pole.name);

				GPlatesAppLogic::ModelIssue issue;
				issue.severity = GPlatesAppLogic::ModelIssue::WARNING;
				issue.category = "Paleomag";
				issue.title = QObject::tr("Pole %1 (plate %2, %3 Ma): misfit %4° = %5 × A95")
						.arg(name.isEmpty() ? row.pole.feature_id : name)
						.arg(row.pole.plate_id)
						.arg(format_age(row.pole.age.get()))
						.arg(row.fit.misfit, 0, 'f', 1)
						.arg(row.fit.ratio.get(), 0, 'f', 1);
				issue.detail = QObject::tr(
						"%1\n\nThe pole, rotated with plate %2's rotation at %3 Ma in the anchor plate %4 frame, "
						"lies %5° from the geographic %6 pole (A95 %7°). Layer: %8.")
						.arg(row.pole.name)
						.arg(row.pole.plate_id)
						.arg(format_age(row.pole.age.get()))
						.arg(d_model->get_anchor_plate_id())
						.arg(row.fit.misfit, 0, 'f', 1)
						.arg(row.fit.reversed ? QObject::tr("south") : QObject::tr("north"))
						.arg(row.pole.a95.get(), 0, 'f', 1)
						.arg(row.layer_name);
				issue.time = row.pole.age.get();

				const GPlatesMaths::PointOnSphere centre = row.fit.reconstructed_site
						? row.fit.reconstructed_site.get()
						: row.fit.reconstructed_pole;
				const GPlatesMaths::LatLonPoint centre_lat_lon = GPlatesMaths::make_lat_lon_point(centre);
				issue.lat = centre_lat_lon.latitude();
				issue.lon = centre_lat_lon.longitude();

				issue.feature_id = row.pole.feature_id;
				issue.plate_id = row.pole.plate_id;
				issue.magnitude = row.fit.ratio.get();
				issue.magnitude_unit = QObject::tr("× A95");
				issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
						row.fit.reconstructed_pole.get_geometry_on_sphere());
				issue.geometry_is_reconstructed = true;

				issues.push_back(issue);
			}

			return issues;
		}

	private:

		QPointer<GPlatesGui::PoleFitModel> d_model;
	};
}


GPlatesGui::PoleFitModel::PoleFitModel(
		GPlatesAppLogic::ApplicationState &application_state,
		GPlatesPresentation::ViewState &view_state,
		QObject *parent_) :
	QObject(parent_),
	d_application_state(application_state),
	d_view_state(view_state),
	d_anchor_plate_id(0),
	d_either_pole(QSettings().value(EITHER_POLE_SETTINGS_KEY, false).toBool()),
	d_up_to_date(false),
	d_generation(0),
	d_last_recompute_milliseconds(0),
	d_updating(false)
{
	GPlatesAppLogic::ModelIssueRegistry::instance().register_provider(
			std::make_shared<PoleFitIssueProvider>(this));
}


void
GPlatesGui::PoleFitModel::set_either_pole(
		bool either_pole)
{
	if (either_pole == d_either_pole)
	{
		return;
	}

	d_either_pole = either_pole;
	QSettings().setValue(EITHER_POLE_SETTINGS_KEY, either_pole);

	d_up_to_date = false;
	update();
}


bool
GPlatesGui::PoleFitModel::update(
		bool notify_issue_registry)
{
	// Re-entrancy guard (the layer proxies can, in principle, call back into us).
	if (d_updating)
	{
		return false;
	}

	if (is_up_to_date())
	{
		return false;
	}

	d_updating = true;
	recompute();
	d_updating = false;

	Q_EMIT rows_changed();

	// The Problems panel re-collects after each reconstruction anyway; this covers the changes
	// without one (e.g. a pole layer shown or hidden).
	if (notify_issue_registry)
	{
		GPlatesAppLogic::ModelIssueRegistry::instance().invalidate_issues();
	}

	return true;
}


bool
GPlatesGui::PoleFitModel::is_up_to_date()
{
	if (!d_up_to_date ||
		d_anchor_plate_id != d_application_state.get_current_anchored_plate_id())
	{
		return false;
	}

	const auto layers = get_visible_reconstruct_layers(d_view_state.get_visual_layers());
	if (layers.size() != d_layer_states.size())
	{
		return false;
	}

	for (unsigned int n = 0; n < layers.size(); ++n)
	{
		GPlatesAppLogic::ReconstructLayerProxy &layer_proxy = *layers[n].second;
		const LayerState &state = d_layer_states[n];
		if (state.reconstruct_layer_proxy != &layer_proxy ||
			!layer_proxy.get_reconstructable_feature_collections_subject_token().is_observer_up_to_date(
					state.features_token))
		{
			return false;
		}

		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				layer_proxy.get_current_reconstruction_layer_proxy();
		if (state.reconstruction_layer_proxy != reconstruction_layer_proxy.get() ||
			!reconstruction_layer_proxy->get_subject_token().is_observer_up_to_date(state.rotations_token))
		{
			return false;
		}
	}

	return true;
}


void
GPlatesGui::PoleFitModel::recompute()
{
	QElapsedTimer recompute_timer;
	recompute_timer.start();

	d_rows.clear();
	d_layer_states.clear();
	d_anchor_plate_id = d_application_state.get_current_anchored_plate_id();

	// A file connected to more than one visible layer gives its poles once (first layer wins).
	std::set<const GPlatesModel::FeatureHandle *> visited_features;

	const auto layers = get_visible_reconstruct_layers(d_view_state.get_visual_layers());
	for (const auto &layer : layers)
	{
		GPlatesAppLogic::ReconstructLayerProxy &layer_proxy = *layer.second;
		GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
				layer_proxy.get_current_reconstruction_layer_proxy();

		LayerState state;
		state.reconstruct_layer_proxy = &layer_proxy;
		layer_proxy.get_reconstructable_feature_collections_subject_token().update_observer(state.features_token);
		state.reconstruction_layer_proxy = reconstruction_layer_proxy.get();
		reconstruction_layer_proxy->get_subject_token().update_observer(state.rotations_token);
		d_layer_states.push_back(state);

		std::vector<GPlatesModel::FeatureHandle::weak_ref> features;
		layer_proxy.get_current_reconstructable_features(features);

		const QString layer_name = layer.first->get_name();
		for (const GPlatesModel::FeatureHandle::weak_ref &feature : features)
		{
			if (!feature.is_valid() ||
				!visited_features.insert(feature.handle_ptr()).second)
			{
				continue;
			}

			const boost::optional<GPlatesAppLogic::PoleFit::Pole> pole = GPlatesAppLogic::PoleFit::read_pole(feature);
			if (!pole)
			{
				continue;
			}

			Row row = {
					pole.get(),
					GPlatesAppLogic::PoleFit::compute_fit(
							pole.get(), *reconstruction_layer_proxy, d_anchor_plate_id, d_either_pole),
					layer_name,
					reconstruction_layer_proxy };
			d_rows.push_back(row);
		}
	}

	d_up_to_date = true;
	++d_generation;

	d_last_recompute_milliseconds = recompute_timer.nsecsElapsed() / 1.0e6;
}


GPlatesAppLogic::ReconstructionLayerProxy::non_null_ptr_type
GPlatesGui::PoleFitModel::get_reconstruction_layer_proxy(
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id)
{
	if (plate_id)
	{
		for (const Row &row : d_rows)
		{
			if (row.pole.plate_id == plate_id.get())
			{
				return row.reconstruction_layer_proxy;
			}
		}
	}

	return d_application_state.get_current_reconstruction().get_default_reconstruction_layer_output();
}
