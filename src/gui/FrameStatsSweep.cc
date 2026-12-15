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
#include <set>
#include <QTimer>

#include "FrameStatsSweep.h"

#include "app-logic/ApplicationState.h"
#include "app-logic/Layer.h"
#include "app-logic/LayerTaskType.h"
#include "app-logic/Reconstruction.h"
#include "app-logic/ReconstructGraph.h"
#include "app-logic/TopologyUtils.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimePeriod.h"


GPlatesGui::FrameStatsSweep::FrameStatsSweep(
		GPlatesAppLogic::ApplicationState &application_state,
		QObject *parent_) :
	QObject(parent_),
	d_application_state(application_state),
	d_cache_anchor_plate_id(application_state.get_current_anchored_plate_id()),
	d_sweep_time_step(0),
	d_next_sweep_order_index(0),
	d_sweeping(false),
	d_sweep_elapsed_seconds(0),
	d_num_swept_in_model_state(0)
{
}


GPlatesGui::FrameStatsSweep::time_key_type
GPlatesGui::FrameStatsSweep::get_time_key(
		const double &time)
{
	// Times closer than 0.001 Myr are the same time.
	return static_cast<time_key_type>(std::llround(time * 1000.0));
}


void
GPlatesGui::FrameStatsSweep::get_active_topology_layer_proxies(
		std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> &proxies) const
{
	d_application_state.get_current_reconstruction()
			.get_active_layer_outputs<GPlatesAppLogic::TopologyGeometryResolverLayerProxy>(proxies);
}


bool
GPlatesGui::FrameStatsSweep::check_model_state()
{
	std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> proxies;
	get_active_topology_layer_proxies(proxies);
	const GPlatesModel::integer_plate_id_type anchor_plate_id = d_application_state.get_current_anchored_plate_id();

	bool changed = (anchor_plate_id != d_cache_anchor_plate_id) ||
			(proxies.size() != d_observed_proxies.size());
	for (unsigned int n = 0; !changed && n < proxies.size(); ++n)
	{
		// Note: 'get_subject_token()' polls the proxy's inputs (rotations, topological sections).
		changed = (proxies[n] != d_observed_proxies[n].first) ||
				!proxies[n]->get_subject_token().is_observer_up_to_date(d_observed_proxies[n].second);
	}

	if (!changed)
	{
		return false;
	}

	// Observe the current proxies.
	d_observed_proxies.clear();
	for (const auto &proxy : proxies)
	{
		GPlatesUtils::ObserverToken observer_token;
		proxy->get_subject_token().update_observer(observer_token);
		d_observed_proxies.push_back(std::make_pair(proxy, observer_token));
	}

	// Keep the last sweep's results (if any) for comparison.
	std::vector<GPlatesAppLogic::AbsoluteFrameStatsResult> sweep_results;
	for (const double &time : d_sweep_times)
	{
		const auto iter = d_cache.find(get_time_key(time));
		if (iter != d_cache.end())
		{
			sweep_results.push_back(iter->second);
		}
	}
	// Only if a sweep ran in this model state (not just a few times the live panel computed).
	if (d_num_swept_in_model_state >= 2 &&
		sweep_results.size() >= 2)
	{
		d_previous_sweep.swap(sweep_results);
	}
	d_num_swept_in_model_state = 0;

	d_cache.clear();
	d_cache_anchor_plate_id = anchor_plate_id;

	Q_EMIT model_changed();

	return true;
}


const GPlatesAppLogic::AbsoluteFrameStatsResult &
GPlatesGui::FrameStatsSweep::get_current_stats()
{
	check_model_state();

	const double time = d_application_state.get_current_reconstruction_time();
	const time_key_type time_key = get_time_key(time);

	auto iter = d_cache.find(time_key);
	if (iter == d_cache.end())
	{
		std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> proxies;
		get_active_topology_layer_proxies(proxies);

		iter = d_cache.insert(std::make_pair(
				time_key,
				GPlatesAppLogic::compute_absolute_frame_stats(proxies, time, d_cache_anchor_plate_id))).first;
	}

	return iter->second;
}


const GPlatesAppLogic::AbsoluteFrameStatsResult *
GPlatesGui::FrameStatsSweep::find(
		const double &time) const
{
	const auto iter = d_cache.find(get_time_key(time));
	return iter != d_cache.end() ? &iter->second : nullptr;
}


