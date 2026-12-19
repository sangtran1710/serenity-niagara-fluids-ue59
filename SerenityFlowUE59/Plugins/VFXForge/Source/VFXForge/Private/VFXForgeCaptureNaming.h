#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SourceArt/VFXForgeSourceArtGate.h"

/** Holds an exclusive per-effect CREATE_NEW lock until the capture/index is finalized.
 * Crashed writers leave a visible lock; never silently reclaim it or overwrite their evidence. */
namespace VFXForgeCaptureNaming
{
inline bool ValidName(const FString& Name)
{
	if (Name.IsEmpty() || Name.Len() > 64 || !FChar::IsAlpha(Name[0])) return false;
	for (TCHAR C : Name) if (!FChar::IsAlnum(C) && C != TEXT('_')) return false;
	return true;
}

inline bool SaveJson(const FString& Path, const TSharedRef<FJsonObject>& Json)
{
	FString Text; auto Writer = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(Json, Writer)) return false;
	const FString Temporary = Path + TEXT(".pending");
	if (!FFileHelper::SaveStringToFile(Text, *Temporary)) return false;
	return IFileManager::Get().Move(*Path, *Temporary, true, true);
}

/** Preserve the legacy root; only accept the declared three-level layout under the new root. */
inline bool CanonicalCaptureDirectory(const FString& Directory, FString& Out, const FString& SavedRoot = FPaths::ProjectSavedDir())
{
	if (!VFXForgeSourceArt::CanonicalPath(Directory, Out)) return false;
	FString Root;
	if (VFXForgeSourceArt::CanonicalPath(SavedRoot / TEXT("VFXForge/Reviews"), Root) && FPaths::IsUnderDirectory(Out, Root)) return true;
	if (!VFXForgeSourceArt::CanonicalPath(SavedRoot / TEXT("Forge/Effects"), Root) || !FPaths::IsUnderDirectory(Out, Root)) return false;
	FString Relative = Out;
	if (!FPaths::MakePathRelativeTo(Relative, *(Root + TEXT("/")))) return false;
	TArray<FString> Parts; Relative.ParseIntoArray(Parts, TEXT("/"));
	const bool Layout=Parts.Num()==3||(Parts.Num()==4&&(Parts[3]==TEXT("front")||Parts[3]==TEXT("side")||Parts[3]==TEXT("top_down")||Parts[3]==TEXT("combat")||Parts[3]==TEXT("repeat")));
	return Layout && ValidName(Parts[0]) && Parts[1] == TEXT("Captures")
		&& Parts[2].Len() > 3 && FChar::IsDigit(Parts[2][0]) && FChar::IsDigit(Parts[2][1]) && Parts[2][2] == TEXT('_')
		&& FCString::Atoi(*Parts[2].Left(2)) > 0 && ValidName(Parts[2].Mid(3));
}

