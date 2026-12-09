#include "DzSceneExporter.h"

#include <QtCore/qcryptographichash.h>
#include <QtCore/qdir.h>

#include <dzbone.h>
#include <dzcolorproperty.h>
#include <dzenumproperty.h>
#include <dzfigure.h>
#include <dzimageproperty.h>
#include <dzinstancenode.h>
#include <dzmaterial.h>
#include <dznode.h>
#include <dznumericproperty.h>
#include <dzobject.h>
#include <dzpresentation.h>
#include <dzprogress.h>
#include <dzproperty.h>
#include <dzshape.h>
#include <dzskeleton.h>
#include <dztexture.h>
#include <dzvertexmesh.h>

#include "DzBridgeAction.h"
#include "DzSceneFbxWriter.h"
#include "DzSceneMeshWriter.h"
#include "DzSceneLog.h"
#include "DzSceneNaming.h"
#include "DzSceneOrigin.h"
#include "DzSceneWalker.h"

namespace
{
	/// Sanitizes each folder of "Vendor/Product/Item" separately
	QString sanitizePath(const QString& path)
	{
		QStringList parts = path.split('/');
		QStringList clean;
		foreach (const QString& part, parts)
		{
			const QString name = DzSceneNaming::fileSafeName(part);
			if (!name.isEmpty())
			{
				clean.append(name);
			}
		}
		return clean.isEmpty() ? QString("_") : clean.join("/");
	}

	QStringList slotNamesFor(const DzSceneMeshData& meshData)
	{
		// Slots are named after the surfaces only; Unreal assigns materials by slot order
		QStringList slotNames;
		foreach (const QString& surface, meshData.surfaces)
		{
			slotNames.append(DzSceneNaming::fileSafeName(surface));
		}
		return slotNames;
	}

	void fillMesh(DzSceneMesh& mesh, const DzSceneMeshData& meshData, const QStringList& slotNames, const DzSceneMeshWriter::Result& result)
	{
		mesh.bCacheWasWorldSpace = result.bCacheWasWorldSpace;
		mesh.bUsedBaseGeometry = result.bUsedBaseGeometry;
		mesh.numVertices = result.numVertices;
		mesh.numPolygons = result.numPolygons;
		mesh.subdivisionLevel = result.subdivisionLevel;
		mesh.hiddenFacesRemoved = result.hiddenFacesRemoved;
		mesh.hiddenFacetsSkipped = result.hiddenFacetsSkipped;
		for (int s = 0; s < meshData.surfaces.size(); s++)
		{
			DzSceneSlot slotInfo;
			slotInfo.slot = slotNames[s];
			slotInfo.surface = meshData.surfaces[s];
			mesh.meshSlots.append(slotInfo);
		}
	}
}

DzSceneExporter::DzSceneExporter(const QString& propFolder, const QString& shotFolder, const QString& sceneName, const QString& shotName) :
	m_propFolder(propFolder),
	m_shotFolder(shotFolder),
	m_sceneName(sceneName),
	m_shotName(shotName)
{
}

