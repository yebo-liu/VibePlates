/**
 * \file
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

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "StageRotationRates.h"

#include "maths/CalculateVelocity.h"
#include "maths/FiniteRotation.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PointOnSphere.h"
#include "maths/UnitQuaternion3D.h"


namespace
{
	/**
	 * Stages shorter than this (Myr) have no rate.
	 */
	const double MIN_STAGE_DURATION = 1e-6;

	/**
	 * Stage rates below this (degrees per Myr) are a plate standing still.
	 */
	const double STATIONARY_RATE_DEG_PER_MYR = 0.01;


	GPlatesMaths::FiniteRotation
	make_total_rotation(
			const GPlatesAppLogic::StageRotationRates::Pole &pole)
	{
		const GPlatesMaths::PointOnSphere euler_pole =
				GPlatesMaths::make_point_on_sphere(
						GPlatesMaths::LatLonPoint(pole.latitude, pole.longitude));

		return GPlatesMaths::FiniteRotation::create(
				euler_pole,
				GPlatesMaths::convert_deg_to_rad(pole.angle_degrees));
	}


	double
	median(
			std::vector<double> values)
	{
		std::sort(values.begin(), values.end());
		const std::size_t n = values.size();
		return (n % 2 == 1)
				? values[n / 2]
				: 0.5 * (values[n / 2 - 1] + values[n / 2]);
	}
}


std::vector<GPlatesAppLogic::StageRotationRates::StageRate>
GPlatesAppLogic::StageRotationRates::calculate_stage_rates(
		const std::vector<Pole> &poles)
{
	std::vector<StageRate> stage_rates(poles.size());

	// The enabled, valid poles in time order (stable, so equal times keep their row order).
	std::vector<std::size_t> ordered;
	for (std::size_t n = 0; n < poles.size(); ++n)
	{
		StageRate &stage_rate = stage_rates[n];
		stage_rate.younger_time = 0;
		stage_rate.older_time = poles[n].time;
		stage_rate.rate_deg_per_myr = 0;
		stage_rate.stage_pole_indeterminate = true;
		stage_rate.stage_pole_latitude = 0;
		stage_rate.stage_pole_longitude = 0;
		stage_rate.stage_angle_degrees = 0;
		stage_rate.is_spike = false;
		stage_rate.is_jump = false;
		stage_rate.neighbour_median_deg_per_myr = 0;

		const Pole &pole = poles[n];
		if (!pole.enabled)
		{
			stage_rate.status = StageRate::DISABLED;
		}
		else if (!pole.valid ||
			!GPlatesMaths::LatLonPoint::is_valid_latitude(pole.latitude) ||
			!GPlatesMaths::LatLonPoint::is_valid_longitude(pole.longitude))
		{
			stage_rate.status = StageRate::INVALID;
		}
		else
		{
			stage_rate.status = StageRate::YOUNGEST;
			ordered.push_back(n);
		}
	}

	std::stable_sort(
			ordered.begin(),
			ordered.end(),
			[&poles](std::size_t lhs, std::size_t rhs) { return poles[lhs].time < poles[rhs].time; });

	// The rows that got a rate, in time order (for the neighbour comparison).
	std::vector<std::size_t> rated;

	for (std::size_t k = 1; k < ordered.size(); ++k)
	{
		const Pole &younger = poles[ordered[k - 1]];
		const Pole &older = poles[ordered[k]];
		StageRate &stage_rate = stage_rates[ordered[k]];

		stage_rate.younger_time = younger.time;
		stage_rate.older_time = older.time;

		const double duration = older.time - younger.time;
		if (duration < MIN_STAGE_DURATION)
		{
			stage_rate.status = StageRate::SAME_TIME;
			continue;
		}

		// Rotation from the older time to the younger time (fixed plate frame), shorter path.
		const GPlatesMaths::FiniteRotation stage_rotation =
				GPlatesMaths::calculate_stage_rotation(
						make_total_rotation(younger),
						make_total_rotation(older));

		const GPlatesMaths::UnitQuaternion3D &stage_quat = stage_rotation.unit_quat();
		double stage_angle_degrees = 0;
		if (GPlatesMaths::represents_identity_rotation(stage_quat))
		{
			stage_rate.stage_pole_indeterminate = true;
		}
		else
		{
			const GPlatesMaths::UnitQuaternion3D::RotationParams params =
					stage_quat.get_rotation_params(boost::none);
			const GPlatesMaths::LatLonPoint stage_pole =
					GPlatesMaths::make_lat_lon_point(GPlatesMaths::PointOnSphere(params.axis));

			stage_angle_degrees = GPlatesMaths::convert_rad_to_deg(params.angle).dval();
			stage_rate.stage_pole_indeterminate = false;
			stage_rate.stage_pole_latitude = stage_pole.latitude();
			stage_rate.stage_pole_longitude = stage_pole.longitude();
			stage_rate.stage_angle_degrees = stage_angle_degrees;
		}

		stage_rate.status = StageRate::OK;
		stage_rate.rate_deg_per_myr = std::fabs(stage_angle_degrees) / duration;
		stage_rate.is_spike = stage_rate.rate_deg_per_myr > SPIKE_THRESHOLD_DEG_PER_MYR;

		rated.push_back(ordered[k]);
	}

	// Compare each rate with the median of up to two rated stages on each side. A typo in one
	// pole spoils the two stages that share it, so a median (not the nearest neighbour) is used.
	// Stationary stages (a plate fixed to its parent before it starts moving) say nothing about
	// how fast the plate usually moves, so they are left out.
	for (std::size_t k = 0; k < rated.size(); ++k)
	{
		std::vector<double> neighbour_rates;
		for (std::size_t j = (k >= 2 ? k - 2 : 0); j <= k + 2 && j < rated.size(); ++j)
		{
			if (j != k &&
				stage_rates[rated[j]].rate_deg_per_myr >= STATIONARY_RATE_DEG_PER_MYR)
			{
				neighbour_rates.push_back(stage_rates[rated[j]].rate_deg_per_myr);
			}
		}

		if (neighbour_rates.empty())
		{
			continue;
		}

		StageRate &stage_rate = stage_rates[rated[k]];
		const double neighbour_median = median(neighbour_rates);
		stage_rate.neighbour_median_deg_per_myr = neighbour_median;
		stage_rate.is_jump =
				stage_rate.rate_deg_per_myr > JUMP_RATIO * neighbour_median &&
				stage_rate.rate_deg_per_myr - neighbour_median > JUMP_MIN_EXCESS_DEG_PER_MYR;
	}

	return stage_rates;
}