class FReservation
{
public:
	FString Directory;
	FString CaptureId;
	FString Error;
	~FReservation()
	{
		if (Lock) { if (!bFinished && Row.IsValid()) Finish(TEXT("failed_or_interrupted")); Lock.Reset(); IFileManager::Get().Delete(*LockPath); }
	}
	bool Acquire(const FString& EffectsRoot, const FString& Effect, const FString& Name)
	{
		if (!ValidName(Effect) || !ValidName(Name)) { Error = TEXT("effect_name/capture_name must be 1..64 letters/digits/underscore, starting with a letter."); return false; }
		const FString Root = FPaths::ConvertRelativePathToFull(EffectsRoot);
		const FString Captures = Root / Effect / TEXT("Captures");
		if (!IFileManager::Get().MakeDirectory(*Captures, true)) { Error = TEXT("Cannot create capture root."); return false; }
		FString CanonicalRoot, CanonicalCaptures;
		if (!VFXForgeSourceArt::CanonicalPath(Root, CanonicalRoot) || !VFXForgeSourceArt::CanonicalPath(Captures, CanonicalCaptures)
			|| !FPaths::IsUnderDirectory(CanonicalCaptures, CanonicalRoot))
		{ Error = TEXT("Capture directory escapes the canonical effects root."); return false; }
		LockPath = Captures / TEXT(".allocation.lock");
		Lock.Reset(IFileManager::Get().CreateFileWriter(*LockPath, FILEWRITE_NoReplaceExisting));
		if (!Lock) { Error = TEXT("Capture slot busy or retained allocation lock; inspect the owning process before manual recovery."); return false; }
		IndexPath = Captures / TEXT("captures.json"); Index = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Rows;
		if (IFileManager::Get().FileExists(*IndexPath))
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *IndexPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Index)
				|| !Index.IsValid() || !Index->HasTypedField<EJson::Array>(TEXT("captures")))
			{ Error = TEXT("Existing captures.json is invalid; not overwritten."); return false; }
			Rows = Index->GetArrayField(TEXT("captures"));
		}
		int32 Maximum = 0; TArray<FString> Folders; IFileManager::Get().FindFiles(Folders, *(Captures / TEXT("*")), false, true);
		for (const FString& Folder : Folders)
			if (Folder.Len() >= 3 && FChar::IsDigit(Folder[0]) && FChar::IsDigit(Folder[1]) && Folder[2] == TEXT('_')) Maximum = FMath::Max(Maximum, FCString::Atoi(*Folder.Left(2)));
		for (const auto& Value : Rows)
		{
			double Number = 0;
			if (!Value.IsValid() || !Value->AsObject().IsValid() || !Value->AsObject()->TryGetNumberField(TEXT("number"), Number)
				|| Number < 1 || Number > 99 || Number != FMath::FloorToDouble(Number)) { Error = TEXT("Invalid index entry; not overwritten."); return false; }
			Maximum = FMath::Max(Maximum, static_cast<int32>(Number));
		}
		if (Maximum >= 99) { Error = TEXT("Two-digit capture capacity exhausted; no wrap or overwrite."); return false; }
		Directory = Captures / FString::Printf(TEXT("%02d_%s"), Maximum + 1, *Name);
		if (IFileManager::Get().DirectoryExists(*Directory) || !IFileManager::Get().MakeDirectory(*Directory, false)) { Error = TEXT("Capture destination collision or creation failure."); return false; }
		CaptureId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Row = MakeShared<FJsonObject>(); Row->SetNumberField(TEXT("number"), Maximum + 1); Row->SetStringField(TEXT("name"), Name);
		Row->SetStringField(TEXT("capture_id"), CaptureId); Row->SetStringField(TEXT("directory"), FPaths::GetCleanFilename(Directory));
		Row->SetStringField(TEXT("status"), TEXT("pending")); Row->SetStringField(TEXT("created_at_utc"), FDateTime::UtcNow().ToIso8601());
		Rows.Add(MakeShared<FJsonValueObject>(Row)); Index->SetNumberField(TEXT("schema_version"), 1); Index->SetArrayField(TEXT("captures"), Rows);
		if (!SaveJson(IndexPath, Index.ToSharedRef())) { Error = TEXT("Capture reserved but index write failed; retained directory requires inspection."); return false; }
		return true;
	}
	bool Finish(const FString& Status, const FString& Manifest = TEXT("sequence_manifest.json"))
	{
		if (!Row.IsValid()) return false;
		Row->SetStringField(TEXT("status"), Status); Row->SetStringField(TEXT("manifest"), Manifest);
		bFinished = SaveJson(IndexPath, Index.ToSharedRef()); return bFinished;
	}
	void SetViews(const TArray<FString>& Views)
	{
		TArray<TSharedPtr<FJsonValue>> Values; for(const auto& View:Views)Values.Add(MakeShared<FJsonValueString>(View));
		if(Row){Row->SetArrayField(TEXT("view_set"),Values);Row->SetStringField(TEXT("view_coverage"),Views.Num()>1?TEXT("multi_view"):TEXT("single_view"));}
	}
private:
	FString LockPath, IndexPath;
	TUniquePtr<FArchive> Lock;
	TSharedPtr<FJsonObject> Index, Row;
	bool bFinished = false;
};
}
