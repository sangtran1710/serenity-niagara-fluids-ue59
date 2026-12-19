#include "VFXForgeNiagaraSystemAssembler.h"

#include "VFXForgeNiagara59Features.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraCompileMessages.h"
#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStackIssues.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NiagaraCommon.h"
#include "NiagaraDataInterfaceSpline.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraDataInterfaceVectorField.h"
#include "NiagaraEditorSettings.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "VectorField/VectorFieldStatic.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraSystemAssembler"

namespace
{
TSharedRef<FJsonObject> MakeAsmError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Err = MakeShared<FJsonObject>();
	Err->SetBoolField(TEXT("success"), false);
	Err->SetStringField(TEXT("error_code"), Code);
	Err->SetStringField(TEXT("error_message"), Message);
	return Err;
}

bool ParseVec3Json(const TSharedPtr<FJsonValue>& Val, FVector& OutVec)
{
	if (!Val.IsValid())
	{
		return false;
	}
	if (Val->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& Arr = Val->AsArray();
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (Arr.Num() == 3
			&& Arr[0].IsValid() && Arr[0]->TryGetNumber(X)
			&& Arr[1].IsValid() && Arr[1]->TryGetNumber(Y)
			&& Arr[2].IsValid() && Arr[2]->TryGetNumber(Z)
			&& FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(Z))
		{
			OutVec = FVector(X, Y, Z);
			return true;
		}
		return false;
	}
	if (Val->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject> Obj = Val->AsObject();
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (Obj.IsValid()
			&& Obj->TryGetNumberField(TEXT("x"), X)
			&& Obj->TryGetNumberField(TEXT("y"), Y)
			&& Obj->TryGetNumberField(TEXT("z"), Z)
			&& FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(Z))
		{
			OutVec = FVector(X, Y, Z);
			return true;
		}
	}
	return false;
}

bool ParseBoundsObject(const TSharedPtr<FJsonObject>& BoundsObj, FVector& OutMin, FVector& OutMax)
{
	if (!BoundsObj.IsValid())
	{
		return false;
	}
	if (!ParseVec3Json(BoundsObj->TryGetField(TEXT("min")), OutMin)
		|| !ParseVec3Json(BoundsObj->TryGetField(TEXT("max")), OutMax))
	{
		return false;
	}
	return OutMin.X < OutMax.X && OutMin.Y < OutMax.Y && OutMin.Z < OutMax.Z;
}

TSharedRef<FJsonObject> MakeVec3JsonObj(const FVector& V)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetNumberField(TEXT("x"), V.X);
	Obj->SetNumberField(TEXT("y"), V.Y);
	Obj->SetNumberField(TEXT("z"), V.Z);
	return Obj;
}

bool ResolveSystemDestination(
	const FString& RequestedPath,
	FString& OutPackageName,
	FString& OutAssetName,
	FString& OutObjectPath,
	TSharedPtr<FJsonObject>& OutError)
{
	int32 DotIdx = INDEX_NONE;
	if (RequestedPath.FindLastChar(TCHAR('.'), DotIdx))
	{
		OutPackageName = RequestedPath.Left(DotIdx);
		OutAssetName = RequestedPath.Mid(DotIdx + 1);
		if (OutAssetName != FPackageName::GetLongPackageAssetName(OutPackageName))
		{
			OutError = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path object name must match its long package asset name."));
			return false;
		}
	}
	else
	{
		OutPackageName = RequestedPath;
		OutAssetName = FPackageName::GetLongPackageAssetName(OutPackageName);
	}

	if (!OutPackageName.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
		|| !FPackageName::IsValidLongPackageName(OutPackageName)
		|| OutAssetName.IsEmpty()
		|| !FName::IsValidXName(OutAssetName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutError = MakeAsmError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("asset_path must be a valid /Game/... long package path."));
		return false;
	}

	OutObjectPath = FString::Printf(TEXT("%s.%s"), *OutPackageName, *OutAssetName);
	return true;
}

void DiscardNewlyCreatedSystem(UNiagaraSystem& System, UPackage& Package, const bool bWasDirty)
{
	FAssetRegistryModule::AssetDeleted(&System);
	System.ClearFlags(RF_Public | RF_Standalone);
	System.Rename(
		nullptr,
		GetTransientPackage(),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	System.MarkAsGarbage();
	Package.SetDirtyFlag(bWasDirty);
}

bool NormalizeUserParamName(const FString& RawName, FString& OutQualified, TSharedPtr<FJsonObject>& OutError)
{
	FString Friendly = RawName.TrimStartAndEnd();
	if (Friendly.StartsWith(TEXT("User."), ESearchCase::IgnoreCase))
	{
		Friendly.RightChopInline(5);
	}
	if (Friendly.IsEmpty())
	{
		OutError = MakeAsmError(TEXT("INVALID_ARGUMENT"), TEXT("User parameter name cannot be empty."));
		return false;
	}
	for (const TCHAR Ch : Friendly)
	{
		if (!FChar::IsAlnum(Ch) && Ch != TCHAR('_'))
		{
			OutError = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("User parameter '%s' may contain only letters, digits, and underscores."), *RawName));
			return false;
		}
	}
	OutQualified = FString::Printf(TEXT("User.%s"), *Friendly);
	return true;
}

