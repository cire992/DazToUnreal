#pragma once
// SCENE_EXPORTER: writes the shot manifest (<Scene>_<Shot>.dzshot.json), the
// only handoff between the Daz and Unreal sides of a scene export.

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

#include "DzSceneExportTypes.h"

class DzNode;
class DzJsonWriter;
class DzSceneWalker;

struct DzSceneManifestInfo
{
	QString sceneName;
	QString shotName;
	QString exportFolder;  // <root>/<Scene>/<Shot>
	QString propFolder;    // <root>/_Props
	QString dazSceneFile;
};

class DzSceneManifestWriter
{
public:
	static const int MANIFEST_VERSION = 1;

	/// Writes the manifest and returns its path, or an empty string on failure.
	static QString write(const DzSceneManifestInfo& info, const DzSceneWalker& walker, DzSceneExportData& data,
		IDzSceneSurfaceWriter& surfaceWriter, QString& errorMessage);

	static QString manifestFileName(const QString& sceneName, const QString& shotName);

private:
	static void writeMeshes(DzJsonWriter& writer, const DzSceneExportData& data);
	static void writeMaterialSets(DzJsonWriter& writer, const DzSceneExportData& data, IDzSceneSurfaceWriter& surfaceWriter);
	static void writeTextures(DzJsonWriter& writer, const DzSceneExportData& data);
	static void writePlacements(DzJsonWriter& writer, const DzSceneExportData& data);
	static void writeTransform(DzJsonWriter& writer, const DzScenePlacement& placement);
};
