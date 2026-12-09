#pragma once
// SCENE_EXPORTER: turns the walker's classification into exported meshes,
// material sets and placements.

#include <QtCore/qhash.h>
#include <QtCore/qlist.h>
#include <QtCore/qset.h>
#include <QtCore/qstring.h>

#include "DzSceneExportTypes.h"
#include "DzSceneMeshWriter.h"

class DzNode;
class DzProgress;
class DzSceneWalker;
struct DzSceneWalkEntry;

class DzSceneExporter
{
public:
	DzSceneExporter(const QString& propFolder, const QString& shotFolder, const QString& sceneName, const QString& shotName);

	/// Exports every prop, figure and instance, and lists every placement
	void exportScene(const DzSceneWalker& walker, DzSceneExportData& data, DzProgress* progress);

	/// Surface values of a node, to spot two copies with the same label but different materials
	static QString materialFingerprint(DzNode* node);

private:
	struct PropResult
	{
		QString meshId;       // empty if the prop could not be exported
		QString materialSet;  // Origin|Label
	};

	struct FigureItemResult
	{
		DzNode* node = nullptr;
		QString meshId;
		QString materialSet;
		QString item;      // "Body" or the item's clean label
		QString itemType;
	};

	QString ensureMaterialSet(DzNode* node, DzSceneExportData& data);
	PropResult exportProp(DzNode* node, DzSceneExportData& data);
	QList<FigureItemResult> exportFigure(DzNode* root, bool bRelativeToRoot, DzSceneExportData& data);
	bool writeFigureItem(DzNode* root, DzNode* node, const QString& itemName, const QString& itemType,
		const DzSceneMeshData& meshData, const DzSceneMeshWriter::Result& result, bool bRelativeToRoot,
		DzSceneExportData& data, FigureItemResult& outItem);
	static QStringList shapeSurfaces(DzNode* node);
	void placeInstance(const DzSceneWalkEntry& entry, const DzSceneWalker& walker, DzSceneExportData& data);
	void collectInstanceChildren(DzNode* node, QList<DzNode*>& out) const;

	QString propFilePath(const QString& origin, const QString& label, const QString& suffix) const;
	QString figureFilePath(const QString& figure, const QString& item);
	QString withinPathLimit(const QString& path, const QString& name) const;

	/// Longest FBX path written, leaving room under Windows' 260 for the FBX SDK's temp names
	static const int MAX_FILE_PATH = 240;

	QString m_propFolder;
	QString m_shotFolder;
	QString m_sceneName;
	QString m_shotName;
	QHash<QString, QString> m_meshIdByHash;   // prop content hash -> mesh id
	QHash<QString, QString> m_fileOwner;      // prop FBX path -> content hash
	QSet<QString> m_figureFiles;              // figure FBX paths used in this shot
	QHash<DzNode*, QList<FigureItemResult> > m_figures;  // root -> its baked items
	QSet<DzNode*> m_instancedRoots;           // figures some node instance points at
};
