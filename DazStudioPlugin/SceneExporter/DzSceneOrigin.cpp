#include "DzSceneOrigin.h"

#include <QtCore/qdir.h>
#include <QtCore/qfileinfo.h>

#include <dzapp.h>
#include <dzcontentmgr.h>
#include <dzgeometry.h>
#include <dznode.h>
#include <dzobject.h>
#include <dzscene.h>
#include <dzshape.h>
#include <dzuri.h>
#include <idzsceneasset.h>

namespace
{
	struct Candidate
	{
		QString file;
		QString via;
	};

	void addCandidate(QList<Candidate>& list, const QString& path, const char* via)
	{
		const QString clean = QString(path).replace("\\", "/").trimmed();
		if (clean.isEmpty())
		{
			return;
		}
		foreach (const Candidate& existing, list)
		{
			if (existing.file == clean)
			{
				return;
			}
		}
		Candidate candidate;
		candidate.file = clean;
		candidate.via = via;
		list.append(candidate);
	}

	bool isUnderData(const QString& file)
	{
		return file.startsWith("/data/", Qt::CaseInsensitive) || file.startsWith("data/", Qt::CaseInsensitive);
	}

	/// True for the saved scene file itself: an asset defined inside the scene
	/// (decimated, merged or edited content) points back at it
	bool isSceneFile(const QString& file)
	{
		const QString scene = QDir::fromNativeSeparators(dzScene->getFilename());
		if (scene.isEmpty())
		{
			return false;
		}
		if (QFileInfo(file).fileName().compare(QFileInfo(scene).fileName(), Qt::CaseInsensitive) != 0)
		{
			return false;
		}
		const QString relativeScene = QDir::fromNativeSeparators(dzApp->getContentMgr()->getRelativePath(scene, true));
		QString a = file;
		QString b = relativeScene.isEmpty() ? scene : relativeScene;
		while (a.startsWith("/")) a.remove(0, 1);
		while (b.startsWith("/")) b.remove(0, 1);
		return a.compare(b, Qt::CaseInsensitive) == 0 || file.compare(scene, Qt::CaseInsensitive) == 0;
	}
}

DzSceneOriginInfo DzSceneOrigin::lookup(DzNode* node)
{
	DzSceneOriginInfo info;
	info.folder = "Unsorted";
	if (node == nullptr)
	{
		return info;
	}

	// Every file reference Daz keeps for the node and its geometry. "Source" is
	// the original asset an edited or scene-saved asset was made from.
	QList<Candidate> candidates;
	addCandidate(candidates, node->getAssetFileInfo().getUri().getFilePath(), "Node");
	addCandidate(candidates, node->getAssetUri().getFilePath(), "NodeUri");
	addCandidate(candidates, node->getSource().getFilePath(), "NodeSource");

	DzObject* object = node->getObject();
	DzShape* shape = object ? object->getCurrentShape() : nullptr;
	DzSceneAsset* geometry = shape ? dynamic_cast<DzSceneAsset*>(shape->getGeometry()) : nullptr;
	if (geometry)
	{
		addCandidate(candidates, geometry->getAssetUri().getFilePath(), "Geometry");
		addCandidate(candidates, geometry->getSource().getFilePath(), "GeometrySource");
	}

	// Prefer the asset's home under /data (where products keep their files),
	// then any other file that isn't the saved scene itself
	int best = -1;
	for (int pass = 0; pass < 2 && best < 0; pass++)
	{
		for (int i = 0; i < candidates.size(); i++)
		{
			if (isSceneFile(candidates[i].file))
			{
				continue;
			}
			if (pass == 1 || isUnderData(candidates[i].file))
			{
				best = i;
				break;
			}
		}
	}
	if (best < 0)
	{
		return info;
	}

	info.assetFile = candidates[best].file;
	info.foundVia = candidates[best].via;
	info.folder = folderOf(candidates[best].file);
	return info;
}

QString DzSceneOrigin::folderOf(const QString& assetFile)
{
	QStringList parts = QString(assetFile).replace("\\", "/").split('/');
	parts.removeAll(QString());
	if (!parts.isEmpty())
	{
		parts.removeLast();
	}
	if (!parts.isEmpty() && parts.first().compare("data", Qt::CaseInsensitive) == 0)
	{
		parts.removeFirst();
	}
	return parts.isEmpty() ? QString("Unsorted") : parts.join("/");
}