void DzSceneExporter::exportScene(const DzSceneWalker& walker, DzSceneExportData& data, DzProgress* progress)
{
	// A figure that a node instance points at is baked once relative to its root
	// (spec decision 11), so every copy, the original included, is placed by transform
	foreach (const DzSceneWalkEntry& entry, walker.getEntries())
	{
		if (entry.kind == DzSceneWalkEntry::Instance && walker.isFigurePath(entry.instanceTarget))
		{
			DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(entry.instanceTarget);
			DzNode* root = skeleton && skeleton->getFollowTarget() ? DzSceneWalker::findRootFigure(skeleton) : entry.instanceTarget;
			m_instancedRoots.insert(root);
		}
	}

	foreach (const DzSceneWalkEntry& entry, walker.getEntries())
	{
		if (entry.kind == DzSceneWalkEntry::Prop)
		{
			const PropResult prop = exportProp(entry.node, data);
			if (!prop.meshId.isEmpty())
			{
				DzScenePlacement placement;
				placement.mesh = prop.meshId;
				placement.materialSet = prop.materialSet;
				placement.node = entry.node->getLabel();
				placement.nodeName = entry.node->getName();
				placement.label = DzSceneNaming::cleanLabel(entry.node->getLabel());
				placement.source = "Prop";
				placement.matrix = DzSceneMatrix::fromDaz(entry.node->getWSTransform());
				data.placements.append(placement);
			}
		}
		else if (entry.kind == DzSceneWalkEntry::FigureBody)
		{
			const bool bInstanced = m_instancedRoots.contains(entry.node);
			const QList<FigureItemResult> items = exportFigure(entry.node, bInstanced, data);
			const QString figureLabel = DzSceneNaming::cleanLabel(entry.node->getLabel());
			foreach (const FigureItemResult& item, items)
			{
				DzScenePlacement placement;
				placement.mesh = item.meshId;
				placement.materialSet = item.materialSet;
				placement.node = item.node->getLabel();
				placement.nodeName = item.node->getName();
				placement.label = DzSceneNaming::cleanLabel(item.node->getLabel());
				placement.source = item.node == entry.node ? "Figure" : "FigureItem";
				placement.figure = figureLabel;
				placement.item = item.item;
				placement.itemType = item.itemType;
				if (bInstanced)
				{
					// Baked relative to the root: placed where the root is
					placement.matrix = DzSceneMatrix::fromDaz(entry.node->getWSTransform());
				}
				// else: baked in world space, placed at the origin (identity)
				data.placements.append(placement);
			}
		}
		else if (entry.kind == DzSceneWalkEntry::Instance)
		{
			placeInstance(entry, walker, data);
		}
		// FigureItem entries are exported with their figure's body

		if (progress)
		{
			progress->step();
		}
	}
}

QString DzSceneExporter::ensureMaterialSet(DzNode* node, DzSceneExportData& data)
{
	// Material set: origin folder + label (spec decision 1). Re-exporting the same
	// label updates the set; a copy with other surface values gets a warning.
	const QString label = DzSceneNaming::cleanLabel(node->getLabel());
	const DzSceneOriginInfo origin = DzSceneOrigin::lookup(node);
	const QString key = origin.folder + "|" + label;
	const QString fingerprint = materialFingerprint(node);

	const int setIndex = data.findMaterialSet(key);
	if (setIndex >= 0)
	{
		DzSceneMaterialSet& set = data.materialSets[setIndex];
		if (!set.nodes.contains(node->getLabel()))
		{
			set.nodes.append(node->getLabel());
		}
		if (set.fingerprint != fingerprint)
		{
			data.warnings.append(QString("\"%1\" has the same label as \"%2\" but different surface settings. Both use the materials of \"%2\"; give it its own label to keep its look.")
				.arg(node->getLabel()).arg(set.nodes.first()));
		}
		return key;
	}

	DzSceneMaterialSet set;
	set.key = key;
	set.origin = origin.folder;
	set.label = label;
	set.contentType = node->getPresentation() ? node->getPresentation()->getType() : QString("Unknown");
	set.assetFile = origin.assetFile;
	set.originFoundVia = origin.foundVia;
	set.node = node;
	set.fingerprint = fingerprint;
	set.nodes.append(node->getLabel());
	data.materialSets.append(set);
	DzSceneLog::write(QString("\"%1\": material set %2 (from %3 %4)").arg(node->getLabel(), key, origin.foundVia, origin.assetFile));
	return key;
}

