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
#include <QRegularExpression>

#include "PoleFit.h"

#include "ReconstructionTree.h"

#include "maths/MathsUtils.h"
#include "maths/Vector3D.h"

#include "model/FeatureType.h"
#include "model/PropertyName.h"
#include "model/PropertyValueFinder.h"

#include "property-values/GeoTimeInstant.h"
#include "property-values/GmlPoint.h"
#include "property-values/GmlTimePeriod.h"
#include "property-values/GpmlPlateId.h"
#include "property-values/XsDouble.h"
#include "property-values/XsString.h"


namespace
{
	/**
	 * "488-472 Ma  Narva ..." or "551.0-543.0 Ma Sinyai ..." -> the two ages and the unit.
	 */
	const QRegularExpression &
	age_range_prefix_regex()
	{
		static const QRegularExpression regex(
				"^\\s*(\\d+(?:\\.\\d*)?)\\s*[-–]\\s*(\\d+(?:\\.\\d*)?)\\s*(Ma|Ga)\\b[\\s,:;]*");
		return regex;
	}


	const QRegularExpression &
	pole_suffix_regex()
	{
		// ", Pla/Plo=-18.0/235.0, A95=5.9" (the pole is in the table already).
		static const QRegularExpression regex(",?\\s*Pla/Plo\\s*=.*$");
		return regex;
	}


	boost::optional<double>
	get_double_property(
			const GPlatesModel::FeatureHandle::weak_ref &feature,
			const GPlatesModel::PropertyName &property_name)
	{
		boost::optional<GPlatesPropertyValues::XsDouble::non_null_ptr_to_const_type> value =
				GPlatesModel::get_property_value<GPlatesPropertyValues::XsDouble>(feature, property_name);
		if (!value)
		{
			return boost::none;
		}

		const double number = value.get()->get_value();
		if (!std::isfinite(number))
		{
			return boost::none;
		}

		return number;
	}
}


boost::optional<GPlatesAppLogic::PoleFit::Pole>
GPlatesAppLogic::PoleFit::read_pole(
		const GPlatesModel::FeatureHandle::weak_ref &feature)
{
	static const GPlatesModel::FeatureType VGP_TYPE =
			GPlatesModel::FeatureType::create_gpml("VirtualGeomagneticPole");
	static const GPlatesModel::PropertyName POLE_POSITION =
			GPlatesModel::PropertyName::create_gpml("polePosition");
	static const GPlatesModel::PropertyName SITE_POSITION =
			GPlatesModel::PropertyName::create_gpml("averageSampleSitePosition");
	static const GPlatesModel::PropertyName POLE_A95 =
			GPlatesModel::PropertyName::create_gpml("poleA95");
	static const GPlatesModel::PropertyName AVERAGE_AGE =
			GPlatesModel::PropertyName::create_gpml("averageAge");
	static const GPlatesModel::PropertyName PLATE_ID =
			GPlatesModel::PropertyName::create_gpml("reconstructionPlateId");
	static const GPlatesModel::PropertyName NAME =
			GPlatesModel::PropertyName::create_gml("name");
	static const GPlatesModel::PropertyName VALID_TIME =
			GPlatesModel::PropertyName::create_gml("validTime");

	if (!feature.is_valid() ||
		feature->feature_type() != VGP_TYPE)
	{
		return boost::none;
	}

	boost::optional<GPlatesPropertyValues::GmlPoint::non_null_ptr_to_const_type> pole_position =
			GPlatesModel::get_property_value<GPlatesPropertyValues::GmlPoint>(feature, POLE_POSITION);
	if (!pole_position)
	{
		return boost::none;
	}

	Pole pole;
	pole.feature = feature;
	pole.feature_id = feature->feature_id().get().qstring();
	pole.pole = pole_position.get()->get_point();

	boost::optional<GPlatesPropertyValues::GmlPoint::non_null_ptr_to_const_type> site_position =
			GPlatesModel::get_property_value<GPlatesPropertyValues::GmlPoint>(feature, SITE_POSITION);
	if (site_position)
	{
		pole.site = site_position.get()->get_point();
	}

	boost::optional<GPlatesPropertyValues::XsString::non_null_ptr_to_const_type> name =
			GPlatesModel::get_property_value<GPlatesPropertyValues::XsString>(feature, NAME);
	if (name)
	{
		pole.name = name.get()->get_value().get().qstring();
	}

	boost::optional<GPlatesPropertyValues::GpmlPlateId::non_null_ptr_to_const_type> plate_id =
			GPlatesModel::get_property_value<GPlatesPropertyValues::GpmlPlateId>(feature, PLATE_ID);
	if (plate_id)
	{
		pole.plate_id = plate_id.get()->get_value();
		pole.has_plate_id = true;
	}

	pole.age = get_double_property(feature, AVERAGE_AGE);

	pole.a95 = get_double_property(feature, POLE_A95);
	if (pole.a95 && pole.a95.get() < 0)
	{
		pole.a95 = boost::none;
	}

	// Age range: from a "A-B Ma" name prefix (how most compilations record it), else from a
	// bounded valid time.
	const QRegularExpressionMatch match = age_range_prefix_regex().match(pole.name);
	if (match.hasMatch())
	{
		double first = match.captured(1).toDouble();
		double second = match.captured(2).toDouble();
		// "1.2-1.1 Ga" is in Ga, but some compilations write "1141-1139Ga" for Ma.
		if (match.captured(3) == "Ga" &&
			pole.age &&
			pole.age.get() > (std::max)(first, second) + 1e-6)
		{
			first *= 1000;
			second *= 1000;
		}
		pole.age_older = (std::max)(first, second);
		pole.age_younger = (std::min)(first, second);
	}
	else
	{
		boost::optional<GPlatesPropertyValues::GmlTimePeriod::non_null_ptr_to_const_type> valid_time =
				GPlatesModel::get_property_value<GPlatesPropertyValues::GmlTimePeriod>(feature, VALID_TIME);
		if (valid_time)
		{
			const GPlatesPropertyValues::GeoTimeInstant begin = valid_time.get()->begin()->get_time_position();
			const GPlatesPropertyValues::GeoTimeInstant end = valid_time.get()->end()->get_time_position();
			if (begin.is_real() && end.is_real())
			{
				pole.age_older = begin.value();
				pole.age_younger = end.value();
			}
		}
	}

	// A range that does not contain the average age is not about this pole's age.
	if (pole.age && pole.age_older && pole.age_younger &&
		(pole.age.get() > pole.age_older.get() + 1e-6 || pole.age.get() < pole.age_younger.get() - 1e-6))
	{
		pole.age_older = boost::none;
		pole.age_younger = boost::none;
	}

	return pole;
}


