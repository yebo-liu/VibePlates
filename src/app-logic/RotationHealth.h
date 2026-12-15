/**
 * \file
 * Checks of the loaded rotation files (crossovers, rate spikes, plates without rotations,
 * long-path poles, broken sequences) that report problems as @a ModelIssue objects.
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

#ifndef GPLATES_APP_LOGIC_ROTATIONHEALTH_H
#define GPLATES_APP_LOGIC_ROTATIONHEALTH_H

#include <vector>
#include <QString>

#include "ModelIssues.h"

#include "model/FeatureCollectionHandle.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	namespace RotationHealth
	{
		/**
		 * A crossover whose two sequences put the moving plate further apart than this (degrees)
		 * is reported. Rotation files rounded to two decimals agree to about 0.01 degrees.
		 */
		const double CROSSOVER_TOLERANCE_DEGREES = 0.05;

		/**
		 * Plates with features are counted at this spacing (Myr) to find the time range the
		 * rotation model covers (see @a Input).
		 */
		const double MODEL_RANGE_SAMPLE_SPACING_MYR = 10.0;

		/**
		 * The rotation model covers a time if at least this fraction of the plates that have
		 * features then also have a rotation then. Plates without rotation at times older than
		 * the oldest such time are not reported (the model simply does not reach that far back).
		 */
		const double MODEL_RANGE_MIN_COVERED_FRACTION = 0.25;


		/**
		 * A loaded file.
		 */
		struct InputFile
		{
			GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection;

			//! Absolute path (empty if the collection has no file on disk).
			QString file_path;
		};


		/**
		 * What the checks look at.
		 */
		struct Input
		{
			//! The rotation files of the default reconstruction tree.
			std::vector<InputFile> rotation_files;

			//! Every loaded file (rotation features in them are skipped).
			std::vector<InputFile> feature_files;

			//! The anchor plate (plates without a rotation path to it are drawn unrotated).
			GPlatesModel::integer_plate_id_type anchor_plate_id = 0;

			//! The reconstruction tree layer's "extend poles to the distant past" option.
			bool extend_total_reconstruction_poles_to_distant_past = false;
		};


		/**
		 * Finds the problems in the rotation files of @a input (independent of the reconstruction
		 * time, so call it again only when the files, the anchor plate or the option change).
		 *
		 * Each issue has category "Rotation" and, where it applies, the time to jump to, the plate,
		 * a feature of that plate and a place to centre the view on (its features, rotated to that time).
		 *
		 * The checks (detail texts in the issues explain each case):
		 *  - crossovers whose two sequences disagree at the crossover time (the plate jumps), as
		 *    pygplates.find_crossovers finds them, except those tagged "@xo_ig";
		 *  - stage rotation rates above 2.5 degrees/Myr, and sharp jumps in rate versus the
		 *    neighbouring stages (@a StageRotationRates);
		 *  - plates used by loaded features that have no rotation path to the anchor plate (at
		 *    all, or for a time span while their features exist), so are drawn unrotated;
		 *  - consecutive poles more than 180 degrees apart along the interpolation (in memory, and
		 *    in PLATES4 '.rot' files where the reader silently flips the pole when loading);
		 *  - one-pole sequences (ignored), duplicate and out-of-order pole times, overlapping
		 *    sequences of the same plate pair, a plate with two fixed plates at once, a plate moving
		 *    relative to itself, and '.rot' lines whose pole is discarded (bad latitude/longitude).
		 *
		 * Problems at times when nothing is drawn on the plate (or on plates moving with it) are
		 * reported with INFO severity.
		 */
		std::vector<ModelIssue>
		find_issues(
				const Input &input);
	}
}

#endif // GPLATES_APP_LOGIC_ROTATIONHEALTH_H
