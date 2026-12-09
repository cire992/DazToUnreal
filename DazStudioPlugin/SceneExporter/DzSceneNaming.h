#pragma once
// SCENE_EXPORTER: naming rules for the scene exporter (label cleanup, scene and
// shot names, next-shot suggestion).

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

class DzSceneNaming
{
public:
	/// Strips Daz's duplicate-label suffix: one trailing " (<digits>)".
	/// "couch02 (2)" -> "couch02". "couch02" and "Couch (Red)" are unchanged.
	static QString cleanLabel(const QString& label);

	/// Makes a scene or shot name safe for folders and Unreal package paths:
	/// every character outside [A-Za-z0-9_-] becomes '_', runs of '_' collapse,
	/// and leading/trailing '_' are trimmed.
	static QString sanitizeName(const QString& name);

	/// sanitizeName for labels and surfaces that become file and slot names. A name
	/// with no usable characters (all non-Latin letters, all symbols) becomes
	/// "n" + 8 hex digits of its MD5, so two such names stay apart.
	static QString fileSafeName(const QString& name);

	/// First 8 hex digits of the MD5 of the text
	static QString shortHash(const QString& text);

	/// Suggests the next shot name in sequence. The prefix and zero padding come
	/// from lastShot (or "Shot" with 2 digits when there is no history); the
	/// number is one higher than any existing shot with that prefix.
	/// Shot01 -> Shot02, Shot09 -> Shot10, CloseUp3 -> CloseUp4, none -> Shot01.
	static QString suggestNextShotName(const QStringList& existingShots, const QString& lastShot);

	/// Lists the shot folders already exported for a scene.
	static QStringList existingShots(const QString& sceneFolder);

private:
	/// Splits "Shot07" into "Shot", 7 and 2 (digit count). Returns false when there
	/// are no trailing digits.
	static bool splitTrailingNumber(const QString& name, QString& prefix, int& number, int& digits);
};
