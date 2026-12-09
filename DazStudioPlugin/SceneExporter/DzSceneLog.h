#pragma once
// SCENE_EXPORTER: step log for scene exports. Lines go to the Daz Studio log and
// to <Shot>/SceneExport.log, which is flushed after every line so the last step
// before a crash or freeze is always on disk.

#include <QtCore/qstring.h>

namespace DzSceneLog
{
	void open(const QString& filePath);
	void write(const QString& message);
	void close();
}