DzSceneExporter::PropResult DzSceneExporter::exportProp(DzNode* node, DzSceneExportData& data)
{
	PropResult out;
	if (node == nullptr)
	{
		return out;
	}

	const QString label = DzSceneNaming::cleanLabel(node->getLabel());
	const DzSceneOriginInfo origin = DzSceneOrigin::lookup(node);
	out.materialSet = ensureMaterialSet(node, data);

	// Mesh: identified by its geometry, so the same prop is exported once however
	// it is labelled or wherever it was loaded from
	DzSceneMeshData meshData;
	DzSceneMeshWriter::Result result;
	QString error;
	DzSceneLog::write(QString("Prop \"%1\": reading geometry").arg(node->getLabel()));
	if (!DzSceneMeshWriter::extract(node, DzSceneMeshWriter::LocalSpace, meshData, result, error))
	{
		data.warnings.append(QString("Prop \"%1\" was skipped: %2").arg(node->getLabel()).arg(error));
		return PropResult();
	}

	if (result.unmatchedHiddenFaces > 0)
	{
		data.warnings.append(QString("\"%1\": %2 faces hidden in Daz could not be matched at SubD %3 and were exported. Set its viewport SubD to 0 to leave them out.")
			.arg(node->getLabel()).arg(result.unmatchedHiddenFaces).arg(result.subdivisionLevel));
	}
	const QStringList slotNames = slotNamesFor(meshData);
	const QString contentHash = DzSceneFbxWriter::contentHash(meshData, slotNames);
	if (m_meshIdByHash.contains(contentHash))
	{
		out.meshId = m_meshIdByHash.value(contentHash);
		DzSceneLog::write(QString("Prop \"%1\": same mesh as %2").arg(node->getLabel(), out.meshId));
		return out;
	}

	// Two different meshes that share a folder and label get the hash in the file name
	QString filePath = propFilePath(origin.folder, label, QString());
	if (m_fileOwner.contains(filePath) && m_fileOwner.value(filePath) != contentHash)
	{
		filePath = propFilePath(origin.folder, label, contentHash.left(8));
	}
	m_fileOwner.insert(filePath, contentHash);

	QDir().mkpath(QFileInfo(filePath).absolutePath());
	DzSceneLog::write(QString("Prop \"%1\": writing %2").arg(node->getLabel(), filePath));
	const QString meshName = QFileInfo(filePath).completeBaseName();
	if (!DzSceneFbxWriter::write(meshData, meshName, slotNames, filePath, error))
	{
		data.warnings.append(QString("Prop \"%1\" was skipped: %2").arg(node->getLabel()).arg(error));
		return PropResult();
	}

	DzSceneMesh mesh;
	mesh.id = QString("M%1").arg(data.meshes.size());
	mesh.kind = "Prop";
	mesh.key = contentHash;
	mesh.origin = origin.folder;
	mesh.label = meshName;
	mesh.file = filePath;
	mesh.space = "Local";
	mesh.materialSet = out.materialSet;
	mesh.contentHash = contentHash;
	fillMesh(mesh, meshData, slotNames, result);
	data.meshes.append(mesh);

	m_meshIdByHash.insert(contentHash, mesh.id);
	out.meshId = mesh.id;
	DzSceneLog::write(QString("Prop \"%1\": done (%2, %3 polygons)").arg(node->getLabel(), mesh.id).arg(mesh.numPolygons));
	return out;
}

