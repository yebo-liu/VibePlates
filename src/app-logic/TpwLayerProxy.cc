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

#include <cmath>
#include <boost/foreach.hpp>

#include "TpwLayerProxy.h"

#include "GeometryUtils.h"
#include "ReconstructedFeatureGeometry.h"
#include "ReconstructionLayerProxy.h"
#include "ReconstructionTree.h"
#include "ReconstructionTreeCreator.h"
#include "VelocityDeltaTime.h"

#include "maths/FiniteRotation.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PolygonOnSphere.h"
#include "maths/SolveSymmetric3x3.h"


GPlatesAppLogic::TpwLayerProxy::TpwLayerProxy(
		const TpwParams &tpw_params,
		unsigned int max_num_results_in_cache) :
	d_current_reconstruction_time(0.0),
	d_current_anchor_plate_id(0),
	d_current_tpw_params(tpw_params),
	d_cached_grid_spacing_degrees(0.0),
	d_cached_results(max_num_results_in_cache)
{
}


GPlatesAppLogic::TpwLayerProxy::~TpwLayerProxy()
{
}


boost::optional<GPlatesAppLogic::TpwResult>
GPlatesAppLogic::TpwLayerProxy::get_tpw_result()
{
	return get_tpw_result(d_current_tpw_params, d_current_reconstruction_time);
}


boost::optional<GPlatesAppLogic::TpwResult>
GPlatesAppLogic::TpwLayerProxy::get_tpw_result(
		const TpwParams &tpw_params,
		const double &reconstruction_time)
{
	if (d_current_domain_reconstruct_layer_proxies.empty())
	{
		return boost::none;
	}

	check_input_layer_proxies();

	if (!rebuild_grid_if_needed())
	{
		return boost::none;
	}

	const GPlatesModel::integer_plate_id_type anchor =
			tpw_params.get_anchor_plate_id_override()
					? *tpw_params.get_anchor_plate_id_override()
					: d_current_anchor_plate_id;

	const result_cache_key_type key(
			GPlatesMaths::real_t(reconstruction_time),
			std::make_pair(tpw_params, anchor));

	result_cache_value_type &slot = d_cached_results.get_value(key);
	if (!slot)
	{
		compute_and_cache_result(slot, tpw_params, reconstruction_time, anchor);
	}
	return slot;
}


const GPlatesUtils::SubjectToken &
GPlatesAppLogic::TpwLayerProxy::get_subject_token()
{
	check_input_layer_proxies();
	return d_subject_token;
}


void
GPlatesAppLogic::TpwLayerProxy::set_current_reconstruction_time(
		const double &reconstruction_time)
{
	d_current_reconstruction_time = reconstruction_time;
}


void
GPlatesAppLogic::TpwLayerProxy::set_current_anchor_plate_id(
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	if (d_current_anchor_plate_id == anchor_plate_id)
	{
		return;
	}
	d_current_anchor_plate_id = anchor_plate_id;
	reset_results_cache();
	d_subject_token.invalidate();
}


void
GPlatesAppLogic::TpwLayerProxy::set_current_tpw_params(
		const TpwParams &tpw_params)
{
	if (d_current_tpw_params == tpw_params)
	{
		return;
	}

	const bool grid_invalidating_change =
			d_current_tpw_params.get_plate_id_subset() != tpw_params.get_plate_id_subset() ||
			d_current_tpw_params.get_grid_spacing_degrees() != tpw_params.get_grid_spacing_degrees();

	d_current_tpw_params = tpw_params;

	if (grid_invalidating_change)
	{
		reset_grid_and_results_cache();
	}
	else
	{
		// Params still feed into the cache key so the existing results don't
		// need to be wiped — the new params just miss the cache once.
	}

	d_subject_token.invalidate();
}


void
GPlatesAppLogic::TpwLayerProxy::add_domain_reconstruct_layer_proxy(
		const ReconstructLayerProxy::non_null_ptr_type &domain_reconstruct_layer_proxy)
{
	d_current_domain_reconstruct_layer_proxies.add_input_layer_proxy(domain_reconstruct_layer_proxy);
	reset_grid_and_results_cache();
	d_subject_token.invalidate();
}


