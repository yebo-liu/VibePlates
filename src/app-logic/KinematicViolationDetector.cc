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

#include <cmath>
#include <list>
#include <map>
#include <set>
#include <boost/foreach.hpp>
#include <QDebug>

#include "KinematicViolationDetector.h"

#include "AbsoluteFrameStats.h"
#include "ApplicationState.h"
#include "PlateBoundaryStats.h"
#include "Reconstruction.h"
#include "ReconstructionGeometryUtils.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalLine.h"
#include "ResolvedTopologicalNetwork.h"
#include "ResolvedTopologicalSection.h"
#include "ResolvedTopologicalSharedSubSegment.h"
#include "TopologyGeometryResolverLayerProxy.h"
#include "TopologyNetworkResolverLayerProxy.h"
#include "TopologyPointLocation.h"
#include "TopologyUtils.h"

#include "maths/FiniteRotation.h"
#include "maths/MathsUtils.h"
#include "maths/PolygonOnSphere.h"
#include "maths/UnitQuaternion3D.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/Enumeration.h"
#include "property-values/EnumerationContent.h"
#include "property-values/EnumerationType.h"
#include "property-values/XsString.h"

#include "utils/Earth.h"
#include "utils/UnicodeStringUtils.h"


namespace
{
	/**
	 * When the gpml:subductionPolarity property is missing or "Unknown" on a SubductionZone
	 * sub-segment feature, fall back to the original "left plate is the overriding plate"
	 * convention. This preserves behaviour for legacy topologies that were authored with
	 * that implicit convention. Set to false to skip the check entirely (with a warning)
	 * for sub-segments without an explicit polarity.
	 */
	const bool USE_LEFT_IS_OVERRIDING_FALLBACK = true;

	/**
	 * Sample spacing of the original convergent/divergent checks (~10 degrees). One violation
	 * point per sub-segment is enough to flag a plate. Kept as it was so these results do not
	 * depend on the other rules.
	 */
	const double CONVERGENCE_POINT_SPACING_RADIANS = 0.175;

	/**
	 * Sample spacing of the other boundary rules (~1 degree, ~110 km): transforms and ridge
	 * segments are often only a few hundred km long.
	 */
	const double BOUNDARY_RULE_POINT_SPACING_RADIANS = GPlatesMaths::convert_deg_to_rad(1.0);

	/**
	 * A sample on a mid-ocean ridge whose relative motion is more than this oblique to the ridge
	 * normal is on a transform segment of the ridge (staircase ridges keep their transform offsets
	 * in the MidOceanRidge feature) and is not checked for ridge obliquity. Same as the default of
	 * ptt/gplately (separate_ridge_transform_segments, 45 degrees).
	 */
	const double RIDGE_TRANSFORM_SEGMENT_CUTOFF_DEGREES = 45.0;

	/**
	 * Ridge and transform directions are not checked where the plates move apart slower than this
	 * (cm/yr): the direction of (almost) no relative motion is meaningless (two plates with the same
	 * rotation, eg, differ only by rounding).
	 */
	const double MIN_RELATIVE_RATE_FOR_DIRECTION_CM_PER_YR = 0.1;

	//! Velocity for plate speeds and boundary stats: 1 Myr, t+1 -> t (same as PlateBoundaryStats).
	const double VELOCITY_DELTA_TIME = 1.0;
	const GPlatesAppLogic::VelocityDeltaTime::Type VELOCITY_DELTA_TIME_TYPE =
			GPlatesAppLogic::VelocityDeltaTime::T_PLUS_DELTA_T_TO_T;


	bool
	is_feature_type(
			const GPlatesModel::FeatureType &feature_type,
			const char *gpml_name)
	{
		return feature_type == GPlatesModel::FeatureType::create_gpml(gpml_name);
	}


	/**
	 * Boundary feature types whose two adjacent plates are expected to be converging.
	 */
	bool
	is_convergent_boundary_type(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType subduction_zone_type =
				GPlatesModel::FeatureType::create_gpml("SubductionZone");
		static const GPlatesModel::FeatureType orogenic_belt_type =
				GPlatesModel::FeatureType::create_gpml("OrogenicBelt");

		return feature_type == subduction_zone_type ||
				feature_type == orogenic_belt_type;
	}


	/**
	 * Boundary feature types whose two adjacent plates are expected to be diverging.
	 */
	bool
	is_divergent_boundary_type(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType mid_ocean_ridge_type =
				GPlatesModel::FeatureType::create_gpml("MidOceanRidge");
		static const GPlatesModel::FeatureType continental_rift_type =
				GPlatesModel::FeatureType::create_gpml("ContinentalRift");

		return feature_type == mid_ocean_ridge_type ||
				feature_type == continental_rift_type;
	}


	bool
	is_subduction_zone(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType subduction_zone_type =
				GPlatesModel::FeatureType::create_gpml("SubductionZone");
		return feature_type == subduction_zone_type;
	}


	bool
	is_mid_ocean_ridge(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType mid_ocean_ridge_type =
				GPlatesModel::FeatureType::create_gpml("MidOceanRidge");
		return feature_type == mid_ocean_ridge_type;
	}


	bool
	is_transform(
			const GPlatesModel::FeatureType &feature_type)
	{
		static const GPlatesModel::FeatureType transform_type =
				GPlatesModel::FeatureType::create_gpml("Transform");
		return feature_type == transform_type;
	}


