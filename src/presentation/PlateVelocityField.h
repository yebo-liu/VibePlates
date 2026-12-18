/**
 * \file
 * View > Show Plate Velocity Field: plate velocity arrows over the whole globe in one step.
 *
 * Without this, a velocity field needs velocity domain points generated to files (the CitcomS
 * generator writes 12) and loaded back, giving one velocity layer per file. Here an evenly spaced
 * global set of points (a Fibonacci lattice, about SPACING_DEGREES apart) is created in memory as
 * one gpml:MeshNode feature, registered as an unnamed feature collection that is never saved, and
 * the normal auto-created layers do the rest: a Reconstruct layer for the points (hidden) and a
 * Velocity layer "Plate Velocities" connected to every topology layer. Arrows are thinned on screen
 * by the velocity layer's arrow spacing, so the density does not depend on the zoom.
 *
 * A project manifest records it as "plate_velocities": true (and the velocity layer's settings
 * by its name); the domain collection itself is never written to a file.
 *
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

#ifndef GPLATES_PRESENTATION_PLATEVELOCITYFIELD_H
#define GPLATES_PRESENTATION_PLATEVELOCITYFIELD_H

#include <boost/optional.hpp>
#include <QString>

#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesPresentation
{
	class ViewState;

	namespace PlateVelocityField
	{
		//! Approximate spacing of the velocity points (degrees).
		const double SPACING_DEGREES = 2.0;

		//! Name of the velocity layer (also how a project manifest finds it).
		const char *const VELOCITY_LAYER_NAME = "Plate Velocities";

		//! Name of the (hidden) layer that reconstructs the velocity points.
		const char *const POINTS_LAYER_NAME = "Plate Velocities (points)";


		/**
		 * Is the plate velocity field shown (its point collection loaded)?
		 */
		bool
		is_shown(
				GPlatesAppLogic::ApplicationState &application_state);


		/**
		 * Shows the plate velocity field (does nothing if it is already shown).
		 * Returns false (and sets @a error) on failure.
		 */
		bool
		show(
				GPlatesAppLogic::ApplicationState &application_state,
				ViewState &view_state,
				QString *error = NULL);


		/**
		 * Removes the plate velocity field (its point collection and layers).
		 */
		void
		hide(
				GPlatesAppLogic::ApplicationState &application_state);


		/**
		 * Is @a file the plate velocity field's (in-memory) point collection?
		 */
		bool
		is_velocity_points_file(
				const GPlatesAppLogic::FeatureCollectionFileState::file_reference &file);


		/**
		 * Is @a layer the plate velocity field's (hidden) point layer?
		 */
		bool
		is_velocity_points_layer(
				const GPlatesAppLogic::Layer &layer);
	}
}

#endif // GPLATES_PRESENTATION_PLATEVELOCITYFIELD_H
