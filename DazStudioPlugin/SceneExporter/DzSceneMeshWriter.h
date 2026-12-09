#pragma once
// SCENE_EXPORTER: reads a node's viewport geometry (posed, morphed, at the
// viewport subdivision level: what the viewport draws) into a DzSceneMeshData.

#include <QtCore/qset.h>
#include <QtCore/qstring.h>

#include "DzSceneFbxWriter.h"

class DzNode;

class DzSceneMeshWriter
{
public:
	enum Space
	{
		WorldSpace,
		LocalSpace  // world vertices multiplied by the inverse of the node's world transform
	};

	struct Result
	{
		bool bCacheWasWorldSpace = true;  // Daz caches geometry in world space (always true; kept in the manifest)
		bool bUsedBaseGeometry = false;   // exact local vertices taken from the unposed base mesh
		int subdivisionLevel = -1;        // viewport SubD level (SubDIALevel), -1 if the shape has none
		int hiddenFacesRemoved = 0;       // body faces dropped because a geograft replaces them
		int hiddenFacetsSkipped = 0;      // faces hidden in Daz (Geometry Editor, hidden body parts)
		int unmatchedHiddenFaces = 0;     // hidden base faces that couldn't be found in the subdivided cache
		int numVertices = 0;
		int numPolygons = 0;
	};

	struct Options
	{
		/// WorldSpace only: express the vertices relative to this node instead
		/// (an instanced figure is baked relative to its root)
		DzNode* relativeTo = nullptr;
		/// Faces of the node's base mesh to leave out (the body under a geograft)
		QSet<int> hiddenBaseFaces;
	};

	/// Fills outData from the node's cached geometry. Returns false if the node has none.
	static bool extract(DzNode* node, Space space, DzSceneMeshData& outData, Result& outResult, QString& errorMessage,
		const Options& options = Options());

private:
	static void computeNormals(DzSceneMeshData& data, const QVector<double>& smoothingAngles);
};
