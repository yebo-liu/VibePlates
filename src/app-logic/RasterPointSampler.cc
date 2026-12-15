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

#include "RasterPointSampler.h"

#include "GeometryUtils.h"
#include "ReconstructLayerProxy.h"
#include "ResolvedRaster.h"

#include "maths/FiniteRotation.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/PolygonOnSphere.h"
#include "maths/SmallCircleBounds.h"

#include "property-values/RawRasterUtils.h"
#include "property-values/SpatialReferenceSystem.h"


namespace
{
	/**
	 * Copies the pixels of @a raster into @a values (NaN for no-data) if it is a @a RasterType.
	 */
	template <class RasterType>
	bool
	copy_pixel_values(
			GPlatesPropertyValues::RawRaster &raster,
			std::vector<double> &values)
	{
		const boost::optional<typename RasterType::non_null_ptr_type> typed_raster =
				GPlatesPropertyValues::RawRasterUtils::try_raster_cast<RasterType>(raster);
		if (!typed_raster)
		{
			return false;
		}

		const RasterType &typed = *typed_raster.get();
		const unsigned int num_pixels = typed.width() * typed.height();
		const typename RasterType::element_type *data = typed.data();
		if (!data)
		{
			return false;
		}

		values.resize(num_pixels);
		for (unsigned int n = 0; n < num_pixels; ++n)
		{
			values[n] = typed.is_no_data_value(data[n])
					? GPlatesMaths::quiet_nan<double>()
					: static_cast<double>(data[n]);
		}

		return true;
	}


	bool
	copy_numerical_pixel_values(
			GPlatesPropertyValues::RawRaster &raster,
			std::vector<double> &values)
	{
		using namespace GPlatesPropertyValues;

		return copy_pixel_values<FloatRawRaster>(raster, values) ||
				copy_pixel_values<DoubleRawRaster>(raster, values) ||
				copy_pixel_values<Int16RawRaster>(raster, values) ||
				copy_pixel_values<UInt16RawRaster>(raster, values) ||
				copy_pixel_values<Int32RawRaster>(raster, values) ||
				copy_pixel_values<UInt32RawRaster>(raster, values) ||
				copy_pixel_values<Int8RawRaster>(raster, values) ||
				copy_pixel_values<UInt8RawRaster>(raster, values);
	}
}


boost::optional<GPlatesAppLogic::RasterPointSampler>
GPlatesAppLogic::RasterPointSampler::create(
		const RasterLayerProxy::non_null_ptr_type &raster_layer_proxy,
		const double &reconstruction_time)
{
	const GPlatesPropertyValues::TextContent band_name = raster_layer_proxy->get_raster_band_name();
	if (!raster_layer_proxy->does_raster_band_contain_numerical_data(band_name))
	{
		return boost::none;
	}

	const boost::optional<GPlatesPropertyValues::Georeferencing::non_null_ptr_to_const_type> &georeferencing =
			raster_layer_proxy->get_georeferencing();
	if (!georeferencing)
	{
		return boost::none;
	}

	const boost::optional<GPlatesPropertyValues::RawRaster::non_null_ptr_type> &raster =
			raster_layer_proxy->get_proxied_raster(reconstruction_time, band_name);
	if (!raster)
	{
		return boost::none;
	}

	const boost::optional<std::pair<unsigned int, unsigned int>> raster_size =
			GPlatesPropertyValues::RawRasterUtils::get_raster_size(*raster.get());
	if (!raster_size ||
		raster_size->first == 0 ||
		raster_size->second == 0)
	{
		return boost::none;
	}

	const boost::optional<GPlatesPropertyValues::ProxiedRasterResolver::non_null_ptr_type> raster_resolver =
			GPlatesPropertyValues::ProxiedRasterResolver::create(raster.get());
	if (!raster_resolver)
	{
		return boost::none;
	}

	// The layer's transformation goes from the raster's coordinates to WGS84; we need the reverse.
	boost::optional<GPlatesPropertyValues::CoordinateTransformation::non_null_ptr_type> wgs84_to_raster;
	if (!raster_layer_proxy->get_coordinate_transformation()->is_identity_transform())
	{
		const boost::optional<GPlatesPropertyValues::SpatialReferenceSystem::non_null_ptr_to_const_type> raster_srs =
				raster_layer_proxy->get_spatial_reference_system();
		if (!raster_srs)
		{
			return boost::none;
		}

		wgs84_to_raster = GPlatesPropertyValues::CoordinateTransformation::create(
				GPlatesPropertyValues::SpatialReferenceSystem::get_WGS84(),
				raster_srs.get());
		if (!wgs84_to_raster)
		{
			return boost::none;
		}
	}

	// A raster reconstructed with polygons is drawn only inside the reconstructed polygons.
	std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> reconstructed_polygons;
	bool is_reconstructed = false;
	if (const boost::optional<ResolvedRaster::non_null_ptr_type> resolved_raster =
		raster_layer_proxy->get_resolved_raster(reconstruction_time))
	{
		for (const auto &polygons_layer_proxy : resolved_raster.get()->get_reconstructed_polygons_layer_proxies())
		{
			is_reconstructed = true;

			std::vector<ReconstructedFeatureGeometry::non_null_ptr_type> rfgs;
			polygons_layer_proxy->get_reconstructed_feature_geometries(rfgs, reconstruction_time);
			for (const auto &rfg : rfgs)
			{
				if (rfg->finite_rotation_reconstruction() &&
					GeometryUtils::get_polygon_on_sphere(*rfg->reconstructed_geometry()))
				{
					reconstructed_polygons.push_back(rfg);
				}
			}
		}
	}

	return RasterPointSampler(
			raster_resolver.get(),
			raster_size->first,
			raster_size->second,
			georeferencing.get()->get_parameters(),
			wgs84_to_raster,
			reconstructed_polygons,
			is_reconstructed,
			band_name.get().qstring());
}


