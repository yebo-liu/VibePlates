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
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>
#include <boost/optional.hpp>
#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include "RotationHealth.h"

#include "ReconstructionFeatureProperties.h"
#include "ReconstructionGraph.h"
#include "ReconstructionTree.h"
#include "ReconstructionTreeCreator.h"
#include "StageRotationRates.h"

#include "maths/FiniteRotation.h"
#include "maths/LatLonPoint.h"
#include "maths/MathsUtils.h"
#include "maths/MultiPointOnSphere.h"
#include "maths/PointOnSphere.h"
#include "maths/PolygonOnSphere.h"
#include "maths/PolylineOnSphere.h"
#include "maths/UnitQuaternion3D.h"
#include "maths/Vector3D.h"

#include "model/FeatureCollectionHandle.h"
#include "model/FeatureHandle.h"
#include "model/FeatureType.h"
#include "model/FeatureVisitor.h"
#include "model/PropertyName.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlLineString.h"
#include "property-values/GmlMultiPoint.h"
#include "property-values/GmlOrientableCurve.h"
#include "property-values/GmlPoint.h"
#include "property-values/GmlPolygon.h"
#include "property-values/GmlTimeInstant.h"
#include "property-values/GpmlFiniteRotation.h"
#include "property-values/GpmlIrregularSampling.h"
#include "property-values/GpmlPlateId.h"
#include "property-values/GpmlTimeSample.h"
#include "property-values/XsString.h"

#include "utils/UnicodeStringUtils.h"


namespace
{
	using GPlatesModel::integer_plate_id_type;
	using GPlatesAppLogic::ModelIssue;

	//! The Problems panel's filter key (not translated).
	const char *const CATEGORY = "Rotation";

	const double INFINITE_TIME = std::numeric_limits<double>::infinity();

	//! Times closer than this (Myr) are the same time (as in the PLATES rotation reader).
	const double SAME_TIME = GPlatesMaths::GEO_TIMES_EPSILON;

	//! Gaps shorter than this (Myr) between pieces of time ranges are ignored.
	const double MIN_GAP_MYR = 1e-3;

	/**
	 * Features count as drawn on both sides of a crossover if they exist this long (Myr) before
	 * and after it (the user's rule: never probe exactly at a hand-off).
	 */
	const double CROSSOVER_PROBE_MYR = 0.1;

	/**
	 * When a fixed plate's rotation path at the crossover time goes through the moving plate (two
	 * plates that swap at the same time, e.g. India and the Central Indian Basin), its rotation is
	 * taken this much to the side of the crossover where it is used.
	 */
	const double CROSSOVER_SIDE_MYR = 1e-4;

	//! The PLATES convention for a commented-out pole (moving plate 999).
	const integer_plate_id_type COMMENT_PLATE_ID = 999;


	bool
	same_time(
			double t1,
			double t2)
	{
		return std::fabs(t1 - t2) <= SAME_TIME;
	}


	QString
	format_time(
			double time)
	{
		if (std::isinf(time))
		{
			return time > 0 ? QObject::tr("distant past") : QObject::tr("distant future");
		}
		return QString::number(time, 'g', 7);
	}


	QString
	format_time_range(
			double young,
			double old)
	{
		return QString("%1–%2").arg(format_time(young), format_time(old));
	}


	//! "1 feature", "2 features".
	QString
	count_features_text(
			unsigned int count)
	{
		return (count == 1) ? QObject::tr("1 feature") : QObject::tr("%1 features").arg(count);
	}


	QString
	format_degrees(
			double degrees)
	{
		return QString::number(degrees, 'f', degrees < 1.0 ? 2 : 1);
	}


	/**
	 * The angle (0-180 degrees) of the rotation that takes @a q1 to @a q2.
	 */
	double
	angle_between_degrees(
			const GPlatesMaths::UnitQuaternion3D &q1,
			const GPlatesMaths::UnitQuaternion3D &q2)
	{
		double cos_half_angle = std::fabs(GPlatesMaths::dot(q1, q2).dval());
		if (cos_half_angle > 1.0)
		{
			cos_half_angle = 1.0;
		}
		return GPlatesMaths::convert_rad_to_deg(2.0 * std::acos(cos_half_angle));
	}


	/**
	 * Euler pole (latitude, longitude) and angle (degrees) of @a rotation, (90, 0, 0) for the identity.
	 */
	void
	get_pole_and_angle(
			const GPlatesMaths::FiniteRotation &rotation,
			double &latitude,
			double &longitude,
			double &angle_degrees)
	{
		const GPlatesMaths::UnitQuaternion3D &quat = rotation.unit_quat();
		if (GPlatesMaths::represents_identity_rotation(quat))
		{
			latitude = 90;
			longitude = 0;
			angle_degrees = 0;
			return;
		}

		const GPlatesMaths::UnitQuaternion3D::RotationParams params =
				quat.get_rotation_params(rotation.axis_hint());
		const GPlatesMaths::LatLonPoint pole =
				GPlatesMaths::make_lat_lon_point(GPlatesMaths::PointOnSphere(params.axis));
		latitude = pole.latitude();
		longitude = pole.longitude();
		angle_degrees = GPlatesMaths::convert_rad_to_deg(params.angle).dval();
	}


	void
	set_location(
			ModelIssue &issue,
			const GPlatesMaths::UnitVector3D &position)
	{
		const GPlatesMaths::LatLonPoint lat_lon =
				GPlatesMaths::make_lat_lon_point(GPlatesMaths::PointOnSphere(position));
		issue.lat = lat_lon.latitude();
		issue.lon = lat_lon.longitude();
	}


	ModelIssue
	make_issue(
			ModelIssue::Severity severity,
			const QString &title,
			const QString &detail)
	{
		ModelIssue issue;
		issue.severity = severity;
		issue.category = CATEGORY;
		issue.title = title;
		issue.detail = detail;
		return issue;
	}


	/**
	 * A set of disjoint closed time ranges [young, old] (Ma), sorted young to old.
	 */
	class IntervalSet
	{
	public:

		typedef std::pair<double, double> interval_type;

		void
		add(
				double young,
				double old)
		{
			if (old < young)
			{
				return;
			}
			d_intervals.push_back(interval_type(young, old));
			normalise();
		}

		void
		add(
				const IntervalSet &other)
		{
			d_intervals.insert(d_intervals.end(), other.d_intervals.begin(), other.d_intervals.end());
			normalise();
		}

		bool
		empty() const
		{
			return d_intervals.empty();
		}

		bool
		contains(
				double time) const
		{
			for (const interval_type &interval : d_intervals)
			{
				if (time >= interval.first - SAME_TIME && time <= interval.second + SAME_TIME)
				{
					return true;
				}
			}
			return false;
		}

		//! Whether every interval of @a other lies inside one of ours.
		bool
		contains(
				const IntervalSet &other) const
		{
			for (const interval_type &other_interval : other.d_intervals)
			{
				bool inside = false;
				for (const interval_type &interval : d_intervals)
				{
					if (other_interval.first >= interval.first - SAME_TIME &&
						other_interval.second <= interval.second + SAME_TIME)
					{
						inside = true;
						break;
					}
				}
				if (!inside)
				{
					return false;
				}
			}
			return true;
		}

		IntervalSet
		intersected(
				double young,
				double old) const
		{
			IntervalSet result;
			for (const interval_type &interval : d_intervals)
			{
				const double lo = (std::max)(interval.first, young);
				const double hi = (std::min)(interval.second, old);
				if (lo <= hi)
				{
					result.d_intervals.push_back(interval_type(lo, hi));
				}
			}
			return result;
		}

		//! The parts of us not in @a other, ignoring pieces shorter than @a MIN_GAP_MYR.
		IntervalSet
		minus(
				const IntervalSet &other) const
		{
			IntervalSet result;
			for (const interval_type &interval : d_intervals)
			{
				double lo = interval.first;
				for (const interval_type &cut : other.d_intervals)
				{
					if (cut.second < lo || cut.first > interval.second)
					{
						continue;
					}
					if (cut.first - lo > MIN_GAP_MYR)
					{
						result.d_intervals.push_back(interval_type(lo, cut.first));
					}
					lo = (std::max)(lo, cut.second);
				}
				if (interval.second - lo > MIN_GAP_MYR)
				{
					result.d_intervals.push_back(interval_type(lo, interval.second));
				}
			}
			return result;
		}

		double
		total_length() const
		{
			double length = 0;
			for (const interval_type &interval : d_intervals)
			{
				length += interval.second - interval.first;
			}
			return length;
		}

		const std::vector<interval_type> &
		intervals() const
		{
			return d_intervals;
		}

	private:

		void
		normalise()
		{
			std::sort(d_intervals.begin(), d_intervals.end());
			std::vector<interval_type> merged;
			for (const interval_type &interval : d_intervals)
			{
				if (!merged.empty() && interval.first <= merged.back().second + SAME_TIME)
				{
					merged.back().second = (std::max)(merged.back().second, interval.second);
				}
				else
				{
					merged.push_back(interval);
				}
			}
			d_intervals.swap(merged);
		}

		std::vector<interval_type> d_intervals;
	};


	QString
	format_intervals(
			const IntervalSet &intervals,
			unsigned int max_listed,
			bool with_unit = true)
	{
		QStringList ranges;
		const std::vector<IntervalSet::interval_type> &list = intervals.intervals();
		for (unsigned int n = 0; n < list.size() && n < max_listed; ++n)
		{
			ranges.push_back(format_time_range(list[n].first, list[n].second));
		}
		QString text = ranges.join(", ");
		if (with_unit)
		{
			text += QObject::tr(" Ma");
		}
		if (list.size() > max_listed)
		{
			text += QObject::tr(" (+%1 more)").arg(list.size() - max_listed);
		}
		return text;
	}


	//
	// Rotation sequences (total reconstruction sequence features) as loaded.
	//

	struct Sample
	{
		double time;
		bool enabled;
		GPlatesMaths::FiniteRotation rotation;
		QString description;
	};


	struct Sequence
	{
		integer_plate_id_type moving_plate_id;
		integer_plate_id_type fixed_plate_id;
		std::vector<Sample> samples;  // in feature order
		std::vector<std::size_t> enabled;  // indices of the enabled samples, in feature order
		std::size_t file_index;

		//! A sequence needs two enabled poles to be used (see ReconstructionGraphPopulator).
		bool
		is_used() const
		{
			return enabled.size() >= 2;
		}

		const Sample &
		youngest() const
		{
			return samples[enabled.front()];
		}

		const Sample &
		oldest() const
		{
			return samples[enabled.back()];
		}
	};


