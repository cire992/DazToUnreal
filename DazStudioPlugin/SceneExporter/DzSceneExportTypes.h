#pragma once
// SCENE_EXPORTER: what a scene export produces, collected before the manifest is written.

#include <QtCore/qhash.h>
#include <QtCore/qlist.h>
#include <QtCore/qmap.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

#include "DzSceneTransform.h"

class DzNode;
class DzJsonWriter;

struct DzSceneSlot
{
	QString slot;     // FBX material slot name: the surface name, sanitized
	QString surface;  // Daz surface name
};

struct DzSceneMesh
{
	QString id;           // M0, M1, ...
	QString kind;         // "Prop" or "BakedFigure"
	QString key;          // Prop: content hash. BakedFigure: Scene|Shot|Figure|Item
	QString origin;       // content folder the asset came from
	QString label;        // asset name in Unreal
	QString file;         // absolute path of the FBX
	QString space;        // "Local" (prop), "World" (posed figure) or "Figure" (instanced figure, relative to its root)
	QString materialSet;  // material set of the first node that uses it
	QString contentHash;  // changes only when the mesh changes
	bool bCacheWasWorldSpace = true;
	bool bUsedBaseGeometry = false;
	int numVertices = 0;
	int numPolygons = 0;
	QList<DzSceneSlot> meshSlots;

	// BakedFigure only
	QString figure;       // clean label of the root figure
	QString item;         // "Body" or the item's clean label
	QString itemType;     // "Body", "Wardrobe", "Hair", "Geograft"
	int subdivisionLevel = -1;  // viewport SubD level, -1 when the shape has none
	int hiddenFacesRemoved = 0; // body faces under geografts
	int hiddenFacetsSkipped = 0;  // faces hidden in Daz
};

struct DzScenePlacement
{
	QString mesh;         // mesh id
	QString materialSet;  // material set key
	QString node;         // label of the node that is placed (instance: "<instance> / <node>")
	QString nodeName;
	QString label;        // clean label
	QString source;       // "Figure", "FigureItem", "Prop" or "Instance"
	QString figure;
	QString item;
	QString itemType;
	QString instanceOf;
	QString instanceOfName;
	DzSceneMatrix matrix;  // world placement; Translation/Rotation/Scale are decomposed from it
};

struct DzSceneMaterialSet
{
	QString key;  // Origin|Label
	QString origin;
	QString label;
	QString contentType;
	QString assetFile;
	QString originFoundVia;
	DzNode* node = nullptr;  // the node whose surfaces are written
	QString fingerprint;     // surface values, to warn when copies differ
	QStringList nodes;       // every node label that uses this set
};

struct DzSceneTexture
{
	QString source;       // the path written in the material properties
	QString runtimePath;  // where it goes in the shared texture library
	qint64 size = 0;
	QString modified;     // ISO 8601, UTC
	bool bTemporary = false;
	bool bExists = true;
};

/// The action writes surfaces with the bridge's material capture
class IDzSceneSurfaceWriter
{
public:
	virtual ~IDzSceneSurfaceWriter() {}
	virtual void writeSurfaces(DzJsonWriter& writer, DzNode* node) = 0;
};

struct DzSceneExportData
{
	QList<DzSceneMesh> meshes;
	QList<DzSceneMaterialSet> materialSets;
	QMap<QString, DzSceneTexture> textures;  // by source path
	QList<DzScenePlacement> placements;
	QStringList warnings;

	int findMaterialSet(const QString& key) const
	{
		for (int i = 0; i < materialSets.size(); i++)
		{
			if (materialSets[i].key == key)
			{
				return i;
			}
		}
		return -1;
	}

	int countPlacements(const QString& source) const
	{
		int count = 0;
		foreach (const DzScenePlacement& placement, placements)
		{
			if (placement.source == source)
			{
				count++;
			}
		}
		return count;
	}
};
