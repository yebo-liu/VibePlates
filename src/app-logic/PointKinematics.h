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

#ifndef GPLATES_APP_LOGIC_POINTKINEMATICS_H
#define GPLATES_APP_LOGIC_POINTKINEMATICS_H

#include <map>
#include <vector>
#include <boost/optional.hpp>
#include <QString>

#include "ReconstructedFeatureGeometry.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalNetwork.h"
#include "VelocityDeltaTime.h"

#include "maths/FiniteRotation.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/Vector3D.h"

#include "model/FeatureHandle.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	/**
	 * Plate kinematics at a single point: which plate is under a point (and how fast it moves),
	 * and the relative motion across a plate boundary at a point.
	 *
	 * Used by the hover readout in the view bar and the boundary kinematics section of the
	 * Task Panel. Velocities follow AbsoluteFrameStats and PlateBoundaryStats: cm/yr, a 1 Myr
	 * stage rotation from t+1 to t, relative to the session's anchor plate.
	 */
	namespace PointKinematics
	{
		//! Velocity finite-difference interval (Myr) - the same as AbsoluteFrameStats/PlateBoundaryStats.
		const double VELOCITY_DELTA_TIME = 1.0;

		//! Velocity finite-difference type - the same as AbsoluteFrameStats/PlateBoundaryStats.
		const VelocityDeltaTime::Type VELOCITY_DELTA_TIME_TYPE = VelocityDeltaTime::T_PLUS_DELTA_T_TO_T;


		/**
		 * A velocity at a point on the globe.
		 */
		struct PointVelocity
		{
			//! The 3D velocity vector (cm/yr), tangent to the globe at the point.
			GPlatesMaths::Vector3D vector;

			//! Speed (cm/yr).
			double magnitude_cm_per_yr;

			//! Direction of motion, clockwise from North (degrees, 0-360).
			double azimuth_degrees;
		};

		/**
		 * Speed and azimuth of the velocity vector @a velocity_cm_per_yr at @a point.
		 */
		PointVelocity
		make_point_velocity(
				const GPlatesMaths::PointOnSphere &point,
				const GPlatesMaths::Vector3D &velocity_cm_per_yr);


		/**
		 * Returns the "gml:name" of a feature, or an empty string.
		 */
		QString
		get_feature_name(
				const GPlatesModel::FeatureHandle::const_weak_ref &feature);


		/**
		 * The plate under a point.
		 */
		struct PlateAtPoint
		{
			enum Source
			{
				RESOLVED_PLATE_POLYGON,   //!< A ResolvedTopologicalBoundary.
				RECONSTRUCTED_POLYGON     //!< A reconstructed polygon (eg, a static polygon).
			};

			Source source;

			GPlatesModel::integer_plate_id_type plate_id;  //!< 0 if the polygon has no plate ID.
			bool has_plate_id;
			QString name;
			GPlatesModel::FeatureHandle::const_weak_ref feature;

			//! Absolute (relative to the anchor plate) velocity of the rigid plate at the point.
			PointVelocity velocity;

			//! A deforming network containing the point (if any were given to the locator).
			bool in_network;
			GPlatesModel::integer_plate_id_type network_plate_id;
			bool network_has_plate_id;
			QString network_name;
			boost::optional<PointVelocity> network_velocity;
		};


		/**
		 * Finds the plate under a point, quickly enough to be called as the mouse moves.
		 *
		 * Build one per reconstruction (from the visible layers' outputs at that time) and query
		 * it many times. Candidates are tested in the order they are added - add them topmost
		 * layer first. Resolved plate polygons take precedence over reconstructed polygons.
		 * Each candidate is first rejected cheaply by its bounding small circle; stage rotations
		 * are cached per plate ID.
		 */
		class PlateLocator
		{
		public:

			PlateLocator(
					const double &reconstruction_time,
					GPlatesModel::integer_plate_id_type anchor_plate_id);

			void
			add_resolved_boundaries(
					const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries);

			void
			add_resolved_networks(
					const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks);

			/**
			 * Adds the polygons among @a reconstructed_feature_geometries (others are ignored).
			 */
			void
			add_reconstructed_polygons(
					const std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> &reconstructed_feature_geometries);

			bool
			empty() const
			{
				return d_plates.empty() && d_reconstructed_polygons.empty();
			}

			/**
			 * The plate containing @a point, or none.
			 */
			boost::optional<PlateAtPoint>
			locate(
					const GPlatesMaths::PointOnSphere &point) const;

		private:

			struct PolygonCandidate
			{
				GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
				ReconstructionGeometry::non_null_ptr_to_const_type reconstruction_geometry;
				boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
				GPlatesModel::FeatureHandle::const_weak_ref feature;
			};

			double d_reconstruction_time;
			GPlatesModel::integer_plate_id_type d_anchor_plate_id;

			std::vector<PolygonCandidate> d_plates;
			std::vector<PolygonCandidate> d_reconstructed_polygons;
			std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> d_networks;

			//! Stage rotations already calculated, by plate ID.
			mutable std::map<GPlatesModel::integer_plate_id_type, GPlatesMaths::FiniteRotation> d_stage_rotations;

			static
			boost::optional<const PolygonCandidate &>
			find_containing_polygon(
					const std::vector<PolygonCandidate> &candidates,
					const GPlatesMaths::PointOnSphere &point);

			PointVelocity
			calculate_plate_velocity(
					const PolygonCandidate &candidate,
					const GPlatesMaths::PointOnSphere &point) const;
		};


		/**
		 * Relative motion across a plate boundary at a point, from PlateBoundaryStats.
		 */
		struct BoundaryKinematics
		{
			//! One side of the boundary (left/right with respect to the boundary section's direction).
			struct Side
			{
				bool found;               //!< False if there is no plate/network on this side.
				bool is_network;
				GPlatesModel::integer_plate_id_type plate_id;
				bool has_plate_id;
				QString name;
				boost::optional<PointVelocity> velocity;  //!< Absolute (relative to the anchor plate).
			};

			enum Polarity
			{
				POLARITY_NOT_APPLICABLE,  //!< Not a subduction zone.
				POLARITY_LEFT,            //!< gpml:subductionPolarity "Left": the left plate overrides.
				POLARITY_RIGHT,           //!< gpml:subductionPolarity "Right": the right plate overrides.
				POLARITY_UNKNOWN          //!< Missing or "Unknown" (treated as "Left", like KinematicViolationDetector).
			};

			explicit
			BoundaryKinematics(
					const GPlatesMaths::PointOnSphere &point_) :
				point(point_)
			{  }

			//! The topological section feature (eg, the subduction zone).
			GPlatesModel::FeatureHandle::const_weak_ref section_feature;
			QString section_name;
			QString section_feature_type;  //!< Unqualified feature type, eg "SubductionZone".

			//! Where the numbers are evaluated - the point on the boundary nearest the click.
			GPlatesMaths::PointOnSphere point;
			//! Distance from the click to @a point (radians).
			double distance_from_click;

			//! Convergence velocity (right plate relative to left plate) components (cm/yr).
			//! Orthogonal: positive = converging, negative = diverging. NaN if a side is missing.
			double convergence_orthogonal_cm_per_yr;
			double convergence_parallel_cm_per_yr;
			double convergence_magnitude_cm_per_yr;
			//! Angle of the convergence velocity from the boundary normal (degrees, clockwise positive).
			double convergence_obliquity_degrees;

			//! Velocity of the boundary itself (cm/yr), and its component along the boundary normal.
			boost::optional<PointVelocity> boundary_velocity;
			double boundary_velocity_orthogonal_cm_per_yr;

			//! Azimuth of the boundary normal (pointing to the left side), degrees clockwise from North.
			double boundary_normal_azimuth_degrees;

			Side left;
			Side right;

			Polarity polarity;

			//! True if @a polarity says which plate overrides (or assumes it, when unknown).
			bool
			is_subduction_zone() const
			{
				return polarity != POLARITY_NOT_APPLICABLE;
			}

			//! The overriding side of a subduction zone (left when the polarity is unknown).
			const Side &
			overriding() const
			{
				return polarity == POLARITY_RIGHT ? right : left;
			}

			//! The subducting side of a subduction zone (right when the polarity is unknown).
			const Side &
			subducting() const
			{
				return polarity == POLARITY_RIGHT ? left : right;
			}
		};


		/**
		 * Calculates the relative motion across a plate boundary at the point on it nearest @a click_point.
		 *
		 * @a focused_feature selects the boundary: either a topological section feature (eg, a
		 * subduction zone line), in which case its nearest part used by a plate boundary is chosen;
		 * or a plate polygon/network feature, in which case the part of its boundary nearest
		 * @a click_point is chosen, but only if it is within @a max_distance_for_plate (radians).
		 *
		 * @a resolved_boundaries and @a resolved_networks are all the plates and networks to consider
		 * (typically those of the visible topology layers).
		 *
		 * Returns none if the focused feature is not part of any plate boundary.
		 */
		boost::optional<BoundaryKinematics>
		calculate_boundary_kinematics(
				const GPlatesModel::FeatureHandle::const_weak_ref &focused_feature,
				const GPlatesMaths::PointOnSphere &click_point,
				const double &max_distance_for_plate,
				const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &resolved_boundaries,
				const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &resolved_networks,
				const double &reconstruction_time);
	}
}

#endif // GPLATES_APP_LOGIC_POINTKINEMATICS_H
