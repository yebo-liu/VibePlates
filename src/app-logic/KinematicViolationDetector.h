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

#ifndef GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H
#define GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H

#include <set>
#include <boost/optional.hpp>

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * The type of kinematic violation detected at a plate boundary.
	 */
	enum KinematicViolationType
	{
		/** A convergent boundary (subduction zone, orogenic belt) where the plates are actually diverging. */
		CONVERGENT_VIOLATION,

		/** A divergent boundary (mid-ocean ridge, continental rift) where the plates are actually converging. */
		DIVERGENT_VIOLATION
	};


	/**
	 * Detects plates whose kinematic behaviour contradicts their boundary type.
	 *
	 * For example, plates bounded by a SubductionZone that are actually diverging,
	 * or plates bounded by a MidOceanRidge that are actually converging.
	 *
	 * Results are returned as sets of plate IDs that have violations.
	 */
	struct KinematicViolationResult
	{
		/** Plate IDs of plates at convergent boundaries that are actually diverging. */
		std::set<GPlatesModel::integer_plate_id_type> convergent_violation_plate_ids;

		/** Plate IDs of plates at divergent boundaries that are actually converging. */
		std::set<GPlatesModel::integer_plate_id_type> divergent_violation_plate_ids;
	};


	/**
	 * Detect kinematic violations at the current reconstruction time.
	 *
	 * Iterates over all resolved topological boundaries and their shared sub-segments,
	 * checks the feature type of each boundary section, computes convergence velocity,
	 * and identifies plates whose motion contradicts the expected boundary behaviour.
	 */
	KinematicViolationResult
	detect_kinematic_violations(
			ApplicationState &application_state);
}

#endif // GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H
