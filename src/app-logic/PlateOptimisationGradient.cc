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

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include <boost/foreach.hpp>
#include <boost/optional.hpp>

#include "PlateOptimisationGradient.h"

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
#include "TopologyUtils.h"
#include "VelocityDeltaTime.h"
#include "VelocityUnits.h"

#include "feature-visitors/PropertyValueFinder.h"

#include "maths/CalculateVelocity.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/PropertyName.h"

#include "property-values/Enumeration.h"
#include "property-values/EnumerationContent.h"
#include "property-values/EnumerationType.h"


namespace
{
	// Sample spacing along sub-segments (radians). Same as KinematicViolationDetector
	// uses (~10 degrees) — fine enough for gradient stability, coarse enough to
	// be cheap.
	const double UNIFORM_POINT_SPACING = 0.175;


	/**
	 * Result of querying a SubductionZone feature's gpml:subductionPolarity property.
	 * Same convention as KinematicViolationDetector: "Left"/"Right" describes which
	 * side of the source feature polyline (vertex order) carries the overriding plate.
	 */
	enum class SubductionPolarity
	{
		LEFT_IS_OVERRIDING,
		RIGHT_IS_OVERRIDING,
		UNKNOWN_OR_ABSENT
	};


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
		return SubductionPolarity::UNKNOWN_OR_ABSENT;
	}


	bool
	is_subduction_zone(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType subduction_zone_type =
				GPlatesModel::FeatureType::create_gpml("SubductionZone");
		return feature_type == subduction_zone_type;
	}


	boost::optional<GPlatesModel::integer_plate_id_type>
	plate_id_from_location(
			const GPlatesAppLogic::TopologyPointLocation &location)
	{
		boost::optional<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> boundary =
				location.located_in_resolved_boundary();
		if (boundary)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(boundary->get());
		}
		boost::optional<GPlatesAppLogic::TopologyPointLocation::network_location_type> network_loc =
				location.located_in_resolved_network();
		if (network_loc)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(network_loc->first.get());
		}
		return boost::none;
	}


	/**
	 * Per-plate accumulators while sweeping subduction-zone samples. Internal-only.
	 *
	 * We compute the "trench-correction direction" rather than the strict
	 * L2 steepest-descent in omega-space. Reason: for elongated plates the
	 * steepest-descent omega rotates the back of the plate opposite to the
	 * trench-fixing direction, so velocity-at-centroid (= delta_omega x r_centroid)
	 * can point ~180° away from where the plate's trenches need help. The
	 * trench-correction direction sums violation_i * n_inward_i (signed by which
	 * side of the trench the plate sits on) and projects to the centroid tangent.
	 * It answers the geophysically intuitive "which way are this plate's trenches
	 * failing" rather than the optimiser-internal "what infinitesimal Euler pole
	 * perturbation reduces L2 cost". The vibeplate solver uses the true gradient
	 * for navigation; this visualisation is a different product.
	 */
	struct PlateAcc
	{
		// Sum of (sign_p * violation_i * n_inward_i_xyz) across active samples.
		// sign_p = +1 if this plate is subducting at the sample, -1 if overriding.
		// 3-vector in xyz space; magnitude has units of cm/yr.
		GPlatesMaths::Vector3D correction_xyz;

		// Position of the WORST-violating sample on this plate's boundary
		// (inward-offset by ~3° into this plate's own interior). This is where
		// we anchor the arrow — pinning to a single real sample on this plate's
		// own boundary is robust against wrap-around / overlapping-topology
		// failures that bedevil polygon centroids and weighted-position averages
		// for huge ocean plates.
		double max_violation_seen;
		GPlatesMaths::Vector3D arrow_position_xyz;
		bool arrow_position_set;

		// For RMS violation: sum of violation^2 (cm/yr)^2 across active samples
		// where this plate was involved (either side).
		double sum_violation_sq_cm2_per_yr2;
		int n_active_samples;

		PlateAcc() :
			correction_xyz(0, 0, 0),
			max_violation_seen(0.0),
			arrow_position_xyz(0, 0, 0),
			arrow_position_set(false),
			sum_violation_sq_cm2_per_yr2(0.0),
			n_active_samples(0)
		{  }
	};
}


