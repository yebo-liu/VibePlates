/* $Id$ */

/**
 * \file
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

#include <algorithm>
#include <cmath>

#include "RotationAdjustment.h"

#include "ApplicationState.h"
#include "Layer.h"
#include "ReconstructGraph.h"
#include "Reconstruction.h"
#include "ReconstructionLayerProxy.h"
#include "ReconstructionTree.h"
#include "TRSUtils.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/ModelInterface.h"
#include "model/ModelUtils.h"
#include "model/NotificationGuard.h"
#include "model/TopLevelPropertyInline.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimeInstant.h"
#include "property-values/GpmlFiniteRotation.h"
#include "property-values/GpmlIrregularSampling.h"
#include "property-values/GpmlTimeSample.h"
#include "property-values/XsString.h"

#include "utils/UnicodeStringUtils.h"


namespace
{
	using GPlatesMaths::FiniteRotation;
	using GPlatesMaths::Rotation;
	using GPlatesMaths::UnitVector3D;
	using GPlatesMaths::Vector3D;
	using GPlatesModel::integer_plate_id_type;
	using GPlatesPropertyValues::GpmlFiniteRotation;
	using GPlatesPropertyValues::GpmlIrregularSampling;
	using GPlatesPropertyValues::GpmlTimeSample;

	typedef GPlatesModel::RevisionedVector<GpmlTimeSample> time_samples_type;

	//! Ages closer than this (Myr) are the same age.
	const double SAME_TIME = 1e-6;

	//! One sequence takes over from another if it begins this close (Myr) to where the other ends.
	const double CROSSOVER_TOLERANCE = 1e-3;

	/**
	 * Where a plate and its fixed plate swap at a crossover, the fixed plate's rotation is taken this
	 * much (Myr) to the side of the crossover on which the sequence is used (as in RotationHealth).
	 */
	const double CROSSOVER_SIDE_MYR = 1e-4;


	bool
	is_same_time(
			double time1,
			double time2)
	{
		return std::fabs(time1 - time2) < SAME_TIME;
	}


	struct Pole
	{
		double time;
		FiniteRotation rotation;
	};


	boost::optional<Pole>
	get_pole(
			const GpmlTimeSample &sample)
	{
		const GPlatesPropertyValues::GeoTimeInstant time = sample.valid_time()->get_time_position();
		const GpmlFiniteRotation *rotation = dynamic_cast<const GpmlFiniteRotation *>(sample.value().get());
		if (sample.is_disabled() || !time.is_real() || !rotation)
		{
			return boost::none;
		}
		return Pole{ time.value(), rotation->get_finite_rotation() };
	}


	//! The irregular sampling of a gpml:totalReconstructionPole property, or null.
	GpmlIrregularSampling *
	get_irregular_sampling(
			GPlatesModel::TopLevelProperty &property)
	{
		GPlatesModel::TopLevelPropertyInline *property_inline =
				dynamic_cast<GPlatesModel::TopLevelPropertyInline *>(&property);
		if (!property_inline || property_inline->begin() == property_inline->end())
		{
			return NULL;
		}
		// The property keeps the value alive.
		const GPlatesModel::PropertyValue::non_null_ptr_type value = *property_inline->begin();
		return dynamic_cast<GpmlIrregularSampling *>(value.get());
	}


	//! The enabled poles of a sequence, youngest first.
	std::vector<Pole>
	get_poles(
			GPlatesModel::TopLevelProperty &property)
	{
		std::vector<Pole> poles;
		GpmlIrregularSampling *irregular_sampling = get_irregular_sampling(property);
		if (!irregular_sampling || irregular_sampling->is_disabled())
		{
			return poles;
		}
		const time_samples_type &samples = irregular_sampling->time_samples();
		for (time_samples_type::const_iterator iter = samples.begin(); iter != samples.end(); ++iter)
		{
			const GPlatesUtils::non_null_intrusive_ptr<const GpmlTimeSample> sample = *iter;
			if (const boost::optional<Pole> pole = get_pole(*sample))
			{
				poles.push_back(pole.get());
			}
		}
		std::stable_sort(
				poles.begin(), poles.end(),
				[](const Pole &pole1, const Pole &pole2) { return pole1.time < pole2.time; });
		return poles;
	}


	//! The rotation at @a time, which the poles must cover.
	FiniteRotation
	interpolate_poles(
			const std::vector<Pole> &poles,
			double time)
	{
		for (std::size_t p = 0; p < poles.size(); ++p)
		{
			if (is_same_time(poles[p].time, time))
			{
				return poles[p].rotation;
			}
			if (poles[p].time > time && p > 0)
			{
				return GPlatesMaths::interpolate(
						poles[p - 1].rotation, poles[p].rotation,
						poles[p - 1].time, poles[p].time,
						time,
						poles[p].rotation.axis_hint());
			}
		}
		return poles.back().rotation;
	}


	Rotation
	to_rotation(
			const FiniteRotation &rotation)
	{
		if (GPlatesMaths::represents_identity_rotation(rotation.unit_quat()))
		{
			return Rotation::create_identity_rotation();
		}
		const GPlatesMaths::UnitQuaternion3D::RotationParams params =
				rotation.unit_quat().get_rotation_params(rotation.axis_hint());
		return Rotation::create(params.axis, params.angle);
	}


	bool
	is_identity(
			const Rotation &rotation)
	{
		return GPlatesMaths::represents_identity_rotation(rotation.quat());
	}


	//! Degrees between two rotations, the shorter way.
	double
	get_angle_between(
			const FiniteRotation &rotation1,
			const FiniteRotation &rotation2)
	{
		const Rotation difference =
				to_rotation(rotation2) * to_rotation(rotation1).get_reverse();
		if (is_identity(difference))
		{
			return 0;
		}
		const double angle = std::fabs(GPlatesMaths::convert_rad_to_deg(difference.angle().dval()));
		return std::fabs(std::remainder(angle, 360.0));
	}


	//! Whether the rotation of @a plate_id in @a tree depends on that of @a other_plate_id.
	bool
	is_carried_by(
			const GPlatesAppLogic::ReconstructionTree &tree,
			integer_plate_id_type plate_id,
			integer_plate_id_type other_plate_id)
	{
		boost::optional<const GPlatesAppLogic::ReconstructionTree::Edge &> edge = tree.get_edge(plate_id);
		if (!edge)
		{
			return false;
		}
		for (const GPlatesAppLogic::ReconstructionTree::Edge *e = &edge.get(); e; e = e->get_parent_edge())
		{
			if (e->get_moving_plate() == other_plate_id)
			{
				return true;
			}
		}
		return false;
	}


	//! The rotation feature collections of the default reconstruction tree.
	std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref>
	get_rotation_feature_collections(
			GPlatesAppLogic::ApplicationState &application_state)
	{
		std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> collections;
		GPlatesAppLogic::Layer layer =
				application_state.get_reconstruct_graph().get_default_reconstruction_tree_layer();
		if (!layer.is_valid())
		{
			return collections;
		}
		for (const GPlatesAppLogic::Layer::InputConnection &input :
			layer.get_channel_inputs(layer.get_main_input_feature_collection_channel()))
		{
			const boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input.get_input_file();
			if (input_file)
			{
				const GPlatesModel::FeatureCollectionHandle::weak_ref collection =
						input_file->get_file().get_file().get_feature_collection();
				if (collection.is_valid())
				{
					collections.push_back(collection);
				}
			}
		}
		return collections;
	}


	//! North and east at a point (at a geographic pole: along the 180 or 0 degree meridian).
	void
	get_north_and_east(
			const UnitVector3D &point,
			UnitVector3D &north,
			UnitVector3D &east)
	{
		const Vector3D axis_cross_point = cross(UnitVector3D::zBasis(), point);
		east = axis_cross_point.magnitude().dval() > 1e-9
				? axis_cross_point.get_normalisation()
				: UnitVector3D::yBasis();
		north = cross(point, east).get_normalisation();
	}
}


