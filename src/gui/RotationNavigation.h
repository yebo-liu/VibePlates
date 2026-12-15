/**
 * \file
 * Times to jump the reconstruction to while editing rotations and topologies: the times of
 * a plate's poles in the loaded rotation files, and the "hand-off ages" of the topologies in
 * the visible topology layers (the begin/end times of their valid time periods).
 *
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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

#ifndef GPLATES_GUI_ROTATIONNAVIGATION_H
#define GPLATES_GUI_ROTATIONNAVIGATION_H

#include <cstddef>
#include <vector>
#include <boost/optional.hpp>

#include "model/FeatureHandle.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	class FeatureCollectionFileState;
}

namespace GPlatesPresentation
{
	class VisualLayers;
}

namespace GPlatesGui
{
	namespace RotationNavigation
	{
		/**
		 * The hand-off-age rule: never land exactly on a boundary age X (where topologies begin
		 * or end), but just on its older side, at X + this.
		 */
		const double HAND_OFF_AGE_PROBE_OFFSET = 0.2;


		/**
		 * The feature's gpml:reconstructionPlateId, or none (invalid feature or no plate ID).
		 */
		boost::optional<GPlatesModel::integer_plate_id_type>
		get_reconstruction_plate_id(
				const GPlatesModel::FeatureHandle::weak_ref &feature);


		/**
		 * The distinct times (ascending, ie, young to old) of the poles of every total
		 * reconstruction sequence in the loaded files whose moving plate is @a moving_plate_id.
		 *
		 * Disabled poles, and poles of disabled sequences, are left out.
		 */
		std::vector<double>
		get_pole_times(
				const GPlatesAppLogic::FeatureCollectionFileState &file_state,
				GPlatesModel::integer_plate_id_type moving_plate_id);


		/**
		 * An age at which topologies begin or end (a begin or end time of their gml:validTime).
		 */
		struct HandOffAge
		{
			double age;
			//! Number of topologies whose valid time begins here (ie, they appear going forward in time).
			unsigned int num_begin;
			//! Number of topologies whose valid time ends here (ie, they disappear going forward in time).
			unsigned int num_end;
		};


		/**
		 * The distinct hand-off ages (ascending) of the topological features (boundaries, networks
		 * and lines) in the visible and active topology layers, at all times.
		 *
		 * Only real ages greater than zero count: an end time of 0 Ma (valid to the present) and
		 * the distant past/future are not hand-offs.
		 */
		std::vector<HandOffAge>
		get_hand_off_ages(
				const GPlatesPresentation::VisualLayers &visual_layers);


		/**
		 * Index of the youngest of @a ascending_times that is older than @a current_time
		 * (by more than a small tolerance), or none.
		 */
		boost::optional<std::size_t>
		find_older(
				const std::vector<double> &ascending_times,
				const double &current_time);


		/**
		 * Index of the oldest of @a ascending_times that is younger than @a current_time
		 * (by more than a small tolerance), or none.
		 */
		boost::optional<std::size_t>
		find_younger(
				const std::vector<double> &ascending_times,
				const double &current_time);
	}
}

#endif // GPLATES_GUI_ROTATIONNAVIGATION_H