bool ApplyDataInterfaceUserParameter(
	UNiagaraSystem& System,
	const FString& QualifiedName,
	const FString& LowerType,
	const FString& DefaultAssetPath,
	TSharedPtr<FJsonObject>& OutError)
{
	FNiagaraUserRedirectionParameterStore& Store = System.GetExposedParameters();

	UClass* DIClass = nullptr;
	if (LowerType == TEXT("texture") || LowerType == TEXT("texture2d"))
	{
		DIClass = UNiagaraDataInterfaceTexture::StaticClass();
	}
	else if (LowerType == TEXT("vectorfield") || LowerType == TEXT("vector_field"))
	{
		DIClass = UNiagaraDataInterfaceVectorField::StaticClass();
	}
	else if (LowerType == TEXT("spline"))
	{
		DIClass = UNiagaraDataInterfaceSpline::StaticClass();
	}
	else
	{
		return false;
	}

	UTexture* LoadedTex = nullptr;
	UVectorFieldStatic* LoadedVF = nullptr;
	if (!DefaultAssetPath.IsEmpty())
	{
		if (DIClass == UNiagaraDataInterfaceTexture::StaticClass())
		{
			LoadedTex = LoadObject<UTexture>(nullptr, *DefaultAssetPath);
			if (!LoadedTex)
			{
				OutError = MakeAsmError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("Could not load UTexture at '%s'."), *DefaultAssetPath));
				return false;
			}
		}
		else if (DIClass == UNiagaraDataInterfaceVectorField::StaticClass())
		{
			LoadedVF = LoadObject<UVectorFieldStatic>(nullptr, *DefaultAssetPath);
			if (!LoadedVF)
			{
				OutError = MakeAsmError(TEXT("VECTOR_FIELD_NOT_FOUND"), FString::Printf(TEXT("Could not load UVectorFieldStatic at '%s'."), *DefaultAssetPath));
				return false;
			}
		}
	}

	FNiagaraVariable Var{ FNiagaraTypeDefinition(DIClass), FName(*QualifiedName) };
	TArray<FNiagaraVariable> Existing;
	Store.GetUserParameters(Existing);
	bool bExists = false;
	for (FNiagaraVariable Cand : Existing)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Cand);
		if (Cand.GetName() == Var.GetName())
		{
			if (Cand.GetType().GetClass() != DIClass)
			{
				Store.FNiagaraParameterStore::RemoveParameter(Cand);
			}
			else
			{
				Var = Cand;
				bExists = true;
			}
			break;
		}
	}

	if (!bExists && !Store.FNiagaraParameterStore::AddParameter(Var))
	{
		OutError = MakeAsmError(TEXT("USER_PARAM_ADD_FAILED"), FString::Printf(TEXT("Failed to add DataInterface parameter '%s'."), *QualifiedName));
		return false;
	}

	UNiagaraDataInterface* DI = Store.GetDataInterface(Var);
	if (!DI)
	{
		DI = NewObject<UNiagaraDataInterface>(&System, DIClass, NAME_None, RF_Transactional);
		if (!DI)
		{
			OutError = MakeAsmError(TEXT("DATA_INTERFACE_CREATE_FAILED"), FString::Printf(TEXT("Failed to allocate DataInterface for '%s'."), *QualifiedName));
			return false;
		}
		Store.SetDataInterface(DI, Var);
	}
	DI->Modify();
	if (LoadedTex)
	{
		if (UNiagaraDataInterfaceTexture* TexDI = Cast<UNiagaraDataInterfaceTexture>(DI))
		{
			TexDI->SetTexture(LoadedTex);
		}
	}
	if (LoadedVF)
	{
		if (UNiagaraDataInterfaceVectorField* VfDI = Cast<UNiagaraDataInterfaceVectorField>(DI))
		{
			VfDI->Field = LoadedVF;
		}
	}

	Store.RecreateRedirections();
	Store.PostGenericEditChange();
	return true;
}

void CopyFieldsExcept(
	const TSharedPtr<FJsonObject>& Src,
	const TSharedRef<FJsonObject>& Dst,
	std::initializer_list<const TCHAR*> ExcludedKeys)
{
	if (!Src.IsValid())
	{
		return;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Src->Values)
	{
		bool bSkip = false;
		for (const TCHAR* Ex : ExcludedKeys)
		{
			if (Pair.Key.Equals(Ex, ESearchCase::IgnoreCase))
			{
				bSkip = true;
				break;
			}
		}
		if (!bSkip)
		{
			Dst->SetField(Pair.Key, Pair.Value);
		}
	}
}
} // namespace

