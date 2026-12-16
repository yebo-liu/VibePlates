/**
 * \file
 * The geological timescale (eras, periods and epochs, back to the Hadean) with the official
 * colours of the International Chronostratigraphic Chart, for drawing a timescale band.
 *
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

#ifndef GPLATES_GUI_GEOLOGICALTIMESCALE_H
#define GPLATES_GUI_GEOLOGICALTIMESCALE_H

#include <vector>
#include <QColor>
#include <QString>


namespace GPlatesGui
{
	namespace GeologicalTimescale
	{
		/**
		 * How finely the timescale is divided.
		 *
		 * The Precambrian has no epochs, and the Archean and Hadean no periods, so at the finer
		 * levels those times use the finest unit they have (eg, Proterozoic periods at the epoch
		 * level, Archean eras at all levels).
		 */
		enum Level
		{
			ERA_LEVEL,
			PERIOD_LEVEL,
			EPOCH_LEVEL,

			NUM_LEVELS
		};


		/**
		 * One chronostratigraphic unit (in time terms: Early/Middle/Late, not Lower/Middle/Upper).
		 */
		struct Unit
		{
			//! Full name, eg "Late Cretaceous".
			QString name;
			//! Abbreviated name, eg "L. Cret.".
			QString short_name;
			//! Symbol, eg "K2".
			QString symbol;
			//! "Eon", "Era", "Period" or "Epoch".
			QString rank;
			//! The units it belongs to, smallest first, eg "Cretaceous, Mesozoic, Phanerozoic".
			QString parents;

			//! Older boundary (Ma).
			double begin;
			//! Uncertainty (+/- Myr) of the older boundary, 0 if none is given.
			double begin_uncertainty;
			//! Whether the older boundary is approximate ("~" on the chart).
			bool begin_is_approximate;

			//! Younger boundary (Ma).
			double end;
			double end_uncertainty;
			bool end_is_approximate;

			//! The chart colour.
			QColor colour;
		};


		/**
		 * The units at @a level, ordered young to old. They tile 0-4567 Ma without gaps.
		 */
		const std::vector<Unit> &
		get_units(
				Level level);


		/**
		 * The unit at @a level that contains @a age (Ma), or NULL if @a age is outside 0-4567 Ma.
		 */
		const Unit *
		find_unit(
				Level level,
				const double &age);


		/**
		 * Which chart the data comes from, eg "ICS chart v2026/06".
		 */
		QString
		get_chart_version();


		/**
		 * A boundary age as written on the chart, eg "~635", "143.1 ±0.6", "66.0".
		 */
		QString
		format_boundary_age(
				const double &age,
				const double &uncertainty,
				bool is_approximate);
	}
}

#endif // GPLATES_GUI_GEOLOGICALTIMESCALE_H