	/**
	 * Result of querying a SubductionZone feature's gpml:subductionPolarity property.
	 */
	enum class SubductionPolarity
	{
		LEFT_IS_OVERRIDING,
		RIGHT_IS_OVERRIDING,
		UNKNOWN_OR_ABSENT
	};


	/**
	 * Read the gpml:subductionPolarity property of @a feature.
	 *
	 * Returns @c LEFT_IS_OVERRIDING if polarity is "Left", @c RIGHT_IS_OVERRIDING if "Right",
	 * and @c UNKNOWN_OR_ABSENT if the property is absent, of the wrong type, or set to
	 * "Unknown". The "Left"/"Right" sense is relative to the source feature polyline's
	 * vertex order (the same convention used for n_left in PlateBoundaryStats).
	 */
	SubductionPolarity
	get_subduction_polarity(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesModel::PropertyName subduction_polarity_property_name =
				GPlatesModel::PropertyName::create_gpml("subductionPolarity");

		boost::optional<GPlatesPropertyValues::Enumeration::non_null_ptr_to_const_type> polarity_value =
				GPlatesModel::get_property_value<GPlatesPropertyValues::Enumeration>(
						feature, subduction_polarity_property_name);
		if (!polarity_value)
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesPropertyValues::EnumerationType subduction_polarity_enumeration_type =
				GPlatesPropertyValues::EnumerationType::create_gpml("SubductionPolarityEnumeration");
		if (!subduction_polarity_enumeration_type.is_equal_to(polarity_value.get()->get_type()))
		{
			return SubductionPolarity::UNKNOWN_OR_ABSENT;
		}

		static const GPlatesPropertyValues::EnumerationContent left_value("Left");
		static const GPlatesPropertyValues::EnumerationContent right_value("Right");

		if (left_value.is_equal_to(polarity_value.get()->get_value()))
		{
			return SubductionPolarity::LEFT_IS_OVERRIDING;
		}
		if (right_value.is_equal_to(polarity_value.get()->get_value()))
		{
			return SubductionPolarity::RIGHT_IS_OVERRIDING;
		}

		// "Unknown" or anything else.
		return SubductionPolarity::UNKNOWN_OR_ABSENT;
	}


	/**
	 * Try to extract a plate ID from a TopologyPointLocation (left or right plate at a boundary point).
	 */
	boost::optional<GPlatesModel::integer_plate_id_type>
	get_plate_id_from_location(
			const GPlatesAppLogic::TopologyPointLocation &location)
	{
		// Check if point is in a resolved boundary (rigid plate).
		boost::optional<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> boundary =
				location.located_in_resolved_boundary();
		if (boundary)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(boundary->get());
		}

		// Check if point is in a resolved network (deforming region).
		boost::optional<GPlatesAppLogic::TopologyPointLocation::network_location_type> network_loc =
				location.located_in_resolved_network();
		if (network_loc)
		{
			return GPlatesAppLogic::ReconstructionGeometryUtils::get_plate_id(
					network_loc->first.get());
		}