QList<DzSceneExporter::FigureItemResult> DzSceneExporter::exportFigure(DzNode* root, bool bRelativeToRoot, DzSceneExportData& data)
{
	if (m_figures.contains(root))
	{
		return m_figures.value(root);
	}

	QList<FigureItemResult> results;
	const QString figureLabel = DzSceneNaming::cleanLabel(root->getLabel());
	QString reason;
	if (DzSceneWalker::isModified(root, &reason))
	{
		DzSceneLog::write(QString("Figure \"%1\": %2").arg(root->getLabel(), reason));
	}

	QList<DzNode*> nodes;
	nodes.append(root);
	nodes.append(DzSceneWalker::figureItems(root));

	// Posed figures are baked in world space at the viewport subdivision level
	// (spec decision 2); an instanced one relative to its root
	DzSceneMeshWriter::Options options;
	options.relativeTo = bRelativeToRoot ? root : nullptr;

	// Geografts. Daz usually merges a graft into the body's cached mesh (graft
	// faces in, replaced body faces out). Then the body mesh is split by surface
	// into Body and one mesh per graft, so they meet exactly at the weld.
	// Otherwise the graft is read on its own and the faces it replaces are left
	// out of the body.
	DzSkeleton* rootSkeleton = qobject_cast<DzSkeleton*>(root);
	QList<DzNode*> grafts;
	QSet<int> hiddenBodyFaces;
	foreach (DzNode* node, nodes)
	{
		DzFigure* graft = qobject_cast<DzFigure*>(node);
		if (graft && node != root && graft->getFollowTarget() == rootSkeleton && DZ_BRIDGE_NAMESPACE::DzBridgeAction::isGeograft(node))
		{
			grafts.append(node);
			const int count = graft->getNumFollowTargetHiddenFaces();
			const int* faces = graft->getFollowTargetHiddenFacesPtr();
			for (int i = 0; faces && i < count; i++)
			{
				hiddenBodyFaces.insert(faces[i]);
			}
		}
	}

	DzSceneMeshData bodyData;
	DzSceneMeshWriter::Result bodyResult;
	QString error;
	DzSceneLog::write(QString("Figure \"%1\" Body: reading geometry").arg(figureLabel));
	DzSceneMeshWriter::Options bodyOptions = options;
	bool bBodyRead = DzSceneMeshWriter::extract(root, DzSceneMeshWriter::WorldSpace, bodyData, bodyResult, error, bodyOptions);

	// Graft -> (surface name in the body cache -> the graft's own surface name).
	// Daz prefixes merged graft surfaces ("g8fGens_Genitalia" for "Genitalia").
	QHash<DzNode*, QMap<QString, QString> > mergedGraftSurfaces;
	if (bBodyRead && !grafts.isEmpty())
	{
		const QStringList rootSurfaces = shapeSurfaces(root);
		foreach (DzNode* graft, grafts)
		{
			QMap<QString, QString> own;
			foreach (const QString& graftSurface, shapeSurfaces(graft))
			{
				foreach (const QString& bodySurface, bodyData.surfaces)
				{
					if (!rootSurfaces.contains(bodySurface) &&
						(bodySurface == graftSurface || bodySurface.endsWith("_" + graftSurface)))
					{
						own.insert(bodySurface, graftSurface);
					}
				}
			}
			if (!own.isEmpty())
			{
				mergedGraftSurfaces.insert(graft, own);
				DzSceneLog::write(QString("Figure \"%1\": \"%2\" is merged into the body mesh (%3); splitting it off")
					.arg(figureLabel, graft->getLabel(), QStringList(own.keys()).join(", ")));
			}
		}
		// Not merged: read the body again without the faces the grafts replace
		if (mergedGraftSurfaces.isEmpty() && !hiddenBodyFaces.isEmpty())
		{
			bodyOptions.hiddenBaseFaces = hiddenBodyFaces;
			bBodyRead = DzSceneMeshWriter::extract(root, DzSceneMeshWriter::WorldSpace, bodyData, bodyResult, error, bodyOptions);
		}
	}

	if (!bBodyRead)
	{
		data.warnings.append(QString("\"%1\" (body) was skipped: %2").arg(root->getLabel(), error));
	}
	else
	{
		QStringList bodySurfaces = bodyData.surfaces;
		for (QHash<DzNode*, QMap<QString, QString> >::const_iterator graft = mergedGraftSurfaces.constBegin(); graft != mergedGraftSurfaces.constEnd(); ++graft)
		{
			foreach (const QString& surface, graft.value().keys())
			{
				bodySurfaces.removeAll(surface);
			}
		}
		// Surfaces that are neither the body's nor a graft's: kept on the body, but say so
		const QStringList rootSurfaces = shapeSurfaces(root);
		foreach (const QString& surface, bodySurfaces)
		{
			if (!rootSurfaces.contains(surface))
			{
				DzSceneLog::write(QString("Figure \"%1\": body mesh surface \"%2\" belongs to no known item; kept on the body").arg(figureLabel, surface));
			}
		}
		const DzSceneMeshData bodyOnly = mergedGraftSurfaces.isEmpty() ? bodyData : bodyData.subset(bodySurfaces);
		FigureItemResult item;
		if (writeFigureItem(root, root, "Body", "Body", bodyOnly, bodyResult, bRelativeToRoot, data, item))
		{
			results.append(item);
		}
	}

	foreach (DzNode* node, nodes)
	{
		if (node == root)
		{
			continue;
		}
		const QString itemName = DzSceneNaming::cleanLabel(node->getLabel());
		const QString itemType = DzSceneWalker::itemTypeOf(node);

		DzSceneMeshData meshData;
		DzSceneMeshWriter::Result result = bodyResult;
		if (mergedGraftSurfaces.contains(node))
		{
			if (!bBodyRead)
			{
				continue;
			}
			// The graft's faces from the body mesh, with the graft's own surface names
			const QMap<QString, QString> surfaces = mergedGraftSurfaces.value(node);
			meshData = bodyData.subset(surfaces.keys());
			for (int i = 0; i < meshData.surfaces.size(); i++)
			{
				meshData.surfaces[i] = surfaces.value(meshData.surfaces[i], meshData.surfaces[i]);
			}
			result.hiddenFacesRemoved = 0;
			result.hiddenFacetsSkipped = 0;
			result.unmatchedHiddenFaces = 0;
		}
		else
		{
			DzSceneLog::write(QString("Figure \"%1\" %2: reading geometry").arg(figureLabel, itemName));
			if (!DzSceneMeshWriter::extract(node, DzSceneMeshWriter::WorldSpace, meshData, result, error, options))
			{
				data.warnings.append(QString("\"%1\" (%2 of %3) was skipped: %4").arg(node->getLabel(), itemType, root->getLabel(), error));
				continue;
			}
		}

		FigureItemResult item;
		if (writeFigureItem(root, node, itemName, itemType, meshData, result, bRelativeToRoot, data, item))
		{
			results.append(item);
		}
	}

	m_figures.insert(root, results);
	return results;
}

