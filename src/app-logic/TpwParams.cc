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

#include "TpwParams.h"

#include "scribe/Scribe.h"


namespace
{
	// The 13 Torsvik master plates used in the MyModel reference implementation.
	GPlatesAppLogic::TpwParams::plate_id_set_type
	default_torsvik_13()
	{
		GPlatesAppLogic::TpwParams::plate_id_set_type s;
		s.insert(701); s.insert(714); s.insert(715); s.insert(709);
		s.insert(702); s.insert(101); s.insert(102); s.insert(302);
		s.insert(201); s.insert(802); s.insert(801); s.insert(501);
		s.insert(503);
		return s;
	}
}


GPlatesAppLogic::TpwParams::TpwParams() :
	d_plate_id_subset(default_torsvik_13()),
	d_anchor_plate_id_override(4),   // MyModel paleomagnetic frame
	d_delta_time(1.0),
	d_delta_time_type(VelocityDeltaTime::T_PLUS_DELTA_T_TO_T),
	d_grid_spacing_degrees(1.0),
	d_axis_lat_threshold_degrees(15.0),
	d_show_omega_pole(true),
	d_show_com(true),
	d_show_tpw_axis(true)
{
}


bool
GPlatesAppLogic::TpwParams::operator==(
		const TpwParams &rhs) const
{
	return d_plate_id_subset == rhs.d_plate_id_subset &&
			d_anchor_plate_id_override == rhs.d_anchor_plate_id_override &&
			d_delta_time == rhs.d_delta_time &&
			d_delta_time_type == rhs.d_delta_time_type &&
			d_grid_spacing_degrees == rhs.d_grid_spacing_degrees &&
			d_axis_lat_threshold_degrees == rhs.d_axis_lat_threshold_degrees &&
			d_show_omega_pole == rhs.d_show_omega_pole &&
			d_show_com == rhs.d_show_com &&
			d_show_tpw_axis == rhs.d_show_tpw_axis;
}


bool
GPlatesAppLogic::TpwParams::operator<(
		const TpwParams &rhs) const
{
	// Lexicographic ordering over the same fields used in operator==.
	if (d_plate_id_subset != rhs.d_plate_id_subset)
	{
		return d_plate_id_subset < rhs.d_plate_id_subset;
	}
	if (d_anchor_plate_id_override != rhs.d_anchor_plate_id_override)
	{
		return d_anchor_plate_id_override < rhs.d_anchor_plate_id_override;
	}
	if (d_delta_time != rhs.d_delta_time)
	{
		return d_delta_time < rhs.d_delta_time;
	}
	if (d_delta_time_type != rhs.d_delta_time_type)
	{
		return d_delta_time_type < rhs.d_delta_time_type;
	}
	if (d_grid_spacing_degrees != rhs.d_grid_spacing_degrees)
	{
		return d_grid_spacing_degrees < rhs.d_grid_spacing_degrees;
	}
	if (d_axis_lat_threshold_degrees != rhs.d_axis_lat_threshold_degrees)
	{
		return d_axis_lat_threshold_degrees < rhs.d_axis_lat_threshold_degrees;
	}
	if (d_show_omega_pole != rhs.d_show_omega_pole)
	{
		return d_show_omega_pole < rhs.d_show_omega_pole;
	}
	if (d_show_com != rhs.d_show_com)
	{
		return d_show_com < rhs.d_show_com;
	}
	return d_show_tpw_axis < rhs.d_show_tpw_axis;
}


GPlatesScribe::TranscribeResult
GPlatesAppLogic::TpwParams::transcribe(
		GPlatesScribe::Scribe &scribe,
		bool /*transcribed_construct_data*/)
{
	// Provide default values for failed parameters instead of returning failure,
	// to stay backward/forward compatible across parameter additions/removals.
	static const TpwParams DEFAULT_PARAMS;

	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_plate_id_subset, "plate_id_subset"))
	{
		d_plate_id_subset = DEFAULT_PARAMS.d_plate_id_subset;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_anchor_plate_id_override, "anchor_plate_id_override"))
	{
		d_anchor_plate_id_override = DEFAULT_PARAMS.d_anchor_plate_id_override;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_delta_time, "delta_time"))
	{
		d_delta_time = DEFAULT_PARAMS.d_delta_time;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_delta_time_type, "delta_time_type"))
	{
		d_delta_time_type = DEFAULT_PARAMS.d_delta_time_type;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_grid_spacing_degrees, "grid_spacing_degrees"))
	{
		d_grid_spacing_degrees = DEFAULT_PARAMS.d_grid_spacing_degrees;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_axis_lat_threshold_degrees, "axis_lat_threshold_degrees"))
	{
		d_axis_lat_threshold_degrees = DEFAULT_PARAMS.d_axis_lat_threshold_degrees;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_show_omega_pole, "show_omega_pole"))
	{
		d_show_omega_pole = DEFAULT_PARAMS.d_show_omega_pole;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_show_com, "show_com"))
	{
		d_show_com = DEFAULT_PARAMS.d_show_com;
	}
	if (!scribe.transcribe(TRANSCRIBE_SOURCE, d_show_tpw_axis, "show_tpw_axis"))
	{
		d_show_tpw_axis = DEFAULT_PARAMS.d_show_tpw_axis;
	}

	return GPlatesScribe::TRANSCRIBE_SUCCESS;
}
