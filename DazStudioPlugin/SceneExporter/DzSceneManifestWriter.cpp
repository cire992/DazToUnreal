#include "DzSceneManifestWriter.h"

#include <QtCore/qdatetime.h>
#include <QtCore/qfile.h>
#include <cmath>

#include <dzjsonwriter.h>
#include <dznode.h>
#include <dzmatrix3.h>
#include <dzquat.h>
#include <dzvec3.h>

#include "DzSceneLog.h"
#include "DzSceneNaming.h"
#include "DzSceneWalker.h"
#include "version.h"

QString DzSceneManifestWriter::manifestFileName(const QString& sceneName, const QString& shotName)
{
	return sceneName + "_" + shotName + ".dzshot.json";
}

QString DzSceneManifestWriter::write(const DzSceneManifestInfo& info, const DzSceneWalker& walker, DzSceneExportData& data,
	IDzSceneSurfaceWriter& surfaceWriter, QString& errorMessage)
{
	const QString manifestPath = info.exportFolder + "/" + manifestFileName(info.sceneName, info.shotName);

	QFile file(manifestPath);
	if (!file.open(QIODevice::WriteOnly))
	{
		errorMessage = QString("Unable to write %1").arg(manifestPath);
		return QString();
	}

	DzJsonWriter writer(&file);
	writer.startObject(true);

	// The Unreal side routes on this key, so a .dtu can never take the scene path
	writer.addMember("ManifestType", QString("DazSceneShot"));
	writer.addMember("ManifestVersion", MANIFEST_VERSION);
	writer.addMember("ExporterVersion", QString("%1.%2.%3.%4-scene1").arg(PLUGIN_MAJOR).arg(PLUGIN_MINOR).arg(PLUGIN_REV).arg(PLUGIN_BUILD));
	writer.addMember("SceneName", info.sceneName);
	writer.addMember("ShotName", info.shotName);
	writer.addMember("ExportedAt", QDateTime::currentDateTime().toUTC().toString(Qt::ISODate));
	writer.addMember("DazSceneFile", info.dazSceneFile);
	writer.addMember("DazUnits", QString("cm"));
	writer.addMember("DazUpAxis", QString("Y"));
	writer.addMember("ExportFolder", info.exportFolder);
	writer.addMember("PropFolder", info.propFolder);

	writeMeshes(writer, data);
	// Material sets come before Textures: writing the surfaces collects the texture list
	writeMaterialSets(writer, data, surfaceWriter);
	writeTextures(writer, data);
	writePlacements(writer, data);

	writer.startMemberObject("Summary", true);
	writer.addMember("Figures", data.countPlacements("Figure"));
	writer.addMember("FigureItems", data.countPlacements("Figure") + data.countPlacements("FigureItem"));
	writer.addMember("Props", data.countPlacements("Prop"));
	writer.addMember("Instances", data.countPlacements("Instance"));
	writer.addMember("SkippedLights", walker.getSkippedLights());
	writer.addMember("SkippedCameras", walker.getSkippedCameras());
	writer.addMember("SkippedHidden", walker.getSkippedHidden());
	writer.addMember("Meshes", data.meshes.size());
	writer.addMember("MaterialSets", data.materialSets.size());
	writer.addMember("Textures", data.textures.size());
	writer.finishObject();

	writer.startMemberArray("Warnings", true);
	foreach (const QString& warning, walker.getWarnings() + data.warnings)
	{
		writer.addItem(warning);
	}
	writer.finishArray();

	writer.finishObject();
	file.close();

	return manifestPath;
}

void DzSceneManifestWriter::writeMeshes(DzJsonWriter& writer, const DzSceneExportData& data)
{
	writer.startMemberArray("Meshes", true);
	foreach (const DzSceneMesh& mesh, data.meshes)
	{
		writer.startObject(true);
		writer.addMember("Id", mesh.id);
		writer.addMember("Kind", mesh.kind);
		writer.addMember("Key", mesh.key);
		writer.addMember("Origin", mesh.origin);
		writer.addMember("Label", mesh.label);
		writer.addMember("File", mesh.file);
		writer.addMember("Space", mesh.space);
		writer.addMember("MaterialSet", mesh.materialSet);
		writer.addMember("ContentHash", mesh.contentHash);
		writer.addMember("CachedGeometrySpace", QString(mesh.bCacheWasWorldSpace ? "World" : "Local"));
		writer.addMember("UsedBaseGeometry", mesh.bUsedBaseGeometry);
		writer.addMember("Vertices", mesh.numVertices);
		writer.addMember("Polygons", mesh.numPolygons);
		if (mesh.kind == "BakedFigure")
		{
			writer.addMember("Figure", mesh.figure);
			writer.addMember("Item", mesh.item);
			writer.addMember("ItemType", mesh.itemType);
			writer.addMember("SubdivisionLevel", mesh.subdivisionLevel);
			writer.addMember("HiddenFacesRemoved", mesh.hiddenFacesRemoved);
			writer.addMember("HiddenFacetsSkipped", mesh.hiddenFacetsSkipped);
		}
		// FBX material slots, in slot order
		writer.startMemberArray("Slots", true);
		foreach (const DzSceneSlot& slotInfo, mesh.meshSlots)
		{
			writer.startObject(false);
			writer.addMember("Slot", slotInfo.slot);
			writer.addMember("Surface", slotInfo.surface);
			writer.finishObject();
		}
		writer.finishArray();
		writer.finishObject();
	}
	writer.finishArray();
}

