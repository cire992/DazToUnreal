#pragma once
// SCENE_EXPORTER: settings shared by the scene exporter. They live in the same
// QSettings store as the Daz to Unreal bridge, so the scene exporter uses the
// bridge's Port and Intermediate Folder without asking for them again.

#include <QtCore/qsettings.h>
#include <QtCore/qdir.h>
#include <QtCore/qstring.h>

#include "dzbridge.h"

namespace DzSceneSettings
{
	static const char* const KEY_ENABLED = "SceneExportEnabled";
	static const char* const KEY_LAST_SCENE = "SceneExportLastScene";
	static const char* const KEY_LAST_SHOT_PREFIX = "SceneExportLastShot_";

	inline QString defaultIntermediatePath()
	{
		return DTU_DOCUMENTS_LOCATION + QDir::separator() + "DazToUnreal";
	}

	inline QSettings* create()
	{
		return new QSettings("Daz 3D", "DazToUnreal");
	}

	inline bool isEnabled()
	{
		QSettings settings("Daz 3D", "DazToUnreal");
		return settings.value(KEY_ENABLED, true).toBool();
	}

	inline QString intermediatePath()
	{
		QSettings settings("Daz 3D", "DazToUnreal");
		QString path = settings.value("IntermediatePath").toString();
		if (path.isEmpty())
		{
			path = defaultIntermediatePath();
		}
		return QDir::fromNativeSeparators(path);
	}

	inline int port()
	{
		QSettings settings("Daz 3D", "DazToUnreal");
		bool ok = false;
		int value = settings.value("Port", 32345).toInt(&ok);
		return ok && value > 0 ? value : 32345;
	}

	/// Root of all scene exports: <IntermediatePath>/SceneExports
	inline QString exportRoot()
	{
		return intermediatePath() + "/SceneExports";
	}
}