	/**
	 * Reads the total reconstruction sequences (all samples, enabled or not) of a feature collection.
	 */
	class SequenceReader :
			public GPlatesModel::ConstFeatureVisitor
	{
	public:

		SequenceReader(
				std::vector<Sequence> &sequences,
				std::size_t file_index) :
			d_sequences(sequences),
			d_file_index(file_index)
		{  }

	protected:

		bool
		initialise_pre_feature_properties(
				feature_handle_type &feature_handle) override
		{
			d_fixed_plate_id = boost::none;
			d_moving_plate_id = boost::none;
			d_samples.clear();
			d_has_sampling = false;
			return true;
		}

		void
		finalise_post_feature_properties(
				feature_handle_type &feature_handle) override
		{
			if (!d_fixed_plate_id || !d_moving_plate_id || !d_has_sampling)
			{
				return;
			}

			Sequence sequence;
			sequence.moving_plate_id = d_moving_plate_id.get();
			sequence.fixed_plate_id = d_fixed_plate_id.get();
			sequence.samples = d_samples;
			for (std::size_t n = 0; n < sequence.samples.size(); ++n)
			{
				if (sequence.samples[n].enabled)
				{
					sequence.enabled.push_back(n);
				}
			}
			sequence.file_index = d_file_index;
			d_sequences.push_back(sequence);
		}

		void
		visit_gpml_plate_id(
				gpml_plate_id_type &gpml_plate_id) override
		{
			static const GPlatesModel::PropertyName FIXED_REFERENCE_FRAME =
					GPlatesModel::PropertyName::create_gpml("fixedReferenceFrame");
			static const GPlatesModel::PropertyName MOVING_REFERENCE_FRAME =
					GPlatesModel::PropertyName::create_gpml("movingReferenceFrame");

			if (!current_top_level_propname())
			{
				return;
			}
			if (*current_top_level_propname() == FIXED_REFERENCE_FRAME)
			{
				d_fixed_plate_id = gpml_plate_id.get_value();
			}
			else if (*current_top_level_propname() == MOVING_REFERENCE_FRAME)
			{
				d_moving_plate_id = gpml_plate_id.get_value();
			}
		}

		void
		visit_gpml_irregular_sampling(
				gpml_irregular_sampling_type &gpml_irregular_sampling) override
		{
			const GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeSample> &time_samples =
					gpml_irregular_sampling.time_samples();
			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeSample>::const_iterator
					time_sample_iter = time_samples.begin();
			GPlatesModel::RevisionedVector<GPlatesPropertyValues::GpmlTimeSample>::const_iterator
					time_sample_end = time_samples.end();
			for ( ; time_sample_iter != time_sample_end; ++time_sample_iter)
			{
				const GPlatesPropertyValues::GpmlFiniteRotation *finite_rotation =
						dynamic_cast<const GPlatesPropertyValues::GpmlFiniteRotation *>(
								time_sample_iter->value().get());
				if (!finite_rotation)
				{
					continue;
				}

				QString description;
				if (time_sample_iter->description())
				{
					description = GPlatesUtils::make_qstring_from_icu_string(
							time_sample_iter->description().get()->get_value().get());
				}

				const Sample sample = {
						time_sample_iter->valid_time()->get_time_position().value(),
						!time_sample_iter->is_disabled(),
						finite_rotation->get_finite_rotation(),
						description };
				d_samples.push_back(sample);
				d_has_sampling = true;
			}
		}

	private:

		std::vector<Sequence> &d_sequences;
		std::size_t d_file_index;

		boost::optional<integer_plate_id_type> d_fixed_plate_id;
		boost::optional<integer_plate_id_type> d_moving_plate_id;
		std::vector<Sample> d_samples;
		bool d_has_sampling = false;
	};


	//
	// Features that use plate IDs (everything except rotations).
	//

	struct FeatureRecord
	{
		//! Time of appearance (older end, Ma) - infinite if always existed.
		double begin_time;
		//! Time of disappearance (younger end, Ma) - minus infinity if it still exists.
		double end_time;
		//! Present-day centre of its geometry (if it has one).
		boost::optional<GPlatesMaths::UnitVector3D> centre;
		QString feature_id;
		std::size_t file_index;

		bool
		exists_at(
				double time) const
		{
			return time <= begin_time + SAME_TIME && time >= end_time - SAME_TIME;
		}

		//! Whether it exists at some time strictly between @a young and @a old.
		bool
		exists_during(
				double young,
				double old) const
		{
			return begin_time > young + SAME_TIME && end_time < old - SAME_TIME;
		}
	};


	/**
	 * Gathers a feature's plate IDs and valid time (via @a ReconstructionFeatureProperties) and the
	 * centre of its present-day geometry.
	 */
	class FeatureRecordReader :
			public GPlatesAppLogic::ReconstructionFeatureProperties
	{
	public:

		const boost::optional<GPlatesMaths::UnitVector3D>
		get_centre() const
		{
			if (d_num_centres == 0)
			{
				return boost::none;
			}
			const GPlatesMaths::Vector3D sum(d_centre_sum);
			if (sum.magSqrd() <= 0)
			{
				return boost::none;
			}
			return sum.get_normalisation();
		}

		void
		visit_gml_point(
				gml_point_type &gml_point) override
		{
			try
			{
				add_centre(gml_point.get_point().position_vector());
			}
			catch (...)
			{
				// A point with invalid coordinates (eg, imported from a projected file).
			}
		}

		void
		visit_gml_multi_point(
				gml_multi_point_type &gml_multi_point) override
		{
			add_centre(gml_multi_point.get_multipoint()->get_centroid());
		}

		void
		visit_gml_line_string(
				gml_line_string_type &gml_line_string) override
		{
			add_centre(gml_line_string.get_polyline()->get_centroid());
		}

		void
		visit_gml_orientable_curve(
				gml_orientable_curve_type &gml_orientable_curve) override
		{
			gml_orientable_curve.base_curve()->accept_visitor(*this);
		}

		void
		visit_gml_polygon(
				gml_polygon_type &gml_polygon) override
		{
			add_centre(gml_polygon.get_polygon()->get_boundary_centroid());
		}

	protected:

		bool
		initialise_pre_feature_properties(
				const GPlatesModel::FeatureHandle &feature_handle) override
		{
			d_centre_sum = GPlatesMaths::Vector3D();
			d_num_centres = 0;
			return ReconstructionFeatureProperties::initialise_pre_feature_properties(feature_handle);
		}

	private:

		void
		add_centre(
				const GPlatesMaths::UnitVector3D &centre)
		{
			d_centre_sum = d_centre_sum + GPlatesMaths::Vector3D(centre);
			++d_num_centres;
		}

		GPlatesMaths::Vector3D d_centre_sum;
		unsigned int d_num_centres = 0;
	};


	/**
	 * Lines of PLATES4 '.rot' files, by plate pair and pole time (for "file.rot line N" references).
	 */
	typedef std::tuple<std::size_t/*file*/, integer_plate_id_type/*moving*/, integer_plate_id_type/*fixed*/, long long/*time*/>
			rot_line_key_type;

	long long
	rot_line_time_key(
			double time)
	{
		return static_cast<long long>(std::floor(time * 1e4 + 0.5));
	}


	/**
	 * Does all the checks (see @a GPlatesAppLogic::RotationHealth::find_issues).
	 */
	class Checker
	{
	public:

		explicit
		Checker(
				const GPlatesAppLogic::RotationHealth::Input &input) :
			d_input(input),
			d_anchor_plate_id(input.anchor_plate_id)
		{  }

		std::vector<ModelIssue>
		run()
		{
			read_sequences();
			if (d_sequences.empty())
			{
				return get_issues();
			}

			read_features();

			std::vector<GPlatesModel::FeatureCollectionHandle::weak_ref> rotation_feature_collections;
			for (const GPlatesAppLogic::RotationHealth::InputFile &file : d_input.rotation_files)
			{
				rotation_feature_collections.push_back(file.feature_collection);
			}
			d_graph = GPlatesAppLogic::create_reconstruction_graph(
					rotation_feature_collections,
					d_input.extend_total_reconstruction_poles_to_distant_past);

			calculate_coverage();
			calculate_model_range();

			scan_rot_files();
			check_sequences();
			check_crossovers();
			check_rates();
			check_unrotated_plates();

			return get_issues();
		}

	private:

		typedef GPlatesAppLogic::ReconstructionTree::non_null_ptr_to_const_type tree_ptr_type;

		const GPlatesAppLogic::RotationHealth::Input &d_input;
		integer_plate_id_type d_anchor_plate_id;

		std::vector<QString> d_rotation_file_names;
		std::vector<QString> d_feature_file_names;

		std::vector<Sequence> d_sequences;
		std::map<integer_plate_id_type, std::vector<FeatureRecord>> d_features_by_plate;

		//! The used sequences (two or more enabled poles, two different plates) by moving plate...
		std::map<integer_plate_id_type, std::vector<const Sequence *>> d_sequences_by_moving_plate;
		//! ...and by fixed plate.
		std::map<integer_plate_id_type, std::vector<const Sequence *>> d_sequences_by_fixed_plate;

		boost::optional<GPlatesAppLogic::ReconstructionGraph::non_null_ptr_to_const_type> d_graph;
		std::map<double, tree_ptr_type> d_trees;  // a few recent ones (see get_tree)

		//! Times at which each plate has a rotation path to the anchor plate.
		std::map<integer_plate_id_type, IntervalSet> d_coverage;

		//! Oldest finite pole time in the rotation files.
		double d_max_pole_time = 0;

		//! Oldest time the rotation model covers (none: it covers hardly any plate with features).
		boost::optional<double> d_model_range_end;
		bool d_has_used_plates = false;

		std::map<rot_line_key_type, std::vector<int>> d_rot_lines;

		/**
		 * The issues of each check, in the order they are listed (within a severity).
		 */
		enum IssueGroup
		{
			DISCARDED_POLES,
			CROSSOVERS,
			UNROTATED_PLATES,
			SEQUENCES,
			RATES,
			LONG_PATHS,
			NUM_ISSUE_GROUPS
		};
		std::vector<ModelIssue> d_issues[NUM_ISSUE_GROUPS];

		void
		add_issue(
				IssueGroup group,
				const ModelIssue &issue)
		{
			d_issues[group].push_back(issue);
		}

		//! The issues of all groups, the largest first within each group.
		std::vector<ModelIssue>
		get_issues()
		{
			std::vector<ModelIssue> issues;
			for (std::vector<ModelIssue> &group : d_issues)
			{
				std::stable_sort(
						group.begin(),
						group.end(),
						[](const ModelIssue &lhs, const ModelIssue &rhs)
						{
							return lhs.magnitude.get_value_or(0) > rhs.magnitude.get_value_or(0);
						});
				issues.insert(issues.end(), group.begin(), group.end());
			}
			return issues;
		}


