#include "DzSceneLog.h"

#include <QtCore/qdatetime.h>
#include <QtCore/qfile.h>

#include <dzapp.h>

namespace
{
	QFile* s_file = nullptr;
}

void DzSceneLog::open(const QString& filePath)
{
	close();
	s_file = new QFile(filePath);
	if (!s_file->open(QIODevice::WriteOnly | QIODevice::Text))
	{
		delete s_file;
		s_file = nullptr;
	}
}

void DzSceneLog::write(const QString& message)
{
	dzApp->log("DazToUnreal Scene Export: " + message);
	if (s_file)
	{
		const QString line = QTime::currentTime().toString("hh:mm:ss.zzz") + "  " + message + "\n";
		s_file->write(line.toUtf8());
		s_file->flush();
	}
}

void DzSceneLog::close()
{
	if (s_file)
	{
		s_file->close();
		delete s_file;
		s_file = nullptr;
	}
}
