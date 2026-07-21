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

#ifndef GPLATES_PRESENTATION_TPWVISUALLAYERPARAMS_H
#define GPLATES_PRESENTATION_TPWVISUALLAYERPARAMS_H

#include <boost/optional.hpp>

#include "VisualLayerParams.h"

#include "app-logic/TpwLayerProxy.h"


namespace GPlatesPresentation
{
	/**
	 * Presentation-side parameters for the True Polar Wander visual layer.
	 *
	 * Holds visual options (point/line size hints) plus the most-recently
	 * rendered @a TpwResult so the options widget can display it as a HUD
	 * without re-running the computation.
	 */
	class TpwVisualLayerParams :
			public VisualLayerParams
	{
		Q_OBJECT

	public:

		typedef GPlatesUtils::non_null_intrusive_ptr<TpwVisualLayerParams> non_null_ptr_type;
		typedef GPlatesUtils::non_null_intrusive_ptr<const TpwVisualLayerParams> non_null_ptr_to_const_type;

		static
		non_null_ptr_type
		create(
				GPlatesAppLogic::LayerParams::non_null_ptr_type layer_params)
		{
			return new TpwVisualLayerParams(layer_params);
		}


		float
		get_pole_point_size() const
		{
			return d_pole_point_size;
		}

		void
		set_pole_point_size(float v)
		{
			d_pole_point_size = v;
			emit_modified();
		}

		float
		get_axis_line_width() const
		{
			return d_axis_line_width;
		}

		void
		set_axis_line_width(float v)
		{
			d_axis_line_width = v;
			emit_modified();
		}


		/**
		 * Cache of the most-recent computed result. The renderer writes this so
		 * the options widget can display |omega|, axis lat/lon and the spin /
		 * COM / perp scalar decomposition values as a HUD.
		 */
		const boost::optional<GPlatesAppLogic::TpwResult> &
		get_last_result() const
		{
			return d_last_result;
		}

		void
		set_last_result(
				const boost::optional<GPlatesAppLogic::TpwResult> &result)
		{
			d_last_result = result;
			// HUD is rebuilt by polling get_last_result(); no need to emit
			// modified() (that would re-trigger rendering and loop).
		}


		virtual
		void
		accept_visitor(
				ConstVisualLayerParamsVisitor &visitor) const
		{
			visitor.visit_tpw_visual_layer_params(*this);
		}

		virtual
		void
		accept_visitor(
				VisualLayerParamsVisitor &visitor)
		{
			visitor.visit_tpw_visual_layer_params(*this);
		}

	protected:

		explicit
		TpwVisualLayerParams(
				GPlatesAppLogic::LayerParams::non_null_ptr_type layer_params) :
			VisualLayerParams(layer_params),
			d_pole_point_size(8.0f),
			d_axis_line_width(2.0f)
		{  }

	private:

		float d_pole_point_size;
		float d_axis_line_width;
		boost::optional<GPlatesAppLogic::TpwResult> d_last_result;
	};
}

#endif // GPLATES_PRESENTATION_TPWVISUALLAYERPARAMS_H