		//
		// Reading.
		//

		void
		read_sequences()
		{
			for (std::size_t file_index = 0; file_index < d_input.rotation_files.size(); ++file_index)
			{
				const GPlatesAppLogic::RotationHealth::InputFile &file = d_input.rotation_files[file_index];
				d_rotation_file_names.push_back(QFileInfo(file.file_path).fileName());
				if (!file.feature_collection.is_valid())
				{
					continue;
				}

				SequenceReader reader(d_sequences, file_index);
				GPlatesModel::FeatureCollectionHandle::const_iterator iter = file.feature_collection->begin();
				GPlatesModel::FeatureCollectionHandle::const_iterator end = file.feature_collection->end();
				for ( ; iter != end; ++iter)
				{
					reader.visit_feature(iter);
				}
			}

			for (const Sequence &sequence : d_sequences)
			{
				for (std::size_t n : sequence.enabled)
				{
					const double time = sequence.samples[n].time;
					if (!std::isinf(time) && time > d_max_pole_time)
					{
						d_max_pole_time = time;
					}
				}

				if (sequence.is_used() && sequence.moving_plate_id != sequence.fixed_plate_id)
				{
					d_sequences_by_moving_plate[sequence.moving_plate_id].push_back(&sequence);
					d_sequences_by_fixed_plate[sequence.fixed_plate_id].push_back(&sequence);
				}
			}
		}


		void
		read_features()
		{
			static const GPlatesModel::FeatureType TOTAL_RECONSTRUCTION_SEQUENCE =
					GPlatesModel::FeatureType::create_gpml("TotalReconstructionSequence");
			static const GPlatesModel::FeatureType ABSOLUTE_REFERENCE_FRAME =
					GPlatesModel::FeatureType::create_gpml("AbsoluteReferenceFrame");

			std::set<const GPlatesModel::FeatureCollectionHandle *> visited;

			for (std::size_t file_index = 0; file_index < d_input.feature_files.size(); ++file_index)
			{
				const GPlatesAppLogic::RotationHealth::InputFile &file = d_input.feature_files[file_index];
				d_feature_file_names.push_back(QFileInfo(file.file_path).fileName());
				if (!file.feature_collection.is_valid() ||
					!visited.insert(file.feature_collection.handle_ptr()).second)
				{
					continue;
				}

				GPlatesModel::FeatureCollectionHandle::const_iterator iter = file.feature_collection->begin();
				GPlatesModel::FeatureCollectionHandle::const_iterator end = file.feature_collection->end();
				for ( ; iter != end; ++iter)
				{
					const GPlatesModel::FeatureHandle &feature = **iter;
					if (feature.feature_type() == TOTAL_RECONSTRUCTION_SEQUENCE ||
						feature.feature_type() == ABSOLUTE_REFERENCE_FRAME)
					{
						continue;
					}

					FeatureRecordReader reader;
					reader.visit_feature(iter);

					std::vector<integer_plate_id_type> plate_ids;
					if (reader.get_recon_plate_id())
					{
						plate_ids.push_back(reader.get_recon_plate_id().get());
					}
					// Half-stage rotation features are reconstructed with their left/right plates.
					if (reader.get_reconstruction_method() &&
						GPlatesUtils::make_qstring_from_icu_string(reader.get_reconstruction_method()->get())
								.startsWith("HalfStageRotation"))
					{
						if (reader.get_left_plate_id())
						{
							plate_ids.push_back(reader.get_left_plate_id().get());
						}
						if (reader.get_right_plate_id())
						{
							plate_ids.push_back(reader.get_right_plate_id().get());
						}
					}
					if (plate_ids.empty())
					{
						continue;
					}

					FeatureRecord record;
					record.begin_time = INFINITE_TIME;
					record.end_time = -INFINITE_TIME;
					if (reader.get_time_of_appearance())
					{
						record.begin_time = reader.get_time_of_appearance()->value();
					}
					if (reader.get_time_of_disappearance())
					{
						record.end_time = reader.get_time_of_disappearance()->value();
					}
					record.centre = reader.get_centre();
					record.feature_id = GPlatesUtils::make_qstring_from_icu_string(feature.feature_id().get());
					record.file_index = file_index;

					std::sort(plate_ids.begin(), plate_ids.end());
					plate_ids.erase(std::unique(plate_ids.begin(), plate_ids.end()), plate_ids.end());
					for (integer_plate_id_type plate_id : plate_ids)
					{
						d_features_by_plate[plate_id].push_back(record);
					}
				}
			}
		}


		//
		// Rotation paths.
		//

		tree_ptr_type
		get_tree(
				double time)
		{
			std::map<double, tree_ptr_type>::iterator iter = d_trees.find(time);
			if (iter != d_trees.end())
			{
				return iter->second;
			}

			const tree_ptr_type tree = GPlatesAppLogic::ReconstructionTree::create(
					d_graph.get(), time, d_anchor_plate_id);
			if (d_trees.size() >= 8)
			{
				d_trees.clear();  // a tree of a large model is big, and few are needed twice
			}
			d_trees.insert(std::make_pair(time, tree));
			return tree;
		}


		//! Whether @a sequence is used at @a time (as in a reconstruction tree).
		static
		bool
		is_active(
				const Sequence &sequence,
				double time)
		{
			const double youngest = sequence.youngest().time;
			const double oldest = sequence.oldest().time;
			return (time >= youngest || same_time(time, youngest)) &&
					(time <= oldest || same_time(time, oldest));
		}


		/**
		 * The rotation of @a sequence at @a time (interpolated as in a reconstruction tree).
		 */
		static
		GPlatesMaths::FiniteRotation
		get_relative_rotation(
				const Sequence &sequence,
				double time)
		{
			for (std::size_t n = 1; n < sequence.enabled.size(); ++n)
			{
				const Sample &previous = sequence.samples[sequence.enabled[n - 1]];
				const Sample &current = sequence.samples[sequence.enabled[n]];
				if (time < current.time && !same_time(time, current.time))
				{
					if (same_time(time, previous.time))
					{
						return previous.rotation;
					}
					if (std::isinf(current.time) && current.time > 0)
					{
						return previous.rotation;
					}
					if (std::isinf(previous.time) && previous.time < 0)
					{
						return current.rotation;
					}

					boost::optional<GPlatesMaths::UnitVector3D> axis_hint = previous.rotation.axis_hint();
					if (!axis_hint)
					{
						axis_hint = current.rotation.axis_hint();
					}
					return GPlatesMaths::interpolate(
							previous.rotation, current.rotation,
							previous.time, current.time, time,
							axis_hint);
				}
			}
			return sequence.oldest().rotation;
		}


		/**
		 * The rotations at one time.
		 *
		 * Where every plate on the way has one sequence at that time (almost always) the rotations
		 * follow the sequences directly, which is much faster than a reconstruction tree of all
		 * plates; otherwise (several sequences at once, as at a crossover time) they come from the
		 * reconstruction tree, which picks one of them. Both give the same rotations.
		 */
		class Rotations
		{
		public:

			Rotations(
					Checker &checker,
					double time) :
				d_checker(checker),
				d_time(time),
				d_direct(!checker.d_input.extend_total_reconstruction_poles_to_distant_past)
			{
				if (d_direct)
				{
					build_up_chain();
				}
			}

			double
			get_time() const
			{
				return d_time;
			}

			//! Absolute rotation of @a plate_id, or none if it has no rotation path to the anchor.
			boost::optional<GPlatesMaths::FiniteRotation>
			get_absolute_rotation(
					integer_plate_id_type plate_id)
			{
				Path path;
				if (!find_path(plate_id, path))
				{
					return get_tree().get_composed_absolute_rotation_or_none(plate_id);
				}
				if (!path.chain_index)
				{
					return boost::none;
				}

				GPlatesMaths::FiniteRotation rotation = d_up_chain[path.chain_index.get()].rotation;
				for (auto iter = path.sequences.rbegin(); iter != path.sequences.rend(); ++iter)
				{
					rotation = GPlatesMaths::compose(rotation, get_relative_rotation(**iter, d_time));
				}
				return rotation;
			}

			//! Whether the rotation path from @a plate_id to the anchor goes through @a through_plate_id.
			bool
			path_goes_through(
					integer_plate_id_type plate_id,
					integer_plate_id_type through_plate_id)
			{
				Path path;
				if (!find_path(plate_id, path))
				{
					return tree_path_goes_through(plate_id, through_plate_id);
				}
				if (!path.chain_index)
				{
					return false;
				}

				for (const Sequence *sequence : path.sequences)
				{
					if (sequence->moving_plate_id == through_plate_id ||
						sequence->fixed_plate_id == through_plate_id)
					{
						return true;
					}
				}
				for (std::size_t n = path.chain_index.get(); n > 0; --n)
				{
					if (d_up_chain[n].plate_id == through_plate_id ||
						d_up_chain[n - 1].plate_id == through_plate_id)
					{
						return true;
					}
				}
				return false;
			}

			//! @a plate_id and the plates moving relative to it (directly or not).
			std::vector<integer_plate_id_type>
			get_plates_moving_with(
					integer_plate_id_type plate_id)
			{
				std::vector<integer_plate_id_type> plates(1, plate_id);

				Path path;
				if (!find_path(plate_id, path) || is_in_up_chain(plate_id))
				{
					return tree_plates_moving_with(plate_id);
				}
				if (!path.chain_index)
				{
					return plates;  // not in the tree
				}

				std::set<integer_plate_id_type> visited;
				visited.insert(plate_id);
				std::vector<integer_plate_id_type> stack(1, plate_id);
				while (!stack.empty())
				{
					const integer_plate_id_type fixed_plate_id = stack.back();
					stack.pop_back();

					const auto children_iter = d_checker.d_sequences_by_fixed_plate.find(fixed_plate_id);
					if (children_iter == d_checker.d_sequences_by_fixed_plate.end())
					{
						continue;
					}
					for (const Sequence *child : children_iter->second)
					{
						const integer_plate_id_type moving_plate_id = child->moving_plate_id;
						if (!is_active(*child, d_time) ||
							is_in_up_chain(moving_plate_id) ||
							visited.count(moving_plate_id))
						{
							continue;
						}
						if (get_active_sequences(moving_plate_id).size() != 1)
						{
							return tree_plates_moving_with(plate_id);
						}
						visited.insert(moving_plate_id);
						plates.push_back(moving_plate_id);
						stack.push_back(moving_plate_id);
					}
				}
				return plates;
			}

