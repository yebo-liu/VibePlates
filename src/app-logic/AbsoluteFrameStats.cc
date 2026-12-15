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
#include <map>
#include <vector>
#include <boost/foreach.hpp>
#include <boost/optional.hpp>
#include <QElapsedTimer>

#include "AbsoluteFrameStats.h"

#include "ApplicationState.h"
#include "NetRotationUtils.h"
#include "PlateVelocityUtils.h"
#include "Reconstruction.h"
#include "ReconstructionTreeCreator.h"
#include "ResolvedTopologicalBoundary.h"
#include "RotationUtils.h"
#include "TopologyGeometryResolverLayerProxy.h"
#include "VelocityDeltaTime.h"
#include "VelocityUnits.h"

#include "maths/FiniteRotation.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/UnitQuaternion3D.h"
#include "maths/Vector3D.h"


// Velocity finite-difference interval used for stage rotations. 1 Myr matches the
// PlateBoundaryStats default; the user picked "follow the session velocity" and the
// session has no global setting, so this is the de-facto default everywhere else.
const double GPlatesAppLogic::ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME = 1.0;
const GPlatesAppLogic::VelocityDeltaTime::Type GPlatesAppLogic::ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME_TYPE =
		GPlatesAppLogic::VelocityDeltaTime::T_PLUS_DELTA_T_TO_T;


namespace
{
	const double VELOCITY_DELTA_TIME = GPlatesAppLogic::ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME;
	const GPlatesAppLogic::VelocityDeltaTime::Type VELOCITY_DELTA_TIME_TYPE =
			GPlatesAppLogic::ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME_TYPE;

	// Lat/lon grid resolution: 90 samples along each meridian gives a 90 x 180 = 16,200
	// point grid (= 2 degree spacing). Coarse enough to update in well under 100 ms on a
	// typical Phanerozoic model, fine enough that NR converges to ~3 dp and the surface
	// RMS is dominated by the velocity field, not by the sampling pattern.
	const unsigned int NUM_SAMPLES_ALONG_MERIDIAN = 90;
}


GPlatesMaths::FiniteRotation
GPlatesAppLogic::calculate_plate_stage_rotation(
		const ReconstructionTreeCreator &reconstruction_tree_creator,
		GPlatesModel::integer_plate_id_type plate_id,
		GPlatesModel::integer_plate_id_type anchor_plate_id,
		const double &reconstruction_time,
		const double &velocity_delta_time,
		VelocityDeltaTime::Type velocity_delta_time_type)
{
	// Same as NetRotationUtils::NetRotationCalculator::get_resolved_boundary_stage_pole().
	const auto has_rotation_at_time =
			[&](const double &time)
			{
				const ReconstructionTree::non_null_ptr_to_const_type reconstruction_tree =
						reconstruction_tree_creator.get_reconstruction_tree(time);

				return reconstruction_tree->get_composed_absolute_rotation_or_none(plate_id) &&
						reconstruction_tree->get_composed_absolute_rotation_or_none(anchor_plate_id);
			};
	const boost::optional<std::pair<double, double>> time_range =
			VelocityDeltaTime::get_time_range_with_rotations(
					velocity_delta_time_type,
					reconstruction_time,
					velocity_delta_time,
					has_rotation_at_time);
	if (!time_range)
	{
		return GPlatesMaths::FiniteRotation::create_identity_rotation();
	}

	return RotationUtils::get_stage_pole(
			*reconstruction_tree_creator.get_reconstruction_tree(time_range->first/*older*/),
			*reconstruction_tree_creator.get_reconstruction_tree(time_range->second/*younger*/),
			plate_id,
			anchor_plate_id);
}


GPlatesAppLogic::AbsoluteFrameStatsResult::AbsoluteFrameStatsResult() :
	reconstruction_time(0),
	anchor_plate_id(0),
	net_rotation_deg_per_myr(GPlatesMaths::quiet_nan<double>()),
	surface_velocity_rms_mm_per_yr(GPlatesMaths::quiet_nan<double>()),
	n_resolved_plates(0),
	n_grid_points_in_plate(0),
	compute_seconds(0)
{
}


GPlatesAppLogic::AbsoluteFrameStatsResult
GPlatesAppLogic::compute_absolute_frame_stats(
		ApplicationState &application_state)
{
	// Gather the active topology (geometry resolver) layers.
	// Per spec, networks are NOT included in any of the stats.
	std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> topo_geom_layer_proxies;
	application_state.get_current_reconstruction()
			.get_active_layer_outputs<TopologyGeometryResolverLayerProxy>(topo_geom_layer_proxies);

	return compute_absolute_frame_stats(
			topo_geom_layer_proxies,
			application_state.get_current_reconstruction_time(),
			application_state.get_current_anchored_plate_id());
}


