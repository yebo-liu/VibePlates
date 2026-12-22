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
#include <deque>
#include <map>
#include <set>
#include <utility>
#include <QChar>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QStringList>

#include "TopologyHealth.h"

#include "ApplicationState.h"
#include "Reconstruction.h"
#include "ReconstructionFeatureProperties.h"
#include "ReconstructionGeometryUtils.h"
#include "ResolvedSubSegmentRangeInSection.h"
#include "ReconstructedFeatureGeometry.h"
#include "ResolvedTopologicalGeometrySubSegment.h"
#include "ResolvedTopologicalBoundary.h"
#include "ResolvedTopologicalLine.h"
#include "ResolvedTopologicalNetwork.h"
#include "TopologyGeometryResolverLayerProxy.h"
#include "TopologyNetworkResolverLayerProxy.h"
#include "TopologyResolveDiagnostics.h"

#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/GeometryDistance.h"
#include "maths/MultiPointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/PolylineOnSphere.h"
#include "maths/SmallCircleBounds.h"

#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/FeatureHandleWeakRefBackInserter.h"
#include "model/FeatureVisitor.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlConstantValue.h"
#include "property-values/GpmlPiecewiseAggregation.h"
#include "property-values/GpmlPropertyDelegate.h"
#include "property-values/GpmlTimeWindow.h"
#include "property-values/GpmlTopologicalLine.h"
#include "property-values/GpmlTopologicalLineSection.h"
#include "property-values/GpmlTopologicalNetwork.h"
#include "property-values/GpmlTopologicalPoint.h"
#include "property-values/GpmlTopologicalPolygon.h"
#include "property-values/XsString.h"

#include "utils/SubjectObserverToken.h"


namespace
{
	const double EARTH_RADIUS_KM = 6371.0;

	const double DEFAULT_GRID_SPACING_DEGREES = 1.0;

	//! Analyses kept per model state (a 0-540 Ma scan at 2 Myr fits).
	const std::size_t MAX_CACHED_TIMES = 300;

	//! At most this many cell centres go into an issue's highlight geometry.
	const std::size_t MAX_REGION_GEOMETRY_POINTS = 2000;

	//! Sections listed in a failed topology's detail text.
	const std::size_t MAX_LISTED_SECTIONS = 8;

	//! Plates named in a region's title.
	const std::size_t MAX_TITLE_PLATES = 4;

	//! Rubber-band joins shorter than this are not mentioned.
	const double MIN_RUBBER_BAND_KM = 1.0;

	//! Straight jumps (rubber-band joins) at least this long are problems of their own. Shorter ones
	//! are common and harmless where two lines nearly touch; they are only counted.
	const double MIN_JUMP_ISSUE_KM = 50.0;

	//! Rubber-band joins this many cells (or fewer) from a region are mentioned in its detail.
	const int RUBBER_BAND_SEARCH_CELLS = 2;

	//! At most this many rubber-band joins are listed per region.
	const std::size_t MAX_LISTED_RUBBER_BANDS = 4;

	const QString TOPOLOGY_CATEGORY = "Topology";
	const QString NETWORKS_CATEGORY = "Networks";
	const QString JUMPS_CATEGORY = "Jumps";


	QString
	km2_unit()
	{
		return QString("km") + QChar(0x00B2);
	}


	QString
	degree_sign()
	{
		return QString(QChar(0x00B0));
	}


	//! "12,400 km²" (3 significant figures) or "2.35 million km²".
	QString
	format_area(
			double area_km2)
	{
		if (area_km2 >= 1.0e6)
		{
			return QString("%1 million %2").arg(area_km2 / 1.0e6, 0, 'f', 2).arg(km2_unit());
		}

		qlonglong rounded = qRound64(area_km2);
		if (rounded >= 1000)
		{
			qlonglong scale = 1;
			while (rounded / scale >= 1000)
			{
				scale *= 10;
			}
			rounded = ((rounded + scale / 2) / scale) * scale;
		}

		QString digits = QString::number(rounded);
		for (int pos = digits.size() - 3; pos > 0; pos -= 3)
		{
			digits.insert(pos, ',');
		}

		return digits + " " + km2_unit();
	}


	//! "12.5°S, 34.5°E".
	QString
	format_lat_lon(
			double lat,
			double lon)
	{
		return QString("%1%2%3, %4%5%6")
				.arg(std::fabs(lat), 0, 'f', 1).arg(degree_sign()).arg(lat < 0 ? "S" : "N")
				.arg(std::fabs(lon), 0, 'f', 1).arg(degree_sign()).arg(lon < 0 ? "W" : "E");
	}


	QString
	format_time(
			double time)
	{
		return QString::number(time, 'g', 6) + " Ma";
	}


	QString
	format_valid_time(
			const GPlatesAppLogic::ReconstructionFeatureProperties &properties)
	{
		const boost::optional<GPlatesPropertyValues::GeoTimeInstant> &begin = properties.get_time_of_appearance();
		const boost::optional<GPlatesPropertyValues::GeoTimeInstant> &end = properties.get_time_of_disappearance();
		if (!begin && !end)
		{
			return "all time";
		}
		const QString begin_text = begin && begin->is_real()
				? QString::number(begin->value(), 'g', 6)
				: QString("distant past");
		if (!end || !end->is_real() || end->value() <= 0)
		{
			return QString("from %1%2 to the present").arg(begin_text, begin && begin->is_real() ? " Ma" : "");
		}
		return QString("%1-%2 Ma").arg(begin_text, QString::number(end->value(), 'g', 6));
	}


	QString
	get_feature_name(
			const GPlatesModel::FeatureHandle::weak_ref &feature_ref)
	{
		if (!feature_ref.is_valid())
		{
			return QString();
		}

		static const GPlatesModel::PropertyName NAME_PROPERTY = GPlatesModel::PropertyName::create_gml("name");
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(feature_ref, NAME_PROPERTY);
		if (!name)
		{
			return QString();
		}

		return name.get()->get_value().get().qstring().trimmed();
	}


	//! gpml:TopologicalSlabBoundary - flat slabs, which lie over the plates by design.
	bool
	is_slab_boundary(
			const GPlatesModel::FeatureHandle::weak_ref &feature_ref)
	{
		static const GPlatesModel::FeatureType SLAB_BOUNDARY =
				GPlatesModel::FeatureType::create_gpml("TopologicalSlabBoundary");
		return feature_ref.is_valid() && feature_ref->feature_type() == SLAB_BOUNDARY;
	}


	QString
	get_feature_id_string(
			const GPlatesModel::FeatureId &feature_id)
	{
		return feature_id.get().qstring();
	}


	//
	// The grid.
	//

	//! Cell centres and areas of a regular lat/lon grid (as vibeplate's mece Grid).
	struct Grid
	{
		explicit
		Grid(
				double spacing_degrees) :
			spacing(spacing_degrees),
			spacing_radians(GPlatesMaths::convert_deg_to_rad(spacing_degrees)),
			num_rows(static_cast<unsigned int>(std::lround(180.0 / spacing_degrees))),
			num_columns(2 * num_rows)
		{
			centres.reserve(num_rows * num_columns);
			for (unsigned int row = 0; row < num_rows; ++row)
			{
				const double lat = -90.0 + (row + 0.5) * spacing;
				const double south = GPlatesMaths::convert_deg_to_rad(-90.0 + row * spacing);
				const double north = GPlatesMaths::convert_deg_to_rad(-90.0 + (row + 1) * spacing);

				row_lat_radians.push_back(GPlatesMaths::convert_deg_to_rad(lat));
				row_cell_area_km2.push_back(
						EARTH_RADIUS_KM * EARTH_RADIUS_KM * spacing_radians * (std::sin(north) - std::sin(south)));

				for (unsigned int column = 0; column < num_columns; ++column)
				{
					const double lon = -180.0 + (column + 0.5) * spacing;
					centres.push_back(GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(lat, lon)));
				}
			}
		}

		unsigned int
		num_cells() const
		{
			return num_rows * num_columns;
		}

		double
		cell_area_km2(
				unsigned int cell) const
		{
			return row_cell_area_km2[cell / num_columns];
		}

