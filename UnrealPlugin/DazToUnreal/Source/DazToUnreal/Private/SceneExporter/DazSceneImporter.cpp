#include "DazSceneImporter.h"

#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY(LogDazSceneExporter);

#define LOCTEXT_NAMESPACE "DazSceneExporter"

namespace DazSceneImporterPrivate
{
	/**
	 * The Python that imports the manifest at Path. The path goes in as hex of its UTF-8 bytes, decoded by Python
	 * (bytes.fromhex), so no character in it can end the literal or run as code. (The environment can't carry it:
	 * Python reads os.environ once, at its start.) DazAssets' rules are reloaded from disk each time: an editor that
	 * stays open keeps a module once imported.
	 */
	FString Command(const FString& Path)
	{
		const FTCHARToUTF8 Utf8(*Path);
		const FString Hex = BytesToHex(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		return FString::Printf(TEXT("py import importlib, dazassets.rules, dazassets.importer, dazassets.scene; ")
			TEXT("[importlib.reload(m) for m in (dazassets.rules, dazassets.importer, dazassets.scene)]; ")
			TEXT("dazassets.scene.import_manifest(bytes.fromhex('%s').decode('utf-8'))"), *Hex);
	}
}

bool FDazSceneImporter::IsSceneManifest(const TSharedPtr<FJsonObject>& JsonObject)
{
	FString ManifestType;
	return JsonObject.IsValid()
		&& JsonObject->TryGetStringField(TEXT("ManifestType"), ManifestType)
		&& ManifestType == TEXT("DazSceneShot");
}

void FDazSceneImporter::Import(const FString& FileName)
{
	using namespace DazSceneImporterPrivate;

	const FString Path = FPaths::ConvertRelativePathToFull(FileName).Replace(TEXT("\\"), TEXT("/"));
	const FString ResultPath = Path + TEXT(".result.json");
	const FDateTime Started = FDateTime::UtcNow() - FTimespan::FromSeconds(2.0);
	UE_LOG(LogDazSceneExporter, Log, TEXT("Daz scene %s: importing into DazAssets"), *Path);

	const bool bRan = GEditor && GEditor->Exec(GEditor->GetEditorWorldContext().World(), *Command(Path));

	// What the rules did, written beside the manifest (an older result from an earlier import doesn't count)
	FString Text;
	TSharedPtr<FJsonObject> Result;
	const FDateTime Written = IFileManager::Get().GetTimeStamp(*ResultPath);
	if (bRan && Written != FDateTime::MinValue() && Written >= Started && FFileHelper::LoadFileToString(Text, *ResultPath))
	{
		TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Result))
		{
			Result.Reset();
		}
	}
	if (!Result.IsValid())
	{
		UE_LOG(LogDazSceneExporter, Error, TEXT("Daz scene %s: DazAssets' import rules didn't run. The scene exporter needs the DazAssets plugin (with its Content/Python) and the Python Editor Script Plugin enabled; see the Output Log."), *Path);
		Notify(LOCTEXT("SceneImportNoRules", "Daz scene import failed: DazAssets' import rules didn't run (the DazAssets plugin and the Python Editor Script Plugin must be enabled). See the Output Log."), false);
		return;
	}

	const FString Summary = Result->GetStringField(TEXT("summary"));
	const bool bOk = Result->GetBoolField(TEXT("ok"));
	const TArray<TSharedPtr<FJsonValue>>* Failed = nullptr;
	FString FailedText;
	if (Result->TryGetArrayField(TEXT("failed"), Failed))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Failed)
		{
			UE_LOG(LogDazSceneExporter, Error, TEXT("  %s"), *Value->AsString());
			if (FailedText.Len() < 400)
			{
				FailedText += TEXT("\n") + Value->AsString();
			}
		}
	}
	UE_LOG(LogDazSceneExporter, Log, TEXT("Daz scene %s: %s"), *FPaths::GetBaseFilename(Path), *Summary);
	Notify(FText::Format(LOCTEXT("SceneImported", "Daz scene {0} into DazAssets:\n{1}{2}"),
		FText::FromString(FPaths::GetBaseFilename(Path).Replace(TEXT(".dzshot"), TEXT(""))), FText::FromString(Summary),
		FText::FromString(FailedText)), bOk);
}

void FDazSceneImporter::Notify(const FText& Message, bool bSuccess)
{
	// Commandlets have no UI
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}
	FNotificationInfo Info(Message);
	Info.ExpireDuration = bSuccess ? 6.0f : 10.0f;
	Info.bUseLargeFont = false;
	TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
	if (Item.IsValid())
	{
		Item->SetCompletionState(bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
	}
}

#undef LOCTEXT_NAMESPACE
