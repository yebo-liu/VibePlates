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
#include <limits>

#include "PointKinematics.h"

#include "AbsoluteFrameStats.h"
#include "GeometryUtils.h"
#include "PlateBoundaryStats.h"
#include "PlateVelocityUtils.h"
#include "ReconstructionGeometryUtils.h"
#include "ResolvedTopologicalSection.h"
#include "ResolvedTopologicalSharedSubSegment.h"
#include "TopologyPointLocation.h"
#include "TopologyUtils.h"
#include "VelocityUnits.h"

#include "maths/CalculateVelocity.h"
#include "maths/GeometryDistance.h"
#include "maths/MathsUtils.h"
#include "maths/PolylineOnSphere.h"
#include "maths/SmallCircleBounds.h"

#include "model/FeatureType.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"
#include "model/QualifiedXmlName.h"

#include "property-values/Enumeration.h"
#include "property-values/EnumerationContent.h"
#include "property-values/EnumerationType.h"
#include "property-values/XsString.h"


namespace
{
	/**
	 * The angle (radians) between two unit vectors.
	 */
	double
	angle_between(
			const GPlatesMaths::UnitVector3D &a,
			const GPlatesMaths::UnitVector3D &b)
	{
		const double cos_angle = dot(a, b).dval();
		return std::acos((std::max)(-1.0, (std::min)(1.0, cos_angle)));
	}


	/**
	 * Reads gpml:subductionPolarity, the same way as KinematicViolationDetector and the renderer's
	 * subduction teeth ("Left"/"Right" relative to the section feature's geometry direction).
	 */
	GPlatesAppLogic::PointKinematics::BoundaryKinematics::Polarity
	get_subduction_polarity(
			const GPlatesModel::FeatureHandle::const_weak_ref &feature)
	{
		typedef GPlatesAppLogic::PointKinematics::BoundaryKinematics BoundaryKinematics;

		static const GPlatesModel::PropertyName subduction_polarity_property_name =
				GPlatesModel::PropertyName::create_gpml("subductionPolarity");
		static const GPlatesPropertyValues::EnumerationType subduction_polarity_enumeration_type =
				GPlatesPropertyValues::EnumerationType::create_gpml("SubductionPolarityEnumeration");
		static const GPlatesPropertyValues::EnumerationContent left_value("Left");
		static const GPlatesPropertyValues::EnumerationContent right_value("Right");

		const boost::optional<GPlatesPropertyValues::Enumeration::non_null_ptr_to_const_type> polarity =
				GPlatesModel::get_property_value<GPlatesPropertyValues::Enumeration>(
						feature, subduction_polarity_property_name);
		if (!polarity ||
			!subduction_polarity_enumeration_type.is_equal_to(polarity.get()->get_type()))
		{
			return BoundaryKinematics::POLARITY_UNKNOWN;
		}

		if (left_value.is_equal_to(polarity.get()->get_value()))
		{
			return BoundaryKinematics::POLARITY_LEFT;
		}
		if (right_value.is_equal_to(polarity.get()->get_value()))
		{
			return BoundaryKinematics::POLARITY_RIGHT;
		}

		return BoundaryKinematics::POLARITY_UNKNOWN;
	}


	/**
	 * Fills in one side of a boundary from a PlateBoundaryStat's left or right plate.
	 */
	GPlatesAppLogic::PointKinematics::BoundaryKinematics::Side
	make_side(
			const GPlatesAppLogic::TopologyPointLocation &location,
			const boost::optional<GPlatesMaths::Vector3D> &velocity,
			const GPlatesMaths::PointOnSphere &point)
	{
		GPlatesAppLogic::PointKinematics::BoundaryKinematics::Side side;
		side.found = false;
		side.is_network = false;
		side.plate_id = 0;
		side.has_plate_id = false;

		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		GPlatesModel::FeatureHandle::const_weak_ref feature;

		if (const boost::optional<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> boundary =
			location.located_in_resolved_boundary())
		{
			side.found = true;
			plate_id = boundary.get()->plate_id();
			feature = boundary.get()->get_feature_ref();
		}
		else if (const boost::optional<GPlatesAppLogic::TopologyPointLocation::network_location_type> network =
				location.located_in_resolved_network())
		{
			side.found = true;
			side.is_network = true;
			plate_id = network->first->plate_id();
			feature = network->first->get_feature_ref();
		}

		if (plate_id)
		{
			side.plate_id = plate_id.get();
			side.has_plate_id = true;
		}
		if (feature.is_valid())
		{
			side.name = GPlatesAppLogic::PointKinematics::get_feature_name(feature);
		}
		if (velocity)
		{
			side.velocity = GPlatesAppLogic::PointKinematics::make_point_velocity(point, velocity.get());
		}

		return side;
	}


