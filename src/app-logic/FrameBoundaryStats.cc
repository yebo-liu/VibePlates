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

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>
#include <boost/optional.hpp>

#include "FrameBoundaryStats.h"

#include "PlateBoundaryStats.h"
#include "ResolvedTopologicalNetwork.h"
#include "ResolvedTopologicalSection.h"
#include "ResolvedTopologicalSharedSubSegment.h"
#include "TopologyUtils.h"
#include "VelocityUnits.h"

#include "maths/MathsUtils.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/Enumeration.h"
#include "property-values/EnumerationContent.h"
#include "property-values/EnumerationType.h"

#include "utils/Earth.h"


const double GPlatesAppLogic::FRAME_BOUNDARY_SAMPLE_SPACING_RADIANS = GPlatesMaths::convert_deg_to_rad(0.5);
const double GPlatesAppLogic::FRAME_BOUNDARY_TRANSFORM_DEVIATION_RADIANS = GPlatesMaths::convert_deg_to_rad(70.0);


namespace
{
	enum class SubductionPolarity
	{
		LEFT,
		RIGHT,
		NONE   // absent, "Unknown" or not an enumeration
	};

	SubductionPolarity
	get_subduction_polarity(
			const GPlatesModel::FeatureHandle::const_weak_ref &feature)
	{
		static const GPlatesModel::PropertyName SUBDUCTION_POLARITY =
				GPlatesModel::PropertyName::create_gpml("subductionPolarity");
		static const GPlatesPropertyValues::EnumerationType SUBDUCTION_POLARITY_TYPE =
				GPlatesPropertyValues::EnumerationType::create_gpml("SubductionPolarityEnumeration");
		static const GPlatesPropertyValues::EnumerationContent LEFT("Left");
		static const GPlatesPropertyValues::EnumerationContent RIGHT("Right");

		boost::optional<GPlatesPropertyValues::Enumeration::non_null_ptr_to_const_type> polarity =
				GPlatesModel::get_property_value<GPlatesPropertyValues::Enumeration>(feature, SUBDUCTION_POLARITY);
		if (!polarity ||
			!SUBDUCTION_POLARITY_TYPE.is_equal_to(polarity.get()->get_type()))
		{
			return SubductionPolarity::NONE;
		}

		if (LEFT.is_equal_to(polarity.get()->get_value()))
		{
			return SubductionPolarity::LEFT;
		}
		if (RIGHT.is_equal_to(polarity.get()->get_value()))
		{
			return SubductionPolarity::RIGHT;
		}

		return SubductionPolarity::NONE;
	}


	//! Values and their weights (boundary lengths).
	typedef std::vector<std::pair<double/*value*/, double/*weight*/>> weighted_values_type;

	double
	weighted_sum(
			const weighted_values_type &values)
	{
		double sum = 0;
		for (const auto &value : values)
		{
			sum += value.second;
		}
		return sum;
	}

	double
	weighted_mean(
			const weighted_values_type &values,
			bool absolute_values)
	{
		double sum = 0;
		double sum_weights = 0;
		for (const auto &value : values)
		{
			sum += (absolute_values ? std::fabs(value.first) : value.first) * value.second;
			sum_weights += value.second;
		}
		return sum_weights > 0 ? sum / sum_weights : GPlatesMaths::quiet_nan<double>();
	}

	//! Population standard deviation.
	double
	weighted_std(
			const weighted_values_type &values)
	{
		const double mean = weighted_mean(values, false/*absolute_values*/);
		double sum = 0;
		double sum_weights = 0;
		for (const auto &value : values)
		{
			sum += (value.first - mean) * (value.first - mean) * value.second;
			sum_weights += value.second;
		}
		return sum_weights > 0 ? std::sqrt(sum / sum_weights) : GPlatesMaths::quiet_nan<double>();
	}

	//! The value where the cumulative weight (in ascending order of value) first reaches half the total.
	double
	weighted_median(
			weighted_values_type values)
	{
		if (values.empty())
		{
			return GPlatesMaths::quiet_nan<double>();
		}

		std::sort(values.begin(), values.end());

		const double half = 0.5 * weighted_sum(values);
		double cumulative = 0;
		for (const auto &value : values)
		{
			cumulative += value.second;
			if (cumulative >= half)
			{
				return value.first;
			}
		}

		return values.back().first;
	}
}


GPlatesAppLogic::FrameBoundaryStatsResult::FrameBoundaryStatsResult() :
	trench_migration_mean_abs_cm_per_yr(GPlatesMaths::quiet_nan<double>()),
	trench_migration_mean_cm_per_yr(GPlatesMaths::quiet_nan<double>()),
	trench_migration_std_cm_per_yr(GPlatesMaths::quiet_nan<double>()),
	subduction_length_km(0),
	num_trench_samples(0),
	spreading_rate_median_cm_per_yr(GPlatesMaths::quiet_nan<double>()),
	ridge_length_km(0),
	num_ridge_samples(0)
{
}


