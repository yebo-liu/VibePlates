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
#include <map>
#include <memory>
#include <tuple>
#include <utility>

#include "CrustOwnership.h"

#include "ReconstructionTree.h"
#include "ReconstructionTreeCreator.h"
#include "ResolvedTriangulationNetwork.h"

#include "maths/FiniteRotation.h"
#include "maths/MathsUtils.h"
#include "maths/SmallCircleBounds.h"
#include "maths/UnitVector3D.h"
#include "maths/Vector3D.h"

#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/XsString.h"

#include "utils/Earth.h"
#include "utils/UnicodeStringUtils.h"


namespace
{
	const double EARTH_RADIUS_KMS = GPlatesUtils::Earth::MEAN_RADIUS_KMS;  // as own.py (6371 km)

	//! The two 1-Myr stages around the time (t+1 -> t, t-1 -> t), as in own.py.
	const double STAGE_TIME = 1.0;


	QString
	get_feature_id_string(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}
		return GPlatesUtils::make_qstring_from_icu_string(feature->feature_id().get());
	}


	QString
	get_feature_name(
			const GPlatesModel::FeatureHandle::weak_ref &feature)
	{
		if (!feature.is_valid())
		{
			return QString();
		}
		boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(
						feature, GPlatesModel::PropertyName::create_gml("name"));
		return name ? name.get()->get_value().get().qstring() : QString();
	}


	/**
	 * A global equal-area (Fibonacci) lattice, ordered by decreasing z (latitude), so the points in
	 * a band of latitude are a contiguous range.
	 */
	class GlobalLattice
	{
	public:

		explicit
		GlobalLattice(
				unsigned int num_points)
		{
			static const double GOLDEN_ANGLE = GPlatesMaths::PI * (3.0 - std::sqrt(5.0));

			d_points.reserve(num_points);
			for (unsigned int i = 0; i < num_points; ++i)
			{
				const double z = 1.0 - (2.0 * i + 1.0) / num_points;
				const double s = std::sqrt((std::max)(0.0, 1.0 - z * z));
				const double phi = i * GOLDEN_ANGLE;
				d_points.push_back(GPlatesMaths::UnitVector3D(s * std::cos(phi), s * std::sin(phi), z));
			}
		}

		const std::vector<GPlatesMaths::UnitVector3D> &
		points() const
		{
			return d_points;
		}

		/**
		 * The index range [begin, end) of the points with z in [z_min, z_max].
		 */
		std::pair<std::size_t, std::size_t>
		get_band(
				double z_min,
				double z_max) const
		{
			const double n = static_cast<double>(d_points.size());
			// z_i = 1 - (2i + 1) / n  <=>  i = ((1 - z) n - 1) / 2.
			const double first = std::ceil(((1.0 - z_max) * n - 1.0) / 2.0);
			const double last = std::floor(((1.0 - z_min) * n - 1.0) / 2.0);
			const std::size_t begin = static_cast<std::size_t>((std::max)(0.0, first));
			const std::size_t end = static_cast<std::size_t>((std::max)(0.0, (std::min)(n, last + 1.0)));
			return std::make_pair(begin, (std::max)(begin, end));
		}

	private:
		std::vector<GPlatesMaths::UnitVector3D> d_points;
	};


	const GlobalLattice &
	get_global_lattice(
			unsigned int num_points)
	{
		static std::unique_ptr<GlobalLattice> lattice;
		if (!lattice || lattice->points().size() != num_points)
		{
			lattice.reset(new GlobalLattice(num_points));
		}
		return *lattice;
	}


	/**
	 * Rotations of plates at t, t+1 and t-1 (from a reconstruction tree creator), cached per plate.
	 */
	class PlateStages
	{
	public:

		explicit
		PlateStages(
				const double &reconstruction_time) :
			d_reconstruction_time(reconstruction_time)
		{  }

		/**
		 * The two stage rotations (t+1 -> t and t-1 -> t) of @a plate_id that move a position at time t
		 * to its position at t+1 and t-1 (none where a rotation is missing or t-1 < 0).
		 */
		const std::pair<boost::optional<GPlatesMaths::FiniteRotation>, boost::optional<GPlatesMaths::FiniteRotation>> &
		get_stages(
				GPlatesModel::integer_plate_id_type plate_id,
				const GPlatesAppLogic::ReconstructionTreeCreator &tree_creator)
		{
			auto iter = d_stages.find(plate_id);
			if (iter != d_stages.end())
			{
				return iter->second;
			}

			std::pair<boost::optional<GPlatesMaths::FiniteRotation>, boost::optional<GPlatesMaths::FiniteRotation>> stages;

			const boost::optional<GPlatesMaths::FiniteRotation> rotation_at_t =
					tree_creator.get_reconstruction_tree(d_reconstruction_time)
							->get_composed_absolute_rotation_or_none(plate_id);
			if (rotation_at_t)
			{
				const GPlatesMaths::FiniteRotation reverse_at_t = GPlatesMaths::get_reverse(rotation_at_t.get());

				const boost::optional<GPlatesMaths::FiniteRotation> rotation_older =
						tree_creator.get_reconstruction_tree(d_reconstruction_time + STAGE_TIME)
								->get_composed_absolute_rotation_or_none(plate_id);
				if (rotation_older)
				{
					stages.first = GPlatesMaths::compose(rotation_older.get(), reverse_at_t);
				}

				if (d_reconstruction_time - STAGE_TIME >= 0.0)
				{
					const boost::optional<GPlatesMaths::FiniteRotation> rotation_younger =
							tree_creator.get_reconstruction_tree(d_reconstruction_time - STAGE_TIME)
									->get_composed_absolute_rotation_or_none(plate_id);
					if (rotation_younger)
					{
						stages.second = GPlatesMaths::compose(rotation_younger.get(), reverse_at_t);
					}
				}
			}

			return d_stages.insert(std::make_pair(plate_id, stages)).first->second;
		}

	private:
		double d_reconstruction_time;
		std::map<GPlatesModel::integer_plate_id_type,
				std::pair<boost::optional<GPlatesMaths::FiniteRotation>, boost::optional<GPlatesMaths::FiniteRotation>>> d_stages;
	};


	/**
	 * Rate (cm/yr) at which @a point moves apart when carried by the crust plate vs the host plate:
	 * the smaller over the two stages (only one if the other is missing), or none.
	 */
	boost::optional<double>
	get_relative_rate(
			const GPlatesMaths::UnitVector3D &point,
			const std::pair<boost::optional<GPlatesMaths::FiniteRotation>, boost::optional<GPlatesMaths::FiniteRotation>> &crust_stages,
			const std::pair<boost::optional<GPlatesMaths::FiniteRotation>, boost::optional<GPlatesMaths::FiniteRotation>> &host_stages)
	{
		boost::optional<double> rate;

		const boost::optional<GPlatesMaths::FiniteRotation> *crust[2] = { &crust_stages.first, &crust_stages.second };
		const boost::optional<GPlatesMaths::FiniteRotation> *host[2] = { &host_stages.first, &host_stages.second };
		for (int stage = 0; stage < 2; ++stage)
		{
			if (!*crust[stage] || !*host[stage])
			{
				continue;
			}

			const GPlatesMaths::Vector3D separation =
					GPlatesMaths::Vector3D(crust[stage]->get() * point) -
					GPlatesMaths::Vector3D(host[stage]->get() * point);
			// Chord (unit sphere) -> km per stage -> km/Myr -> cm/yr (1 km/Myr = 0.1 cm/yr).
			const double stage_rate = separation.magnitude().dval() * EARTH_RADIUS_KMS / STAGE_TIME * 0.1;

			if (!rate || stage_rate < rate.get())
			{
				rate = stage_rate;
			}
		}

		return rate;
	}


	/**
	 * A plate (or network) polygon with its bounding small circle, for quick point tests.
	 */
	struct BoundedPolygon
	{
		BoundedPolygon(
				const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type &polygon_) :
			polygon(polygon_),
			bounds(polygon_->get_bounding_small_circle()),
			outside_bounds_is_outside(polygon_->is_outside_bounding_small_circle_outside_polygon(bounds))
		{  }

		bool
		contains(
				const GPlatesMaths::PointOnSphere &point) const
		{
			if (outside_bounds_is_outside &&
				bounds.test(point) == GPlatesMaths::BoundingSmallCircle::OUTSIDE_BOUNDS)
			{
				return false;
			}
			return polygon->is_point_in_polygon(
					point,
					GPlatesMaths::PolygonOnSphere::HIGH_SPEED_HIGH_SETUP_HIGH_MEMORY_USAGE);
		}

		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type polygon;
		GPlatesMaths::BoundingSmallCircle bounds;
		bool outside_bounds_is_outside;
	};
}