	/**
	 * Returns true if @a shared_sub_segment is part of the boundary of a plate or network of @a feature.
	 */
	bool
	is_shared_by_feature(
			const GPlatesAppLogic::ResolvedTopologicalSharedSubSegment &shared_sub_segment,
			const GPlatesModel::FeatureHandle *feature)
	{
		for (const auto &sharing_topology : shared_sub_segment.get_sharing_resolved_topologies())
		{
			const boost::optional<GPlatesModel::FeatureHandle::weak_ref> sharing_feature =
					GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(sharing_topology.resolved_topology);
			if (sharing_feature &&
				sharing_feature->handle_ptr() == feature)
			{
				return true;
			}
		}

		return false;
	}


	/**
	 * Plate boundary statistics at @a distance_along (radians) along @a shared_sub_segment.
	 */
	boost::optional<GPlatesAppLogic::PlateBoundaryStat>
	calculate_plate_boundary_stat(
			const GPlatesAppLogic::ResolvedTopologicalSection &section,
			const GPlatesAppLogic::ResolvedTopologicalSharedSubSegment::non_null_ptr_type &shared_sub_segment,
			const double &distance_along,
			const GPlatesMaths::PointOnSphere &click_point,
			const std::vector<GPlatesAppLogic::ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries,
			const std::vector<GPlatesAppLogic::ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks,
			const double &reconstruction_time)
	{
		using namespace GPlatesAppLogic;

		// A section of just this shared sub-segment, so the statistics are not calculated
		// along the rest of the (possibly long) section.
		const std::vector<ResolvedTopologicalSharedSubSegment::non_null_ptr_type> shared_sub_segments(1, shared_sub_segment);
		const std::vector<ResolvedTopologicalSection::non_null_ptr_type> sections(
				1,
				ResolvedTopologicalSection::create(
						shared_sub_segments.begin(),
						shared_sub_segments.end(),
						section.get_reconstruction_geometry(),
						section.get_feature_ref()));

		const double length = shared_sub_segment->get_shared_sub_segment_geometry()->get_arc_length().dval();

		// One point exactly at 'distance_along': the first point is that far from the start, and the
		// spacing is longer than the whole sub-segment so there is no second point. Keep it a little
		// inside the sub-segment so numerical tolerance cannot push it off the end.
		const double margin = (std::min)(1e-9, 0.25 * length);
		const double first_spacing = (std::max)(margin, (std::min)(distance_along, length - margin));
		const double spacing = 2.0 * length + 1.0;

		std::map<ResolvedTopologicalSharedSubSegment::non_null_ptr_type, std::vector<PlateBoundaryStat>> stats;
		calculate_plate_boundary_stats(
				stats,
				sections,
				resolved_boundaries,
				resolved_networks,
				reconstruction_time,
				spacing,
				first_spacing,
				PointKinematics::VELOCITY_DELTA_TIME,
				PointKinematics::VELOCITY_DELTA_TIME_TYPE,
				VelocityUnits::CMS_PER_YR,
				GPlatesUtils::Earth::EQUATORIAL_RADIUS_KMS,
				true/*include_network_boundaries*/);

		auto stats_iter = stats.find(shared_sub_segment);
		if (stats_iter == stats.end() ||
			stats_iter->second.empty())
		{
			// Fall back to closely spaced points (eg, a zero-length sub-segment) and take the nearest.
			stats.clear();
			const double fine_spacing = (std::max)(1e-6, (std::min)(0.5 * length, 1e-3));
			calculate_plate_boundary_stats(
					stats,
					sections,
					resolved_boundaries,
					resolved_networks,
					reconstruction_time,
					fine_spacing,
					0.0,
					PointKinematics::VELOCITY_DELTA_TIME,
					PointKinematics::VELOCITY_DELTA_TIME_TYPE,
					VelocityUnits::CMS_PER_YR,
					GPlatesUtils::Earth::EQUATORIAL_RADIUS_KMS,
					true/*include_network_boundaries*/);

			stats_iter = stats.find(shared_sub_segment);
			if (stats_iter == stats.end() ||
				stats_iter->second.empty())
			{
				return boost::none;
			}
		}

		const std::vector<PlateBoundaryStat> &sub_segment_stats = stats_iter->second;
		const PlateBoundaryStat *nearest = &sub_segment_stats.front();
		double nearest_distance = angle_between(click_point.position_vector(), nearest->get_boundary_point().position_vector());
		for (const PlateBoundaryStat &stat : sub_segment_stats)
		{
			const double distance = angle_between(click_point.position_vector(), stat.get_boundary_point().position_vector());
			if (distance < nearest_distance)
			{
				nearest = &stat;
				nearest_distance = distance;
			}
		}

		return *nearest;
	}


