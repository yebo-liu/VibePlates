/**
 * Copyright (C) 2024 The University of Sydney, Australia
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
#include <set>
#include <boost/foreach.hpp>
#include <QDebug>

#include "KinematicViolationDetector.h"

#include "ApplicationState.h"
#include "PlateBoundaryStats.h"
#include "Reconstruction.h"
#include "ReconstructionGeometryUtils.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalNetwork.h"
#include "ResolvedTopologicalSection.h"
#include "ResolvedTopologicalSharedSubSegment.h"
#include "TopologyGeometryResolverLayerProxy.h"
#include "TopologyNetworkResolverLayerProxy.h"
#include "TopologyPointLocation.h"
#include "TopologyUtils.h"

#include "feature-visitors/PropertyValueFinder.h"

#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/PropertyName.h"

#include "property-values/Enumeration.h"
#include "property-values/EnumerationContent.h"
#include "property-values/EnumerationType.h"

#include "utils/UnicodeStringUtils.h"


namespace
{
	/**
	 * When the gpml:subductionPolarity property is missing or "Unknown" on a SubductionZone
	 * sub-segment feature, fall back to the original "left plate is the overriding plate"
	 * convention. This preserves behaviour for legacy topologies that were authored with
	 * that implicit convention. Set to false to skip the check entirely (with a warning)
	 * for sub-segments without an explicit polarity.
	 */
	const bool USE_LEFT_IS_OVERRIDING_FALLBACK = true;


	/**
	 * Boundary feature types whose two adjacent plates are expected to be converging.
	 */
	bool
	is_convergent_boundary_type(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType subduction_zone_type =
				GPlatesModel::FeatureType::create_gpml("SubductionZone");
		static const GPlatesModel::FeatureType orogenic_belt_type =
				GPlatesModel::FeatureType::create_gpml("OrogenicBelt");

		return feature_type == subduction_zone_type ||
				feature_type == orogenic_belt_type;
	}


	/**
	 * Boundary feature types whose two adjacent plates are expected to be diverging.
	 */
	bool
	is_divergent_boundary_type(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType mid_ocean_ridge_type =
				GPlatesModel::FeatureType::create_gpml("MidOceanRidge");
		static const GPlatesModel::FeatureType continental_rift_type =
				GPlatesModel::FeatureType::create_gpml("ContinentalRift");

		return feature_type == mid_ocean_ridge_type ||
				feature_type == continental_rift_type;
	}


	bool
	is_subduction_zone(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType subduction_zone_type =
				GPlatesModel::FeatureType::create_gpml("SubductionZone");
		return feature_type == subduction_zone_type;
	}


	/**
	 * Result of querying a SubductionZone feature's gpml:subductionPolarity property.
	 */
	enum class SubductionPolarity
	{
		LEFT_IS_OVERRIDING,
		RIGHT_IS_OVERRIDING,
		UNKNOWN_OR_ABSENT
	};


	/**
	 * Read the gpml:subductionPolarity property of @a feature.
	 *
	 * Returns @c LEFT_IS_OVERRIDING if polarity is "Left", @c RIGHT_IS_OVERRIDING if "Right",
	 * and @c UNKNOWN_OR_ABSENT if the property is absent, of the wrong type, or set to
	 * "Unknown". The "Left"/"Right" sense is relative to the source feature polyline's
	 * vertex order (the same convention used for n_left in PlateBoundaryStats).
	 */
	SubductionPolarity
	get_subduction_polarity(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesModel::PropertyName subduction_polarity_property_name =
				GPlatesModel::PropertyName::create_gpml("subductionPolarity");

		boost::optional<GPlatesPropertyValues::Enumeration::non_null_ptr_to_const_type> polarity_value =
				GPlatesFeatureVisitors::get_property_value<GPlatesPropertyValues::Enumeration>(
						feature, subduction_polarity_property_name);
		if (!polarity_value)
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesPropertyValues::EnumerationType subduction_polarity_enumeration_type =
				GPlatesPropertyValues::EnumerationType::create_gpml("SubductionPolarityEnumeration");
		if (!subduction_polarity_enumeration_type.is_equal_to(polarity_value.get()->type()))
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesPropertyValues::EnumerationContent left_value("Left");
		static const GPlatesPropertyValues::EnumerationContent right_value("Right");

		if (left_value.is_equal_to(polarity_value.get()->value()))
		{
			return SubductionPolarity::LEFT_IS_OVERRIDING;
		}
		if (right_value.is_equal_to(polarity_value.get()->value()))
		{
			return SubductionPolarity::RIGHT_IS_OVERRIDING;
		}

		// "Unknown" or anything else.
		return SubductionPolarity::UNKNOWN_OR_ABSENT;
	}


	/**
	 * Try to extract a plate ID from a TopologyPointLocation (left or right plate at a boundary point).
	 */
	boost::optional<GPlatesModel::integer_plate_id_type>
	get_plate_id_from_location(
			const GPlatesAppLogic::TopologyPointLocation &location)
	{
		// Check if point is in a resolved boundary (rigid plate).
		boost::optional<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> boundary =
				location.located_in_resolved_boundary();
		if (boundary)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(boundary->get());
		}

		// Check if point is in a resolved network (deforming region).
		boost::optional<GPlatesAppLogic::TopologyPointLocation::network_location_type> network_loc =
				location.located_in_resolved_network();
		if (network_loc)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(
					network_loc->first.get());
		}

		return boost::none;
	}
}