		return boost::none;
	}


	QString
	get_feature_id_string(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}
		return GPlatesUtils::make_qstring_from_icu_string(feature->feature_id().get());
	}


	QString
	get_feature_name(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(
						feature, GPlatesModel::PropertyName::create_gml("name"));
		return name ? name.get()->get_value().get().qstring() : QString();
	}


	/**
	 * The worst violating sample of one rule along one sub-segment (and boundary feature).
	 */
	struct WorstSample
	{
		const GPlatesAppLogic::PlateBoundaryStat *stat = NULL;
		double value = 0.0;
		double magnitude = -1.0;
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		boost::optional<GPlatesModel::integer_plate_id_type> other_plate_id;
		unsigned int num_violating = 0;
		unsigned int num_checked = 0;
	};


	/**
	 * Adds @a violation unless it is already there - when two active topology layers resolve the
	 * same plates, their boundaries are sampled twice.
	 */
	void
	add_unique_violation(
			GPlatesAppLogic::KinematicViolationResult &result,
			const GPlatesAppLogic::KinematicViolation &violation)
	{
		for (const GPlatesAppLogic::KinematicViolation &existing : result.violations)
		{
			if (existing.type == violation.type &&
				existing.feature_id == violation.feature_id &&
				existing.plate_id == violation.plate_id &&
				existing.other_plate_id == violation.other_plate_id &&
				dot(existing.location.position_vector(), violation.location.position_vector()).dval() > 1.0 - 1e-12)
			{
				return;
			}
		}
		result.violations.push_back(violation);
	}


	void
	add_violation(
			GPlatesAppLogic::KinematicViolationResult &result,
			GPlatesAppLogic::KinematicViolationType type,
			const WorstSample &worst,
			double limit)
	{
		if (worst.num_violating == 0 || worst.stat == NULL)
		{
			return;
		}

		GPlatesAppLogic::KinematicViolation violation;
		violation.type = type;
		violation.location = worst.stat->get_boundary_point();
		violation.value = worst.value;
		violation.limit = limit;
		violation.magnitude = worst.magnitude;
		violation.plate_id = worst.plate_id;
		violation.other_plate_id = worst.other_plate_id;
		const GPlatesModel::FeatureHandle::weak_ref feature = worst.stat->get_boundary_feature();
		violation.feature_id = get_feature_id_string(feature);
		violation.feature_name = get_feature_name(feature);
		violation.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
				worst.stat->get_shared_sub_segment()->get_shared_sub_segment_geometry());
		violation.num_violating_samples = worst.num_violating;
		violation.num_samples = worst.num_checked;
		add_unique_violation(result, violation);
	}


	/**
	 * Flags the plates on both sides of @a stat with @a type.
	 */
	void
	flag_plates_at_sample(
			GPlatesAppLogic::KinematicViolationResult &result,
			GPlatesAppLogic::KinematicViolationType type,
			const GPlatesAppLogic::PlateBoundaryStat &stat)
	{
		std::set<GPlatesModel::integer_plate_id_type> &plate_ids = result.violation_plate_ids[type];

		const boost::optional<GPlatesModel::integer_plate_id_type> left_plate_id =
				get_plate_id_from_location(stat.get_left_plate());
		const boost::optional<GPlatesModel::integer_plate_id_type> right_plate_id =
				get_plate_id_from_location(stat.get_right_plate());
		if (left_plate_id)
		{
			plate_ids.insert(*left_plate_id);
		}
		if (right_plate_id)
		{
			plate_ids.insert(*right_plate_id);
		}
	}


	typedef std::map<
			GPlatesAppLogic::ResolvedTopologicalSharedSubSegment::non_null_ptr_type,
			std::vector<GPlatesAppLogic::PlateBoundaryStat>>
					boundary_stats_map_type;


	/**
	 * The original convergent/divergent checks (unchanged flagging: the plates on both sides of the
	 * first violating sample of each sub-segment). Also records the worst sample of each
	 * sub-segment for the violation list.
	 */
	void
	check_convergence(
			GPlatesAppLogic::KinematicViolationResult &result,
			const boundary_stats_map_type &boundary_stats)
	{
		using namespace GPlatesAppLogic;

		// Track features for which we've already emitted a "missing polarity" warning,
		// to avoid spamming the console.
		std::set<GPlatesModel::FeatureId> warned_missing_polarity_features;

		for (const auto &stats_entry : boundary_stats)
		{
			const std::vector<PlateBoundaryStat> &stats = stats_entry.second;
			if (stats.empty())
			{
				continue;
			}

			// Get the feature type of the boundary section from the first stat point.
			const GPlatesModel::FeatureHandle::weak_ref boundary_feature = stats.front().get_boundary_feature();
			if (!boundary_feature.is_valid())
			{
				continue;
			}

			const GPlatesModel::FeatureType feature_type = boundary_feature->feature_type();

			const bool expect_convergent = is_convergent_boundary_type(feature_type);
			const bool expect_divergent = is_divergent_boundary_type(feature_type);

			if (!expect_convergent && !expect_divergent)
			{
				continue;
			}

			// For SubductionZone sub-segments, look up gpml:subductionPolarity once per segment
			// to determine which adjacent plate is the overriding one. This makes the check
			// independent of polyline vertex order. Other convergent/divergent feature types
			// (OrogenicBelt, MidOceanRidge, ContinentalRift) don't carry a polarity property
			// and use the polyline-direction-based convergence check.
			const bool use_polarity = expect_convergent && is_subduction_zone(feature_type);
			SubductionPolarity polarity = SubductionPolarity::UNKNOWN_OR_ABSENT;
			if (use_polarity)
			{
				polarity = get_subduction_polarity(boundary_feature);

				if (polarity == SubductionPolarity::UNKNOWN_OR_ABSENT &&
					warned_missing_polarity_features.insert(boundary_feature->feature_id()).second)
				{
					qWarning() << "KinematicViolationDetector: SubductionZone feature has no usable"
							" gpml:subductionPolarity (Left/Right) property; "
							<< (USE_LEFT_IS_OVERRIDING_FALLBACK
									? "falling back to 'left plate is overriding' convention."
									: "skipping kinematic check for this feature.");
					qWarning() << "  feature id ="
							<< GPlatesUtils::make_qstring_from_icu_string(
									boundary_feature->feature_id().get());
				}
			}

			if (use_polarity &&
				polarity == SubductionPolarity::UNKNOWN_OR_ABSENT &&
				!USE_LEFT_IS_OVERRIDING_FALLBACK)
			{
				// Polarity is missing and fallback is disabled - skip this segment.
				continue;
			}

			const KinematicViolationType violation_type =
					expect_convergent ? CONVERGENT_VIOLATION : DIVERGENT_VIOLATION;

			bool flagged_plates = false;
			WorstSample worst;

			// Check each sampled point along this sub-segment.
			BOOST_FOREACH(const PlateBoundaryStat &stat, stats)
			{
				// Convergence rate (cm/yr, negative = diverging) at this sample.
				double convergence_rate;
				boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
				boost::optional<GPlatesModel::integer_plate_id_type> other_plate_id;

				if (use_polarity &&
					(polarity == SubductionPolarity::LEFT_IS_OVERRIDING ||
					 polarity == SubductionPolarity::RIGHT_IS_OVERRIDING))
				{
					// Polarity-aware convergence check.
					//
					//   v_rel       = v_subducting - v_overriding
					//   n_overriding = unit normal pointing into the overriding plate's interior
					//                  (n_left if polarity=Left, -n_left if polarity=Right)
					//   residual    = max(0, -v_rel . n_overriding)
					//
					// residual == 0 means the subducting plate is moving into the overriding plate
					// (genuine convergence) - no violation. residual > 0 means the subducting plate
					// is moving away from the overriding plate (divergence) - flag as violation.
					const boost::optional<GPlatesMaths::Vector3D> &v_left = stat.get_left_plate_velocity();
					const boost::optional<GPlatesMaths::Vector3D> &v_right = stat.get_right_plate_velocity();
					if (!v_left || !v_right)
					{
						// No plate on one side - skip this sample.
						continue;
					}

					const bool left_is_overriding = (polarity == SubductionPolarity::LEFT_IS_OVERRIDING);
					const GPlatesMaths::Vector3D &v_overriding = left_is_overriding ? v_left.get() : v_right.get();
					const GPlatesMaths::Vector3D &v_subducting = left_is_overriding ? v_right.get() : v_left.get();

					const GPlatesMaths::Vector3D n_left(stat.get_boundary_normal());
					const GPlatesMaths::Vector3D n_overriding = left_is_overriding ? n_left : -n_left;

					const GPlatesMaths::Vector3D v_rel = v_subducting - v_overriding;
					convergence_rate = dot(v_rel, n_overriding).dval();

					const boost::optional<GPlatesModel::integer_plate_id_type> left_plate_id =
							get_plate_id_from_location(stat.get_left_plate());
					const boost::optional<GPlatesModel::integer_plate_id_type> right_plate_id =
							get_plate_id_from_location(stat.get_right_plate());
					plate_id = left_is_overriding ? right_plate_id : left_plate_id;  // subducting
					other_plate_id = left_is_overriding ? left_plate_id : right_plate_id;
				}
				else
				{
					// Polyline-direction-based fallback. Used for:
					//   - non-subduction convergent boundaries (OrogenicBelt)
					//   - all divergent boundaries (MidOceanRidge, ContinentalRift)
					//   - SubductionZones with missing/Unknown polarity, when fallback is enabled
					const double conv_ortho = stat.get_convergence_velocity_orthogonal();
					if (std::isnan(conv_ortho))
					{
						continue;
					}
					convergence_rate = conv_ortho;
					plate_id = get_plate_id_from_location(stat.get_left_plate());
					other_plate_id = get_plate_id_from_location(stat.get_right_plate());
				}

				// Rate in the wrong direction (> 0 is a violation).
				const double wrong_way_rate = expect_convergent ? -convergence_rate : convergence_rate;

				++worst.num_checked;
				if (!(wrong_way_rate > 0.0))
				{
					continue;
				}

				++worst.num_violating;
				if (wrong_way_rate > worst.magnitude)
				{
					worst.stat = &stat;
					worst.value = convergence_rate;
					worst.magnitude = wrong_way_rate;
					worst.plate_id = plate_id;
					worst.other_plate_id = other_plate_id;
				}

				// One violation point is enough to flag this sub-segment's plates
				// (the plates on both sides of the *first* violating sample, as always).
				if (!flagged_plates)
				{
					flag_plates_at_sample(result, violation_type, stat);
					flagged_plates = true;
				}
			}

			add_violation(result, violation_type, worst, 0.0/*limit*/);
		}
	}


	/**
	 * Ridge obliquity, transform parallelism and absolute-flow subduction checks.
	 */
	void
	check_boundary_rules(
			GPlatesAppLogic::KinematicViolationResult &result,
			const boundary_stats_map_type &boundary_stats,
			const GPlatesAppLogic::KinematicRuleSettings &settings)
	{
		using namespace GPlatesAppLogic;

		for (const auto &stats_entry : boundary_stats)
		{
			const std::vector<PlateBoundaryStat> &stats = stats_entry.second;

			// Worst sample per (rule, boundary feature) along this sub-segment. A sub-segment of a
			// resolved topological *line* can have a different boundary feature at each sample.
			std::map<std::pair<int, const GPlatesModel::FeatureHandle *>, WorstSample> worst_samples;

			BOOST_FOREACH(const PlateBoundaryStat &stat, stats)
			{
				const GPlatesModel::FeatureHandle::weak_ref boundary_feature = stat.get_boundary_feature();
				if (!boundary_feature.is_valid())
				{
					continue;
				}
				const GPlatesModel::FeatureType feature_type = boundary_feature->feature_type();

				const boost::optional<GPlatesMaths::Vector3D> &v_left = stat.get_left_plate_velocity();
				const boost::optional<GPlatesMaths::Vector3D> &v_right = stat.get_right_plate_velocity();
				if (!v_left || !v_right)
				{
					continue;
				}

				// A boundary between two parts of one plate (a rigid plate and a deforming network with
				// the same plate ID, eg) is not a plate boundary for these rules.
				const boost::optional<GPlatesModel::integer_plate_id_type> left_plate_id =
						get_plate_id_from_location(stat.get_left_plate());
				const boost::optional<GPlatesModel::integer_plate_id_type> right_plate_id =
						get_plate_id_from_location(stat.get_right_plate());
				if (left_plate_id && right_plate_id && left_plate_id.get() == right_plate_id.get())
				{
					continue;
				}

				const GPlatesMaths::Vector3D n_left(stat.get_boundary_normal());

				if (is_subduction_zone(feature_type))
				{
					if (!settings.check_absolute_flow)
					{
						continue;
					}

					// Absolute-flow hinge (vibeplate RULE 2, absolute flavour):
					//   dot(v_subducting_abs, n_overriding) > min rate.
					// Catches "continent runs into stationary ocean", which the relative check misses.
					const SubductionPolarity polarity = get_subduction_polarity(boundary_feature);
					if (polarity == SubductionPolarity::UNKNOWN_OR_ABSENT && !USE_LEFT_IS_OVERRIDING_FALLBACK)
					{
						continue;
					}
					const bool left_is_overriding = (polarity != SubductionPolarity::RIGHT_IS_OVERRIDING);
					const GPlatesMaths::Vector3D &v_subducting = left_is_overriding ? v_right.get() : v_left.get();
					const GPlatesMaths::Vector3D n_overriding = left_is_overriding ? n_left : -n_left;

					const double trenchward_rate = dot(v_subducting, n_overriding).dval();

					WorstSample &worst = worst_samples[std::make_pair(
							int(ABSOLUTE_FLOW_VIOLATION), boundary_feature.handle_ptr())];
					++worst.num_checked;
					if (trenchward_rate > settings.absolute_flow_min_rate_cm_per_yr)
					{
						continue;
					}

					const double shortfall = settings.absolute_flow_min_rate_cm_per_yr - trenchward_rate;
					++worst.num_violating;
					if (shortfall > worst.magnitude)
					{
						worst.stat = &stat;
						worst.value = trenchward_rate;
						worst.magnitude = shortfall;
						worst.plate_id = left_is_overriding ? right_plate_id : left_plate_id;  // subducting
						worst.other_plate_id = left_is_overriding ? left_plate_id : right_plate_id;
					}
					if (worst.num_violating == 1)
					{
						flag_plates_at_sample(result, ABSOLUTE_FLOW_VIOLATION, stat);
					}

					continue;
				}

				const bool is_ridge = is_mid_ocean_ridge(feature_type);
				const bool is_transform_fault = is_transform(feature_type);
				if (!(is_ridge && settings.check_ridge_obliquity) &&
					!(is_transform_fault && settings.check_transform_parallelism))
				{
					continue;
				}

				// Relative motion (right plate relative to left plate).
				const GPlatesMaths::Vector3D v_rel = v_right.get() - v_left.get();
				if (!(v_rel.magnitude().dval() > MIN_RELATIVE_RATE_FOR_DIRECTION_CM_PER_YR))
				{
					// No (or almost no) relative motion, so no direction to check.
					continue;
				}

				// Angle between the line of relative motion and the boundary normal, in [0, 90] degrees.
				const double cos_angle_to_normal = std::fabs(dot(v_rel.get_normalisation(), n_left).dval());
				const double angle_to_normal_degrees = GPlatesMaths::convert_rad_to_deg(
						std::acos((std::min)(1.0, cos_angle_to_normal)));

				KinematicViolationType type;
				double value;
				double limit;
				if (is_ridge)
				{
					// RULE 1 (ridge orthogonality). Transform segments of a staircase ridge are skipped.
					if (angle_to_normal_degrees > RIDGE_TRANSFORM_SEGMENT_CUTOFF_DEGREES)
					{
						continue;
					}
					type = RIDGE_OBLIQUITY_VIOLATION;
					value = angle_to_normal_degrees;
					limit = settings.ridge_obliquity_limit_degrees;
				}
				else
				{
					// Transform parallelism: relative motion parallel to the transform strike.
					type = TRANSFORM_VIOLATION;
					value = 90.0 - angle_to_normal_degrees;
					limit = settings.transform_parallelism_limit_degrees;
				}

				WorstSample &worst = worst_samples[std::make_pair(int(type), boundary_feature.handle_ptr())];
				++worst.num_checked;
				if (!(value > limit))
				{
					continue;
				}

				++worst.num_violating;
				if (value > worst.magnitude)
				{
					worst.stat = &stat;
					worst.value = value;
					worst.magnitude = value;
					worst.plate_id = left_plate_id;
					worst.other_plate_id = right_plate_id;
				}
				if (worst.num_violating == 1)
				{
					flag_plates_at_sample(result, type, stat);
				}
			}

			for (const auto &worst_entry : worst_samples)
			{
				const KinematicViolationType type = static_cast<KinematicViolationType>(worst_entry.first.first);
				const double limit =
						(type == ABSOLUTE_FLOW_VIOLATION) ? settings.absolute_flow_min_rate_cm_per_yr :
						(type == RIDGE_OBLIQUITY_VIOLATION) ? settings.ridge_obliquity_limit_degrees :
						settings.transform_parallelism_limit_degrees;
				add_violation(result, type, worst_entry.second, limit);
			}
		}
	}


	/**
	 * The fastest point of a rigidly rotating plate polygon and its speed.
	 *
	 * For angular velocity w (rad/Myr) about axis a, the speed at r is |w| R sin(angle(a, r)). Over
	 * the polygon that is largest on the great circle G perpendicular to a, if the polygon reaches
	 * it, otherwise at a vertex (along a great-circle arc shorter than 180 degrees r.a does not pass
	 * through an extremum without changing sign, so the closest approach to G is at an end).
	 * G is connected, so if no edge crosses it, it is entirely inside or entirely outside.
	 */
	std::pair<GPlatesMaths::PointOnSphere, double/*sine*/>
	get_fastest_point(
			const GPlatesMaths::PolygonOnSphere &polygon,
			const GPlatesMaths::UnitVector3D &axis)
	{
		using namespace GPlatesMaths;

		boost::optional<PointOnSphere> crossing_point;
		boost::optional<PointOnSphere> best_vertex;
		double best_sine = -1.0;

		PolygonOnSphere::ring_const_iterator edge_iter = polygon.exterior_ring_begin();
		const PolygonOnSphere::ring_const_iterator edge_end = polygon.exterior_ring_end();
		for ( ; edge_iter != edge_end; ++edge_iter)
		{
			const UnitVector3D &p = edge_iter->start_point().position_vector();
			const UnitVector3D &q = edge_iter->end_point().position_vector();
			const double dp = dot(p, axis).dval();
			const double dq = dot(q, axis).dval();

			const double sine = std::sqrt((std::max)(0.0, 1.0 - dp * dp));
			if (sine > best_sine)
			{
				best_sine = sine;
				best_vertex = edge_iter->start_point();
			}

			if (!crossing_point &&
				((dp <= 0.0 && dq > 0.0) || (dp >= 0.0 && dq < 0.0)))
			{
				// r = dq p - dp q is on the arc from p to q (both coefficients have the same sign)
				// and r.a = 0.
				const Vector3D r = dq * Vector3D(p) - dp * Vector3D(q);
				if (!r.is_zero_magnitude())
				{
					crossing_point = PointOnSphere(r.get_normalisation());
				}
			}
		}

		if (crossing_point)
		{
			return std::make_pair(crossing_point.get(), 1.0);
		}

		// No edge crosses G - see if G is inside the polygon (test one point of G).
		const UnitVector3D point_on_g = generate_perpendicular(axis);
		if (polygon.is_point_in_polygon(PointOnSphere(point_on_g)))
		{
			return std::make_pair(PointOnSphere(point_on_g), 1.0);
		}

		if (!best_vertex)
		{
			return std::make_pair(PointOnSphere(polygon.get_boundary_centroid()), 0.0);
		}
		return std::make_pair(best_vertex.get(), best_sine);
	}


	void
	check_plate_speeds(
			GPlatesAppLogic::KinematicViolationResult &result,
			const std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries,
			GPlatesModel::integer_plate_id_type anchor_plate_id,
			const double &reconstruction_time,
			const GPlatesAppLogic::KinematicRuleSettings &settings)
	{
		using namespace GPlatesAppLogic;

		// Stage rotations of each plate (several polygons can share a plate ID).
		std::map<GPlatesModel::integer_plate_id_type, GPlatesMaths::FiniteRotation> stage_rotations;

		for (const ResolvedTopologicalBoundary::non_null_ptr_to_const_type &resolved_boundary : resolved_boundaries)
		{
			const boost::optional<GPlatesModel::integer_plate_id_type> plate_id = resolved_boundary->plate_id();
			if (!plate_id)
			{
				continue;
			}

			auto stage_iter = stage_rotations.find(plate_id.get());
			if (stage_iter == stage_rotations.end())
			{
				stage_iter = stage_rotations.insert(std::make_pair(
						plate_id.get(),
						calculate_plate_stage_rotation(
								resolved_boundary->get_reconstruction_tree_creator(),
								plate_id.get(),
								anchor_plate_id,
								reconstruction_time,
								VELOCITY_DELTA_TIME,
								VELOCITY_DELTA_TIME_TYPE))).first;
			}

			const GPlatesMaths::UnitQuaternion3D &quat = stage_iter->second.unit_quat();
			if (GPlatesMaths::represents_identity_rotation(quat))
			{
				continue;
			}
			const GPlatesMaths::UnitQuaternion3D::RotationParams rotation_params =
					quat.get_rotation_params(stage_iter->second.axis_hint());

			// Angular speed (rad/Myr) -> km/Myr at the surface -> cm/yr (1 km/Myr = 0.1 cm/yr).
			const double angular_speed = std::fabs(rotation_params.angle.dval()) / VELOCITY_DELTA_TIME;
			const double max_possible_speed =
					angular_speed * GPlatesUtils::Earth::EQUATORIAL_RADIUS_KMS * 0.1;
			if (!(max_possible_speed > settings.plate_speed_limit_cm_per_yr))
			{
				continue;
			}

			const GPlatesMaths::PolygonOnSphere &polygon = *resolved_boundary->resolved_topology_boundary();
			const std::pair<GPlatesMaths::PointOnSphere, double> fastest_point =
					get_fastest_point(polygon, rotation_params.axis);
			const double speed = max_possible_speed * fastest_point.second;
			if (!(speed > settings.plate_speed_limit_cm_per_yr))
			{
				continue;
			}

			result.violation_plate_ids[PLATE_SPEED_VIOLATION].insert(plate_id.get());

			GPlatesModel::FeatureHandle::weak_ref feature;
			if (resolved_boundary->get_feature_ref().is_valid())
			{
				feature = resolved_boundary->get_feature_ref();
			}

			KinematicViolation violation;
			violation.type = PLATE_SPEED_VIOLATION;
			violation.location = fastest_point.first;
			violation.value = speed;
			violation.limit = settings.plate_speed_limit_cm_per_yr;
			violation.magnitude = speed;
			violation.plate_id = plate_id;
			violation.feature_id = get_feature_id_string(feature);
			violation.feature_name = get_feature_name(feature);
			violation.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
					resolved_boundary->resolved_topology_boundary());
			violation.num_violating_samples = 1;
			violation.num_samples = 1;
			add_unique_violation(result, violation);
		}
	}
}


