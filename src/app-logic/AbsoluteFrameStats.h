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

#ifndef GPLATES_APP_LOGIC_ABSOLUTEFRAMESTATS_H
#define GPLATES_APP_LOGIC_ABSOLUTEFRAMESTATS_H

#include <vector>

#include "FrameBoundaryStats.h"
#include "VelocityDeltaTime.h"

#include "maths/FiniteRotation.h"

#include "model/types.h"

#include "utils/non_null_intrusive_ptr.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
	class ReconstructionTreeCreator;
	class TopologyGeometryResolverLayerProxy;


	/**
	 * Stage rotation of @a plate_id (relative to @a anchor_plate_id) for a velocity at
	 * @a reconstruction_time, with the time range moved where the plate (or anchor) has no
	 * rotation at one end of it - as upstream's net rotation and plate velocities do
	 * (VelocityDeltaTime::get_time_range_with_rotations). Without the move, at a plate's oldest
	 * rotation the missing older rotation counts as the identity and the "stage" rotation becomes
	 * the plate's whole total rotation.
	 *
	 * Returns the identity rotation if there is no such range.
	 */
	GPlatesMaths::FiniteRotation
	calculate_plate_stage_rotation(
			const ReconstructionTreeCreator &reconstruction_tree_creator,
			GPlatesModel::integer_plate_id_type plate_id,
			GPlatesModel::integer_plate_id_type anchor_plate_id,
			const double &reconstruction_time,
			const double &velocity_delta_time,
			VelocityDeltaTime::Type velocity_delta_time_type);

	/**
	 * Per-plate breakdown of how each resolved plate contributes to the global
	 * net-rotation moment and surface-velocity RMS integrals. Useful for spotting
	 * which plate is driving an out-of-band global metric.
	 */
	struct PerPlateContribution
	{
		GPlatesModel::integer_plate_id_type plate_id;

		// Plate area as a fraction of the total resolved-plate area on this globe (0-1).
		double area_fraction;

		// Magnitude of this plate's own stage-rotation rate vector (deg/Myr).
		// This is the plate's |omega|, NOT its contribution to the NR moment.
		double angular_velocity_deg_per_myr;

		// RMS speed of this plate's surface motion (mm/yr), evaluated on the same
		// lat/lon grid used for the global integral.
		double surface_velocity_rms_mm_per_yr;

		// This plate's share of the global RMS-squared integral (0-1):
		//   nr_share = (A_p * <|v|^2>_p) / sum_p (A_p * <|v|^2>_p)
		// Sorting plates by this value descending highlights who dominates the
		// surface RMS (and therefore who is most worth investigating).
		double rms_squared_share;
	};


	/**
	 * Global absolute-frame and surface-kinematic statistics evaluated at a single
	 * reconstruction time. Used to give the user immediate, in-GUI feedback on
	 * whether their plate model edits are pushing model-wide diagnostics in or
	 * out of band.
	 *
	 * Net rotation, RMS velocity and the per-plate breakdown come from a lat/lon grid over the
	 * resolved plate polygons; the trench and ridge statistics (@a boundary) come from samples
	 * along the plate boundaries (see FrameBoundaryStats.h for their definitions).
	 *
	 * Fields that could not be computed are NaN.
	 */
	struct AbsoluteFrameStatsResult
	{
		AbsoluteFrameStatsResult();

		// The reconstruction time and anchor plate the stats were computed at.
		double reconstruction_time;
		GPlatesModel::integer_plate_id_type anchor_plate_id;

		// Net rotation magnitude (deg / Myr). Area-weighted mean angular velocity
		// of the lithosphere at the current anchor frame.
		double net_rotation_deg_per_myr;

		// Area-weighted RMS speed of the lithosphere (mm / yr) over all resolved
		// rigid plate polygons. Cells outside any resolved boundary are skipped
		// (consistent with pygplates.calculate_velocities).
		double surface_velocity_rms_mm_per_yr;

		// Trench migration, spreading rate and trench/ridge lengths.
		FrameBoundaryStatsResult boundary;

		// --- Diagnostics ---
		int n_resolved_plates;
		int n_grid_points_in_plate;

		// Wall-clock time taken by the computation (seconds).
		double compute_seconds;

		// Per-plate breakdown, sorted by @a rms_squared_share descending.
		// Useful for tracking down which plate is driving global metrics.
		std::vector<PerPlateContribution> per_plate;
	};


	/**
	 * Velocity finite-difference interval (Myr) and type used for all the stats.
	 *
	 * 1 Myr, T_PLUS_DELTA_T_TO_T - the same default used by PlateBoundaryStats (the session has no
	 * global velocity delta-time setting).
	 */
	extern const double ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME;
	extern const VelocityDeltaTime::Type ABSOLUTE_FRAME_STATS_VELOCITY_DELTA_TIME_TYPE;


	/**
	 * Compute the absolute-frame stats at the current reconstruction time.
	 *
	 * Uses the session's anchored plate id and the active topology (geometry resolver) layers.
	 *
	 * No caching is done here; the caller (typically the dock widget) is
	 * responsible for caching per-(time, anchor) and for guarding against
	 * re-entrant calls during the reconstruction cycle.
	 */
	AbsoluteFrameStatsResult
	compute_absolute_frame_stats(
			ApplicationState &application_state);


	/**
	 * Compute the absolute-frame stats at any @a reconstruction_time from the topology layer proxies
	 * @a topology_geometry_layer_proxies (resolved at that time through the proxies, without changing the
	 * application's reconstruction time).
	 *
	 * @a anchor_plate_id must be the anchor the proxies reconstruct with (the session anchor).
	 *
	 * Note: asking a proxy for another time replaces its cached resolved topologies of the current time
	 * (they are re-resolved when next needed).
	 */
	AbsoluteFrameStatsResult
	compute_absolute_frame_stats(
			const std::vector<GPlatesUtils::non_null_intrusive_ptr<TopologyGeometryResolverLayerProxy>> &topology_geometry_layer_proxies,
			const double &reconstruction_time,
			GPlatesModel::integer_plate_id_type anchor_plate_id);
}

#endif // GPLATES_APP_LOGIC_ABSOLUTEFRAMESTATS_H