			//! The reconstruction tree at this time.
			const GPlatesAppLogic::ReconstructionTree &
			get_tree()
			{
				if (!d_tree)
				{
					d_tree = d_checker.get_tree(d_time);
				}
				return *d_tree.get();
			}

		private:

			struct UpLink
			{
				integer_plate_id_type plate_id;
				GPlatesMaths::FiniteRotation rotation;  // absolute
			};

			//! A plate's path to the anchor: its sequences up to a plate of the up chain.
			struct Path
			{
				std::vector<const Sequence *> sequences;
				boost::optional<std::size_t> chain_index;  // none: no path to the anchor
			};

			Checker &d_checker;
			double d_time;
			bool d_direct;

			/**
			 * The anchor plate and the plates above it (it moves relative to the next, and so on),
			 * which a reconstruction tree reaches first.
			 */
			std::vector<UpLink> d_up_chain;

			boost::optional<tree_ptr_type> d_tree;

			//! The used sequences moving @a plate_id at this time.
			std::vector<const Sequence *>
			get_active_sequences(
					integer_plate_id_type plate_id) const
			{
				std::vector<const Sequence *> active;
				const auto iter = d_checker.d_sequences_by_moving_plate.find(plate_id);
				if (iter != d_checker.d_sequences_by_moving_plate.end())
				{
					for (const Sequence *sequence : iter->second)
					{
						if (is_active(*sequence, d_time))
						{
							active.push_back(sequence);
						}
					}
				}
				return active;
			}

			boost::optional<std::size_t>
			get_up_chain_index(
					integer_plate_id_type plate_id) const
			{
				for (std::size_t n = 0; n < d_up_chain.size(); ++n)
				{
					if (d_up_chain[n].plate_id == plate_id)
					{
						return n;
					}
				}
				return boost::none;
			}

			bool
			is_in_up_chain(
					integer_plate_id_type plate_id) const
			{
				return static_cast<bool>(get_up_chain_index(plate_id));
			}

			void
			build_up_chain()
			{
				UpLink anchor = { d_checker.d_anchor_plate_id, GPlatesMaths::FiniteRotation::create_identity_rotation() };
				d_up_chain.push_back(anchor);
				while (true)
				{
					const UpLink &current = d_up_chain.back();
					std::vector<const Sequence *> candidates;
					for (const Sequence *sequence : get_active_sequences(current.plate_id))
					{
						if (!is_in_up_chain(sequence->fixed_plate_id))
						{
							candidates.push_back(sequence);
						}
					}
					if (candidates.empty())
					{
						return;
					}
					if (candidates.size() > 1)
					{
						d_direct = false;  // the tree takes the first of them
						return;
					}

					UpLink link = {
							candidates.front()->fixed_plate_id,
							GPlatesMaths::compose(
									current.rotation,
									GPlatesMaths::get_reverse(get_relative_rotation(*candidates.front(), d_time))) };
					d_up_chain.push_back(link);
				}
			}

			//! False if the path is not unique (then the tree decides).
			bool
			find_path(
					integer_plate_id_type plate_id,
					Path &path) const
			{
				if (!d_direct)
				{
					return false;
				}

				std::set<integer_plate_id_type> visited;
				integer_plate_id_type current = plate_id;
				while (true)
				{
					path.chain_index = get_up_chain_index(current);
					if (path.chain_index)
					{
						return true;
					}
					if (!visited.insert(current).second)
					{
						path.chain_index = boost::none;  // a loop that does not reach the anchor
						return true;
					}

					const std::vector<const Sequence *> active = get_active_sequences(current);
					if (active.empty())
					{
						return true;  // no path
					}
					if (active.size() > 1)
					{
						return false;
					}
					path.sequences.push_back(active.front());
					current = active.front()->fixed_plate_id;
				}
			}

			bool
			tree_path_goes_through(
					integer_plate_id_type plate_id,
					integer_plate_id_type through_plate_id)
			{
				boost::optional<const GPlatesAppLogic::ReconstructionTree::Edge &> edge = get_tree().get_edge(plate_id);
				const GPlatesAppLogic::ReconstructionTree::Edge *current = edge ? &edge.get() : NULL;
				while (current)
				{
					if (current->get_moving_plate() == through_plate_id ||
						current->get_fixed_plate() == through_plate_id)
					{
						return true;
					}
					current = current->get_parent_edge();
				}
				return false;
			}

			std::vector<integer_plate_id_type>
			tree_plates_moving_with(
					integer_plate_id_type plate_id)
			{
				const GPlatesAppLogic::ReconstructionTree &tree = get_tree();
				std::vector<integer_plate_id_type> plates(1, plate_id);

				std::vector<const GPlatesAppLogic::ReconstructionTree::Edge *> stack;
				const GPlatesAppLogic::ReconstructionTree::edge_list_type *children = NULL;
				if (plate_id == tree.get_anchor_plate_id())
				{
					children = &tree.get_anchor_plate_edges();
				}
				else if (boost::optional<const GPlatesAppLogic::ReconstructionTree::Edge &> edge = tree.get_edge(plate_id))
				{
					children = &edge->get_child_edges();
				}
				if (children)
				{
					for (const GPlatesAppLogic::ReconstructionTree::Edge &child : *children)
					{
						stack.push_back(&child);
					}
				}
				while (!stack.empty())
				{
					const GPlatesAppLogic::ReconstructionTree::Edge *edge = stack.back();
					stack.pop_back();
					plates.push_back(edge->get_moving_plate());
					for (const GPlatesAppLogic::ReconstructionTree::Edge &child : edge->get_child_edges())
					{
						stack.push_back(&child);
					}
				}
				return plates;
			}
		};


		/**
		 * The times at which each plate has a rotation path to the anchor plate, following the
		 * rules of @a ReconstructionTree (up from the anchor through the plates it moves relative
		 * to, then down to every plate moving relative to those).
		 */
		void
		calculate_coverage()
		{
			struct Edge
			{
				integer_plate_id_type plate_id;  // the other end
				double young;
				double old;
			};
			std::map<integer_plate_id_type, std::vector<Edge>> incoming;  // keyed by moving plate
			std::map<integer_plate_id_type, std::vector<Edge>> outgoing;  // keyed by fixed plate

			std::map<integer_plate_id_type, const Sequence *> oldest_sequence;
			for (const Sequence &sequence : d_sequences)
			{
				if (!sequence.is_used() || sequence.moving_plate_id == sequence.fixed_plate_id)
				{
					continue;
				}
				const double young = sequence.youngest().time;
				const double old = sequence.oldest().time;
				incoming[sequence.moving_plate_id].push_back(Edge{ sequence.fixed_plate_id, young, old });
				outgoing[sequence.fixed_plate_id].push_back(Edge{ sequence.moving_plate_id, young, old });

				const Sequence *&oldest = oldest_sequence[sequence.moving_plate_id];
				if (!oldest || old > oldest->oldest().time)
				{
					oldest = &sequence;
				}
			}

			// See ReconstructionGraphBuilder::extend_total_reconstruction_poles_to_distant_past().
			if (d_input.extend_total_reconstruction_poles_to_distant_past)
			{
				for (const auto &moving_and_sequence : oldest_sequence)
				{
					const Sequence &sequence = *moving_and_sequence.second;
					const double old = sequence.oldest().time;
					if (std::isinf(old))
					{
						continue;
					}
					incoming[sequence.moving_plate_id].push_back(Edge{ sequence.fixed_plate_id, old, INFINITE_TIME });
					outgoing[sequence.fixed_plate_id].push_back(Edge{ sequence.moving_plate_id, old, INFINITE_TIME });
				}
			}

			d_coverage[d_anchor_plate_id].add(-INFINITE_TIME, INFINITE_TIME);

			// Up from the anchor plate.
			std::vector<integer_plate_id_type> stack(1, d_anchor_plate_id);
			while (!stack.empty())
			{
				const integer_plate_id_type plate_id = stack.back();
				stack.pop_back();
				for (const Edge &edge : incoming[plate_id])
				{
					const IntervalSet added = d_coverage[plate_id].intersected(edge.young, edge.old);
					IntervalSet &fixed_coverage = d_coverage[edge.plate_id];
					if (!added.empty() && !fixed_coverage.contains(added))
					{
						fixed_coverage.add(added);
						stack.push_back(edge.plate_id);
					}
				}
			}

			// Down from every plate reached so far.
			for (const auto &plate_and_coverage : d_coverage)
			{
				stack.push_back(plate_and_coverage.first);
			}
			while (!stack.empty())
			{
				const integer_plate_id_type plate_id = stack.back();
				stack.pop_back();
				for (const Edge &edge : outgoing[plate_id])
				{
					const IntervalSet added = d_coverage[plate_id].intersected(edge.young, edge.old);
					IntervalSet &moving_coverage = d_coverage[edge.plate_id];
					if (!added.empty() && !moving_coverage.contains(added))
					{
						moving_coverage.add(added);
						stack.push_back(edge.plate_id);
					}
				}
			}
		}


		bool
		is_reported_plate(
				integer_plate_id_type plate_id) const
		{
			// Plate 0 is the usual root of a rotation model, and the anchor plate is never rotated.
			return plate_id != 0 && plate_id != d_anchor_plate_id;
		}


		/**
		 * The oldest time (sampled every MODEL_RANGE_SAMPLE_SPACING_MYR) at which at least
		 * MODEL_RANGE_MIN_COVERED_FRACTION of the plates with features have a rotation.
		 */
		void
		calculate_model_range()
		{
			std::vector<std::pair<IntervalSet, const IntervalSet *>> plates;  // (existence, coverage)
			static const IntervalSet NO_COVERAGE;
			for (const auto &plate_and_features : d_features_by_plate)
			{
				if (!is_reported_plate(plate_and_features.first))
				{
					continue;
				}
				IntervalSet existence;
				for (const FeatureRecord &record : plate_and_features.second)
				{
					existence.add(record.end_time, record.begin_time);
				}
				const auto coverage_iter = d_coverage.find(plate_and_features.first);
				plates.push_back(std::make_pair(
						existence,
						coverage_iter != d_coverage.end() ? &coverage_iter->second : &NO_COVERAGE));
			}
			d_has_used_plates = !plates.empty();

			std::vector<double> sample_times;
			for (double time = 0; time < d_max_pole_time; time += GPlatesAppLogic::RotationHealth::MODEL_RANGE_SAMPLE_SPACING_MYR)
			{
				sample_times.push_back(time);
			}
			sample_times.push_back(d_max_pole_time);

			for (double time : sample_times)
			{
				unsigned int num_existing = 0;
				unsigned int num_covered = 0;
				for (const auto &plate : plates)
				{
					if (plate.first.contains(time))
					{
						++num_existing;
						if (plate.second->contains(time))
						{
							++num_covered;
						}
					}
				}
				if (num_existing > 0 &&
					num_covered >= GPlatesAppLogic::RotationHealth::MODEL_RANGE_MIN_COVERED_FRACTION * num_existing)
				{
					d_model_range_end = time;
				}
			}
		}


