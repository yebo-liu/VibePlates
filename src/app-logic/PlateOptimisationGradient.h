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

#ifndef GPLATES_APP_LOGIC_PLATEOPTIMISATIONGRADIENT_H
#define GPLATES_APP_LOGIC_PLATEOPTIMISATIONGRADIENT_H

#include <vector>

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * Per-plate diagnostic of how far this plate's motion is from the tectonic
	 * rules' optimum, and the direction in velocity-space that would reduce the
	 * rule violation cost fastest at the plate's centroid.
	 *
	 * Phase 1 implements only Rule 1 (subduction convergence). Other rules will
	 * be folded into the same accumulators in later phases.
	 */
	struct OptimisationGradientPerPlate
	{
		GPlatesModel::integer_plate_id_type plate_id;

		// RMS subduction-velocity violation across the active samples on this
		// plate's boundary sub-segments (cm/yr). Active = sample where the rule
		// is violated (subducting plate diverging from overriding plate). 0 means
		// the plate is currently rule-compliant on every sampled boundary point.
		double rms_violation_cm_per_yr;

		// Number of subduction samples where this plate participated in an
		// active violation (either as subducting or overriding side).
		int n_active_samples;

		// Centroid of (one of) this plate's resolved boundary polygons. If a
		// plate has multiple resolved boundaries, this is the centroid of the
		// largest by area.
		double centroid_lat_deg;
		double centroid_lon_deg;

		// Suggested correction direction at the centroid as a geographer-style
		// azimuth (degrees clockwise from north, range [0, 360)). NaN if there
		// is no active violation (gradient is zero so direction is undefined).
		double gradient_azimuth_deg;
	};


	struct OptimisationGradientResult
	{
		// Per-plate gradient diagnostics, sorted by @a rms_violation_cm_per_yr
		// descending so the worst offender is first.
		std::vector<OptimisationGradientPerPlate> per_plate;

		// Diagnostic counts.
		int n_subduction_samples_total;
		int n_subduction_samples_active;
	};


	/**
	 * Compute the per-plate Rule-1 (subduction convergence) gradient at the
	 * current reconstruction time.
	 *
	 * Cost is C(omega_p) = sum_samples w_subduction * max(0, -conv)^2, where
	 * conv = (v_subducting - v_overriding) . n_inward and n_inward is the
	 * trench normal pointing into the overriding plate (derived from
	 * gpml:subductionPolarity, polarity-aware). The returned per-plate
	 * @a gradient_azimuth_deg is the direction at the plate's centroid of
	 * the velocity perturbation that would reduce C fastest, equivalent to
	 * (-dC/d(omega_p)) x r_centroid projected to the local east-north tangent
	 * plane.
	 *
	 * Sub-segments without a usable @c gpml:subductionPolarity ("Left" or
	 * "Right") are silently skipped — gradient assignment is ambiguous without
	 * polarity. Use the polarity-aware violation detector first to find such
	 * sub-segments if needed.
	 *
	 * If @a oceanic_only is true, the returned per_plate vector is filtered to
	 * plates with id >= @a oceanic_pid_threshold (matches the EarthByte
	 * oceanic-PID convention).
	 *
	 * No caching is done here; the caller (typically the dock widget) is
	 * responsible for caching per-(time, anchor) and for guarding against
	 * re-entrant calls during the reconstruction cycle.
	 */
	OptimisationGradientResult
	compute_optimisation_gradients(
			ApplicationState &application_state,
			double w_subduction = 10.0,
			bool oceanic_only = true,
			GPlatesModel::integer_plate_id_type oceanic_pid_threshold = 900);
}

#endif // GPLATES_APP_LOGIC_PLATEOPTIMISATIONGRADIENT_H