GPlatesAppLogic::RotationAdjustment::RotationAdjustment(
		ApplicationState &application_state,
		integer_plate_id_type plate_id,
		const double &time,
		integer_plate_id_type anchor_plate_id) :
	d_application_state(application_state),
	d_plate_id(plate_id),
	d_time(time),
	d_anchor_plate_id(anchor_plate_id),
	d_has_pole_at_time(false),
	d_younger_time(time),
	d_older_time(time),
	d_original_pole(FiniteRotation::create_identity_rotation()),
	d_rotation(Rotation::create_identity_rotation()),
	d_is_applied(false)
{  }


std::shared_ptr<GPlatesAppLogic::RotationAdjustment>
GPlatesAppLogic::RotationAdjustment::create(
		ApplicationState &application_state,
		integer_plate_id_type plate_id,
		const double &time,
		QString &error)
{
	const std::shared_ptr<RotationAdjustment> none;
	const integer_plate_id_type anchor_plate_id = application_state.get_current_anchored_plate_id();

	if (time < SAME_TIME)
	{
		error = QObject::tr("At present day plates are where they are. Go to an older age first.");
		return none;
	}
	if (plate_id == anchor_plate_id)
	{
		error = QObject::tr("Plate %1 is the anchor plate, so it does not move.").arg(plate_id);
		return none;
	}

	ReconstructionLayerProxy &rotations =
			*application_state.get_current_reconstruction().get_default_reconstruction_layer_output();
	const ReconstructionTree::non_null_ptr_to_const_type tree =
			rotations.get_reconstruction_tree(time, anchor_plate_id);
	const boost::optional<const ReconstructionTree::Edge &> edge = tree->get_edge(plate_id);
	if (!edge)
	{
		error = QObject::tr("Plate %1 has no rotation at %2 Ma.").arg(plate_id).arg(time);
		return none;
	}
	if (edge->is_reversed())
	{
		error = QObject::tr(
				"With anchor plate %1, plate %2 is not moved by its own rotation but by that of plate %3. "
				"Choose another anchor plate.")
						.arg(anchor_plate_id).arg(plate_id).arg(edge->get_fixed_plate());
		return none;
	}

	// The fixed plate's rotation where a sequence is used: at @a at, or a little to the side of it if
	// there it depends on the plate itself (plates that swap at a crossover).
	const auto get_fixed_plate_rotation =
			[&](integer_plate_id_type fixed_plate_id, double at, double side) -> boost::optional<FiniteRotation>
			{
				for (const double t : { at, at + side * CROSSOVER_SIDE_MYR })
				{
					const ReconstructionTree::non_null_ptr_to_const_type tree_at_time =
							rotations.get_reconstruction_tree(t, anchor_plate_id);
					if (!is_carried_by(*tree_at_time, fixed_plate_id, plate_id))
					{
						return tree_at_time->get_composed_absolute_rotation_or_none(fixed_plate_id);
					}
				}
				return boost::none;
			};

	std::shared_ptr<RotationAdjustment> adjustment(
			new RotationAdjustment(application_state, plate_id, time, anchor_plate_id));

	// The plate's sequences, those at the age first.
	std::vector<Sequence> older_sequences;
	for (const GPlatesModel::FeatureCollectionHandle::weak_ref &collection :
		get_rotation_feature_collections(application_state))
	{
		for (GPlatesModel::FeatureCollectionHandle::iterator feature_iter = collection->begin();
			feature_iter != collection->end();
			++feature_iter)
		{
			const GPlatesModel::FeatureHandle::weak_ref feature = (*feature_iter)->reference();
			TRSUtils::TRSFinder finder;
			finder.visit_feature(feature);
			if (!finder.can_process_trs() ||
				!finder.moving_ref_frame_plate_id() ||
				finder.moving_ref_frame_plate_id().get() != plate_id ||
				!finder.fixed_ref_frame_plate_id() ||
				!finder.irregular_sampling_property_iterator())
			{
				continue;
			}

			const GPlatesModel::TopLevelProperty::non_null_ptr_type property =
					(**finder.irregular_sampling_property_iterator())->clone();
			const std::vector<Pole> poles = get_poles(*property);
			if (poles.size() < 2 || poles.back().time < time - SAME_TIME)
			{
				continue;
			}

			Sequence sequence =
			{
				feature,
				collection,
				finder.fixed_ref_frame_plate_id().get(),
				property,
				collection->contains_unsaved_changes(),
				poles.front().time > time + SAME_TIME,
				poles.front().time,
				poles.back().time,
				FiniteRotation::create_identity_rotation(),
				0,
				FiniteRotation::create_identity_rotation(),
				feature->revision_id(),
				false
			};
			if (sequence.only_older)
			{
				older_sequences.push_back(sequence);
				continue;
			}

			const boost::optional<FiniteRotation> fixed_plate_rotation = get_fixed_plate_rotation(
					sequence.fixed_plate_id, time, is_same_time(sequence.end_time, time) ? -1 : 1);
			if (!fixed_plate_rotation)
			{
				continue;
			}
			sequence.fixed_plate_rotation = fixed_plate_rotation.get();

			// The one that the tree uses comes first.
			adjustment->d_sequences.insert(
					sequence.fixed_plate_id == edge->get_fixed_plate()
							? adjustment->d_sequences.begin() : adjustment->d_sequences.end(),
					sequence);
		}
	}
	if (adjustment->d_sequences.empty() ||
		adjustment->d_sequences.front().fixed_plate_id != edge->get_fixed_plate())
	{
		error = QObject::tr("The sequence that moves plate %1 at %2 Ma was not found in the rotation files.")
				.arg(plate_id).arg(time);
		return none;
	}

	// The ages between which the plate's position changes.
	for (std::size_t s = 0; s < adjustment->d_sequences.size(); ++s)
	{
		const std::vector<Pole> poles = get_poles(*adjustment->d_sequences[s].original_property);
		for (std::size_t p = 0; p < poles.size(); ++p)
		{
			if (is_same_time(poles[p].time, time))
			{
				adjustment->d_has_pole_at_time |= (s == 0);
			}
			else if (poles[p].time < time)
			{
				if (p + 1 == poles.size() || poles[p + 1].time > time - SAME_TIME)
				{
					adjustment->d_younger_time = (std::min)(adjustment->d_younger_time, poles[p].time);
				}
			}
			else
			{
				adjustment->d_older_time = (std::max)(adjustment->d_older_time, poles[p].time);
				break;
			}
		}
		if (s == 0)
		{
			adjustment->d_original_pole = interpolate_poles(poles, time);
		}
	}

	// The sequences that take over at older ages, one after another.
	for (std::size_t s = 0; s < adjustment->d_sequences.size(); ++s)
	{
		for (std::vector<Sequence>::iterator older_iter = older_sequences.begin(); older_iter != older_sequences.end(); )
		{
			const double crossover_time = older_iter->begin_time;
			if (std::fabs(crossover_time - adjustment->d_sequences[s].end_time) > CROSSOVER_TOLERANCE)
			{
				++older_iter;
				continue;
			}
			const boost::optional<FiniteRotation> fixed_plate_rotation =
					get_fixed_plate_rotation(older_iter->fixed_plate_id, crossover_time, 1);
			const boost::optional<FiniteRotation> previous_fixed_plate_rotation =
					get_fixed_plate_rotation(adjustment->d_sequences[s].fixed_plate_id, crossover_time, -1);
			if (!fixed_plate_rotation || !previous_fixed_plate_rotation)
			{
				++older_iter;
				continue;
			}
			older_iter->fixed_plate_rotation = fixed_plate_rotation.get();
			older_iter->previous_index = s;
			older_iter->previous_fixed_plate_rotation = previous_fixed_plate_rotation.get();
			adjustment->d_sequences.push_back(*older_iter);
			older_iter = older_sequences.erase(older_iter);
		}
	}

	return adjustment;
}