		double spacing;
		double spacing_radians;
		unsigned int num_rows;
		unsigned int num_columns;
		std::vector<GPlatesMaths::PointOnSphere> centres;
		std::vector<double> row_lat_radians;
		std::vector<double> row_cell_area_km2;
	};


	std::shared_ptr<const Grid>
	get_grid(
			double spacing_degrees)
	{
		static std::map<double, std::shared_ptr<const Grid> > grids;

		std::shared_ptr<const Grid> &grid = grids[spacing_degrees];
		if (!grid)
		{
			grid = std::make_shared<const Grid>(spacing_degrees);
		}
		return grid;
	}


	//! How many polygons contain each cell centre, and which.
	struct Coverage
	{
		explicit
		Coverage(
				unsigned int num_cells) :
			count(num_cells, 0),
			first_owner(num_cells, -1)
		{  }

		void
		add(
				unsigned int cell,
				unsigned int polygon_index)
		{
			if (count[cell] < 255)
			{
				++count[cell];
			}
			if (first_owner[cell] < 0)
			{
				first_owner[cell] = static_cast<int>(polygon_index);
			}
			else
			{
				extra_owners.push_back(std::make_pair(cell, polygon_index));
			}
		}

		//! Call once all polygons are added (sorts @a extra_owners by cell).
		void
		finish()
		{
			std::sort(extra_owners.begin(), extra_owners.end());
		}

		void
		get_owners(
				unsigned int cell,
				std::set<unsigned int> &owners) const
		{
			if (first_owner[cell] < 0)
			{
				return;
			}
			owners.insert(static_cast<unsigned int>(first_owner[cell]));

			std::vector<std::pair<unsigned int, unsigned int> >::const_iterator iter = std::lower_bound(
					extra_owners.begin(), extra_owners.end(), std::make_pair(cell, 0u));
			for ( ; iter != extra_owners.end() && iter->first == cell; ++iter)
			{
				owners.insert(iter->second);
			}
		}

		std::vector<unsigned char> count;
		std::vector<int> first_owner;
		std::vector<std::pair<unsigned int, unsigned int> > extra_owners;
	};


	/**
	 * Adds the cells whose centres are inside @a polygon. Only cells inside the polygon's bounding
	 * small circle are tested (row by row, the longitude range inside the circle).
	 */
	void
	add_polygon_to_coverage(
			const Grid &grid,
			const GPlatesMaths::PolygonOnSphere &polygon,
			unsigned int polygon_index,
			Coverage &coverage)
	{
		const GPlatesMaths::BoundingSmallCircle &bounds = polygon.get_bounding_small_circle();

		const double cos_extent = (std::max)(-1.0, (std::min)(1.0, bounds.get_angular_extent().get_cosine().dval()));
		// A tiny margin for rounding (the bounds are already slightly expanded).
		const double extent = std::acos(cos_extent) + 1.0e-6;

		// If the region outside the circle is inside the polygon (a polygon wrapping round the
		// globe) or the circle covers nearly everything, just test every cell.
		if (extent >= GPlatesMaths::PI - 1.0e-3 ||
			!polygon.is_outside_bounding_small_circle_outside_polygon(bounds))
		{
			for (unsigned int cell = 0; cell < grid.num_cells(); ++cell)
			{
				if (polygon.is_point_in_polygon(grid.centres[cell]))
				{
					coverage.add(cell, polygon_index);
				}
			}
			return;
		}

		const GPlatesMaths::InnerOuterBoundingSmallCircle &inner_outer_bounds =
				polygon.get_inner_outer_bounding_small_circle();
		boost::optional<bool> inner_circle_inside;

		const GPlatesMaths::UnitVector3D &centre = bounds.get_centre();
		const double centre_lat = std::asin((std::max)(-1.0, (std::min)(1.0, centre.z().dval())));
		const double centre_lon = std::atan2(centre.y().dval(), centre.x().dval());
		const double sin_centre_lat = std::sin(centre_lat);
		const double cos_centre_lat = std::cos(centre_lat);
		const double cos_radius = std::cos(extent);
		const int num_columns = static_cast<int>(grid.num_columns);

		for (unsigned int row = 0; row < grid.num_rows; ++row)
		{
			const double lat = grid.row_lat_radians[row];
			if (lat < centre_lat - extent || lat > centre_lat + extent)
			{
				continue;
			}

			// A cell centre at (lat, lon) is inside the circle if
			//   sin(lat) sin(lat_c) + cos(lat) cos(lat_c) cos(lon - lon_c) >= cos(radius).
			const double a = std::sin(lat) * sin_centre_lat;
			const double b = std::cos(lat) * cos_centre_lat;

			int column_begin = 0;
			int column_end = num_columns - 1;  // inclusive
			if (b > 1.0e-12)
			{
				const double x = (cos_radius - a) / b;
				if (x > 1.0)
				{
					continue;
				}
				if (x > -1.0)
				{
					const double half_width = std::acos(x);
					column_begin = static_cast<int>(std::ceil(
							(centre_lon - half_width + GPlatesMaths::PI) / grid.spacing_radians - 0.5));
					column_end = static_cast<int>(std::floor(
							(centre_lon + half_width + GPlatesMaths::PI) / grid.spacing_radians - 0.5));
					if (column_end - column_begin + 1 >= num_columns)
					{
						column_begin = 0;
						column_end = num_columns - 1;
					}
				}
			}
			else if (a < cos_radius)
			{
				continue;
			}

			const unsigned int row_offset = row * grid.num_columns;
			for (int column = column_begin; column <= column_end; ++column)
			{
				const unsigned int wrapped_column =
						static_cast<unsigned int>(((column % num_columns) + num_columns) % num_columns);
				const unsigned int cell = row_offset + wrapped_column;

				// No edge comes inside the inner circle, so all its cells are inside, or all outside.
				if (inner_outer_bounds.test(grid.centres[cell]) ==
					GPlatesMaths::InnerOuterBoundingSmallCircle::INSIDE_INNER_BOUNDS)
				{
					if (!inner_circle_inside)
					{
						inner_circle_inside = polygon.is_point_in_polygon(grid.centres[cell]);
					}
					if (inner_circle_inside.get())
					{
						coverage.add(cell, polygon_index);
					}
					continue;
				}

				if (polygon.is_point_in_polygon(grid.centres[cell]))
				{
					coverage.add(cell, polygon_index);
				}
			}
		}
	}


	/**
	 * Groups the cells for which @a is_bad is true into 8-connected regions (longitude wraps).
	 */
	template <typename IsBad>
	void
	find_regions(
			const Grid &grid,
			IsBad is_bad,
			std::vector<std::vector<unsigned int> > &regions)
	{
		std::vector<char> visited(grid.num_cells(), 0);
		std::vector<unsigned int> stack;

		for (unsigned int seed = 0; seed < grid.num_cells(); ++seed)
		{
			if (visited[seed] || !is_bad(seed))
			{
				continue;
			}

			regions.push_back(std::vector<unsigned int>());
			std::vector<unsigned int> &region = regions.back();

			visited[seed] = 1;
			stack.push_back(seed);
			while (!stack.empty())
			{
				const unsigned int cell = stack.back();
				stack.pop_back();
				region.push_back(cell);

				const int row = static_cast<int>(cell / grid.num_columns);
				const int column = static_cast<int>(cell % grid.num_columns);
				for (int d_row = -1; d_row <= 1; ++d_row)
				{
					const int neighbour_row = row + d_row;
					if (neighbour_row < 0 || neighbour_row >= static_cast<int>(grid.num_rows))
					{
						continue;
					}
					for (int d_column = -1; d_column <= 1; ++d_column)
					{
						const int num_columns = static_cast<int>(grid.num_columns);
						const unsigned int neighbour =
								neighbour_row * grid.num_columns +
								static_cast<unsigned int>((column + d_column + num_columns) % num_columns);
						if (!visited[neighbour] && is_bad(neighbour))
						{
							visited[neighbour] = 1;
							stack.push_back(neighbour);
						}
					}
				}
			}

			std::sort(region.begin(), region.end());
		}
	}


	//! The 8 neighbours of a cell (longitude wraps; none beyond the poles).
	void
	get_neighbour_cells(
			const Grid &grid,
			unsigned int cell,
			std::vector<unsigned int> &neighbours)
	{
		neighbours.clear();
		const int row = static_cast<int>(cell / grid.num_columns);
		const int column = static_cast<int>(cell % grid.num_columns);
		const int num_columns = static_cast<int>(grid.num_columns);
		for (int d_row = -1; d_row <= 1; ++d_row)
		{
			const int neighbour_row = row + d_row;
			if (neighbour_row < 0 || neighbour_row >= static_cast<int>(grid.num_rows))
			{
				continue;
			}
			for (int d_column = -1; d_column <= 1; ++d_column)
			{
				if (d_row == 0 && d_column == 0)
				{
					continue;
				}
				neighbours.push_back(
						neighbour_row * grid.num_columns +
						static_cast<unsigned int>((column + d_column + num_columns) % num_columns));
			}
		}
	}


	//! A plate polygon (or network boundary) that was sampled on the grid.
	struct SampledPolygon
	{
		explicit
		SampledPolygon(
				const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type &polygon_) :
			polygon(polygon_)
		{  }

		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
		boost::optional<GPlatesModel::integer_plate_id_type> plate_id;
		QString name;
		QString feature_id;

		//! "701 'Africa'", "701", "'Andes'" or "unnamed".
		QString
		label() const
		{
			if (plate_id)
			{
				return name.isEmpty()
						? QString::number(plate_id.get())
						: QString("%1 '%2'").arg(plate_id.get()).arg(name);
			}
			return name.isEmpty() ? QString("unnamed") : QString("'%1'").arg(name);
		}

		//! "701", or the name if there is no plate ID.
		QString
		short_label() const
		{
			if (plate_id)
			{
				return QString::number(plate_id.get());
			}
			return name.isEmpty() ? QString("unnamed") : QString("'%1'").arg(name);
		}
	};


	/**
	 * The plate ID at a cell: the lowest where several polygons cover it (so that it does not depend
	 * on the order of the polygons), NO_PLATE where none does or it has no plate ID.
	 */
	long long
	get_cell_plate(
			const Coverage &coverage,
			const std::vector<SampledPolygon> &polygons,
			unsigned int cell)
	{
		if (coverage.count[cell] == 0)
		{
			return GPlatesAppLogic::TopologyHealthProvider::Analysis::NO_PLATE;
		}
		long long lowest = GPlatesAppLogic::TopologyHealthProvider::Analysis::NO_PLATE;
		const auto add = [&](unsigned int index)
		{
			if (polygons[index].plate_id &&
				(lowest < 0 || static_cast<long long>(polygons[index].plate_id.get()) < lowest))
			{
				lowest = polygons[index].plate_id.get();
			}
		};
		if (coverage.count[cell] == 1)
		{
			add(coverage.first_owner[cell]);
			return lowest;
		}
		std::set<unsigned int> owners;
		coverage.get_owners(cell, owners);
		for (unsigned int index : owners)
		{
			add(index);
		}
		return lowest;
	}


	/**
	 * Where a plate polygon's sections do not meet: the resolver joins them with a straight
	 * "rubber band" instead, which is the usual cause of gaps and overlaps.
	 */
	struct RubberBandJoin
	{
		RubberBandJoin(
				const GPlatesAppLogic::ResolvedSubSegmentRangeInSection::RubberBand &rubber_band_,
				double length_km_,
				unsigned int polygon_index_,
				const QString &section_a_,
				const QString &section_b_) :
			rubber_band(rubber_band_),
			position(rubber_band_.position),
			length_km(length_km_),
			polygon_index(polygon_index_),
			section_a(section_a_),
			section_b(section_b_)
		{  }

		//! From the end of section A ("current") to the end of section B ("adjacent").
		GPlatesAppLogic::ResolvedSubSegmentRangeInSection::RubberBand rubber_band;
		GPlatesMaths::PointOnSphere position;
		double length_km;
		unsigned int polygon_index;
		QString section_a;
		QString section_b;
	};


	QString
	get_section_label(
			const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &section)
	{
		boost::optional<GPlatesModel::FeatureHandle::weak_ref> feature =
				GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(section);
		if (!feature || !feature->is_valid())
		{
			return "?";
		}
		const QString name = get_feature_name(feature.get());
		return name.isEmpty()
				? get_feature_id_string(feature.get()->feature_id())
				: QString("'%1'").arg(name);
	}


	//! Adds the rubber-band joins (longer than @a MIN_RUBBER_BAND_KM) of a plate polygon or network.
	void
	collect_rubber_band_joins(
			const GPlatesAppLogic::sub_segment_seq_type &sub_segments,
			unsigned int polygon_index,
			std::vector<RubberBandJoin> &joins)
	{
		const std::size_t first_join = joins.size();

		for (const GPlatesAppLogic::ResolvedTopologicalGeometrySubSegment::non_null_ptr_type &sub_segment : sub_segments)
		{
			const GPlatesAppLogic::ResolvedSubSegmentRangeInSection &range = sub_segment->get_sub_segment();
			for (int end = 0; end < 2; ++end)
			{
				const boost::optional<GPlatesAppLogic::ResolvedSubSegmentRangeInSection::RubberBand> &rubber_band =
						end ? range.get_end_rubber_band() : range.get_start_rubber_band();
				if (!rubber_band)
				{
					continue;
				}

				const double cos_angle = (std::max)(-1.0, (std::min)(1.0, GPlatesMaths::dot(
						rubber_band->current_section_position.position_vector(),
						rubber_band->adjacent_section_position.position_vector()).dval()));
				const double length_km = std::acos(cos_angle) * EARTH_RADIUS_KM;
				if (length_km < MIN_RUBBER_BAND_KM)
				{
					continue;
				}

				// Each join is seen from the sections on both sides of it.
				bool seen = false;
				for (std::size_t n = first_join; n < joins.size(); ++n)
				{
					if (GPlatesMaths::dot(joins[n].position.position_vector(), rubber_band->position.position_vector()).dval() >
						1.0 - 1.0e-12)
					{
						seen = true;
						break;
					}
				}
				if (seen)
				{
					continue;
				}

				joins.push_back(RubberBandJoin(
						rubber_band.get(),
						length_km,
						polygon_index,
						get_section_label(rubber_band->current_section_reconstruction_geometry),
						get_section_label(rubber_band->adjacent_section_reconstruction_geometry)));
			}
		}
	}


	//! The reconstructed (or resolved) line of a topological section.
	boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type>
	get_section_geometry(
			const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &section)
	{
		if (const GPlatesAppLogic::ReconstructedFeatureGeometry *rfg =
				dynamic_cast<const GPlatesAppLogic::ReconstructedFeatureGeometry *>(section.get()))
		{
			return GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(rfg->reconstructed_geometry());
		}
		if (const GPlatesAppLogic::ResolvedTopologicalLine *line =
				dynamic_cast<const GPlatesAppLogic::ResolvedTopologicalLine *>(section.get()))
		{
			return GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(line->resolved_topology_line());
		}
		return boost::none;
	}


	//! The feature ID of a topological section (empty if its feature is gone).
	QString
	get_section_feature_id(
			const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &section)
	{
		const boost::optional<GPlatesModel::FeatureHandle::weak_ref> feature =
				GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(section);
		return feature && feature->is_valid() ? get_feature_id_string(feature.get()->feature_id()) : QString();
	}


	//! "'Peru-Chile trench' SubductionZone (GPlates-...)", or without the name if it has none.
	QString
	describe_section(
			const GPlatesAppLogic::ReconstructionGeometry::non_null_ptr_to_const_type &section)
	{
		const boost::optional<GPlatesModel::FeatureHandle::weak_ref> feature =
				GPlatesAppLogic::ReconstructionGeometryUtils::get_feature_ref(section);
		if (!feature || !feature->is_valid())
		{
			return "?";
		}
		const QString name = get_feature_name(feature.get());
		return QString("%1%2 (%3)")
				.arg(name.isEmpty() ? QString() : QString("'%1' ").arg(name))
				.arg(feature.get()->feature_type().get_name().qstring())
				.arg(get_feature_id_string(feature.get()->feature_id()));
	}


	/**
	 * Straight jumps: places where the lines of a plate polygon (or network) do not meet and the
	 * resolver joined their ends with a straight line, one issue per place. When the polygons on
	 * both sides take the same jump there is no gap or overlap to see, but both boundaries are
	 * wrong there; so these are reported whether or not they leave a gap.
	 */
	void
	add_jump_issues(
			const std::vector<RubberBandJoin> &joins,
			const std::vector<SampledPolygon> &plate_polygons,
			const std::vector<RubberBandJoin> &network_joins,
			const std::vector<SampledPolygon> &network_polygons,
			double reconstruction_time,
			std::vector<GPlatesAppLogic::ModelIssue> &issues)
	{
		struct Jump
		{
			const RubberBandJoin *join;
			std::vector<const SampledPolygon *> polygons;
		};
		std::vector<Jump> jumps;

		// The same place (within ~100 m) for both ends, in either order.
		const double MIN_SAME_POINT_DOT = 1.0 - 1.0e-10;
		const auto same_point = [MIN_SAME_POINT_DOT](
				const GPlatesMaths::PointOnSphere &a, const GPlatesMaths::PointOnSphere &b)
		{
			return GPlatesMaths::dot(a.position_vector(), b.position_vector()).dval() > MIN_SAME_POINT_DOT;
		};
		const auto add = [&](const std::vector<RubberBandJoin> &from, const std::vector<SampledPolygon> &polygons)
		{
			for (const RubberBandJoin &join : from)
			{
				if (join.length_km < MIN_JUMP_ISSUE_KM)
				{
					continue;
				}
				const SampledPolygon *polygon = &polygons[join.polygon_index];
				bool found = false;
				for (Jump &jump : jumps)
				{
					const auto &a = jump.join->rubber_band;
					const auto &b = join.rubber_band;
					if ((same_point(a.current_section_position, b.current_section_position) &&
							same_point(a.adjacent_section_position, b.adjacent_section_position)) ||
						(same_point(a.current_section_position, b.adjacent_section_position) &&
							same_point(a.adjacent_section_position, b.current_section_position)))
					{
						jump.polygons.push_back(polygon);
						found = true;
						break;
					}
				}
				if (!found)
				{
					jumps.push_back(Jump{ &join, { polygon } });
				}
			}
		};
		add(joins, plate_polygons);
		add(network_joins, network_polygons);

		std::stable_sort(jumps.begin(), jumps.end(),
				[](const Jump &lhs, const Jump &rhs) { return lhs.join->length_km > rhs.join->length_km; });

		for (const Jump &jump : jumps)
		{
			const auto &rubber_band = jump.join->rubber_band;

			QStringList short_labels, labels;
			for (const SampledPolygon *polygon : jump.polygons)
			{
				short_labels.push_back(polygon->short_label());
				labels.push_back(QString("  %1 (%2)").arg(polygon->label(), polygon->feature_id));
			}
			short_labels.removeDuplicates();

			GPlatesAppLogic::ModelIssue issue;
			issue.severity = GPlatesAppLogic::ModelIssue::WARNING;
			issue.category = JUMPS_CATEGORY;
			issue.time = reconstruction_time;
			issue.title = QString("Lines do not meet: %1 km straight jump in %2")
					.arg(jump.join->length_km, 0, 'f', 0)
					.arg(short_labels.join(" and "));

			QStringList detail;
			detail.push_back(QString("At %1, two boundary lines do not meet, so their ends are joined by a straight line %2 km long:")
					.arg(format_time(reconstruction_time)).arg(jump.join->length_km, 0, 'f', 0));
			detail.push_back("  " + describe_section(rubber_band.current_section_reconstruction_geometry));
			detail.push_back("  " + describe_section(rubber_band.adjacent_section_reconstruction_geometry));

			const boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> line_a =
					get_section_geometry(rubber_band.current_section_reconstruction_geometry);
			const boost::optional<GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type> line_b =
					get_section_geometry(rubber_band.adjacent_section_reconstruction_geometry);
			if (line_a && line_b)
			{
				const boost::optional<GPlatesMaths::AngularDistance> distance =
						GPlatesMaths::minimum_distance(*line_a.get(), *line_b.get());
				const double miss_km = distance
						? distance->calculate_angle().dval() * EARTH_RADIUS_KM
						: 0.0;
				detail.push_back(miss_km < MIN_RUBBER_BAND_KM
						? QString("The lines do cross or touch, but not where the polygon needs it (check the section order and reversal).")
						: QString("The lines are %1 km apart where they are closest.").arg(miss_km, 0, 'f', 0));
			}

			detail.push_back(jump.polygons.size() > 1
					? QString("Taken by %1 polygons (so there is no gap or overlap between them here):").arg(jump.polygons.size())
					: QString("Taken by one polygon only (its neighbour goes another way, so expect a gap or overlap):"));
			detail += labels;
			issue.detail = detail.join("\n");

			const GPlatesMaths::LatLonPoint centre = GPlatesMaths::make_lat_lon_point(rubber_band.position);
			issue.lat = centre.latitude();
			issue.lon = centre.longitude();
			issue.plate_id = jump.polygons.front()->plate_id;
			if (!jump.polygons.front()->feature_id.isEmpty())
			{
				issue.feature_id = jump.polygons.front()->feature_id;
			}
			issue.related_feature_ids = {
					get_section_feature_id(rubber_band.current_section_reconstruction_geometry),
					get_section_feature_id(rubber_band.adjacent_section_reconstruction_geometry) };
			issue.magnitude = jump.join->length_km;
			issue.magnitude_unit = "km";

			std::vector<GPlatesMaths::PointOnSphere> ends;
			ends.push_back(rubber_band.current_section_position);
			ends.push_back(rubber_band.position);  // Halfway, so the ends are never antipodal neighbours.
			ends.push_back(rubber_band.adjacent_section_position);
			issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
					GPlatesMaths::PolylineOnSphere::create(ends));

			issues.push_back(issue);
		}
	}


	//! The grid cell containing @a point.
	unsigned int
	get_cell(
			const Grid &grid,
			const GPlatesMaths::PointOnSphere &point)
	{
		const GPlatesMaths::LatLonPoint lat_lon = GPlatesMaths::make_lat_lon_point(point);
		int row = static_cast<int>(std::floor((lat_lon.latitude() + 90.0) / grid.spacing));
		int column = static_cast<int>(std::floor((lat_lon.longitude() + 180.0) / grid.spacing));
		row = (std::max)(0, (std::min)(static_cast<int>(grid.num_rows) - 1, row));
		column = ((column % static_cast<int>(grid.num_columns)) + grid.num_columns) % grid.num_columns;
		return row * grid.num_columns + column;
	}


	//! "701, 709 and 714" (at most MAX_TITLE_PLATES, then "and N more").
	QString
	join_short_labels(
			const std::vector<SampledPolygon> &polygons,
			const std::set<unsigned int> &polygon_indices)
	{
		QStringList labels;
		bool shared_short_label = false;
		for (unsigned int index : polygon_indices)
		{
			const QString label = polygons[index].short_label();
			if (labels.contains(label))
			{
				shared_short_label = true;
			}
			else
			{
				labels.push_back(label);
			}
		}

		// Two polygons with the same plate ID ("701 and 701"): name them.
		if (shared_short_label && polygon_indices.size() <= MAX_TITLE_PLATES)
		{
			labels.clear();
			for (unsigned int index : polygon_indices)
			{
				const QString label = polygons[index].label();
				if (!labels.contains(label))
				{
					labels.push_back(label);
				}
			}
		}

		if (labels.size() > static_cast<int>(MAX_TITLE_PLATES))
		{
			const int more = labels.size() - static_cast<int>(MAX_TITLE_PLATES - 1);
			labels = labels.mid(0, MAX_TITLE_PLATES - 1);
			return labels.join(", ") + QString(" and %1 more").arg(more);
		}
		if (labels.size() <= 1)
		{
			return labels.join("");
		}
		return QStringList(labels.mid(0, labels.size() - 1)).join(", ") + " and " + labels.back();
	}


	//! A region's area, centre cell and highlight geometry.
	void
	set_region_extent(
			const Grid &grid,
			const std::vector<unsigned int> &cells,
			GPlatesAppLogic::TopologyHealthProvider::Region &region,
			GPlatesAppLogic::ModelIssue &issue)
	{
		region.cells = cells;
		region.area_km2 = 0;

		double sum_x = 0, sum_y = 0, sum_z = 0;
		for (unsigned int cell : cells)
		{
			const double area = grid.cell_area_km2(cell);
			region.area_km2 += area;
			const GPlatesMaths::UnitVector3D &centre = grid.centres[cell].position_vector();
			sum_x += area * centre.x().dval();
			sum_y += area * centre.y().dval();
			sum_z += area * centre.z().dval();
		}

		// The region cell nearest the centroid (the centroid of a curved region can be outside it).
		unsigned int centre_cell = cells.front();
		double best_dot = -2.0;
		for (unsigned int cell : cells)
		{
			const GPlatesMaths::UnitVector3D &centre = grid.centres[cell].position_vector();
			const double dot = sum_x * centre.x().dval() + sum_y * centre.y().dval() + sum_z * centre.z().dval();
			if (dot > best_dot)
			{
				best_dot = dot;
				centre_cell = cell;
			}
		}
		const GPlatesMaths::LatLonPoint centre_lat_lon = GPlatesMaths::make_lat_lon_point(grid.centres[centre_cell]);
		region.lat = centre_lat_lon.latitude();
		region.lon = centre_lat_lon.longitude();

		issue.lat = region.lat;
		issue.lon = region.lon;
		issue.magnitude = region.area_km2;
		issue.magnitude_unit = km2_unit();

		// Highlight geometry: the cell centres (subsampled if many).
		std::vector<GPlatesMaths::PointOnSphere> points;
		const std::size_t stride = cells.size() / MAX_REGION_GEOMETRY_POINTS + 1;
		for (std::size_t n = 0; n < cells.size(); n += stride)
		{
			points.push_back(grid.centres[cells[n]]);
		}
		issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
				GPlatesMaths::MultiPointOnSphere::create(points));
		issue.geometry_is_reconstructed = true;
	}


	QString
	describe_region_location(
			const Grid &grid,
			const GPlatesAppLogic::TopologyHealthProvider::Region &region)
	{
		unsigned int min_row = grid.num_rows, max_row = 0;
		for (unsigned int cell : region.cells)
		{
			const unsigned int row = cell / grid.num_columns;
			min_row = (std::min)(min_row, row);
			max_row = (std::max)(max_row, row);
		}
		const double south = -90.0 + min_row * grid.spacing;
		const double north = -90.0 + (max_row + 1) * grid.spacing;

		return QString("%1 cell%2 of the %3%4 grid, around %5 (latitude %6 to %7)")
				.arg(region.cells.size())
				.arg(region.cells.size() == 1 ? "" : "s")
				.arg(grid.spacing, 0, 'g', 3)
				.arg(degree_sign())
				.arg(format_lat_lon(region.lat, region.lon))
				.arg(south, 0, 'g', 4)
				.arg(north, 0, 'g', 4);
	}


	//
	// Topologies that did not resolve.
	//

	/**
	 * Finds the topological property of a feature that applies at a reconstruction time (with the
	 * same time-window rules as the resolvers) and the feature IDs of its sections.
	 */
	class TopologyAtTimeFinder :
			public GPlatesModel::ConstFeatureVisitor
	{
	public:

		explicit
		TopologyAtTimeFinder(
				double reconstruction_time) :
			d_reconstruction_time(reconstruction_time),
			d_recording(true),
			has_topology_at_time(false)
		{  }

		void
		visit_gpml_constant_value(
				const GPlatesPropertyValues::GpmlConstantValue &gpml_constant_value) override
		{
			gpml_constant_value.value()->accept_visitor(*this);
		}

		void
		visit_gpml_piecewise_aggregation(
				const GPlatesPropertyValues::GpmlPiecewiseAggregation &gpml_piecewise_aggregation) override
		{
			const GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeWindow> &time_windows =
					gpml_piecewise_aggregation.time_windows();
			if (time_windows.empty())
			{
				return;
			}

			// As the resolvers: a single time window applies at all times.
			if (time_windows.size() == 1)
			{
				time_windows.front()->time_dependent_value()->accept_visitor(*this);
				return;
			}

			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeWindow>::const_iterator iter = time_windows.begin();
			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeWindow>::const_iterator end = time_windows.end();
			for ( ; iter != end; ++iter)
			{
				const GPlatesPropertyValues::GpmlTimeWindow &time_window = **iter;
				if (time_window.valid_time()->contains(d_reconstruction_time))
				{
					time_window.time_dependent_value()->accept_visitor(*this);
					return;
				}
			}

			// No window covers the time: only note what kind of topology this is.
			d_recording = false;
			time_windows.front()->time_dependent_value()->accept_visitor(*this);
			d_recording = true;
		}

		void
		visit_gpml_topological_polygon(
				const GPlatesPropertyValues::GpmlTopologicalPolygon &gpml_topological_polygon) override
		{
			found_topology(GPlatesAppLogic::TopologyResolveDiagnostics::BOUNDARY, gpml_topological_polygon.exterior_sections());
		}

		void
		visit_gpml_topological_network(
				const GPlatesPropertyValues::GpmlTopologicalNetwork &gpml_topological_network) override
		{
			found_topology(GPlatesAppLogic::TopologyResolveDiagnostics::NETWORK, gpml_topological_network.boundary_sections());
		}

		void
		visit_gpml_topological_line(
				const GPlatesPropertyValues::GpmlTopologicalLine &gpml_topological_line) override
		{
			found_topology(GPlatesAppLogic::TopologyResolveDiagnostics::LINE, gpml_topological_line.sections());
		}

		void
		visit_gpml_topological_line_section(
				const GPlatesPropertyValues::GpmlTopologicalLineSection &gpml_topological_line_section) override
		{
			section_feature_ids.push_back(gpml_topological_line_section.get_source_geometry()->get_feature_id());
		}

		void
		visit_gpml_topological_point(
				const GPlatesPropertyValues::GpmlTopologicalPoint &gpml_topological_point) override
		{
			section_feature_ids.push_back(gpml_topological_point.get_source_geometry()->get_feature_id());
		}

	private:

		void
		found_topology(
				GPlatesAppLogic::TopologyResolveDiagnostics::TopologyKind topology_kind,
				const GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTopologicalSection> &sections)
		{
			if (kind)
			{
				return;  // Only the first topological property counts (as the resolvers).
			}
			kind = topology_kind;

			if (!d_recording)
			{
				return;
			}
			has_topology_at_time = true;

			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTopologicalSection>::const_iterator iter = sections.begin();
			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTopologicalSection>::const_iterator end = sections.end();
			for ( ; iter != end; ++iter)
			{
				(*iter)->accept_visitor(*this);
			}
		}

		double d_reconstruction_time;
		bool d_recording;

	public:

		boost::optional<GPlatesAppLogic::TopologyResolveDiagnostics::TopologyKind> kind;
		bool has_topology_at_time;
		std::vector<GPlatesModel::FeatureId> section_feature_ids;
	};


	//! Describes why a topological section is not part of a topology at @a reconstruction_time.
	QString
	describe_missing_section(
			const GPlatesModel::FeatureId &section_feature_id,
			double reconstruction_time,
			bool &exists_at_time)
	{
		exists_at_time = false;

		std::vector<GPlatesModel::FeatureHandle::weak_ref> section_features;
		section_feature_id.find_back_ref_targets(GPlatesModel::append_as_weak_refs(section_features));

		const QString id = get_feature_id_string(section_feature_id);
		if (section_features.empty())
		{
			return QString("%1: not loaded (no feature has this ID)").arg(id);
		}

		const GPlatesModel::FeatureHandle::weak_ref &section_feature = section_features.front();
		const QString name = get_feature_name(section_feature);
		GPlatesAppLogic::ReconstructionFeatureProperties properties;
		properties.visit_feature(section_feature);

		const QString label = name.isEmpty() ? id : QString("'%1' (%2)").arg(name, id);
		if (!properties.is_feature_defined_at_recon_time(reconstruction_time))
		{
			return QString("%1: valid %2 only").arg(label, format_valid_time(properties));
		}

		exists_at_time = true;
		return QString("%1: valid now but has no reconstructed geometry (layer inactive, or a topology that did not resolve?)")
				.arg(label);
	}


	//! An issue for a topology that should exist at @a reconstruction_time but did not resolve.
	GPlatesAppLogic::ModelIssue
	create_unresolved_topology_issue(
			const GPlatesModel::FeatureHandle::weak_ref &feature,
			const TopologyAtTimeFinder &topology,
			const boost::optional<GPlatesAppLogic::TopologyResolveDiagnostics::Failure> &failure,
			double reconstruction_time)
	{
		using GPlatesAppLogic::TopologyResolveDiagnostics::TopologyKind;

		GPlatesAppLogic::ReconstructionFeatureProperties properties;
		properties.visit_feature(feature);

		const TopologyKind kind = topology.kind.get();
		const QString name = get_feature_name(feature);
		const QString feature_id = get_feature_id_string(feature->feature_id());
		const boost::optional<GPlatesModel::integer_plate_id_type> &plate_id = properties.get_recon_plate_id();

		GPlatesAppLogic::ModelIssue issue;
		issue.time = reconstruction_time;
		issue.feature_id = feature_id;
		issue.plate_id = plate_id;

		// What it is: "Plate 701 'Africa' polygon", "Network 'Andes'", "Topological line 'X'".
		QString what;
		const QString quoted_name = name.isEmpty() ? QString() : QString(" '%1'").arg(name);
		switch (kind)
		{
		case GPlatesAppLogic::TopologyResolveDiagnostics::BOUNDARY:
			// A flat slab is not a plate, so a missing one leaves no gap.
			issue.severity = is_slab_boundary(feature)
					? GPlatesAppLogic::ModelIssue::WARNING
					: GPlatesAppLogic::ModelIssue::ERROR;
			issue.category = TOPOLOGY_CATEGORY;
			what = is_slab_boundary(feature)
					? QString("Slab polygon%1").arg(quoted_name)
					: plate_id
					? QString("Plate %1%2 polygon").arg(plate_id.get()).arg(quoted_name)
					: QString("Plate polygon%1").arg(quoted_name.isEmpty() ? QString(" (no plate ID)") : quoted_name);
			break;
		case GPlatesAppLogic::TopologyResolveDiagnostics::NETWORK:
			issue.severity = GPlatesAppLogic::ModelIssue::ERROR;
			issue.category = NETWORKS_CATEGORY;
			what = QString("Deforming network%1").arg(
					quoted_name.isEmpty() && plate_id ? QString(" %1").arg(plate_id.get()) : quoted_name);
			break;
		case GPlatesAppLogic::TopologyResolveDiagnostics::LINE:
		default:
			issue.severity = GPlatesAppLogic::ModelIssue::WARNING;
			issue.category = TOPOLOGY_CATEGORY;
			what = QString("Topological line%1").arg(
					quoted_name.isEmpty() && plate_id ? QString(" %1").arg(plate_id.get()) : quoted_name);
			break;
		}

		// Section by section.
		const std::size_t num_sections = topology.section_feature_ids.size();
		std::set<GPlatesModel::FeatureId> found_sections;
		if (failure)
		{
			found_sections.insert(failure->found_section_feature_ids.begin(), failure->found_section_feature_ids.end());
		}
		QStringList missing_section_lines;
		std::size_t num_missing = 0;
		std::size_t num_existing_but_unreconstructed = 0;
		for (const GPlatesModel::FeatureId &section_feature_id : topology.section_feature_ids)
		{
			if (failure && found_sections.count(section_feature_id))
			{
				continue;
			}

			bool exists_at_time = false;
			const QString line = describe_missing_section(section_feature_id, reconstruction_time, exists_at_time);
			if (!failure && exists_at_time)
			{
				// Without the resolver's record we cannot tell whether it was used - assume it was.
				continue;
			}
			if (exists_at_time)
			{
				++num_existing_but_unreconstructed;
			}

			++num_missing;
			if (missing_section_lines.size() < static_cast<int>(MAX_LISTED_SECTIONS))
			{
				missing_section_lines.push_back("  " + line);
			}
		}
		const std::size_t num_found = num_sections - num_missing;

		// Why (short, for the title).
		QString reason;
		if (!topology.has_topology_at_time)
		{
			reason = "none of its topology time windows covers this time";
		}
		else if (num_sections == 0)
		{
			reason = "it has no sections";
		}
		else if (failure && failure->antipodal_points)
		{
			reason = "two consecutive points are antipodal";
		}
		else if (num_found == 0)
		{
			reason = num_sections == 1
					? QString("its only section does not exist at this time")
					: QString("none of its %1 sections exist at this time").arg(num_sections);
		}
		else if (num_missing > 0)
		{
			reason = QString("only %1 of its %2 sections exist%3 at this time")
					.arg(num_found).arg(num_sections).arg(num_found == 1 ? "s" : "");
		}
		else if (failure)
		{
			reason = (num_sections == 1
						? QString("its only section leaves")
						: QString("its %1 sections leave").arg(num_sections))
					+ QString(" only %1 point%2").arg(failure->points.size()).arg(failure->points.size() == 1 ? "" : "s");
		}
		else
		{
			reason = "reason not recorded";
		}

		issue.title = QString("%1 did not resolve (%2)").arg(what, reason);

		QStringList detail;
		detail.push_back(QString("%1 is valid %2 but produced no %3 at %4: %5.")
				.arg(what,
					format_valid_time(properties),
					kind == GPlatesAppLogic::TopologyResolveDiagnostics::LINE ? QString("line") : QString("polygon"),
					format_time(reconstruction_time),
					reason));
		detail.push_back(QString("Feature ID: %1").arg(feature_id));
		if (topology.has_topology_at_time && num_sections > 0)
		{
			detail.push_back(QString("Sections that exist at this time: %1 of %2.").arg(num_found).arg(num_sections));
			if (!missing_section_lines.isEmpty())
			{
				detail.push_back("Missing sections:");
				detail.append(missing_section_lines);
				if (num_missing > static_cast<std::size_t>(missing_section_lines.size()))
				{
					detail.push_back(QString("  ... and %1 more").arg(num_missing - missing_section_lines.size()));
				}
			}
		}
		if (failure && !failure->points.empty())
		{
			detail.push_back(QString("The resolved outline had only %1 point%2.")
					.arg(failure->points.size())
					.arg(failure->points.size() == 1 ? "" : "s"));
		}
		issue.detail = detail.join("\n");

		// Where: the points the resolver had (if any).
		if (failure && !failure->points.empty())
		{
			double sum_x = 0, sum_y = 0, sum_z = 0;
			for (const GPlatesMaths::PointOnSphere &point : failure->points)
			{
				sum_x += point.position_vector().x().dval();
				sum_y += point.position_vector().y().dval();
				sum_z += point.position_vector().z().dval();
			}
			const double length = std::sqrt(sum_x * sum_x + sum_y * sum_y + sum_z * sum_z);
			const GPlatesMaths::PointOnSphere location = length > 1.0e-9
					? GPlatesMaths::PointOnSphere(GPlatesMaths::UnitVector3D(sum_x / length, sum_y / length, sum_z / length))
					: failure->points.front();
			const GPlatesMaths::LatLonPoint location_lat_lon = GPlatesMaths::make_lat_lon_point(location);
			issue.lat = location_lat_lon.latitude();
			issue.lon = location_lat_lon.longitude();
			issue.geometry = GPlatesMaths::GeometryOnSphere::non_null_ptr_to_const_type(
					GPlatesMaths::MultiPointOnSphere::create(failure->points));
			issue.geometry_is_reconstructed = true;
		}

		return issue;
	}


	/**
	 * Adds an issue for each topology in @a topological_features that exists at @a reconstruction_time
	 * (and is of a kind in @a kinds) but is not in @a resolved_features.
	 */
	void
	find_unresolved_topologies(
			const std::vector<GPlatesModel::FeatureHandle::weak_ref> &topological_features,
			const std::set<const GPlatesModel::FeatureHandle *> &resolved_features,
			const std::vector<GPlatesAppLogic::TopologyResolveDiagnostics::Failure> &failures,
			const std::set<GPlatesAppLogic::TopologyResolveDiagnostics::TopologyKind> &kinds,
			double reconstruction_time,
			std::vector<GPlatesAppLogic::ModelIssue> &issues,
			unsigned int &num_failed)
	{
		for (const GPlatesModel::FeatureHandle::weak_ref &feature : topological_features)
		{
			if (!feature.is_valid() || resolved_features.count(feature.handle_ptr()))
			{
				continue;
			}

			GPlatesAppLogic::ReconstructionFeatureProperties properties;
			properties.visit_feature(feature);
			if (!properties.is_feature_defined_at_recon_time(reconstruction_time))
			{
				continue;
			}

			TopologyAtTimeFinder topology(reconstruction_time);
			topology.visit_feature(feature);
			if (!topology.kind || !kinds.count(topology.kind.get()))
			{
				continue;
			}

			boost::optional<GPlatesAppLogic::TopologyResolveDiagnostics::Failure> failure;
			for (const GPlatesAppLogic::TopologyResolveDiagnostics::Failure &recorded : failures)
			{
				if (recorded.kind == topology.kind.get() && recorded.feature_id == feature->feature_id())
				{
					failure = recorded;
					break;
				}
			}

			issues.push_back(create_unresolved_topology_issue(feature, topology, failure, reconstruction_time));
			++num_failed;
		}
	}


	long long
	get_time_key(
			double reconstruction_time)
	{
		return std::llround(reconstruction_time * 1000.0);
	}
}


