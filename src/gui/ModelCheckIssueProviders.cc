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
#include <memory>
#include <vector>
#include <boost/weak_ptr.hpp>
#include <QObject>

#include "ModelCheckIssueProviders.h"

#include "DrawStyleAdapters.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/CrustOwnership.h"
#include "app-logic/KinematicViolationDetector.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ModelIssues.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructLayerProxy.h"
#include "app-logic/TopologyGeometryResolverLayerProxy.h"
#include "app-logic/TopologyNetworkResolverLayerProxy.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"

#include "presentation/ViewState.h"
#include "presentation/VisualLayer.h"
#include "presentation/VisualLayerParams.h"
#include "presentation/VisualLayers.h"


namespace
{
	void
	set_location(
			GPlatesAppLogic::ModelIssue &issue,
			const GPlatesMaths::PointOnSphere &point)
	{
		const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point);
		issue.lat = lat_lon.latitude();
		issue.lon = lat_lon.longitude();
	}


	QString
	quoted_name(
			const QString &name)
	{
		return name.isEmpty() ? QString() : QString(" \"%1\"").arg(name);
	}


	//! A whole number (QString::arg(double) would switch to exponents for large areas).
	QString
	rounded(
			const double &value)
	{
		return QString::number(static_cast<qlonglong>(std::llround(value)));
	}


	//! A fraction as a whole percentage ("<1" for a small non-zero fraction).
	QString
	percent(
			const double &fraction)
	{
		const long long value = std::llround(100.0 * fraction);
		return (value == 0 && fraction > 0.0) ? QString("<1") : QString::number(static_cast<qlonglong>(value));
	}


	QString
	plate_text(
			const boost::optional<GPlatesModel::integer_plate_id_type> &plate_id)
	{
		return plate_id ? QString::number(plate_id.get()) : QString("?");
	}


	/**
	 * Gathers the resolved plate polygons and networks of the active topology layers at a time.
	 */
	void
	get_resolved_topologies(
			GPlatesAppLogic::ApplicationState &application_state,
			const double &reconstruction_time,
			std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &plates,
			std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &networks)
	{
		using namespace GPlatesAppLogic;

		const Reconstruction &reconstruction = application_state.get_current_reconstruction();

		std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> boundary_proxies;
		reconstruction.get_active_layer_outputs<TopologyGeometryResolverLayerProxy>(boundary_proxies);
		std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
		for (const auto &proxy : boundary_proxies)
		{
			proxy->get_resolved_topological_boundaries(boundaries, reconstruction_time);
		}
		plates.assign(boundaries.begin(), boundaries.end());

		std::vector<TopologyNetworkResolverLayerProxy::non_null_ptr_type> network_proxies;
		reconstruction.get_active_layer_outputs<TopologyNetworkResolverLayerProxy>(network_proxies);
		std::vector<ResolvedTopologicalNetwork::non_null_ptr_type> resolved_networks;
		for (const auto &proxy : network_proxies)
		{
			proxy->get_resolved_topological_networks(resolved_networks, reconstruction_time);
		}
		networks.assign(resolved_networks.begin(), resolved_networks.end());
	}


	/**
	 * Remembers the results of the last few calls, for one reconstruction.
	 *
	 * Keyed on the reconstruction's address (every reconstruction - time, anchor, layer or feature
	 * change - creates a new one, while the previous one is still alive) and cleared after every
	 * reconstruction, so a freed address can never match a later reconstruction that reuses it.
	 */
	template <class KeyType>
	class PerReconstructionCache
	{
	public:

		explicit
		PerReconstructionCache(
				GPlatesAppLogic::ApplicationState &application_state)
		{
			QObject::connect(
					&application_state,
					&GPlatesAppLogic::ApplicationState::reconstructed,
					&application_state,
					[this](GPlatesAppLogic::ApplicationState &state)
					{
						const GPlatesAppLogic::Reconstruction *current = &state.get_current_reconstruction();
						d_entries.erase(
								std::remove_if(
										d_entries.begin(),
										d_entries.end(),
										[current](const Entry &entry) { return entry.reconstruction != current; }),
								d_entries.end());
					});
		}

		const std::vector<GPlatesAppLogic::ModelIssue> *
		find(
				const GPlatesAppLogic::Reconstruction *reconstruction,
				const KeyType &key) const
		{
			for (const Entry &entry : d_entries)
			{
				if (entry.reconstruction == reconstruction && entry.key == key)
				{
					return &entry.issues;
				}
			}
			return NULL;
		}

		void
		insert(
				const GPlatesAppLogic::Reconstruction *reconstruction,
				const KeyType &key,
				const std::vector<GPlatesAppLogic::ModelIssue> &issues)
		{
			if (d_entries.size() >= 4)
			{
				d_entries.erase(d_entries.begin());
			}
			d_entries.push_back(Entry{ reconstruction, key, issues });
		}

	private:

		struct Entry
		{
			const GPlatesAppLogic::Reconstruction *reconstruction;
			KeyType key;
			std::vector<GPlatesAppLogic::ModelIssue> issues;
		};

		std::vector<Entry> d_entries;
	};


	//! A visible reconstruct layer whose polygons are checked as crust.
	struct CrustLayer
	{
		GPlatesAppLogic::ReconstructLayerProxy *proxy;
		QString name;

		bool
		operator==(
				const CrustLayer &other) const
		{
			return proxy == other.proxy && name == other.name;
		}
	};


	/**
	 * Crust on a plate polygon whose plate does not move with it.
	 */
	class CrustOwnershipIssueProvider :
			public GPlatesAppLogic::ModelIssueProvider
	{
	public:

		explicit
		CrustOwnershipIssueProvider(
				GPlatesPresentation::ViewState &view_state) :
			d_view_state(view_state),
			d_cache(view_state.get_application_state())
		{  }

		QString
		name() const override
		{
			return QObject::tr("Crust ownership");
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		collect_issues(
				GPlatesAppLogic::ApplicationState &application_state,
				double reconstruction_time) override
		{
			const std::vector<CrustLayer> crust_layers = get_crust_layers();

			const GPlatesAppLogic::Reconstruction *reconstruction = &application_state.get_current_reconstruction();
			const CacheKey key{ reconstruction_time, crust_layers };
			if (const std::vector<GPlatesAppLogic::ModelIssue> *issues = d_cache.find(reconstruction, key))
			{
				return *issues;
			}

			const std::vector<GPlatesAppLogic::ModelIssue> issues =
					check(application_state, crust_layers, reconstruction_time);
			d_cache.insert(reconstruction, key, issues);
			return issues;
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		collect_issues_over_time_range(
				GPlatesAppLogic::ApplicationState &application_state,
				double begin_time,
				double end_time,
				double time_step) override
		{
			std::vector<GPlatesAppLogic::ModelIssue> issues;
			if (!(time_step > 0.0))
			{
				return issues;
			}

			const std::vector<CrustLayer> crust_layers = get_crust_layers();
			const double older_time = (std::max)(begin_time, end_time);
			const double younger_time = (std::min)(begin_time, end_time);
			for (double time = older_time; time >= younger_time - 1e-9; time -= time_step)
			{
				const std::vector<GPlatesAppLogic::ModelIssue> time_issues =
						check(application_state, crust_layers, time);
				issues.insert(issues.end(), time_issues.begin(), time_issues.end());
			}
			return issues;
		}

		bool
		supports_time_range_scan() const override
		{
			return true;
		}

	private:

		struct CacheKey
		{
			double reconstruction_time;
			std::vector<CrustLayer> crust_layers;

			bool
			operator==(
					const CacheKey &other) const
			{
				return GPlatesMaths::are_almost_exactly_equal(reconstruction_time, other.reconstruction_time) &&
						crust_layers == other.crust_layers;
			}
		};

		/**
		 * The crust: every visible, active reconstruct layer (its polygons are checked; other
		 * geometries are ignored).
		 */
		std::vector<CrustLayer>
		get_crust_layers() const
		{
			std::vector<CrustLayer> crust_layers;

			const GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();
			for (std::size_t index = 0; index < visual_layers.size(); ++index)
			{
				const boost::shared_ptr<const GPlatesPresentation::VisualLayer> visual_layer =
						visual_layers.visual_layer_at(index).lock();
				if (!visual_layer || !visual_layer->is_visible())
				{
					continue;
				}

				const GPlatesAppLogic::Layer &layer = visual_layer->get_reconstruct_graph_layer();
				if (!layer.is_valid() ||
					!layer.is_active() ||
					layer.get_type() != GPlatesAppLogic::LayerTaskType::RECONSTRUCT)
				{
					continue;
				}

				const boost::optional<GPlatesAppLogic::ReconstructLayerProxy::non_null_ptr_type> proxy =
						layer.get_layer_output<GPlatesAppLogic::ReconstructLayerProxy>();
				if (proxy)
				{
					crust_layers.push_back(CrustLayer{ proxy->get(), visual_layer->get_name() });
				}
			}

			return crust_layers;
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		check(
				GPlatesAppLogic::ApplicationState &application_state,
				const std::vector<CrustLayer> &crust_layers,
				const double &reconstruction_time) const
		{
			std::vector<GPlatesAppLogic::ModelIssue> issues;
			if (crust_layers.empty())
			{
				return issues;
			}

			std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> plates;
			std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> networks;
			get_resolved_topologies(application_state, reconstruction_time, plates, networks);
			if (plates.empty())
			{
				return issues;
			}

			std::vector<std::vector<GPlatesAppLogic::ReconstructedFeatureGeometry::non_null_ptr_type>> crust(
					crust_layers.size());
			for (std::size_t layer_index = 0; layer_index < crust_layers.size(); ++layer_index)
			{
				crust_layers[layer_index].proxy->get_reconstructed_feature_geometries(
						crust[layer_index], reconstruction_time);
			}

			const GPlatesAppLogic::CrustOwnershipSettings settings;
			const std::vector<GPlatesAppLogic::CrustOwnershipProblem> problems =
					GPlatesAppLogic::check_crust_ownership(crust, plates, networks, reconstruction_time, settings);

			for (const GPlatesAppLogic::CrustOwnershipProblem &problem : problems)
			{
				GPlatesAppLogic::ModelIssue issue;
				issue.severity = GPlatesAppLogic::ModelIssue::WARNING;
				issue.category = "Crust";
				const QString polygons = (problem.num_polygons > 1)
						? QObject::tr(", %1 polygons").arg(problem.num_polygons)
						: QString();
				issue.title = QObject::tr("Crust%1 (plate %2%3): %4 km\u00b2 (%5%) on plate %6, which moves %7 cm/yr relative to it")
						.arg(quoted_name(problem.feature_name))
						.arg(problem.crust_plate_id)
						.arg(polygons)
						.arg(rounded(problem.host_fraction * problem.crust_area_km2))
						.arg(percent(problem.host_fraction))
						.arg(problem.host_plate_id)
						.arg(problem.mean_rate_cm_per_yr, 0, 'f', 1);
				issue.detail = QObject::tr(
						"Crust%1 on plate %2: %3 km\u00b2 in %4 polygon(s) of layer \"%5\" "
						"(the largest is feature %6).\n"
						"%7% of it (%8 km\u00b2) is on plate polygons that do not move with it (more than %9 cm/yr "
						"over both 1-Myr stages around %10 Ma); %11% on plate %12%13 (feature %14).\n"
						"%15% is outside every plate polygon, %16% where plate polygons overlap. "
						"%17 sample points (about one per %18 km\u00b2).")
						.arg(quoted_name(problem.feature_name))
						.arg(problem.crust_plate_id)
						.arg(rounded(problem.crust_area_km2))
						.arg(problem.num_polygons)
						.arg(crust_layers[problem.crust_layer_index].name)
						.arg(problem.feature_id)
						.arg(percent(problem.wrong_fraction))
						.arg(rounded(problem.wrong_area_km2))
						.arg(settings.rate_threshold_cm_per_yr)
						.arg(reconstruction_time)
						.arg(percent(problem.host_fraction))
						.arg(problem.host_plate_id)
						.arg(quoted_name(problem.host_feature_name))
						.arg(problem.host_feature_id)
						.arg(percent(problem.gap_fraction))
						.arg(percent(problem.overlap_fraction))
						.arg(problem.num_samples)
						.arg(settings.sample_cell_area_km2);
				issue.time = reconstruction_time;
				set_location(issue, problem.location);
				if (!problem.feature_id.isEmpty())
				{
					issue.feature_id = problem.feature_id;
				}
				issue.plate_id = problem.crust_plate_id;
				issue.magnitude = problem.wrong_area_km2;
				issue.magnitude_unit = QString("km²");
				issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(problem.polygon);
				issue.geometry_is_reconstructed = true;
				issues.push_back(issue);
			}

			return issues;
		}

		GPlatesPresentation::ViewState &d_view_state;
		PerReconstructionCache<CacheKey> d_cache;
	};


	/**
	 * Kinematic rule violations (the Kinematic Consistency colouring's rules).
	 */
	class KinematicsIssueProvider :
			public GPlatesAppLogic::ModelIssueProvider
	{
	public:

		explicit
		KinematicsIssueProvider(
				GPlatesPresentation::ViewState &view_state) :
			d_view_state(view_state)
		{  }

		QString
		name() const override
		{
			return QObject::tr("Kinematics");
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		collect_issues(
				GPlatesAppLogic::ApplicationState &application_state,
				double reconstruction_time) override
		{
			const GPlatesAppLogic::KinematicRuleSettings settings = get_rule_settings();

			// Cached (and shared with the colouring) per reconstruction, time and rules.
			const boost::shared_ptr<const GPlatesAppLogic::KinematicViolationResult> result =
					GPlatesAppLogic::get_kinematic_violations(application_state, settings, reconstruction_time);

			std::vector<GPlatesAppLogic::ModelIssue> issues;
			add_issues(issues, *result, reconstruction_time);
			return issues;
		}

		std::vector<GPlatesAppLogic::ModelIssue>
		collect_issues_over_time_range(
				GPlatesAppLogic::ApplicationState &application_state,
				double begin_time,
				double end_time,
				double time_step) override
		{
			std::vector<GPlatesAppLogic::ModelIssue> issues;
			if (!(time_step > 0.0))
			{
				return issues;
			}

			const GPlatesAppLogic::KinematicRuleSettings settings = get_rule_settings();
			const double older_time = (std::max)(begin_time, end_time);
			const double younger_time = (std::min)(begin_time, end_time);
			for (double time = older_time; time >= younger_time - 1e-9; time -= time_step)
			{
				// Not through the cache (it holds only a few times, for the colouring).
				const GPlatesAppLogic::KinematicViolationResult result =
						GPlatesAppLogic::detect_kinematic_violations(application_state, settings, time);
				add_issues(issues, result, time);
			}
			return issues;
		}

		bool
		supports_time_range_scan() const override
		{
			return true;
		}

	private:

		/**
		 * The rules of the Kinematic Consistency style of the first visible layer that uses one
		 * (so the panel agrees with the colouring), otherwise the Default style's (convergence only).
		 */
		GPlatesAppLogic::KinematicRuleSettings
		get_rule_settings() const
		{
			const GPlatesPresentation::VisualLayers &visual_layers = d_view_state.get_visual_layers();
			for (std::size_t index = 0; index < visual_layers.size(); ++index)
			{
				const boost::shared_ptr<const GPlatesPresentation::VisualLayer> visual_layer =
						visual_layers.visual_layer_at(index).lock();
				if (!visual_layer || !visual_layer->is_visible())
				{
					continue;
				}

				const GPlatesGui::KinematicConsistencyStyleAdapter *style =
						dynamic_cast<const GPlatesGui::KinematicConsistencyStyleAdapter *>(
								visual_layer->get_visual_layer_params()->style_adapter());
				if (style)
				{
					return style->get_rule_settings();
				}
			}

			return GPlatesAppLogic::KinematicRuleSettings();
		}

		static
		void
		add_issues(
				std::vector<GPlatesAppLogic::ModelIssue> &issues,
				const GPlatesAppLogic::KinematicViolationResult &result,
				const double &reconstruction_time)
		{
			using namespace GPlatesAppLogic;

			for (const KinematicViolation &violation : result.violations)
			{
				ModelIssue issue;
				issue.category = "Kinematics";
				issue.time = reconstruction_time;
				set_location(issue, violation.location);
				if (!violation.feature_id.isEmpty())
				{
					issue.feature_id = violation.feature_id;
				}
				issue.plate_id = violation.plate_id;
				issue.magnitude = violation.magnitude;
				issue.geometry = violation.geometry;
				issue.geometry_is_reconstructed = true;

				const QString name = quoted_name(violation.feature_name);
				const QString plates = QString("%1 / %2")
						.arg(plate_text(violation.plate_id))
						.arg(plate_text(violation.other_plate_id));

				switch (violation.type)
				{
				case CONVERGENT_VIOLATION:
					issue.severity = ModelIssue::WARNING;
					issue.title = QObject::tr("Convergent boundary%1 (plates %2) is diverging at %3 cm/yr")
							.arg(name).arg(plates).arg(violation.magnitude, 0, 'f', 1);
					issue.magnitude_unit = "cm/yr";
					break;

				case DIVERGENT_VIOLATION:
					issue.severity = ModelIssue::WARNING;
					issue.title = QObject::tr("Divergent boundary%1 (plates %2) is converging at %3 cm/yr")
							.arg(name).arg(plates).arg(violation.magnitude, 0, 'f', 1);
					issue.magnitude_unit = "cm/yr";
					break;

				case ABSOLUTE_FLOW_VIOLATION:
					issue.severity = ModelIssue::WARNING;
					issue.title = (violation.value < 0.0)
							? QObject::tr("Subducting plate %1 moves away from trench%2 at %3 cm/yr (anchor frame)")
									.arg(plate_text(violation.plate_id)).arg(name).arg(-violation.value, 0, 'f', 1)
							: QObject::tr("Subducting plate %1 moves towards trench%2 at only %3 cm/yr (anchor frame, minimum %4)")
									.arg(plate_text(violation.plate_id)).arg(name)
									.arg(violation.value, 0, 'f', 1).arg(violation.limit);
					issue.magnitude_unit = "cm/yr";
					break;

				case PLATE_SPEED_VIOLATION:
					issue.severity = ModelIssue::WARNING;
					issue.title = QObject::tr("Plate %1%2 moves %3 cm/yr (limit %4, anchor frame)")
							.arg(plate_text(violation.plate_id)).arg(name)
							.arg(violation.value, 0, 'f', 1).arg(violation.limit);
					issue.magnitude_unit = "cm/yr";
					break;

				case RIDGE_OBLIQUITY_VIOLATION:
					issue.severity = ModelIssue::INFO;
					issue.title = QObject::tr("Ridge%1 (plates %2) spreads %3° oblique to its normal (limit %4°)")
							.arg(name).arg(plates).arg(violation.value, 0, 'f', 0).arg(violation.limit);
					issue.magnitude_unit = QString("°");
					break;

				case TRANSFORM_VIOLATION:
					issue.severity = ModelIssue::INFO;
					issue.title = QObject::tr("Transform%1 (plates %2) is %3° off the relative motion (limit %4°)")
							.arg(name).arg(plates).arg(violation.value, 0, 'f', 0).arg(violation.limit);
					issue.magnitude_unit = QString("°");
					break;

				default:
					continue;
				}

				issue.detail = (violation.type == PLATE_SPEED_VIOLATION)
						? QObject::tr("%1. Fastest point of the plate polygon (feature %2) shown.")
								.arg(get_kinematic_violation_type_name(violation.type))
								.arg(violation.feature_id)
						: QObject::tr("%1. %2 of %3 samples along this boundary section (about 1 per %4 km) "
								"break the rule; the worst is shown. Feature %5.")
								.arg(get_kinematic_violation_type_name(violation.type))
								.arg(violation.num_violating_samples)
								.arg(violation.num_samples)
								.arg((violation.type == CONVERGENT_VIOLATION || violation.type == DIVERGENT_VIOLATION)
										? 1100 : 110)
								.arg(violation.feature_id);

				issues.push_back(issue);
			}
		}

		GPlatesPresentation::ViewState &d_view_state;
	};
}


void
GPlatesGui::register_model_check_issue_providers(
		GPlatesPresentation::ViewState &view_state)
{
	GPlatesAppLogic::ModelIssueRegistry &registry = GPlatesAppLogic::ModelIssueRegistry::instance();

	registry.register_provider(std::make_shared<CrustOwnershipIssueProvider>(view_state));
	registry.register_provider(std::make_shared<KinematicsIssueProvider>(view_state));

	// Layer visibility (which crust is checked) and draw styles (which kinematic rules) do not
	// reconstruct, so tell the Problems panel to re-collect.
	QObject::connect(
			&view_state.get_visual_layers(),
			&GPlatesPresentation::VisualLayers::changed,
			&registry,
			[&registry]() { registry.invalidate_issues(); });
}