double
GPlatesAppLogic::RotationAdjustment::get_older_time(
		Scope scope) const
{
	double older_time = d_older_time;
	if (scope == THIS_AGE_AND_OLDER)
	{
		for (const Sequence &sequence : d_sequences)
		{
			older_time = (std::max)(older_time, sequence.end_time);
		}
	}
	return older_time;
}


GPlatesMaths::Rotation
GPlatesAppLogic::RotationAdjustment::get_relative_rotation(
		const Sequence &sequence,
		const GPlatesMaths::Rotation &rotation) const
{
	Rotation absolute_rotation = rotation;
	if (sequence.only_older)
	{
		// What the sequence before it does at the crossover.
		const Rotation previous_fixed_plate = to_rotation(sequence.previous_fixed_plate_rotation);
		absolute_rotation = previous_fixed_plate *
				get_relative_rotation(d_sequences[sequence.previous_index], rotation) *
				previous_fixed_plate.get_reverse();
	}
	const Rotation fixed_plate = to_rotation(sequence.fixed_plate_rotation);
	return fixed_plate.get_reverse() * absolute_rotation * fixed_plate;
}


GPlatesModel::TopLevelProperty::non_null_ptr_type
GPlatesAppLogic::RotationAdjustment::create_adjusted_property(
		const Sequence &sequence,
		const GPlatesMaths::Rotation &rotation,
		Scope scope) const
{
	using namespace GPlatesPropertyValues;

	const GPlatesModel::TopLevelProperty::non_null_ptr_type property = sequence.original_property->clone();
	GpmlIrregularSampling *irregular_sampling = get_irregular_sampling(*property);
	if (!irregular_sampling || !is_changed(sequence, scope))
	{
		return property;
	}

	const Rotation relative_rotation = get_relative_rotation(sequence, rotation);
	const std::vector<Pole> original_poles = get_poles(*sequence.original_property);

	bool found_pole_at_time = false;
	time_samples_type &samples = irregular_sampling->time_samples();
	for (time_samples_type::iterator iter = samples.begin(); iter != samples.end(); ++iter)
	{
		const GpmlTimeSample::non_null_ptr_type sample = *iter;
		const boost::optional<Pole> pole = get_pole(*sample);
		if (!pole)
		{
			continue;
		}
		const bool at_time = is_same_time(pole->time, d_time);
		found_pole_at_time |= at_time;
		if (at_time || (scope == THIS_AGE_AND_OLDER && pole->time > d_time))
		{
			dynamic_cast<GpmlFiniteRotation &>(*sample->value()).set_finite_rotation(
					GPlatesMaths::compose(relative_rotation, pole->rotation));
		}
	}

	if (!found_pole_at_time && !sequence.only_older)
	{
		time_samples_type::iterator iter = samples.begin();
		for ( ; iter != samples.end(); ++iter)
		{
			const GpmlTimeSample::non_null_ptr_type sample = *iter;
			const boost::optional<Pole> pole = get_pole(*sample);
			if (pole && pole->time > d_time)
			{
				break;
			}
		}
		samples.insert(
				iter,
				GpmlTimeSample::create(
						GpmlFiniteRotation::create(
								GPlatesMaths::compose(relative_rotation, interpolate_poles(original_poles, d_time))),
						GPlatesModel::ModelUtils::create_gml_time_instant(GeoTimeInstant(d_time)),
						XsString::create(GPlatesUtils::make_icu_string_from_qstring(
								QString("Added in VibePlates to adjust plate %1").arg(d_plate_id))),
						StructuralType::create_gpml("FiniteRotation")));
	}

	return property;
}