struct GPlatesAppLogic::TopologyHealthProvider::Impl
{
	Impl() :
		grid_spacing(DEFAULT_GRID_SPACING_DEGREES),
		scanning(false),
		cache_generation(0)
	{  }

	double grid_spacing;
	bool scanning;

	//! Incremented whenever the cache is dropped (model or grid changed).
	unsigned int cache_generation;

	// The model state the cached analyses belong to.
	std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> geometry_proxies;
	std::vector<GPlatesUtils::ObserverToken> geometry_tokens;
	std::vector<TopologyNetworkResolverLayerProxy::non_null_ptr_type> network_proxies;
	std::vector<GPlatesUtils::ObserverToken> network_tokens;
	boost::optional<GPlatesModel::integer_plate_id_type> anchor_plate_id;

	std::map<long long, std::shared_ptr<const Analysis> > cache;
	std::deque<long long> cache_order;

	void
	clear_cache()
	{
		cache.clear();
		cache_order.clear();
		++cache_generation;
	}

	/**
	 * Drops the cache if the topology layers, their contents or the anchor plate changed;
	 * returns the active topology layer proxies.
	 */
	void
	update_model_state(
			ApplicationState &application_state)
	{
		std::vector<TopologyGeometryResolverLayerProxy::non_null_ptr_type> current_geometry_proxies;
		std::vector<TopologyNetworkResolverLayerProxy::non_null_ptr_type> current_network_proxies;
		const Reconstruction &reconstruction = application_state.get_current_reconstruction();
		reconstruction.get_active_layer_outputs<TopologyGeometryResolverLayerProxy>(current_geometry_proxies);
		reconstruction.get_active_layer_outputs<TopologyNetworkResolverLayerProxy>(current_network_proxies);

		bool up_to_date =
				anchor_plate_id &&
				anchor_plate_id.get() == application_state.get_current_anchored_plate_id() &&
				current_geometry_proxies == geometry_proxies &&
				current_network_proxies == network_proxies;
		if (up_to_date)
		{
			for (std::size_t n = 0; n < geometry_proxies.size(); ++n)
			{
				if (!geometry_proxies[n]->get_subject_token().is_observer_up_to_date(geometry_tokens[n]))
				{
					up_to_date = false;
				}
			}
			for (std::size_t n = 0; n < network_proxies.size(); ++n)
			{
				if (!network_proxies[n]->get_subject_token().is_observer_up_to_date(network_tokens[n]))
				{
					up_to_date = false;
				}
			}
		}
		if (up_to_date)
		{
			return;
		}

		clear_cache();
		anchor_plate_id = application_state.get_current_anchored_plate_id();
		geometry_proxies = current_geometry_proxies;
		network_proxies = current_network_proxies;
		geometry_tokens.assign(geometry_proxies.size(), GPlatesUtils::ObserverToken());
		network_tokens.assign(network_proxies.size(), GPlatesUtils::ObserverToken());
		for (std::size_t n = 0; n < geometry_proxies.size(); ++n)
		{
			geometry_proxies[n]->get_subject_token().update_observer(geometry_tokens[n]);
		}
		for (std::size_t n = 0; n < network_proxies.size(); ++n)
		{
			network_proxies[n]->get_subject_token().update_observer(network_tokens[n]);
		}
	}

