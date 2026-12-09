#include "DzSceneTransform.h"

#include <cmath>

#include <dzmatrix3.h>

DzSceneMatrix::DzSceneMatrix()
{
	for (int row = 0; row < 4; row++)
	{
		for (int col = 0; col < 4; col++)
		{
			m[row][col] = row == col ? 1.0 : 0.0;
		}
	}
}

DzSceneMatrix DzSceneMatrix::fromDaz(const DzMatrix3& matrix)
{
	DzSceneMatrix out;
	for (int row = 0; row < 4; row++)
	{
		const float* values = matrix.rowPointer(row);
		out.m[row][0] = values[0];
		out.m[row][1] = values[1];
		out.m[row][2] = values[2];
		out.m[row][3] = row == 3 ? 1.0 : 0.0;
	}
	return out;
}

DzSceneMatrix DzSceneMatrix::then(const DzSceneMatrix& other) const
{
	DzSceneMatrix out;
	for (int row = 0; row < 4; row++)
	{
		for (int col = 0; col < 4; col++)
		{
			double sum = 0.0;
			for (int k = 0; k < 4; k++)
			{
				sum += m[row][k] * other.m[k][col];
			}
			out.m[row][col] = sum;
		}
	}
	return out;
}

DzSceneMatrix DzSceneMatrix::inverse(bool* ok) const
{
	const double (&a)[4][4] = m;
	const double det =
		a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
		a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
		a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
	DzSceneMatrix out;
	if (std::fabs(det) < 1e-12)
	{
		if (ok) *ok = false;
		return out;
	}
	const double inv = 1.0 / det;
	out.m[0][0] = (a[1][1] * a[2][2] - a[1][2] * a[2][1]) * inv;
	out.m[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) * inv;
	out.m[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * inv;
	out.m[1][0] = (a[1][2] * a[2][0] - a[1][0] * a[2][2]) * inv;
	out.m[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * inv;
	out.m[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * inv;
	out.m[2][0] = (a[1][0] * a[2][1] - a[1][1] * a[2][0]) * inv;
	out.m[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * inv;
	out.m[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * inv;
	for (int col = 0; col < 3; col++)
	{
		out.m[3][col] = -(a[3][0] * out.m[0][col] + a[3][1] * out.m[1][col] + a[3][2] * out.m[2][col]);
	}
	if (ok) *ok = true;
	return out;
}

bool DzSceneMatrix::isIdentity(double tolerance) const
{
	for (int row = 0; row < 4; row++)
	{
		for (int col = 0; col < 4; col++)
		{
			if (std::fabs(m[row][col] - (row == col ? 1.0 : 0.0)) > tolerance)
			{
				return false;
			}
		}
	}
	return true;
}

void DzSceneMatrix::decompose(double translation[3], double rotation[4], double scale[3]) const
{
	for (int i = 0; i < 3; i++)
	{
		translation[i] = m[3][i];
		scale[i] = std::sqrt(m[i][0] * m[i][0] + m[i][1] * m[i][1] + m[i][2] * m[i][2]);
	}
	const double det =
		m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
		m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
		m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	if (det < 0.0)
	{
		scale[0] = -scale[0];
	}

	// Rows are the rotated axes; the column-vector rotation matrix is its transpose
	double r[3][3];
	for (int row = 0; row < 3; row++)
	{
		for (int col = 0; col < 3; col++)
		{
			const double s = scale[row] != 0.0 ? scale[row] : 1.0;
			r[col][row] = m[row][col] / s;
		}
	}

	// Shepperd's method
	double x, y, z, w;
	const double trace = r[0][0] + r[1][1] + r[2][2];
	if (trace > 0.0)
	{
		const double s = std::sqrt(trace + 1.0) * 2.0;
		w = 0.25 * s;
		x = (r[2][1] - r[1][2]) / s;
		y = (r[0][2] - r[2][0]) / s;
		z = (r[1][0] - r[0][1]) / s;
	}
	else if (r[0][0] > r[1][1] && r[0][0] > r[2][2])
	{
		const double s = std::sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]) * 2.0;
		w = (r[2][1] - r[1][2]) / s;
		x = 0.25 * s;
		y = (r[0][1] + r[1][0]) / s;
		z = (r[0][2] + r[2][0]) / s;
	}
	else if (r[1][1] > r[2][2])
	{
		const double s = std::sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]) * 2.0;
		w = (r[0][2] - r[2][0]) / s;
		x = (r[0][1] + r[1][0]) / s;
		y = 0.25 * s;
		z = (r[1][2] + r[2][1]) / s;
	}
	else
	{
		const double s = std::sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]) * 2.0;
		w = (r[1][0] - r[0][1]) / s;
		x = (r[0][2] + r[2][0]) / s;
		y = (r[1][2] + r[2][1]) / s;
		z = 0.25 * s;
	}
	if (w < 0.0)
	{
		x = -x; y = -y; z = -z; w = -w;
	}
	rotation[0] = x;
	rotation[1] = y;
	rotation[2] = z;
	rotation[3] = w;
}
