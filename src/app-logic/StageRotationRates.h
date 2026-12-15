/**
 * \file
 * Stage rotation rates between consecutive poles of a total reconstruction sequence, and
 * flags for rates that look like typos (a spike above a threshold, or a sharp jump versus the
 * neighbouring stages).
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

#ifndef GPLATES_APP_LOGIC_STAGEROTATIONRATES_H
#define GPLATES_APP_LOGIC_STAGEROTATIONRATES_H

#include <vector>


namespace GPlatesAppLogic
{
	namespace StageRotationRates
	{
		/**
		 * A stage rate above this (degrees per Myr) is a spike (usually a typo in a pole).
		 */
		const double SPIKE_THRESHOLD_DEG_PER_MYR = 2.5;

		/**
		 * A stage rate is a jump if it is more than this many times the median rate of the
		 * neighbouring moving stages (up to two each side; stationary stages are left out)...
		 */
		const double JUMP_RATIO = 3.0;

		/**
		 * ...and also more than this (degrees per Myr) above that median, so that changes
		 * between tiny rates are not flagged.
		 */
		const double JUMP_MIN_EXCESS_DEG_PER_MYR = 0.5;


		/**
		 * A total rotation pole (one row of a sequence), in any order.
		 */
		struct Pole
		{
			//! False if the row's numbers could not be read.
			bool valid;
			//! False for a disabled pole.
			bool enabled;
			double time;
			double latitude;
			double longitude;
			double angle_degrees;
		};


		/**
		 * The stage rotation from the next younger enabled pole to a pole.
		 */
		struct StageRate
		{
			enum Status
			{
				DISABLED,          //!< The pole is disabled.
				INVALID,           //!< The pole's numbers could not be read.
				YOUNGEST,          //!< No younger enabled pole (the first pole of the sequence).
				SAME_TIME,         //!< The younger pole has the same time.
				OK
			};

			Status status;

			//! The younger end of the stage (Ma) - the time of the previous enabled pole.
			double younger_time;
			//! The older end of the stage (Ma) - the time of this pole.
			double older_time;

			//! Stage rotation angle divided by the stage duration (degrees per Myr, never negative).
			double rate_deg_per_myr;

			//! The stage rotation (older to younger, in the fixed plate's frame).
			bool stage_pole_indeterminate;
			double stage_pole_latitude;
			double stage_pole_longitude;
			double stage_angle_degrees;

			//! Rate above @a SPIKE_THRESHOLD_DEG_PER_MYR.
			bool is_spike;
			//! Rate jumps sharply versus the neighbouring stages (see @a JUMP_RATIO).
			bool is_jump;
			//! Median rate of the neighbouring stages (when there are any).
			double neighbour_median_deg_per_myr;
		};


		/**
		 * One @a StageRate for each of @a poles (same order).
		 *
		 * Stages join consecutive enabled, valid poles in time order; each stage belongs to its
		 * older pole. Disabled and invalid poles are skipped.
		 *
		 * The stage rotation takes the shorter path between the two total rotations (like
		 * GPlates' interpolation between poles).
		 */
		std::vector<StageRate>
		calculate_stage_rates(
				const std::vector<Pole> &poles);
	}
}

#endif // GPLATES_APP_LOGIC_STAGEROTATIONRATES_H