	//! What each topology layer resolves to at @a reconstruction_time (cached by the layer proxies).
	std::vector<ResolvedTopologies>
	resolve(
			double reconstruction_time)
	{
		std::vector<ResolvedTopologies> layers;
		for (const TopologyGeometryResolverLayerProxy::non_null_ptr_type &proxy : geometry_proxies)
		{
			ResolvedTopologies layer;
			const ReconstructHandle::type boundaries_handle =
					proxy->get_resolved_topological_boundaries(layer.boundaries, reconstruction_time);
			const ReconstructHandle::type lines_handle =
					proxy->get_resolved_topological_lines(layer.lines, reconstruction_time);
			layer.reconstruct_handles.push_back(boundaries_handle);
			layer.reconstruct_handles.push_back(lines_handle);
			proxy->get_current_topological_geometry_features(layer.topological_features);
			layers.push_back(layer);
		}
		for (const TopologyNetworkResolverLayerProxy::non_null_ptr_type &proxy : network_proxies)
		{
			ResolvedTopologies layer;
			layer.is_network_layer = true;
			layer.reconstruct_handles.push_back(
					proxy->get_resolved_topological_networks(layer.networks, reconstruction_time));
			proxy->get_current_topological_network_features(layer.topological_features);
			layers.push_back(layer);
		}
		return layers;
	}

