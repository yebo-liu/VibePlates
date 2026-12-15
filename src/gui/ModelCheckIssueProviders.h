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

#ifndef GPLATES_GUI_MODELCHECKISSUEPROVIDERS_H
#define GPLATES_GUI_MODELCHECKISSUEPROVIDERS_H


namespace GPlatesPresentation
{
	class ViewState;
}

namespace GPlatesGui
{
	/**
	 * Registers the model-check issue providers with the Problems panel's registry
	 * (@a GPlatesAppLogic::ModelIssueRegistry):
	 *
	 *  - "Crust ownership" (category "Crust"): reconstructed polygons of the visible reconstruct
	 *    layers (continental crust, COBs, coastlines...) that sit on a plate polygon whose plate
	 *    moves more than 2 cm/yr relative to their own plate (the plate_models toolkit's
	 *    own.py/owncheck.py rule), with the fraction of area on the wrong host.
	 *
	 *  - "Kinematics" (category "Kinematics"): violations of the kinematic rules at plate
	 *    boundaries and on plates (convergence sign, absolute flow at trenches, plate speed, ridge
	 *    obliquity, transform parallelism) - with the rules and thresholds of the Kinematic
	 *    Consistency draw style of the first visible layer that uses one, otherwise those of the
	 *    Default style (only the convergence-sign checks).
	 *
	 * Call once at startup (the main window does).
	 */
	void
	register_model_check_issue_providers(
			GPlatesPresentation::ViewState &view_state);
}

#endif // GPLATES_GUI_MODELCHECKISSUEPROVIDERS_H