void
GPlatesAppLogic::TpwLayerProxy::remove_domain_reconstruct_layer_proxy(
		const ReconstructLayerProxy::non_null_ptr_type &domain_reconstruct_layer_proxy)
{
	d_current_domain_reconstruct_layer_proxies.remove_input_layer_proxy(domain_reconstruct_layer_proxy);
	reset_grid_and_results_cache();
	d_subject_token.invalidate();
}


void
GPlatesAppLogic::TpwLayerProxy::reset_grid_and_results_cache()
{
	d_cached_grid = boost::none;
	d_cached_results.clear();
}


void
GPlatesAppLogic::TpwLayerProxy::reset_results_cache()
{
	d_cached_results.clear();
}


template <class InputLayerProxyWrapperType>
void
GPlatesAppLogic::TpwLayerProxy::check_input_layer_proxy(
		InputLayerProxyWrapperType &input_layer_proxy_wrapper)
{
	if (!input_layer_proxy_wrapper.is_up_to_date())
	{
		reset_grid_and_results_cache();
		input_layer_proxy_wrapper.set_up_to_date();
		d_subject_token.invalidate();
	}
}


void
GPlatesAppLogic::TpwLayerProxy::check_input_layer_proxies()
{
	BOOST_FOREACH(
			LayerProxyUtils::InputLayerProxy<ReconstructLayerProxy> &domain_reconstruct_layer_proxy,
			d_current_domain_reconstruct_layer_proxies)
	{
		check_input_layer_proxy(domain_reconstruct_layer_proxy);
	}
}


bool
GPlatesAppLogic::TpwLayerProxy::rebuild_grid_if_needed()
{
	const TpwParams::plate_id_set_type &subset = d_current_tpw_params.get_plate_id_subset();
	const double spacing_deg = d_current_tpw_params.get_grid_spacing_degrees();

	if (d_cached_grid &&
		d_cached_grid_plate_subset == subset &&
		d_cached_grid_spacing_degrees == spacing_deg)
	{
		return !d_cached_grid->empty();
	}

	d_cached_grid = grid_type();
	d_cached_grid_plate_subset = subset;
	d_cached_grid_spacing_degrees = spacing_deg;

	// Collect (plate_id, polygon) pairs from every domain layer's present-day
	// reconstructed feature geometries (which equal the raw geometries at t=0).
	std::vector< std::pair<GPlatesModel::integer_plate_id_type,
			GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> > polygons;

	BOOST_FOREACH(
			LayerProxyUtils::InputLayerProxy<ReconstructLayerProxy> &domain_reconstruct_layer_proxy,
			d_current_domain_reconstruct_layer_proxies)
	{
		std::vector<ReconstructedFeatureGeometry::non_null_ptr_type> pd_rfgs;
		domain_reconstruct_layer_proxy.get_input_layer_proxy()
				->get_reconstructed_feature_geometries(pd_rfgs, 0.0);

		BOOST_FOREACH(const ReconstructedFeatureGeometry::non_null_ptr_type &rfg, pd_rfgs)
		{
			boost::optional<GPlatesModel::integer_plate_id_type> opt_pid = rfg->reconstruction_plate_id();
			if (!opt_pid)
			{
				continue;
			}
			if (!subset.empty() && subset.find(*opt_pid) == subset.end())
			{
				continue;
			}

			boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> polygon =
					GeometryUtils::get_polygon_on_sphere(*rfg->reconstructed_geometry());
			if (!polygon)
			{
				continue;
			}

			polygons.push_back(std::make_pair(*opt_pid, *polygon));
		}
	}

	if (polygons.empty())
	{
		return false;
	}

	// Rasterize: walk a (lat, lon) grid, test each candidate point against the
	// polygons in order, and record the first plate id that contains it. The
	// Python reference uses the same first-match policy with `break`.
	const double step = (spacing_deg > 0.0) ? spacing_deg : 1.0;
	const double lat_start = -90.0 + step;   // skip the actual poles (Python uses -89..89)
	const double lat_end   =  90.0 - step / 2.0;

	for (double lat = lat_start; lat <= lat_end; lat += step)
	{
		const double cos_lat = std::cos(GPlatesMaths::convert_deg_to_rad(lat));

		for (double lon = -180.0; lon < 180.0 - 1.0e-9; lon += step)
		{
			const GPlatesMaths::PointOnSphere pt =
					GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(lat, lon));

			for (std::size_t i = 0; i < polygons.size(); ++i)
			{
				if (polygons[i].second->is_point_in_polygon(pt))
				{
					d_cached_grid->push_back(GridPoint(pt, polygons[i].first, cos_lat));
					break;
				}
			}
		}
	}

	return !d_cached_grid->empty();
}