		bool
		is_in_model_range(
				double time) const
		{
			// Without plates with features, nothing limits the range.
			if (!d_has_used_plates)
			{
				return true;
			}
			return d_model_range_end && time <= d_model_range_end.get() + SAME_TIME;
		}


		const std::vector<FeatureRecord> *
		get_features(
				integer_plate_id_type plate_id) const
		{
			const auto iter = d_features_by_plate.find(plate_id);
			return iter != d_features_by_plate.end() ? &iter->second : NULL;
		}


		unsigned int
		count_features_at(
				const std::vector<integer_plate_id_type> &plates,
				double time) const
		{
			unsigned int count = 0;
			for (integer_plate_id_type plate_id : plates)
			{
				if (const std::vector<FeatureRecord> *features = get_features(plate_id))
				{
					for (const FeatureRecord &record : *features)
					{
						if (record.exists_at(time))
						{
							++count;
						}
					}
				}
			}
			return count;
		}


		unsigned int
		count_features_during(
				const std::vector<integer_plate_id_type> &plates,
				double young,
				double old) const
		{
			unsigned int count = 0;
			for (integer_plate_id_type plate_id : plates)
			{
				if (const std::vector<FeatureRecord> *features = get_features(plate_id))
				{
					for (const FeatureRecord &record : *features)
					{
						if (record.exists_during(young, old))
						{
							++count;
						}
					}
				}
			}
			return count;
		}


		/**
		 * Sets the issue's feature and location from the features of @a plates (in order): the
		 * first plate with features existing at @a time (or else with any features). The location is
		 * the centre of those features, rotated with their plate in @a tree (present day if no tree).
		 */
		bool
		locate_on_plates(
				ModelIssue &issue,
				const std::vector<integer_plate_id_type> &plates,
				double time,
				Rotations *rotations) const
		{
			for (int pass = 0; pass < 2; ++pass)
			{
				for (integer_plate_id_type plate_id : plates)
				{
					const std::vector<FeatureRecord> *features = get_features(plate_id);
					if (!features)
					{
						continue;
					}

					GPlatesMaths::Vector3D sum;
					unsigned int num_centres = 0;
					boost::optional<QString> feature_id;
					for (const FeatureRecord &record : *features)
					{
						if (pass == 0 && !record.exists_at(time))
						{
							continue;
						}
						if (!feature_id && !record.feature_id.isEmpty())
						{
							feature_id = record.feature_id;
						}
						if (record.centre)
						{
							sum = sum + GPlatesMaths::Vector3D(record.centre.get());
							++num_centres;
						}
					}
					if (!feature_id && num_centres == 0)
					{
						continue;
					}

					if (feature_id)
					{
						issue.feature_id = feature_id;
					}
					if (num_centres > 0 && sum.magSqrd() > 0)
					{
						GPlatesMaths::UnitVector3D centre = sum.get_normalisation();
						if (rotations)
						{
							if (boost::optional<GPlatesMaths::FiniteRotation> rotation =
									rotations->get_absolute_rotation(plate_id))
							{
								centre = rotation.get() * centre;
							}
						}
						set_location(issue, centre);
					}
					return true;
				}
			}
			return false;
		}


		//! @a locate_on_plates for one plate at @a time (rotated to that time).
		bool
		locate_on_plate(
				ModelIssue &issue,
				integer_plate_id_type plate_id,
				double time)
		{
			if (std::isinf(time))
			{
				return locate_on_plates(issue, std::vector<integer_plate_id_type>(1, plate_id), time, NULL);
			}
			Rotations rotations(*this, time);
			return locate_on_plates(issue, std::vector<integer_plate_id_type>(1, plate_id), time, &rotations);
		}


		/**
		 * "file.rot line 123" for the pole of the plate pair at @a time (or just the file name).
		 */
		QString
		get_pole_reference(
				const Sequence &sequence,
				double time) const
		{
			const QString &file_name = d_rotation_file_names[sequence.file_index];
			const auto iter = d_rot_lines.find(rot_line_key_type(
					sequence.file_index, sequence.moving_plate_id, sequence.fixed_plate_id, rot_line_time_key(time)));
			if (iter == d_rot_lines.end() || iter->second.empty())
			{
				return file_name;
			}

			QStringList lines;
			for (int line : iter->second)
			{
				lines.push_back(QString::number(line));
			}
			return QObject::tr("%1 line %2").arg(file_name, lines.join(", "));
		}


		//
		// PLATES4 '.rot' text: poles the reader discards or flips.
		//

		void
		scan_rot_files()
		{
			for (std::size_t file_index = 0; file_index < d_input.rotation_files.size(); ++file_index)
			{
				const QString &file_path = d_input.rotation_files[file_index].file_path;
				if (file_path.endsWith(".rot", Qt::CaseInsensitive))
				{
					scan_rot_file(file_index, file_path);
				}
			}
		}


		/**
		 * Mirrors the sequence building of the PLATES rotation reader (PlatesRotationFormatReader.cc)
		 * to find the lines whose pole it discards, and the poles it flips to the short path.
		 */
		void
		scan_rot_file(
				std::size_t file_index,
				const QString &file_path)
		{
			QFile file(file_path);
			if (!file.open(QIODevice::ReadOnly))
			{
				return;
			}
			const QByteArray contents = file.readAll();
			const QString &file_name = d_rotation_file_names[file_index];

			// The reader's current sequence.
			bool have_sequence = false;
			integer_plate_id_type sequence_moving_plate_id = 0;
			integer_plate_id_type sequence_fixed_plate_id = 0;
			double previous_time = 0;
			bool previous_disabled = false;
			// The last enabled pole of the current sequence (after the reader's adjustment).
			boost::optional<GPlatesMaths::UnitQuaternion3D> previous_enabled_quat;
			double previous_enabled_time = 0;
			int previous_enabled_line = 0;

			int line_number = 0;
			int line_start = 0;
			while (line_start < contents.size())
			{
				int line_end = contents.indexOf('\n', line_start);
				if (line_end < 0)
				{
					line_end = contents.size();
				}
				const QByteArray line = contents.mid(line_start, line_end - line_start);
				line_start = line_end + 1;
				++line_number;

				// "moving time latitude longitude angle fixed !comment"
				const char *cursor = line.constData();
				char *next = NULL;
				const long moving = std::strtol(cursor, &next, 10);
				if (next == cursor) { continue; }
				cursor = next;
				double numbers[4];
				bool ok = true;
				for (int n = 0; n < 4 && ok; ++n)
				{
					numbers[n] = std::strtod(cursor, &next);
					ok = (next != cursor);
					cursor = next;
				}
				if (!ok) { continue; }
				const long fixed = std::strtol(cursor, &next, 10);
				if (next == cursor || moving < 0 || fixed < 0) { continue; }

				const integer_plate_id_type moving_plate_id = moving;
				const integer_plate_id_type fixed_plate_id = fixed;
				const double time = numbers[0];
				const double latitude = numbers[1];
				const double longitude = numbers[2];
				const double angle = numbers[3];

				const bool disabled = (moving_plate_id == COMMENT_PLATE_ID);

				// Poles the reader discards.
				if (!disabled)
				{
					QString reason;
					if (!GPlatesMaths::LatLonPoint::is_valid_latitude(latitude))
					{
						reason = QObject::tr("latitude %1 is out of range").arg(latitude);
					}
					else if (!GPlatesMaths::LatLonPoint::is_valid_longitude(longitude))
					{
						reason = QObject::tr("longitude %1 is out of range").arg(longitude);
					}
					else if (moving_plate_id == fixed_plate_id)
					{
						reason = QObject::tr("the plate moves relative to itself");
					}
					if (!reason.isEmpty())
					{
						ModelIssue issue = make_issue(
								ModelIssue::ERROR,
								QObject::tr("Plate %1 pole at %2 Ma ignored: %3")
										.arg(moving_plate_id).arg(format_time(time), reason),
								QObject::tr("%1 line %2: %3, so VibePlates discards this pole when it loads the file "
										"(and interpolates over it).")
										.arg(file_name).arg(line_number).arg(reason));
						issue.time = time;
						issue.plate_id = moving_plate_id;
						add_issue(DISCARDED_POLES, issue);
						continue;
					}
				}
				else if (!GPlatesMaths::LatLonPoint::is_valid_latitude(latitude) ||
					!GPlatesMaths::LatLonPoint::is_valid_longitude(longitude))
				{
					continue;
				}

				// Which sequence the reader puts the pole in.
				bool append = false;
				if (have_sequence)
				{
					const bool same_ids =
							sequence_moving_plate_id == moving_plate_id && sequence_fixed_plate_id == fixed_plate_id;
					const bool comment_in_sequence =
							moving_plate_id == COMMENT_PLATE_ID && sequence_fixed_plate_id == fixed_plate_id;
					if (GPlatesMaths::are_geo_times_approximately_equal(time, previous_time))
					{
						append = (previous_disabled && same_ids) || comment_in_sequence;
					}
					else if (time > previous_time)
					{
						append = same_ids || comment_in_sequence;
					}
				}
				if (!append)
				{
					have_sequence = true;
					sequence_moving_plate_id = moving_plate_id;
					sequence_fixed_plate_id = fixed_plate_id;
					previous_enabled_quat = boost::none;
				}
				previous_time = time;
				previous_disabled = disabled;

				if (disabled)
				{
					continue;
				}

				d_rot_lines[rot_line_key_type(file_index, moving_plate_id, fixed_plate_id, rot_line_time_key(time))]
						.push_back(line_number);

				GPlatesMaths::UnitQuaternion3D quat = GPlatesMaths::FiniteRotation::create(
						GPlatesMaths::make_point_on_sphere(GPlatesMaths::LatLonPoint(latitude, longitude)),
						GPlatesMaths::convert_deg_to_rad(angle)).unit_quat();

				// The reader flips a (non-identity) pole that takes the long path from the previous
				// enabled pole of its sequence (see RotationUtils::calculate_short_path_final_rotation).
				if (previous_enabled_quat &&
					!GPlatesMaths::represents_identity_rotation(quat) &&
					GPlatesMaths::dot(previous_enabled_quat.get(), quat).is_precisely_less_than(0))
				{
					ModelIssue issue = make_issue(
							ModelIssue::WARNING,
							QObject::tr("Plate %1 (relative to %2): pole at %3 Ma takes the long path from %4 Ma")
									.arg(moving_plate_id).arg(fixed_plate_id)
									.arg(format_time(time), format_time(previous_enabled_time)),
							QObject::tr("%1 lines %2 and %3: the two poles are more than 180° apart along the "
									"interpolation. VibePlates flips the %4 Ma pole to the short path (angle ±360°) "
									"when it loads the file, so what is drawn differs from the file and the file "
									"loads as changed. Software that does not flip it interpolates the long way round.")
									.arg(file_name).arg(previous_enabled_line).arg(line_number).arg(format_time(time)));
					issue.time = time;
					issue.plate_id = moving_plate_id;
					locate_on_plate(issue, moving_plate_id, time);
					add_issue(LONG_PATHS, issue);

					quat = -quat;
				}

				previous_enabled_quat = quat;
				previous_enabled_time = time;
				previous_enabled_line = line_number;
			}
		}


