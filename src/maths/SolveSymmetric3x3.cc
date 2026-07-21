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

#include <cmath>

#include "SolveSymmetric3x3.h"


boost::optional<GPlatesMaths::SolveSymmetric3x3::Solution>
GPlatesMaths::SolveSymmetric3x3::solve(
		double m00, double m11, double m22,
		double m01, double m02, double m12,
		double b0, double b1, double b2,
		double det_eps)
{
	// Cofactors of the symmetric 3x3 matrix
	//   [ m00 m01 m02 ]
	//   [ m01 m11 m12 ]
	//   [ m02 m12 m22 ]
	const double c00 = m11 * m22 - m12 * m12;
	const double c01 = -(m01 * m22 - m12 * m02);
	const double c02 = m01 * m12 - m11 * m02;
	const double c11 = m00 * m22 - m02 * m02;
	const double c12 = -(m00 * m12 - m01 * m02);
	const double c22 = m00 * m11 - m01 * m01;

	const double det = m00 * c00 + m01 * c01 + m02 * c02;
	if (std::fabs(det) <= det_eps)
	{
		return boost::none;
	}

	const double inv_det = 1.0 / det;

	// Symmetric inverse (cofactor matrix is symmetric, no transpose needed).
	const double i00 = c00 * inv_det;
	const double i01 = c01 * inv_det;
	const double i02 = c02 * inv_det;
	const double i11 = c11 * inv_det;
	const double i12 = c12 * inv_det;
	const double i22 = c22 * inv_det;

	Solution result;
	result.x = i00 * b0 + i01 * b1 + i02 * b2;
	result.y = i01 * b0 + i11 * b1 + i12 * b2;
	result.z = i02 * b0 + i12 * b1 + i22 * b2;
	return result;
}
