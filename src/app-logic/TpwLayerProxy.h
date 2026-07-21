/**
 * Copyright (C) 2026 The University of Sydney, Australia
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

#ifndef GPLATES_APP_LOGIC_TPWLAYERPROXY_H
#define GPLATES_APP_LOGIC_TPWLAYERPROXY_H

#include <utility>
#include <vector>
#include <boost/optional.hpp>

#include "LayerProxy.h"
#include "LayerProxyUtils.h"
#include "ReconstructLayerProxy.h"
#include "TpwParams.h"

#include "maths/PointOnSphere.h"
#include "maths/Real.h"

#include "model/types.h"

#include "utils/KeyValueCache.h"
#include "utils/SubjectObserverToken.h"


namespace GPlatesAppLogic
{
	class ApplicationState;

	/**
	 * The per-frame result computed by the True Polar Wander layer.
	 *
	 * All angular quantities are in radians / Myr (so |omega| converts to
	 * deg/Myr via convert_rad_to_deg). The point fields are unit vectors on
	 * the sphere, evaluated in the active anchor frame.
	 *
	 * If @a valid is false, the moment-of-inertia tensor was singular for
	 * this frame (too few grid points resolved at this age) and nothing
	 * should be rendered.
	 */
	struct TpwResult
	{
		TpwResult() :
			valid(false),
			reconstruction_time(0.0),
			anchor_plate_id(0),
			omega_x(0.0), omega_y(0.0), omega_z(0.0),
			omega_magnitude(0.0),
			axis_lat_deg(0.0),
			axis_lon_deg(0.0),
			com_lat_deg(0.0),
			com_lon_deg(0.0),
			s_spin(0.0),
			s_eq_com(0.0),
			s_eq_perp(0.0),
			n_grid_points(0)
		{  }

		bool valid;
		double reconstruction_time;
		GPlatesModel::integer_plate_id_type anchor_plate_id;

		// omega in radians / Myr, expressed in cartesian xyz.
		double omega_x;
		double omega_y;
		double omega_z;
		double omega_magnitude;        // radians / Myr

		// Geometry of the omega pole + COM.
		double axis_lat_deg;
		double axis_lon_deg;
		double com_lat_deg;
		double com_lon_deg;

		// Decomposition (radians / Myr).
		double s_spin;
		double s_eq_com;
		double s_eq_perp;

		// Number of grid points that contributed (post-mask, both endpoints reconstructed).
		unsigned int n_grid_points;
	};


	/**
	 * Layer proxy for the True Polar Wander layer.
	 *
	 * Computes a per-frame best-fit rigid-body angular velocity (omega) for the
	 * continental polygons connected via the domain channel(s), using the same
	 * L = I omega construction as vibeplate/scripts/tpw_orthoversion.py.
	 *
	 * Structurally parallel to VelocityFieldCalculatorLayerProxy: input layer
	 * proxies are tracked via @a LayerProxyUtils::InputLayerProxySequence, and
	 * results are cached per (reconstruction_time, params) in a small
	 * @a KeyValueCache. The present-day grid (lat/lon points sampling the
	 * continent polygons, tagged with plate id and cos(lat) weight) is rebuilt
	 * only when the input layer proxies or the relevant params change.
	 */
	class TpwLayerProxy :
			public LayerProxy
	{
	public:

		typedef GPlatesUtils::non_null_intrusive_ptr<TpwLayerProxy> non_null_ptr_type;
		typedef GPlatesUtils::non_null_intrusive_ptr<const TpwLayerProxy> non_null_ptr_to_const_type;

		static const unsigned int MAX_NUM_RESULTS_IN_CACHE = 2;

		static
		non_null_ptr_type
		create(
				const TpwParams &tpw_params = TpwParams(),
				unsigned int max_num_results_in_cache = MAX_NUM_RESULTS_IN_CACHE)
		{
			return non_null_ptr_type(new TpwLayerProxy(tpw_params, max_num_results_in_cache));
		}

		~TpwLayerProxy();


		/**
		 * Compute / fetch the TPW result for the current reconstruction time and params.
		 *
		 * Returns boost::none if no domain or rotation inputs are connected, or
		 * if the grid built from the inputs is empty (e.g. no polygons match the
		 * plate subset).
		 *
		 * If a result is returned but @a TpwResult::valid is false, the math ran
		 * but the moment-of-inertia tensor was singular at that frame (too few
		 * points). The renderer should draw nothing in that case.
		 */
		boost::optional<TpwResult>
		get_tpw_result();

		boost::optional<TpwResult>
		get_tpw_result(
				const TpwParams &tpw_params,
				const double &reconstruction_time);


		const double &
		get_current_reconstruction_time() const
		{
			return d_current_reconstruction_time;
		}

		const TpwParams &
		get_current_tpw_params() const
		{
			return d_current_tpw_params;
		}

		GPlatesModel::integer_plate_id_type
		get_current_anchor_plate_id() const
		{
			return d_current_anchor_plate_id;
		}


		const GPlatesUtils::SubjectToken &
		get_subject_token();


		virtual
		void
		accept_visitor(
				ConstLayerProxyVisitor &visitor) const
		{
			visitor.visit(GPlatesUtils::get_non_null_pointer(this));
		}

		virtual
		void
		accept_visitor(
				LayerProxyVisitor &visitor)
		{
			visitor.visit(GPlatesUtils::get_non_null_pointer(this));
		}


		//
		// Used by LayerTask.
		//

		void
		set_current_reconstruction_time(
				const double &reconstruction_time);

		void
		set_current_anchor_plate_id(
				GPlatesModel::integer_plate_id_type anchor_plate_id);

		void
		set_current_tpw_params(
				const TpwParams &tpw_params);

		void
		add_domain_reconstruct_layer_proxy(
				const ReconstructLayerProxy::non_null_ptr_type &domain_reconstruct_layer_proxy);

		void
		remove_domain_reconstruct_layer_proxy(
				const ReconstructLayerProxy::non_null_ptr_type &domain_reconstruct_layer_proxy);

	private:

		// Per (lat, lon, plate_id) grid point sampled from the present-day polygons.
		struct GridPoint
		{
			GridPoint(
					const GPlatesMaths::PointOnSphere &pd_point_,
					GPlatesModel::integer_plate_id_type plate_id_,
					double weight_) :
				pd_point(pd_point_),
				plate_id(plate_id_),
				weight(weight_)
			{  }

			GPlatesMaths::PointOnSphere pd_point;
			GPlatesModel::integer_plate_id_type plate_id;
			double weight;   // cos(present-day latitude)
		};

		typedef std::vector<GridPoint> grid_type;

		// Key into the per-frame result cache: (time, params, anchor).
		typedef std::pair<GPlatesMaths::real_t, std::pair<TpwParams, GPlatesModel::integer_plate_id_type> > result_cache_key_type;
		typedef boost::optional<TpwResult> result_cache_value_type;
		typedef GPlatesUtils::KeyValueCache<result_cache_key_type, result_cache_value_type> result_cache_type;


		LayerProxyUtils::InputLayerProxySequence<ReconstructLayerProxy>
				d_current_domain_reconstruct_layer_proxies;

		double d_current_reconstruction_time;
		GPlatesModel::integer_plate_id_type d_current_anchor_plate_id;
		TpwParams d_current_tpw_params;

		// Present-day grid; reset to boost::none when any input or grid-relevant
		// param changes. Lazily rebuilt on demand from the input layer proxies.
		boost::optional<grid_type> d_cached_grid;

		// The (plate_subset, grid_spacing) snapshot for which d_cached_grid is valid.
		// Lets us detect when *only* a grid-relevant param changed and rebuild.
		TpwParams::plate_id_set_type d_cached_grid_plate_subset;
		double d_cached_grid_spacing_degrees;

		result_cache_type d_cached_results;

		mutable GPlatesUtils::SubjectToken d_subject_token;


		TpwLayerProxy(
				const TpwParams &tpw_params,
				unsigned int max_num_results_in_cache);

		void
		reset_grid_and_results_cache();

		void
		reset_results_cache();

		template <class InputLayerProxyWrapperType>
		void
		check_input_layer_proxy(
				InputLayerProxyWrapperType &input_layer_proxy_wrapper);

		void
		check_input_layer_proxies();

		// Rebuild the present-day grid from the current domain proxies' input
		// feature collections. Returns false if the grid would be empty.
		bool
		rebuild_grid_if_needed();

		// Compute and cache a TpwResult for the given key. The cache slot is
		// passed by reference so the freshly-computed value can be stored.
		void
		compute_and_cache_result(
				result_cache_value_type &slot,
				const TpwParams &tpw_params,
				const double &reconstruction_time,
				GPlatesModel::integer_plate_id_type anchor_plate_id);
	};
}

#endif // GPLATES_APP_LOGIC_TPWLAYERPROXY_H
