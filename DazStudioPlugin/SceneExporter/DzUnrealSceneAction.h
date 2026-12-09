#pragma once
// SCENE_EXPORTER: the "Daz to Unreal: Export Scene" action. It exports the whole
// scene for the scene exporter and never runs the bridge's asset export.
//
// It derives from DzBridgeAction only to reuse the bridge's material property
// capture; exportHD(), exportAsset() and writeConfiguration() are never called.

#include <DzBridgeAction.h>

#include "dzbridge.h"
#include "DzSceneExportTypes.h"

class DzUnrealSceneAction : public DZ_BRIDGE_NAMESPACE::DzBridgeAction, public IDzSceneSurfaceWriter {
	Q_OBJECT
public:
	DzUnrealSceneAction();

	/// IDzSceneSurfaceWriter: one bridge material block per surface of the node
	void writeSurfaces(DzJsonWriter& writer, DzNode* node) override;

protected:
	void executeAction() override;

	// Required by DzBridgeAction; the scene exporter has no .dtu or FBX options
	void writeConfiguration() override {}
	void setExportOptions(DzFileIOSettings& ExportOptions) override { Q_UNUSED(ExportOptions); }
	QString readGuiRootFolder() override;

	// Writes the property exactly like the bridge, then records its texture
	void writeMaterialProperty(DzNode* Node, DzJsonWriter& Writer, QTextStream* pCSVstream, DzMaterial* Material, DzProperty* Property) override;

private:
	bool prepareShotFolder(const QString& shotFolder, QString& errorMessage);
	static bool removeFolderContents(const QString& folder);
	bool sendToUnreal(const QString& manifestPath, QString& errorMessage);
	void recordTexture(const QString& textureFile);
	static QString runtimePathFor(const QString& file);

	DzSceneExportData* m_pExportData = nullptr;
	QString m_sTempTextureFolder;
};
