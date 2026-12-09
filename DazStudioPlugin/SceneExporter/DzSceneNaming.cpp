#include "DzSceneNaming.h"

#include <QtCore/qcryptographichash.h>
#include <QtCore/qdir.h>

QString DzSceneNaming::cleanLabel(const QString& label)
{
	QString result = label.trimmed();
	if (!result.endsWith(')'))
	{
		return result;
	}

	int open = result.lastIndexOf(" (");
	if (open < 0)
	{
		return result;
	}

	// Everything between " (" and ")" has to be digits
	QString inside = result.mid(open + 2, result.length() - open - 3);
	if (inside.isEmpty())
	{
		return result;
	}
	for (int i = 0; i < inside.length(); i++)
	{
		if (!inside[i].isDigit())
		{
			return result;
		}
	}

	return result.left(open).trimmed();
}

QString DzSceneNaming::sanitizeName(const QString& name)
{
	QString result;
	result.reserve(name.length());
	bool lastWasUnderscore = false;
	for (int i = 0; i < name.length(); i++)
	{
		const QChar c = name[i];
		const ushort u = c.unicode();
		const bool bValid = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u == '-' || u == '_';
		const QChar out = bValid ? c : QChar('_');
		if (out == '_')
		{
			if (lastWasUnderscore)
			{
				continue;
			}
			lastWasUnderscore = true;
		}
		else
		{
			lastWasUnderscore = false;
		}
		result.append(out);
	}

	while (result.startsWith('_'))
	{
		result.remove(0, 1);
	}
	while (result.endsWith('_'))
	{
		result.chop(1);
	}
	return result;
}

QString DzSceneNaming::shortHash(const QString& text)
{
	return QString(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Md5).toHex()).left(8);
}

QString DzSceneNaming::fileSafeName(const QString& name)
{
	const QString clean = sanitizeName(name);
	if (!clean.isEmpty() || name.trimmed().isEmpty())
	{
		return clean;
	}
	return "n" + shortHash(name);
}

bool DzSceneNaming::splitTrailingNumber(const QString& name, QString& prefix, int& number, int& digits)
{
	int i = name.length();
	while (i > 0 && name[i - 1].isDigit())
	{
		i--;
	}
	digits = name.length() - i;
	prefix = name.left(i);
	if (digits == 0)
	{
		number = 0;
		return false;
	}
	number = name.mid(i).toInt();
	return true;
}

QString DzSceneNaming::suggestNextShotName(const QStringList& existingShots, const QString& lastShot)
{
	QString prefix = "Shot";
	int digits = 2;
	int highest = 0;

	if (!lastShot.isEmpty())
	{
		int number = 0;
		int lastDigits = 0;
		if (splitTrailingNumber(lastShot, prefix, number, lastDigits))
		{
			digits = lastDigits;
			highest = number;
		}
		else
		{
			// A name without a number counts as the first of its sequence
			prefix = lastShot;
			highest = 1;
		}
	}

	foreach (const QString& shot, existingShots)
	{
		QString shotPrefix;
		int number = 0;
		int shotDigits = 0;
		if (splitTrailingNumber(shot, shotPrefix, number, shotDigits))
		{
			if (shotPrefix.compare(prefix, Qt::CaseInsensitive) == 0 && number > highest)
			{
				highest = number;
			}
		}
		else if (shot.compare(prefix, Qt::CaseInsensitive) == 0 && highest < 1)
		{
			highest = 1;
		}
	}

	return prefix + QString::number(highest + 1).rightJustified(digits, '0');
}

QStringList DzSceneNaming::existingShots(const QString& sceneFolder)
{
	QDir dir(sceneFolder);
	if (!dir.exists())
	{
		return QStringList();
	}
	return dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}
