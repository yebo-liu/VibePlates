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

#ifndef GPLATES_APP_LOGIC_RASTERPOINTSAMPLER_H
#define GPLATES_APP_LOGIC_RASTERPOINTSAMPLER_H

#include <list>
#include <map>
#include <utility>
#include <vector>
#include <boost/optional.hpp>
#include <QString>

#include "RasterLayerProxy.h"
#include "ReconstructedFeatureGeometry.h"

#include "maths/PointOnSphere.h"

#include "property-values/CoordinateTransformation.h"
#include "property-values/Georeferencing.h"
#include "property-values/ProxiedRasterResolver.h"
#include "property-values/RawRaster.h"


namespace GPlatesAppLogic
{
	/**
	 * Reads the value of a raster layer's numerical raster at a point on the globe, as it is
	 * displayed at one reconstruction time (create one per reconstruction).
	 *
	 * Reads the source raster file (not the mipmaps), in small tiles that are kept for later
	 * points - so moving the mouse over the same area reads the file once.
	 *
	 * A raster reconstructed with polygons is sampled where it came from: the point is rotated
	 * back by the reconstructed polygon containing it (and there is no value outside the polygons).
	 */
	class RasterPointSampler
	{
	public:

		/**
		 * Returns none if the layer has no numerical raster (eg, a colour image) or no georeferencing.
		 */
		static
		boost::optional<RasterPointSampler>
		create(
				const RasterLayerProxy::non_null_ptr_type &raster_layer_proxy,
				const double &reconstruction_time);

		/**
		 * The raster value at @a point, or none if the point is outside the raster or the pixel
		 * has no data.
		 */
		boost::optional<double>
		sample(
				const GPlatesMaths::PointOnSphere &point);

		//! Name of the raster band being sampled.
		const QString &
		get_band_name() const
		{
			return d_band_name;
		}

	private:

		static const unsigned int TILE_SIZE = 64;
		static const unsigned int MAX_CACHED_TILES = 64;

		//! Pixel values of one tile (NaN where there is no data).
		struct Tile
		{
			unsigned int width;
			unsigned int height;
			std::vector<double> values;
		};

		typedef std::pair<unsigned int, unsigned int> tile_key_type;

		RasterPointSampler(
				const GPlatesPropertyValues::ProxiedRasterResolver::non_null_ptr_type &raster_resolver,
				unsigned int raster_width,
				unsigned int raster_height,
				const GPlatesPropertyValues::Georeferencing::parameters_type &georeferencing,
				const boost::optional<GPlatesPropertyValues::CoordinateTransformation::non_null_ptr_type> &wgs84_to_raster,
				const std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> &reconstructed_polygons,
				bool is_reconstructed,
				const QString &band_name);

		boost::optional<double>
		sample_present_day(
				const GPlatesMaths::PointOnSphere &point);

		boost::optional<double>
		read_pixel(
				unsigned int x,
				unsigned int y);

		const Tile *
		get_tile(
				unsigned int tile_x,
				unsigned int tile_y);

		GPlatesPropertyValues::ProxiedRasterResolver::non_null_ptr_type d_raster_resolver;
		unsigned int d_raster_width;
		unsigned int d_raster_height;
		GPlatesPropertyValues::Georeferencing::parameters_type d_georeferencing;

		//! None if the raster is in WGS84 lat/lon (no transformation needed).
		boost::optional<GPlatesPropertyValues::CoordinateTransformation::non_null_ptr_type> d_wgs84_to_raster;

		//! The polygons reconstructing the raster (if it is reconstructed).
		std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> d_reconstructed_polygons;
		bool d_is_reconstructed;

		QString d_band_name;

		std::map<tile_key_type, Tile> d_tiles;
		std::list<tile_key_type> d_tile_usage;  //!< Most recently used first.
		bool d_read_failed;
	};
}

#endif // GPLATES_APP_LOGIC_RASTERPOINTSAMPLER_H