GPlatesAppLogic::RasterPointSampler::RasterPointSampler(
		const GPlatesPropertyValues::ProxiedRasterResolver::non_null_ptr_type &raster_resolver,
		unsigned int raster_width,
		unsigned int raster_height,
		const GPlatesPropertyValues::Georeferencing::parameters_type &georeferencing,
		const boost::optional<GPlatesPropertyValues::CoordinateTransformation::non_null_ptr_type> &wgs84_to_raster,
		const std::vector<ReconstructedFeatureGeometry::non_null_ptr_to_const_type> &reconstructed_polygons,
		bool is_reconstructed,
		const QString &band_name) :
	d_raster_resolver(raster_resolver),
	d_raster_width(raster_width),
	d_raster_height(raster_height),
	d_georeferencing(georeferencing),
	d_wgs84_to_raster(wgs84_to_raster),
	d_reconstructed_polygons(reconstructed_polygons),
	d_is_reconstructed(is_reconstructed),
	d_band_name(band_name),
	d_read_failed(false)
{  }


boost::optional<double>
GPlatesAppLogic::RasterPointSampler::sample(
		const GPlatesMaths::PointOnSphere &point)
{
	if (d_read_failed)
	{
		return boost::none;
	}

	if (!d_is_reconstructed)
	{
		return sample_present_day(point);
	}

	// Rotate the point back to where the raster was, using the reconstructed polygon containing it.
	for (const auto &rfg : d_reconstructed_polygons)
	{
		const boost::optional<GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type> polygon =
				GeometryUtils::get_polygon_on_sphere(*rfg->reconstructed_geometry());
		if (!polygon ||
			polygon.get()->get_bounding_small_circle().test(point.position_vector()) ==
				GPlatesMaths::BoundingSmallCircle::OUTSIDE_BOUNDS ||
			!polygon.get()->is_point_in_polygon(point, GPlatesMaths::PolygonOnSphere::ADAPTIVE))
		{
			continue;
		}

		const GPlatesMaths::FiniteRotation &rotation =
				rfg->finite_rotation_reconstruction()->get_reconstruct_method_finite_rotation()->get_finite_rotation();

		return sample_present_day(GPlatesMaths::get_reverse(rotation) * point);
	}

	return boost::none;
}