QString
GPlatesAppLogic::PoleFit::get_short_name(
		const QString &name)
{
	QString short_name = name;
	short_name.remove(age_range_prefix_regex());
	short_name.remove(pole_suffix_regex());
	short_name = short_name.trimmed();

	return short_name.isEmpty() ? name.trimmed() : short_name;
}


boost::optional<GPlatesMaths::FiniteRotation>
GPlatesAppLogic::PoleFit::get_plate_rotation(
		ReconstructionLayerProxy &reconstruction_layer_proxy,
		const double &time,
		GPlatesModel::integer_plate_id_type plate_id,
		GPlatesModel::integer_plate_id_type anchor_plate_id)
{
	const ReconstructionTree::non_null_ptr_to_const_type tree =
			reconstruction_layer_proxy.get_reconstruction_tree(time, anchor_plate_id);

	// Not 'get_composed_absolute_rotation()', which gives the identity for a plate the tree does
	// not describe - a pole on such a plate would look like it is fitted at its present position.
	return tree->get_composed_absolute_rotation_or_none(plate_id);
}


GPlatesAppLogic::PoleFit::FitClass
GPlatesAppLogic::PoleFit::classify(
		const double &misfit,
		const boost::optional<double> &a95)
{
	if (!a95 || a95.get() <= 0)
	{
		return NO_A95;
	}

	if (misfit <= a95.get())
	{
		return INSIDE_A95;
	}

	if (misfit <= 2 * a95.get())
	{
		return WITHIN_2_A95;
	}

	return OUTSIDE_2_A95;
}


