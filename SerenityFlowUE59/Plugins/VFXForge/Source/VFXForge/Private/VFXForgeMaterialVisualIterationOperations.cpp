#include "VFXForgeMaterialVisualIterationOperations.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"
#include "Math/UnrealMathUtility.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeMaterialRuntimeOperations.h"
#include "VFXForgeVisualProbeOperations.h"

namespace
{

TSharedRef<FJsonObject> MakeIterationError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool HasOnlyIterationFields(const TSharedPtr<FJsonObject>& Input, const TArray<FString>& AllowedFields, TSharedPtr<FJsonObject>& OutResult)
{
	for (const auto& Pair : Input->Values)
	{
		if (!AllowedFields.Contains(FString(*Pair.Key)))
		{
			OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), FString::Printf(TEXT("Unknown field: %s"), *Pair.Key));
			return false;
		}
	}
	return true;
}

bool IsSafeIterationFilenameStem(const FString& Stem)
{
	if (Stem.IsEmpty() || Stem.Len() > 64) return false;
	for (const TCHAR C : Stem)
	{
		const bool bAsciiAlphaNumeric =
			(C >= TEXT('A') && C <= TEXT('Z'))
			|| (C >= TEXT('a') && C <= TEXT('z'))
			|| (C >= TEXT('0') && C <= TEXT('9'));
		if (!(bAsciiAlphaNumeric || C == TEXT('-') || C == TEXT('_'))) return false;
	}
	return true;
}

bool ReadOptionalIterationArray(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	const TArray<TSharedPtr<FJsonValue>>*& OutArray,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutArray = nullptr;
	if (!Input->HasField(Field)) return true;
	if (!Input->TryGetArrayField(Field, OutArray) || !OutArray)
	{
		OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an array."), Field));
		return false;
	}
	return true;
}