bool DzSceneExporter::writeFigureItem(DzNode* root, DzNode* node, const QString& itemName, const QString& itemType,
	const DzSceneMeshData& meshData, const DzSceneMeshWriter::Result& result, bool bRelativeToRoot,
	DzSceneExportData& data, FigureItemResult& outItem)
{
	const QString figureLabel = DzSceneNaming::cleanLabel(root->getLabel());
	if (result.unmatchedHiddenFaces > 0)
	{
		data.warnings.append(QString("\"%1\": %2 faces hidden in Daz could not be matched at SubD %3 and were exported. Set its viewport SubD to 0 to leave them out.")
			.arg(node->getLabel()).arg(result.unmatchedHiddenFaces).arg(result.subdivisionLevel));
	}
	if (meshData.getNumPolygons() == 0)
	{
		data.warnings.append(QString("\"%1\" (%2 of %3) has no visible polygons and was skipped.").arg(node->getLabel(), itemType, root->getLabel()));
		return false;
	}

	const QStringList slotNames = slotNamesFor(meshData);
	const QString filePath = figureFilePath(figureLabel, itemName);
	QDir().mkpath(QFileInfo(filePath).absolutePath());
	const QString meshName = QFileInfo(filePath).completeBaseName();
	QString error;
	DzSceneLog::write(QString("Figure \"%1\" %2: writing %3").arg(figureLabel, itemName, filePath));
	if (!DzSceneFbxWriter::write(meshData, meshName, slotNames, filePath, error))
	{
		data.warnings.append(QString("\"%1\" (%2 of %3) was skipped: %4").arg(node->getLabel(), itemType, root->getLabel(), error));
		return false;
	}

	outItem.node = node;
	outItem.item = itemName;
	outItem.itemType = itemType;
	outItem.materialSet = ensureMaterialSet(node, data);

	DzSceneMesh mesh;
	mesh.id = QString("M%1").arg(data.meshes.size());
	mesh.kind = "BakedFigure";
	mesh.key = QString("%1|%2|%3|%4").arg(m_sceneName, m_shotName, figureLabel, itemName);
	mesh.origin = DzSceneOrigin::lookup(node).folder;
	mesh.label = meshName;
	mesh.file = filePath;
	mesh.space = bRelativeToRoot ? "Figure" : "World";
	mesh.materialSet = outItem.materialSet;
	mesh.contentHash = DzSceneFbxWriter::contentHash(meshData, slotNames);
	mesh.figure = figureLabel;
	mesh.item = itemName;
	mesh.itemType = itemType;
	fillMesh(mesh, meshData, slotNames, result);
	mesh.numVertices = meshData.positions.size();
	mesh.numPolygons = meshData.getNumPolygons();
	data.meshes.append(mesh);
	outItem.meshId = mesh.id;

	DzSceneLog::write(QString("Figure \"%1\" %2: done (%3, %4 polygons, SubD %5%6%7)").arg(figureLabel, itemName, mesh.id)
		.arg(mesh.numPolygons).arg(mesh.subdivisionLevel)
		.arg(mesh.hiddenFacesRemoved > 0 ? QString(", %1 faces under geografts removed").arg(mesh.hiddenFacesRemoved) : QString())
		.arg(mesh.hiddenFacetsSkipped > 0 ? QString(", %1 hidden faces left out").arg(mesh.hiddenFacetsSkipped) : QString()));
	return true;
}

QStringList DzSceneExporter::shapeSurfaces(DzNode* node)
{
	QStringList surfaces;
	DzObject* object = node ? node->getObject() : nullptr;
	DzShape* shape = object ? object->getCurrentShape() : nullptr;
	for (int i = 0; shape && i < shape->getNumMaterials(); i++)
	{
		if (shape->getMaterial(i))
		{
			surfaces.append(shape->getMaterial(i)->getName());
		}
	}
	return surfaces;
}

