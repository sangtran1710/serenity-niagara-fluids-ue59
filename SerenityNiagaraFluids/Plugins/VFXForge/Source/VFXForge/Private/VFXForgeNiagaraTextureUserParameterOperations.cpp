#include "VFXForgeNiagaraTextureUserParameterOperations.h"

#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "Engine/Texture.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraTextureUserParameter"

namespace
{
TSharedRef<FJsonObject> TextureParameterError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetBoolField(TEXT("success"), false);
	Error->SetStringField(TEXT("error_code"), Code);
	Error->SetStringField(TEXT("error_message"), Message);
	return Error;
}

bool ResolveTextureParameter(
	UNiagaraSystem& System,
	const FString& ParamName,
	FNiagaraVariable& OutVariable,
	UNiagaraDataInterfaceTexture*& OutDataInterface,
	TSharedPtr<FJsonObject>& OutResult)
{
	FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);

	TArray<FNiagaraVariable> Matches;
	FNiagaraUserRedirectionParameterStore& Store = System.GetExposedParameters();
	TArray<FNiagaraVariable> Existing;
	Store.GetUserParameters(Existing);
	for (FNiagaraVariable Candidate : Existing)
	{
		FNiagaraVariableBase Qualified = Candidate;
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qualified);
		if (Qualified.GetName() == Wanted.GetName())
		{
			Matches.Add(Candidate);
		}
	}

	if (Matches.IsEmpty())
	{
		OutResult = TextureParameterError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(TEXT("No user parameter named '%s' exists on %s."), *ParamName, *System.GetPathName()));
		return false;
	}
	if (Matches.Num() != 1)
	{
		OutResult = TextureParameterError(
			TEXT("PARAMETER_AMBIGUOUS"),
			FString::Printf(TEXT("More than one user parameter resolves to '%s'."), *ParamName));
		return false;
	}

	OutVariable = Matches[0];
	UClass* ParameterClass = OutVariable.GetType().GetClass();
	if (!ParameterClass || !ParameterClass->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()))
	{
		OutResult = TextureParameterError(
			TEXT("PARAMETER_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("User parameter '%s' is type '%s', not NiagaraDataInterfaceTexture."),
				*ParamName,
				*OutVariable.GetType().GetName()));
		return false;
	}

	OutDataInterface = Cast<UNiagaraDataInterfaceTexture>(Store.GetDataInterface(OutVariable));
	if (!OutDataInterface)
	{
		OutResult = TextureParameterError(
			TEXT("DATA_INTERFACE_NOT_FOUND"),
			FString::Printf(TEXT("User parameter '%s' has no stored NiagaraDataInterfaceTexture default."), *ParamName));
		return false;
	}
	return true;
}

bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail)
{
	if (!Script || Script->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error)
	{
		return false;
	}
	OutDetail = Script->GetPathName();
	return true;
}

bool SystemCompileFailed(UNiagaraSystem& System, FString& OutDetail)
{
	if (ScriptCompileFailed(System.GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(System.GetSystemUpdateScript(), OutDetail))
	{
		return true;
	}
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data)
		{
			continue;
		}
		TArray<UNiagaraScript*> Scripts;
		Data->GetScripts(Scripts, true, false);
		for (const UNiagaraScript* Script : Scripts)
		{
			if (ScriptCompileFailed(Script, OutDetail))
			{
				return true;
			}
		}
	}
	return false;
}

FString TexturePath(const UTexture* Texture)
{
	return Texture ? Texture->GetPathName() : FString();
}

bool NormalizeTextureUserParameterName(
	const FString& RequestedName,
	FString& OutQualifiedName,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString FriendlyName = RequestedName;
	FriendlyName.TrimStartAndEndInline();
	if (FriendlyName.StartsWith(TEXT("User."), ESearchCase::CaseSensitive))
	{
		FriendlyName.RightChopInline(5);
	}
	if (FriendlyName.IsEmpty())
	{
		OutResult = TextureParameterError(TEXT("INVALID_ARGUMENT"), TEXT("parameter_name must identify a name after the User. namespace."));
		return false;
	}
	for (const TCHAR Character : FriendlyName)
	{
		if (!FChar::IsAlnum(Character) && Character != TEXT('_'))
		{
			OutResult = TextureParameterError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("parameter_name may contain only letters, digits and underscores after the optional User. namespace."));
			return false;
		}
	}
	OutQualifiedName = FString::Printf(TEXT("User.%s"), *FriendlyName);
	return true;
}

void SetTexturePathOrNull(TSharedPtr<FJsonObject>& Result, const TCHAR* FieldName, const UTexture* Texture)
{
	if (Texture)
	{
		Result->SetStringField(FieldName, TexturePath(Texture));
	}
	else
	{
		Result->SetField(FieldName, MakeShared<FJsonValueNull>());
	}
}
} // namespace