	//! Makes the layer proxies resolve (and cache) @a reconstruction_time.
	void
	resolve_in_layer_proxies(
			double reconstruction_time)
	{
		for (const TopologyGeometryResolverLayerProxy::non_null_ptr_type &proxy : geometry_proxies)
		{
			std::vector<ResolvedTopologicalBoundary::non_null_ptr_type> boundaries;
			proxy->get_resolved_topological_boundaries(boundaries, reconstruction_time);
			std::vector<ResolvedTopologicalLine::non_null_ptr_type> lines;
			proxy->get_resolved_topological_lines(lines, reconstruction_time);
		}
		for (const TopologyNetworkResolverLayerProxy::non_null_ptr_type &proxy : network_proxies)
		{
			std::vector<ResolvedTopologicalNetwork::non_null_ptr_type> networks;
			proxy->get_resolved_topological_networks(networks, reconstruction_time);
		}
	}
};


std::vector<GPlatesAppLogic::TopologyHealthProvider::ResolvedTopologies>
GPlatesAppLogic::TopologyHealthProvider::resolve(
		ApplicationState &application_state,
		double reconstruction_time)
{
	d_impl->update_model_state(application_state);
	return d_impl->resolve(reconstruction_time);
}


bool
GPlatesAppLogic::TopologyHealthProvider::is_plate_polygon(
		const ResolvedTopologicalBoundary &boundary)
{
	const GPlatesModel::FeatureHandle::weak_ref feature = boundary.get_feature_ref();
	return !feature.is_valid() || !is_slab_boundary(feature);
}


