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
#include <QObject>

#include "GeologicalTimescale.h"


namespace
{
	enum LevelBits
	{
		ERA_LEVEL = 1 << GPlatesGui::GeologicalTimescale::ERA_LEVEL,
		PERIOD_LEVEL = 1 << GPlatesGui::GeologicalTimescale::PERIOD_LEVEL,
		EPOCH_LEVEL = 1 << GPlatesGui::GeologicalTimescale::EPOCH_LEVEL
	};

	struct UnitRecord
	{
		const char *name;  // UTF-8
		const char *short_name;
		const char *symbol;
		const char *rank;
		const char *parents;
		double begin;
		double begin_uncertainty;
		bool begin_is_approximate;
		double end;
		double end_uncertainty;
		bool end_is_approximate;
		unsigned int rgb;
		unsigned int levels;  // LevelBits: the levels at which this unit is drawn
	};

	/**
	 * Source: International Commission on Stratigraphy, International Chronostratigraphic Chart
	 * v2026/06 (Cohen, K.M., Harper, D.A.T., Gibbard, P.L. & Car, N. (2025, updated), The ICS
	 * International Chronostratigraphic Chart this decade, Episodes 48: 105-115,
	 * https://doi.org/10.18814/epiiugs/2025/025001), licensed CC BY 4.0.
	 * Ages and colours are taken from the chart's authoritative data, chart.ttl in
	 * https://github.com/i-c-stratigraphy/chart (release v2026-06.10; the chart at
	 * https://stratigraphy.org/chart is generated from it): time:hasBeginning/hasEnd (gtsd:inMYA,
	 * schema:marginOfError, skos:note "uncertain" = "~") and schema:color (the chart's RGB).
	 * One fix: chart.ttl gives Ludlow's end as 419.62 Ma (the end of the Silurian); here it is
	 * 422.7 +/-1.6 Ma, the base of the Pridoli, as on the chart (and Ludfordian's end in chart.ttl).
	 * Checked against https://stratigraphy.org/ICSchart/ChronostratChart2026-06.pdf (ages), and the
	 * Phanerozoic periods also against Macrostrat's "international periods" (ages and colours).
	 *
	 * Numeric ages changed since the widely used v2023/09 chart (checked against its PDF): v2024/12
	 * revised several (base Cretaceous ~145.0 -> 143.1, Neogene
	 * 23.03 -> 23.04, Devonian 419.2 -> 419.62, Carboniferous 358.9 -> 358.86, Silurian
	 * 443.8 -> 443.1, Ordovician 485.4 -> 486.85 Ma), v2026/06 moved the Lopingian to 259.857 and the
	 * Middle Triassic to 247.0 Ma.
	 *
	 * Epochs are named in time terms (Early/Middle/Late Cretaceous for the chart's Lower/Upper
	 * series). Short names and symbols are ours; the symbols follow the chart's codes where they
	 * are readable (K2, J1, O3, ...).
	 *
	 * Eras, then periods, then epochs, each old to young (the Archean eras and the Hadean are drawn
	 * at every level, the Proterozoic periods at the period and epoch levels).
	 */
	const UnitRecord UNIT_RECORDS[] =
	{
		{ "Hadean", "Hadean", "Hd", "Eon", "", 4567.0, 0.0, false, 4031.0, 3.0, false, 0xAE027E, ERA_LEVEL|PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Eoarchean", "Eoarch.", "EA", "Era", "Archean", 4031.0, 3.0, false, 3600.0, 0.0, false, 0xDA037F, ERA_LEVEL|PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Paleoarchean", "Paleoarch.", "PA", "Era", "Archean", 3600.0, 0.0, false, 3200.0, 0.0, false, 0xF4449F, ERA_LEVEL|PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Mesoarchean", "Mesoarch.", "MA", "Era", "Archean", 3200.0, 0.0, false, 2800.0, 0.0, false, 0xF768A9, ERA_LEVEL|PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Neoarchean", "Neoarch.", "NA", "Era", "Archean", 2800.0, 0.0, false, 2500.0, 0.0, false, 0xF99BC1, ERA_LEVEL|PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Paleoproterozoic", "Paleoprot.", "PP", "Era", "Proterozoic", 2500.0, 0.0, false, 1600.0, 0.0, false, 0xF74370, ERA_LEVEL },
		{ "Mesoproterozoic", "Mesoprot.", "MP", "Era", "Proterozoic", 1600.0, 0.0, false, 1000.0, 0.0, false, 0xFDB462, ERA_LEVEL },
		{ "Neoproterozoic", "Neoprot.", "NP", "Era", "Proterozoic", 1000.0, 0.0, false, 538.8, 0.6, false, 0xFEB342, ERA_LEVEL },
		{ "Paleozoic", "Paleoz.", "Pz", "Era", "Phanerozoic", 538.8, 0.6, false, 251.902, 0.024, false, 0x99C08D, ERA_LEVEL },
		{ "Mesozoic", "Mesoz.", "Mz", "Era", "Phanerozoic", 251.902, 0.024, false, 66.00, 0.0, false, 0x67C5CA, ERA_LEVEL },
		{ "Cenozoic", "Cenoz.", "Cz", "Era", "Phanerozoic", 66.00, 0.0, false, 0.0, 0.0, false, 0xF2F91D, ERA_LEVEL },
		{ "Siderian", "Sider.", "Sd", "Period", "Paleoproterozoic, Proterozoic", 2500.0, 0.0, false, 2300.0, 0.0, false, 0xF74F7C, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Rhyacian", "Rhyac.", "Rh", "Period", "Paleoproterozoic, Proterozoic", 2300.0, 0.0, false, 2050.0, 0.0, false, 0xF75B89, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Orosirian", "Orosir.", "Or", "Period", "Paleoproterozoic, Proterozoic", 2050.0, 0.0, false, 1800.0, 0.0, false, 0xF76898, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Statherian", "Stath.", "Sth", "Period", "Paleoproterozoic, Proterozoic", 1800.0, 0.0, false, 1600.0, 0.0, false, 0xF875A7, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Calymmian", "Calym.", "Ca", "Period", "Mesoproterozoic, Proterozoic", 1600.0, 0.0, false, 1400.0, 0.0, false, 0xFDC07A, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Ectasian", "Ectas.", "Ec", "Period", "Mesoproterozoic, Proterozoic", 1400.0, 0.0, false, 1200.0, 0.0, false, 0xFDCC8A, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Stenian", "Sten.", "St", "Period", "Mesoproterozoic, Proterozoic", 1200.0, 0.0, false, 1000.0, 0.0, false, 0xFED99A, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Tonian", "Ton.", "To", "Period", "Neoproterozoic, Proterozoic", 1000.0, 0.0, false, 720.0, 0.0, true, 0xFEBF4E, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Cryogenian", "Cryog.", "Cr", "Period", "Neoproterozoic, Proterozoic", 720.0, 0.0, true, 635.0, 0.0, true, 0xFECC5C, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Ediacaran", "Ediac.", "Ed", "Period", "Neoproterozoic, Proterozoic", 635.0, 0.0, true, 538.8, 0.6, false, 0xFED96A, PERIOD_LEVEL|EPOCH_LEVEL },
		{ "Cambrian", "Camb.", "\xd0\x84", "Period", "Paleozoic, Phanerozoic", 538.8, 0.6, false, 486.85, 1.5, false, 0x7FA056, PERIOD_LEVEL },
		{ "Ordovician", "Ord.", "O", "Period", "Paleozoic, Phanerozoic", 486.85, 1.5, false, 443.1, 1.0, false, 0x009270, PERIOD_LEVEL },
		{ "Silurian", "Sil.", "S", "Period", "Paleozoic, Phanerozoic", 443.1, 1.0, false, 419.62, 1.36, false, 0xB3E1B6, PERIOD_LEVEL },
		{ "Devonian", "Dev.", "D", "Period", "Paleozoic, Phanerozoic", 419.62, 1.36, false, 358.86, 0.19, false, 0xCB8C37, PERIOD_LEVEL },
		{ "Carboniferous", "Carb.", "C", "Period", "Paleozoic, Phanerozoic", 358.86, 0.19, false, 298.9, 0.15, false, 0x67A599, PERIOD_LEVEL },
		{ "Permian", "Perm.", "P", "Period", "Paleozoic, Phanerozoic", 298.9, 0.15, false, 251.902, 0.024, false, 0xF04028, PERIOD_LEVEL },
		{ "Triassic", "Trias.", "T", "Period", "Mesozoic, Phanerozoic", 251.902, 0.024, false, 201.4, 0.2, false, 0x812B92, PERIOD_LEVEL },
		{ "Jurassic", "Jur.", "J", "Period", "Mesozoic, Phanerozoic", 201.4, 0.2, false, 143.1, 0.6, false, 0x34B2C9, PERIOD_LEVEL },
		{ "Cretaceous", "Cret.", "K", "Period", "Mesozoic, Phanerozoic", 143.1, 0.6, false, 66.00, 0.0, false, 0x7FC64E, PERIOD_LEVEL },
		{ "Paleogene", "Paleog.", "Pg", "Period", "Cenozoic, Phanerozoic", 66.00, 0.0, false, 23.04, 0.0, false, 0xFD9A52, PERIOD_LEVEL },
		{ "Neogene", "Neog.", "N", "Period", "Cenozoic, Phanerozoic", 23.04, 0.0, false, 2.58, 0.0, false, 0xFFE619, PERIOD_LEVEL },
		{ "Quaternary", "Quat.", "Q", "Period", "Cenozoic, Phanerozoic", 2.58, 0.0, false, 0.0, 0.0, false, 0xF9F97F, PERIOD_LEVEL },
		{ "Terreneuvian", "Terren.", "\xd0\x84" "1", "Epoch", "Cambrian, Paleozoic, Phanerozoic", 538.8, 0.6, false, 521.0, 0.0, true, 0x8CB06C, EPOCH_LEVEL },
		{ "Cambrian Epoch 2", "Epoch 2", "\xd0\x84" "2", "Epoch", "Cambrian, Paleozoic, Phanerozoic", 521.0, 0.0, true, 506.5, 0.0, true, 0x99C078, EPOCH_LEVEL },
		{ "Miaolingian", "Miaol.", "\xd0\x84" "3", "Epoch", "Cambrian, Paleozoic, Phanerozoic", 506.5, 0.0, true, 497.0, 0.0, true, 0xA6CF86, EPOCH_LEVEL },
		{ "Furongian", "Furong.", "\xd0\x84" "4", "Epoch", "Cambrian, Paleozoic, Phanerozoic", 497.0, 0.0, true, 486.85, 1.5, false, 0xB3E095, EPOCH_LEVEL },
		{ "Early Ordovician", "E. Ord.", "O1", "Epoch", "Ordovician, Paleozoic, Phanerozoic", 486.85, 1.5, false, 471.3, 1.4, false, 0x1A9D6F, EPOCH_LEVEL },
		{ "Middle Ordovician", "M. Ord.", "O2", "Epoch", "Ordovician, Paleozoic, Phanerozoic", 471.3, 1.4, false, 458.2, 0.7, false, 0x4DB47E, EPOCH_LEVEL },
		{ "Late Ordovician", "L. Ord.", "O3", "Epoch", "Ordovician, Paleozoic, Phanerozoic", 458.2, 0.7, false, 443.1, 1.0, false, 0x7FCA93, EPOCH_LEVEL },
		{ "Llandovery", "Lland.", "S1", "Epoch", "Silurian, Paleozoic, Phanerozoic", 443.1, 1.0, false, 432.9, 1.2, false, 0x99D7B3, EPOCH_LEVEL },
		{ "Wenlock", "Wenl.", "S2", "Epoch", "Silurian, Paleozoic, Phanerozoic", 432.9, 1.2, false, 426.7, 1.5, false, 0xB3E1C2, EPOCH_LEVEL },
		{ "Ludlow", "Ludl.", "S3", "Epoch", "Silurian, Paleozoic, Phanerozoic", 426.7, 1.5, false, 422.7, 1.6, false, 0xBFE6CF, EPOCH_LEVEL },
		{ "Pridoli", "Prid.", "S4", "Epoch", "Silurian, Paleozoic, Phanerozoic", 422.7, 1.6, false, 419.62, 1.36, false, 0xE6F5E1, EPOCH_LEVEL },
		{ "Early Devonian", "E. Dev.", "D1", "Epoch", "Devonian, Paleozoic, Phanerozoic", 419.62, 1.36, false, 393.47, 0.99, false, 0xE5AC4D, EPOCH_LEVEL },
		{ "Middle Devonian", "M. Dev.", "D2", "Epoch", "Devonian, Paleozoic, Phanerozoic", 393.47, 0.99, false, 382.31, 1.36, false, 0xF1C868, EPOCH_LEVEL },
		{ "Late Devonian", "L. Dev.", "D3", "Epoch", "Devonian, Paleozoic, Phanerozoic", 382.31, 1.36, false, 358.86, 0.19, false, 0xF1E19D, EPOCH_LEVEL },
		{ "Early Mississippian", "E. Miss.", "Ms1", "Epoch", "Mississippian, Carboniferous, Paleozoic, Phanerozoic", 358.86, 0.19, false, 346.7, 0.4, false, 0x80AB6C, EPOCH_LEVEL },
		{ "Middle Mississippian", "M. Miss.", "Ms2", "Epoch", "Mississippian, Carboniferous, Paleozoic, Phanerozoic", 346.7, 0.4, false, 330.3, 0.4, false, 0x99B46C, EPOCH_LEVEL },
		{ "Late Mississippian", "L. Miss.", "Ms3", "Epoch", "Mississippian, Carboniferous, Paleozoic, Phanerozoic", 330.3, 0.4, false, 323.4, 0.4, false, 0xB3BE6C, EPOCH_LEVEL },
		{ "Early Pennsylvanian", "E. Penn.", "Pn1", "Epoch", "Pennsylvanian, Carboniferous, Paleozoic, Phanerozoic", 323.4, 0.4, false, 315.2, 0.2, false, 0x8CBEB4, EPOCH_LEVEL },
		{ "Middle Pennsylvanian", "M. Penn.", "Pn2", "Epoch", "Pennsylvanian, Carboniferous, Paleozoic, Phanerozoic", 315.2, 0.2, false, 307.0, 0.1, false, 0xA6C7B7, EPOCH_LEVEL },
		{ "Late Pennsylvanian", "L. Penn.", "Pn3", "Epoch", "Pennsylvanian, Carboniferous, Paleozoic, Phanerozoic", 307.0, 0.1, false, 298.9, 0.15, false, 0xBFD0BA, EPOCH_LEVEL },
		{ "Cisuralian", "Cisur.", "P1", "Epoch", "Permian, Paleozoic, Phanerozoic", 298.9, 0.15, false, 274.4, 0.4, false, 0xEF5845, EPOCH_LEVEL },
		{ "Guadalupian", "Guad.", "P2", "Epoch", "Permian, Paleozoic, Phanerozoic", 274.4, 0.4, false, 259.857, 0.084, false, 0xFB745C, EPOCH_LEVEL },
		{ "Lopingian", "Loping.", "P3", "Epoch", "Permian, Paleozoic, Phanerozoic", 259.857, 0.084, false, 251.902, 0.024, false, 0xFBA794, EPOCH_LEVEL },
		{ "Early Triassic", "E. Trias.", "T1", "Epoch", "Triassic, Mesozoic, Phanerozoic", 251.902, 0.024, false, 247.0, 0.0, false, 0x983999, EPOCH_LEVEL },
		{ "Middle Triassic", "M. Trias.", "T2", "Epoch", "Triassic, Mesozoic, Phanerozoic", 247.0, 0.0, false, 237.0, 0.0, true, 0xB168B1, EPOCH_LEVEL },
		{ "Late Triassic", "L. Trias.", "T3", "Epoch", "Triassic, Mesozoic, Phanerozoic", 237.0, 0.0, true, 201.4, 0.2, false, 0xBD8CC3, EPOCH_LEVEL },
		{ "Early Jurassic", "E. Jur.", "J1", "Epoch", "Jurassic, Mesozoic, Phanerozoic", 201.4, 0.2, false, 174.7, 0.8, false, 0x42AED0, EPOCH_LEVEL },
		{ "Middle Jurassic", "M. Jur.", "J2", "Epoch", "Jurassic, Mesozoic, Phanerozoic", 174.7, 0.8, false, 161.5, 1.0, false, 0x80CFD8, EPOCH_LEVEL },
		{ "Late Jurassic", "L. Jur.", "J3", "Epoch", "Jurassic, Mesozoic, Phanerozoic", 161.5, 1.0, false, 143.1, 0.6, false, 0xB3E3EE, EPOCH_LEVEL },
		{ "Early Cretaceous", "E. Cret.", "K1", "Epoch", "Cretaceous, Mesozoic, Phanerozoic", 143.1, 0.6, false, 100.5, 0.1, false, 0x8CCD57, EPOCH_LEVEL },
		{ "Late Cretaceous", "L. Cret.", "K2", "Epoch", "Cretaceous, Mesozoic, Phanerozoic", 100.5, 0.1, false, 66.00, 0.0, false, 0xA6D84A, EPOCH_LEVEL },
		{ "Paleocene", "Paleoc.", "Pal", "Epoch", "Paleogene, Cenozoic, Phanerozoic", 66.00, 0.0, false, 56.00, 0.0, false, 0xFDA75F, EPOCH_LEVEL },
		{ "Eocene", "Eoc.", "Eoc", "Epoch", "Paleogene, Cenozoic, Phanerozoic", 56.00, 0.0, false, 33.9, 0.0, false, 0xFDB46C, EPOCH_LEVEL },
		{ "Oligocene", "Olig.", "Oli", "Epoch", "Paleogene, Cenozoic, Phanerozoic", 33.9, 0.0, false, 23.04, 0.0, false, 0xFEC07A, EPOCH_LEVEL },
		{ "Miocene", "Mio.", "Mio", "Epoch", "Neogene, Cenozoic, Phanerozoic", 23.04, 0.0, false, 5.333, 0.0, false, 0xFFFF00, EPOCH_LEVEL },
		{ "Pliocene", "Plio.", "Pli", "Epoch", "Neogene, Cenozoic, Phanerozoic", 5.333, 0.0, false, 2.58, 0.0, false, 0xFFFF99, EPOCH_LEVEL },
		{ "Pleistocene", "Pleist.", "Ple", "Epoch", "Quaternary, Cenozoic, Phanerozoic", 2.58, 0.0, false, 0.0117, 0.0, false, 0xFFEFAF, EPOCH_LEVEL },
		{ "Holocene", "Holo.", "H", "Epoch", "Quaternary, Cenozoic, Phanerozoic", 0.0117, 0.0, false, 0.0, 0.0, false, 0xFEEBD2, EPOCH_LEVEL },
	};

	const char *const CHART_VERSION = "ICS chart v2026/06";


	std::vector<GPlatesGui::GeologicalTimescale::Unit>
	make_units(
			GPlatesGui::GeologicalTimescale::Level level)
	{
		std::vector<GPlatesGui::GeologicalTimescale::Unit> units;
		for (const UnitRecord &record : UNIT_RECORDS)
		{
			if ((record.levels & (1u << level)) == 0)
			{
				continue;
			}

			GPlatesGui::GeologicalTimescale::Unit unit;
			unit.name = QString::fromUtf8(record.name);
			unit.short_name = QString::fromUtf8(record.short_name);
			unit.symbol = QString::fromUtf8(record.symbol);
			unit.rank = QString::fromUtf8(record.rank);
			unit.parents = QString::fromUtf8(record.parents);
			unit.begin = record.begin;
			unit.begin_uncertainty = record.begin_uncertainty;
			unit.begin_is_approximate = record.begin_is_approximate;
			unit.end = record.end;
			unit.end_uncertainty = record.end_uncertainty;
			unit.end_is_approximate = record.end_is_approximate;
			unit.colour = QColor((record.rgb >> 16) & 0xff, (record.rgb >> 8) & 0xff, record.rgb & 0xff);
			units.push_back(unit);
		}

		// Young to old.
		std::sort(units.begin(), units.end(),
				[](const GPlatesGui::GeologicalTimescale::Unit &a, const GPlatesGui::GeologicalTimescale::Unit &b)
				{
					return a.end < b.end;
				});

		return units;
	}
}


const std::vector<GPlatesGui::GeologicalTimescale::Unit> &
GPlatesGui::GeologicalTimescale::get_units(
		Level level)
{
	static const std::vector<Unit> UNITS[NUM_LEVELS] =
	{
		make_units(ERA_LEVEL),
		make_units(PERIOD_LEVEL),
		make_units(EPOCH_LEVEL)
	};

	return UNITS[(level >= 0 && level < NUM_LEVELS) ? level : ERA_LEVEL];
}


const GPlatesGui::GeologicalTimescale::Unit *
GPlatesGui::GeologicalTimescale::find_unit(
		Level level,
		const double &age)
{
	const std::vector<Unit> &units = get_units(level);
	if (units.empty() ||
		age < units.front().end ||
		age > units.back().begin)
	{
		return NULL;
	}

	// The first unit (young to old) whose older boundary is at or beyond the age.
	std::vector<Unit>::const_iterator iter = std::lower_bound(
			units.begin(), units.end(), age,
			[](const Unit &unit, const double &age_)
			{
				return unit.begin < age_;
			});

	return (iter != units.end()) ? &*iter : NULL;
}


QString
GPlatesGui::GeologicalTimescale::get_chart_version()
{
	return QString::fromLatin1(CHART_VERSION);
}


QString
GPlatesGui::GeologicalTimescale::format_boundary_age(
		const double &age,
		const double &uncertainty,
		bool is_approximate)
{
	QString text = QString::number(age, 'g', 8);
	if (is_approximate)
	{
		text.prepend(QChar('~'));
	}
	if (uncertainty > 0)
	{
		text += QString::fromUtf8(" \xc2\xb1") + QString::number(uncertainty, 'g', 6);
	}

	return text;
}