		//
		// Sequence structure.
		//

		void
		check_sequences()
		{
			std::map<std::pair<integer_plate_id_type, integer_plate_id_type>, std::vector<const Sequence *>> by_plate_pair;
			std::map<integer_plate_id_type, std::vector<const Sequence *>> by_moving_plate;

			for (const Sequence &sequence : d_sequences)
			{
				if (sequence.enabled.empty() ||
					sequence.moving_plate_id == COMMENT_PLATE_ID)
				{
					continue;  // commented out
				}

				const QString plates = QObject::tr("Plate %1 (relative to %2)")
						.arg(sequence.moving_plate_id).arg(sequence.fixed_plate_id);

				if (sequence.moving_plate_id == sequence.fixed_plate_id)
				{
					ModelIssue issue = make_issue(
							ModelIssue::ERROR,
							QObject::tr("Plate %1 moves relative to itself").arg(sequence.moving_plate_id),
							QObject::tr("%1: a sequence of %2 poles has the same moving and fixed plate.")
									.arg(get_pole_reference(sequence, sequence.youngest().time))
									.arg(sequence.enabled.size()));
					issue.time = sequence.youngest().time;
					issue.plate_id = sequence.moving_plate_id;
					add_issue(SEQUENCES, issue);
					continue;
				}

				if (!sequence.is_used())
				{
					const double time = sequence.youngest().time;
					ModelIssue issue = make_issue(
							ModelIssue::WARNING,
							QObject::tr("%1: one pole at %2 Ma, ignored").arg(plates, format_time(time)),
							QObject::tr("%1: a sequence needs at least two enabled poles, so VibePlates ignores this "
									"pole - plate %2 has no rotation relative to %3 from it. Usually the pole "
									"belongs to the sequence before or after it (check its fixed plate).")
									.arg(get_pole_reference(sequence, time))
									.arg(sequence.moving_plate_id).arg(sequence.fixed_plate_id));
					issue.time = time;
					issue.plate_id = sequence.moving_plate_id;
					locate_on_plate(issue, sequence.moving_plate_id, time);
					add_issue(SEQUENCES, issue);
					continue;
				}

				check_pole_order(sequence, plates);

				by_plate_pair[std::make_pair(sequence.moving_plate_id, sequence.fixed_plate_id)].push_back(&sequence);
				by_moving_plate[sequence.moving_plate_id].push_back(&sequence);
			}

			// Sequences of the same plate pair that overlap or meet with different poles.
			for (const auto &pair_and_sequences : by_plate_pair)
			{
				const std::vector<const Sequence *> &sequences = pair_and_sequences.second;
				for (std::size_t i = 0; i < sequences.size(); ++i)
				{
					for (std::size_t j = i + 1; j < sequences.size(); ++j)
					{
						check_same_pair(*sequences[i], *sequences[j]);
					}
				}
			}

			// A plate moving relative to two plates at once (the tree takes whichever it meets first).
			for (const auto &moving_and_sequences : by_moving_plate)
			{
				const std::vector<const Sequence *> &sequences = moving_and_sequences.second;
				for (std::size_t i = 0; i < sequences.size(); ++i)
				{
					for (std::size_t j = i + 1; j < sequences.size(); ++j)
					{
						const Sequence &a = *sequences[i];
						const Sequence &b = *sequences[j];
						if (a.fixed_plate_id == b.fixed_plate_id)
						{
							continue;
						}
						const double young = (std::max)(a.youngest().time, b.youngest().time);
						const double old = (std::min)(a.oldest().time, b.oldest().time);
						if (old - young <= SAME_TIME)
						{
							continue;
						}

						const double time = std::isinf(old) ? young : 0.5 * (young + old);
						Rotations rotations(*this, time);
						const std::vector<integer_plate_id_type> plates_moving_with =
								rotations.get_plates_moving_with(a.moving_plate_id);
						const bool is_visible = is_in_model_range(young) &&
								count_features_during(plates_moving_with, young, old) > 0;
						ModelIssue issue = make_issue(
								is_visible ? ModelIssue::WARNING : ModelIssue::INFO,
								QObject::tr("Plate %1 has two fixed plates (%2 and %3) at %4 Ma")
										.arg(a.moving_plate_id).arg(a.fixed_plate_id).arg(b.fixed_plate_id)
										.arg(format_time_range(young, old)),
								QObject::tr("The sequences relative to %1 (%2) and to %3 (%4) overlap in time, so "
										"which one moves the plate depends on the order the plates are reached "
										"in the rotation tree. A crossover should meet at one time.")
										.arg(a.fixed_plate_id).arg(get_pole_reference(a, a.youngest().time))
										.arg(b.fixed_plate_id).arg(get_pole_reference(b, b.youngest().time)));
						issue.time = time;
						issue.plate_id = a.moving_plate_id;
						issue.magnitude = old - young;
						issue.magnitude_unit = QObject::tr("Myr");
						locate_on_plates(issue, plates_moving_with, time, &rotations);
						add_issue(SEQUENCES, issue);
					}
				}
			}
		}


		//! Duplicate and out-of-order pole times, and long-path poles, within one sequence.
		void
		check_pole_order(
				const Sequence &sequence,
				const QString &plates)
		{
			for (std::size_t k = 1; k < sequence.enabled.size(); ++k)
			{
				const Sample &previous = sequence.samples[sequence.enabled[k - 1]];
				const Sample &current = sequence.samples[sequence.enabled[k]];

				if (same_time(current.time, previous.time))
				{
					const double difference = angle_between_degrees(
							previous.rotation.unit_quat(), current.rotation.unit_quat());
					if (difference > GPlatesAppLogic::RotationHealth::CROSSOVER_TOLERANCE_DEGREES)
					{
						ModelIssue issue = make_issue(
								ModelIssue::WARNING,
								QObject::tr("%1: two poles at %2 Ma differ by %3°")
										.arg(plates, format_time(current.time), format_degrees(difference)),
								QObject::tr("%1: the sequence has two enabled poles at the same time. Only one "
										"of them is used.")
										.arg(get_pole_reference(sequence, current.time)));
						issue.time = current.time;
						issue.plate_id = sequence.moving_plate_id;
						issue.magnitude = difference;
						issue.magnitude_unit = QObject::tr("°");
						locate_on_plate(issue, sequence.moving_plate_id, current.time);
						add_issue(SEQUENCES, issue);
					}
				}
				else if (current.time < previous.time)
				{
					ModelIssue issue = make_issue(
							ModelIssue::ERROR,
							QObject::tr("%1: pole at %2 Ma comes after the %3 Ma pole")
									.arg(plates, format_time(current.time), format_time(previous.time)),
							QObject::tr("%1: the poles of a sequence must go from young to old, otherwise "
									"interpolation between them is wrong.")
									.arg(get_pole_reference(sequence, current.time)));
					issue.time = current.time;
					issue.plate_id = sequence.moving_plate_id;
					locate_on_plate(issue, sequence.moving_plate_id, current.time);
					add_issue(SEQUENCES, issue);
				}

				// In memory: only poles not loaded from a '.rot' file (the reader flips those).
				if (!GPlatesMaths::represents_identity_rotation(current.rotation.unit_quat()) &&
					GPlatesMaths::dot(previous.rotation.unit_quat(), current.rotation.unit_quat())
							.is_precisely_less_than(0))
				{
					ModelIssue issue = make_issue(
							ModelIssue::WARNING,
							QObject::tr("%1: pole at %2 Ma takes the long path from %3 Ma")
									.arg(plates, format_time(current.time), format_time(previous.time)),
							QObject::tr("%1: the two poles are more than 180° apart along the interpolation. "
									"VibePlates interpolates the short way, but other software may go the long "
									"way round. Change the angle by ±360° (or the pole to its antipode and the "
									"angle's sign) to make them agree.")
									.arg(get_pole_reference(sequence, current.time)));
					issue.time = current.time;
					issue.plate_id = sequence.moving_plate_id;
					locate_on_plate(issue, sequence.moving_plate_id, current.time);
					add_issue(LONG_PATHS, issue);
				}
			}
		}


		void
		check_same_pair(
				const Sequence &a,
				const Sequence &b)
		{
			const double young = (std::max)(a.youngest().time, b.youngest().time);
			const double old = (std::min)(a.oldest().time, b.oldest().time);
			const QString plates = QObject::tr("Plate %1 (relative to %2)")
					.arg(a.moving_plate_id).arg(a.fixed_plate_id);

			if (old - young > SAME_TIME)
			{
				const double time = std::isinf(old) ? young : 0.5 * (young + old);
				ModelIssue issue = make_issue(
						ModelIssue::WARNING,
						QObject::tr("%1: two sequences overlap at %2 Ma").arg(plates, format_time_range(young, old)),
						QObject::tr("Two sequences of the same plate pair (%1 and %2) cover the same times; only "
								"one is used at each time. In a '.rot' file this happens when a pole's time is not "
								"older than the line before it (a new sequence starts).")
								.arg(get_pole_reference(a, a.youngest().time), get_pole_reference(b, b.youngest().time)));
				issue.time = time;
				issue.plate_id = a.moving_plate_id;
				issue.magnitude = old - young;
				issue.magnitude_unit = QObject::tr("Myr");
				locate_on_plate(issue, a.moving_plate_id, time);
				add_issue(SEQUENCES, issue);
				return;
			}

			if (!same_time(young, old))
			{
				return;  // disjoint
			}

			// They meet at one time: each has a pole there, and they should agree.
			const Sequence &younger = (a.oldest().time <= b.oldest().time) ? a : b;
			const Sequence &older = (&younger == &a) ? b : a;
			const double difference = angle_between_degrees(
					younger.oldest().rotation.unit_quat(), older.youngest().rotation.unit_quat());
			if (difference <= GPlatesAppLogic::RotationHealth::CROSSOVER_TOLERANCE_DEGREES)
			{
				return;
			}

			ModelIssue issue = make_issue(
					is_in_model_range(young) ? ModelIssue::WARNING : ModelIssue::INFO,
					QObject::tr("%1: two poles at %2 Ma differ by %3°")
							.arg(plates, format_time(young), format_degrees(difference)),
					QObject::tr("%1: two sequences of the same plate pair meet at %2 Ma with different poles, so "
							"the plate jumps there (the older sequence is used before %2 Ma, the younger after).")
							.arg(get_pole_reference(younger, young), format_time(young)));
			issue.time = young;
			issue.plate_id = a.moving_plate_id;
			issue.magnitude = difference;
			issue.magnitude_unit = QObject::tr("°");
			locate_on_plate(issue, a.moving_plate_id, young);
			add_issue(SEQUENCES, issue);
		}