GPlatesAppLogic::PoleFit::Fit
GPlatesAppLogic::PoleFit::compute_fit(
		const Pole &pole,
		ReconstructionLayerProxy &reconstruction_layer_proxy,
		GPlatesModel::integer_plate_id_type anchor_plate_id,
		bool either_pole)
{
	Fit fit;

	if (!pole.age)
	{
		return fit;
	}

	const boost::optional<GPlatesMaths::FiniteRotation> rotation =
			get_plate_rotation(reconstruction_layer_proxy, pole.age.get(), pole.plate_id, anchor_plate_id);
	if (!rotation)
	{
		return fit;
	}

	fit.fitted = true;
	fit.rotation = rotation.get();
	fit.reconstructed_pole = rotation.get() * pole.pole;
	if (pole.site)
	{
		fit.reconstructed_site = rotation.get() * pole.site.get();
	}

	fit.misfit = get_distance_degrees(fit.reconstructed_pole, GPlatesMaths::PointOnSphere::north_pole);
	if (either_pole && fit.misfit > 90.0)
	{
		fit.reversed = true;
		fit.misfit = 180.0 - fit.misfit;
		fit.reconstructed_pole = GPlatesMaths::get_antipodal_point(fit.reconstructed_pole);
	}

	fit.fit_class = classify(fit.misfit, pole.a95);
	if (pole.a95 && pole.a95.get() > 0)
	{
		fit.ratio = fit.misfit / pole.a95.get();
	}

	return fit;
}


std::vector<GPlatesAppLogic::PoleFit::ApwpPoint>
GPlatesAppLogic::PoleFit::compute_model_apwp(
		ReconstructionLayerProxy &reconstruction_layer_proxy,
		GPlatesModel::integer_plate_id_type plate_id,
		GPlatesModel::integer_plate_id_type anchor_plate_id,
		const double &max_age,
		const double &step)
{
	std::vector<ApwpPoint> path;
	if (step <= 0 || max_age < 0)
	{
		return path;
	}

	const int num_steps = static_cast<int>(std::floor(max_age / step + 1e-6));
	for (int n = 0; n <= num_steps; ++n)
	{
		const double age = n * step;
		const boost::optional<GPlatesMaths::FiniteRotation> rotation =
				get_plate_rotation(reconstruction_layer_proxy, age, plate_id, anchor_plate_id);
		if (!rotation)
		{
			continue;
		}

		const ApwpPoint point = { age, GPlatesMaths::get_reverse(rotation.get()) * GPlatesMaths::PointOnSphere::north_pole };
		path.push_back(point);
	}

	return path;
}


std::vector<GPlatesAppLogic::PoleFit::PaleolatitudePoint>
GPlatesAppLogic::PoleFit::compute_model_paleolatitudes(
		ReconstructionLayerProxy &reconstruction_layer_proxy,
		GPlatesModel::integer_plate_id_type plate_id,
		GPlatesModel::integer_plate_id_type anchor_plate_id,
		const GPlatesMaths::PointOnSphere &site,
		const double &max_age,
		const double &step)
{
	std::vector<PaleolatitudePoint> latitudes;
	if (step <= 0 || max_age < 0)
	{
		return latitudes;
	}

	const int num_steps = static_cast<int>(std::floor(max_age / step + 1e-6));
	for (int n = 0; n <= num_steps; ++n)
	{
		const double age = n * step;
		const boost::optional<GPlatesMaths::FiniteRotation> rotation =
				get_plate_rotation(reconstruction_layer_proxy, age, plate_id, anchor_plate_id);
		if (!rotation)
		{
			continue;
		}

		const GPlatesMaths::PointOnSphere reconstructed_site = rotation.get() * site;
		const PaleolatitudePoint point =
				{ age, 90.0 - get_distance_degrees(reconstructed_site, GPlatesMaths::PointOnSphere::north_pole) };
		latitudes.push_back(point);
	}

	return latitudes;
}


double
GPlatesAppLogic::PoleFit::get_observed_paleolatitude(
		const GPlatesMaths::PointOnSphere &site,
		const GPlatesMaths::PointOnSphere &pole)
{
	return 90.0 - get_distance_degrees(site, pole);
}


double
GPlatesAppLogic::PoleFit::get_distance_degrees(
		const GPlatesMaths::PointOnSphere &a,
		const GPlatesMaths::PointOnSphere &b)
{
	// atan2 of |cross| and dot is accurate for small and near-antipodal distances alike.
	const GPlatesMaths::Vector3D cross_product = GPlatesMaths::cross(a.position_vector(), b.position_vector());
	const double sin_angle = cross_product.magnitude().dval();
	const double cos_angle = GPlatesMaths::dot(a.position_vector(), b.position_vector()).dval();

	return GPlatesMaths::convert_rad_to_deg(std::atan2(sin_angle, cos_angle));
}
