/* $Id$ */

/**
 * \file
 * A change to a plate's rotation at one age that is tried out in the loaded model before it is kept.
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
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#ifndef GPLATES_APP_LOGIC_ROTATIONADJUSTMENT_H
#define GPLATES_APP_LOGIC_ROTATIONADJUSTMENT_H

#include <memory>
#include <vector>
#include <boost/noncopyable.hpp>
#include <boost/optional.hpp>
#include <QString>

#include "maths/FiniteRotation.h"
#include "maths/PointOnSphere.h"
#include "maths/Rotation.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/RevisionId.h"
#include "model/TopLevelProperty.h"
#include "model/types.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * Changes the total reconstruction sequences of one plate, in the loaded rotation features, so that
	 * the plate has another position at one age. Everything that uses the rotations (plates, boundaries,
	 * poles, model checks) follows, as with any other edit. @a restore puts the original sequences back.
	 *
	 * The change is a rotation in the anchor plate's frame, so what is typed is what is seen. For each
	 * sequence it is converted to the frame of that sequence's fixed plate. Where the plate changes its
	 * fixed plate at the age (a crossover) both sequences are changed, so they still agree.
	 *
	 * If the sequence has no pole at the age, one is added there (interpolated, then changed).
	 */
	class RotationAdjustment :
			private boost::noncopyable
	{
	public:

		enum Scope
		{
			//! The position goes back to the model's at the next younger and the next older pole.
			THIS_AGE,
			//! All older poles get the same change in the fixed plate's frame, also across crossovers.
			THIS_AGE_AND_OLDER
		};


		//! One total reconstruction sequence that the change touches.
		struct Sequence
		{
			GPlatesModel::FeatureHandle::weak_ref feature;
			GPlatesModel::FeatureCollectionHandle::weak_ref feature_collection;
			GPlatesModel::integer_plate_id_type fixed_plate_id;
			//! A copy of the sequence's gpml:totalReconstructionPole property as it was.
			GPlatesModel::TopLevelProperty::non_null_ptr_type original_property;
			//! Whether its file had changes that were not saved before this one.
			bool had_unsaved_changes;
			//! The sequence only covers older ages: changed only with @a THIS_AGE_AND_OLDER.
			bool only_older;
			//! The ages (enabled poles) at which it begins and ends.
			double begin_time;
			double end_time;
			/**
			 * The fixed plate's rotation (anchor frame) at the age of the change, or at the crossover where
			 * an @a only_older sequence takes over, there also of the fixed plate of the one before it.
			 */
			GPlatesMaths::FiniteRotation fixed_plate_rotation;
			//! Index of the sequence before an @a only_older one.
			std::size_t previous_index;
			GPlatesMaths::FiniteRotation previous_fixed_plate_rotation;
			//! The feature's revision after our last change to it (or before the first).
			GPlatesModel::RevisionId revision_id;
			//! Whether the loaded sequence differs from the original now.
			bool is_modified;
		};


		/**
		 * Finds the sequences of @a plate_id at @a time in the rotation files of the default
		 * reconstruction tree. Changes nothing yet.
		 *
		 * Returns null, and the reason in @a error, if there is nothing that could be changed.
		 */
		static
		std::shared_ptr<RotationAdjustment>
		create(
				ApplicationState &application_state,
				GPlatesModel::integer_plate_id_type plate_id,
				const double &time,
				QString &error);


		GPlatesModel::integer_plate_id_type
		get_plate_id() const
		{
			return d_plate_id;
		}

		const double &
		get_time() const
		{
			return d_time;
		}

		GPlatesModel::integer_plate_id_type
		get_anchor_plate_id() const
		{
			return d_anchor_plate_id;
		}

		//! The one that the reconstruction tree uses at the age is the first.
		const std::vector<Sequence> &
		get_sequences() const
		{
			return d_sequences;
		}

		//! Whether the first sequence had a pole at the age (otherwise one is added).
		bool
		has_pole_at_time() const
		{
			return d_has_pole_at_time;
		}

		//! The ages of the neighbouring poles: between these the plate's position changes.
		const double &
		get_younger_time() const
		{
			return d_younger_time;
		}

		//! The oldest age that @a scope changes.
		double
		get_older_time(
				Scope scope) const;


		/**
		 * Applies @a rotation (anchor frame) in place of any earlier one. Identity gives the model as it was.
		 *
		 * Returns false if a sequence was changed, reloaded or unloaded by something else in the meantime.
		 * Then nothing is changed and this adjustment is over: neither it nor @a restore will touch the
		 * sequences again.
		 */
		bool
		apply(
				const GPlatesMaths::Rotation &rotation,
				Scope scope);

		/**
		 * Puts the original sequences back. Files without unsaved changes before are without them again.
		 *
		 * Returns false like @a apply.
		 */
		bool
		restore();

		//! False if @a apply would return false.
		bool
		is_valid() const;

		//! Whether the loaded sequences differ from the original.
		bool
		is_applied() const
		{
			return d_is_applied;
		}


		//! The rotation applied last (anchor frame).
		const GPlatesMaths::Rotation &
		get_rotation() const
		{
			return d_rotation;
		}


		//! The plate's total pole at the age relative to the fixed plate of the first sequence.
		GPlatesMaths::FiniteRotation
		get_original_pole() const
		{
			return d_original_pole;
		}

		//! The same with @a rotation applied.
		GPlatesMaths::FiniteRotation
		get_adjusted_pole(
				const GPlatesMaths::Rotation &rotation) const;

		//! The change (anchor frame) that gives the total pole @a pole relative to the same fixed plate.
		GPlatesMaths::Rotation
		get_rotation_for_pole(
				const GPlatesMaths::FiniteRotation &pole) const;


		//! Rate (degrees per Myr) between the age and the neighbouring poles of the first sequence.
		struct Rates
		{
			boost::optional<double> younger;
			boost::optional<double> older;
		};

		Rates
		get_rates(
				const GPlatesMaths::Rotation &rotation,
				Scope scope) const;


		/**
		 * @a sequence's gpml:totalReconstructionPole property with @a rotation applied.
		 */
		GPlatesModel::TopLevelProperty::non_null_ptr_type
		create_adjusted_property(
				const Sequence &sequence,
				const GPlatesMaths::Rotation &rotation,
				Scope scope) const;

		//! Whether @a scope changes @a sequence.
		static
		bool
		is_changed(
				const Sequence &sequence,
				Scope scope)
		{
			return !sequence.only_older || scope == THIS_AGE_AND_OLDER;
		}

	private:

		RotationAdjustment(
				ApplicationState &application_state,
				GPlatesModel::integer_plate_id_type plate_id,
				const double &time,
				GPlatesModel::integer_plate_id_type anchor_plate_id);

		//! The change in the frame of the fixed plate of @a sequence.
		GPlatesMaths::Rotation
		get_relative_rotation(
				const Sequence &sequence,
				const GPlatesMaths::Rotation &rotation) const;


		ApplicationState &d_application_state;
		GPlatesModel::integer_plate_id_type d_plate_id;
		double d_time;
		GPlatesModel::integer_plate_id_type d_anchor_plate_id;

		std::vector<Sequence> d_sequences;
		bool d_has_pole_at_time;
		double d_younger_time;
		double d_older_time;
		GPlatesMaths::FiniteRotation d_original_pole;

		GPlatesMaths::Rotation d_rotation;
		bool d_is_applied;
	};


	/**
	 * A change of a plate's position as a move of a point on it and a turn about that point.
	 */
	struct PlateMove
	{
		//! Degrees of arc along the great circle that leaves the point in this direction.
		double north = 0;
		double east = 0;
		//! Degrees, clockwise as seen from above.
		double turn = 0;

		GPlatesMaths::Rotation
		get_rotation(
				const GPlatesMaths::PointOnSphere &point) const;

		//! The inverse of @a get_rotation.
		static
		PlateMove
		create(
				const GPlatesMaths::Rotation &rotation,
				const GPlatesMaths::PointOnSphere &point);
	};
}

#endif // GPLATES_APP_LOGIC_ROTATIONADJUSTMENT_H