GPlatesAppLogic::KinematicRuleSettings
GPlatesAppLogic::KinematicRuleSettings::convergence_only()
{
	KinematicRuleSettings settings;
	settings.check_ridge_obliquity = false;
	settings.check_transform_parallelism = false;
	settings.check_absolute_flow = false;
	settings.check_plate_speed = false;
	return settings;
}


GPlatesAppLogic::KinematicRuleSettings
GPlatesAppLogic::KinematicRuleSettings::extended_rules()
{
	KinematicRuleSettings settings;
	settings.check_ridge_obliquity = true;
	settings.check_transform_parallelism = true;
	settings.check_plate_speed = true;
	return settings;
}


GPlatesAppLogic::KinematicRuleSettings
GPlatesAppLogic::KinematicRuleSettings::all_rules()
{
	KinematicRuleSettings settings = extended_rules();
	settings.check_absolute_flow = true;
	return settings;
}


bool
GPlatesAppLogic::KinematicRuleSettings::operator==(
		const KinematicRuleSettings &other) const
{
	using GPlatesMaths::are_almost_exactly_equal;

	return check_ridge_obliquity == other.check_ridge_obliquity &&
			are_almost_exactly_equal(ridge_obliquity_limit_degrees, other.ridge_obliquity_limit_degrees) &&
			check_transform_parallelism == other.check_transform_parallelism &&
			are_almost_exactly_equal(transform_parallelism_limit_degrees, other.transform_parallelism_limit_degrees) &&
			check_absolute_flow == other.check_absolute_flow &&
			are_almost_exactly_equal(absolute_flow_min_rate_cm_per_yr, other.absolute_flow_min_rate_cm_per_yr) &&
			check_plate_speed == other.check_plate_speed &&
			are_almost_exactly_equal(plate_speed_limit_cm_per_yr, other.plate_speed_limit_cm_per_yr);
}


