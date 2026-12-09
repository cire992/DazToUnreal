#pragma once
// SCENE_EXPORTER: a plain static mesh and the FBX writer for it. No Daz Studio
// types here, so the writer can be tested on its own.

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qvector.h>

struct DzSceneVec3
{
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;

	DzSceneVec3() {}
	DzSceneVec3(double inX, double inY, double inZ) : x(inX), y(inY), z(inZ) {}
};

struct DzSceneMeshData
{
	QVector<DzSceneVec3> positions;
	// Polygon i uses corners polyStart[i] .. polyStart[i + 1] - 1
	QVector<int> polyStart;
	QVector<int> polyMaterial;
	QVector<int> cornerVertex;
	QVector<int> cornerUV;
	QVector<DzSceneVec3> cornerNormal;
	QVector<DzSceneVec3> uvs;  // z unused
	// Surface names in slot order (only surfaces that have polygons)
	QStringList surfaces;

	int getNumPolygons() const { return polyStart.size() > 0 ? polyStart.size() - 1 : 0; }

	/// The polygons on the given surfaces only, with unused vertices and UVs
	/// dropped. Corner normals are kept, so a split along a seam stays smooth.
	DzSceneMeshData subset(const QStringList& keepSurfaces) const;
};

class DzSceneFbxWriter
{
public:
	/// Writes a static mesh FBX in Daz space (Y up, centimeters). slotNames gives
	/// one material slot name per entry of data.surfaces.
	static bool write(const DzSceneMeshData& data, const QString& meshName, const QStringList& slotNames, const QString& filePath, QString& errorMessage);

	/// MD5 of the geometry and slot names. An FBX file carries a timestamp, so its
	/// own MD5 changes on every export; this one changes only with the mesh.
	static QString contentHash(const DzSceneMeshData& data, const QStringList& slotNames);

};