void
GPlatesGui::FrameStatsSweep::start_sweep(
		double from_time,
		double to_time,
		double time_step)
{
	if (from_time > to_time)
	{
		std::swap(from_time, to_time);
	}
	if (!(time_step > 0))
	{
		time_step = 5.0;
	}

	d_sweep_times.clear();
	const int num_steps = static_cast<int>(std::floor((to_time - from_time) / time_step + 1e-6));
	for (int n = 0; n <= num_steps; ++n)
	{
		d_sweep_times.push_back(from_time + n * time_step);
	}
	d_sweep_time_step = time_step;

	// Coarse to fine: every 16th time first, then every 8th, ... so the curves take shape early.
	d_sweep_order.clear();
	std::vector<bool> ordered(d_sweep_times.size(), false);
	for (unsigned int stride = 16; stride >= 1; stride /= 2)
	{
		for (unsigned int n = 0; n < d_sweep_times.size(); n += stride)
		{
			if (!ordered[n])
			{
				ordered[n] = true;
				d_sweep_order.push_back(n);
			}
		}
	}
	// Always include the oldest time early (the grid may not end on a multiple of 16).
	if (!d_sweep_times.empty())
	{
		const unsigned int last = d_sweep_times.size() - 1;
		d_sweep_order.erase(std::remove(d_sweep_order.begin(), d_sweep_order.end(), last), d_sweep_order.end());
		d_sweep_order.insert(d_sweep_order.begin() + std::min<std::size_t>(1, d_sweep_order.size()), last);
	}

	d_next_sweep_order_index = 0;
	d_sweep_timer.start();
	d_sweep_elapsed_seconds = 0;

	if (!d_sweeping)
	{
		d_sweeping = true;
		QTimer::singleShot(0, this, SLOT(compute_next_sweep_time()));
	}
}


void
GPlatesGui::FrameStatsSweep::cancel_sweep()
{
	if (d_sweeping)
	{
		stop_sweep(false/*completed*/);
	}
}


void
GPlatesGui::FrameStatsSweep::stop_sweep(
		bool completed)
{
	d_sweeping = false;
	d_sweep_elapsed_seconds = 1e-3 * d_sweep_timer.elapsed();
	Q_EMIT sweep_stopped(completed);
}


int
GPlatesGui::FrameStatsSweep::get_num_sweep_times_done() const
{
	int num_done = 0;
	for (const double &time : d_sweep_times)
	{
		if (d_cache.find(get_time_key(time)) != d_cache.end())
		{
			++num_done;
		}
	}
	return num_done;
}


double
GPlatesGui::FrameStatsSweep::get_sweep_elapsed_seconds() const
{
	return d_sweeping ? 1e-3 * d_sweep_timer.elapsed() : d_sweep_elapsed_seconds;
}


void
GPlatesGui::FrameStatsSweep::clear_previous_sweep()
{
	d_previous_sweep.clear();
}


void
GPlatesGui::FrameStatsSweep::compute_next_sweep_time()
{
	if (!d_sweeping)
	{
		return;
	}

	// An edit (or anchor change) since the last step makes the results so far a mix of two models.
	if (check_model_state())
	{
		stop_sweep(false/*completed*/);
		return;
	}

	// Skip times already cached (eg, by an earlier sweep or by the live panel).
	while (d_next_sweep_order_index < d_sweep_order.size() &&
		d_cache.find(get_time_key(d_sweep_times[d_sweep_order[d_next_sweep_order_index]])) != d_cache.end())
	{
		++d_next_sweep_order_index;
	}

	if (d_next_sweep_order_index >= d_sweep_order.size())
	{
		stop_sweep(true/*completed*/);
		return;
	}

	const double time = d_sweep_times[d_sweep_order[d_next_sweep_order_index]];
	++d_next_sweep_order_index;

	std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> proxies;
	get_active_topology_layer_proxies(proxies);
	d_cache.insert(std::make_pair(
			get_time_key(time),
			GPlatesAppLogic::compute_absolute_frame_stats(proxies, time, d_cache_anchor_plate_id)));
	++d_num_swept_in_model_state;

	Q_EMIT sweep_progressed();

	// Let the event loop run (paint, input) before the next time.
	QTimer::singleShot(0, this, SLOT(compute_next_sweep_time()));
}


boost::optional<double>
GPlatesGui::FrameStatsSweep::get_model_oldest_time() const
{
	static const GPlatesModel::PropertyName VALID_TIME = GPlatesModel::PropertyName::create_gml("validTime");

	boost::optional<double> oldest_time;
	std::set<const GPlatesModel::FeatureHandle *> visited_features;

	const GPlatesAppLogic::ReconstructGraph &reconstruct_graph = d_application_state.get_reconstruct_graph();
	for (const GPlatesAppLogic::Layer &layer : reconstruct_graph)
	{
		if (!layer.is_valid() ||
			!layer.is_active() ||
			layer.get_type() != GPlatesAppLogic::LayerTaskType::TOPOLOGY_GEOMETRY_RESOLVER)
		{
			continue;
		}

		for (const GPlatesAppLogic::Layer::InputConnection &input_connection :
			layer.get_channel_inputs(layer.get_main_input_feature_collection_channel()))
		{
			boost::optional<GPlatesAppLogic::Layer::InputFile> input_file = input_connection.get_input_file();
			if (!input_file)
			{
				continue;
			}

			const GPlatesModel::FeatureCollectionHandle::const_weak_ref feature_collection =
					input_file->get_feature_collection();
			if (!feature_collection.is_valid())
			{
				continue;
			}

			for (auto feature_iter = feature_collection->begin(); feature_iter != feature_collection->end(); ++feature_iter)
			{
				const GPlatesModel::FeatureHandle::const_weak_ref feature = (*feature_iter)->reference();
				if (!visited_features.insert(feature.handle_ptr()).second ||
					!GPlatesAppLogic::TopologyUtils::is_topological_boundary_feature(feature))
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
				if (begin.is_real() &&
					(!oldest_time || begin.value() > oldest_time.get()))
				{
					oldest_time = begin.value();
				}
			}
		}
	}

	return oldest_time;
}
