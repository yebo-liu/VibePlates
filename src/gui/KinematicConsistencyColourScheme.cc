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

#include "KinematicConsistencyColourScheme.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/ReconstructionGeometryUtils.h"

#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/GpmlPlateId.h"


GPlatesGui::KinematicConsistencyColourScheme::KinematicConsistencyColourScheme(
		GPlatesAppLogic::ApplicationState &application_state,
		const GPlatesAppLogic::KinematicRuleSettings &rule_settings,
		const Colours &colours) :
	d_application_state(application_state),
	d_rule_settings(rule_settings),
	d_colours(colours),
	d_computing(false)
{
}


GPlatesGui::KinematicConsistencyColourScheme::KinematicConsistencyColourScheme(
		GPlatesAppLogic::ApplicationState &application_state,
		const Colour &convergent_violation_colour,
		const Colour &divergent_violation_colour,
		const Colour &default_colour) :
	d_application_state(application_state),
	d_rule_settings(GPlatesAppLogic::KinematicRuleSettings::convergence_only()),
	d_computing(false)
{
	for (int type = 0; type < GPlatesAppLogic::NUM_KINEMATIC_VIOLATION_TYPES; ++type)
	{
		d_colours.violation[type] = default_colour;
	}
	d_colours.violation[GPlatesAppLogic::CONVERGENT_VIOLATION] = convergent_violation_colour;
	d_colours.violation[GPlatesAppLogic::DIVERGENT_VIOLATION] = divergent_violation_colour;
	d_colours.no_violation = default_colour;
}


boost::optional<GPlatesGui::Colour>
GPlatesGui::KinematicConsistencyColourScheme::get_colour(
		const GPlatesAppLogic::ReconstructionGeometry &reconstruction_geometry) const
{
	// Ensure violation cache is up-to-date.
	update_violation_cache();

	// Get the plate ID of this reconstruction geometry.
	return get_plate_colour(
			GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(&reconstruction_geometry));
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
		return d_colours.no_violation;
	}

	return get_plate_colour(gpml_plate_id.get()->get_value());
}


GPlatesGui::Colour
GPlatesGui::KinematicConsistencyColourScheme::get_plate_colour(
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id) const
{
	if (!plate_id || !d_violations)
	{
		return d_colours.no_violation;
	}

	// The first violation type (convergent, divergent, absolute flow, speed, ridge, transform).
	const boost::optional<GPlatesAppLogic::KinematicViolationType> violation_type =
			d_violations->get_plate_violation_type(plate_id.get());
	if (!violation_type)
	{
		return d_colours.no_violation;
	}

	return d_colours.violation[violation_type.get()];
}


void
GPlatesGui::KinematicConsistencyColourScheme::update_violation_cache() const
{
	// Guard against re-entrant calls. Detecting violations queries the
	// reconstruction which can trigger rendering callbacks.
	if (d_computing)
	{
		return;
	}

	d_computing = true;

	// Cached per reconstruction (any change to time, anchor, layers or features makes a new one),
	// time and rules, so this is quick except the first time after a change.
	d_violations = GPlatesAppLogic::get_kinematic_violations(
			d_application_state,
			d_rule_settings,
			d_application_state.get_current_reconstruction_time());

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