bool
GPlatesAppLogic::RotationAdjustment::is_valid() const
{
	for (const Sequence &sequence : d_sequences)
	{
		if (!sequence.feature.is_valid() ||
			!sequence.feature_collection.is_valid() ||
			!(sequence.feature->revision_id() == sequence.revision_id))
		{
			return false;
		}
	}
	return !d_sequences.empty();
}


bool
GPlatesAppLogic::RotationAdjustment::apply(
		const GPlatesMaths::Rotation &rotation,
		Scope scope)
{
	if (!is_valid())
	{
		d_is_applied = false;
		return false;
	}
	d_rotation = rotation;
	const bool identity = is_identity(rotation);

	{
		// One reconstruction for all sequences.
		GPlatesModel::NotificationGuard model_notification_guard(
				*d_application_state.get_model_interface().access_model());

		for (Sequence &sequence : d_sequences)
		{
			const bool modify = !identity && is_changed(sequence, scope);
			if (!modify && !sequence.is_modified)
			{
				continue;
			}
			TRSUtils::TRSFinder finder;
			finder.visit_feature(sequence.feature);
			if (!finder.irregular_sampling_property_iterator())
			{
				continue;
			}
			sequence.feature->set(
					finder.irregular_sampling_property_iterator().get(),
					modify
							? create_adjusted_property(sequence, rotation, scope)
							: sequence.original_property->clone());
			sequence.is_modified = modify;
			sequence.revision_id = sequence.feature->revision_id();
		}
	}

	d_is_applied = !identity;
	return true;
}