		//
		// Crossovers.
		//

		void
		check_crossovers()
		{
			std::map<integer_plate_id_type, std::vector<const Sequence *>> by_moving_plate;
			for (const Sequence &sequence : d_sequences)
			{
				if (sequence.is_used() &&
					sequence.moving_plate_id != sequence.fixed_plate_id &&
					sequence.moving_plate_id != COMMENT_PLATE_ID)
				{
					by_moving_plate[sequence.moving_plate_id].push_back(&sequence);
				}
			}

			for (const auto &moving_and_sequences : by_moving_plate)
			{
				const std::vector<const Sequence *> &sequences = moving_and_sequences.second;
				for (const Sequence *young_sequence : sequences)
				{
					for (const Sequence *old_sequence : sequences)
					{
						if (young_sequence != old_sequence &&
							young_sequence->fixed_plate_id != old_sequence->fixed_plate_id &&
							!std::isinf(old_sequence->youngest().time) &&
							same_time(young_sequence->oldest().time, old_sequence->youngest().time))
						{
							check_crossover(*young_sequence, *old_sequence);
						}
					}
				}
			}
		}


		/**
		 * The moving plate moves relative to the young sequence's fixed plate after (younger than)
		 * the crossover time and relative to the old sequence's fixed plate before it.
		 */
		void
		check_crossover(
				const Sequence &young_sequence,
				const Sequence &old_sequence)
		{
			const integer_plate_id_type moving_plate_id = young_sequence.moving_plate_id;
			const integer_plate_id_type young_fixed_plate_id = young_sequence.fixed_plate_id;
			const integer_plate_id_type old_fixed_plate_id = old_sequence.fixed_plate_id;
			const double time = old_sequence.youngest().time;

			// pygplates' crossover type tag (in the young crossover pole's comment): "@xo_ig" = leave it.
			const QString &young_comment = young_sequence.oldest().description;
			if (young_comment.contains("@xo_ig"))
			{
				return;
			}

			Rotations rotations(*this, time);

			// The fixed plates' rotations at the crossover time (or just to the side of it where the
			// sequence is used, if at the crossover time the fixed plate moves relative to the
			// moving plate).
			std::unique_ptr<Rotations> young_side_rotations;
			Rotations *young_fixed_rotations = &rotations;
			if (rotations.path_goes_through(young_fixed_plate_id, moving_plate_id))
			{
				young_side_rotations.reset(new Rotations(*this, time - CROSSOVER_SIDE_MYR));
				young_fixed_rotations = young_side_rotations.get();
			}
			std::unique_ptr<Rotations> old_side_rotations;
			Rotations *old_fixed_rotations = &rotations;
			if (rotations.path_goes_through(old_fixed_plate_id, moving_plate_id))
			{
				old_side_rotations.reset(new Rotations(*this, time + CROSSOVER_SIDE_MYR));
				old_fixed_rotations = old_side_rotations.get();
			}
			if (young_fixed_rotations->path_goes_through(young_fixed_plate_id, moving_plate_id) ||
				old_fixed_rotations->path_goes_through(old_fixed_plate_id, moving_plate_id))
			{
				return;  // a fixed plate moves relative to the moving plate on its side too (a cycle)
			}

			// The moving plate and the plates moving with it as drawn just after (younger than) the
			// crossover (at the crossover time itself the moving plate has two sequences).
			Rotations young_side(*this, time - CROSSOVER_SIDE_MYR);
			const std::vector<integer_plate_id_type> plates_moving_with = young_side.get_plates_moving_with(moving_plate_id);
			const unsigned int num_features_young_side =
					count_features_at(plates_moving_with, time - CROSSOVER_PROBE_MYR);
			const unsigned int num_features_old_side =
					count_features_at(plates_moving_with, time + CROSSOVER_PROBE_MYR);
			const bool is_visible =
					is_in_model_range(time) && num_features_young_side > 0 && num_features_old_side > 0;

			const QString references = QObject::tr("%1 (relative to %2); %3 (relative to %4)")
					.arg(get_pole_reference(young_sequence, time)).arg(young_fixed_plate_id)
					.arg(get_pole_reference(old_sequence, time)).arg(old_fixed_plate_id);

			const boost::optional<GPlatesMaths::FiniteRotation> young_fixed_rotation =
					young_fixed_rotations->get_absolute_rotation(young_fixed_plate_id);
			const boost::optional<GPlatesMaths::FiniteRotation> old_fixed_rotation =
					old_fixed_rotations->get_absolute_rotation(old_fixed_plate_id);
			if (!young_fixed_rotation || !old_fixed_rotation)
			{
				const integer_plate_id_type missing_plate_id =
						young_fixed_rotation ? old_fixed_plate_id : young_fixed_plate_id;
				ModelIssue issue = make_issue(
						is_visible ? ModelIssue::WARNING : ModelIssue::INFO,
						QObject::tr("Plate %1 crossover at %2 Ma: fixed plate %3 has no rotation then")
								.arg(moving_plate_id).arg(format_time(time)).arg(missing_plate_id),
						QObject::tr("Plate %1 moves relative to %2 before %3 Ma and relative to %4 after it, but plate "
								"%5 has no rotation path to anchor plate %6 at %3 Ma, so plate %1 is drawn "
								"unrotated on that side of the crossover. Poles: %7.")
								.arg(moving_plate_id).arg(old_fixed_plate_id).arg(format_time(time))
								.arg(young_fixed_plate_id).arg(missing_plate_id).arg(d_anchor_plate_id)
								.arg(references));
				issue.time = time;
				issue.plate_id = moving_plate_id;
				locate_on_plates(issue, plates_moving_with, time, &young_side);
				add_issue(CROSSOVERS, issue);
				return;
			}

			const GPlatesMaths::FiniteRotation young_rotation =
					GPlatesMaths::compose(young_fixed_rotation.get(), young_sequence.oldest().rotation);
			const GPlatesMaths::FiniteRotation old_rotation =
					GPlatesMaths::compose(old_fixed_rotation.get(), old_sequence.youngest().rotation);
			const double mismatch = angle_between_degrees(young_rotation.unit_quat(), old_rotation.unit_quat());
			if (mismatch <= GPlatesAppLogic::RotationHealth::CROSSOVER_TOLERANCE_DEGREES)
			{
				return;
			}

			QString visibility;
			if (!is_in_model_range(time))
			{
				visibility = QObject::tr("It is older than the time range the rotation model covers.");
			}
			else if (!is_visible)
			{
				visibility = QObject::tr("Nothing is drawn on plate %1 (or on plates moving with it) on both "
						"sides of %2 Ma, so the jump is not seen.").arg(moving_plate_id).arg(format_time(time));
			}
			else
			{
				visibility = (plates_moving_with.size() > 1)
						? QObject::tr("%1 on plate %2 and the %3 plates moving with it jump there.")
								.arg(count_features_text(num_features_young_side)).arg(moving_plate_id)
								.arg(plates_moving_with.size() - 1)
						: QObject::tr("%1 on plate %2 jump there.")
								.arg(count_features_text(num_features_young_side)).arg(moving_plate_id);
			}

			QString tag_note;
			const int tag_index = young_comment.indexOf("@xo_");
			if (tag_index >= 0)
			{
				tag_note = QObject::tr(" Tagged %1 for pygplates.synchronise_crossovers.")
						.arg(young_comment.mid(tag_index, 6));
			}

			ModelIssue issue = make_issue(
					is_visible ? ModelIssue::WARNING : ModelIssue::INFO,
					QObject::tr("Plate %1 crossover at %2 Ma (%3 → %4): %5° mismatch")
							.arg(moving_plate_id).arg(format_time(time))
							.arg(old_fixed_plate_id).arg(young_fixed_plate_id)
							.arg(format_degrees(mismatch)),
					QObject::tr("Plate %1 moves relative to %2 before %3 Ma and relative to %4 after it, but the "
							"two sequences put it %5° apart at %3 Ma, so it jumps there. %6%7 Poles: %8.")
							.arg(moving_plate_id).arg(old_fixed_plate_id).arg(format_time(time))
							.arg(young_fixed_plate_id).arg(format_degrees(mismatch))
							.arg(visibility, tag_note, references));
			issue.time = time;
			issue.plate_id = moving_plate_id;
			issue.magnitude = mismatch;
			issue.magnitude_unit = QObject::tr("°");
			if (!locate_on_plates(issue, plates_moving_with, time, &young_side))
			{
				// No features: the Euler pole of the jump.
				const GPlatesMaths::FiniteRotation jump =
						GPlatesMaths::compose(old_rotation, GPlatesMaths::get_reverse(young_rotation));
				if (!GPlatesMaths::represents_identity_rotation(jump.unit_quat()))
				{
					set_location(issue, jump.unit_quat().get_rotation_params(boost::none).axis);
				}
			}
			add_issue(CROSSOVERS, issue);
		}


		//
		// Stage rotation rates.
		//

		void
		check_rates()
		{
			using GPlatesAppLogic::StageRotationRates::Pole;
			using GPlatesAppLogic::StageRotationRates::StageRate;

			for (const Sequence &sequence : d_sequences)
			{
				if (!sequence.is_used() ||
					sequence.moving_plate_id == sequence.fixed_plate_id ||
					sequence.moving_plate_id == COMMENT_PLATE_ID)
				{
					continue;
				}

				std::vector<Pole> poles;
				for (const Sample &sample : sequence.samples)
				{
					Pole pole;
					pole.valid = true;
					pole.enabled = sample.enabled;
					pole.time = sample.time;
					get_pole_and_angle(sample.rotation, pole.latitude, pole.longitude, pole.angle_degrees);
					poles.push_back(pole);
				}

				const std::vector<StageRate> rates = GPlatesAppLogic::StageRotationRates::calculate_stage_rates(poles);
				for (const StageRate &rate : rates)
				{
					if (rate.status == StageRate::OK && (rate.is_spike || rate.is_jump))
					{
						report_rate(sequence, rate);
					}
				}
			}
		}