GPlatesAppLogic::FrameBoundaryStatsResult
GPlatesAppLogic::calculate_frame_boundary_stats(
		const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_topological_boundaries,
		const double &reconstruction_time,
		const double &velocity_delta_time,
		VelocityDeltaTime::Type velocity_delta_time_type)
{
	static const GPlatesModel::FeatureType SUBDUCTION_ZONE = GPlatesModel::FeatureType::create_gpml("SubductionZone");
	static const GPlatesModel::FeatureType MID_OCEAN_RIDGE = GPlatesModel::FeatureType::create_gpml("MidOceanRidge");

	FrameBoundaryStatsResult result;

	if (resolved_topological_boundaries.empty())
	{
		return result;
	}

	// Rigid plates only (no networks), as for net rotation and RMS velocity.
	const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> no_networks;

	std::vector<ResolvedTopologicalSection::non_null_ptr_type> all_sections;
	TopologyUtils::find_resolved_topological_sections(all_sections, resolved_topological_boundaries, no_networks);

	// Only sample trenches and ridges (sampling every plate boundary would waste most of the time).
	std::vector<ResolvedTopologicalSection::non_null_ptr_type> sections;
	for (const auto &section : all_sections)
	{
		const GPlatesModel::FeatureHandle::const_weak_ref &feature = section->get_feature_ref();
		if (feature.is_valid() &&
			(feature->feature_type() == SUBDUCTION_ZONE || feature->feature_type() == MID_OCEAN_RIDGE))
		{
			sections.push_back(section);
		}
	}
	if (sections.empty())
	{
		return result;
	}

	std::map<ResolvedTopologicalSharedSubSegment::non_null_ptr_type, std::vector<PlateBoundaryStat>> stats;
	calculate_plate_boundary_stats(
			stats,
			sections,
			resolved_topological_boundaries,
			no_networks,
			reconstruction_time,
			FRAME_BOUNDARY_SAMPLE_SPACING_RADIANS,
			0.0/*first_uniform_point_spacing: first point at the start of each sub-segment, as gplately*/,
			velocity_delta_time,
			velocity_delta_time_type,
			VelocityUnits::CMS_PER_YR,
			GPlatesUtils::Earth::MEAN_RADIUS_KMS);

	weighted_values_type trench_migrations;   // cm/yr, positive = retreat
	weighted_values_type spreading_rates;     // cm/yr, full rate

	for (const auto &sub_segment_stats : stats)
	{
		const ResolvedTopologicalSharedSubSegment::non_null_ptr_type &shared_sub_segment = sub_segment_stats.first;

		// The section feature (for a topological line this is the line's feature, not its parts - as gplately/ptt).
		const GPlatesModel::FeatureHandle::const_weak_ref &feature = shared_sub_segment->get_feature_ref();
		if (!feature.is_valid())
		{
			continue;
		}

		if (feature->feature_type() == SUBDUCTION_ZONE)
		{
			const SubductionPolarity polarity = get_subduction_polarity(feature);
			if (polarity == SubductionPolarity::NONE)
			{
				continue;
			}
			const bool overriding_plate_is_on_left = (polarity == SubductionPolarity::LEFT);

			for (const PlateBoundaryStat &stat : sub_segment_stats.second)
			{
				// Skip points without a plate on the subducting side (as gplately).
				const boost::optional<GPlatesMaths::Vector3D> &subducting_plate_velocity =
						overriding_plate_is_on_left ? stat.get_right_plate_velocity() : stat.get_left_plate_velocity();
				if (!subducting_plate_velocity)
				{
					continue;
				}

				// The boundary normal is to the left of the sub-segment; make it point to the overriding plate.
				const GPlatesMaths::Vector3D normal_to_overriding_plate = overriding_plate_is_on_left
						? GPlatesMaths::Vector3D(stat.get_boundary_normal())
						: -GPlatesMaths::Vector3D(stat.get_boundary_normal());

				// Positive = trench moves away from the overriding plate = retreat.
				const double trench_migration =
						-dot(stat.get_boundary_velocity(), normal_to_overriding_plate).dval();

				trench_migrations.push_back(std::make_pair(trench_migration, stat.get_boundary_length()));
			}
		}
		else if (feature->feature_type() == MID_OCEAN_RIDGE)
		{
			for (const PlateBoundaryStat &stat : sub_segment_stats.second)
			{
				// Needs plates on both sides.
				const boost::optional<GPlatesMaths::Vector3D> relative_velocity = stat.get_convergence_velocity();
				if (!relative_velocity ||
					relative_velocity->is_zero_magnitude())
				{
					continue;
				}

				// Deviation of the spreading direction from the ridge normal line, in [0, 90] degrees.
				double deviation = std::fabs(stat.get_convergence_velocity_obliquity());
				if (deviation > GPlatesMaths::HALF_PI)
				{
					deviation = GPlatesMaths::PI - deviation;
				}
				if (deviation > FRAME_BOUNDARY_TRANSFORM_DEVIATION_RADIANS)
				{
					continue;  // transform-like
				}

				spreading_rates.push_back(std::make_pair(
						relative_velocity->magnitude().dval(),
						stat.get_boundary_length()));
			}
		}
	}

	if (!trench_migrations.empty())
	{
		result.trench_migration_mean_abs_cm_per_yr = weighted_mean(trench_migrations, true/*absolute_values*/);
		result.trench_migration_mean_cm_per_yr = weighted_mean(trench_migrations, false/*absolute_values*/);
		result.trench_migration_std_cm_per_yr = weighted_std(trench_migrations);
		result.subduction_length_km = weighted_sum(trench_migrations) * GPlatesUtils::Earth::MEAN_RADIUS_KMS;
		result.num_trench_samples = static_cast<int>(trench_migrations.size());
	}

	if (!spreading_rates.empty())
	{
		result.spreading_rate_median_cm_per_yr = weighted_median(spreading_rates);
		result.ridge_length_km = weighted_sum(spreading_rates) * GPlatesUtils::Earth::MEAN_RADIUS_KMS;
		result.num_ridge_samples = static_cast<int>(spreading_rates.size());
	}

	return result;
}