std::vector<std::pair<GPlatesAppLogic::TopologyHealthProvider::Region, GPlatesAppLogic::ModelIssue> >
GPlatesAppLogic::TopologyHealthProvider::find_cell_regions(
		double grid_spacing,
		const std::function<bool(unsigned int)> &in_region)
{
	const std::shared_ptr<const Grid> grid = get_grid(grid_spacing);

	std::vector<std::vector<unsigned int> > cell_groups;
	find_regions(*grid, in_region, cell_groups);

	std::vector<std::pair<Region, ModelIssue> > regions;
	for (const std::vector<unsigned int> &cells : cell_groups)
	{
		Region region;
		region.type = Region::GAP;
		ModelIssue issue;
		set_region_extent(*grid, cells, region, issue);
		regions.push_back(std::make_pair(region, issue));
	}
	std::stable_sort(regions.begin(), regions.end(),
			[](const std::pair<Region, ModelIssue> &lhs, const std::pair<Region, ModelIssue> &rhs)
			{
				return lhs.first.area_km2 > rhs.first.area_km2;
			});
	return regions;
}


QString
GPlatesAppLogic::TopologyHealthProvider::format_area(
		double area_km2)
{
	return ::format_area(area_km2);
}


std::shared_ptr<const GPlatesAppLogic::TopologyHealthProvider::Analysis>
GPlatesAppLogic::TopologyHealthProvider::analyse_resolved(
		const std::vector<ResolvedTopologies> &resolved_layers,
		double reconstruction_time,
		double grid_spacing)
{
	QElapsedTimer timer;
	timer.start();

	std::shared_ptr<Analysis> analysis = std::make_shared<Analysis>();
	analysis->reconstruction_time = reconstruction_time;
	analysis->grid_spacing_degrees = grid_spacing;
	analysis->gap_area_km2 = 0;
	analysis->rigid_gap_area_km2 = 0;
	analysis->overlap_area_km2 = 0;
	analysis->num_plate_polygons = 0;
	analysis->num_networks = 0;
	analysis->num_failed_topologies = 0;
	analysis->num_rubber_band_joins = 0;
	analysis->num_jumps = 0;

	const std::shared_ptr<const Grid> grid = get_grid(grid_spacing);
	analysis->num_rows = grid->num_rows;
	analysis->num_columns = grid->num_columns;

	std::vector<ModelIssue> failure_issues;

	//
	// Resolve (or fetch the cached) plate polygons, lines and networks at the time,
	// and find the topologies that should exist but did not resolve.
	//
	std::vector<SampledPolygon> plate_polygons;
	std::vector<RubberBandJoin> rubber_band_joins;
	std::vector<SampledPolygon> network_polygons;
	std::vector<RubberBandJoin> network_rubber_band_joins;
	for (const ResolvedTopologies &layer : resolved_layers)
	{
		std::set<const GPlatesModel::FeatureHandle *> resolved_features;
		for (const ResolvedTopologicalBoundary::non_null_ptr_type &boundary : layer.boundaries)
		{
			const GPlatesModel::FeatureHandle::weak_ref feature = boundary->get_feature_ref();
			if (feature.is_valid())
			{
				resolved_features.insert(feature.handle_ptr());

				// Flat slabs are not part of the plate partition.
				if (is_slab_boundary(feature))
				{
					continue;
				}
			}

			collect_rubber_band_joins(boundary->get_sub_segment_sequence(), plate_polygons.size(), rubber_band_joins);

			SampledPolygon sampled(boundary->resolved_topology_boundary());
			sampled.plate_id = boundary->plate_id();
			sampled.name = get_feature_name(feature);
			sampled.feature_id = feature.is_valid() ? get_feature_id_string(feature->feature_id()) : QString();
			plate_polygons.push_back(sampled);
		}
		for (const ResolvedTopologicalLine::non_null_ptr_type &line : layer.lines)
		{
			const GPlatesModel::FeatureHandle::weak_ref feature = line->get_feature_ref();
			if (feature.is_valid())
			{
				resolved_features.insert(feature.handle_ptr());
			}
		}
		for (const ResolvedTopologicalNetwork::non_null_ptr_type &network : layer.networks)
		{
			const GPlatesModel::FeatureHandle::weak_ref feature = network->get_feature_ref();
			if (feature.is_valid())
			{
				resolved_features.insert(feature.handle_ptr());
			}

			collect_rubber_band_joins(
					network->get_boundary_sub_segment_sequence(), network_polygons.size(), network_rubber_band_joins);

			SampledPolygon sampled(network->boundary_polygon());
			sampled.plate_id = network->plate_id();
			sampled.name = get_feature_name(feature);
			sampled.feature_id = feature.is_valid() ? get_feature_id_string(feature->feature_id()) : QString();
			network_polygons.push_back(sampled);
		}

		std::vector<TopologyResolveDiagnostics::Failure> failures;
		for (ReconstructHandle::type reconstruct_handle : layer.reconstruct_handles)
		{
			const std::vector<TopologyResolveDiagnostics::Failure> handle_failures =
					TopologyResolveDiagnostics::get_failures(reconstruct_handle);
			failures.insert(failures.end(), handle_failures.begin(), handle_failures.end());
		}

		// A network layer's features are networks; a geometry layer's are plate polygons and lines.
		std::set<TopologyResolveDiagnostics::TopologyKind> kinds;
		if (layer.is_network_layer)
		{
			kinds.insert(TopologyResolveDiagnostics::NETWORK);
		}
		else
		{
			kinds.insert(TopologyResolveDiagnostics::BOUNDARY);
			kinds.insert(TopologyResolveDiagnostics::LINE);
		}
		find_unresolved_topologies(
				layer.topological_features, resolved_features, failures, kinds,
				reconstruction_time, failure_issues, analysis->num_failed_topologies);
	}

	analysis->num_plate_polygons = plate_polygons.size();
	analysis->num_rubber_band_joins = rubber_band_joins.size();
	analysis->num_networks = network_polygons.size();

	std::vector<ModelIssue> region_issues;

	// The deforming networks on the grid (for their overlaps, and to say whether a gap is
	// covered by a network).
	Coverage network_coverage(network_polygons.empty() ? 0 : grid->num_cells());
	for (unsigned int index = 0; index < network_polygons.size(); ++index)
	{
		add_polygon_to_coverage(*grid, *network_polygons[index].polygon, index, network_coverage);
	}
	network_coverage.finish();

	// The plate at each cell: a deforming network's where there is no plate polygon.
	analysis->cell_plates.assign(grid->num_cells(), Analysis::NO_PLATE);
	for (unsigned int cell = 0; cell < grid->num_cells() && !network_polygons.empty(); ++cell)
	{
		analysis->cell_plates[cell] = get_cell_plate(network_coverage, network_polygons, cell);
	}

	//
	// Gaps and overlaps between the plate polygons.
	//
	if (!plate_polygons.empty())
	{
		Coverage coverage(grid->num_cells());
		for (unsigned int index = 0; index < plate_polygons.size(); ++index)
		{
			add_polygon_to_coverage(*grid, *plate_polygons[index].polygon, index, coverage);
		}
		coverage.finish();

		for (unsigned int cell = 0; cell < grid->num_cells(); ++cell)
		{
			const unsigned int count = coverage.count[cell];
			if (count > 0)
			{
				analysis->cell_plates[cell] = get_cell_plate(coverage, plate_polygons, cell);
			}
			if (count == 0)
			{
				analysis->rigid_gap_area_km2 += grid->cell_area_km2(cell);
				if (network_polygons.empty() || network_coverage.count[cell] == 0)
				{
					analysis->gap_area_km2 += grid->cell_area_km2(cell);
				}
			}
			else if (count > 1)
			{
				analysis->overlap_area_km2 += (count - 1) * grid->cell_area_km2(cell);
			}
		}

		std::vector<std::vector<unsigned int> > gap_cell_groups;
		// A cell covered by a deforming network is not a gap.
		find_regions(
				*grid,
				[&coverage, &network_coverage, &network_polygons](unsigned int cell)
				{
					return coverage.count[cell] == 0 &&
							(network_polygons.empty() || network_coverage.count[cell] == 0);
				},
				gap_cell_groups);
		std::vector<unsigned int> neighbours;
		for (const std::vector<unsigned int> &cells : gap_cell_groups)
		{
			Region region;
			region.type = Region::GAP;
			ModelIssue issue;
			set_region_extent(*grid, cells, region, issue);

			// The plates around the gap.
			std::set<unsigned int> bordering_polygons;
			std::set<unsigned int> covering_networks;
			for (unsigned int cell : cells)
			{
				get_neighbour_cells(*grid, cell, neighbours);
				for (unsigned int neighbour : neighbours)
				{
					coverage.get_owners(neighbour, bordering_polygons);
				}
				if (!network_polygons.empty())
				{
					for (unsigned int neighbour : neighbours)
					{
						network_coverage.get_owners(neighbour, covering_networks);
					}
				}
			}

			issue.severity = ModelIssue::ERROR;
			issue.category = TOPOLOGY_CATEGORY;
			issue.time = reconstruction_time;
			const QString bordering_labels = join_short_labels(plate_polygons, bordering_polygons);
			if (bordering_polygons.empty())
			{
				issue.title = QString("Gap in the plate polygons (%1)").arg(::format_area(region.area_km2));
			}
			else if (bordering_polygons.size() == 1)
			{
				issue.title = QString("Gap next to plate %1 (%2)").arg(bordering_labels, ::format_area(region.area_km2));
			}
			else
			{
				issue.title = QString("Gap between plates %1 (%2)").arg(bordering_labels, ::format_area(region.area_km2));
			}

			QStringList detail;
			detail.push_back(QString("No plate polygon covers about %1 at %2: %3.")
					.arg(::format_area(region.area_km2), format_time(reconstruction_time), describe_region_location(*grid, region)));
			if (!bordering_polygons.empty())
			{
				QStringList labels;
				for (unsigned int index : bordering_polygons)
				{
					labels.push_back(plate_polygons[index].label());
				}
				labels.removeDuplicates();
				detail.push_back(QString("Plates around it: %1.").arg(labels.join(", ")));
			}
			if (!covering_networks.empty())
			{
				QStringList labels;
				for (unsigned int index : covering_networks)
				{
					labels.push_back(network_polygons[index].label());
				}
				labels.removeDuplicates();
				detail.push_back(QString("Deforming network%1 next to it: %2.")
						.arg(labels.size() == 1 ? "" : "s", labels.join(", ")));
			}
			if (!failure_issues.empty())
			{
				detail.push_back(QString("%1 topolog%2 did not resolve at this time (listed separately) - a missing plate leaves a gap.")
						.arg(failure_issues.size())
						.arg(failure_issues.size() == 1 ? "y" : "ies"));
			}
			issue.detail = detail.join("\n");

			analysis->regions.push_back(region);
			region_issues.push_back(issue);
		}

		std::vector<std::vector<unsigned int> > overlap_cell_groups;
		find_regions(*grid, [&coverage](unsigned int cell) { return coverage.count[cell] > 1; }, overlap_cell_groups);
		for (const std::vector<unsigned int> &cells : overlap_cell_groups)
		{
			Region region;
			region.type = Region::OVERLAP;
			ModelIssue issue;
			set_region_extent(*grid, cells, region, issue);

			std::set<unsigned int> covering_polygons;
			unsigned int max_count = 0;
			for (unsigned int cell : cells)
			{
				coverage.get_owners(cell, covering_polygons);
				max_count = (std::max)(max_count, static_cast<unsigned int>(coverage.count[cell]));
			}

			issue.severity = ModelIssue::ERROR;
			issue.category = TOPOLOGY_CATEGORY;
			issue.time = reconstruction_time;
			std::set<QString> distinct_labels;
			for (unsigned int index : covering_polygons)
			{
				distinct_labels.insert(plate_polygons[index].label());
			}
			issue.title = distinct_labels.size() == 1
					// Two polygons with the same plate ID and name.
					? QString("Overlap of %1 polygons of plate %2 (%3)")
						.arg(covering_polygons.size())
						.arg(*distinct_labels.begin(), ::format_area(region.area_km2))
					: QString("Overlap of plates %1 (%2)")
						.arg(join_short_labels(plate_polygons, covering_polygons), ::format_area(region.area_km2));

			// Focus the smallest plate involved (the likelier culprit).
			boost::optional<unsigned int> smallest;
			for (unsigned int index : covering_polygons)
			{
				if (!smallest ||
					plate_polygons[index].polygon->get_area() < plate_polygons[smallest.get()].polygon->get_area())
				{
					smallest = index;
				}
			}
			if (smallest)
			{
				if (!plate_polygons[smallest.get()].feature_id.isEmpty())
				{
					issue.feature_id = plate_polygons[smallest.get()].feature_id;
				}
				issue.plate_id = plate_polygons[smallest.get()].plate_id;
			}

			QStringList detail;
			detail.push_back(QString("%1 plate polygons cover the same %2 at %3: %4.")
					.arg(max_count > 2 ? QString("Up to %1").arg(max_count) : QString("Two"))
					.arg(::format_area(region.area_km2), format_time(reconstruction_time), describe_region_location(*grid, region)));
			detail.push_back("Plates:");
			for (unsigned int index : covering_polygons)
			{
				detail.push_back(QString("  %1 (%2)").arg(plate_polygons[index].label(), plate_polygons[index].feature_id));
			}
			issue.detail = detail.join("\n");

			analysis->regions.push_back(region);
			region_issues.push_back(issue);
		}
	}

	//
	// Deforming networks that overlap each other.
	//
	if (network_polygons.size() > 1)
	{
		const Coverage &coverage = network_coverage;

		std::vector<std::vector<unsigned int> > overlap_cell_groups;
		find_regions(*grid, [&coverage](unsigned int cell) { return coverage.count[cell] > 1; }, overlap_cell_groups);
		for (const std::vector<unsigned int> &cells : overlap_cell_groups)
		{
			Region region;
			region.type = Region::NETWORK_OVERLAP;
			ModelIssue issue;
			set_region_extent(*grid, cells, region, issue);

			std::set<unsigned int> covering_networks;
			for (unsigned int cell : cells)
			{
				coverage.get_owners(cell, covering_networks);
			}

			QStringList labels;
			for (unsigned int index : covering_networks)
			{
				labels.push_back(network_polygons[index].label());
			}
			labels.removeDuplicates();

			issue.severity = ModelIssue::WARNING;
			issue.category = NETWORKS_CATEGORY;
			issue.time = reconstruction_time;
			issue.title = QString("Deforming networks overlap: %1 (%2)")
					.arg(labels.join(", "), ::format_area(region.area_km2));
			if (!covering_networks.empty() && !network_polygons[*covering_networks.begin()].feature_id.isEmpty())
			{
				issue.feature_id = network_polygons[*covering_networks.begin()].feature_id;
			}

			QStringList detail;
			detail.push_back(QString("%1 deforming networks cover the same %2 at %3: %4.")
					.arg(covering_networks.size())
					.arg(::format_area(region.area_km2), format_time(reconstruction_time), describe_region_location(*grid, region)));
			for (unsigned int index : covering_networks)
			{
				detail.push_back(QString("  %1 (%2)").arg(network_polygons[index].label(), network_polygons[index].feature_id));
			}
			issue.detail = detail.join("\n");

			analysis->regions.push_back(region);
			region_issues.push_back(issue);
		}
	}

	//
	// Name the sections that do not meet (rubber-band joins) next to each gap and overlap.
	//
	if (!rubber_band_joins.empty() && !analysis->regions.empty())
	{
		std::vector<int> cell_region(grid->num_cells(), -1);
		for (std::size_t region_index = 0; region_index < analysis->regions.size(); ++region_index)
		{
			const Region &region = analysis->regions[region_index];
			if (region.type == Region::NETWORK_OVERLAP)
			{
				continue;
			}
			for (unsigned int cell : region.cells)
			{
				cell_region[cell] = static_cast<int>(region_index);
			}
		}

		std::vector<std::vector<std::size_t> > region_joins(analysis->regions.size());
		const int num_columns = static_cast<int>(grid->num_columns);
		for (std::size_t join_index = 0; join_index < rubber_band_joins.size(); ++join_index)
		{
			const unsigned int join_cell = get_cell(*grid, rubber_band_joins[join_index].position);
			const int join_row = static_cast<int>(join_cell / grid->num_columns);
			const int join_column = static_cast<int>(join_cell % grid->num_columns);

			std::set<int> near_regions;
			for (int row = join_row - RUBBER_BAND_SEARCH_CELLS; row <= join_row + RUBBER_BAND_SEARCH_CELLS; ++row)
			{
				if (row < 0 || row >= static_cast<int>(grid->num_rows))
				{
					continue;
				}
				for (int column = join_column - RUBBER_BAND_SEARCH_CELLS; column <= join_column + RUBBER_BAND_SEARCH_CELLS; ++column)
				{
					const int region_index = cell_region[row * num_columns + ((column % num_columns) + num_columns) % num_columns];
					if (region_index >= 0)
					{
						near_regions.insert(region_index);
					}
				}
			}
			for (int region_index : near_regions)
			{
				region_joins[region_index].push_back(join_index);
			}
		}

		for (std::size_t region_index = 0; region_index < region_joins.size(); ++region_index)
		{
			std::vector<std::size_t> &joins = region_joins[region_index];
			if (joins.empty())
			{
				continue;
			}
			std::sort(joins.begin(), joins.end(),
					[&rubber_band_joins](std::size_t lhs, std::size_t rhs)
					{
						return rubber_band_joins[lhs].length_km > rubber_band_joins[rhs].length_km;
					});

			QStringList lines;
			lines.push_back("Sections that do not meet near here (the resolver joins them with a straight line):");
			for (std::size_t n = 0; n < joins.size() && n < MAX_LISTED_RUBBER_BANDS; ++n)
			{
				const RubberBandJoin &join = rubber_band_joins[joins[n]];
				lines.push_back(QString("  plate %1: %2 and %3, %4 km apart")
						.arg(plate_polygons[join.polygon_index].label(), join.section_a, join.section_b)
						.arg(join.length_km, 0, 'f', 0));
			}
			if (joins.size() > MAX_LISTED_RUBBER_BANDS)
			{
				lines.push_back(QString("  ... and %1 more").arg(joins.size() - MAX_LISTED_RUBBER_BANDS));
			}
			region_issues[region_index].detail += "\n" + lines.join("\n");
		}
	}

	// Failures first, then regions largest first.
	std::vector<std::size_t> order(region_issues.size());
	for (std::size_t n = 0; n < order.size(); ++n)
	{
		order[n] = n;
	}
	std::stable_sort(order.begin(), order.end(),
			[&region_issues](std::size_t lhs, std::size_t rhs)
			{
				return region_issues[lhs].magnitude.get() > region_issues[rhs].magnitude.get();
			});
	analysis->issues = failure_issues;
	analysis->issue_regions.assign(failure_issues.size(), -1);
	for (std::size_t n : order)
	{
		analysis->issues.push_back(region_issues[n]);
		analysis->issue_regions.push_back(static_cast<int>(n));
	}

	// Then the straight jumps, longest first.
	const std::size_t num_issues_before_jumps = analysis->issues.size();
	add_jump_issues(
			rubber_band_joins, plate_polygons, network_rubber_band_joins, network_polygons,
			reconstruction_time, analysis->issues);
	analysis->num_jumps = analysis->issues.size() - num_issues_before_jumps;
	analysis->issue_regions.resize(analysis->issues.size(), -1);

	analysis->compute_seconds = timer.elapsed() / 1000.0;

	return analysis;
}


