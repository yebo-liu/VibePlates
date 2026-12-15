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

#ifndef GPLATES_GUI_KINEMATICCONSISTENCYCOLOURSCHEME_H
#define GPLATES_GUI_KINEMATICCONSISTENCYCOLOURSCHEME_H

#include <set>
#include <boost/optional.hpp>
#include <boost/shared_ptr.hpp>

#include "Colour.h"
#include "ColourScheme.h"

#include "app-logic/KinematicViolationDetector.h"

#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	/**
	 * Colours plates based on whether their kinematic behaviour matches their boundary type
	 * and the kinematic rules (see GPlatesAppLogic::KinematicRuleSettings).
	 *
	 * Each kind of violation has its own colour; a plate with several kinds gets the colour of
	 * the first in GPlatesAppLogic::KinematicViolationType order (convergent, divergent,
	 * absolute flow, plate speed, ridge obliquity, transform). All other plates get a default colour.
	 */
	class KinematicConsistencyColourScheme :
			public ColourScheme
	{
	public:

		struct Colours
		{
			Colour violation[GPlatesAppLogic::NUM_KINEMATIC_VIOLATION_TYPES];
			Colour no_violation;
		};

		KinematicConsistencyColourScheme(
				GPlatesAppLogic::ApplicationState &application_state,
				const GPlatesAppLogic::KinematicRuleSettings &rule_settings,
				const Colours &colours);

		/**
		 * The original constructor: convergent/divergent checks only.
		 */
		KinematicConsistencyColourScheme(
				GPlatesAppLogic::ApplicationState &application_state,
				const Colour &convergent_violation_colour,
				const Colour &divergent_violation_colour,
				const Colour &default_colour);

		virtual
		boost::optional<Colour>
		get_colour(
				const GPlatesAppLogic::ReconstructionGeometry &reconstruction_geometry) const;

		virtual
		boost::optional<Colour>
		get_colour(
				const GPlatesModel::FeatureHandle &feature) const;

	private:

		Colour
		get_plate_colour(
				boost::optional<GPlatesModel::integer_plate_id_type> plate_id) const;

		void
		update_violation_cache() const;

		GPlatesAppLogic::ApplicationState &d_application_state;
		GPlatesAppLogic::KinematicRuleSettings d_rule_settings;
		Colours d_colours;

		// The violations (from GPlatesAppLogic::get_kinematic_violations(), which caches them per
		// reconstruction, time and rules - shared with the Problems panel).
		mutable boost::shared_ptr<const GPlatesAppLogic::KinematicViolationResult> d_violations;
		mutable bool d_computing; // guard against re-entrant computation
	};


	ColourScheme::non_null_ptr_type
	make_kinematic_consistency_colour_scheme(
			GPlatesAppLogic::ApplicationState &application_state,
			const Colour &convergent_violation_colour,
			const Colour &divergent_violation_colour,
			const Colour &default_colour);
}

#endif // GPLATES_GUI_KINEMATICCONSISTENCYCOLOURSCHEME_H