bool ValidateIterationParameterNames(
	const TArray<TSharedPtr<FJsonValue>>* Scalars,
	const TArray<TSharedPtr<FJsonValue>>* Vectors,
	const TArray<TSharedPtr<FJsonValue>>* Textures,
	TSharedPtr<FJsonObject>& OutResult)
{
	TSet<FName> Names;
	for (const TArray<TSharedPtr<FJsonValue>>* Array : { Scalars, Vectors, Textures })
	{
		if (!Array) continue;
		for (const TSharedPtr<FJsonValue>& Value : *Array)
		{
			FString Name;
			if (!Value.IsValid() || Value->Type != EJson::Object || !Value->AsObject().IsValid() || !Value->AsObject()->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
			{
				continue; // The existing setter returns the detailed item-validation error.
			}
			const FName Key(*Name);
			if (Names.Contains(Key))
			{
				OutResult = MakeIterationError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Parameter %s occurs more than once in the iteration batch."), *Name));
				return false;
			}
			Names.Add(Key);
		}
	}
	return true;
}

struct FIterationSnapshot
{
	TArray<FMaterialParameterInfo> ScalarInfos;
	TArray<float> ScalarValues;
	TArray<FMaterialParameterInfo> VectorInfos;
	TArray<FLinearColor> VectorValues;
	TArray<FMaterialParameterInfo> TextureInfos;
	TArray<UTexture*> TextureValues;
};

void TakeSnapshot(UMaterialInstanceDynamic* MID, FIterationSnapshot& OutSnapshot)
{
	TArray<FGuid> Ids;
	MID->GetAllScalarParameterInfo(OutSnapshot.ScalarInfos, Ids); Ids.Reset();
	OutSnapshot.ScalarValues.SetNum(OutSnapshot.ScalarInfos.Num());
	for (int32 i = 0; i < OutSnapshot.ScalarInfos.Num(); ++i) MID->GetScalarParameterValue(OutSnapshot.ScalarInfos[i], OutSnapshot.ScalarValues[i]);

	MID->GetAllVectorParameterInfo(OutSnapshot.VectorInfos, Ids); Ids.Reset();
	OutSnapshot.VectorValues.SetNum(OutSnapshot.VectorInfos.Num());
	for (int32 i = 0; i < OutSnapshot.VectorInfos.Num(); ++i) MID->GetVectorParameterValue(OutSnapshot.VectorInfos[i], OutSnapshot.VectorValues[i]);

	MID->GetAllTextureParameterInfo(OutSnapshot.TextureInfos, Ids); Ids.Reset();
	OutSnapshot.TextureValues.SetNum(OutSnapshot.TextureInfos.Num());
	for (int32 i = 0; i < OutSnapshot.TextureInfos.Num(); ++i) MID->GetTextureParameterValue(OutSnapshot.TextureInfos[i], OutSnapshot.TextureValues[i]);
}

bool RollbackParameters(UMaterialInstanceDynamic* MID, const FIterationSnapshot& Snapshot, const TSharedPtr<FJsonObject>& SetResult, TArray<FString>& OutFailedRollbacks)
{
	bool bAllSuccess = true;
	const TArray<TSharedPtr<FJsonValue>>* ScalarNames = nullptr;
	if (SetResult->TryGetArrayField(TEXT("scalar_changed_names"), ScalarNames) && ScalarNames)
	{
		for (const TSharedPtr<FJsonValue>& Val : *ScalarNames)
		{
			FString Name = Val->AsString();
			int32 Idx = Snapshot.ScalarInfos.IndexOfByPredicate([&](const FMaterialParameterInfo& I) { return I.Name.ToString() == Name; });
			if (Idx != INDEX_NONE) { MID->SetScalarParameterValueByInfo(Snapshot.ScalarInfos[Idx], Snapshot.ScalarValues[Idx]); }
			else { OutFailedRollbacks.Add(Name); bAllSuccess = false; }
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* VectorNames = nullptr;
	if (SetResult->TryGetArrayField(TEXT("vector_changed_names"), VectorNames) && VectorNames)
	{
		for (const TSharedPtr<FJsonValue>& Val : *VectorNames)
		{
			FString Name = Val->AsString();
			int32 Idx = Snapshot.VectorInfos.IndexOfByPredicate([&](const FMaterialParameterInfo& I) { return I.Name.ToString() == Name; });
			if (Idx != INDEX_NONE) { MID->SetVectorParameterValueByInfo(Snapshot.VectorInfos[Idx], Snapshot.VectorValues[Idx]); }
			else { OutFailedRollbacks.Add(Name); bAllSuccess = false; }
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* TextureNames = nullptr;
	if (SetResult->TryGetArrayField(TEXT("texture_changed_names"), TextureNames) && TextureNames)
	{
		for (const TSharedPtr<FJsonValue>& Val : *TextureNames)
		{
			FString Name = Val->AsString();
			int32 Idx = Snapshot.TextureInfos.IndexOfByPredicate([&](const FMaterialParameterInfo& I) { return I.Name.ToString() == Name; });
			if (Idx != INDEX_NONE) { MID->SetTextureParameterValueByInfo(Snapshot.TextureInfos[Idx], Snapshot.TextureValues[Idx]); }
			else { OutFailedRollbacks.Add(Name); bAllSuccess = false; }
		}
	}
	return bAllSuccess;
}

}

bool FVFXForgeMaterialVisualIterationOperations::IterateLiveMaterialVisual(FVFXForgeLiveMaterialSessionStore& SessionStore, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread()) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_THREAD_ERROR"), TEXT("Must be called on the Game Thread.")); return false; }
	if (!Input.IsValid()) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("Input must be an object.")); return false; }
	if (!HasOnlyIterationFields(Input, {TEXT("live_session_id"), TEXT("scalar_parameters"), TEXT("vector_parameters"), TEXT("texture_parameters"), TEXT("capture"), TEXT("expected_previous_hash"), TEXT("require_visual_change")}, OutResult)) return false;

	FString SessionId;
	if (!Input->TryGetStringField(TEXT("live_session_id"), SessionId) || SessionId.IsEmpty()) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("live_session_id is required.")); return false; }
	
	FVFXForgeLiveMaterialSession* Session = SessionStore.Find(SessionId);
	if (!Session) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_SESSION_NOT_FOUND"), TEXT("live_session_id is unknown.")); return false; }

	FString ExpectedHash;
	if (Input->HasField(TEXT("expected_previous_hash")))
	{
		if (!Input->TryGetStringField(TEXT("expected_previous_hash"), ExpectedHash)) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("expected_previous_hash must be a string.")); return false; }
		bool bIsHex = true;
		for (TCHAR C : ExpectedHash) { if (!FChar::IsHexDigit(C)) { bIsHex = false; break; } }
		if (ExpectedHash.Len() != 32 || !bIsHex) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("expected_previous_hash must be exactly 32 hexadecimal characters.")); return false; }
		if (Session->LastHash != ExpectedHash) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_BASELINE_MISMATCH"), TEXT("The expected_previous_hash does not match the actual last hash of this session.")); return false; }
	}

	bool bRequireVisualChange = false;
	if (Input->HasField(TEXT("require_visual_change")) && !Input->TryGetBoolField(TEXT("require_visual_change"), bRequireVisualChange)) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("require_visual_change must be a boolean.")); return false; }

	const TArray<TSharedPtr<FJsonValue>>* Scalars = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Vectors = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
	if (!ReadOptionalIterationArray(Input, TEXT("scalar_parameters"), Scalars, OutResult)
		|| !ReadOptionalIterationArray(Input, TEXT("vector_parameters"), Vectors, OutResult)
		|| !ReadOptionalIterationArray(Input, TEXT("texture_parameters"), Textures, OutResult)
		|| !ValidateIterationParameterNames(Scalars, Vectors, Textures, OutResult)) return false;
	if ((!Scalars || Scalars->IsEmpty()) && (!Vectors || Vectors->IsEmpty()) && (!Textures || Textures->IsEmpty()))
	{
		OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_EMPTY_BATCH"), TEXT("Provide at least one parameter to change.")); return false;
	}

	int32 ImageSize = 256;
	FString FilenameStem;
	if (Input->HasField(TEXT("capture")))
	{
		const TSharedPtr<FJsonObject>* CaptureObject = nullptr;
		if (!Input->TryGetObjectField(TEXT("capture"), CaptureObject) || !CaptureObject || !CaptureObject->IsValid()) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("capture must be an object.")); return false; }
		if (!HasOnlyIterationFields(*CaptureObject, { TEXT("image_size"), TEXT("filename_stem") }, OutResult)) return false;
		if ((*CaptureObject)->HasField(TEXT("image_size")))
		{
			double RawSize = 0.0;
			if (!(*CaptureObject)->TryGetNumberField(TEXT("image_size"), RawSize) || !FMath::IsFinite(RawSize) || FMath::FloorToDouble(RawSize) != RawSize || RawSize < 128.0 || RawSize > 1024.0) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("capture.image_size must be an integer in [128, 1024].")); return false; }
			ImageSize = static_cast<int32>(RawSize);
		}
		if ((*CaptureObject)->HasField(TEXT("filename_stem")) && (!(*CaptureObject)->TryGetStringField(TEXT("filename_stem"), FilenameStem) || !IsSafeIterationFilenameStem(FilenameStem))) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"), TEXT("capture.filename_stem must be 1-64 ASCII characters from [A-Za-z0-9_-].")); return false; }
	}

	UMaterialInstanceDynamic* MID = Session->DynamicMaterial.Get();
	if (!MID) { OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_TARGET_STALE"), TEXT("Session is stale.")); return false; }

	FIterationSnapshot Snapshot;
	TakeSnapshot(MID, Snapshot);

	TSharedRef<FJsonObject> SetInput = MakeShared<FJsonObject>();
	SetInput->SetStringField(TEXT("live_session_id"), SessionId);
	if (Scalars) SetInput->SetArrayField(TEXT("scalar_parameters"), *Scalars);
	if (Vectors) SetInput->SetArrayField(TEXT("vector_parameters"), *Vectors);
	if (Textures) SetInput->SetArrayField(TEXT("texture_parameters"), *Textures);

	TSharedPtr<FJsonObject> SetResult;
	if (!FVFXForgeMaterialRuntimeOperations::SetLiveMaterialParameters(SessionStore, SetInput, SetResult) || !SetResult->GetBoolField(TEXT("success")))
	{
		OutResult = SetResult;
		return false; // SetLiveMaterialParameters gracefully leaves MID unmodified if validation fails
	}

	TSharedRef<FJsonObject> CaptureInput = MakeShared<FJsonObject>();
	CaptureInput->SetStringField(TEXT("live_session_id"), SessionId);
	CaptureInput->SetNumberField(TEXT("image_size"), ImageSize);
	if (!FilenameStem.IsEmpty()) CaptureInput->SetStringField(TEXT("filename_stem"), FilenameStem);

	TSharedPtr<FJsonObject> CaptureResult;
	if (!FVFXForgeVisualProbeOperations::ProbeLiveMaterialSession(SessionStore, CaptureInput, CaptureResult) || !CaptureResult->GetBoolField(TEXT("success")))
	{
		TArray<FString> FailedRollbacks;
		if (!RollbackParameters(MID, Snapshot, SetResult, FailedRollbacks))
		{
			OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_ROLLBACK_FAILED"), TEXT("Failed to rollback parameters after capture failed."));
			FString OrigCode = CaptureResult->GetStringField(TEXT("error_code"));
			OutResult->SetStringField(TEXT("original_error_code"), OrigCode);
			TArray<TSharedPtr<FJsonValue>> FailedArr; for (const FString& S : FailedRollbacks) FailedArr.Add(MakeShared<FJsonValueString>(S));
			OutResult->SetArrayField(TEXT("failed_rollbacks"), FailedArr);
		}
		else
		{
			OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_CAPTURE_FAILED"), TEXT("Capture failed, parameters rolled back successfully."));
			OutResult->SetObjectField(TEXT("original_error"), CaptureResult);
		}
		return false;
	}

	FString NewHash = CaptureResult->GetStringField(TEXT("image_hash"));
	double NewLuminance = CaptureResult->GetNumberField(TEXT("mean_luminance"));
	bool bHashChanged = Session->IterationIndex == 0 || Session->LastHash != NewHash;
	double LuminanceDelta = Session->IterationIndex == 0 ? 0.0 : (NewLuminance - Session->LastLuminance);

	if (bRequireVisualChange && !bHashChanged)
	{
		TArray<FString> FailedRollbacks;
		if (!RollbackParameters(MID, Snapshot, SetResult, FailedRollbacks))
		{
			OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_ROLLBACK_FAILED"), TEXT("Failed to rollback parameters after no visual change detected."));
			OutResult->SetStringField(TEXT("original_error_code"), TEXT("VISUAL_ITERATION_NO_VISUAL_CHANGE"));
			TArray<TSharedPtr<FJsonValue>> FailedArr; for (const FString& S : FailedRollbacks) FailedArr.Add(MakeShared<FJsonValueString>(S));
			OutResult->SetArrayField(TEXT("failed_rollbacks"), FailedArr);
		}
		else
		{
			OutResult = MakeIterationError(TEXT("VISUAL_ITERATION_NO_VISUAL_CHANGE"), TEXT("No visual change detected, parameters rolled back successfully."));
			OutResult->SetObjectField(TEXT("capture_diagnostics"), CaptureResult);
		}
		return false;
	}

	FString OldHash = Session->LastHash;
	double OldLuminance = Session->LastLuminance;

	Session->IterationIndex++;
	Session->LastHash = NewHash;
	Session->LastLuminance = NewLuminance;
	Session->LastArtifactPath = CaptureResult->GetStringField(TEXT("artifact_path"));
	Session->LastTimestamp = FDateTime::UtcNow().ToIso8601();

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("live_session_id"), SessionId);
	OutResult->SetNumberField(TEXT("iteration_index"), Session->IterationIndex);
	OutResult->SetBoolField(TEXT("iteration_committed"), true);
	
	TSharedRef<FJsonObject> ParameterChanges = MakeShared<FJsonObject>();
	ParameterChanges->SetNumberField(TEXT("scalar_changed_count"), SetResult->GetNumberField(TEXT("scalar_changed_count")));
	ParameterChanges->SetNumberField(TEXT("vector_changed_count"), SetResult->GetNumberField(TEXT("vector_changed_count")));
	ParameterChanges->SetNumberField(TEXT("texture_changed_count"), SetResult->GetNumberField(TEXT("texture_changed_count")));
	TArray<TSharedPtr<FJsonValue>> AllChanged;
	const TArray<TSharedPtr<FJsonValue>>* Arr;
	if (SetResult->TryGetArrayField(TEXT("scalar_changed_names"), Arr)) for (const auto& V : *Arr) AllChanged.Add(V);
	if (SetResult->TryGetArrayField(TEXT("vector_changed_names"), Arr)) for (const auto& V : *Arr) AllChanged.Add(V);
	if (SetResult->TryGetArrayField(TEXT("texture_changed_names"), Arr)) for (const auto& V : *Arr) AllChanged.Add(V);
	ParameterChanges->SetArrayField(TEXT("changed_parameters"), AllChanged);
	OutResult->SetObjectField(TEXT("parameter_changes"), ParameterChanges);

	OutResult->SetObjectField(TEXT("capture"), CaptureResult);

	TSharedRef<FJsonObject> PrevCapture = MakeShared<FJsonObject>();
	if (Session->IterationIndex == 1)
	{
		PrevCapture->SetBoolField(TEXT("available"), false);
	}
	else
	{
		PrevCapture->SetBoolField(TEXT("available"), true);
		PrevCapture->SetStringField(TEXT("image_hash"), OldHash);
		PrevCapture->SetNumberField(TEXT("mean_luminance"), OldLuminance);
	}
	OutResult->SetObjectField(TEXT("previous_capture"), PrevCapture);

    OutResult->SetBoolField(TEXT("visual_hash_changed"), bHashChanged);
	OutResult->SetNumberField(TEXT("luminance_delta"), LuminanceDelta);
	OutResult->SetBoolField(TEXT("package_dirty_before"), SetResult->GetBoolField(TEXT("package_dirty_before")));
	OutResult->SetBoolField(TEXT("package_dirty_after"), SetResult->GetBoolField(TEXT("package_dirty_after")));

	return true;
}