GPlatesAppLogic::KinematicViolationResult
GPlatesAppLogic::detect_kinematic_violations(
		ApplicationState &application_state)
{
	KinematicViolationResult result;

	const double reconstruction_time = application_state.get_current_reconstruction_time();
	const Reconstruction &reconstruction = application_state.get_current_reconstruction();

	// Gather resolved topological boundaries from all active topology layers.
	std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> topo_geom_layer_proxies;
	reconstruction.get_active_layer_outputs<TopologyGeometryResolverLayerProxy>(topo_geom_layer_proxies);

	std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> resolved_boundaries;
	BOOST_FOREACH(
			const TopologyGeometryResolverLayerProxy::non_null_ptr_type &proxy,
			topo_geom_layer_proxies)
	{
		proxy->get_resolved_topological_boundaries(resolved_boundaries, reconstruction_time);
	}

	// Gather resolved topological networks.
	std::vector<TopologyNetworkResolverLayerProxy::non_null_ptr_type> topo_net_layer_proxies;
	reconstruction.get_active_layer_outputs<TopologyNetworkResolverLayerProxy>(topo_net_layer_proxies);

	std::vector<ResolvedTopologicalNetwork::non_null_ptr_type> resolved_networks;
	BOOST_FOREACH(
			const TopologyNetworkResolverLayerProxy::non_null_ptr_type &proxy,
			topo_net_layer_proxies)
	{
		proxy->get_resolved_topological_networks(resolved_networks, reconstruction_time);
	}

	if (resolved_boundaries.empty() && resolved_networks.empty())
	{
		return result;
	}

	// Convert to const pointers for TopologyUtils.
	std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> const_boundaries(
			resolved_boundaries.begin(), resolved_boundaries.end());
	std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> const_networks(
			resolved_networks.begin(), resolved_networks.end());

	// Find resolved topological sections (shared sub-segments between plates).
	std::vector<ResolvedTopologicalSection::non_null_ptr_type> resolved_sections;
	TopologyUtils::find_resolved_topological_sections(
			resolved_sections, const_boundaries, const_networks);

	if (resolved_sections.empty())
	{
		return result;
	}

	// Calculate plate boundary statistics at uniformly-spaced points.
	// Using ~10 degree spacing (0.175 radians) for performance.
	// One violation point per sub-segment is enough to flag a plate.
	static const double UNIFORM_POINT_SPACING = 0.175; // ~10 degrees

	std::map<ResolvedTopologicalSharedSubSegment::non_null_ptr_type, std::vector<PlateBoundaryStat>> boundary_stats;
	calculate_plate_boundary_stats(
			boundary_stats,
			resolved_sections,
			const_boundaries,
			const_networks,
			reconstruction_time,
			UNIFORM_POINT_SPACING);

	// Track features for which we've already emitted a "missing polarity" warning,
	// to avoid spamming the console.
	std::set<GPlatesModel::FeatureId> warned_missing_polarity_features;

	// Iterate over boundary stats and check for kinematic violations.
	typedef std::map<ResolvedTopologicalSharedSubSegment::non_null_ptr_type, std::vector<PlateBoundaryStat>> stats_map_type;

	for (stats_map_type::const_iterator stats_iter = boundary_stats.begin();
		stats_iter != boundary_stats.end();
		++stats_iter)
	{
		const std::vector<PlateBoundaryStat> &stats = stats_iter->second;

		if (stats.empty())
		{
			continue;
		}

		// Get the feature type of the boundary section from the first stat point.
		const GPlatesModel::FeatureHandle::weak_ref boundary_feature = stats.front().get_boundary_feature();
		if (!boundary_feature.is_valid())
		{
			continue;
		}

		const GPlatesModel::FeatureType feature_type = boundary_feature->feature_type();

		const bool expect_convergent = is_convergent_boundary_type(feature_type);
		const bool expect_divergent = is_divergent_boundary_type(feature_type);

		if (!expect_convergent && !expect_divergent)
		{
			continue;
		}

		// For SubductionZone sub-segments, look up gpml:subductionPolarity once per segment
		// to determine which adjacent plate is the overriding one. This makes the check
		// independent of polyline vertex order. Other convergent/divergent feature types
		// (OrogenicBelt, MidOceanRidge, ContinentalRift) don't carry a polarity property
		// and use the polyline-direction-based convergence check.
		const bool use_polarity = expect_convergent && is_subduction_zone(feature_type);
		SubductionPolarity polarity = SubductionPolarity::UNKNOWN_OR_ABSENT;
		if (use_polarity)
		{
			polarity = get_subduction_polarity(boundary_feature);

			if (polarity == SubductionPolarity::UNKNOWN_OR_ABSENT &&
				warned_missing_polarity_features.insert(boundary_feature->feature_id()).second)
			{
				qWarning() << "KinematicViolationDetector: SubductionZone feature has no usable"
						" gpml:subductionPolarity (Left/Right) property; "
						<< (USE_LEFT_IS_OVERRIDING_FALLBACK
								? "falling back to 'left plate is overriding' convention."
								: "skipping kinematic check for this feature.");
				qWarning() << "  feature id ="
						<< GPlatesUtils::make_qstring_from_icu_string(
								boundary_feature->feature_id().get());
			}
		}

		// Check each sampled point along this sub-segment.
		BOOST_FOREACH(const PlateBoundaryStat &stat, stats)
		{
			bool is_violation = false;

			if (use_polarity &&
				(polarity == SubductionPolarity::LEFT_IS_OVERRIDING ||
				 polarity == SubductionPolarity::RIGHT_IS_OVERRIDING))
			{
				// Polarity-aware convergence check.
				//
				//   v_rel       = v_subducting - v_overriding
				//   n_overriding = unit normal pointing into the overriding plate's interior
				//                  (n_left if polarity=Left, -n_left if polarity=Right)
				//   residual    = max(0, -v_rel . n_overriding)
				//
				// residual == 0 means the subducting plate is moving into the overriding plate
				// (genuine convergence) - no violation. residual > 0 means the subducting plate
				// is moving away from the overriding plate (divergence) - flag as violation.
				const boost::optional<GPlatesMaths::Vector3D> &v_left = stat.get_left_plate_velocity();
				const boost::optional<GPlatesMaths::Vector3D> &v_right = stat.get_right_plate_velocity();
				if (!v_left || !v_right)
				{
					// No plate on one side - skip this sample.
					continue;
				}

				const bool left_is_overriding = (polarity == SubductionPolarity::LEFT_IS_OVERRIDING);
				const GPlatesMaths::Vector3D &v_overriding = left_is_overriding ? v_left.get() : v_right.get();
				const GPlatesMaths::Vector3D &v_subducting = left_is_overriding ? v_right.get() : v_left.get();

				const GPlatesMaths::Vector3D n_left(stat.get_boundary_normal());
				const GPlatesMaths::Vector3D n_overriding = left_is_overriding ? n_left : -n_left;

				const GPlatesMaths::Vector3D v_rel = v_subducting - v_overriding;
				const double residual = -dot(v_rel, n_overriding).dval();

				if (residual > 0.0)
				{
					is_violation = true;
				}
			}
			else
			{
				// Polyline-direction-based fallback. Used for:
				//   - non-subduction convergent boundaries (OrogenicBelt)
				//   - all divergent boundaries (MidOceanRidge, ContinentalRift)
				//   - SubductionZones with missing/Unknown polarity, when fallback is enabled
				if (use_polarity && !USE_LEFT_IS_OVERRIDING_FALLBACK)
				{
					// Polarity is missing and fallback is disabled - skip this segment.
					break;
				}

				const double conv_ortho = stat.get_convergence_velocity_orthogonal();
				if (std::isnan(conv_ortho))
				{
					continue;
				}

				if (expect_convergent && conv_ortho < 0)
				{
					is_violation = true;
				}
				else if (expect_divergent && conv_ortho > 0)
				{
					is_violation = true;
				}
			}

			if (is_violation)
			{
				// Get plate IDs from both sides of the boundary and flag them.
				boost::optional<GPlatesModel::integer_plate_id_type> left_plate_id =
						get_plate_id_from_location(stat.get_left_plate());
				boost::optional<GPlatesModel::integer_plate_id_type> right_plate_id =
						get_plate_id_from_location(stat.get_right_plate());

				std::set<GPlatesModel::integer_plate_id_type> &violation_set =
						expect_convergent
								? result.convergent_violation_plate_ids
								: result.divergent_violation_plate_ids;

				if (left_plate_id)
				{
					violation_set.insert(*left_plate_id);
				}
				if (right_plate_id)
				{
					violation_set.insert(*right_plate_id);
				}

				// One violation point is enough to flag this sub-segment's plates.
				break;
			}
		}
	}

	return result;
}
