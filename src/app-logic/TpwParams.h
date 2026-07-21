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

#ifndef GPLATES_APP_LOGIC_TPWPARAMS_H
#define GPLATES_APP_LOGIC_TPWPARAMS_H

#include <set>
#include <boost/operators.hpp>
#include <boost/optional.hpp>

#include "VelocityDeltaTime.h"

#include "maths/Real.h"

#include "model/types.h"

#include "scribe/Transcribe.h"


namespace GPlatesAppLogic
{
	/**
	 * Configuration for the True Polar Wander layer.
	 *
	 * Drives the per-frame L = I omega computation: which plates contribute,
	 * the present-day grid spacing used to sample those plates, the velocity
	 * delta time, and the equator-latitude threshold used to flag a frame as
	 * "TPW-like" in the renderer.
	 */
	class TpwParams :
			public boost::less_than_comparable<TpwParams>,
			public boost::equality_comparable<TpwParams>
	{
	public:

		TpwParams();

		typedef std::set<GPlatesModel::integer_plate_id_type> plate_id_set_type;

		/**
		 * If empty, every plate ID found in the domain feature collection
		 * contributes. Otherwise, only features whose reconstruction plate ID
		 * is in this set contribute (the MyModel default is the 13 Torsvik
		 * master plates).
		 */
		const plate_id_set_type &
		get_plate_id_subset() const
		{
			return d_plate_id_subset;
		}

		void
		set_plate_id_subset(
				const plate_id_set_type &plate_id_subset)
		{
			d_plate_id_subset = plate_id_subset;
		}


		/**
		 * If set, override the session's anchor plate when fetching rotations.
		 * If boost::none, the session anchor is used.
		 */
		const boost::optional<GPlatesModel::integer_plate_id_type> &
		get_anchor_plate_id_override() const
		{
			return d_anchor_plate_id_override;
		}

		void
		set_anchor_plate_id_override(
				const boost::optional<GPlatesModel::integer_plate_id_type> &anchor)
		{
			d_anchor_plate_id_override = anchor;
		}


		double
		get_delta_time() const
		{
			return d_delta_time.dval();
		}

		void
		set_delta_time(
				const double &delta_time)
		{
			d_delta_time = delta_time;
		}


		VelocityDeltaTime::Type
		get_delta_time_type() const
		{
			return d_delta_time_type;
		}

		void
		set_delta_time_type(
				VelocityDeltaTime::Type delta_time_type)
		{
			d_delta_time_type = delta_time_type;
		}


		/**
		 * Spacing of the present-day grid (in degrees) used to sample the
		 * domain polygons. 1.0 matches the Python reference; larger values
		 * trade accuracy for speed.
		 */
		double
		get_grid_spacing_degrees() const
		{
			return d_grid_spacing_degrees.dval();
		}

		void
		set_grid_spacing_degrees(
				const double &grid_spacing_degrees)
		{
			d_grid_spacing_degrees = grid_spacing_degrees;
		}


		/**
		 * A frame is rendered as "TPW-like" (green) when |axis_lat| is below
		 * this threshold (degrees). Defaults to 15° following the Python.
		 */
		double
		get_axis_lat_threshold_degrees() const
		{
			return d_axis_lat_threshold_degrees.dval();
		}

		void
		set_axis_lat_threshold_degrees(
				const double &axis_lat_threshold_degrees)
		{
			d_axis_lat_threshold_degrees = axis_lat_threshold_degrees;
		}


		bool
		get_show_omega_pole() const
		{
			return d_show_omega_pole;
		}

		void
		set_show_omega_pole(bool v)
		{
			d_show_omega_pole = v;
		}


		bool
		get_show_com() const
		{
			return d_show_com;
		}

		void
		set_show_com(bool v)
		{
			d_show_com = v;
		}


		bool
		get_show_tpw_axis() const
		{
			return d_show_tpw_axis;
		}

		void
		set_show_tpw_axis(bool v)
		{
			d_show_tpw_axis = v;
		}


		bool
		operator==(
				const TpwParams &rhs) const;

		bool
		operator<(
				const TpwParams &rhs) const;

	private:

		plate_id_set_type d_plate_id_subset;
		boost::optional<GPlatesModel::integer_plate_id_type> d_anchor_plate_id_override;

		GPlatesMaths::Real d_delta_time;
		VelocityDeltaTime::Type d_delta_time_type;

		GPlatesMaths::Real d_grid_spacing_degrees;
		GPlatesMaths::Real d_axis_lat_threshold_degrees;

		bool d_show_omega_pole;
		bool d_show_com;
		bool d_show_tpw_axis;

	private: // Transcribe for sessions/projects...

		friend class GPlatesScribe::Access;

		GPlatesScribe::TranscribeResult
		transcribe(
				GPlatesScribe::Scribe &scribe,
				bool transcribed_construct_data);
	};
}

#endif // GPLATES_APP_LOGIC_TPWPARAMS_H