GPlatesAppLogic::TopologyHealthProvider::TopologyHealthProvider() :
	d_impl(new Impl())
{
}


GPlatesAppLogic::TopologyHealthProvider::~TopologyHealthProvider()
{
}


QString
GPlatesAppLogic::TopologyHealthProvider::name() const
{
	return "Topology";
}


std::shared_ptr<const GPlatesAppLogic::TopologyHealthProvider::Analysis>
GPlatesAppLogic::TopologyHealthProvider::analyse(
		ApplicationState &application_state,
		double reconstruction_time)
{
	d_impl->update_model_state(application_state);

	const long long time_key = get_time_key(reconstruction_time);
	std::map<long long, std::shared_ptr<const Analysis> >::const_iterator cached = d_impl->cache.find(time_key);
	if (cached != d_impl->cache.end())
	{
		return cached->second;
	}

	QElapsedTimer timer;
	timer.start();
	const std::shared_ptr<Analysis> analysis = std::make_shared<Analysis>(
			*analyse_resolved(d_impl->resolve(reconstruction_time), reconstruction_time, d_impl->grid_spacing));
	analysis->compute_seconds = timer.elapsed() / 1000.0;  // Including the resolving.

	d_impl->cache[time_key] = analysis;
	d_impl->cache_order.push_back(time_key);
	while (d_impl->cache_order.size() > MAX_CACHED_TIMES)
	{
		d_impl->cache.erase(d_impl->cache_order.front());
		d_impl->cache_order.pop_front();
	}

	return analysis;
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::TopologyHealthProvider::collect_issues(
		ApplicationState &application_state,
		double reconstruction_time)
{
	return analyse(application_state, reconstruction_time)->issues;
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::TopologyHealthProvider::collect_issues_over_time_range(
		ApplicationState &application_state,
		double begin_time,
		double end_time,
		double time_step)
{
	std::vector<ModelIssue> issues;

	// Events are processed between times, so guard against a nested scan.
	if (d_impl->scanning)
	{
		return issues;
	}
	struct ScanningGuard
	{
		explicit ScanningGuard(bool &scanning_) : scanning(scanning_) { scanning = true; }
		~ScanningGuard() { scanning = false; }
		bool &scanning;
	} scanning_guard(d_impl->scanning);

	time_step = std::fabs(time_step);
	if (time_step < 1.0e-6)
	{
		time_step = (std::max)(std::fabs(end_time - begin_time), 1.0);
	}
	const double direction = end_time >= begin_time ? 1.0 : -1.0;
	const int num_steps = static_cast<int>(std::floor(std::fabs(end_time - begin_time) / time_step + 1.0e-6));

	// The window stays usable during a long scan (events are processed between times). If the
	// model (or the grid) changes meanwhile, the times already done are stale: start again.
	const unsigned int MAX_RESTARTS = 3;
	unsigned int num_restarts = 0;
	d_impl->update_model_state(application_state);
	unsigned int generation = d_impl->cache_generation;

	for (int step = 0; step <= num_steps; ++step)
	{
		const double time = begin_time + direction * step * time_step;
		const std::shared_ptr<const Analysis> analysis = analyse(application_state, time);
		issues.insert(issues.end(), analysis->issues.begin(), analysis->issues.end());

		if (num_steps > 0)
		{
			QCoreApplication::processEvents();

			d_impl->update_model_state(application_state);
			if (d_impl->cache_generation != generation)
			{
				issues.clear();
				if (++num_restarts > MAX_RESTARTS)
				{
					qWarning() << "Topology health: the model kept changing during the time-range scan; scan abandoned.";
					break;
				}
				generation = d_impl->cache_generation;
				step = -1;  // start again
			}
		}
	}

	// The layer proxies cache one time each, so resolve the current time again so that
	// whatever asks them next for the current time does not have to.
	if (num_steps > 0)
	{
		d_impl->update_model_state(application_state);
		d_impl->resolve_in_layer_proxies(application_state.get_current_reconstruction_time());
	}

	return issues;
}


void
GPlatesAppLogic::TopologyHealthProvider::set_grid_spacing(
		double degrees)
{
	// Must divide 180 evenly (and be sensible).
	if (degrees < 0.1 || degrees > 10.0 ||
		std::fabs(180.0 / degrees - std::round(180.0 / degrees)) > 1.0e-6)
	{
		return;
	}
	if (std::fabs(degrees - d_impl->grid_spacing) < 1.0e-9)
	{
		return;
	}

	d_impl->grid_spacing = degrees;
	d_impl->clear_cache();

	ModelIssueRegistry::instance().invalidate_issues();
}


double
GPlatesAppLogic::TopologyHealthProvider::get_grid_spacing() const
{
	return d_impl->grid_spacing;
}