		void
		report_rate(
				const Sequence &sequence,
				const GPlatesAppLogic::StageRotationRates::StageRate &rate)
		{
			const integer_plate_id_type moving_plate_id = sequence.moving_plate_id;
			const double young = rate.younger_time;
			const double old = rate.older_time;

			// Just inside the stage, where the plate moves with this sequence (at the pole time it may
			// have two).
			Rotations rotations(*this, old - CROSSOVER_SIDE_MYR);
			const std::vector<integer_plate_id_type> plates_moving_with = rotations.get_plates_moving_with(moving_plate_id);
			const unsigned int num_features = count_features_during(plates_moving_with, young, old);
			const bool is_visible = is_in_model_range(young) && num_features > 0;

			QString visibility;
			if (!is_in_model_range(young))
			{
				visibility = QObject::tr("It is older than the time range the rotation model covers.");
			}
			else if (!is_visible)
			{
				visibility = QObject::tr("Nothing is drawn on plate %1 (or on plates moving with it) then.")
						.arg(moving_plate_id);
			}
			else
			{
				visibility = QObject::tr("%1 on plate %2 and the plates moving with it exist then.")
						.arg(count_features_text(num_features)).arg(moving_plate_id);
			}

			const QString references = QObject::tr("Poles: %1; %2.")
					.arg(get_pole_reference(sequence, young), get_pole_reference(sequence, old));

			ModelIssue issue;
			if (rate.is_spike)
			{
				issue = make_issue(
						is_visible ? ModelIssue::WARNING : ModelIssue::INFO,
						QObject::tr("Plate %1 moves %2°/Myr relative to %3, %4 Ma")
								.arg(moving_plate_id).arg(rate.rate_deg_per_myr, 0, 'f', 1)
								.arg(sequence.fixed_plate_id).arg(format_time_range(young, old)),
						QObject::tr("The stage rotation from %1 to %2 Ma is %3° about (%4, %5), %6°/Myr - more than "
								"%7°/Myr, usually a typo in one of the two poles. %8 %9")
								.arg(format_time(old), format_time(young))
								.arg(rate.stage_angle_degrees, 0, 'f', 2)
								.arg(rate.stage_pole_latitude, 0, 'f', 2).arg(rate.stage_pole_longitude, 0, 'f', 2)
								.arg(rate.rate_deg_per_myr, 0, 'f', 2)
								.arg(GPlatesAppLogic::StageRotationRates::SPIKE_THRESHOLD_DEG_PER_MYR)
								.arg(visibility, references));
			}
			else
			{
				issue = make_issue(
						ModelIssue::INFO,
						QObject::tr("Plate %1 rate jumps to %2°/Myr relative to %3, %4 Ma")
								.arg(moving_plate_id).arg(rate.rate_deg_per_myr, 0, 'f', 2)
								.arg(sequence.fixed_plate_id).arg(format_time_range(young, old)),
						QObject::tr("The stage rate from %1 to %2 Ma is %3°/Myr, more than %4 times the %5°/Myr of "
								"the neighbouring stages. %6 %7")
								.arg(format_time(old), format_time(young))
								.arg(rate.rate_deg_per_myr, 0, 'f', 2)
								.arg(GPlatesAppLogic::StageRotationRates::JUMP_RATIO)
								.arg(rate.neighbour_median_deg_per_myr, 0, 'f', 2)
								.arg(visibility, references));
			}
			issue.time = old;
			issue.plate_id = moving_plate_id;
			issue.magnitude = rate.rate_deg_per_myr;
			issue.magnitude_unit = QObject::tr("°/Myr");
			if (!locate_on_plates(issue, plates_moving_with, old, &rotations) &&
				!rate.stage_pole_indeterminate)
			{
				// No features: the stage pole (in the fixed plate's frame), rotated with the fixed plate.
				GPlatesMaths::UnitVector3D pole = GPlatesMaths::make_point_on_sphere(
						GPlatesMaths::LatLonPoint(rate.stage_pole_latitude, rate.stage_pole_longitude)).position_vector();
				if (boost::optional<GPlatesMaths::FiniteRotation> fixed_rotation =
						rotations.get_absolute_rotation(sequence.fixed_plate_id))
				{
					pole = fixed_rotation.get() * pole;
				}
				set_location(issue, pole);
			}
			add_issue(RATES, issue);
		}


		//
		// Plates drawn unrotated.
		//

		void
		check_unrotated_plates()
		{
			if (!d_has_used_plates)
			{
				return;
			}

			if (!d_model_range_end)
			{
				ModelIssue issue = make_issue(
						ModelIssue::ERROR,
						QObject::tr("Most plates have no rotation"),
						QObject::tr("At every time, fewer than %1% of the plates used by the loaded features have a "
								"rotation path to anchor plate %2 in the rotation files of the default "
								"reconstruction tree, so their features are drawn unrotated. Check that the "
								"rotation file belongs to these features, and the anchor plate.")
								.arg(100 * GPlatesAppLogic::RotationHealth::MODEL_RANGE_MIN_COVERED_FRACTION)
								.arg(d_anchor_plate_id));
				add_issue(UNROTATED_PLATES, issue);
				return;
			}
			const double range_end = d_model_range_end.get();

			std::set<integer_plate_id_type> plates_in_rotation_files;
			std::map<integer_plate_id_type, std::set<integer_plate_id_type>> fixed_plates_by_moving_plate;
			for (const Sequence &sequence : d_sequences)
			{
				if (sequence.is_used())
				{
					plates_in_rotation_files.insert(sequence.moving_plate_id);
					plates_in_rotation_files.insert(sequence.fixed_plate_id);
					fixed_plates_by_moving_plate[sequence.moving_plate_id].insert(sequence.fixed_plate_id);
				}
			}

			static const IntervalSet NO_COVERAGE;
			for (const auto &plate_and_features : d_features_by_plate)
			{
				const integer_plate_id_type plate_id = plate_and_features.first;
				if (!is_reported_plate(plate_id))
				{
					continue;
				}
				const std::vector<FeatureRecord> &features = plate_and_features.second;

				// Times its features exist, within the model's time range (present day and older).
				IntervalSet existence;
				for (const FeatureRecord &record : features)
				{
					existence.add(
							(std::max)(record.end_time, 0.0),
							(std::min)(record.begin_time, range_end));
				}
				if (existence.empty())
				{
					continue;
				}

				const auto coverage_iter = d_coverage.find(plate_id);
				const IntervalSet &coverage = (coverage_iter != d_coverage.end()) ? coverage_iter->second : NO_COVERAGE;
				const IntervalSet gaps = existence.minus(coverage);
				if (gaps.empty())
				{
					continue;
				}

				// The features drawn unrotated, by file.
				std::map<std::size_t, unsigned int> num_features_by_file;
				unsigned int num_features = 0;
				for (const FeatureRecord &record : features)
				{
					for (const IntervalSet::interval_type &gap : gaps.intervals())
					{
						if (record.exists_during(gap.first, gap.second) ||
							record.exists_at(0.5 * (gap.first + gap.second)))
						{
							++num_features_by_file[record.file_index];
							++num_features;
							break;
						}
					}
				}
				QStringList files;
				for (const auto &file_and_count : num_features_by_file)
				{
					files.push_back(QString("%1 (%2)").arg(d_feature_file_names[file_and_count.first]).arg(file_and_count.second));
				}

				const IntervalSet::interval_type &first_gap = gaps.intervals().front();
				const double time = 0.5 * (first_gap.first + first_gap.second);

				ModelIssue issue;
				if (coverage.empty())
				{
					QString reason;
					if (!plates_in_rotation_files.count(plate_id))
					{
						reason = QObject::tr("Plate %1 is not in the rotation files.").arg(plate_id);
					}
					else if (fixed_plates_by_moving_plate.count(plate_id))
					{
						// Usually a typo in the fixed plate (or its own sequences are missing).
						QStringList fixed_plates;
						for (integer_plate_id_type fixed_plate_id : fixed_plates_by_moving_plate[plate_id])
						{
							const auto fixed_coverage_iter = d_coverage.find(fixed_plate_id);
							fixed_plates.push_back(
									(fixed_coverage_iter != d_coverage.end() && !fixed_coverage_iter->second.empty())
									? QString::number(fixed_plate_id)
									: QObject::tr("%1 (which has no rotation either)").arg(fixed_plate_id));
						}
						reason = QObject::tr("Plate %1 moves relative to %2 but never connects to anchor plate %3.")
								.arg(plate_id).arg(fixed_plates.join(", ")).arg(d_anchor_plate_id);
					}
					else
					{
						reason = QObject::tr("Plate %1 is only a fixed plate in the rotation files and never connects "
								"to anchor plate %2.").arg(plate_id).arg(d_anchor_plate_id);
					}
					issue = make_issue(
							ModelIssue::WARNING,
							QObject::tr("Plate %1 has no rotation (%2 drawn unrotated)").arg(plate_id).arg(count_features_text(num_features)),
							QObject::tr("%1 Its features (%2 Ma) are drawn at their present-day positions. Files: %3.")
									.arg(reason, format_intervals(existence, 3, false), files.join(", ")));
				}
				else
				{
					issue = make_issue(
							ModelIssue::WARNING,
							QObject::tr("Plate %1: no rotation %2 (%3 drawn unrotated)")
									.arg(plate_id).arg(format_intervals(gaps, 2), count_features_text(num_features)),
							QObject::tr("Plate %1 has features then but no rotation path to anchor plate %2, so they "
									"are drawn at their present-day positions. Its rotation covers %3. Files: %4.")
									.arg(plate_id).arg(d_anchor_plate_id)
									.arg(format_intervals(coverage.intersected(0, range_end), 4), files.join(", ")));
				}
				issue.time = time;
				issue.plate_id = plate_id;
				issue.magnitude = gaps.total_length();
				issue.magnitude_unit = QObject::tr("Myr");
				// Unrotated: they are drawn at present-day positions.
				locate_on_plates(issue, std::vector<integer_plate_id_type>(1, plate_id), time, NULL);
				add_issue(UNROTATED_PLATES, issue);
			}
		}
	};
}


std::vector<GPlatesAppLogic::ModelIssue>
GPlatesAppLogic::RotationHealth::find_issues(
		const Input &input)
{
	Checker checker(input);
	std::vector<ModelIssue> issues = checker.run();

	// Errors first (each check's issues stay together, the largest first).
	std::stable_sort(
			issues.begin(),
			issues.end(),
			[](const ModelIssue &lhs, const ModelIssue &rhs)
			{
				return lhs.severity < rhs.severity;
			});

	return issues;
}
