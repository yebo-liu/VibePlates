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

#ifndef GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H
#define GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H

#include <set>
#include <vector>
#include <boost/optional.hpp>
#include <boost/shared_ptr.hpp>
#include <QString>

#include "maths/GeometryOnSphere.h"
#include "maths/PointOnSphere.h"

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * The type of kinematic violation detected at a plate boundary (or on a plate).
	 *
	 * The order is the colouring priority: a plate with several kinds of violation gets the
	 * colour of the first one in this list.
	 */
	enum KinematicViolationType
	{
		/** A convergent boundary (subduction zone, orogenic belt) where the plates are actually diverging. */
		CONVERGENT_VIOLATION,

		/** A divergent boundary (mid-ocean ridge, continental rift) where the plates are actually converging. */
		DIVERGENT_VIOLATION,

		/**
		 * A subduction zone whose subducting plate does not move towards the trench in the
		 * absolute (anchor plate) frame - "continent runs into stationary ocean".
		 */
		ABSOLUTE_FLOW_VIOLATION,

		/** A plate moving faster than the speed limit somewhere (anchor plate frame). */
		PLATE_SPEED_VIOLATION,

		/** A mid-ocean ridge whose spreading direction is too oblique to the ridge normal. */
		RIDGE_OBLIQUITY_VIOLATION,

		/** A transform fault that is not parallel to the relative plate motion. */
		TRANSFORM_VIOLATION,

		NUM_KINEMATIC_VIOLATION_TYPES
	};


	/**
	 * Which kinematic rules to check, and their thresholds.
	 *
	 * The convergent/divergent checks are always on (they are the original colouring). The others
	 * are the rules of the vibeplate toolkit (vibeplate/CLAUDE.md, vibeplate/rules.py):
	 * RULE 1 ridge orthogonality (+-10 deg), transform parallelism (+-5 deg), the opt-in
	 * absolute-flow subduction hinge (subducting plate must move towards the trench in the
	 * absolute frame) and the 20 cm/yr hard velocity limit.
	 *
	 * Default-constructed, every new rule is off: the original colouring (the "Default" style, and
	 * any saved style or session that has no setting for a rule).
	 */
	struct KinematicRuleSettings
	{
		bool check_ridge_obliquity = false;
		//! Largest allowed angle between the spreading direction and the ridge normal (degrees).
		double ridge_obliquity_limit_degrees = 10.0;

		bool check_transform_parallelism = false;
		//! Largest allowed angle between the relative motion and the transform strike (degrees).
		double transform_parallelism_limit_degrees = 5.0;

		/**
		 * Opt-in, as in vibeplate (only in @a all_rules): it depends on the anchor (absolute) frame,
		 * and trench retreat with a slowly moving subducting plate is common in real models.
		 */
		bool check_absolute_flow = false;
		//! The subducting plate must move towards the trench faster than this (cm/yr, anchor frame).
		double absolute_flow_min_rate_cm_per_yr = 0.0;

		bool check_plate_speed = false;
		//! Largest allowed plate speed (cm/yr, anchor frame).
		double plate_speed_limit_cm_per_yr = 20.0;

		/**
		 * Settings with every new rule switched off - only the original convergent/divergent
		 * checks (the colouring before the new rules were added).
		 */
		static
		KinematicRuleSettings
		convergence_only();

		//! The original checks plus ridge obliquity, transform parallelism and plate speed.
		static
		KinematicRuleSettings
		extended_rules();

		//! Every rule, the absolute-flow check included.
		static
		KinematicRuleSettings
		all_rules();

		bool
		any_boundary_rule() const
		{
			return check_ridge_obliquity || check_transform_parallelism || check_absolute_flow;
		}

		bool
		operator==(
				const KinematicRuleSettings &other) const;

		bool
		operator!=(
				const KinematicRuleSettings &other) const
		{
			return !operator==(other);
		}
	};


	/**
	 * One violation, at the worst sample of a boundary sub-segment (boundary rules) or at the
	 * fastest point of a plate (speed rule).
	 */
	struct KinematicViolation
	{
		KinematicViolationType type;

		//! Where (the worst sample).
		GPlatesMaths::PointOnSphere location = GPlatesMaths::PointOnSphere::north_pole;

		/**
		 * What was measured at @a location:
		 *  - convergent/divergent: convergence rate (cm/yr, negative = diverging),
		 *  - absolute flow: velocity of the subducting plate towards the trench (cm/yr, anchor frame),
		 *  - plate speed: speed (cm/yr, anchor frame),
		 *  - ridge obliquity: angle between spreading direction and ridge normal (degrees),
		 *  - transform: angle between relative motion and transform strike (degrees).
		 */
		double value = 0.0;

		//! The threshold that was passed (same units as @a value).
		double limit = 0.0;

		/**
		 * How bad, for sorting (always >= 0): the wrong-way rate (cm/yr) for convergent/divergent,
		 * the shortfall below the minimum rate (cm/yr) for absolute flow, otherwise @a value.
		 */
		double magnitude = 0.0;

		/**
		 * The plate concerned: the subducting plate (subduction rules), the plate itself (speed),
		 * otherwise the plate on the left of the boundary.
		 */
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;

		//! The plate on the other side of the boundary (boundary rules only).
		boost::optional<GPlatesModel::integer_plate_id_type> other_plate_id;

		//! The boundary feature (boundary rules) or plate polygon feature (speed).
		QString feature_id;
		QString feature_name;

		//! Reconstructed boundary sub-segment (boundary rules) or plate polygon (speed).
		boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> geometry;

		//! Number of samples along the sub-segment that violate the rule, and that were checked.
		unsigned int num_violating_samples = 0;
		unsigned int num_samples = 0;
	};


	/**
	 * Detects plates whose kinematic behaviour contradicts their boundary type.
	 *
	 * For example, plates bounded by a SubductionZone that are actually diverging,
	 * or plates bounded by a MidOceanRidge that are actually converging.
	 *
	 * Results are returned as sets of plate IDs that have violations (per type), plus a list of
	 * the individual violations (for the Problems panel).
	 */
	struct KinematicViolationResult
	{
		/** Plate IDs of plates at convergent boundaries that are actually diverging. */
		std::set<GPlatesModel::integer_plate_id_type> convergent_violation_plate_ids;

		/** Plate IDs of plates at divergent boundaries that are actually converging. */
		std::set<GPlatesModel::integer_plate_id_type> divergent_violation_plate_ids;

		/** Plate IDs of plates with a violation of each type (indexed by KinematicViolationType). */
		std::set<GPlatesModel::integer_plate_id_type> violation_plate_ids[NUM_KINEMATIC_VIOLATION_TYPES];

		/** Every violation found (worst sample per sub-segment, or per plate for speed). */
		std::vector<KinematicViolation> violations;

		/**
		 * The colouring violation type of @a plate_id (the first type in KinematicViolationType
		 * order that the plate has), or none.
		 */
		boost::optional<KinematicViolationType>
		get_plate_violation_type(
				GPlatesModel::integer_plate_id_type plate_id) const;
	};


	/**
	 * Detect kinematic violations at the current reconstruction time, with only the original
	 * convergent/divergent checks (@a KinematicRuleSettings::convergence_only).
	 *
	 * Iterates over all resolved topological boundaries and their shared sub-segments,
	 * checks the feature type of each boundary section, computes convergence velocity,
	 * and identifies plates whose motion contradicts the expected boundary behaviour.
	 */
	KinematicViolationResult
	detect_kinematic_violations(
			ApplicationState &application_state);


	/**
	 * Detect kinematic violations at @a reconstruction_time (which need not be the current time)
	 * with the rules in @a settings, using the active topology layers.
	 *
	 * The convergent/divergent checks sample the boundaries every ~10 degrees (as they always
	 * have, so their results do not depend on the other rules); the other boundary rules sample
	 * every ~1 degree.
	 */
	KinematicViolationResult
	detect_kinematic_violations(
			ApplicationState &application_state,
			const KinematicRuleSettings &settings,
			const double &reconstruction_time);


	/**
	 * Same as @a detect_kinematic_violations but cached: the result is reused while the
	 * reconstruction (any change to time, anchor, layers or features makes a new one), the time
	 * and the settings are the same. Shared by the colouring and the Problems panel.
	 */
	boost::shared_ptr<const KinematicViolationResult>
	get_kinematic_violations(
			ApplicationState &application_state,
			const KinematicRuleSettings &settings,
			const double &reconstruction_time);


	//! Short name of a violation type, e.g. "Ridge obliquity".
	QString
	get_kinematic_violation_type_name(
			KinematicViolationType type);
}

#endif // GPLATES_APP_LOGIC_KINEMATICVIOLATIONDETECTOR_H
