/**
 * \file
 *
 * Copyright (C) 2026 VIBEPLATES_COPYRIGHT_HOLDER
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
#include <set>
#include <boost/shared_ptr.hpp>

#include "RotationNavigation.h"

#include "app-logic/FeatureCollectionFileState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerInputChannelName.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/ReconstructUtils.h"
#include "app-logic/TopologyUtils.h"
#include "app-logic/TotalReconstructionSequencePlateIdFinder.h"

#include "model/FeatureCollectionHandle.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "presentation/VisualLayer.h"
#include "presentation/VisualLayers.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlIrregularSampling.h"
#include "property-values/GpmlPlateId.h"


namespace
{
	/**
	 * Times closer than this (in Myr) are the same time.
	 */
	const double SAME_TIME_TOLERANCE = 1e-4;

	/**
	 * A time must be at least this far (in Myr) from the current time to be "older" or "younger"
	 * than it (so that, sitting on a pole time, the next jump goes to the next pole).
	 */
	const double NAVIGATION_TOLERANCE = 1e-3;


	/**
	 * Key that merges times within SAME_TIME_TOLERANCE of each other (rounded to 1e-4 Myr).
	 */
	long long
	time_key(
			const double &time)
	{
		return static_cast<long long>(std::floor(time / SAME_TIME_TOLERANCE + 0.5));
	}


	void
	add_feature_collection_topology_ages(
			const GPlatesModel::FeatureCollectionHandle::const_weak_ref &feature_collection,
			std::set<const GPlatesModel::FeatureHandle *> &visited_features,
			std::map<long long, GPlatesGui::RotationNavigation::HandOffAge> &hand_off_ages)
	{
		static const GPlatesModel::PropertyName VALID_TIME =
				GPlatesModel::PropertyName::create_gml("validTime");

		if (!feature_collection.is_valid())
		{
			return;
		}

		GPlatesModel::FeatureCollectionHandle::const_iterator iter = feature_collection->begin();
		GPlatesModel::FeatureCollectionHandle::const_iterator end = feature_collection->end();
		for ( ; iter != end; ++iter)
		{
			const GPlatesModel::FeatureHandle::const_weak_ref feature = (*iter)->reference();

			// The same file can be an input of more than one visible topology layer.
			if (!visited_features.insert(feature.handle_ptr()).second)
			{
				continue;
			}

			if (!GPlatesAppLogic::TopologyUtils::is_topological_feature(feature))
			{
				continue;
			}

			boost::optional<GPlatesPropertyValues::GmlTimePeriod::non_null_ptr_to_const_type> valid_time =
					GPlatesModel::get_property_value<GPlatesPropertyValues::GmlTimePeriod>(feature, VALID_TIME);
			if (!valid_time)
			{
				continue;
			}

			const GPlatesPropertyValues::GeoTimeInstant begin = valid_time.get()->begin()->get_time_position();
			const GPlatesPropertyValues::GeoTimeInstant end_ = valid_time.get()->end()->get_time_position();

			if (begin.is_real() && begin.value() > SAME_TIME_TOLERANCE)
			{
				GPlatesGui::RotationNavigation::HandOffAge &hand_off = hand_off_ages[time_key(begin.value())];
				if (hand_off.num_begin == 0 && hand_off.num_end == 0)
				{
					hand_off.age = begin.value();
				}
				++hand_off.num_begin;
			}

			if (end_.is_real() && end_.value() > SAME_TIME_TOLERANCE)
			{
				GPlatesGui::RotationNavigation::HandOffAge &hand_off = hand_off_ages[time_key(end_.value())];
				if (hand_off.num_begin == 0 && hand_off.num_end == 0)
				{
					hand_off.age = end_.value();
				}
				++hand_off.num_end;
			}
		}
	}
}


boost::optional<GPlatesModel::integer_plate_id_type>
GPlatesGui::RotationNavigation::get_reconstruction_plate_id(
		const GPlatesModel::FeatureHandle::weak_ref &feature)
{
	static const GPlatesModel::PropertyName RECONSTRUCTION_PLATE_ID =
			GPlatesModel::PropertyName::create_gpml("reconstructionPlateId");

	if (!feature.is_valid())
	{
		return boost::none;
	}

	boost::optional<GPlatesPropertyValues::GpmlPlateId::non_null_ptr_to_const_type> plate_id =
			GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlPlateId>(
					feature,
					RECONSTRUCTION_PLATE_ID);
	if (!plate_id)
	{
		return boost::none;
	}

	return plate_id.get()->get_value();
}