void DzSceneExporter::placeInstance(const DzSceneWalkEntry& entry, const DzSceneWalker& walker, DzSceneExportData& data)
{
	DzInstanceNode* instance = qobject_cast<DzInstanceNode*>(entry.node);
	DzNode* target = entry.instanceTarget;
	if (instance == nullptr || target == nullptr)
	{
		return;
	}
	if (qobject_cast<DzInstanceNode*>(target))
	{
		data.warnings.append(QString("Node instance \"%1\" points at another instance (\"%2\"), which isn't supported; it was skipped.")
			.arg(entry.node->getLabel(), target->getLabel()));
		return;
	}

	// "Copy Target + Children"-style modes copy the target's children too
	DzEnumProperty* copyMode = instance->getCopyModeControl();
	const QString copyModeName = copyMode ? copyMode->getStringValue() : QString();
	const bool bWithChildren = copyModeName.contains("child", Qt::CaseInsensitive);

	// Daz draws each node N of the copy at  N(world) * Target(world)^-1 * Instance(world)
	bool bInvertible = true;
	const DzSceneMatrix targetWorld = DzSceneMatrix::fromDaz(target->getWSTransform());
	const DzSceneMatrix instanceWorld = DzSceneMatrix::fromDaz(entry.node->getWSTransform());
	const DzSceneMatrix toInstance = targetWorld.inverse(&bInvertible).then(instanceWorld);
	if (!bInvertible)
	{
		data.warnings.append(QString("Node instance \"%1\": its target \"%2\" has zero scale; skipped.").arg(entry.node->getLabel(), target->getLabel()));
		return;
	}
	DzSceneLog::write(QString("Instance \"%1\" of \"%2\" (copy mode \"%3\")").arg(entry.node->getLabel(), target->getLabel(), copyModeName));

	DzScenePlacement base;
	base.source = "Instance";
	base.instanceOf = target->getLabel();
	base.instanceOfName = target->getName();

	if (walker.isFigurePath(target))
	{
		DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(target);
		DzNode* root = skeleton && skeleton->getFollowTarget() ? DzSceneWalker::findRootFigure(skeleton) : target;
		if (root != target)
		{
			data.warnings.append(QString("Node instance \"%1\" points at \"%2\", which follows \"%3\"; the whole figure is placed.")
				.arg(entry.node->getLabel(), target->getLabel(), root->getLabel()));
		}
		const QList<FigureItemResult> items = exportFigure(root, true, data);
		const DzSceneMatrix rootPlacement = DzSceneMatrix::fromDaz(root->getWSTransform()).then(toInstance);
		foreach (const FigureItemResult& item, items)
		{
			if (item.node != root && !bWithChildren)
			{
				continue;
			}
			DzScenePlacement placement = base;
			placement.mesh = item.meshId;
			placement.materialSet = item.materialSet;  // instances share the source's set
			placement.node = entry.node->getLabel() + " / " + item.node->getLabel();
			placement.nodeName = entry.node->getName();
			placement.label = DzSceneNaming::cleanLabel(item.node->getLabel());
			placement.figure = DzSceneNaming::cleanLabel(root->getLabel());
			placement.item = item.item;
			placement.itemType = item.itemType;
			placement.matrix = rootPlacement;
			data.placements.append(placement);
		}
	}
	else
	{
		const PropResult prop = exportProp(target, data);
		if (!prop.meshId.isEmpty())
		{
			DzScenePlacement placement = base;
			placement.mesh = prop.meshId;
			placement.materialSet = prop.materialSet;
			placement.node = entry.node->getLabel();
			placement.nodeName = entry.node->getName();
			placement.label = DzSceneNaming::cleanLabel(target->getLabel());
			placement.matrix = instanceWorld;
			data.placements.append(placement);
		}
	}

	if (!bWithChildren)
	{
		return;
	}

	// Props parented under the target (not its wardrobe, placed above)
	QList<DzNode*> children;
	collectInstanceChildren(target, children);
	foreach (DzNode* child, children)
	{
		if (walker.isFigurePath(child))
		{
			data.warnings.append(QString("Node instance \"%1\": the figure \"%2\" under its target isn't copied; only props under an instance target are.")
				.arg(entry.node->getLabel(), child->getLabel()));
			continue;
		}
		const PropResult prop = exportProp(child, data);
		if (prop.meshId.isEmpty())
		{
			continue;
		}
		DzScenePlacement placement = base;
		placement.mesh = prop.meshId;
		placement.materialSet = prop.materialSet;
		placement.node = entry.node->getLabel() + " / " + child->getLabel();
		placement.nodeName = entry.node->getName();
		placement.label = DzSceneNaming::cleanLabel(child->getLabel());
		placement.matrix = DzSceneMatrix::fromDaz(child->getWSTransform()).then(toInstance);
		data.placements.append(placement);
	}
}

