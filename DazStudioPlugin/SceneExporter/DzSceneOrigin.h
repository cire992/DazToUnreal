#pragma once
// SCENE_EXPORTER: the folder a node's asset came from in the Daz content library.
// Material sets and props are organized by this folder plus the node label
// (replaces the content database product lookup of spec decisions 1 and 4).

#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

class DzNode;

struct DzSceneOriginInfo
{
	/// Content folder of the asset, for example "Danie_marforno/DMs NoEvil/WoodenBox B".
	/// "Unsorted" when the node has no asset file.
	QString folder;
	/// The asset file the folder was taken from (content relative)
	QString assetFile;
	/// Which reference the asset file came from, for testing: "Node", "NodeSource", "Geometry", ...
	QString foundVia;
};

class DzSceneOrigin
{
public:
	static DzSceneOriginInfo lookup(DzNode* node);

	/// "/data/Vendor/Product/thing.dsf" -> "Vendor/Product"
	static QString folderOf(const QString& assetFile);
};