GPlatesAppLogic::AbsoluteFrameStatsResult
GPlatesAppLogic::compute_absolute_frame_stats(
		const std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> &topo_geom_layer_proxies,
		const double &reconstruction_time,
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	QElapsedTimer timer;
	timer.start();

	AbsoluteFrameStatsResult result;
	result.reconstruction_time = reconstruction_time;
	result.anchor_plate_id = anchor_plate_id;

	std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> resolved_boundaries;
	BOOST_FOREACH(
			const TopologyGeometryResolverLayerProxy::non_null_ptr_type &proxy,
			topo_geom_layer_proxies)
	{
		proxy->get_resolved_topological_boundaries(resolved_boundaries, reconstruction_time);
	}

	if (resolved_boundaries.empty())
	{
		result.compute_seconds = 1e-3 * timer.elapsed();
		return result;
	}

	std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> const_boundaries(
			resolved_boundaries.begin(), resolved_boundaries.end());

	result.n_resolved_plates = static_cast<int>(const_boundaries.size());

	//
	// Trench migration, spreading rate and trench/ridge lengths (samples along the plate boundaries).
	//
	result.boundary = calculate_frame_boundary_stats(
			const_boundaries,
			reconstruction_time,
			VELOCITY_DELTA_TIME,
			VELOCITY_DELTA_TIME_TYPE);

	//
	// Net rotation: delegate to NetRotationCalculator (already battle-tested).
	// Pass an empty network sequence so only rigid plate polygons contribute.
	//
	const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> empty_networks;
	const NetRotationUtils::NetRotationCalculator nr_calc(
			const_boundaries,
			empty_networks,
			reconstruction_time,
			VELOCITY_DELTA_TIME,
			VELOCITY_DELTA_TIME_TYPE,
			NUM_SAMPLES_ALONG_MERIDIAN,
			anchor_plate_id);

	const GPlatesMaths::Vector3D nr_rate_vec =
			nr_calc.get_total_net_rotation().get_net_rotation_rate_vector();
	// Magnitude is in radians/Myr; convert to degrees/Myr.
	const double nr_rad_per_myr = nr_rate_vec.is_zero_magnitude()
			? 0.0
			: nr_rate_vec.magnitude().dval();
	result.net_rotation_deg_per_myr = GPlatesMaths::convert_rad_to_deg(nr_rad_per_myr);

	//
	// Surface RMS velocity: walk the same lat/lon grid, find the owning resolved
	// plate via point-in-polygon, accumulate (|v|^2 * dA) and total dA. RMS is
	// sqrt(sum / total). Cells outside any resolved boundary are skipped.
	//
	// Per-plate stage rotations are cached so each plate's pole is computed once
	// across the whole grid sweep.
	//
	std::map<GPlatesModel::integer_plate_id_type, GPlatesMaths::FiniteRotation> stage_pole_cache;

	double sum_v2_dA = 0.0;          // (cm/yr)^2 * steradians
	double sum_dA = 0.0;             // steradians
	int n_in_plate = 0;

	// Per-plate accumulators (keyed by plate id; if a polygon has no plate id we
	// store under id 0 — same fallback NetRotationCalculator uses).
	struct PlateAcc
	{
		double sum_v2_dA = 0.0;
		double sum_dA = 0.0;
		int n = 0;
	};
	std::map<GPlatesModel::integer_plate_id_type, PlateAcc> per_plate_acc;

	const unsigned int num_along_parallel = 2 * NUM_SAMPLES_ALONG_MERIDIAN;
	const double delta_in_degrees = 180.0 / NUM_SAMPLES_ALONG_MERIDIAN;
	const double delta_in_radians = GPlatesMaths::convert_deg_to_rad(delta_in_degrees);

	for (unsigned int lat_i = 0; lat_i < NUM_SAMPLES_ALONG_MERIDIAN; ++lat_i)
	{
		const double latitude = -90.0 + (lat_i + 0.5) * delta_in_degrees;

		for (unsigned int lon_i = 0; lon_i < num_along_parallel; ++lon_i)
		{
			const double longitude = -180.0 + (lon_i + 0.5) * delta_in_degrees;

			const GPlatesMaths::PointOnSphere position =
					GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(latitude, longitude));

			const double cell_area_steradians =
					NetRotationUtils::NetRotationAccumulator::calc_lat_lon_point_sample_area_steradians(
							position, delta_in_radians);

			// Find the resolved plate containing this point (first match wins, same as
			// NetRotationCalculator's loop).
			boost::optional<GPlatesMaths::FiniteRotation> stage_pole;
			GPlatesModel::integer_plate_id_type owning_plate_id = 0;
			bool found_plate = false;
			for (const auto &boundary_ptr : const_boundaries)
			{
				if (boundary_ptr->resolved_topology_boundary()->is_point_in_polygon(
						position,
						GPlatesMaths::PolygonOnSphere::HIGH_SPEED_HIGH_SETUP_HIGH_MEMORY_USAGE))
				{
					// Resolve plate id (fall back to 0 / spin axis if missing — matches NetRotationCalculator).
					boost::optional<GPlatesModel::integer_plate_id_type> plate_id =
							boundary_ptr->plate_id();
					if (!plate_id)
					{
						plate_id = 0;
					}
					owning_plate_id = plate_id.get();

					auto cache_it = stage_pole_cache.find(owning_plate_id);
					if (cache_it == stage_pole_cache.end())
					{
						stage_pole = calculate_plate_stage_rotation(
								boundary_ptr->get_reconstruction_tree_creator(),
								owning_plate_id,
								anchor_plate_id,
								reconstruction_time,
								VELOCITY_DELTA_TIME,
								VELOCITY_DELTA_TIME_TYPE);
						stage_pole_cache.insert(std::make_pair(owning_plate_id, stage_pole.get()));
					}
					else
					{
						stage_pole = cache_it->second;
					}

					found_plate = true;
					break;
				}
			}

			if (!found_plate)
			{
				continue;  // Cell falls outside every resolved plate.
			}

			// Velocity at this point in cm/yr.
			const GPlatesMaths::Vector3D velocity = PlateVelocityUtils::calculate_velocity_vector(
					position,
					stage_pole.get(),
					VELOCITY_DELTA_TIME,
					VelocityUnits::CMS_PER_YR);

			const double v2 = velocity.is_zero_magnitude() ? 0.0 : velocity.magSqrd().dval();

			sum_v2_dA += v2 * cell_area_steradians;
			sum_dA += cell_area_steradians;
			++n_in_plate;

			// Per-plate accumulators.
			PlateAcc &acc = per_plate_acc[owning_plate_id];
			acc.sum_v2_dA += v2 * cell_area_steradians;
			acc.sum_dA += cell_area_steradians;
			++acc.n;
		}
	}

	if (sum_dA > 0.0)
	{
		const double rms_cm_per_yr = std::sqrt(sum_v2_dA / sum_dA);
		// 1 cm/yr = 10 mm/yr.
		result.surface_velocity_rms_mm_per_yr = 10.0 * rms_cm_per_yr;
	}
	result.n_grid_points_in_plate = n_in_plate;

	//
	// Build per-plate breakdown. For each plate that contributed at least one
	// grid sample, compute its area fraction, its own |omega| (from its cached
	// stage rotation), its in-plate RMS velocity, and its share of the global
	// RMS-squared integral. Sort by share descending.
	//
	for (const auto &kv : per_plate_acc)
	{
		const GPlatesModel::integer_plate_id_type pid = kv.first;
		const PlateAcc &acc = kv.second;

		PerPlateContribution row;
		row.plate_id = pid;
		row.area_fraction = (sum_dA > 0.0) ? (acc.sum_dA / sum_dA) : 0.0;
		row.surface_velocity_rms_mm_per_yr = (acc.sum_dA > 0.0)
				? 10.0 * std::sqrt(acc.sum_v2_dA / acc.sum_dA)
				: 0.0;
		row.rms_squared_share = (sum_v2_dA > 0.0)
				? (acc.sum_v2_dA / sum_v2_dA)
				: 0.0;

		// Plate's own angular velocity magnitude in deg/Myr.
		auto pole_it = stage_pole_cache.find(pid);
		if (pole_it != stage_pole_cache.end())
		{
			const GPlatesMaths::FiniteRotation &pole = pole_it->second;
			if (GPlatesMaths::represents_identity_rotation(pole.unit_quat()))
			{
				row.angular_velocity_deg_per_myr = 0.0;
			}
			else
			{
				const GPlatesMaths::UnitQuaternion3D::RotationParams params =
						pole.unit_quat().get_rotation_params(boost::none);
				// |angle| in radians over VELOCITY_DELTA_TIME Myr -> rad/Myr -> deg/Myr.
				const double abs_angle_rad = std::abs(params.angle.dval());
				row.angular_velocity_deg_per_myr =
						GPlatesMaths::convert_rad_to_deg(abs_angle_rad / VELOCITY_DELTA_TIME);
			}
		}
		else
		{
			row.angular_velocity_deg_per_myr = 0.0;
		}

		result.per_plate.push_back(row);
	}

	std::sort(
			result.per_plate.begin(),
			result.per_plate.end(),
			[](const PerPlateContribution &a, const PerPlateContribution &b) {
				return a.rms_squared_share > b.rms_squared_share;
			});

	result.compute_seconds = 1e-3 * timer.elapsed();

	return result;
}