boost::optional<GPlatesAppLogic::KinematicViolationType>
GPlatesAppLogic::KinematicViolationResult::get_plate_violation_type(
		GPlatesModel::integer_plate_id_type plate_id) const
{
	for (int type = 0; type < NUM_KINEMATIC_VIOLATION_TYPES; ++type)
	{
		if (violation_plate_ids[type].find(plate_id) != violation_plate_ids[type].end())
		{
			return static_cast<KinematicViolationType>(type);
		}
	}
	return boost::none;
}


GPlatesAppLogic::KinematicViolationResult
GPlatesAppLogic::detect_kinematic_violations(
		ApplicationState &application_state)
{
	return detect_kinematic_violations(
			application_state,
			KinematicRuleSettings::convergence_only(),
			application_state.get_current_reconstruction_time());
}


GPlatesAppLogic::KinematicViolationResult
GPlatesAppLogic::detect_kinematic_violations(
		ApplicationState &application_state,
		const KinematicRuleSettings &settings,
		const double &reconstruction_time)
{
	KinematicViolationResult result;

	const Reconstruction &reconstruction = application_state.get_current_reconstruction();

	// Gather resolved topological boundaries from all active topology layers.
	std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> topo_geom_layer_proxies;
	reconstruction.get_active_layer_outputs<TopologyGeometryResolverLayerProxy>(topo_geom_layer_proxies);

	std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> resolved_boundaries;
	BOOST_FOREACH(
			const TopologyGeometryResolverLayerProxy::non_null_ptr_type &proxy,
			topo_geom_layer_proxies)
	{
		proxy->get_resolved_topological_boundaries(resolved_boundaries, reconstruction_time);
	}

	// Gather resolved topological networks.
	std::vector<TopologyNetworkResolverLayerProxy::non_null_ptr_type> topo_net_layer_proxies;
	reconstruction.get_active_layer_outputs<TopologyNetworkResolverLayerProxy>(topo_net_layer_proxies);

	std::vector<ResolvedTopologicalNetwork::non_null_ptr_type> resolved_networks;
	BOOST_FOREACH(
			const TopologyNetworkResolverLayerProxy::non_null_ptr_type &proxy,
			topo_net_layer_proxies)
	{
		proxy->get_resolved_topological_networks(resolved_networks, reconstruction_time);
	}

	if (resolved_boundaries.empty() && resolved_networks.empty())
	{
		return result;
	}

	// Convert to const pointers for TopologyUtils.
	std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> const_boundaries(
			resolved_boundaries.begin(), resolved_boundaries.end());
	std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> const_networks(
			resolved_networks.begin(), resolved_networks.end());

	// Plate speeds (rigid plates only).
	if (settings.check_plate_speed)
	{
		check_plate_speeds(
				result,
				const_boundaries,
				application_state.get_current_anchored_plate_id(),
				reconstruction_time,
				settings);
	}

	// Find resolved topological sections (shared sub-segments between plates).
	std::vector<ResolvedTopologicalSection::non_null_ptr_type> resolved_sections;
	TopologyUtils::find_resolved_topological_sections(
			resolved_sections, const_boundaries, const_networks);

	if (!resolved_sections.empty())
	{
		// The original convergent/divergent checks, at ~10 degree spacing.
		boundary_stats_map_type convergence_stats;
		calculate_plate_boundary_stats(
				convergence_stats,
				resolved_sections,
				const_boundaries,
				const_networks,
				reconstruction_time,
				CONVERGENCE_POINT_SPACING_RADIANS);
		check_convergence(result, convergence_stats);

		// The other boundary rules, at ~1 degree spacing, on the sections that can have them
		// (subduction zones, ridges, transforms, and resolved lines made of any of them).
		if (settings.any_boundary_rule())
		{
			std::vector<ResolvedTopologicalSection::non_null_ptr_type> rule_sections;
			for (const ResolvedTopologicalSection::non_null_ptr_type &section : resolved_sections)
			{
				if (dynamic_cast<const ResolvedTopologicalLine *>(section->get_reconstruction_geometry().get()))
				{
					rule_sections.push_back(section);
					continue;
				}

				const GPlatesModel::FeatureHandle::const_weak_ref feature = section->get_feature_ref();
				if (!feature.is_valid())
				{
					continue;
				}
				const GPlatesModel::FeatureType &feature_type = feature->feature_type();
				if ((settings.check_absolute_flow && is_subduction_zone(feature_type)) ||
					(settings.check_ridge_obliquity && is_mid_ocean_ridge(feature_type)) ||
					(settings.check_transform_parallelism && is_transform(feature_type)))
				{
					rule_sections.push_back(section);
				}
			}

			if (!rule_sections.empty())
			{
				boundary_stats_map_type rule_stats;
				calculate_plate_boundary_stats(
						rule_stats,
						rule_sections,
						const_boundaries,
						const_networks,
						reconstruction_time,
						BOUNDARY_RULE_POINT_SPACING_RADIANS);
				check_boundary_rules(result, rule_stats, settings);
			}
		}
	}

	result.convergent_violation_plate_ids = result.violation_plate_ids[CONVERGENT_VIOLATION];
	result.divergent_violation_plate_ids = result.violation_plate_ids[DIVERGENT_VIOLATION];

	return result;
}