	QString
	get_unqualified_feature_type(
			const GPlatesModel::FeatureHandle::const_weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}

		return convert_qualified_xml_name_to_qstring(feature->feature_type()).section(':', -1);
	}
}


GPlatesAppLogic::PointKinematics::PointVelocity
GPlatesAppLogic::PointKinematics::make_point_velocity(
		const GPlatesMaths::PointOnSphere &point,
		const GPlatesMaths::Vector3D &velocity_cm_per_yr)
{
	PointVelocity velocity;
	velocity.vector = velocity_cm_per_yr;

	if (velocity_cm_per_yr.is_zero_magnitude())
	{
		velocity.magnitude_cm_per_yr = 0.0;
		velocity.azimuth_degrees = 0.0;
		return velocity;
	}

	const std::pair<GPlatesMaths::real_t, GPlatesMaths::real_t> magnitude_and_azimuth =
			GPlatesMaths::calculate_vector_components_magnitude_and_azimuth(point, velocity_cm_per_yr);

	velocity.magnitude_cm_per_yr = magnitude_and_azimuth.first.dval();

	double azimuth = GPlatesMaths::convert_rad_to_deg(magnitude_and_azimuth.second.dval());
	azimuth = std::fmod(azimuth, 360.0);
	if (azimuth < 0)
	{
		azimuth += 360.0;
	}
	velocity.azimuth_degrees = azimuth;

	return velocity;
}


QString
GPlatesAppLogic::PointKinematics::get_feature_name(
		const GPlatesModel::FeatureHandle::const_weak_ref &feature)
{
	if (!feature.is_valid())
	{
		return QString();
	}

	static const GPlatesModel::PropertyName name_property_name = GPlatesModel::PropertyName::create_gml("name");

	const boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
			GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(feature, name_property_name);
	if (!name)
	{
		return QString();
	}

	return name.get()->get_value().get().qstring().trimmed();
}


GPlatesAppLogic::PointKinematics::PlateLocator::PlateLocator(
		const double &reconstruction_time,
		GPlatesModel::integer_plate_id_type anchor_plate_id) :
	d_reconstruction_time(reconstruction_time),
	d_anchor_plate_id(anchor_plate_id)
{  }


void
GPlatesAppLogic::PointKinematics::PlateLocator::add_resolved_boundaries(
		const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries)
{
	for (const auto &resolved_boundary : resolved_boundaries)
	{
		d_plates.push_back(
				PolygonCandidate{
						resolved_boundary->resolved_topology_boundary(),
						resolved_boundary,
						resolved_boundary->plate_id(),
						resolved_boundary->get_feature_ref()});
	}
}


void
GPlatesAppLogic::PointKinematics::PlateLocator::add_resolved_networks(
		const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks)
{
	d_networks.insert(d_networks.end(), resolved_networks.begin(), resolved_networks.end());
}


