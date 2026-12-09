#pragma once
// SCENE_EXPORTER: walks the whole Daz scene and classifies every node for the
// scene exporter. It only reads the scene; nothing is changed.

#include <QtCore/qlist.h>
#include <QtCore/qset.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

class DzNode;
class DzSkeleton;

struct DzSceneWalkEntry
{
	enum Kind
	{
		FigureBody,  // root of a posed figure; baked
		FigureItem,  // wardrobe, hair or geograft following a figure; baked
		Prop,        // reusable static mesh in local space
		Instance     // node instance; places its target's mesh
	};

	Kind kind = Prop;
	DzNode* node = nullptr;
	DzNode* figureRoot = nullptr;  // FigureBody / FigureItem: the root figure
	DzNode* instanceTarget = nullptr;  // Instance: the node it copies
	QString itemType;  // "Body", "Wardrobe", "Hair" or "Geograft"
};

class DzSceneWalker
{
public:
	void walk();

	const QList<DzSceneWalkEntry>& getEntries() const { return m_entries; }
	const QStringList& getWarnings() const { return m_warnings; }

	int countKind(DzSceneWalkEntry::Kind kind) const;
	int getSkippedLights() const { return m_skippedLights; }
	int getSkippedCameras() const { return m_skippedCameras; }
	int getSkippedHidden() const { return m_skippedHidden; }

	static QString kindName(DzSceneWalkEntry::Kind kind);

	/// True when the node takes the figure path (baked), false for a reusable prop.
	/// Works for nodes the walk skipped too, such as a hidden instance target.
	bool isFigurePath(DzNode* node) const;

	/// The visible wardrobe, hair and geografts that follow root (directly or
	/// through another follower), in Scene pane order
	static QList<DzNode*> figureItems(DzNode* root);

	/// "Wardrobe", "Hair" or "Geograft" for a follower
	static QString itemTypeOf(DzNode* follower);

	/// True when a morph is dialed away from its default or a bone is posed
	/// (answer 8.3). A rigged prop at rest is not modified.
	static bool isModified(DzNode* node, QString* reason = nullptr);

	static DzSkeleton* findRootFigure(DzSkeleton* skeleton);

private:
	void collect(DzNode* node);
	void classify(DzNode* node);
	static bool isActor(DzNode* node);
	static void collectFollowers(DzNode* node, DzSkeleton* root, QList<DzNode*>& items);

	QList<DzNode*> m_visibleNodes;
	QSet<DzSkeleton*> m_followTargets;
	QList<DzSceneWalkEntry> m_entries;
	QStringList m_warnings;
	int m_skippedLights = 0;
	int m_skippedCameras = 0;
	int m_skippedHidden = 0;
};