std::vector<double>
GPlatesGui::RotationNavigation::get_pole_times(
		const GPlatesAppLogic::FeatureCollectionFileState &file_state,
		GPlatesModel::integer_plate_id_type moving_plate_id)
{
	static const GPlatesModel::PropertyName TOTAL_RECONSTRUCTION_POLE =
			GPlatesModel::PropertyName::create_gpml("totalReconstructionPole");

	std::map<long long, double> times;

	const std::vector<GPlatesAppLogic::FeatureCollectionFileState::const_file_reference> loaded_files =
			file_state.get_loaded_files();
	for (const GPlatesAppLogic::FeatureCollectionFileState::const_file_reference &file_ref : loaded_files)
	{
		const GPlatesModel::FeatureCollectionHandle::const_weak_ref feature_collection =
				file_ref.get_file().get_feature_collection();
		if (!feature_collection.is_valid() ||
			!GPlatesAppLogic::ReconstructUtils::has_reconstruction_features(feature_collection))
		{
			continue;
		}

		GPlatesAppLogic::TotalReconstructionSequencePlateIdFinder plate_id_finder;

		GPlatesModel::FeatureCollectionHandle::const_iterator iter = feature_collection->begin();
		GPlatesModel::FeatureCollectionHandle::const_iterator end = feature_collection->end();
		for ( ; iter != end; ++iter)
		{
			plate_id_finder.reset();
			plate_id_finder.visit_feature(iter);
			if (!plate_id_finder.moving_ref_frame_plate_id() ||
				plate_id_finder.moving_ref_frame_plate_id().get() != moving_plate_id)
			{
				continue;
			}

			boost::optional<GPlatesPropertyValues::GpmlIrregularSampling::non_null_ptr_to_const_type> irregular_sampling =
					GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlIrregularSampling>(
							(*iter)->reference(),
							TOTAL_RECONSTRUCTION_POLE);
			if (!irregular_sampling ||
				irregular_sampling.get()->is_disabled())
			{
				continue;
			}

			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeSample>::const_iterator sample_iter =
					irregular_sampling.get()->time_samples().begin();
			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeSample>::const_iterator sample_end =
					irregular_sampling.get()->time_samples().end();
			for ( ; sample_iter != sample_end; ++sample_iter)
			{
				if (sample_iter->is_disabled())
				{
					continue;
				}

				const GPlatesPropertyValues::GeoTimeInstant time =
						sample_iter->valid_time()->get_time_position();
				if (!time.is_real())
				{
					continue;
				}

				times.insert(std::make_pair(time_key(time.value()), time.value()));
			}
		}
	}

	std::vector<double> ascending_times;
	ascending_times.reserve(times.size());
	for (const auto &time : times)
	{
		ascending_times.push_back(time.second);
	}

	return ascending_times;
}


std::vector<GPlatesGui::RotationNavigation::HandOffAge>
GPlatesGui::RotationNavigation::get_hand_off_ages(
		const GPlatesPresentation::VisualLayers &visual_layers)
{
	std::map<long long, HandOffAge> hand_off_ages;
	std::set<const GPlatesModel::FeatureHandle *> visited_features;

	const unsigned int num_layers = visual_layers.size();
	for (unsigned int n = 0; n < num_layers; ++n)
	{
		boost::shared_ptr<const GPlatesPresentation::VisualLayer> visual_layer =
				visual_layers.visual_layer_at(n).lock();
		if (!visual_layer ||
			!visual_layer->is_visible())
		{
			continue;
		}

		const unsigned int layer_type = visual_layer->get_layer_type();
		if (layer_type != static_cast<unsigned int>(GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER) &&
			layer_type != static_cast<unsigned int>(GPlatesAppLogic::LayerTaskType::TOPOLOGY_NETWORK_RESOLVER))
		{
			continue;
		}

		const GPlatesAppLogic::Layer &layer = visual_layer->get_reconstruct_graph_layer();
		if (!layer.is_valid() ||
			!layer.is_active())
		{
			continue;
		}

		const std::vector<GPlatesAppLogic::Layer::InputConnection> input_connections =
				layer.get_channel_inputs(layer.get_main_input_feature_collection_channel());
		for (const GPlatesAppLogic::Layer::InputConnection &input_connection : input_connections)
		{
			boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input_connection.get_input_file();
			if (!input_file)
			{
				continue;
			}

			add_feature_collection_topology_ages(
					input_file->get_feature_collection(),
					visited_features,
					hand_off_ages);
		}
	}

	std::vector<HandOffAge> ascending_hand_off_ages;
	ascending_hand_off_ages.reserve(hand_off_ages.size());
	for (const auto &hand_off_age : hand_off_ages)
	{
		ascending_hand_off_ages.push_back(hand_off_age.second);
	}

	return ascending_hand_off_ages;
}


boost::optional<std::size_t>
GPlatesGui::RotationNavigation::find_older(
		const std::vector<double> &ascending_times,
		const double &current_time)
{
	for (std::size_t n = 0; n < ascending_times.size(); ++n)
	{
		if (ascending_times[n] > current_time + NAVIGATION_TOLERANCE)
		{
			return n;
		}
	}

	return boost::none;
}


boost::optional<std::size_t>
GPlatesGui::RotationNavigation::find_younger(
		const std::vector<double> &ascending_times,
		const double &current_time)
{
	for (std::size_t n = ascending_times.size(); n > 0; --n)
	{
		if (ascending_times[n - 1] < current_time - NAVIGATION_TOLERANCE)
		{
			return n - 1;
		}
	}

	return boost::none;
}