void
GPlatesAppLogic::PointKinematics::PlateLocator::add_reconstructed_polygons(
		const std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> &reconstructed_feature_geometries)
{
	for (const auto &rfg : reconstructed_feature_geometries)
	{
		const boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> polygon =
				GeometryUtils::get_polygon_on_sphere(*rfg->reconstructed_geometry());
		if (!polygon)
		{
			continue;
		}

		d_reconstructed_polygons.push_back(
				PolygonCandidate{
						polygon.get(),
						rfg,
						rfg->reconstruction_plate_id(),
						rfg->get_feature_ref()});
	}
}


boost::optional<const GPlatesAppLogic::PointKinematics::PlateLocator::PolygonCandidate &>
GPlatesAppLogic::PointKinematics::PlateLocator::find_containing_polygon(
		const std::vector<PolygonCandidate> &candidates,
		const GPlatesMaths::PointOnSphere &point)
{
	for (const PolygonCandidate &candidate : candidates)
	{
		// Cheap rejection first (the bounding circle is cached in the polygon).
		if (candidate.polygon->get_bounding_small_circle().test(point.position_vector()) ==
			GPlatesMaths::BoundingSmallCircle::OUTSIDE_BOUNDS)
		{
			continue;
		}

		// ADAPTIVE: the polygon builds (and keeps) faster point-in-polygon structures as it is
		// queried repeatedly - which suits the mouse moving over the same plates.
		if (candidate.polygon->is_point_in_polygon(point, GPlatesMaths::PolygonOnSphere::ADAPTIVE))
		{
			return candidate;
		}
	}

	return boost::none;
}


GPlatesAppLogic::PointKinematics::PointVelocity
GPlatesAppLogic::PointKinematics::PlateLocator::calculate_plate_velocity(
		const PolygonCandidate &candidate,
		const GPlatesMaths::PointOnSphere &point) const
{
	// Same as AbsoluteFrameStats (and NetRotationCalculator): no plate ID means plate 0.
	const GPlatesModel::integer_plate_id_type plate_id = candidate.plate_id ? candidate.plate_id.get() : 0;

	auto stage_rotation_iter = d_stage_rotations.find(plate_id);
	if (stage_rotation_iter == d_stage_rotations.end())
	{
		boost::optional<ReconstructionTreeCreator> reconstruction_tree_creator;
		if (const boost::optional<const ResolvedTopologicalBoundary *> resolved_boundary =
			ReconstructionGeometryUtils::get_reconstruction_geometry_derived_type<
					const ResolvedTopologicalBoundary *>(candidate.reconstruction_geometry))
		{
			reconstruction_tree_creator = resolved_boundary.get()->get_reconstruction_tree_creator();
		}
		else if (const boost::optional<const ReconstructedFeatureGeometry *> rfg =
				ReconstructionGeometryUtils::get_reconstruction_geometry_derived_type<
						const ReconstructedFeatureGeometry *>(candidate.reconstruction_geometry))
		{
			reconstruction_tree_creator = rfg.get()->get_reconstruction_tree_creator();
		}

		const GPlatesMaths::FiniteRotation stage_rotation = reconstruction_tree_creator
				? calculate_plate_stage_rotation(
						reconstruction_tree_creator.get(),
						plate_id,
						d_anchor_plate_id,
						d_reconstruction_time,
						VELOCITY_DELTA_TIME,
						VELOCITY_DELTA_TIME_TYPE)
				: GPlatesMaths::FiniteRotation::create_identity_rotation();

		stage_rotation_iter = d_stage_rotations.insert(std::make_pair(plate_id, stage_rotation)).first;
	}

	const GPlatesMaths::Vector3D velocity = PlateVelocityUtils::calculate_velocity_vector(
			point,
			stage_rotation_iter->second,
			VELOCITY_DELTA_TIME,
			VelocityUnits::CMS_PER_YR);

	return make_point_velocity(point, velocity);
}


