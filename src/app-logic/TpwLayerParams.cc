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

#include "TpwLayerParams.h"


void
GPlatesAppLogic::TpwLayerParams::set_tpw_params(
		const TpwParams &tpw_params)
{
	if (d_tpw_params == tpw_params)
	{
		return;
	}
	d_tpw_params = tpw_params;
	Q_EMIT modified_tpw_params(*this);
	emit_modified();
}