bool FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = TextureParameterError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara user parameter edits must execute on the game thread."));
		return false;
	}

	FString RequestedName;
	FString DefaultTexturePath;
	bool bSaveAsset = false;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("parameter_name"), RequestedName) || RequestedName.IsEmpty())
	{
		OutResult = TextureParameterError(TEXT("INVALID_ARGUMENT"), TEXT("parameter_name is required as a non-empty string."));
		return false;
	}

	// Canonical asset_path is what Niagara ExecuteTool leaves after it rewrites a lone legacy
	// system_path. Direct callers may still send system_path. A present path field must be a
	// nonempty string, and both fields must match before the System is loaded or edited.
	auto ReadPresentPath = [&](const TCHAR* FieldName, bool& bPresent, FString& OutPath) -> bool
	{
		const TSharedPtr<FJsonValue> Value = Input->TryGetField(FieldName);
		bPresent = Value.IsValid();
		if (!bPresent)
		{
			return true;
		}
		// TryGetStringField coerces numbers to strings. Require the JSON type, matching RequireString.
		FString Parsed;
		if (Value->Type != EJson::String || !Value->TryGetString(Parsed) || Parsed.IsEmpty())
		{
			OutResult = TextureParameterError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("%s must be a nonempty JSON string when present. Send canonical asset_path, legacy system_path, or both with the same path."), FieldName));
			return false;
		}
		OutPath = MoveTemp(Parsed);
		return true;
	};
	bool bHasAssetPath = false;
	bool bHasSystemPath = false;
	FString AssetPathField;
	FString SystemPathField;
	if (!ReadPresentPath(TEXT("asset_path"), bHasAssetPath, AssetPathField)
		|| !ReadPresentPath(TEXT("system_path"), bHasSystemPath, SystemPathField))
	{
		return false;
	}
	if (!bHasAssetPath && !bHasSystemPath)
	{
		OutResult = TextureParameterError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("A nonempty asset_path or legacy system_path is required. Public Niagara dispatch supplies asset_path."));
		return false;
	}
	if (bHasAssetPath && bHasSystemPath && AssetPathField != SystemPathField)
	{
		OutResult = TextureParameterError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path and system_path must be the same nonempty path when both are present."));
		return false;
	}
	const FString AssetPath = bHasAssetPath ? AssetPathField : SystemPathField;
	if (Input->HasField(TEXT("default_texture_path"))
		&& (!Input->TryGetStringField(TEXT("default_texture_path"), DefaultTexturePath) || DefaultTexturePath.IsEmpty()))
	{
		OutResult = TextureParameterError(TEXT("INVALID_ARGUMENT"), TEXT("default_texture_path must be an omitted field or a non-empty UTexture asset path."));
		return false;
	}
	if (Input->HasField(TEXT("save_asset")) && !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = TextureParameterError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset must be a boolean when supplied."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = TextureParameterError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ Niagara System assets may be edited."));
		return false;
	}

	FString QualifiedName;
	if (!NormalizeTextureUserParameterName(RequestedName, QualifiedName, OutResult))
	{
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = TextureParameterError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		OutResult = TextureParameterError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}
	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = TextureParameterError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only."));
		return false;
	}

	UTexture* DefaultTexture = nullptr;
	const bool bHasDefaultTexture = Input->HasField(TEXT("default_texture_path"));
	if (bHasDefaultTexture)
	{
		DefaultTexture = LoadObject<UTexture>(nullptr, *DefaultTexturePath);
		if (!DefaultTexture)
		{
			OutResult = TextureParameterError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("Could not load UTexture at: %s"), *DefaultTexturePath));
			return false;
		}
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariable TextureVariable{
		FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()),
		FName(*QualifiedName)};
	TArray<FNiagaraVariable> Existing;
	Store.GetUserParameters(Existing);
	TArray<FNiagaraVariable> Matches;
	for (FNiagaraVariable Candidate : Existing)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == TextureVariable.GetName())
		{
			Matches.Add(Candidate);
		}
	}
	if (Matches.Num() > 1)
	{
		OutResult = TextureParameterError(TEXT("PARAMETER_AMBIGUOUS"), FString::Printf(TEXT("More than one user parameter resolves to '%s'."), *RequestedName));
		return false;
	}

	bool bCreated = Matches.IsEmpty();
	UNiagaraDataInterfaceTexture* DataInterface = nullptr;
	if (!bCreated)
	{
		TextureVariable = Matches[0];
		UClass* ParameterClass = TextureVariable.GetType().GetClass();
		if (!ParameterClass || !ParameterClass->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()))
		{
			OutResult = TextureParameterError(TEXT("PARAMETER_TYPE_MISMATCH"), FString::Printf(TEXT("User parameter '%s' is not NiagaraDataInterfaceTexture."), *RequestedName));
			return false;
		}
		DataInterface = Cast<UNiagaraDataInterfaceTexture>(Store.GetDataInterface(TextureVariable));
		if (!DataInterface)
		{
			OutResult = TextureParameterError(TEXT("DATA_INTERFACE_NOT_FOUND"), FString::Printf(TEXT("User parameter '%s' has no stored NiagaraDataInterfaceTexture default."), *RequestedName));
			return false;
		}
	}

	const bool bPackageWasDirty = Package->IsDirty();
	UTexture* PreviousTexture = DataInterface ? DataInterface->Texture : nullptr;
	const bool bValueWillChange = bCreated || (bHasDefaultTexture && PreviousTexture != DefaultTexture);
	TOptional<FScopedTransaction> Transaction;
	if (bValueWillChange)
	{
		Transaction.Emplace(LOCTEXT("AddNiagaraTextureUserParameter", "Add Niagara Texture User Parameter"));
		System->Modify();
		if (DataInterface)
		{
			DataInterface->Modify();
		}
	}

	if (bCreated)
	{
		if (!Store.FNiagaraParameterStore::AddParameter(TextureVariable))
		{
			Transaction->Cancel();
			Package->SetDirtyFlag(bPackageWasDirty);
			OutResult = TextureParameterError(TEXT("APPLY_FAILED"), FString::Printf(TEXT("Adding user parameter '%s' failed."), *RequestedName));
			return false;
		}
		DataInterface = Cast<UNiagaraDataInterfaceTexture>(Store.GetDataInterface(TextureVariable));
		if (!DataInterface)
		{
			DataInterface = NewObject<UNiagaraDataInterfaceTexture>(System, NAME_None, RF_Transactional);
			if (!DataInterface)
			{
				Store.FNiagaraParameterStore::RemoveParameter(TextureVariable);
				Store.RecreateRedirections();
				Transaction->Cancel();
				Package->SetDirtyFlag(bPackageWasDirty);
				OutResult = TextureParameterError(TEXT("APPLY_FAILED"), TEXT("Could not create NiagaraDataInterfaceTexture for the new parameter."));
				return false;
			}
			Store.SetDataInterface(DataInterface, TextureVariable);
		}
		DataInterface->Modify();
	}

	if (bHasDefaultTexture && DataInterface->Texture != DefaultTexture)
	{
		DataInterface->SetTexture(DefaultTexture);
	}
	Store.RecreateRedirections();
	Store.PostGenericEditChange();

	auto RollBack = [&Store, &TextureVariable, &Transaction, System, Package, bCreated, DataInterface, PreviousTexture, bPackageWasDirty]()
	{
		if (bCreated)
		{
			Store.FNiagaraParameterStore::RemoveParameter(TextureVariable);
		}
		else if (DataInterface)
		{
			DataInterface->SetTexture(PreviousTexture);
		}
		Store.RecreateRedirections();
		Store.PostGenericEditChange();
		if (Transaction.IsSet())
		{
			Transaction->Cancel();
		}
		Package->SetDirtyFlag(bPackageWasDirty);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	FString CompileErrorDetail;
	if (System->HasOutstandingCompilationRequests() || SystemCompileFailed(*System, CompileErrorDetail))
	{
		RollBack();
		OutResult = TextureParameterError(TEXT("COMPILE_ERRORS"), CompileErrorDetail.IsEmpty()
			? TEXT("Niagara compilation did not complete; the exposed parameter was restored.")
			: FString::Printf(TEXT("Niagara compilation failed at %s; the exposed parameter was restored."), *CompileErrorDetail));
		return false;
	}

	UNiagaraDataInterfaceTexture* AppliedDataInterface = Cast<UNiagaraDataInterfaceTexture>(Store.GetDataInterface(TextureVariable));
	const UTexture* ExpectedTexture = bHasDefaultTexture ? DefaultTexture : PreviousTexture;
	if (!AppliedDataInterface || AppliedDataInterface->Texture != ExpectedTexture)
	{
		RollBack();
		OutResult = TextureParameterError(TEXT("READBACK_MISMATCH"), TEXT("The Texture-DI default did not survive Niagara compilation; the exposed parameter was restored."));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			RollBack();
			OutResult = TextureParameterError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the exposed parameter was restored."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("system_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("parameter_name"), RequestedName);
	OutResult->SetStringField(TEXT("resolved_parameter_name"), TextureVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("parameter_type"), TextureVariable.GetType().GetName());
	OutResult->SetStringField(TEXT("data_interface_class"), AppliedDataInterface->GetClass()->GetPathName());
	SetTexturePathOrNull(OutResult, TEXT("default_texture_path"), AppliedDataInterface->Texture);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("created"), bCreated);
	OutResult->SetBoolField(TEXT("idempotent"), !bCreated);
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraTextureUserParameterOperations::GetTextureUserParameter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = TextureParameterError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara user parameter reads must execute on the game thread."));
		return false;
	}

	FString AssetPath;
	FString ParamName;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty())
	{
		OutResult = TextureParameterError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and param_name are required non-empty strings."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = TextureParameterError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	FNiagaraVariable Variable;
	UNiagaraDataInterfaceTexture* DataInterface = nullptr;
	if (!ResolveTextureParameter(*System, ParamName, Variable, DataInterface, OutResult))
	{
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("resolved_param_name"), Variable.GetName().ToString());
	OutResult->SetStringField(TEXT("parameter_type"), Variable.GetType().GetName());
	if (DataInterface->Texture)
	{
		OutResult->SetStringField(TEXT("texture_path"), TexturePath(DataInterface->Texture));
	}
	else
	{
		OutResult->SetField(TEXT("texture_path"), MakeShared<FJsonValueNull>());
	}
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost() && System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraTextureUserParameterOperations::SetTextureUserParameter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = TextureParameterError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara user parameter edits must execute on the game thread."));
		return false;
	}

	FString AssetPath;
	FString ParamName;
	FString NewTexturePath;
	bool bSaveAsset = false;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("texture_path"), NewTexturePath) || NewTexturePath.IsEmpty()
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = TextureParameterError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, param_name, texture_path and boolean save_asset are required."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = TextureParameterError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ Niagara System assets may be edited."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	UTexture* NewTexture = LoadObject<UTexture>(nullptr, *NewTexturePath);
	if (!System)
	{
		OutResult = TextureParameterError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	if (!NewTexture)
	{
		OutResult = TextureParameterError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("Could not load UTexture at: %s"), *NewTexturePath));
		return false;
	}

	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (!Package)
	{
		OutResult = TextureParameterError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = TextureParameterError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only."));
		return false;
	}

	FNiagaraVariable Variable;
	UNiagaraDataInterfaceTexture* DataInterface = nullptr;
	if (!ResolveTextureParameter(*System, ParamName, Variable, DataInterface, OutResult))
	{
		return false;
	}

	UTexture* PreviousTexture = DataInterface->Texture;
	const bool bPackageWasDirty = Package->IsDirty();
	FScopedTransaction Transaction(LOCTEXT("SetNiagaraTextureUserParameter", "Set Niagara Texture User Parameter"));
	System->Modify();
	DataInterface->Modify();

	auto RollBack = [&]()
	{
		DataInterface->SetTexture(PreviousTexture);
		System->GetExposedParameters().PostGenericEditChange();
		Transaction.Cancel();
		Package->SetDirtyFlag(bPackageWasDirty);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	DataInterface->SetTexture(NewTexture);
	System->GetExposedParameters().PostGenericEditChange();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	FString CompileErrorDetail;
	if (System->HasOutstandingCompilationRequests() || SystemCompileFailed(*System, CompileErrorDetail))
	{
		RollBack();
		OutResult = TextureParameterError(
			TEXT("COMPILE_ERRORS"),
			CompileErrorDetail.IsEmpty()
				? TEXT("Niagara compilation did not complete; the previous texture was restored.")
				: FString::Printf(TEXT("Niagara compilation failed at %s; the previous texture was restored."), *CompileErrorDetail));
		return false;
	}

	UNiagaraDataInterfaceTexture* AppliedDataInterface = Cast<UNiagaraDataInterfaceTexture>(
		System->GetExposedParameters().GetDataInterface(Variable));
	if (!AppliedDataInterface || AppliedDataInterface->Texture != NewTexture)
	{
		RollBack();
		OutResult = TextureParameterError(TEXT("READBACK_MISMATCH"), TEXT("The texture binding did not survive Niagara compilation; the previous texture was restored."));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			RollBack();
			OutResult = TextureParameterError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the previous texture was restored."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("resolved_param_name"), Variable.GetName().ToString());
	OutResult->SetStringField(TEXT("parameter_type"), Variable.GetType().GetName());
	if (PreviousTexture)
	{
		OutResult->SetStringField(TEXT("previous_texture_path"), TexturePath(PreviousTexture));
	}
	else
	{
		OutResult->SetField(TEXT("previous_texture_path"), MakeShared<FJsonValueNull>());
	}
	OutResult->SetStringField(TEXT("applied_texture_path"), TexturePath(AppliedDataInterface->Texture));
	OutResult->SetBoolField(TEXT("value_changed"), PreviousTexture != NewTexture);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

#undef LOCTEXT_NAMESPACE
