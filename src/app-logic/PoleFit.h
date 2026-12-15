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

#ifndef GPLATES_APP_LOGIC_POLEFIT_H
#define GPLATES_APP_LOGIC_POLEFIT_H

#include <vector>
#include <boost/optional.hpp>
#include <QString>

#include "ReconstructionLayerProxy.h"

#include "maths/FiniteRotation.h"
#include "maths/PointOnSphere.h"

#include "model/FeatureHandle.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	/**
	 * How well a plate model honours paleomagnetic poles (gpml:VirtualGeomagneticPole features).
	 *
	 * A pole is rotated with its plate's total rotation at its age (in the anchor plate's frame) and
	 * compared with the geographic (spin-axis) pole: in a paleomagnetic reference frame the
	 * reconstructed paleopole should fall on the spin axis, within its A95.
	 */
	namespace PoleFit
	{
		/**
		 * The properties of one pole feature (present-day coordinates).
		 */
		struct Pole
		{
			GPlatesModel::FeatureHandle::weak_ref feature;
			QString feature_id;

			//! gml:name (may be empty).
			QString name;

			//! gpml:reconstructionPlateId (plate 0 if absent, as the VGP layer reconstructs it).
			GPlatesModel::integer_plate_id_type plate_id = 0;
			bool has_plate_id = false;

			//! gpml:averageAge (Ma).
			boost::optional<double> age;

			//! Age range (older, younger) from a "A-B Ma" prefix of the name or from gml:validTime.
			boost::optional<double> age_older;
			boost::optional<double> age_younger;

			//! gpml:poleA95 (degrees).
			boost::optional<double> a95;

			//! gpml:polePosition.
			GPlatesMaths::PointOnSphere pole = GPlatesMaths::PointOnSphere::north_pole;

			//! gpml:averageSampleSitePosition, if present.
			boost::optional<GPlatesMaths::PointOnSphere> site;
		};


		/**
		 * Returns the pole properties of @a feature if it is a gpml:VirtualGeomagneticPole with a
		 * gpml:polePosition, otherwise none.
		 */
		boost::optional<Pole>
		read_pole(
				const GPlatesModel::FeatureHandle::weak_ref &feature);


		/**
		 * The name without a leading "A-B Ma" (or "Ga") age range and without a trailing ", Pla/Plo=..."
		 * (the way many pole compilations name their poles). Returns @a name if nothing is removed
		 * or nothing would be left.
		 */
		QString
		get_short_name(
				const QString &name);


		/**
		 * Classes of fit, by misfit / A95.
		 */
		enum FitClass
		{
			INSIDE_A95,       // misfit <= A95
			WITHIN_2_A95,     // A95 < misfit <= 2 A95
			OUTSIDE_2_A95,    // misfit > 2 A95
			NO_A95,           // the pole has no A95 (misfit shown, not classed)
			NOT_FITTED        // no age, or the plate has no rotation at the pole's age
		};


		/**
		 * The model's fit to one pole.
		 */
		struct Fit
		{
			//! False if the pole has no age or its plate has no rotation at that age.
			bool fitted = false;

			//! The pole rotated to its age in the anchor frame (the antipode if @a reversed).
			GPlatesMaths::PointOnSphere reconstructed_pole = GPlatesMaths::PointOnSphere::north_pole;

			//! The site rotated to the pole's age, if the pole has a site.
			boost::optional<GPlatesMaths::PointOnSphere> reconstructed_site;

			//! Great-circle distance (degrees) from @a reconstructed_pole to the geographic north pole.
			double misfit = 0;

			//! True if the pole was compared with the south pole (either-pole option, reversed polarity).
			bool reversed = false;

			//! The plate's total rotation at the pole's age (anchor frame).
			GPlatesMaths::FiniteRotation rotation = GPlatesMaths::FiniteRotation::create_identity_rotation();

			FitClass fit_class = NOT_FITTED;

			//! misfit / A95 (if fitted and A95 > 0).
			boost::optional<double> ratio;
		};


		/**
		 * The plate's total rotation relative to the tree's anchor plate, or none if the tree does
		 * not describe the plate's motion (identity for the anchor plate itself).
		 */
		boost::optional<GPlatesMaths::FiniteRotation>
		get_plate_rotation(
				ReconstructionLayerProxy &reconstruction_layer_proxy,
				const double &time,
				GPlatesModel::integer_plate_id_type plate_id,
				GPlatesModel::integer_plate_id_type anchor_plate_id);


		/**
		 * Rotates @a pole with its plate's rotation at its age (anchor frame) and measures the
		 * distance to the geographic north pole - or, if @a either_pole, to whichever geographic
		 * pole is closer (then @a Fit::reversed says the south pole was closer and the pole is
		 * replaced by its antipode).
		 */
		Fit
		compute_fit(
				const Pole &pole,
				ReconstructionLayerProxy &reconstruction_layer_proxy,
				GPlatesModel::integer_plate_id_type anchor_plate_id,
				bool either_pole);


		FitClass
		classify(
				const double &misfit,
				const boost::optional<double> &a95);


		/**
		 * The pole in the plate's present-day coordinates as compared by @a compute_fit (the antipode
		 * if @a Fit::reversed).
		 */
		inline
		GPlatesMaths::PointOnSphere
		get_effective_pole(
				const Pole &pole,
				const Fit &fit)
		{
			return fit.reversed ? GPlatesMaths::get_antipodal_point(pole.pole) : pole.pole;
		}


		//! One point of a model apparent polar wander path.
		struct ApwpPoint
		{
			double age;
			GPlatesMaths::PointOnSphere pole;
		};


		/**
		 * The model's apparent polar wander path for @a plate_id: the geographic north pole seen from
		 * the plate in present-day coordinates (the north pole rotated by the inverse of the plate's
		 * total rotation, anchor frame) at ages 0, @a step, 2 @a step, ... @a max_age.
		 *
		 * Ages where the plate has no rotation are left out (the path has a gap there; use
		 * @a ApwpPoint::age to see it).
		 */
		std::vector<ApwpPoint>
		compute_model_apwp(
				ReconstructionLayerProxy &reconstruction_layer_proxy,
				GPlatesModel::integer_plate_id_type plate_id,
				GPlatesModel::integer_plate_id_type anchor_plate_id,
				const double &max_age,
				const double &step);


		//! Paleolatitude (degrees) at an age.
		struct PaleolatitudePoint
		{
			double age;
			double latitude;
		};


		/**
		 * The model's paleolatitude of the present-day @a site on @a plate_id at ages 0, @a step, ...
		 * @a max_age (anchor frame). Ages where the plate has no rotation are left out.
		 */
		std::vector<PaleolatitudePoint>
		compute_model_paleolatitudes(
				ReconstructionLayerProxy &reconstruction_layer_proxy,
				GPlatesModel::integer_plate_id_type plate_id,
				GPlatesModel::integer_plate_id_type anchor_plate_id,
				const GPlatesMaths::PointOnSphere &site,
				const double &max_age,
				const double &step);


		/**
		 * The paleolatitude a paleopole predicts for a site on the same plate (both present-day):
		 * 90 degrees minus the site-to-pole distance.
		 */
		double
		get_observed_paleolatitude(
				const GPlatesMaths::PointOnSphere &site,
				const GPlatesMaths::PointOnSphere &pole);


		//! Great-circle distance in degrees.
		double
		get_distance_degrees(
				const GPlatesMaths::PointOnSphere &a,
				const GPlatesMaths::PointOnSphere &b);
	}
}

#endif // GPLATES_APP_LOGIC_POLEFIT_H