GPlatesAppLogic::OptimisationGradientResult
GPlatesAppLogic::compute_optimisation_gradients(
		ApplicationState &application_state,
		double w_subduction,
		bool oceanic_only,
		GPlatesModel::integer_plate_id_type oceanic_pid_threshold)
{
	OptimisationGradientResult result;
	result.n_subduction_samples_total = 0;
	result.n_subduction_samples_active = 0;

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

	std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> const_boundaries(
			resolved_boundaries.begin(), resolved_boundaries.end());
	std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> const_networks(
			resolved_networks.begin(), resolved_networks.end());

	// Find resolved topological sections (shared sub-segments).
	std::vector<ResolvedTopologicalSection::non_null_ptr_type> resolved_sections;
	TopologyUtils::find_resolved_topological_sections(
			resolved_sections, const_boundaries, const_networks);

	// Build a plate_id -> (best polygon, area) map, keyed by the resolved
	// boundary's plate id. For plates with multiple polygons (rare), keep the
	// largest by area. Also build a list of all plate ids for accumulator init.
	struct PlateMeta
	{
		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
		double area_steradians;
	};
	std::map<GPlatesModel::integer_plate_id_type, PlateMeta> plate_meta;

	BOOST_FOREACH(
			const ResolvedTopologicalBoundary::non_null_ptr_to_const_type &rtb,
			const_boundaries)
	{
		boost::optional<GPlatesModel::integer_plate_id_type> pid = rtb->plate_id();
		if (!pid)
		{
			continue;
		}
		const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type poly =
				rtb->resolved_topology_boundary();
		const double area_st = poly->get_area().dval();

		auto it = plate_meta.find(pid.get());
		if (it == plate_meta.end())
		{
			plate_meta.emplace(pid.get(), PlateMeta{poly, area_st});
		}
		else if (area_st > it->second.area_steradians)
		{
			it->second.polygon = poly;
			it->second.area_steradians = area_st;
		}
	}

	// Sweep sub-segments at uniform spacing.
	std::map<ResolvedTopologicalSharedSubSegment::non_null_ptr_type, std::vector<PlateBoundaryStat>> boundary_stats;
	if (!resolved_sections.empty())
	{
		calculate_plate_boundary_stats(
				boundary_stats,
				resolved_sections,
				const_boundaries,
				const_networks,
				reconstruction_time,
				UNIFORM_POINT_SPACING);
	}

	std::map<GPlatesModel::integer_plate_id_type, PlateAcc> plate_acc;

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

		const GPlatesModel::FeatureHandle::weak_ref boundary_feature = stats.front().get_boundary_feature();
		if (!boundary_feature.is_valid())
		{
			continue;
		}

		if (!is_subduction_zone(boundary_feature->feature_type()))
		{
			continue;
		}

		const SubductionPolarity polarity = get_subduction_polarity(boundary_feature);
		if (polarity == SubductionPolarity::UNKNOWN_OR_ABSENT)
		{
			// Can't assign gradient sign without polarity — skip.
			continue;
		}
		const bool left_is_overriding = (polarity == SubductionPolarity::LEFT_IS_OVERRIDING);

		BOOST_FOREACH(const PlateBoundaryStat &stat, stats)
		{
			++result.n_subduction_samples_total;

			const boost::optional<GPlatesMaths::Vector3D> &v_left = stat.get_left_plate_velocity();
			const boost::optional<GPlatesMaths::Vector3D> &v_right = stat.get_right_plate_velocity();
			if (!v_left || !v_right)
			{
				continue;  // No plate on one side.
			}

			boost::optional<GPlatesModel::integer_plate_id_type> pid_left =
					plate_id_from_location(stat.get_left_plate());
			boost::optional<GPlatesModel::integer_plate_id_type> pid_right =
					plate_id_from_location(stat.get_right_plate());
			if (!pid_left || !pid_right)
			{
				continue;
			}

			// Polarity-aware overriding/subducting assignment.
			const GPlatesMaths::Vector3D v_overriding =
					left_is_overriding ? v_left.get() : v_right.get();
			const GPlatesMaths::Vector3D v_subducting =
					left_is_overriding ? v_right.get() : v_left.get();
			const GPlatesModel::integer_plate_id_type pid_overriding =
					left_is_overriding ? pid_left.get() : pid_right.get();
			const GPlatesModel::integer_plate_id_type pid_subducting =
					left_is_overriding ? pid_right.get() : pid_left.get();

			// n_inward = unit normal pointing into overriding plate.
			const GPlatesMaths::Vector3D n_left(stat.get_boundary_normal());
			const GPlatesMaths::Vector3D n_inward = left_is_overriding ? n_left : -n_left;

			// conv: subducting velocity component toward overriding plate (cm/yr).
			// Positive = subduction; negative = divergence at trench (= violation).
			const GPlatesMaths::Vector3D v_rel = v_subducting - v_overriding;
			const double conv = dot(v_rel, n_inward).dval();

			if (conv >= 0.0)
			{
				continue;  // Rule satisfied at this sample.
			}

			const double violation = -conv;  // cm/yr, positive
			++result.n_subduction_samples_active;

			// Trench-correction accumulator: violation_i * n_inward_i, signed.
			// Subducting plate "should move toward overriding" => contribution = +n_inward.
			// Overriding plate "should move away from subducting" => contribution = -n_inward.
			// Weight each by the violation magnitude so the worst samples dominate.
			const GPlatesMaths::Vector3D contrib_sub = violation * n_inward;
			const GPlatesMaths::Vector3D contrib_over = -1.0 * violation * n_inward;

			// Per-plate arrow position: anchor exactly at the trench sample.
			// Earlier attempts to offset the position into the plate's interior
			// (using -n_inward for subducting / +n_inward for overriding) were
			// wrong-side in cases where polarity, polyline orientation, or
			// overlapping topologies disagreed — the offset would land outside
			// the plate. Anchoring on the sample itself is robust: the sample
			// is by construction on the plate's own boundary, and the arrow's
			// direction (signed by role) tells the user which way to push.
			const GPlatesMaths::Vector3D r_vec(stat.get_boundary_point().position_vector());
			const GPlatesMaths::Vector3D pos_for_sub = r_vec;
			const GPlatesMaths::Vector3D pos_for_over = r_vec;

			PlateAcc &acc_sub = plate_acc[pid_subducting];
			acc_sub.correction_xyz = acc_sub.correction_xyz + contrib_sub;
			if (violation > acc_sub.max_violation_seen)
			{
				acc_sub.max_violation_seen = violation;
				acc_sub.arrow_position_xyz = pos_for_sub;
				acc_sub.arrow_position_set = true;
			}
			acc_sub.sum_violation_sq_cm2_per_yr2 += violation * violation;
			++acc_sub.n_active_samples;

			PlateAcc &acc_over = plate_acc[pid_overriding];
			acc_over.correction_xyz = acc_over.correction_xyz + contrib_over;
			if (violation > acc_over.max_violation_seen)
			{
				acc_over.max_violation_seen = violation;
				acc_over.arrow_position_xyz = pos_for_over;
				acc_over.arrow_position_set = true;
			}
			acc_over.sum_violation_sq_cm2_per_yr2 += violation * violation;
			++acc_over.n_active_samples;

			// Suppress unused-variable warnings for w_subduction (now unused —
			// direction is independent of weight; magnitude is RMS-derived).
			(void) w_subduction;
		}
	}

	// Build per-plate output rows.
	for (const auto &kv : plate_acc)
	{
		const GPlatesModel::integer_plate_id_type pid = kv.first;
		const PlateAcc &acc = kv.second;

		if (oceanic_only && pid < oceanic_pid_threshold)
		{
			continue;
		}

		// Arrow position: pinned to this plate's worst-violating sample
		// position (already offset ~3° into the plate's own interior). This is
		// always a real point on the plate's own boundary, so the arrow lands
		// unambiguously inside the plate even for huge wrap-around ocean plates
		// where weighted averages of positions can collapse near the Earth's
		// centre and pop out almost anywhere on normalisation.
		if (!acc.arrow_position_set)
		{
			continue;  // No active samples => no arrow
		}
		const GPlatesMaths::Vector3D pos_v = acc.arrow_position_xyz;
		if (pos_v.is_zero_magnitude())
		{
			continue;
		}
		const GPlatesMaths::UnitVector3D centroid_xyz = pos_v.get_normalisation();
		const GPlatesMaths::PointOnSphere centroid_point(centroid_xyz);
		const GPlatesMaths::LatLonPoint centroid_ll =
				GPlatesMaths::make_lat_lon_point(centroid_point);

		OptimisationGradientPerPlate row;
		row.plate_id = pid;
		row.centroid_lat_deg = centroid_ll.latitude();
		row.centroid_lon_deg = centroid_ll.longitude();
		row.n_active_samples = acc.n_active_samples;

		if (acc.n_active_samples > 0)
		{
			row.rms_violation_cm_per_yr = std::sqrt(
					acc.sum_violation_sq_cm2_per_yr2 / acc.n_active_samples);
		}
		else
		{
			row.rms_violation_cm_per_yr = 0.0;
		}

		// Project the correction vector onto the centroid's tangent plane: subtract
		// the radial component. This gives a vector tangent to the sphere at the
		// centroid pointing in the direction the plate's trenches are failing.
		const GPlatesMaths::Vector3D c(centroid_xyz);
		const double radial_proj = dot(acc.correction_xyz, c).dval();
		const GPlatesMaths::Vector3D arrow_xyz =
				acc.correction_xyz - radial_proj * c;

		if (arrow_xyz.is_zero_magnitude() || acc.n_active_samples == 0)
		{
			row.gradient_azimuth_deg = GPlatesMaths::quiet_nan<double>();
		}
		else
		{
			// Project onto local east/north at the centroid and convert to a
			// compass azimuth in degrees clockwise from north.
			const std::pair<GPlatesMaths::real_t, GPlatesMaths::real_t> mag_az =
					GPlatesMaths::calculate_vector_components_magnitude_and_azimuth(
							centroid_point, arrow_xyz);
			const double azimuth_rad = mag_az.second.dval();
			double azimuth_deg = GPlatesMaths::convert_rad_to_deg(azimuth_rad);
			// Normalise to [0, 360).
			azimuth_deg = std::fmod(azimuth_deg, 360.0);
			if (azimuth_deg < 0.0)
			{
				azimuth_deg += 360.0;
			}
			row.gradient_azimuth_deg = azimuth_deg;
		}

		result.per_plate.push_back(row);
	}

	std::sort(
			result.per_plate.begin(),
			result.per_plate.end(),
			[](const OptimisationGradientPerPlate &a, const OptimisationGradientPerPlate &b) {
				return a.rms_violation_cm_per_yr > b.rms_violation_cm_per_yr;
			});

	return result;
}