void DzSceneManifestWriter::writeMaterialSets(DzJsonWriter& writer, const DzSceneExportData& data, IDzSceneSurfaceWriter& surfaceWriter)
{
	writer.startMemberArray("MaterialSets", true);
	foreach (const DzSceneMaterialSet& set, data.materialSets)
	{
		writer.startObject(true);
		writer.addMember("Key", set.key);
		writer.addMember("Origin", set.origin);
		writer.addMember("AssetFile", set.assetFile);
		writer.addMember("OriginFoundVia", set.originFoundVia);
		writer.addMember("Label", set.label);
		writer.addMember("ContentType", set.contentType);
		writer.startMemberArray("Nodes", false);
		foreach (const QString& node, set.nodes)
		{
			writer.addItem(node);
		}
		writer.finishArray();
		// One block per surface, in the bridge's own "Version 4" material format
		writer.startMemberArray("Surfaces", true);
		surfaceWriter.writeSurfaces(writer, set.node);
		writer.finishArray();
		writer.finishObject();
	}
	writer.finishArray();
}

void DzSceneManifestWriter::writeTextures(DzJsonWriter& writer, const DzSceneExportData& data)
{
	// Material properties reference textures by "Source"; this is where each one
	// goes in the shared texture library
	writer.startMemberArray("Textures", true);
	foreach (const DzSceneTexture& texture, data.textures)
	{
		writer.startObject(false);
		writer.addMember("Source", texture.source);
		writer.addMember("RuntimePath", texture.runtimePath);
		writer.addMember("Size", (double)texture.size);
		writer.addMember("Modified", texture.modified);
		writer.addMember("Temporary", texture.bTemporary);
		writer.addMember("Exists", texture.bExists);
		writer.finishObject();
	}
	writer.finishArray();
}

void DzSceneManifestWriter::writePlacements(DzJsonWriter& writer, const DzSceneExportData& data)
{
	writer.startMemberArray("Placements", true);
	foreach (const DzScenePlacement& placement, data.placements)
	{
		writer.startObject(true);
		writer.addMember("Mesh", placement.mesh);
		// A shared mesh can be placed with different materials (another label)
		writer.addMember("MaterialSet", placement.materialSet);
		writer.addMember("Node", placement.node);
		writer.addMember("NodeName", placement.nodeName);
		writer.addMember("Label", placement.label);
		writer.addMember("Source", placement.source);
		if (!placement.figure.isEmpty())
		{
			writer.addMember("Figure", placement.figure);
			writer.addMember("Item", placement.item);
			writer.addMember("ItemType", placement.itemType);
		}
		if (!placement.instanceOf.isEmpty())
		{
			writer.addMember("InstanceOf", placement.instanceOf);
			writer.addMember("InstanceOfName", placement.instanceOfName);
		}
		writeTransform(writer, placement);
		writer.finishObject();
	}
	writer.finishArray();
}

void DzSceneManifestWriter::writeTransform(DzJsonWriter& writer, const DzScenePlacement& placement)
{
	// Daz space: centimeters, Y up, right handed, row vectors (point * matrix), so
	// the translation is the last row. Unreal places by the matrix; the rest is for reading.
	writer.startMemberArray("Matrix", false);
	for (int row = 0; row < 4; row++)
	{
		for (int col = 0; col < 4; col++)
		{
			writer.addItem(placement.matrix.m[row][col]);
		}
	}
	writer.finishArray();

	double translation[3];
	double rotation[4];
	double scale[3];
	placement.matrix.decompose(translation, rotation, scale);
	// All three come from the matrix. Daz's own quaternion (DzNode::getWSRot) uses
	// the opposite sign convention from its matrix, so it isn't used here.

	writer.startMemberArray("Translation", false);
	writer.addItem(translation[0]);
	writer.addItem(translation[1]);
	writer.addItem(translation[2]);
	writer.finishArray();

	// Quaternion x, y, z, w
	writer.startMemberArray("Rotation", false);
	writer.addItem(rotation[0]);
	writer.addItem(rotation[1]);
	writer.addItem(rotation[2]);
	writer.addItem(rotation[3]);
	writer.finishArray();

	writer.startMemberArray("Scale", false);
	writer.addItem(scale[0]);
	writer.addItem(scale[1]);
	writer.addItem(scale[2]);
	writer.finishArray();
}