bool FVFXForgeNiagaraSystemAssembler::AssembleSystemFromSpec(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	const double StartSeconds = FPlatformTime::Seconds();

	if (!IsInGameThread())
	{
		OutResult = MakeAsmError(TEXT("GAME_THREAD_REQUIRED"), TEXT("assemble_system_from_spec must execute on the Unreal game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), TEXT("JSON input object is required."));
		return false;
	}

	FString RequestedPath;
	if (!Input->TryGetStringField(TEXT("asset_path"), RequestedPath) || RequestedPath.IsEmpty())
	{
		OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is a required non-empty /Game/... string."));
		return false;
	}

	bool bOverwriteExisting = false;
	if (Input->HasField(TEXT("overwrite_existing")) && !Input->TryGetBoolField(TEXT("overwrite_existing"), bOverwriteExisting))
	{
		OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), TEXT("overwrite_existing must be a boolean when supplied."));
		return false;
	}

	bool bSaveAsset = false;
	if (Input->HasField(TEXT("save_asset")) && !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset must be a boolean when supplied."));
		return false;
	}

	bool bAllowHiddenInputs = false;
	Input->TryGetBoolField(TEXT("allow_hidden_inputs"), bAllowHiddenInputs);

	const TArray<TSharedPtr<FJsonValue>>* EmittersJson = nullptr;
	if (!Input->TryGetArrayField(TEXT("emitters"), EmittersJson) || !EmittersJson || EmittersJson->Num() < 1 || EmittersJson->Num() > 16)
	{
		OutResult = MakeAsmError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("emitters is required and must contain between 1 and 16 emitter specification objects."));
		return false;
	}

	bool bHasSystemBounds = false;
	FVector SysMinBound = FVector::ZeroVector;
	FVector SysMaxBound = FVector::ZeroVector;
	if (Input->HasField(TEXT("fixed_bounds")) && !Input->HasTypedField<EJson::Null>(TEXT("fixed_bounds")))
	{
		const TSharedPtr<FJsonObject>* BoundsObj = nullptr;
		if (!Input->TryGetObjectField(TEXT("fixed_bounds"), BoundsObj) || !BoundsObj
			|| !ParseBoundsObject(*BoundsObj, SysMinBound, SysMaxBound))
		{
			OutResult = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("fixed_bounds must be an object with finite min and max [x,y,z] or {x,y,z} where min < max on all axes."));
			return false;
		}
		bHasSystemBounds = true;
	}

	// Pre-validate emitter names and uniqueness before creating or modifying any package.
	TSet<FString> SeenEmitterNamesLower;
	for (int32 EmIdx = 0; EmIdx < EmittersJson->Num(); ++EmIdx)
	{
		const TSharedPtr<FJsonObject>* EmObj = nullptr;
		FString EmName;
		if (!(*EmittersJson)[EmIdx].IsValid()
			|| !(*EmittersJson)[EmIdx]->TryGetObject(EmObj) || !EmObj || !EmObj->IsValid()
			|| !(*EmObj)->TryGetStringField(TEXT("emitter_name"), EmName) || EmName.TrimStartAndEnd().IsEmpty())
		{
			OutResult = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("emitters[%d] must be an object with a non-empty emitter_name."), EmIdx));
			return false;
		}
		EmName.TrimStartAndEndInline();
		if (EmName.Contains(TEXT("/")) || EmName.Contains(TEXT(".")) || EmName.Contains(TEXT(":")))
		{
			OutResult = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("emitters[%d].emitter_name '%s' must be a plain handle name without '/', '.', or ':'."), EmIdx, *EmName));
			return false;
		}
		const FString Lower = EmName.ToLower();
		if (SeenEmitterNamesLower.Contains(Lower))
		{
			OutResult = MakeAsmError(
				TEXT("DUPLICATE_EMITTER_NAME"),
				FString::Printf(TEXT("Duplicate emitter_name '%s' in emitters array."), *EmName));
			return false;
		}
		SeenEmitterNamesLower.Add(Lower);
	}

	FString PackageName, AssetName, ObjectPath;
	if (!ResolveSystemDestination(RequestedPath, PackageName, AssetName, ObjectPath, OutResult))
	{
		return false;
	}

	UPackage* ExistingPkg = FindPackage(nullptr, *PackageName);
	UNiagaraSystem* ExistingSystem = ExistingPkg ? FindObject<UNiagaraSystem>(ExistingPkg, *AssetName) : nullptr;
	const bool bExistsOnDisk = FPackageName::DoesPackageExist(PackageName);
	if (!ExistingSystem && bExistsOnDisk)
	{
		ExistingSystem = LoadObject<UNiagaraSystem>(nullptr, *ObjectPath);
	}

	if ((ExistingSystem != nullptr || bExistsOnDisk) && !bOverwriteExisting)
	{
		OutResult = MakeAsmError(
			TEXT("ASSET_ALREADY_EXISTS"),
			FString::Printf(TEXT("Niagara System '%s' already exists. Pass overwrite_existing=true to replace it."), *PackageName));
		return false;
	}

	if (bExistsOnDisk)
	{
		FString DiskFilename;
		if (FPackageName::DoesPackageExist(PackageName, &DiskFilename)
			&& !DiskFilename.IsEmpty()
			&& IFileManager::Get().IsReadOnly(*DiskFilename))
		{
			OutResult = MakeAsmError(TEXT("TARGET_READ_ONLY"), TEXT("Target Niagara System package file is read-only."));
			return false;
		}
	}

	if (ExistingSystem && !VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*ExistingSystem, OutResult))
	{
		return false;
	}

	UPackage* Package = ExistingSystem ? ExistingSystem->GetOutermost() : CreatePackage(*PackageName);
	if (!Package)
	{
		OutResult = MakeAsmError(TEXT("CREATE_FAILED"), FString::Printf(TEXT("Could not create package '%s'."), *PackageName));
		return false;
	}
	Package->MarkAsFullyLoaded();
	const bool bPackageWasDirty = Package->IsDirty();
	const bool bCreatedNewSystem = (ExistingSystem == nullptr);

	UNiagaraSystem* System = ExistingSystem;
	if (bCreatedNewSystem)
	{
		System = NewObject<UNiagaraSystem>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			Package->SetDirtyFlag(bPackageWasDirty);
			OutResult = MakeAsmError(TEXT("CREATE_FAILED"), TEXT("Could not allocate UNiagaraSystem."));
			return false;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		FAssetRegistryModule::AssetCreated(System);
	}

	if (!System->GetCompileForEdit())
	{
		System->SetCompileForEdit(true);
	}

	int32 TotalCompileRequests = 0;
	int32 ObservedCompiles = 0;
	const FDelegateHandle CompileHandle = System->OnSystemCompiled().AddLambda(
		[&ObservedCompiles](UNiagaraSystem*) { ++ObservedCompiles; });
	ON_SCOPE_EXIT { System->OnSystemCompiled().Remove(CompileHandle); };

	auto CleanupOnFailure = [&]()
	{
		if (bCreatedNewSystem && System)
		{
			DiscardNewlyCreatedSystem(*System, *Package, bPackageWasDirty);
		}
	};

	// When overwriting an existing system, clear existing emitter handles cleanly before rebuilding.
	if (!bCreatedNewSystem)
	{
		System->Modify();
		while (System->GetEmitterHandles().Num() > 0)
		{
			const FNiagaraEmitterHandle HandleCopy = System->GetEmitterHandles().Last();
			System->RemoveEmitterHandle(HandleCopy);
		}
	}

	if (bHasSystemBounds)
	{
		System->Modify();
		System->bFixedBounds = true;
		System->SetFixedBounds(FBox(SysMinBound, SysMaxBound));
	}

	// Load default sprite material once for standard emitters using default template.
	UMaterialInterface* DefaultSpriteMaterial = Cast<UMaterialInterface>(
		GetDefault<UNiagaraEditorSettings>()->DefaultSpriteRendererMaterial.TryLoad());
	if (!DefaultSpriteMaterial)
	{
		DefaultSpriteMaterial = LoadObject<UMaterialInterface>(
			nullptr,
			TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial"));
	}

	TArray<TSharedPtr<FJsonValue>> Phase1BatchOps;
	TArray<TSharedPtr<FJsonValue>> Phase2BatchOps;
	int32 UserParamCount = 0;

	// 1. User.* Parameters (DataInterface types wired directly; value types added via Phase1BatchOps)
	const TArray<TSharedPtr<FJsonValue>>* UserParamsJson = nullptr;
	if (Input->TryGetArrayField(TEXT("user_parameters"), UserParamsJson) && UserParamsJson)
	{
		for (int32 UpIdx = 0; UpIdx < UserParamsJson->Num(); ++UpIdx)
		{
			const TSharedPtr<FJsonObject>* UpObjPtr = nullptr;
			if (!(*UserParamsJson)[UpIdx].IsValid() || !(*UserParamsJson)[UpIdx]->TryGetObject(UpObjPtr) || !UpObjPtr || !UpObjPtr->IsValid())
			{
				CleanupOnFailure();
				OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("user_parameters[%d] must be an object."), UpIdx));
				return false;
			}
			const TSharedPtr<FJsonObject>& UpObj = *UpObjPtr;
			FString RawName, ParamType;
			if ((!UpObj->TryGetStringField(TEXT("param_name"), RawName) && !UpObj->TryGetStringField(TEXT("parameter_name"), RawName))
				|| RawName.IsEmpty()
				|| !UpObj->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty())
			{
				CleanupOnFailure();
				OutResult = MakeAsmError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("user_parameters[%d] requires param_name and param_type."), UpIdx));
				return false;
			}

			FString QualifiedName;
			if (!NormalizeUserParamName(RawName, QualifiedName, OutResult))
			{
				CleanupOnFailure();
				return false;
			}

			const FString LowerType = ParamType.TrimStartAndEnd().ToLower();
			if (LowerType == TEXT("texture") || LowerType == TEXT("texture2d")
				|| LowerType == TEXT("vectorfield") || LowerType == TEXT("vector_field")
				|| LowerType == TEXT("spline"))
			{
				FString DefaultAssetPath;
				if (!UpObj->TryGetStringField(TEXT("default_asset_path"), DefaultAssetPath))
				{
					UpObj->TryGetStringField(TEXT("default_texture_path"), DefaultAssetPath);
				}
				if (!ApplyDataInterfaceUserParameter(*System, QualifiedName, LowerType, DefaultAssetPath, OutResult))
				{
					CleanupOnFailure();
					return false;
				}
				++UserParamCount;
			}
			else
			{
				TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
				Op->SetStringField(TEXT("op"), TEXT("add_user_parameter"));
				Op->SetStringField(TEXT("param_name"), QualifiedName);
				Op->SetStringField(TEXT("param_type"), ParamType);
				if (UpObj->HasField(TEXT("default_value")))
				{
					Op->SetField(TEXT("value"), UpObj->TryGetField(TEXT("default_value")));
				}
				else if (UpObj->HasField(TEXT("value")))
				{
					Op->SetField(TEXT("value"), UpObj->TryGetField(TEXT("value")));
				}
				Phase1BatchOps.Add(MakeShared<FJsonValueObject>(Op));
				++UserParamCount;
			}
		}
	}

	struct FPendingSimStageEdit
	{
		FString EmitterName;
		TSharedPtr<FJsonObject> StageSpec;
	};
	TArray<FPendingSimStageEdit> PendingSimStageEdits;
	TMap<FString, FString> EmitterKindByName;

	// 2. Emitters (Standard CPU/GPU handles added without compile; Stateless & module/input/renderer specs translated to deferred ops)
	for (int32 EmIdx = 0; EmIdx < EmittersJson->Num(); ++EmIdx)
	{
		const TSharedPtr<FJsonObject> EmSpec = (*EmittersJson)[EmIdx]->AsObject();
		FString EmitterName = EmSpec->GetStringField(TEXT("emitter_name")).TrimStartAndEnd();
		FString Kind = TEXT("standard");
		EmSpec->TryGetStringField(TEXT("kind"), Kind);
		Kind = Kind.TrimStartAndEnd().ToLower();
		if (Kind != TEXT("standard") && Kind != TEXT("stateless"))
		{
			CleanupOnFailure();
			OutResult = MakeAsmError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("emitters[%d] ('%s') kind must be 'standard' or 'stateless'."), EmIdx, *EmitterName));
			return false;
		}
		EmitterKindByName.Add(EmitterName, Kind);

		if (Kind == TEXT("stateless"))
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("add_stateless_emitter"));
			CopyFieldsExcept(EmSpec, Op, { TEXT("kind"), TEXT("op"), TEXT("asset_path"), TEXT("save_asset") });
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Phase1BatchOps.Add(MakeShared<FJsonValueObject>(Op));
			continue;
		}

		// Standard Emitter (CPU or GPU Compute)
		FString SourceEmitterPath;
		EmSpec->TryGetStringField(TEXT("source_emitter_path"), SourceEmitterPath);

		bool bIncludeDefaults = true;
		if (EmSpec->HasField(TEXT("include_default_template")))
		{
			EmSpec->TryGetBoolField(TEXT("include_default_template"), bIncludeDefaults);
		}
		else
		{
			FString Tmpl;
			if (EmSpec->TryGetStringField(TEXT("template"), Tmpl) && Tmpl.Equals(TEXT("empty"), ESearchCase::IgnoreCase))
			{
				bIncludeDefaults = false;
			}
		}

		bool bClearDefaultRenderers = false;
		EmSpec->TryGetBoolField(TEXT("clear_default_renderers"), bClearDefaultRenderers);

		UNiagaraEmitter* SourceEmitter = nullptr;
		if (!SourceEmitterPath.IsEmpty())
		{
			SourceEmitter = LoadObject<UNiagaraEmitter>(nullptr, *SourceEmitterPath);
			if (!SourceEmitter)
			{
				CleanupOnFailure();
				OutResult = MakeAsmError(
					TEXT("SOURCE_EMITTER_NOT_FOUND"),
					FString::Printf(TEXT("Could not load source UNiagaraEmitter '%s' for emitter '%s'."), *SourceEmitterPath, *EmitterName));
				return false;
			}
		}
		else
		{
			SourceEmitter = NewObject<UNiagaraEmitter>(
				GetTransientPackage(),
				*FString::Printf(TEXT("NE_AsmSrc_%d_%s"), EmIdx, *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
				RF_Transactional);
			UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter, bIncludeDefaults);
			const FGuid SrcVer = SourceEmitter->GetExposedVersion().VersionGuid;
			if (FVersionedNiagaraEmitterData* SrcData = SourceEmitter->GetEmitterData(SrcVer))
			{
				if (bClearDefaultRenderers)
				{
					TArray<UNiagaraRendererProperties*> ExistingRenderers = SrcData->GetRenderers();
					for (UNiagaraRendererProperties* R : ExistingRenderers)
					{
						if (R)
						{
							SourceEmitter->RemoveRenderer(R, SrcVer);
						}
					}
				}
				else if (DefaultSpriteMaterial)
				{
					for (UNiagaraRendererProperties* R : SrcData->GetRenderers())
					{
						if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(R))
						{
							if (!Sprite->Material)
							{
								Sprite->Material = DefaultSpriteMaterial;
							}
						}
					}
				}
			}
		}

		System->Modify();
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System,
			*SourceEmitter,
			SourceEmitter->GetExposedVersion().VersionGuid,
			/*bCreateCopy=*/true);
		FNiagaraEmitterHandle* AddedHandle = HandleId.IsValid()
			? System->GetEmitterHandles().FindByPredicate([&HandleId](const FNiagaraEmitterHandle& H) { return H.GetId() == HandleId; })
			: nullptr;
		if (!AddedHandle)
		{
			CleanupOnFailure();
			OutResult = MakeAsmError(
				TEXT("EMITTER_ADD_FAILED"),
				FString::Printf(TEXT("Failed to attach emitter '%s' to system."), *EmitterName));
			return false;
		}
		AddedHandle->SetName(FName(*EmitterName), *System);

		if (!SourceEmitterPath.IsEmpty() && bClearDefaultRenderers)
		{
			const FVersionedNiagaraEmitter Inst = AddedHandle->GetInstance();
			if (Inst.Emitter)
			{
				if (FVersionedNiagaraEmitterData* CopyData = Inst.GetEmitterData())
				{
					TArray<UNiagaraRendererProperties*> ExistingRenderers = CopyData->GetRenderers();
					for (UNiagaraRendererProperties* R : ExistingRenderers)
					{
						if (R)
						{
							Inst.Emitter->RemoveRenderer(R, Inst.Version);
						}
					}
				}
			}
		}

		// Local space
		if (EmSpec->HasField(TEXT("local_space")))
		{
			bool bLocal = false;
			if (!EmSpec->HasTypedField<EJson::Boolean>(TEXT("local_space")) || !EmSpec->TryGetBoolField(TEXT("local_space"), bLocal))
			{
				CleanupOnFailure();
				OutResult = MakeAsmError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Emitter '%s' local_space must be a boolean."), *EmitterName));
				return false;
			}
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_emitter_local_space"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetBoolField(TEXT("local_space"), bLocal);
			Phase1BatchOps.Add(MakeShared<FJsonValueObject>(Op));
		}

		// Simulation target & fixed bounds
		FString SimTargetStr;
		const bool bHasSimTarget = EmSpec->TryGetStringField(TEXT("sim_target"), SimTargetStr) && !SimTargetStr.IsEmpty();
		const bool bHasEmBounds = EmSpec->HasField(TEXT("fixed_bounds")) && !EmSpec->HasTypedField<EJson::Null>(TEXT("fixed_bounds"));
		if (bHasSimTarget || bHasEmBounds)
		{
			const FString EffectiveSim = bHasSimTarget ? SimTargetStr : TEXT("CPUSim");
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_emitter_simulation"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetStringField(TEXT("sim_target"), EffectiveSim);

			if (bHasEmBounds)
			{
				const TSharedPtr<FJsonObject>* EmBoundsObj = nullptr;
				FVector EmMin, EmMax;
				if (!EmSpec->TryGetObjectField(TEXT("fixed_bounds"), EmBoundsObj) || !EmBoundsObj
					|| !ParseBoundsObject(*EmBoundsObj, EmMin, EmMax))
				{
					CleanupOnFailure();
					OutResult = MakeAsmError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Emitter '%s' fixed_bounds must have finite min < max on all axes."), *EmitterName));
					return false;
				}
				Op->SetObjectField(TEXT("min"), MakeVec3JsonObj(EmMin));
				Op->SetObjectField(TEXT("max"), MakeVec3JsonObj(EmMax));
			}
			else if (EffectiveSim.Equals(TEXT("GPUComputeSim"), ESearchCase::IgnoreCase) && bHasSystemBounds)
			{
				Op->SetObjectField(TEXT("min"), MakeVec3JsonObj(SysMinBound));
				Op->SetObjectField(TEXT("max"), MakeVec3JsonObj(SysMaxBound));
			}
			Phase1BatchOps.Add(MakeShared<FJsonValueObject>(Op));
		}

		auto AppendEmitterArrayOps = [&](const TCHAR* FieldName, const TCHAR* OpName, TArray<TSharedPtr<FJsonValue>>& TargetOps) -> bool
		{
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!EmSpec->TryGetArrayField(FieldName, Arr) || !Arr)
			{
				return true;
			}
			for (int32 ItemIdx = 0; ItemIdx < Arr->Num(); ++ItemIdx)
			{
				const TSharedPtr<FJsonObject>* ItemObj = nullptr;
				if (!(*Arr)[ItemIdx].IsValid() || !(*Arr)[ItemIdx]->TryGetObject(ItemObj) || !ItemObj || !ItemObj->IsValid())
				{
					OutResult = MakeAsmError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Emitter '%s' %s[%d] must be an object."), *EmitterName, FieldName, ItemIdx));
					return false;
				}
				TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
				Op->SetStringField(TEXT("op"), OpName);
				CopyFieldsExcept(*ItemObj, Op, { TEXT("op"), TEXT("asset_path"), TEXT("save_asset"), TEXT("emitter_name") });
				Op->SetStringField(TEXT("emitter_name"), EmitterName);
				TargetOps.Add(MakeShared<FJsonValueObject>(Op));
			}
			return true;
		};

		if (!AppendEmitterArrayOps(TEXT("modules"), TEXT("add_module"), Phase1BatchOps)
			|| !AppendEmitterArrayOps(TEXT("enabled_modules"), TEXT("set_module_enabled"), Phase1BatchOps)
			|| !AppendEmitterArrayOps(TEXT("static_switches"), TEXT("set_static_switch"), Phase1BatchOps)
			|| !AppendEmitterArrayOps(TEXT("renderers"), TEXT("add_renderer"), Phase1BatchOps)
			|| !AppendEmitterArrayOps(TEXT("inputs"), TEXT("set_module_input"), Phase2BatchOps)
			|| !AppendEmitterArrayOps(TEXT("curves"), TEXT("set_module_input_curve"), Phase2BatchOps)
			|| !AppendEmitterArrayOps(TEXT("sources"), TEXT("set_module_input_source"), Phase2BatchOps)
			|| !AppendEmitterArrayOps(TEXT("random_ranges"), TEXT("set_module_input_random_range"), Phase2BatchOps)
			|| !AppendEmitterArrayOps(TEXT("renderer_properties"), TEXT("set_renderer_property"), Phase2BatchOps))
		{
			CleanupOnFailure();
			return false;
		}

		// Determinism & Random Seed
		if (EmSpec->HasField(TEXT("determinism")) || EmSpec->HasField(TEXT("random_seed")))
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_emitter_randomness"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			if (EmSpec->HasField(TEXT("determinism")))
			{
				Op->SetField(TEXT("determinism"), EmSpec->TryGetField(TEXT("determinism")));
			}
			if (EmSpec->HasField(TEXT("random_seed")))
			{
				Op->SetField(TEXT("random_seed"), EmSpec->TryGetField(TEXT("random_seed")));
			}
			Phase2BatchOps.Add(MakeShared<FJsonValueObject>(Op));
		}

		// Optional Simulation Stages (UE 5.8/5.9 GPU Compute stages)
		const TArray<TSharedPtr<FJsonValue>>* SimStagesArr = nullptr;
		if (EmSpec->TryGetArrayField(TEXT("simulation_stages"), SimStagesArr) && SimStagesArr)
		{
			for (int32 StIdx = 0; StIdx < SimStagesArr->Num(); ++StIdx)
			{
				const TSharedPtr<FJsonObject>* StObj = nullptr;
				if (!(*SimStagesArr)[StIdx].IsValid() || !(*SimStagesArr)[StIdx]->TryGetObject(StObj) || !StObj || !StObj->IsValid())
				{
					CleanupOnFailure();
					OutResult = MakeAsmError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Emitter '%s' simulation_stages[%d] must be an object."), *EmitterName, StIdx));
					return false;
				}
				PendingSimStageEdits.Add({ EmitterName, *StObj });
			}
		}
	}

	// Combine Phase1 structural ops followed by Phase2 runtime value/curve/renderer ops into ONE mixed batch!
	TArray<TSharedPtr<FJsonValue>> AllBatchOps;
	AllBatchOps.Reserve(Phase1BatchOps.Num() + Phase2BatchOps.Num());
	AllBatchOps.Append(Phase1BatchOps);
	AllBatchOps.Append(Phase2BatchOps);

	TSharedPtr<FJsonObject> BatchResult;
	if (!AllBatchOps.IsEmpty())
	{
		TSharedRef<FJsonObject> BatchReq = MakeShared<FJsonObject>();
		BatchReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		BatchReq->SetStringField(TEXT("phase"), TEXT("mixed"));
		BatchReq->SetArrayField(TEXT("operations"), AllBatchOps);
		BatchReq->SetBoolField(TEXT("save_asset"), false);
		BatchReq->SetBoolField(TEXT("compact_receipts"), true);
		BatchReq->SetBoolField(TEXT("include_stack_issues"), true);
		BatchReq->SetBoolField(TEXT("allow_hidden_inputs"), bAllowHiddenInputs);

		if (!FVFXForgeNiagaraBatchOperations::ApplyBatch(BatchReq, BatchResult))
		{
			CleanupOnFailure();
			OutResult = BatchResult.IsValid()
				? BatchResult
				: MakeAsmError(TEXT("BATCH_ASSEMBLY_FAILED"), TEXT("Declarative batch assembly failed."));
			return false;
		}
		double BatchCompiles = 1.0;
		if (BatchResult.IsValid() && BatchResult->TryGetNumberField(TEXT("batch_compile_request_count"), BatchCompiles))
		{
			TotalCompileRequests += static_cast<int32>(BatchCompiles);
		}
	}
	else
	{
		// Zero extra batch ops (e.g. default template emitters only): run single compile directly!
		bool bAnyGpu = false;
		for (const FNiagaraEmitterHandle& H : System->GetEmitterHandles())
		{
			if (const FVersionedNiagaraEmitterData* D = H.GetEmitterData())
			{
				if (D->SimTarget == ENiagaraSimTarget::GPUComputeSim)
				{
					bAnyGpu = true;
					break;
				}
			}
		}
		++TotalCompileRequests;
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(bAnyGpu, false);
		if (System->HasOutstandingCompilationRequests(bAnyGpu))
		{
			CleanupOnFailure();
			OutResult = MakeAsmError(TEXT("COMPILE_PENDING"), TEXT("Niagara compilation remained pending."));
			return false;
		}
	}

	// Apply optional SimulationStages edits if requested
	for (const FPendingSimStageEdit& PendingStage : PendingSimStageEdits)
	{
		TSharedRef<FJsonObject> StageReq = MakeShared<FJsonObject>();
		CopyFieldsExcept(PendingStage.StageSpec, StageReq, { TEXT("asset_path"), TEXT("save_asset"), TEXT("emitter_name") });
		StageReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		StageReq->SetStringField(TEXT("emitter_name"), PendingStage.EmitterName);
		if (!StageReq->HasField(TEXT("action")))
		{
			StageReq->SetStringField(TEXT("action"), TEXT("add_or_configure"));
		}
		StageReq->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> StageRes;
		if (!FVFXForgeNiagara59Features::EditSimulationStageStack(StageReq, StageRes))
		{
			CleanupOnFailure();
			OutResult = StageRes.IsValid()
				? StageRes
				: MakeAsmError(TEXT("SIMULATION_STAGE_EDIT_FAILED"), FString::Printf(TEXT("Failed to configure simulation stage on '%s'."), *PendingStage.EmitterName));
			return false;
		}
		++TotalCompileRequests;
	}

	if (UNiagaraSystemEditorData* SystemEditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData()))
	{
		SystemEditorData->SynchronizeOverviewGraphWithSystem(*System);
	}
	System->PostEditChange();
	Package->MarkPackageDirty();

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			CleanupOnFailure();
			OutResult = MakeAsmError(TEXT("SAVE_FAILED"), FString::Printf(TEXT("Failed to save assembled Niagara System package '%s'."), *PackageName));
			return false;
		}
	}

	TArray<TSharedPtr<FJsonValue>> AssembledEmittersJson;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		TSharedRef<FJsonObject> EmInfo = MakeShared<FJsonObject>();
		const FString HName = Handle.GetName().ToString();
		EmInfo->SetStringField(TEXT("emitter_name"), HName);
		EmInfo->SetStringField(TEXT("handle_id"), Handle.GetId().ToString(EGuidFormats::DigitsWithHyphens));
		const bool bIsStateless = (Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless)
			|| (Handle.GetStatelessEmitter() != nullptr && Handle.GetInstance().Emitter == nullptr);
		EmInfo->SetStringField(TEXT("kind"), bIsStateless ? TEXT("stateless") : TEXT("standard"));
		if (!bIsStateless)
		{
			if (const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData())
			{
				EmInfo->SetStringField(TEXT("sim_target"), Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("GPUComputeSim") : TEXT("CPUSim"));
				EmInfo->SetBoolField(TEXT("local_space"), Data->bLocalSpace);
				EmInfo->SetNumberField(TEXT("renderer_count"), Data->GetRenderers().Num());
			}
		}
		AssembledEmittersJson.Add(MakeShared<FJsonValueObject>(EmInfo));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetBoolField(TEXT("created_new_system"), bCreatedNewSystem);
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetArrayField(TEXT("emitters"), AssembledEmittersJson);
	OutResult->SetNumberField(TEXT("user_parameter_count"), UserParamCount);
	OutResult->SetNumberField(TEXT("batch_operation_count"), AllBatchOps.Num());
	OutResult->SetNumberField(TEXT("compile_request_count"), TotalCompileRequests);
	OutResult->SetNumberField(TEXT("observed_system_compile_completions"), ObservedCompiles);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	OutResult->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	if (BatchResult.IsValid() && BatchResult->HasField(TEXT("stack_diagnostics")))
	{
		OutResult->SetField(TEXT("stack_diagnostics"), BatchResult->TryGetField(TEXT("stack_diagnostics")));
	}
	else
	{
		TSharedRef<FJsonObject> StackReq = MakeShared<FJsonObject>();
		StackReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		TSharedPtr<FJsonObject> StackOut;
		const bool bStackReadOk = VFXForgeNiagaraStackIssues::Read(StackReq, StackOut);
		TSharedRef<FJsonObject> StackSummary = MakeShared<FJsonObject>();
		VFXForgeNiagaraStackIssues::AppendValidationSummary(*StackSummary, StackOut, bStackReadOk);
		OutResult->SetObjectField(TEXT("stack_diagnostics"), StackSummary);
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
