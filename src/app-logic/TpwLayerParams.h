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

#ifndef GPLATES_APP_LOGIC_TPWLAYERPARAMS_H
#define GPLATES_APP_LOGIC_TPWLAYERPARAMS_H

#include <QObject>

#include "LayerParams.h"
#include "TpwParams.h"


namespace GPlatesAppLogic
{
	/**
	 * App-logic parameters for the True Polar Wander layer.
	 *
	 * Mirrors VelocityFieldCalculatorLayerParams in shape: just a thin
	 * QObject wrapper around TpwParams that emits a signal when the params
	 * are mutated, so the layer task can forward the change to the proxy.
	 */
	class TpwLayerParams :
			public LayerParams
	{
		Q_OBJECT

	public:

		typedef GPlatesUtils::non_null_intrusive_ptr<TpwLayerParams> non_null_ptr_type;
		typedef GPlatesUtils::non_null_intrusive_ptr<const TpwLayerParams> non_null_ptr_to_const_type;

		static
		non_null_ptr_type
		create()
		{
			return non_null_ptr_type(new TpwLayerParams());
		}

		const TpwParams &
		get_tpw_params() const
		{
			return d_tpw_params;
		}

		void
		set_tpw_params(
				const TpwParams &tpw_params);

	Q_SIGNALS:

		void
		modified_tpw_params(
				GPlatesAppLogic::TpwLayerParams &layer_params);

	private:

		TpwParams d_tpw_params;

		TpwLayerParams()
		{  }
	};
}

#endif // GPLATES_APP_LOGIC_TPWLAYERPARAMS_H