boost::optional<GPlatesAppLogic::PointKinematics::PlateAtPoint>
GPlatesAppLogic::PointKinematics::PlateLocator::locate(
		const GPlatesMaths::PointOnSphere &point) const
{
	PlateAtPoint plate_at_point;

	boost::optional<const PolygonCandidate &> candidate = find_containing_polygon(d_plates, point);
	if (candidate)
	{
		plate_at_point.source = PlateAtPoint::RESOLVED_PLATE_POLYGON;
	}
	else
	{
		candidate = find_containing_polygon(d_reconstructed_polygons, point);
		if (!candidate)
		{
			return boost::none;
		}
		plate_at_point.source = PlateAtPoint::RECONSTRUCTED_POLYGON;
	}

	plate_at_point.plate_id = candidate->plate_id ? candidate->plate_id.get() : 0;
	plate_at_point.has_plate_id = static_cast<bool>(candidate->plate_id);
	plate_at_point.feature = candidate->feature;
	plate_at_point.name = get_feature_name(candidate->feature);
	plate_at_point.velocity = calculate_plate_velocity(candidate.get(), point);

	plate_at_point.in_network = false;
	plate_at_point.network_plate_id = 0;
	plate_at_point.network_has_plate_id = false;
	for (const auto &network : d_networks)
	{
		const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type network_polygon = network->boundary_polygon();
		if (network_polygon->get_bounding_small_circle().test(point.position_vector()) ==
				GPlatesMaths::BoundingSmallCircle::OUTSIDE_BOUNDS ||
			!network_polygon->is_point_in_polygon(point, GPlatesMaths::PolygonOnSphere::ADAPTIVE))
		{
			continue;
		}

		plate_at_point.in_network = true;
		if (network->plate_id())
		{
			plate_at_point.network_plate_id = network->plate_id().get();
			plate_at_point.network_has_plate_id = true;
		}
		plate_at_point.network_name = get_feature_name(network->get_feature_ref());

		const boost::optional<std::pair<GPlatesMaths::Vector3D, ResolvedTriangulation::Network::PointLocation>>
				network_velocity = network->get_triangulation_network().calculate_velocity(
						point,
						VELOCITY_DELTA_TIME,
						VELOCITY_DELTA_TIME_TYPE,
						VelocityUnits::CMS_PER_YR);
		if (network_velocity)
		{
			plate_at_point.network_velocity = make_point_velocity(point, network_velocity->first);
		}
		break;
	}

	return plate_at_point;
}


