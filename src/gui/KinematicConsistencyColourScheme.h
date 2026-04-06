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

#ifndef GPLATES_GUI_KINEMATICCONSISTENCYCOLOURSCHEME_H
#define GPLATES_GUI_KINEMATICCONSISTENCYCOLOURSCHEME_H

#include <set>
#include <boost/optional.hpp>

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
	 * Colours plates based on whether their kinematic behaviour matches their boundary type.
	 *
	 * Plates at convergent boundaries (subduction zones) that are actually diverging get one colour.
	 * Plates at divergent boundaries (ridges) that are actually converging get another colour.
	 * All other plates get a default colour.
	 */
	class KinematicConsistencyColourScheme :
			public ColourScheme
	{
	public:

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

		void
		update_violation_cache() const;

		GPlatesAppLogic::ApplicationState &d_application_state;

		Colour d_convergent_violation_colour;
		Colour d_divergent_violation_colour;
		Colour d_default_colour;

		// Cached violation results.
		mutable boost::optional<double> d_cached_reconstruction_time;
		mutable GPlatesAppLogic::KinematicViolationResult d_cached_violations;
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