namespace
{
	struct KinematicViolationCacheEntry
	{
		//! Only compared, never dereferenced (see @a get_kinematic_violations).
		const GPlatesAppLogic::Reconstruction *reconstruction;
		double reconstruction_time;
		GPlatesAppLogic::KinematicRuleSettings settings;
		boost::shared_ptr<const GPlatesAppLogic::KinematicViolationResult> result;
	};

	/**
	 * A few entries: the colouring and the Problems panel can use different settings, and the
	 * Draw Style dialog previews several styles.
	 */
	std::list<KinematicViolationCacheEntry> &
	get_kinematic_violation_cache()
	{
		static std::list<KinematicViolationCacheEntry> cache;
		return cache;
	}

	const unsigned int MAX_KINEMATIC_VIOLATION_CACHE_ENTRIES = 4;
}


boost::shared_ptr<const GPlatesAppLogic::KinematicViolationResult>
GPlatesAppLogic::get_kinematic_violations(
		ApplicationState &application_state,
		const KinematicRuleSettings &settings,
		const double &reconstruction_time)
{
	std::list<KinematicViolationCacheEntry> &cache = get_kinematic_violation_cache();

	// Every reconstruction (time, anchor, layer or feature change) creates a new Reconstruction,
	// so its address identifies the model state. The new one is created while the old one is still
	// alive (different address), and entries of any other reconstruction are removed as soon as a
	// reconstruction finishes, so a freed address cannot be matched when a later one reuses it.
	static bool connected_to_reconstructions = false;
	if (!connected_to_reconstructions)
	{
		connected_to_reconstructions = true;
		QObject::connect(
				&application_state,
				&ApplicationState::reconstructed,
				&application_state,
				[](ApplicationState &state)
				{
					const Reconstruction *current = &state.get_current_reconstruction();
					get_kinematic_violation_cache().remove_if(
							[current](const KinematicViolationCacheEntry &entry)
							{
								return entry.reconstruction != current;
							});
				});
	}

	const Reconstruction *reconstruction = &application_state.get_current_reconstruction();

	for (std::list<KinematicViolationCacheEntry>::iterator cache_iter = cache.begin();
		cache_iter != cache.end();
		++cache_iter)
	{
		if (cache_iter->reconstruction == reconstruction &&
			GPlatesMaths::are_almost_exactly_equal(cache_iter->reconstruction_time, reconstruction_time) &&
			cache_iter->settings == settings)
		{
			// Most recently used first.
			cache.splice(cache.begin(), cache, cache_iter);
			return cache.front().result;
		}
	}

	// Entries for another reconstruction can never be used again.
	cache.remove_if(
			[reconstruction](const KinematicViolationCacheEntry &entry)
			{
				return entry.reconstruction != reconstruction;
			});

	boost::shared_ptr<const KinematicViolationResult> result(
			new KinematicViolationResult(
					detect_kinematic_violations(application_state, settings, reconstruction_time)));

	cache.push_front(KinematicViolationCacheEntry{ reconstruction, reconstruction_time, settings, result });
	while (cache.size() > MAX_KINEMATIC_VIOLATION_CACHE_ENTRIES)
	{
		cache.pop_back();
	}

	return result;
}


QString
GPlatesAppLogic::get_kinematic_violation_type_name(
		KinematicViolationType type)
{
	switch (type)
	{
	case CONVERGENT_VIOLATION:
		return QObject::tr("Diverging at convergent boundary");
	case DIVERGENT_VIOLATION:
		return QObject::tr("Converging at divergent boundary");
	case ABSOLUTE_FLOW_VIOLATION:
		return QObject::tr("Absolute flow at subduction zone");
	case PLATE_SPEED_VIOLATION:
		return QObject::tr("Plate speed");
	case RIDGE_OBLIQUITY_VIOLATION:
		return QObject::tr("Ridge obliquity");
	case TRANSFORM_VIOLATION:
		return QObject::tr("Transform not parallel to motion");
	default:
		break;
	}
	return QString();
}
