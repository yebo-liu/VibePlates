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

#ifndef GPLATES_MATHS_SOLVESYMMETRIC3X3_H
#define GPLATES_MATHS_SOLVESYMMETRIC3X3_H

#include <boost/optional.hpp>


namespace GPlatesMaths
{
	/**
	 * Closed-form solver for a symmetric 3x3 linear system M x = b.
	 *
	 * No Eigen / boost::ublas dependency in this fork, and the only solve we need
	 * is for a fixed-size symmetric system (the moment-of-inertia tensor in the
	 * True Polar Wander layer's L = I omega step), so a tiny hand-rolled cofactor
	 * inverse keeps the dependency surface flat.
	 */
	namespace SolveSymmetric3x3
	{
		/**
		 * Solves M x = b for x, given a symmetric 3x3 matrix M and a 3-vector b.
		 *
		 * M is passed via its six independent entries: the three diagonal entries
		 * (m00, m11, m22) and the three above-diagonal off-diagonal entries
		 * (m01, m02, m12). The lower-diagonal entries are implied: m10 = m01,
		 * m20 = m02, m21 = m12.
		 *
		 * Returns boost::none if the matrix is singular (|det| <= det_eps).
		 * Otherwise returns the solution as a length-3 array.
		 */
		struct Solution
		{
			double x;
			double y;
			double z;
		};

		boost::optional<Solution>
		solve(
				double m00, double m11, double m22,
				double m01, double m02, double m12,
				double b0, double b1, double b2,
				double det_eps = 1.0e-30);
	}
}

#endif // GPLATES_MATHS_SOLVESYMMETRIC3X3_H