boost::optional<GPlatesAppLogic::PointKinematics::BoundaryKinematics>
GPlatesAppLogic::PointKinematics::calculate_boundary_kinematics(
		const GPlatesModel::FeatureHandle::const_weak_ref &focused_feature,
		const GPlatesMaths::PointOnSphere &click_point,
		const double &max_distance_for_plate,
		const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries,
		const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks,
		const double &reconstruction_time)
{
	if (!focused_feature.is_valid() ||
		(resolved_boundaries.empty() && resolved_networks.empty()))
	{
		return boost::none;
	}
	const GPlatesModel::FeatureHandle *focused_feature_handle = focused_feature.handle_ptr();

	std::vector<ResolvedTopologicalSection::non_null_ptr_type> sections;
	TopologyUtils::find_resolved_topological_sections(sections, resolved_boundaries, resolved_networks);

	// Find the shared sub-segment nearest the click: of the focused section feature if it is one,
	// otherwise of the boundary of the focused plate (or network).
	boost::optional<ResolvedTopologicalSection::non_null_ptr_type> nearest_section;
	boost::optional<ResolvedTopologicalSharedSubSegment::non_null_ptr_type> nearest_shared_sub_segment;
	bool nearest_is_section_feature = false;
	double nearest_distance = (std::numeric_limits<double>::max)();
	double nearest_distance_along = 0.0;

	for (const auto &section : sections)
	{
		const bool is_section_feature = section->get_feature_ref().handle_ptr() == focused_feature_handle;

		// Once the focused feature is known to be a section, plates sharing other sections don't count.
		if (!is_section_feature && nearest_is_section_feature)
		{
			continue;
		}

		for (const auto &shared_sub_segment : section->get_shared_sub_segments())
		{
			if (!is_section_feature &&
				!is_shared_by_feature(*shared_sub_segment, focused_feature_handle))
			{
				continue;
			}

			const GPlatesMaths::PolylineOnSphere::non_null_ptr_to_const_type polyline =
					shared_sub_segment->get_shared_sub_segment_geometry();

			GPlatesMaths::UnitVector3D closest_position = click_point.position_vector();
			unsigned int closest_segment_index = 0;
			const double distance = GPlatesMaths::minimum_distance(
					click_point,
					*polyline,
					boost::none,
					closest_position,
					closest_segment_index)->calculate_angle().dval();

			// A section match beats any plate match; otherwise the nearest wins.
			if ((is_section_feature && !nearest_is_section_feature) ||
				distance < nearest_distance)
			{
				nearest_section = section;
				nearest_shared_sub_segment = shared_sub_segment;
				nearest_is_section_feature = is_section_feature;
				nearest_distance = distance;

				nearest_distance_along = 0.0;
				for (unsigned int segment_index = 0; segment_index < closest_segment_index; ++segment_index)
				{
					nearest_distance_along += polyline->get_segment(segment_index).arc_length().dval();
				}
				nearest_distance_along += angle_between(
						polyline->get_segment(closest_segment_index).start_point().position_vector(),
						closest_position);
			}
		}
	}

	if (!nearest_shared_sub_segment)
	{
		return boost::none;
	}

	// A click inside a plate (away from its edge) is not about the boundary.
	if (!nearest_is_section_feature &&
		nearest_distance > max_distance_for_plate)
	{
		return boost::none;
	}

	const boost::optional<PlateBoundaryStat> stat = calculate_plate_boundary_stat(
			*nearest_section.get(),
			nearest_shared_sub_segment.get(),
			nearest_distance_along,
			click_point,
			resolved_boundaries,
			resolved_networks,
			reconstruction_time);
	if (!stat)
	{
		return boost::none;
	}

	BoundaryKinematics kinematics(stat->get_boundary_point());

	// The section feature (eg, the subduction zone line, or a topological line made of several).
	kinematics.section_feature = nearest_section.get()->get_feature_ref();
	kinematics.section_name = get_feature_name(kinematics.section_feature);
	kinematics.section_feature_type = get_unqualified_feature_type(kinematics.section_feature);
	if (kinematics.section_name.isEmpty())
	{
		// A topological line without a name of its own: use its part at the point.
		kinematics.section_name = get_feature_name(stat->get_boundary_feature());
	}

	kinematics.distance_from_click = angle_between(click_point.position_vector(), kinematics.point.position_vector());

	kinematics.convergence_orthogonal_cm_per_yr = stat->get_convergence_velocity_orthogonal();
	kinematics.convergence_parallel_cm_per_yr = stat->get_convergence_velocity_parallel();
	kinematics.convergence_magnitude_cm_per_yr = stat->get_convergence_velocity_magnitude();
	kinematics.convergence_obliquity_degrees =
			GPlatesMaths::convert_rad_to_deg(stat->get_convergence_velocity_obliquity());

	kinematics.boundary_velocity = make_point_velocity(kinematics.point, stat->get_boundary_velocity());
	kinematics.boundary_velocity_orthogonal_cm_per_yr = stat->get_boundary_velocity_orthogonal();
	kinematics.boundary_normal_azimuth_degrees = GPlatesMaths::convert_rad_to_deg(stat->get_boundary_normal_azimuth());

	kinematics.left = make_side(stat->get_left_plate(), stat->get_left_plate_velocity(), kinematics.point);
	kinematics.right = make_side(stat->get_right_plate(), stat->get_right_plate_velocity(), kinematics.point);

	static const GPlatesModel::FeatureType subduction_zone_type = GPlatesModel::FeatureType::create_gpml("SubductionZone");
	kinematics.polarity = BoundaryKinematics::POLARITY_NOT_APPLICABLE;
	if (kinematics.section_feature.is_valid() &&
		kinematics.section_feature->feature_type() == subduction_zone_type)
	{
		kinematics.polarity = get_subduction_polarity(kinematics.section_feature);
	}

	return kinematics;
}
