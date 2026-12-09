#pragma once
// SCENE_EXPORTER: the Unreal side of Daz to Unreal: Export Scene. Reached only from FDazToUnrealModule::Tick when
// the received file is a shot manifest; .dtu files keep going to ImportFromDaz.
//
// The import itself isn't here: a shot goes into DazAssets by DazAssets' own import rules (desk decision 0093), the
// rules Exchange's sends follow too, so a prop sent with the button and the same prop imported by Exchange are one
// asset. They are Python, in the DazAssets plugin (Content/Python/dazassets/scene.py); this hands them the manifest
// and says what they did. No level is made.

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDazSceneExporter, Log, All);

class FDazSceneImporter
{
public:
	/** True for a shot manifest ("ManifestType": "DazSceneShot"), false for a .dtu */
	static bool IsSceneManifest(const TSharedPtr<FJsonObject>& JsonObject);

	/** Imports one shot into DazAssets (dazassets.scene.import_manifest) and notifies what it did. */
	static void Import(const FString& FileName);

private:
	static void Notify(const FText& Message, bool bSuccess);
};