boost::optional<double>
GPlatesAppLogic::RasterPointSampler::sample_present_day(
		const GPlatesMaths::PointOnSphere &point)
{
	const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point);

	double x = lat_lon.longitude();
	double y = lat_lon.latitude();
	if (d_wgs84_to_raster)
	{
		const boost::optional<GPlatesPropertyValues::CoordinateTransformation::Coord> raster_coord =
				d_wgs84_to_raster.get()->transform(GPlatesPropertyValues::CoordinateTransformation::Coord(x, y));
		if (!raster_coord)
		{
			return boost::none;
		}
		x = raster_coord->x;
		y = raster_coord->y;
	}

	// Invert the affine georeferencing:
	//   x = px * A + py * B + C
	//   y = px * D + py * E + F
	const double A = d_georeferencing.x_component_of_pixel_width;
	const double B = d_georeferencing.x_component_of_pixel_height;
	const double C = d_georeferencing.top_left_x_coordinate;
	const double D = d_georeferencing.y_component_of_pixel_width;
	const double E = d_georeferencing.y_component_of_pixel_height;
	const double F = d_georeferencing.top_left_y_coordinate;
	const double determinant = A * E - B * D;
	if (determinant == 0)
	{
		return boost::none;
	}

	// A global lat/lon raster may span longitudes [0, 360] or [-180, 180] - try the equivalent
	// longitudes until one lands on the raster.
	const double longitude_offsets[] = { 0.0, 360.0, -360.0 };
	const unsigned int num_longitude_offsets = d_wgs84_to_raster ? 1 : 3;
	for (unsigned int n = 0; n < num_longitude_offsets; ++n)
	{
		const double dx = x + longitude_offsets[n] - C;
		const double dy = y - F;
		const double pixel_x = (E * dx - B * dy) / determinant;
		const double pixel_y = (A * dy - D * dx) / determinant;

		if (pixel_x >= 0 && pixel_x < d_raster_width &&
			pixel_y >= 0 && pixel_y < d_raster_height)
		{
			return read_pixel(
					(std::min)(static_cast<unsigned int>(pixel_x), d_raster_width - 1),
					(std::min)(static_cast<unsigned int>(pixel_y), d_raster_height - 1));
		}
	}

	return boost::none;
}


boost::optional<double>
GPlatesAppLogic::RasterPointSampler::read_pixel(
		unsigned int x,
		unsigned int y)
{
	const Tile *tile = get_tile(x / TILE_SIZE, y / TILE_SIZE);
	if (!tile)
	{
		return boost::none;
	}

	const unsigned int x_in_tile = x % TILE_SIZE;
	const unsigned int y_in_tile = y % TILE_SIZE;
	if (x_in_tile >= tile->width ||
		y_in_tile >= tile->height)
	{
		return boost::none;
	}

	const double value = tile->values[y_in_tile * tile->width + x_in_tile];
	if (GPlatesMaths::is_nan(value))
	{
		return boost::none;
	}

	return value;
}


const GPlatesAppLogic::RasterPointSampler::Tile *
GPlatesAppLogic::RasterPointSampler::get_tile(
		unsigned int tile_x,
		unsigned int tile_y)
{
	const tile_key_type key(tile_x, tile_y);

	auto tile_iter = d_tiles.find(key);
	if (tile_iter != d_tiles.end())
	{
		// Mark as most recently used.
		auto usage_iter = std::find(d_tile_usage.begin(), d_tile_usage.end(), key);
		if (usage_iter != d_tile_usage.begin())
		{
			d_tile_usage.splice(d_tile_usage.begin(), d_tile_usage, usage_iter);
		}
		return &tile_iter->second;
	}

	const unsigned int x_offset = tile_x * TILE_SIZE;
	const unsigned int y_offset = tile_y * TILE_SIZE;
	Tile tile;
	tile.width = (std::min)(static_cast<unsigned int>(TILE_SIZE), d_raster_width - x_offset);
	tile.height = (std::min)(static_cast<unsigned int>(TILE_SIZE), d_raster_height - y_offset);

	const boost::optional<GPlatesPropertyValues::RawRaster::non_null_ptr_type> region =
			d_raster_resolver->get_region_from_source(x_offset, y_offset, tile.width, tile.height);
	if (!region ||
		!copy_numerical_pixel_values(*region.get(), tile.values) ||
		tile.values.size() != tile.width * tile.height)
	{
		// Don't keep trying a file that cannot be read.
		d_read_failed = true;
		return NULL;
	}

	if (d_tiles.size() >= MAX_CACHED_TILES)
	{
		d_tiles.erase(d_tile_usage.back());
		d_tile_usage.pop_back();
	}

	d_tile_usage.push_front(key);
	return &d_tiles.insert(std::make_pair(key, tile)).first->second;
}