bool
GPlatesAppLogic::RotationAdjustment::restore()
{
	const bool was_applied = d_is_applied;
	if (!apply(Rotation::create_identity_rotation(), THIS_AGE))
	{
		return false;
	}
	if (was_applied)
	{
		for (const Sequence &sequence : d_sequences)
		{
			if (!sequence.had_unsaved_changes)
			{
				sequence.feature_collection->clear_unsaved_changes();
			}
		}
	}
	return true;
}


GPlatesMaths::FiniteRotation
GPlatesAppLogic::RotationAdjustment::get_adjusted_pole(
		const GPlatesMaths::Rotation &rotation) const
{
	return is_identity(rotation)
			? d_original_pole
			: GPlatesMaths::compose(get_relative_rotation(d_sequences.front(), rotation), d_original_pole);
}


GPlatesMaths::Rotation
GPlatesAppLogic::RotationAdjustment::get_rotation_for_pole(
		const GPlatesMaths::FiniteRotation &pole) const
{
	const Rotation fixed_plate = to_rotation(d_sequences.front().fixed_plate_rotation);
	return fixed_plate *
			to_rotation(pole) *
			to_rotation(d_original_pole).get_reverse() *
			fixed_plate.get_reverse();
}


GPlatesAppLogic::RotationAdjustment::Rates
GPlatesAppLogic::RotationAdjustment::get_rates(
		const GPlatesMaths::Rotation &rotation,
		Scope scope) const
{
	Rates rates;
	for (const Sequence &sequence : d_sequences)
	{
		if (sequence.only_older)
		{
			continue;
		}
		const std::vector<Pole> poles = get_poles(*create_adjusted_property(sequence, rotation, scope));
		for (std::size_t p = 0; p < poles.size(); ++p)
		{
			if (!is_same_time(poles[p].time, d_time))
			{
				continue;
			}
			if (p > 0 && !rates.younger)
			{
				rates.younger = get_angle_between(poles[p - 1].rotation, poles[p].rotation) /
						(poles[p].time - poles[p - 1].time);
			}
			if (p + 1 < poles.size() && !rates.older)
			{
				rates.older = get_angle_between(poles[p].rotation, poles[p + 1].rotation) /
						(poles[p + 1].time - poles[p].time);
			}
			break;
		}
	}
	return rates;
}


