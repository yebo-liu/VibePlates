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

#ifndef GPLATES_GUI_FRAMESTATSSWEEP_H
#define GPLATES_GUI_FRAMESTATSSWEEP_H

#include <map>
#include <utility>
#include <vector>
#include <QElapsedTimer>
#include <QObject>

#include "app-logic/AbsoluteFrameStats.h"
#include "app-logic/TopologyGeometryResolverLayerProxy.h"

#include "model/types.h"

#include "utils/SubjectObserverToken.h"


namespace GPlatesAppLogic
{
	class ApplicationState;
}

namespace GPlatesGui
{
	/**
	 * Absolute Frame Stats over time: a cache of per-time results and a "time sweep" that fills it
	 * in the background.
	 *
	 * Cache: results are keyed by reconstruction time and are valid for one "model state" - the
	 * active topology (geometry resolver) layers, their inputs (features, rotations, topological
	 * sections; tracked with the layer proxies' subject tokens) and the anchor plate. When any of
	 * those change the cache is cleared; the last sweep's results are kept as the "previous sweep"
	 * so the charts can show the model before the change (or at the previous anchor).
	 *
	 * Sweep: computes the stats at a grid of times without changing the application's
	 * reconstruction time - topologies are resolved through the layer proxies at each time.
	 * It runs on the GUI thread one time per event-loop turn (layer proxies are not thread-safe),
	 * so the UI stays usable; times are visited coarse-to-fine so the shape of each curve shows early.
	 * A model change during the sweep stops it.
	 */
	class FrameStatsSweep :
			public QObject
	{
		Q_OBJECT

	public:

		explicit
		FrameStatsSweep(
				GPlatesAppLogic::ApplicationState &application_state,
				QObject *parent_ = nullptr);


		/**
		 * Checks whether the model state changed since the cache was filled and, if so, clears the
		 * cache (moving the sweep results to the previous sweep) and emits @a model_changed.
		 *
		 * Returns true if the cache was cleared.
		 */
		bool
		check_model_state();

		/**
		 * The stats at the current reconstruction time and anchor, from the cache or computed now
		 * (and cached).
		 */
		const GPlatesAppLogic::AbsoluteFrameStatsResult &
		get_current_stats();

		/**
		 * The cached stats at @a time (in the current model state), or null.
		 */
		const GPlatesAppLogic::AbsoluteFrameStatsResult *
		find(
				const double &time) const;


		/**
		 * Starts a sweep over @a from_time to @a to_time (inclusive, either order) every @a time_step.
		 * Times already cached are not recomputed. Replaces any running sweep.
		 */
		void
		start_sweep(
				double from_time,
				double to_time,
				double time_step);

		//! Stops a running sweep (the times done so far stay cached).
		void
		cancel_sweep();

		bool
		is_sweeping() const
		{
			return d_sweeping;
		}

		//! Times of the last (or running) sweep, ascending. Empty if there has been no sweep.
		const std::vector<double> &
		get_sweep_times() const
		{
			return d_sweep_times;
		}

		//! The time step of the last (or running) sweep.
		double
		get_sweep_time_step() const
		{
			return d_sweep_time_step;
		}

		//! The sweep times that have results in the current model state.
		int
		get_num_sweep_times_done() const;

		//! Seconds since the running (or last) sweep started.
		double
		get_sweep_elapsed_seconds() const;

		/**
		 * The results of the last sweep before the most recent model change (ascending time).
		 * Empty if none.
		 */
		const std::vector<GPlatesAppLogic::AbsoluteFrameStatsResult> &
		get_previous_sweep() const
		{
			return d_previous_sweep;
		}

		//! Forget the previous sweep.
		void
		clear_previous_sweep();


		/**
		 * The oldest begin time of the topological plate polygons in the active topology layers
		 * (distant past ignored), or none if there are none.
		 */
		boost::optional<double>
		get_model_oldest_time() const;

	Q_SIGNALS:

		//! One more sweep time has been computed.
		void
		sweep_progressed();

		//! The sweep finished (@a completed true) or was cancelled / stopped by a model change.
		void
		sweep_stopped(
				bool completed);

		//! The cache was cleared because the model (or anchor) changed.
		void
		model_changed();

	private Q_SLOTS:

		void
		compute_next_sweep_time();

	private:

		typedef long long time_key_type;

		static
		time_key_type
		get_time_key(
				const double &time);

		void
		get_active_topology_layer_proxies(
				std::vector<GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type> &proxies) const;

		void
		stop_sweep(
				bool completed);


		GPlatesAppLogic::ApplicationState &d_application_state;

		//! The topology layer proxies (and their observer tokens) the cache is valid for.
		std::vector<std::pair<
				GPlatesAppLogic::TopologyGeometryResolverLayerProxy::non_null_ptr_type,
				GPlatesUtils::ObserverToken>> d_observed_proxies;

		//! The anchor plate the cache is valid for.
		GPlatesModel::integer_plate_id_type d_cache_anchor_plate_id;

		std::map<time_key_type, GPlatesAppLogic::AbsoluteFrameStatsResult> d_cache;

		GPlatesAppLogic::AbsoluteFrameStatsResult d_empty_result;

		std::vector<double> d_sweep_times;
		double d_sweep_time_step;
		//! Indices into @a d_sweep_times in the order they are computed (coarse to fine).
		std::vector<unsigned int> d_sweep_order;
		unsigned int d_next_sweep_order_index;
		bool d_sweeping;
		QElapsedTimer d_sweep_timer;
		double d_sweep_elapsed_seconds;

		//! Number of times computed by sweeps since the last model change.
		int d_num_swept_in_model_state;

		std::vector<GPlatesAppLogic::AbsoluteFrameStatsResult> d_previous_sweep;
	};
}

#endif // GPLATES_GUI_FRAMESTATSSWEEP_H