void
GPlatesAppLogic::TpwLayerProxy::compute_and_cache_result(
		result_cache_value_type &slot,
		const TpwParams &tpw_params,
		const double &reconstruction_time,
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	slot = boost::none;

	if (!d_cached_grid || d_cached_grid->empty())
	{
		return;
	}

	// We need the rotation tree creator. Every domain ReconstructLayer brings
	// its own ReconstructionLayerProxy, and in practice users connect all of
	// them to the same rotation layer; use the first.
	if (d_current_domain_reconstruct_layer_proxies.empty())
	{
		return;
	}
	ReconstructionLayerProxy::non_null_ptr_type reconstruction_layer_proxy =
			d_current_domain_reconstruct_layer_proxies.begin()->get_input_layer_proxy()
					->get_current_reconstruction_layer_proxy();
	ReconstructionTreeCreator tree_creator =
			reconstruction_layer_proxy->get_reconstruction_tree_creator();

	// Resolve the finite-difference interval. VelocityDeltaTime::get_time_range
	// returns (older, younger) per its contract.
	const std::pair<double, double> delta_times = VelocityDeltaTime::get_time_range(
			tpw_params.get_delta_time_type(),
			reconstruction_time,
			tpw_params.get_delta_time());
	const double t_old   = delta_times.first;
	const double t_young = delta_times.second;
	const double dt      = t_old - t_young;
	if (!(dt > 0.0))
	{
		return;
	}

	const ReconstructionTree::non_null_ptr_to_const_type tree_young =
			tree_creator.get_reconstruction_tree(t_young, anchor_plate_id);
	const ReconstructionTree::non_null_ptr_to_const_type tree_old =
			tree_creator.get_reconstruction_tree(t_old,   anchor_plate_id);

	// Per-plate cache of (rot_young, rot_old) pairs so we only walk the
	// reconstruction tree once per plate id, not once per grid point.
	std::map<GPlatesModel::integer_plate_id_type,
			boost::optional<std::pair<GPlatesMaths::FiniteRotation, GPlatesMaths::FiniteRotation> > >
			rot_cache;

	// Accumulators for I and L. The Python uses:
	//   I_jk = sum_p w_p (delta_jk - r_pj * r_pk)
	//   L_j  = sum_p w_p (r_p x v_p)_j
	double sum_w = 0.0;
	double Ixx = 0.0, Iyy = 0.0, Izz = 0.0;
	double Ixy = 0.0, Ixz = 0.0, Iyz = 0.0;
	double Lx = 0.0, Ly = 0.0, Lz = 0.0;
	double com_x = 0.0, com_y = 0.0, com_z = 0.0;
	unsigned int n_used = 0;

	BOOST_FOREACH(const GridPoint &gp, *d_cached_grid)
	{
		std::map<GPlatesModel::integer_plate_id_type,
				boost::optional<std::pair<GPlatesMaths::FiniteRotation, GPlatesMaths::FiniteRotation> > >::iterator
				rot_iter = rot_cache.find(gp.plate_id);
		if (rot_iter == rot_cache.end())
		{
			boost::optional<GPlatesMaths::FiniteRotation> rot_y =
					tree_young->get_composed_absolute_rotation_or_none(gp.plate_id);
			boost::optional<GPlatesMaths::FiniteRotation> rot_o =
					tree_old->get_composed_absolute_rotation_or_none(gp.plate_id);
			boost::optional<std::pair<GPlatesMaths::FiniteRotation, GPlatesMaths::FiniteRotation> > pair;
			if (rot_y && rot_o)
			{
				pair = std::make_pair(*rot_y, *rot_o);
			}
			rot_iter = rot_cache.insert(std::make_pair(gp.plate_id, pair)).first;
		}
		if (!rot_iter->second)
		{
			continue;
		}

		const GPlatesMaths::PointOnSphere pos_y = rot_iter->second->first  * gp.pd_point;
		const GPlatesMaths::PointOnSphere pos_o = rot_iter->second->second * gp.pd_point;

		const GPlatesMaths::UnitVector3D &y = pos_y.position_vector();
		const GPlatesMaths::UnitVector3D &o = pos_o.position_vector();

		// Midpoint position (NOT renormalized — matches the Python's `r = 0.5 * (pos_y + pos_o)`).
		const double rx = 0.5 * (y.x().dval() + o.x().dval());
		const double ry = 0.5 * (y.y().dval() + o.y().dval());
		const double rz = 0.5 * (y.z().dval() + o.z().dval());

		// Velocity = (pos_old - pos_young) / dt
		const double vx = (o.x().dval() - y.x().dval()) / dt;
		const double vy = (o.y().dval() - y.y().dval()) / dt;
		const double vz = (o.z().dval() - y.z().dval()) / dt;

		// r x v
		const double cx = ry * vz - rz * vy;
		const double cy = rz * vx - rx * vz;
		const double cz = rx * vy - ry * vx;

		const double w = gp.weight;
		sum_w += w;

		// I_jk = sum w (delta_jk - r_j r_k)
		Ixx += w * (1.0 - rx * rx);
		Iyy += w * (1.0 - ry * ry);
		Izz += w * (1.0 - rz * rz);
		Ixy += w * (    - rx * ry);
		Ixz += w * (    - rx * rz);
		Iyz += w * (    - ry * rz);

		// Note: the Python uses I = eye(3) * sum(w) - sum(w * r outer r). Our
		// accumulator (1 - r r) per point gives the same final tensor with one
		// fewer pass.

		Lx += w * cx;
		Ly += w * cy;
		Lz += w * cz;

		com_x += w * rx;
		com_y += w * ry;
		com_z += w * rz;

		++n_used;
	}

	if (n_used == 0 || sum_w <= 0.0)
	{
		return;
	}

	boost::optional<GPlatesMaths::SolveSymmetric3x3::Solution> omega_opt =
			GPlatesMaths::SolveSymmetric3x3::solve(
					Ixx, Iyy, Izz, Ixy, Ixz, Iyz,
					Lx,  Ly,  Lz);
	if (!omega_opt)
	{
		return;
	}

	TpwResult result;
	result.valid = true;
	result.reconstruction_time = reconstruction_time;
	result.anchor_plate_id = anchor_plate_id;
	result.omega_x = omega_opt->x;
	result.omega_y = omega_opt->y;
	result.omega_z = omega_opt->z;
	result.omega_magnitude = std::sqrt(
			result.omega_x * result.omega_x +
			result.omega_y * result.omega_y +
			result.omega_z * result.omega_z);
	result.n_grid_points = n_used;

	// COM longitude / latitude (normalize the weighted sum into a unit vector).
	const double com_norm = std::sqrt(com_x * com_x + com_y * com_y + com_z * com_z);
	if (com_norm > 0.0)
	{
		const double cx = com_x / com_norm;
		const double cy = com_y / com_norm;
		const double cz = com_z / com_norm;
		result.com_lat_deg = GPlatesMaths::convert_rad_to_deg(
				std::asin(cz > 1.0 ? 1.0 : (cz < -1.0 ? -1.0 : cz)));
		result.com_lon_deg = GPlatesMaths::convert_rad_to_deg(std::atan2(cy, cx));
	}

	// omega axis as a sphere point: lat = asin(omega_z / |omega|), lon = atan2(omega_y, omega_x).
	if (result.omega_magnitude > 0.0)
	{
		const double nz = result.omega_z / result.omega_magnitude;
		result.axis_lat_deg = GPlatesMaths::convert_rad_to_deg(
				std::asin(nz > 1.0 ? 1.0 : (nz < -1.0 ? -1.0 : nz)));
		result.axis_lon_deg = GPlatesMaths::convert_rad_to_deg(std::atan2(result.omega_y, result.omega_x));
	}

	// Orthoversion decomposition: ê_spin = (0,0,1), ê_COM, ê_perp.
	const double com_lon_rad = GPlatesMaths::convert_deg_to_rad(result.com_lon_deg);
	const double e_com_x  =  std::cos(com_lon_rad);
	const double e_com_y  =  std::sin(com_lon_rad);
	const double e_perp_x = -std::sin(com_lon_rad);
	const double e_perp_y =  std::cos(com_lon_rad);

	result.s_spin   = result.omega_z;
	result.s_eq_com = result.omega_x * e_com_x  + result.omega_y * e_com_y;
	result.s_eq_perp= result.omega_x * e_perp_x + result.omega_y * e_perp_y;

	slot = result;
}
