#pragma once
// SCENE_EXPORTER: 4x4 transforms in Daz's convention: row vectors
// (world = local * M), translation in the last row, centimeters, Y up.

class DzMatrix3;

struct DzSceneMatrix
{
	double m[4][4];

	DzSceneMatrix();  // identity

	static DzSceneMatrix fromDaz(const DzMatrix3& matrix);

	/// Applies this, then other: (this * other) in row-vector order
	DzSceneMatrix then(const DzSceneMatrix& other) const;

	/// Affine inverse. Returns identity and sets ok = false when singular.
	DzSceneMatrix inverse(bool* ok = nullptr) const;

	bool isIdentity(double tolerance = 1e-6) const;

	/// Translation, rotation (quaternion x, y, z, w) and per-axis scale.
	/// Shear, if any, is dropped from the decomposed values; the matrix keeps it.
	void decompose(double translation[3], double rotation[4], double scale[3]) const;
};