GPlatesMaths::Rotation
GPlatesAppLogic::PlateMove::get_rotation(
		const GPlatesMaths::PointOnSphere &point) const
{
	const UnitVector3D &centre = point.position_vector();
	UnitVector3D north_direction = centre;
	UnitVector3D east_direction = centre;
	get_north_and_east(centre, north_direction, east_direction);

	const Rotation spin = Rotation::create(centre, GPlatesMaths::convert_deg_to_rad(-turn));
	const double distance = std::sqrt(north * north + east * east);
	if (distance < 1e-12)
	{
		return spin;
	}
	const UnitVector3D direction =
			((north / distance) * Vector3D(north_direction) + (east / distance) * Vector3D(east_direction))
					.get_normalisation();
	return Rotation::create(
			cross(centre, direction).get_normalisation(),
			GPlatesMaths::convert_deg_to_rad(distance)) * spin;
}


GPlatesAppLogic::PlateMove
GPlatesAppLogic::PlateMove::create(
		const GPlatesMaths::Rotation &rotation,
		const GPlatesMaths::PointOnSphere &point)
{
	const UnitVector3D &centre = point.position_vector();
	UnitVector3D north_direction = centre;
	UnitVector3D east_direction = centre;
	get_north_and_east(centre, north_direction, east_direction);

	PlateMove move;
	const UnitVector3D moved_centre = rotation * centre;
	const double along_north = dot(moved_centre, north_direction).dval();
	const double along_east = dot(moved_centre, east_direction).dval();
	const double sine = std::sqrt(along_north * along_north + along_east * along_east);
	if (sine > 1e-12)
	{
		const double distance = GPlatesMaths::convert_rad_to_deg(
				std::atan2(sine, dot(moved_centre, centre).dval()));
		move.north = distance * along_north / sine;
		move.east = distance * along_east / sine;
	}

	const Rotation spin = move.get_rotation(point).get_reverse() * rotation;
	const UnitVector3D turned_north = spin * north_direction;
	move.turn = GPlatesMaths::convert_rad_to_deg(std::atan2(
			dot(turned_north, east_direction).dval(),
			dot(turned_north, north_direction).dval()));
	return move;
}
