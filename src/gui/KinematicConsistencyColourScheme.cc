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

#include "KinematicConsistencyColourScheme.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/ReconstructionGeometryUtils.h"

#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/GpmlPlateId.h"


GPlatesGui::KinematicConsistencyColourScheme::KinematicConsistencyColourScheme(
		GPlatesAppLogic::ApplicationState &application_state,
		const Colour &convergent_violation_colour,
		const Colour &divergent_violation_colour,
		const Colour &default_colour) :
	d_application_state(application_state),
	d_convergent_violation_colour(convergent_violation_colour),
	d_divergent_violation_colour(divergent_violation_colour),
	d_default_colour(default_colour),
	d_computing(false)
{
}


boost::optional<GPlatesGui::Colour>
GPlatesGui::KinematicConsistencyColourScheme::get_colour(
		const GPlatesAppLogic::ReconstructionGeometry &reconstruction_geometry) const
{
	// Ensure violation cache is up-to-date.
	update_violation_cache();

	// Get the plate ID of this reconstruction geometry.
	boost::optional<GPlatesModel::integer_plate_id_type> plate_id =
			GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(&reconstruction_geometry);

	if (!plate_id)
	{
		return d_default_colour;
	}

	// Check for convergent violation (subduction zone that's diverging).
	if (d_cached_violations.convergent_violation_plate_ids.find(*plate_id)
		!= d_cached_violations.convergent_violation_plate_ids.end())
	{
		return d_convergent_violation_colour;
	}

	// Check for divergent violation (ridge that's converging).
	if (d_cached_violations.divergent_violation_plate_ids.find(*plate_id)
		!= d_cached_violations.divergent_violation_plate_ids.end())
	{
		return d_divergent_violation_colour;
	}

	return d_default_colour;
}


boost::optional<GPlatesGui::Colour>
GPlatesGui::KinematicConsistencyColourScheme::get_colour(
		const GPlatesModel::FeatureHandle &feature) const
{
	// Ensure violation cache is up-to-date.
	update_violation_cache();

	// Get the plate ID from the feature.
	static const GPlatesModel::PropertyName GPML_RECONSTRUCTION_PLATE_ID =
			GPlatesModel::PropertyName::create_gpml("reconstructionPlateId");
	boost::optional<GPlatesPropertyValues::GpmlPlateId::non_null_ptr_to_const_type> gpml_plate_id =
			GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlPlateId>(
					feature.reference(),
					GPML_RECONSTRUCTION_PLATE_ID);
	if (!gpml_plate_id)
	{
		return d_default_colour;
	}
	const boost::optional<GPlatesModel::integer_plate_id_type> plate_id = gpml_plate_id.get()->get_value();

	// Check for convergent violation.
	if (d_cached_violations.convergent_violation_plate_ids.find(*plate_id)
		!= d_cached_violations.convergent_violation_plate_ids.end())
	{
		return d_convergent_violation_colour;
	}

	// Check for divergent violation.
	if (d_cached_violations.divergent_violation_plate_ids.find(*plate_id)
		!= d_cached_violations.divergent_violation_plate_ids.end())
	{
		return d_divergent_violation_colour;
	}

	return d_default_colour;
}


void
GPlatesGui::KinematicConsistencyColourScheme::update_violation_cache() const
{
	const double current_time = d_application_state.get_current_reconstruction_time();

	// Use bit-exact comparison — reconstruction times in GPlates are set to exact values,
	// not computed via floating-point arithmetic, so this is safe.
	if (d_cached_reconstruction_time &&
		d_cached_reconstruction_time.get() == current_time)
	{
		return; // Cache is still valid.
	}

	// Guard against re-entrant calls. detect_kinematic_violations() queries the
	// reconstruction which can trigger rendering callbacks.
	if (d_computing)
	{
		return;
	}

	d_computing = true;

	// Recompute violations at the current reconstruction time.
	d_cached_violations = GPlatesAppLogic::detect_kinematic_violations(d_application_state);
	d_cached_reconstruction_time = current_time;

	d_computing = false;
}


GPlatesGui::ColourScheme::non_null_ptr_type
GPlatesGui::make_kinematic_consistency_colour_scheme(
		GPlatesAppLogic::ApplicationState &application_state,
		const Colour &convergent_violation_colour,
		const Colour &divergent_violation_colour,
		const Colour &default_colour)
{
	return new KinematicConsistencyColourScheme(
			application_state,
			convergent_violation_colour,
			divergent_violation_colour,
			default_colour);
}