void DzSceneExporter::collectInstanceChildren(DzNode* node, QList<DzNode*>& out) const
{
	const int numChildren = node->getNumNodeChildren();
	for (int i = 0; i < numChildren; i++)
	{
		DzNode* child = node->getNodeChild(i);
		if (child == nullptr || !child->isVisible())
		{
			continue;
		}
		DzSkeleton* skeleton = qobject_cast<DzSkeleton*>(child);
		const bool bFollower = skeleton && skeleton->getFollowTarget();
		if (!bFollower && !qobject_cast<DzBone*>(child) && !qobject_cast<DzInstanceNode*>(child) && child->getObject())
		{
			out.append(child);
		}
		if (!bFollower)
		{
			collectInstanceChildren(child, out);
		}
	}
}

QString DzSceneExporter::propFilePath(const QString& origin, const QString& label, const QString& suffix) const
{
	// The label is one name even if it contains '/'
	const QString name = DzSceneNaming::fileSafeName(label) + (suffix.isEmpty() ? QString() : "_" + suffix);
	const QString path = m_propFolder + "/" + sanitizePath(origin) + "/" + name + ".fbx";
	return withinPathLimit(path, name);
}

QString DzSceneExporter::withinPathLimit(const QString& path, const QString& name) const
{
	// Windows (and the FBX SDK) fail beyond 260 characters; deep content folders
	// and long labels get a short, stable stand-in under _Long
	if (path.length() <= MAX_FILE_PATH)
	{
		return path;
	}
	return m_propFolder + "/_Long/" + name.left(40) + "_" + DzSceneNaming::shortHash(path) + ".fbx";
}

QString DzSceneExporter::figureFilePath(const QString& figure, const QString& item)
{
	// <Shot>/Figures/<Figure>_<Item>.fbx; the shot folder is cleared on re-export
	const QString base = DzSceneNaming::fileSafeName(figure) + "_" + DzSceneNaming::fileSafeName(item);
	QString stem = m_shotFolder + "/Figures/" + base;
	if (stem.length() + 8 > MAX_FILE_PATH)
	{
		stem = m_shotFolder + "/Figures/" + base.left(40) + "_" + DzSceneNaming::shortHash(base);
	}
	QString path = stem + ".fbx";
	for (int n = 2; m_figureFiles.contains(path.toLower()); n++)
	{
		path = stem + QString("_%1.fbx").arg(n);
	}
	m_figureFiles.insert(path.toLower());
	return path;
}

QString DzSceneExporter::materialFingerprint(DzNode* node)
{
	QCryptographicHash hash(QCryptographicHash::Md5);
	DzObject* object = node ? node->getObject() : nullptr;
	DzShape* shape = object ? object->getCurrentShape() : nullptr;
	if (shape == nullptr)
	{
		return QString();
	}

	for (int m = 0; m < shape->getNumMaterials(); m++)
	{
		DzMaterial* material = shape->getMaterial(m);
		if (material == nullptr)
		{
			continue;
		}
		hash.addData(material->getName().toUtf8());
		hash.addData(material->getMaterialName().toUtf8());

		DzPropertyListIterator properties = material->propertyListIterator();
		while (properties.hasNext())
		{
			DzProperty* property = properties.next();
			QString value;
			if (DzImageProperty* image = qobject_cast<DzImageProperty*>(property))
			{
				value = image->getValue() ? image->getValue()->getFilename() : QString();
			}
			else if (DzColorProperty* color = qobject_cast<DzColorProperty*>(property))
			{
				value = color->getColorValue().name();
				if (color->getMapValue())
				{
					value += "|" + color->getMapValue()->getFilename();
				}
			}
			else if (DzNumericProperty* numeric = qobject_cast<DzNumericProperty*>(property))
			{
				value = QString::number(numeric->getDoubleValue(), 'g', 6);
				if (numeric->getMapValue())
				{
					value += "|" + numeric->getMapValue()->getFilename();
				}
			}
			else
			{
				continue;
			}
			hash.addData(property->getName().toUtf8());
			hash.addData("=", 1);
			hash.addData(value.toUtf8());
			hash.addData(";", 1);
		}
	}
	return QString(hash.result().toHex());
}