namespace
{
	/**
	 * The samples of the crust polygons with one name (or feature) and plate ID. Each sample is
	 * weighted by the area (km^2) it represents.
	 */
	struct CrustGroup
	{
		struct WrongHost
		{
			double area = 0.0;
			double rate_area_sum = 0.0;
			GPlatesMaths::Vector3D position_sum;
			unsigned int plate_index = 0;
		};

		explicit
		CrustGroup(
				const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type &polygon) :
			largest_polygon(polygon)
		{  }

		GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type largest_polygon;
		double largest_polygon_area = 0.0;
		GPlatesModel::FeatureHandle::weak_ref largest_polygon_feature;
		unsigned int num_polygons = 0;
		unsigned int num_samples = 0;

		double area = 0.0;
		double sampled_area = 0.0;
		double gap_area = 0.0;
		double overlap_area = 0.0;
		double wrong_area = 0.0;
		std::map<GPlatesModel::integer_plate_id_type, WrongHost> wrong_hosts;
	};
}


std::vector<GPlatesAppLogic::CrustOwnershipProblem>
GPlatesAppLogic::check_crust_ownership(
		const std::vector<std::vector<ReconstructedFeatureGeometry::non_null_ptr_type>> &crust_layers,
		const std::vector<ResolvedTopologicalBoundary::non_null_ptr_to_const_type> &plates,
		const std::vector<ResolvedTopologicalNetwork::non_null_ptr_to_const_type> &networks,
		const double &reconstruction_time,
		const CrustOwnershipSettings &settings)
{
	std::vector<CrustOwnershipProblem> problems;

	if (plates.empty() || !(settings.sample_cell_area_km2 > 0.0))
	{
		return problems;
	}

	std::vector<BoundedPolygon> plate_polygons;
	plate_polygons.reserve(plates.size());
	for (const ResolvedTopologicalBoundary::non_null_ptr_to_const_type &plate : plates)
	{
		plate_polygons.push_back(BoundedPolygon(plate->resolved_topology_boundary()));
	}

	std::vector<BoundedPolygon> network_polygons;
	network_polygons.reserve(networks.size());
	for (const ResolvedTopologicalNetwork::non_null_ptr_to_const_type &network : networks)
	{
		network_polygons.push_back(BoundedPolygon(network->boundary_polygon()));
	}

	const double earth_area_km2 = 4.0 * GPlatesMaths::PI * EARTH_RADIUS_KMS * EARTH_RADIUS_KMS;
	const unsigned int num_lattice_points = static_cast<unsigned int>(
			(std::min)(4.0e6, (std::max)(1000.0, std::ceil(earth_area_km2 / settings.sample_cell_area_km2))));
	const GlobalLattice &lattice = get_global_lattice(num_lattice_points);
	const std::vector<GPlatesMaths::UnitVector3D> &lattice_points = lattice.points();

	PlateStages crust_plate_stages(reconstruction_time);
	PlateStages host_plate_stages(reconstruction_time);

	// Crust polygons of a layer with the same name (or, unnamed, feature) and plate ID are reported
	// together.
	typedef std::tuple<unsigned int, QString, GPlatesModel::integer_plate_id_type> group_key_type;
	std::map<group_key_type, CrustGroup> groups;

	std::vector<GPlatesMaths::UnitVector3D> samples;
	std::vector<unsigned int> hosts;

	for (unsigned int crust_layer_index = 0; crust_layer_index < crust_layers.size(); ++crust_layer_index)
	{
		for (const ReconstructedFeatureGeometry::non_null_ptr_type &crust_rfg : crust_layers[crust_layer_index])
		{
			const boost::optional<GPlatesModel::integer_plate_id_type> crust_plate_id = crust_rfg->reconstruction_plate_id();
			if (!crust_plate_id || crust_plate_id.get() == 0)
			{
				continue;  // Not assigned to a plate.
			}

			const GPlatesMaths::PolygonOnSphere *crust_polygon_ptr =
					dynamic_cast<const GPlatesMaths::PolygonOnSphere *>(crust_rfg->reconstructed_geometry().get());
			if (crust_polygon_ptr == NULL)
			{
				continue;
			}
			const GPlatesMaths::PolygonOnSphere::non_null_ptr_to_const_type crust_polygon =
					GPlatesUtils::get_non_null_pointer(crust_polygon_ptr);

			const double crust_area_km2 = crust_polygon->get_area().dval() * EARTH_RADIUS_KMS * EARTH_RADIUS_KMS;
			if (!(crust_area_km2 > 0.0))
			{
				continue;
			}

			// Samples: the lattice points inside the polygon. Only the points in the latitude band of
			// the polygon's bounding circle are tested (all of them if the polygon's interior reaches
			// outside its bounding circle, which happens only for very large polygons).
			samples.clear();
			const GPlatesMaths::BoundingSmallCircle &bounds = crust_polygon->get_bounding_small_circle();
			const bool outside_bounds_is_outside = crust_polygon->is_outside_bounding_small_circle_outside_polygon(bounds);
			std::pair<std::size_t, std::size_t> band(0, lattice_points.size());
			if (outside_bounds_is_outside)
			{
				const double centre_latitude = std::asin((std::max)(-1.0, (std::min)(1.0, bounds.get_centre().z().dval())));
				const double radius = std::acos((std::max)(-1.0, (std::min)(1.0,
						bounds.get_angular_extent().get_cosine().dval())));
				const double z_min = (centre_latitude - radius <= -GPlatesMaths::HALF_PI)
						? -1.0 : std::sin(centre_latitude - radius);
				const double z_max = (centre_latitude + radius >= GPlatesMaths::HALF_PI)
						? 1.0 : std::sin(centre_latitude + radius);
				band = lattice.get_band(z_min, z_max);
			}
			const double bounds_cosine = bounds.get_angular_extent().get_cosine().dval();
			for (std::size_t index = band.first; index < band.second; ++index)
			{
				const GPlatesMaths::UnitVector3D &lattice_point = lattice_points[index];
				if (outside_bounds_is_outside &&
					dot(lattice_point, bounds.get_centre()).dval() < bounds_cosine)
				{
					continue;
				}
				if (crust_polygon->is_point_in_polygon(GPlatesMaths::PointOnSphere(lattice_point)))
				{
					samples.push_back(lattice_point);
				}
			}
			if (samples.empty())
			{
				// Smaller than a lattice cell (or a sliver between lattice points).
				samples.push_back(crust_polygon->get_interior_centroid());
			}
			const double sample_area = crust_area_km2 / samples.size();

			const GPlatesModel::FeatureHandle::weak_ref crust_feature = crust_rfg->get_feature_ref();
			const QString crust_feature_name = get_feature_name(crust_feature);
			const QString group_name = crust_feature_name.isEmpty()
					? get_feature_id_string(crust_feature)
					: crust_feature_name;
			CrustGroup &group = groups.insert(std::make_pair(
					group_key_type(crust_layer_index, group_name, crust_plate_id.get()),
					CrustGroup(crust_polygon))).first->second;
			++group.num_polygons;
			group.num_samples += samples.size();
			group.area += crust_area_km2;
			if (crust_area_km2 > group.largest_polygon_area)
			{
				group.largest_polygon = crust_polygon;
				group.largest_polygon_area = crust_area_km2;
				group.largest_polygon_feature = crust_feature;
			}

			const auto &crust_stages =
					crust_plate_stages.get_stages(crust_plate_id.get(), crust_rfg->get_reconstruction_tree_creator());

			// Classify each sample by its host.
			for (const GPlatesMaths::UnitVector3D &sample : samples)
			{
				const GPlatesMaths::PointOnSphere point(sample);

				// Crust in a deforming network need not move rigidly with the plate polygon below it.
				bool in_network = false;
				for (const BoundedPolygon &network_polygon : network_polygons)
				{
					if (network_polygon.contains(point))
					{
						in_network = true;
						break;
					}
				}
				if (in_network)
				{
					continue;
				}
				group.sampled_area += sample_area;

				hosts.clear();
				for (unsigned int plate_index = 0; plate_index < plate_polygons.size(); ++plate_index)
				{
					if (plate_polygons[plate_index].contains(point))
					{
						hosts.push_back(plate_index);
						if (hosts.size() > 1)
						{
							break;
						}
					}
				}
				if (hosts.empty())
				{
					group.gap_area += sample_area;
					continue;
				}
				if (hosts.size() > 1)
				{
					group.overlap_area += sample_area;
					continue;
				}

				const ResolvedTopologicalBoundary &host = *plates[hosts.front()];
				const boost::optional<GPlatesModel::integer_plate_id_type> host_plate_id = host.plate_id();
				if (!host_plate_id || host_plate_id.get() == crust_plate_id.get())
				{
					continue;
				}

				const auto &host_stages =
						host_plate_stages.get_stages(host_plate_id.get(), host.get_reconstruction_tree_creator());
				const boost::optional<double> rate = get_relative_rate(sample, crust_stages, host_stages);
				if (!rate || !(rate.get() > settings.rate_threshold_cm_per_yr))
				{
					continue;  // Moves with the crust (or no rotation to tell).
				}

				group.wrong_area += sample_area;
				CrustGroup::WrongHost &wrong_host = group.wrong_hosts[host_plate_id.get()];
				wrong_host.area += sample_area;
				wrong_host.rate_area_sum += rate.get() * sample_area;
				wrong_host.position_sum = wrong_host.position_sum + sample_area * GPlatesMaths::Vector3D(sample);
				wrong_host.plate_index = hosts.front();
			}
		}
	}

	for (const auto &group_entry : groups)
	{
		const CrustGroup &group = group_entry.second;
		if (!(group.wrong_area > 0.0) || !(group.area > 0.0))
		{
			continue;
		}

		const double wrong_fraction = group.wrong_area / group.area;
		if (wrong_fraction < settings.min_wrong_fraction &&
			group.wrong_area < settings.min_wrong_area_km2)
		{
			continue;
		}

		// The main wrong host.
		auto main_wrong_host = group.wrong_hosts.begin();
		for (auto iter = group.wrong_hosts.begin(); iter != group.wrong_hosts.end(); ++iter)
		{
			if (iter->second.area > main_wrong_host->second.area)
			{
				main_wrong_host = iter;
			}
		}
		const CrustGroup::WrongHost &wrong_host = main_wrong_host->second;

		CrustOwnershipProblem problem(group.largest_polygon);
		problem.feature_id = get_feature_id_string(group.largest_polygon_feature);
		problem.feature_name = get_feature_name(group.largest_polygon_feature);
		problem.num_polygons = group.num_polygons;
		problem.crust_layer_index = std::get<0>(group_entry.first);
		problem.crust_plate_id = std::get<2>(group_entry.first);
		problem.host_plate_id = main_wrong_host->first;
		const GPlatesModel::FeatureHandle::weak_ref host_feature = plates[wrong_host.plate_index]->get_feature_ref();
		problem.host_feature_id = get_feature_id_string(host_feature);
		problem.host_feature_name = get_feature_name(host_feature);
		problem.wrong_fraction = wrong_fraction;
		problem.host_fraction = wrong_host.area / group.area;
		problem.gap_fraction = group.gap_area / group.area;
		problem.overlap_fraction = group.overlap_area / group.area;
		problem.crust_area_km2 = group.area;
		problem.wrong_area_km2 = group.wrong_area;
		problem.mean_rate_cm_per_yr = wrong_host.rate_area_sum / wrong_host.area;
		problem.location = wrong_host.position_sum.is_zero_magnitude()
				? GPlatesMaths::PointOnSphere(group.largest_polygon->get_interior_centroid())
				: GPlatesMaths::PointOnSphere(wrong_host.position_sum.get_normalisation());
		problem.num_samples = group.num_samples;

		problems.push_back(problem);
	}

	std::sort(
			problems.begin(),
			problems.end(),
			[](const CrustOwnershipProblem &a, const CrustOwnershipProblem &b)
			{
				return a.wrong_area_km2 > b.wrong_area_km2;
			});

	return problems;
}
