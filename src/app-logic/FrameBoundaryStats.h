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

#ifndef GPLATES_APP_LOGIC_FRAMEBOUNDARYSTATS_H
#define GPLATES_APP_LOGIC_FRAMEBOUNDARYSTATS_H

#include <vector>

#include "ResolvedTopologicalBoundary.h"
#include "VelocityDeltaTime.h"


namespace GPlatesAppLogic
{
	/**
	 * Global trench and ridge statistics at one reconstruction time (the plate-boundary part of
	 * the Absolute Frame Stats panel).
	 *
	 * Definitions (they follow gplately 2.0's tessellate_subduction_zones / tessellate_mid_ocean_ridges,
	 * which use the same plate boundary statistics):
	 *
	 * - Samples: uniformly spaced points (FRAME_BOUNDARY_SAMPLE_SPACING_RADIANS, first point at the start
	 *   of each shared sub-segment) along the shared sub-segments of the resolved plate polygons
	 *   (rigid plates only - networks are not used). Each sample stands for its boundary length,
	 *   and all averages are weighted by that length.
	 *
	 * - Trenches: sections whose feature is a gpml:SubductionZone with gpml:subductionPolarity
	 *   "Left" or "Right" (relative to the section feature, as in gplately/ptt), and with a plate
	 *   on the subducting side. The trench-orthogonal absolute migration is
	 *       TM = -(v_trench . n_over)
	 *   where v_trench is the velocity of the trench line itself (its own plate ID, session anchor)
	 *   and n_over is the boundary normal pointing to the overriding plate.
	 *   **TM > 0 = trench retreat** (moving away from the overriding plate, towards the subducting
	 *   plate); TM < 0 = trench advance. This is ptt's signed trench velocity projected on the normal.
	 *
	 * - Ridges: sections whose feature is a gpml:MidOceanRidge, with plates on both sides.
	 *   Spreading rate = |v_right - v_left| (full rate). Samples where the spreading direction
	 *   deviates more than 70 degrees from the ridge normal (transform-like) or with no spreading
	 *   are dropped - gplately's default transform filter.
	 *
	 * - Lengths: total boundary length of the accepted samples, times Earth's mean radius.
	 *
	 * Values that cannot be computed (no samples) are NaN; the sample counts are then zero.
	 */
	struct FrameBoundaryStatsResult
	{
		FrameBoundaryStatsResult();

		// Length-weighted mean of |TM| (cm/yr).
		double trench_migration_mean_abs_cm_per_yr;
		// Length-weighted mean of the signed TM (cm/yr), positive = retreat.
		double trench_migration_mean_cm_per_yr;
		// Length-weighted standard deviation of the signed TM (cm/yr).
		double trench_migration_std_cm_per_yr;
		// Total length of the sampled subduction zones (km).
		double subduction_length_km;
		int num_trench_samples;

		// Length-weighted median full spreading rate (cm/yr).
		double spreading_rate_median_cm_per_yr;
		// Total length of the sampled (non-transform) ridges (km).
		double ridge_length_km;
		int num_ridge_samples;
	};


	//! Spacing of the sample points along trenches and ridges: 0.5 degrees (~56 km), as ptt/the user's scripts.
	extern const double FRAME_BOUNDARY_SAMPLE_SPACING_RADIANS;

	//! Ridge samples whose spreading direction deviates more than this from the ridge normal are transforms.
	extern const double FRAME_BOUNDARY_TRANSFORM_DEVIATION_RADIANS;


	/**
	 * Calculate the trench and ridge statistics from the resolved plate polygons
	 * @a resolved_topological_boundaries (all resolved at @a reconstruction_time, in the anchor frame
	 * whose velocities are wanted).
	 */
	FrameBoundaryStatsResult
	calculate_frame_boundary_stats(
			const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_topological_boundaries,
			const double &reconstruction_time,
			const double &velocity_delta_time,
			VelocityDeltaTime::Type velocity_delta_time_type);
}

#endif // GPLATES_APP_LOGIC_FRAMEBOUNDARYSTATS_H
