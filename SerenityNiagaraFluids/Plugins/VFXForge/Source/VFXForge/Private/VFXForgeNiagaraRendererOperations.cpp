#include "VFXForgeNiagaraRendererOperations.h"
#include "Misc/ScopeExit.h"
#include "VFXForgeNiagaraModuleTarget.h"

#include "VFXForgeNiagaraPropertyCodec.h"
#include "VFXForgeNiagaraRendererAccess.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraConstants.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Runtime/Launch/Resources/Version.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraRenderer"

namespace
{
TSharedRef<FJsonObject> RPError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
	E->SetBoolField(TEXT("success"), false);
	E->SetStringField(TEXT("error_code"), Code);
	E->SetStringField(TEXT("error_message"), Message);
	return E;
}

bool NamesEqual(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}

/** The property whose write needs SetIsEnabled run alongside it, rather than a bare field assignment. */
const TCHAR* EnabledPropertyName = TEXT("bIsEnabled");

/**
 * A heap copy of one property's value, correctly constructed and destroyed.
 *
 * Snapshots are taken as raw property values rather than as the JSON the codec produces, so a restore is
 * byte-exact: a float that survived a round trip through a double would come back slightly different, and
 * an FString value would need its own special case. FProperty knows how to construct, copy and destroy its
 * own type, so this defers to it entirely.
 */
class FPropertyValueBuffer
{
public:
	explicit FPropertyValueBuffer(const FProperty& InProperty)
		: Property(InProperty)
		, Data(FMemory::Malloc(InProperty.GetSize(), InProperty.GetMinAlignment()))
	{
		Property.InitializeValue(Data);
	}

	FPropertyValueBuffer(const FPropertyValueBuffer&) = delete;
	FPropertyValueBuffer& operator=(const FPropertyValueBuffer&) = delete;

	~FPropertyValueBuffer()
	{
		Property.DestroyValue(Data);
		FMemory::Free(Data);
	}

	/** Copies the value out of a container and into this buffer. */
	void CopyFrom(const void* Container)
	{
		Property.CopyCompleteValue(Data, Property.ContainerPtrToValuePtr<void>(Container));
	}

	/** Copies this buffer's value back into a container. */
	void CopyTo(void* Container) const
	{
		Property.CopyCompleteValue(Property.ContainerPtrToValuePtr<void>(Container), Data);
	}

	/** True when the container currently holds the same value this buffer does. */
	bool MatchesContainer(const void* Container) const
	{
		return Property.Identical(Property.ContainerPtrToValuePtr<void>(Container), Data);
	}

private:
	const FProperty& Property;
	void* Data = nullptr;
};

/** True only when the script genuinely failed to compile, matching the module-input writer. */
bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail)
{
	if (!Script || Script->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error)
	{
		return false;
	}
	OutDetail = Script->GetPathName();
	return true;
}

/** Serialises a JSON value for an error message, or empty when it cannot be represented. */
FString DescribeJson(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value.IsValid())
	{
		return FString();
	}
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Value, FString(), Writer);
	Writer->Close();
	return Text;
}

/** The current value of a property as JSON, for reporting. */
TSharedPtr<FJsonValue> ExportOrNull(const FProperty& Property, const void* Container)
{
	bool bSupported = false;
	TSharedPtr<FJsonValue> Value = VFXForgeNiagaraPropertyCodec::ExportValue(Property, Container, bSupported);
	return bSupported ? Value : MakeShared<FJsonValueNull>();
}

struct FRendererEmitterTarget
{
	UNiagaraSystem* System = nullptr;
	UPackage* Package = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	FVersionedNiagaraEmitterData* Data = nullptr;
	FGuid Version;
	FString DisplayName;
	FString UniqueName;
};

bool ReadRequiredSaveFlag(
	const TSharedPtr<FJsonObject>& Input,
	bool& bOutSave,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input->TryGetBoolField(TEXT("save_asset"), bOutSave))
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be a boolean."));
		return false;
	}
	return true;
}

bool ReadRequiredIndex(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	int32& OutIndex,
	TSharedPtr<FJsonObject>& OutResult)
{
	double Number = 0.0;
	if (!Input->TryGetNumberField(FieldName, Number)
		|| !FMath::IsFinite(Number)
		|| FMath::FloorToDouble(Number) != Number
		|| Number < 0.0
		|| Number > static_cast<double>(MAX_int32))
	{
		OutResult = RPError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s is required and must be a whole number from 0 to %d."), FieldName, MAX_int32));
		return false;
	}
	OutIndex = static_cast<int32>(Number);
	return true;
}

bool ResolveRendererEmitter(
	const TSharedPtr<FJsonObject>& Input,
	FRendererEmitterTarget& OutTarget,
	TSharedPtr<FJsonObject>& OutResult,
	bool bAllowUnversioned = false)
{
	FString AssetPath;
	FString EmitterName;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty())
	{
		OutResult = RPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path and emitter_name are required non-empty strings."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = RPError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("Only /Game/ Niagara System assets may be edited."));
		return false;
	}

	OutTarget.System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!OutTarget.System)
	{
		OutResult = RPError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	OutTarget.Package = OutTarget.System->GetOutermost();
	FString Filename;
	if (!OutTarget.Package
		|| (FPackageName::DoesPackageExist(OutTarget.Package->GetName(), &Filename)
			&& !Filename.IsEmpty()
			&& IFileManager::Get().IsReadOnly(*Filename)))
	{
		OutResult = RPError(
			OutTarget.Package ? TEXT("TARGET_READ_ONLY") : TEXT("ASSET_NOT_FOUND"),
			OutTarget.Package ? TEXT("The target Niagara System package is read-only.") : TEXT("The Niagara System has no package."));
		return false;
	}

	for (const FNiagaraEmitterHandle& Handle : OutTarget.System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
		if (!NamesEqual(EmitterName, HandleName)
			&& !(!UniqueName.IsEmpty() && NamesEqual(EmitterName, UniqueName)))
		{
			continue;
		}
		OutTarget.Emitter = Instance.Emitter;
		OutTarget.Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		OutTarget.Version = Instance.Version;
		OutTarget.DisplayName = HandleName;
		OutTarget.UniqueName = UniqueName;
		break;
	}
	if (!OutTarget.Emitter || !OutTarget.Data
		|| (!OutTarget.Version.IsValid() && (!bAllowUnversioned || OutTarget.Emitter->IsVersioningEnabled()
			|| OutTarget.Emitter->GetOuter() != OutTarget.System)))
	{
		OutResult = RPError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No editable emitter named %s exists in %s."), *EmitterName, *AssetPath));
		return false;
	}
	return true;
}

bool CompileRendererMutation(
	FRendererEmitterTarget& Target,
	FString& OutDetail,
	bool& bOutPending)
{
	bOutPending = false;
	Target.System->RequestCompile(false, nullptr, nullptr);
	Target.System->WaitForCompilationComplete(false, false);
	if (Target.System->HasOutstandingCompilationRequests())
	{
		bOutPending = true;
		return false;
	}
	if (ScriptCompileFailed(Target.System->GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(Target.System->GetSystemUpdateScript(), OutDetail))
	{
		return false;
	}
	TArray<UNiagaraScript*> Scripts;
	Target.Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
	for (const UNiagaraScript* Script : Scripts)
	{
		if (ScriptCompileFailed(Script, OutDetail))
		{
			return false;
		}
	}
	return true;
}

bool SaveRendererMutation(FRendererEmitterTarget& Target)
{
	TArray<UPackage*> Packages;
	Packages.Add(Target.Package);
	return UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);
}

bool ClassMatches(const UNiagaraRendererProperties& Renderer, const FString& Expected)
{
	const FString ClassName = Renderer.GetClass()->GetName();
	return NamesEqual(ClassName, Expected)
		|| NamesEqual(TEXT("U") + ClassName, Expected);
}

void PopulateMutationResult(
	const FRendererEmitterTarget& Target,
	const UNiagaraRendererProperties& Renderer,
	const int32 RendererIndex,
	const bool bSaved,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Target.System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.DisplayName);
	OutResult->SetStringField(TEXT("unique_emitter_name"), Target.UniqueName);
	OutResult->SetNumberField(TEXT("renderer_index"), RendererIndex);
	OutResult->SetStringField(TEXT("renderer_class"), Renderer.GetClass()->GetName());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Target.Package->IsDirty());
}
} // namespace

bool FVFXForgeNiagaraRendererOperations::AddRenderer(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara renderer edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	bool bSaveAsset = false;
	FString RendererType;
	if (!Input->TryGetStringField(TEXT("renderer_type"), RendererType) || RendererType.IsEmpty()
		|| !ReadRequiredSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("renderer_type is required: sprite, mesh, ribbon or light."));
		}
		return false;
	}

	FRendererEmitterTarget Target;
	if (!ResolveRendererEmitter(Input, Target, OutResult))
	{
		return false;
	}

	int32 TargetIndex = Target.Data->GetRenderers().Num();
	if (Input->HasField(TEXT("target_index")))
	{
		if (!ReadRequiredIndex(Input, TEXT("target_index"), TargetIndex, OutResult))
		{
			return false;
		}
		if (TargetIndex > Target.Data->GetRenderers().Num())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("target_index may not be greater than renderer_count."));
			return false;
		}
	}

	FString MaterialPath;
	FString MeshPath;
	Input->TryGetStringField(TEXT("material_path"), MaterialPath);
	Input->TryGetStringField(TEXT("mesh_path"), MeshPath);
	UNiagaraRendererProperties* Renderer = nullptr;

	if (NamesEqual(RendererType, TEXT("sprite")))
	{
		UNiagaraSpriteRendererProperties* Sprite = NewObject<UNiagaraSpriteRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
		const FString ChosenMaterial = MaterialPath.IsEmpty()
			? TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial")
			: MaterialPath;
		Sprite->Material = LoadObject<UMaterialInterface>(nullptr, *ChosenMaterial);
		if (!Sprite->Material)
		{
			OutResult = RPError(TEXT("MATERIAL_NOT_FOUND"), FString::Printf(TEXT("Could not load sprite material: %s"), *ChosenMaterial));
			return false;
		}
		if (!MeshPath.IsEmpty())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("A Sprite Renderer does not accept mesh_path."));
			return false;
		}
		Renderer = Sprite;
	}
	else if (NamesEqual(RendererType, TEXT("ribbon")))
	{
		UNiagaraRibbonRendererProperties* Ribbon = NewObject<UNiagaraRibbonRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
		const FString ChosenMaterial = MaterialPath.IsEmpty()
			? TEXT("/Niagara/DefaultAssets/DefaultRIbbonMaterial.DefaultRIbbonMaterial")
			: MaterialPath;
		Ribbon->Material = LoadObject<UMaterialInterface>(nullptr, *ChosenMaterial);
		if (!Ribbon->Material)
		{
			OutResult = RPError(TEXT("MATERIAL_NOT_FOUND"), FString::Printf(TEXT("Could not load ribbon material: %s"), *ChosenMaterial));
			return false;
		}
		if (!MeshPath.IsEmpty())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("A Ribbon Renderer does not accept mesh_path."));
			return false;
		}
		Renderer = Ribbon;
	}
	else if (NamesEqual(RendererType, TEXT("mesh")))
	{
		if (MeshPath.IsEmpty())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("mesh_path is required for a Mesh Renderer."));
			return false;
		}
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
		if (!Mesh)
		{
			OutResult = RPError(TEXT("MESH_NOT_FOUND"), FString::Printf(TEXT("Could not load static mesh: %s"), *MeshPath));
			return false;
		}
		UNiagaraMeshRendererProperties* MeshRenderer = NewObject<UNiagaraMeshRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
		MeshRenderer->Meshes.SetNum(1);
		MeshRenderer->Meshes[0].Mesh = Mesh;
		if (!MaterialPath.IsEmpty())
		{
			UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *MaterialPath);
			if (!Material)
			{
				OutResult = RPError(TEXT("MATERIAL_NOT_FOUND"), FString::Printf(TEXT("Could not load mesh override material: %s"), *MaterialPath));
				return false;
			}
			MeshRenderer->bOverrideMaterials = true;
			MeshRenderer->OverrideMaterials.SetNum(1);
			MeshRenderer->OverrideMaterials[0].ExplicitMat = Material;
		}
		Renderer = MeshRenderer;
	}
	else if (NamesEqual(RendererType, TEXT("light")))
	{
		if (!MaterialPath.IsEmpty() || !MeshPath.IsEmpty())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("A Light Renderer accepts neither material_path nor mesh_path."));
			return false;
		}
		Renderer = NewObject<UNiagaraLightRendererProperties>(Target.Emitter, NAME_None, RF_Transactional);
	}
	else
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("renderer_type must be sprite, mesh, ribbon or light."));
		return false;
	}

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	FScopedTransaction Transaction(LOCTEXT("AddNiagaraRenderer", "Add Niagara Renderer"), !bDeferCompilation);
	Target.System->Modify();
	Target.Emitter->Modify();
	Renderer->Modify();
	Target.Emitter->AddRenderer(Renderer, Target.Version);
	if (TargetIndex < Target.Data->GetRenderers().Num() - 1)
	{
		Target.Emitter->MoveRenderer(Renderer, TargetIndex, Target.Version);
	}

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraEmitter> WeakEmitter(Target.Emitter);
		TWeakObjectPtr<UNiagaraRendererProperties> WeakRenderer(Renderer);
		const FGuid ExpectedVersion = Target.Version;
		const int32 ExpectedIdx = TargetIndex;
		*OutPostCompileVerify = [WeakEmitter, WeakRenderer, ExpectedVersion, ExpectedIdx](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraEmitter* Em = WeakEmitter.Get();
			UNiagaraRendererProperties* Rend = WeakRenderer.Get();
			const FVersionedNiagaraEmitterData* Data = Em ? Em->GetEmitterData(ExpectedVersion) : nullptr;
			if (!Data || !Rend || !Data->GetRenderers().IsValidIndex(ExpectedIdx) || Data->GetRenderers()[ExpectedIdx] != Rend)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = TEXT("The added renderer did not persist at target_index after batch compilation.");
				return false;
			}
			return true;
		};
		PopulateMutationResult(Target, *Renderer, TargetIndex, false, OutResult);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetStringField(TEXT("operation"), TEXT("add"));
		return true;
	}

	auto RollBack = [&]()
	{
		Target.Emitter->RemoveRenderer(Renderer, Target.Version);
		Transaction.Cancel();
		Target.System->RequestCompile(false, nullptr, nullptr);
		Target.System->WaitForCompilationComplete(false, false);
	};
	FString CompileDetail;
	bool bPending = false;
	if (!CompileRendererMutation(Target, CompileDetail, bPending))
	{
		RollBack();
		OutResult = RPError(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("COMPILE_ERRORS"),
			bPending ? TEXT("Niagara compilation remained pending; the new renderer was removed.")
				: FString::Printf(TEXT("Niagara compilation failed (%s); the new renderer was removed."), *CompileDetail));
		return false;
	}
	if (!Target.Data->GetRenderers().IsValidIndex(TargetIndex)
		|| Target.Data->GetRenderers()[TargetIndex] != Renderer)
	{
		RollBack();
		OutResult = RPError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The renderer did not persist at target_index; the edit was rolled back."));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = SaveRendererMutation(Target);
		if (!bSaved)
		{
			RollBack();
			OutResult = RPError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the new renderer was removed."));
			return false;
		}
	}
	PopulateMutationResult(Target, *Renderer, TargetIndex, bSaved, OutResult);
	OutResult->SetStringField(TEXT("operation"), TEXT("add"));
	return true;
}

bool FVFXForgeNiagaraRendererOperations::RemoveRenderer(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara renderer edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	bool bSaveAsset = false;
	int32 RendererIndex = INDEX_NONE;
	FString ExpectedClass;
	if (!ReadRequiredIndex(Input, TEXT("renderer_index"), RendererIndex, OutResult)
		|| !ReadRequiredSaveFlag(Input, bSaveAsset, OutResult)
		|| !Input->TryGetStringField(TEXT("expected_renderer_class"), ExpectedClass) || ExpectedClass.IsEmpty())
	{
		if (!OutResult.IsValid())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("expected_renderer_class is required."));
		}
		return false;
	}
	FRendererEmitterTarget Target;
	if (!ResolveRendererEmitter(Input, Target, OutResult, true))
	{
		return false;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = Target.Data->GetRenderers();
	if (!Renderers.IsValidIndex(RendererIndex) || !Renderers[RendererIndex])
	{
		OutResult = RPError(TEXT("RENDERER_NOT_FOUND"), FString::Printf(TEXT("Emitter has %d renderer(s); index %d is invalid."), Renderers.Num(), RendererIndex));
		return false;
	}
	UNiagaraRendererProperties* Renderer = Renderers[RendererIndex];
	if (!ClassMatches(*Renderer, ExpectedClass))
	{
		OutResult = RPError(TEXT("PRECONDITION_FAILED"), FString::Printf(TEXT("Renderer %d is %s, not expected %s."), RendererIndex, *Renderer->GetClass()->GetName(), *ExpectedClass));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveNiagaraRenderer", "Remove Niagara Renderer"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Renderer->Modify();
	Target.Emitter->RemoveRenderer(Renderer, Target.Version);
	auto RollBack = [&]()
	{
		Target.Emitter->AddRenderer(Renderer, Target.Version);
		Target.Emitter->MoveRenderer(Renderer, RendererIndex, Target.Version);
		Transaction.Cancel();
		Target.System->RequestCompile(false, nullptr, nullptr);
		Target.System->WaitForCompilationComplete(false, false);
	};
	FString CompileDetail;
	bool bPending = false;
	if (!CompileRendererMutation(Target, CompileDetail, bPending))
	{
		RollBack();
		OutResult = RPError(bPending ? TEXT("COMPILE_PENDING") : TEXT("COMPILE_ERRORS"), TEXT("Removing the renderer failed validation; the previous order was restored."));
		return false;
	}
	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = SaveRendererMutation(Target);
		if (!bSaved)
		{
			RollBack();
			OutResult = RPError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the removed renderer was restored."));
			return false;
		}
	}
	PopulateMutationResult(Target, *Renderer, RendererIndex, bSaved, OutResult);
	OutResult->SetStringField(TEXT("operation"), TEXT("remove"));
	OutResult->SetNumberField(TEXT("renderer_count"), Target.Data->GetRenderers().Num());
	return true;
}

bool FVFXForgeNiagaraRendererOperations::MoveRenderer(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara renderer edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	bool bSaveAsset = false;
	int32 RendererIndex = INDEX_NONE;
	int32 TargetIndex = INDEX_NONE;
	FString ExpectedClass;
	if (!ReadRequiredIndex(Input, TEXT("renderer_index"), RendererIndex, OutResult)
		|| !ReadRequiredIndex(Input, TEXT("target_index"), TargetIndex, OutResult)
		|| !ReadRequiredSaveFlag(Input, bSaveAsset, OutResult)
		|| !Input->TryGetStringField(TEXT("expected_renderer_class"), ExpectedClass) || ExpectedClass.IsEmpty())
	{
		if (!OutResult.IsValid())
		{
			OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("expected_renderer_class is required."));
		}
		return false;
	}
	FRendererEmitterTarget Target;
	if (!ResolveRendererEmitter(Input, Target, OutResult))
	{
		return false;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = Target.Data->GetRenderers();
	if (!Renderers.IsValidIndex(RendererIndex) || !Renderers.IsValidIndex(TargetIndex) || !Renderers[RendererIndex])
	{
		OutResult = RPError(TEXT("RENDERER_NOT_FOUND"), FString::Printf(TEXT("Emitter has %d renderer(s); source %d and target %d must both exist."), Renderers.Num(), RendererIndex, TargetIndex));
		return false;
	}
	UNiagaraRendererProperties* Renderer = Renderers[RendererIndex];
	if (!ClassMatches(*Renderer, ExpectedClass))
	{
		OutResult = RPError(TEXT("PRECONDITION_FAILED"), FString::Printf(TEXT("Renderer %d is %s, not expected %s."), RendererIndex, *Renderer->GetClass()->GetName(), *ExpectedClass));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("MoveNiagaraRenderer", "Move Niagara Renderer"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Renderer->Modify();
	Target.Emitter->MoveRenderer(Renderer, TargetIndex, Target.Version);
	auto RollBack = [&]()
	{
		Target.Emitter->MoveRenderer(Renderer, RendererIndex, Target.Version);
		Transaction.Cancel();
		Target.System->RequestCompile(false, nullptr, nullptr);
		Target.System->WaitForCompilationComplete(false, false);
	};
	FString CompileDetail;
	bool bPending = false;
	if (!CompileRendererMutation(Target, CompileDetail, bPending)
		|| !Target.Data->GetRenderers().IsValidIndex(TargetIndex)
		|| Target.Data->GetRenderers()[TargetIndex] != Renderer)
	{
		RollBack();
		OutResult = RPError(bPending ? TEXT("COMPILE_PENDING") : TEXT("VALUE_NOT_PERSISTED"), TEXT("The renderer move did not persist cleanly; the previous order was restored."));
		return false;
	}
	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = SaveRendererMutation(Target);
		if (!bSaved)
		{
			RollBack();
			OutResult = RPError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the previous renderer order was restored."));
			return false;
		}
	}
	PopulateMutationResult(Target, *Renderer, TargetIndex, bSaved, OutResult);
	OutResult->SetStringField(TEXT("operation"), TEXT("move"));
	OutResult->SetNumberField(TEXT("previous_index"), RendererIndex);
	return true;
}

bool FVFXForgeNiagaraRendererOperations::SetRendererProperty(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify,
	TFunction<void()>* OutRevertAction)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara renderer edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath, EmitterName, PropertyName;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("property_name"), PropertyName) || PropertyName.IsEmpty())
	{
		OutResult = RPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name and property_name are all required non-empty strings. Use the ")
			TEXT("names get_niagara_renderer_properties reports."));
		return false;
	}

	// renderer_index is required, not defaulted to 0: an emitter commonly carries a sprite renderer and a
	// light renderer, and editing whichever happens to be first is not a guess this tool should make.
	double RendererIndexNumber = 0.0;
	if (!Input->TryGetNumberField(TEXT("renderer_index"), RendererIndexNumber)
		|| !FMath::IsFinite(RendererIndexNumber)
		|| FMath::FloorToDouble(RendererIndexNumber) != RendererIndexNumber
		|| RendererIndexNumber < 0.0)
	{
		OutResult = RPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("renderer_index is required and must be a whole number of 0 or more, as reported by ")
			TEXT("get_niagara_renderer_properties."));
		return false;
	}
	const int32 RendererIndex = static_cast<int32>(RendererIndexNumber);

	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = RPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	const TSharedPtr<FJsonValue> ValueField = Input->TryGetField(TEXT("value"));
	if (!ValueField.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("value is required."));
		return false;
	}

	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = RPError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("Only /Game/ project assets may be edited; /Engine/ and non-project paths are rejected."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = RPError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		OutResult = RPError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}

	// Checked before the edit rather than at save time, so a read-only asset is refused before any work.
	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = RPError(
			TEXT("TARGET_READ_ONLY"),
			TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}

	// Resolve the emitter, then the renderer at the given index.
	bool AllowLive = false;
    Input->TryGetBoolField(TEXT("allow_live_editor"), AllowLive);
    if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorAccess(*System, AllowLive, bSaveAsset, OutResult)) return false;
	UNiagaraEmitter* Emitter = nullptr;
	// Kept alongside the emitter because the scripts live on the versioned data, not on UNiagaraEmitter.
	const FVersionedNiagaraEmitterData* EmitterData = nullptr;
	FString EmitterDisplayName;
	FString EmitterUniqueName;
	int32 RendererCount = 0;
	UNiagaraRendererProperties* Renderer = nullptr;
	bool bEmitterFound = false;

	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();

		// Either name identifies an emitter, matching get_niagara_renderer_properties.
		if (!NamesEqual(EmitterName, HandleName)
			&& !(!UniqueName.IsEmpty() && NamesEqual(EmitterName, UniqueName)))
		{
			continue;
		}
		bEmitterFound = true;
		EmitterDisplayName = HandleName;
		EmitterUniqueName = UniqueName;
		Emitter = Instance.Emitter;

		EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (EmitterData)
		{
			const TArray<UNiagaraRendererProperties*>& Renderers = EmitterData->GetRenderers();
			RendererCount = Renderers.Num();
			if (Renderers.IsValidIndex(RendererIndex))
			{
				Renderer = Renderers[RendererIndex];
			}
		}
		break;
	}

	if (!bEmitterFound)
	{
		OutResult = RPError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(
				TEXT("No emitter named %s in %s. Use the handle name or the unique emitter name; renderers ")
				TEXT("belong to emitters, so there is no System scope here."),
				*EmitterName, *AssetPath));
		return false;
	}
	if (!Emitter)
	{
		OutResult = RPError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(
				TEXT("Emitter handle %s in %s does not resolve to an emitter instance."),
				*EmitterName, *AssetPath));
		return false;
	}
	if (!Renderer)
	{
		OutResult = RPError(
			TEXT("RENDERER_NOT_FOUND"),
			FString::Printf(
				TEXT("Emitter %s has %d renderer(s), so index %d does not address one. Renderer indices are ")
				TEXT("reported by get_niagara_renderer_properties, counted from 0 within each emitter."),
				*EmitterName, RendererCount, RendererIndex));
		return false;
	}

	VFXForgeNiagaraRendererAccess::FPropertyReport Report;
	if (!VFXForgeNiagaraRendererAccess::FindProperty(*Renderer, PropertyName, Report))
	{
		OutResult = RPError(
			TEXT("PROPERTY_NOT_FOUND"),
			FString::Printf(
				TEXT("%s declares no editable property named %s. Property names are the reflected field ")
				TEXT("names get_niagara_renderer_properties reports, e.g. SubImageSize, Alignment, ")
				TEXT("SortOrderHint."),
				*Renderer->GetClass()->GetName(), *PropertyName));
		return false;
	}
	if (!Report.bWritable)
	{
		OutResult = RPError(
			TEXT("PROPERTY_NOT_WRITABLE"),
			FString::Printf(
				TEXT("Property %s on %s cannot be written by this tool: %s"),
				*Report.Name, *Renderer->GetClass()->GetName(), *Report.WriteRefusalReason));
		OutResult->SetStringField(TEXT("cpp_type"), Report.Property->GetCPPType());
		return false;
	}

	// The property is a member of the renderer object, and the renderer is a UObject in the system's
	// package, so a non-const pointer is what the codec and the transaction both need.
	FProperty* Property = const_cast<FProperty*>(Report.Property);

	const TSharedPtr<FJsonValue> PreviousJson = ExportOrNull(*Property, Renderer);

	// Snapshot before validating the incoming value, so a rejected value costs nothing but the copy.
	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	TSharedRef<FPropertyValueBuffer> Snapshot = MakeShared<FPropertyValueBuffer>(*Property);
	Snapshot->CopyFrom(Renderer);

	ON_SCOPE_EXIT { if (AllowLive && !bDeferCompilation) VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System); };
    FScopedTransaction Transaction(LOCTEXT("SetNiagaraRendererProperty", "Set Niagara Renderer Property"), !bDeferCompilation);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
	UNiagaraSpriteRendererProperties* SpriteForCutoutSync = Cast<UNiagaraSpriteRendererProperties>(Renderer);
	const ENiagaraSpriteCutoutMode PrevSpriteCutoutMode = SpriteForCutoutSync ? SpriteForCutoutSync->CutoutMode : ENiagaraSpriteCutoutMode::None;
	const TArray<FVector2f> PrevSpriteCutoutCustomVerts = SpriteForCutoutSync ? SpriteForCutoutSync->CutoutCustomVertices : TArray<FVector2f>();
#endif
	System->Modify();
	Emitter->Modify();
	Renderer->Modify();

	// The value is imported into the live object rather than into scratch memory first: FProperty has no
	// generic "validate without writing" path, and the snapshot above makes the write reversible anyway.
	FString ImportError;
	if (!VFXForgeNiagaraPropertyCodec::ImportValue(*Property, ValueField, Renderer, ImportError))
	{
		Snapshot->CopyTo(Renderer);
		if (!bDeferCompilation)
		{
			Transaction.Cancel();
		}
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), ImportError);
		return false;
	}

	const bool bValueUnchanged = Snapshot->MatchesContainer(Renderer);

	// Keep what was asked for, so the post-compile readback can tell an adjusted value from a kept one.
	TSharedRef<FPropertyValueBuffer> Intended = MakeShared<FPropertyValueBuffer>(*Property);
	Intended->CopyFrom(Renderer);

	// bIsEnabled carries side effects beyond the field. SetIsEnabled is the engine's own setter, so it runs
	// alongside the field write rather than instead of it; the field already holds the new value, which
	// makes the call idempotent with respect to the property itself.
	const bool bIsEnabledProperty = Report.Name == EnabledPropertyName;
	if (bIsEnabledProperty)
	{
		Renderer->SetIsEnabled(Renderer->GetIsEnabled());
	}

	FString AutoSyncedCutoutMode;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
	if (SpriteForCutoutSync)
	{
		if (Report.Name.Equals(TEXT("CutoutTexture"), ESearchCase::IgnoreCase))
		{
			if (SpriteForCutoutSync->CutoutTexture != nullptr && SpriteForCutoutSync->CutoutMode != ENiagaraSpriteCutoutMode::Texture)
			{
				SpriteForCutoutSync->CutoutMode = ENiagaraSpriteCutoutMode::Texture;
				AutoSyncedCutoutMode = TEXT("Texture");
			}
			else if (SpriteForCutoutSync->CutoutTexture == nullptr && SpriteForCutoutSync->CutoutMode == ENiagaraSpriteCutoutMode::Texture)
			{
				SpriteForCutoutSync->CutoutMode = ENiagaraSpriteCutoutMode::None;
				AutoSyncedCutoutMode = TEXT("None");
			}
		}
		else if (Report.Name.Equals(TEXT("CutoutMode"), ESearchCase::IgnoreCase))
		{
			if (SpriteForCutoutSync->CutoutMode == ENiagaraSpriteCutoutMode::Custom && SpriteForCutoutSync->CutoutCustomVertices.IsEmpty())
			{
				SpriteForCutoutSync->SyncCutoutCustomVerticesToBoundingMode(/*bPreserveExistingVerts=*/false);
				AutoSyncedCutoutMode = TEXT("CustomInitialized");
			}
		}
		else if (Report.Name.Equals(TEXT("BoundingMode"), ESearchCase::IgnoreCase) && SpriteForCutoutSync->CutoutMode == ENiagaraSpriteCutoutMode::Custom)
		{
			SpriteForCutoutSync->SyncCutoutCustomVerticesToBoundingMode(/*bPreserveExistingVerts=*/true);
		}
	}
#endif

	FPropertyChangedEvent ChangeEvent(Property, EPropertyChangeType::ValueSet);
	Renderer->PostEditChangeProperty(ChangeEvent);

	if (UNiagaraSpriteRendererProperties* SpriteAfterEdit = Cast<UNiagaraSpriteRendererProperties>(Renderer))
	{
		if (Report.Name.Contains(TEXT("Cutout"), ESearchCase::IgnoreCase)
			|| Report.Name.Equals(TEXT("BoundingMode"), ESearchCase::IgnoreCase)
			|| Report.Name.Equals(TEXT("SubImageSize"), ESearchCase::IgnoreCase)
			|| Report.Name.Equals(TEXT("AlphaThreshold"), ESearchCase::IgnoreCase))
		{
			SpriteAfterEdit->CacheDerivedData();
		}
	}

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraRendererProperties> WeakRenderer(Renderer);
		const FString PropNameCopy = Report.Name;
		if (OutRevertAction)
		{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
			*OutRevertAction = [WeakRenderer, Property, Snapshot, bIsEnabledProperty, PrevSpriteCutoutMode, PrevSpriteCutoutCustomVerts]()
#else
			*OutRevertAction = [WeakRenderer, Property, Snapshot, bIsEnabledProperty]()
#endif
			{
				if (UNiagaraRendererProperties* LiveRend = WeakRenderer.Get())
				{
					Snapshot->CopyTo(LiveRend);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
					if (UNiagaraSpriteRendererProperties* LiveSprite = Cast<UNiagaraSpriteRendererProperties>(LiveRend))
					{
						LiveSprite->CutoutMode = PrevSpriteCutoutMode;
						LiveSprite->CutoutCustomVertices = PrevSpriteCutoutCustomVerts;
						LiveSprite->CacheDerivedData();
					}
#endif
					if (bIsEnabledProperty)
					{
						LiveRend->SetIsEnabled(LiveRend->GetIsEnabled());
					}
					FPropertyChangedEvent RevertEvent(Property, EPropertyChangeType::ValueSet);
					LiveRend->PostEditChangeProperty(RevertEvent);
				}
			};
		}
		*OutPostCompileVerify = [WeakRenderer, Property, Intended, PropNameCopy](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraRendererProperties* LiveRend = WeakRenderer.Get();
			if (!LiveRend || !Intended->MatchesContainer(LiveRend))
			{
				const FString ActualText = LiveRend ? DescribeJson(ExportOrNull(*Property, LiveRend)) : FString();
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(
					TEXT("Renderer property %s did not retain its value after batch compilation (now holds %s)."),
					*PropNameCopy,
					ActualText.IsEmpty() ? TEXT("a different value") : *ActualText);
				return false;
			}
			return true;
		};

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
		OutResult->SetStringField(TEXT("emitter_name"), EmitterDisplayName);
		OutResult->SetStringField(TEXT("unique_emitter_name"), EmitterUniqueName);
		OutResult->SetNumberField(TEXT("renderer_index"), RendererIndex);
		OutResult->SetStringField(TEXT("renderer_class"), Renderer->GetClass()->GetName());
		OutResult->SetStringField(TEXT("property_name"), Report.Name);
		OutResult->SetStringField(TEXT("property_type"), Report.TypeName);
		OutResult->SetStringField(TEXT("cpp_type"), Property->GetCPPType());
		OutResult->SetField(TEXT("previous_value"), PreviousJson);
		OutResult->SetField(TEXT("applied_value"), ExportOrNull(*Property, Renderer));
		OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
		if (!AutoSyncedCutoutMode.IsEmpty())
		{
			OutResult->SetStringField(TEXT("auto_synced_cutout_mode"), AutoSyncedCutoutMode);
		}
		return true;
	}

	// Restores the snapshot and abandons the transaction. Used by every failure path below.
	auto RollBack = [&]()
	{
		Snapshot->CopyTo(Renderer);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
		if (SpriteForCutoutSync)
		{
			SpriteForCutoutSync->CutoutMode = PrevSpriteCutoutMode;
			SpriteForCutoutSync->CutoutCustomVertices = PrevSpriteCutoutCustomVerts;
			SpriteForCutoutSync->CacheDerivedData();
		}
#endif
		if (bIsEnabledProperty)
		{
			Renderer->SetIsEnabled(Renderer->GetIsEnabled());
		}
		FPropertyChangedEvent RevertEvent(Property, EPropertyChangeType::ValueSet);
		Renderer->PostEditChangeProperty(RevertEvent);
		Transaction.Cancel();
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	// Renderer properties are not script inputs, but several of them feed compiled data - which attributes
	// the emitter must write, which bindings resolve - so the system is recompiled and the result checked,
	// rather than assuming a renderer edit can never break a compile.
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	if (System->HasOutstandingCompilationRequests())
	{
		RollBack();
		OutResult = RPError(
			TEXT("COMPILE_PENDING"),
			TEXT("Niagara compilation did not complete after the edit; the previous state was restored."));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("pending"));
		return false;
	}

	FString CompileErrorDetail;
	bool bCompileFailed = ScriptCompileFailed(System->GetSystemSpawnScript(), CompileErrorDetail)
		|| ScriptCompileFailed(System->GetSystemUpdateScript(), CompileErrorDetail);
	if (EmitterData)
	{
		TArray<UNiagaraScript*> EmitterScripts;
		EmitterData->GetScripts(EmitterScripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
		for (const UNiagaraScript* Script : EmitterScripts)
		{
			bCompileFailed = bCompileFailed || ScriptCompileFailed(Script, CompileErrorDetail);
		}
	}
	if (bCompileFailed)
	{
		RollBack();
		OutResult = RPError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(
				TEXT("Niagara compilation reported an error after the edit (%s); the previous state was ")
				TEXT("restored."),
				*CompileErrorDetail));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("compile_errors"));
		return false;
	}

	// Read the value back and compare against what was asked for. PostEditChangeProperty is allowed to
	// adjust or reset a property - a source-mode change rewrites bindings, a validation clamp rewrites a
	// number - and reporting success for a value the renderer quietly replaced would misdescribe the asset.
	if (!Intended->MatchesContainer(Renderer))
	{
		const FString ActualText = DescribeJson(ExportOrNull(*Property, Renderer));
		RollBack();
		OutResult = RPError(
			TEXT("VALUE_NOT_PERSISTED"),
			FString::Printf(
				TEXT("Property %s did not keep the value it was set to (it now holds %s), so the edit would ")
				TEXT("not mean what was asked; the previous state was restored."),
				*Report.Name,
				ActualText.IsEmpty() ? TEXT("a different value") : *ActualText));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		TArray<UPackage*> ToSave;
		ToSave.Add(Package);
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			RollBack();
			OutResult = RPError(
				TEXT("SAVE_FAILED"),
				TEXT("Saving the Niagara System package failed; the previous state was restored."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), EmitterDisplayName);
	OutResult->SetStringField(TEXT("unique_emitter_name"), EmitterUniqueName);
	OutResult->SetNumberField(TEXT("renderer_index"), RendererIndex);
	OutResult->SetStringField(TEXT("renderer_class"), Renderer->GetClass()->GetName());
	OutResult->SetStringField(TEXT("property_name"), Report.Name);
	OutResult->SetStringField(TEXT("property_type"), Report.TypeName);
	OutResult->SetStringField(TEXT("cpp_type"), Property->GetCPPType());
	OutResult->SetField(TEXT("previous_value"), PreviousJson);
	OutResult->SetField(TEXT("applied_value"), ExportOrNull(*Property, Renderer));
	OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	if (!AutoSyncedCutoutMode.IsEmpty())
	{
		OutResult->SetStringField(TEXT("auto_synced_cutout_mode"), AutoSyncedCutoutMode);
	}
	return true;
}

namespace
{
const FName RibbonLinkOrderPropertyName(TEXT("RibbonLinkOrderBinding"));
const FString ParticlePrefix(TEXT("Particles."));

bool IsRecognizedExecutableStatus(const ENiagaraScriptCompileStatus Status)
{
	return Status == ENiagaraScriptCompileStatus::NCS_UpToDate
		|| Status == ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings
		|| Status == ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings;
}

FString CompileStatusText(const ENiagaraScriptCompileStatus Status)
{
	if (const UEnum* Enum = StaticEnum<ENiagaraScriptCompileStatus>())
	{
		return Enum->GetNameStringByValue(static_cast<int64>(Status));
	}
	return TEXT("Unknown");
}

FString BindingSourceText(const ENiagaraBindingSource Source)
{
	if (const UEnum* Enum = StaticEnum<ENiagaraBindingSource>())
	{
		return Enum->GetNameStringByValue(static_cast<int64>(Source));
	}
	return TEXT("Unknown");
}

/** Dataset key used by the ribbon float accessor. Particles. and StackContext. prefixes are stripped. */
FString DatasetKeyOf(const FNiagaraVariableBase& Variable)
{
	return FNiagaraConstants::GetAttributeAsParticleDataSetKey(Variable).GetName().ToString();
}

/**
 * Compiled particle attributes are dataset names. An unqualified name is a particle key.
 * A Particles. or StackContext. name is reduced to that same key. Any other namespace is not a candidate.
 */
bool TryParticleDatasetKey(const FNiagaraVariableBase& Variable, FString& OutDatasetName, FString& OutCanonicalName)
{
	const FString Raw = Variable.GetName().ToString();
	if (Raw.StartsWith(TEXT("Emitter."))
		|| Raw.StartsWith(TEXT("User."))
		|| Raw.StartsWith(TEXT("System."))
		|| Raw.StartsWith(TEXT("Engine."))
		|| Raw.StartsWith(TEXT("NPC.")))
	{
		return false;
	}
	if (Raw.Contains(TEXT("."))
		&& !Raw.StartsWith(ParticlePrefix)
		&& !Raw.StartsWith(TEXT("StackContext.")))
	{
		return false;
	}

	OutDatasetName = DatasetKeyOf(Variable);
	if (OutDatasetName.IsEmpty() || OutDatasetName.Contains(TEXT(".")))
	{
		return false;
	}
	if (Raw.Contains(TEXT(".")) && Raw != ParticlePrefix + OutDatasetName && !Raw.StartsWith(TEXT("StackContext.")))
	{
		return false;
	}
	OutCanonicalName = ParticlePrefix + OutDatasetName;
	return true;
}

struct FLinkCandidate
{
	FString CanonicalName;
	FString DatasetName;
	FString TypeName;
	FNiagaraTypeDefinition Type;
};

struct FLinkAttributeIndex
{
	TArray<FLinkCandidate> FloatCandidates;
	TArray<FString> AmbiguousDatasetNames;
	TMap<FString, TArray<FNiagaraTypeDefinition>> TypesByDataset;
};

bool BuildLinkAttributeIndex(
	const FVersionedNiagaraEmitterData& Data,
	FLinkAttributeIndex& OutIndex,
	FString& OutError)
{
	OutIndex = FLinkAttributeIndex();
	const bool bGpu = Data.SimTarget == ENiagaraSimTarget::GPUComputeSim;
	if (bGpu)
	{
		const UNiagaraScript* GpuScript = Data.GetGPUComputeScript();
		if (!GpuScript)
		{
			OutError = TEXT("The GPU compute script is missing, so compiled particle attributes cannot be read.");
			return false;
		}
		if (!IsRecognizedExecutableStatus(GpuScript->GetLastCompileStatus())
			|| !GpuScript->GetVMExecutableData().IsValid())
		{
			OutError = FString::Printf(
				TEXT("GPU executable data is not a recognized final compile (%s)."),
				*CompileStatusText(GpuScript->GetLastCompileStatus()));
			return false;
		}
	}
	else
	{
		const UNiagaraScript* Spawn = Data.SpawnScriptProps.Script;
		const UNiagaraScript* Update = Data.UpdateScriptProps.Script;
		if (!Spawn || !Update)
		{
			OutError = TEXT("Particle spawn or update script is missing, so compiled particle attributes cannot be read.");
			return false;
		}
		if (!IsRecognizedExecutableStatus(Spawn->GetLastCompileStatus())
			|| !Spawn->GetVMExecutableData().IsValid())
		{
			OutError = FString::Printf(
				TEXT("Particle spawn executable data is not a recognized final compile (%s)."),
				*CompileStatusText(Spawn->GetLastCompileStatus()));
			return false;
		}
		if (!IsRecognizedExecutableStatus(Update->GetLastCompileStatus())
			|| !Update->GetVMExecutableData().IsValid())
		{
			OutError = FString::Printf(
				TEXT("Particle update executable data is not a recognized final compile (%s)."),
				*CompileStatusText(Update->GetLastCompileStatus()));
			return false;
		}
	}

	// GatherCompiledParticleAttributes dereferences these scripts. The checks above are the guard.
	TArray<FNiagaraVariableBase> Compiled;
	Data.GatherCompiledParticleAttributes(Compiled);
	for (const FNiagaraVariableBase& Variable : Compiled)
	{
		FString DatasetName;
		FString CanonicalName;
		if (!TryParticleDatasetKey(Variable, DatasetName, CanonicalName))
		{
			continue;
		}
		TArray<FNiagaraTypeDefinition>& Types = OutIndex.TypesByDataset.FindOrAdd(DatasetName);
		if (!Types.Contains(Variable.GetType()))
		{
			Types.Add(Variable.GetType());
		}
	}

	for (const TPair<FString, TArray<FNiagaraTypeDefinition>>& Pair : OutIndex.TypesByDataset)
	{
		if (Pair.Value.Num() != 1)
		{
			OutIndex.AmbiguousDatasetNames.Add(Pair.Key);
			continue;
		}
		if (Pair.Value[0] != FNiagaraTypeDefinition::GetFloatDef())
		{
			continue;
		}
		FLinkCandidate& Candidate = OutIndex.FloatCandidates.AddDefaulted_GetRef();
		Candidate.DatasetName = Pair.Key;
		Candidate.CanonicalName = ParticlePrefix + Pair.Key;
		Candidate.Type = Pair.Value[0];
		Candidate.TypeName = Pair.Value[0].GetName();
	}
	OutIndex.AmbiguousDatasetNames.Sort();
	OutIndex.FloatCandidates.Sort([](const FLinkCandidate& A, const FLinkCandidate& B)
	{
		return A.CanonicalName < B.CanonicalName;
	});
	return true;
}

bool RequireRibbonLinkProperty(
	UNiagaraRendererProperties& Renderer,
	UNiagaraRibbonRendererProperties*& OutRibbon,
	FStructProperty*& OutProperty,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutRibbon = Cast<UNiagaraRibbonRendererProperties>(&Renderer);
	if (!OutRibbon)
	{
		OutResult = RPError(
			TEXT("NOT_RIBBON"),
			FString::Printf(
				TEXT("Renderer class %s is not a ribbon renderer. RibbonLinkOrderBinding is only valid on NiagaraRibbonRendererProperties."),
				*Renderer.GetClass()->GetName()));
		return false;
	}
	FProperty* Property = OutRibbon->GetClass()->FindPropertyByName(RibbonLinkOrderPropertyName);
	OutProperty = CastField<FStructProperty>(Property);
	if (!OutProperty
		|| OutProperty->GetFName() != RibbonLinkOrderPropertyName
		|| OutProperty->Struct != FNiagaraVariableAttributeBinding::StaticStruct())
	{
		OutResult = RPError(
			TEXT("PROPERTY_MISMATCH"),
			TEXT("RibbonLinkOrderBinding is not the expected FNiagaraVariableAttributeBinding property."));
		return false;
	}
	return true;
}

bool ResolveRibbonLinkTarget(
	const TSharedPtr<FJsonObject>& Input,
	FRendererEmitterTarget& OutTarget,
	int32& OutRendererIndex,
	UNiagaraRibbonRendererProperties*& OutRibbon,
	FStructProperty*& OutProperty,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!ResolveRendererEmitter(Input, OutTarget, OutResult)
		|| !ReadRequiredIndex(Input, TEXT("renderer_index"), OutRendererIndex, OutResult))
	{
		return false;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = OutTarget.Data->GetRenderers();
	if (!Renderers.IsValidIndex(OutRendererIndex) || !Renderers[OutRendererIndex])
	{
		OutResult = RPError(
			TEXT("RENDERER_NOT_FOUND"),
			FString::Printf(TEXT("Emitter %s has no renderer at index %d."), *OutTarget.DisplayName, OutRendererIndex));
		return false;
	}
	return RequireRibbonLinkProperty(*Renderers[OutRendererIndex], OutRibbon, OutProperty, OutResult);
}

void WriteBindingObject(
	const FNiagaraVariableAttributeBinding& Binding,
	const bool bDatasetMember,
	TSharedRef<FJsonObject> Object)
{
	Object->SetStringField(TEXT("canonical_name"), Binding.GetParamMapBindableVariable().GetName().ToString());
	Object->SetStringField(TEXT("dataset_name"), Binding.GetDataSetBindableVariable().GetName().ToString());
	Object->SetStringField(TEXT("type"), Binding.GetType().GetName());
	Object->SetStringField(TEXT("source_mode"), BindingSourceText(Binding.GetBindingSourceMode()));
	Object->SetBoolField(TEXT("dataset_member"), bDatasetMember);
	Object->SetBoolField(TEXT("exists_on_source"), Binding.DoesBindingExistOnSource());
}

bool BindingDatasetMember(const FNiagaraVariableAttributeBinding& Binding, const FLinkAttributeIndex& Index)
{
	const FString DatasetName = Binding.GetDataSetBindableVariable().GetName().ToString();
	const TArray<FNiagaraTypeDefinition>* Types = Index.TypesByDataset.Find(DatasetName);
	return Binding.GetType() == FNiagaraTypeDefinition::GetFloatDef()
		&& Types
		&& Types->Num() == 1
		&& (*Types)[0] == FNiagaraTypeDefinition::GetFloatDef();
}

TSharedRef<FJsonObject> BindingResult(
	const FRendererEmitterTarget& Target,
	const UNiagaraRibbonRendererProperties& Ribbon,
	const int32 RendererIndex,
	const FLinkAttributeIndex& Index)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_path"), Target.System->GetPathName());
	Result->SetStringField(TEXT("emitter_name"), Target.DisplayName);
	Result->SetStringField(TEXT("unique_emitter_name"), Target.UniqueName);
	Result->SetNumberField(TEXT("renderer_index"), RendererIndex);
	Result->SetStringField(TEXT("renderer_class"), Ribbon.GetClass()->GetName());
	Result->SetStringField(TEXT("property_name"), RibbonLinkOrderPropertyName.ToString());

	TSharedRef<FJsonObject> Binding = MakeShared<FJsonObject>();
	WriteBindingObject(Ribbon.RibbonLinkOrderBinding, BindingDatasetMember(Ribbon.RibbonLinkOrderBinding, Index), Binding);
	Result->SetObjectField(TEXT("binding"), Binding);

	TArray<TSharedPtr<FJsonValue>> Candidates;
	for (const FLinkCandidate& Candidate : Index.FloatCandidates)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("attribute_name"), Candidate.CanonicalName);
		Entry->SetStringField(TEXT("dataset_name"), Candidate.DatasetName);
		Entry->SetStringField(TEXT("type"), Candidate.TypeName);
		Candidates.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Result->SetArrayField(TEXT("candidates"), Candidates);

	TArray<TSharedPtr<FJsonValue>> Ambiguous;
	for (const FString& Name : Index.AmbiguousDatasetNames)
	{
		Ambiguous.Add(MakeShared<FJsonValueString>(Name));
	}
	Result->SetArrayField(TEXT("ambiguous_dataset_names"), Ambiguous);
	Result->SetBoolField(
		TEXT("dataset_membership_is_renderer_output"),
		false);
	return Result;
}

bool ReadParticlesAttributeName(const TSharedPtr<FJsonObject>& Input, FString& OutCanonical, FString& OutDataset, TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonValue> Field = Input->TryGetField(TEXT("attribute_name"));
	if (!Field.IsValid() || Field->Type != EJson::String)
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("attribute_name is required and must be a JSON string."));
		return false;
	}
	OutCanonical = Field->AsString();
	if (OutCanonical.IsEmpty() || !OutCanonical.StartsWith(ParticlePrefix, ESearchCase::CaseSensitive))
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_NOT_PARTICLE"),
			TEXT("attribute_name must be a non-empty Particles.<Name> string. Emitter, User, System, and unqualified names are refused."));
		return false;
	}
	OutDataset = OutCanonical.Mid(ParticlePrefix.Len());
	if (OutDataset.IsEmpty() || OutDataset.Contains(TEXT(".")))
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_NOT_PARTICLE"),
			TEXT("attribute_name must be Particles.<Name> with a single dataset token and no further namespace."));
		return false;
	}
	const FNiagaraVariableBase Probe(FNiagaraTypeDefinition::GetFloatDef(), FName(*OutCanonical));
	if (DatasetKeyOf(Probe) != OutDataset)
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_NOT_PARTICLE"),
			TEXT("attribute_name does not reduce to the expected particle dataset key."));
		return false;
	}
	return true;
}
} // namespace

bool FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara renderer reads must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FRendererEmitterTarget Target;
	int32 RendererIndex = INDEX_NONE;
	UNiagaraRibbonRendererProperties* Ribbon = nullptr;
	FStructProperty* Property = nullptr;
	if (!ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult))
	{
		return false;
	}

	if (Target.System->HasOutstandingCompilationRequests(false)
		|| Target.System->HasOutstandingCompilationRequests(true))
	{
		OutResult = RPError(
			TEXT("COMPILE_PENDING"),
			TEXT("A Niagara compile is still outstanding, so ribbon link-order candidates are not reported."));
		return false;
	}

	FLinkAttributeIndex Index;
	FString CompiledError;
	if (!BuildLinkAttributeIndex(*Target.Data, Index, CompiledError))
	{
		OutResult = RPError(TEXT("COMPILED_DATA_INCOMPLETE"), CompiledError);
		return false;
	}
	OutResult = BindingResult(Target, *Ribbon, RendererIndex, Index);
	return true;
}

bool FVFXForgeNiagaraRendererOperations::SetRibbonLinkOrderBinding(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara renderer edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = RPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	bool bSaveAsset = false;
	FString CanonicalName;
	FString DatasetName;
	if (!ReadRequiredSaveFlag(Input, bSaveAsset, OutResult)
		|| !ReadParticlesAttributeName(Input, CanonicalName, DatasetName, OutResult))
	{
		return false;
	}

	FRendererEmitterTarget Target;
	int32 RendererIndex = INDEX_NONE;
	UNiagaraRibbonRendererProperties* Ribbon = nullptr;
	FStructProperty* Property = nullptr;
	if (!ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult))
	{
		return false;
	}

	Target.System->EnsureFullyLoaded();
	if (!ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult))
	{
		return false;
	}

	FString CompileDetail;
	bool bPending = false;
	if (!CompileRendererMutation(Target, CompileDetail, bPending))
	{
		OutResult = RPError(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("NIAGARA_COMPILE_ERROR"),
			bPending
				? TEXT("A Niagara compile is still outstanding, so the link-order binding was not changed.")
				: FString::Printf(TEXT("Preflight compile failed (%s). The link-order binding was not changed."), *CompileDetail));
		return false;
	}
	if (!ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult))
	{
		return false;
	}

	FLinkAttributeIndex Index;
	FString CompiledError;
	if (!BuildLinkAttributeIndex(*Target.Data, Index, CompiledError))
	{
		OutResult = RPError(TEXT("COMPILED_DATA_INCOMPLETE"), CompiledError);
		return false;
	}

	const TArray<FNiagaraTypeDefinition>* Types = Index.TypesByDataset.Find(DatasetName);
	if (!Types || Types->Num() == 0)
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_ABSENT"),
			FString::Printf(TEXT("%s is not in the emitter compiled particle attributes."), *CanonicalName));
		return false;
	}
	if (Types->Num() != 1)
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_AMBIGUOUS"),
			FString::Printf(TEXT("%s matches more than one compiled type. The binding was not changed."), *CanonicalName));
		return false;
	}
	if ((*Types)[0] != FNiagaraTypeDefinition::GetFloatDef())
	{
		OutResult = RPError(
			TEXT("ATTRIBUTE_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("%s is compiled as %s. RibbonLinkOrderBinding requires NiagaraFloat."),
				*CanonicalName, *(*Types)[0].GetName()));
		return false;
	}

	const FNiagaraVariableAttributeBinding Snapshot = Ribbon->RibbonLinkOrderBinding;
	const bool bPackageWasDirty = Target.Package->IsDirty();
	const FVersionedNiagaraEmitterBase VersionedEmitter = Ribbon->GetOuterEmitterBase();
	if (!VersionedEmitter.IsValid())
	{
		OutResult = RPError(TEXT("EMITTER_NOT_FOUND"), TEXT("The ribbon renderer has no versioned emitter base."));
		return false;
	}
	// Ribbon has no SourceMode property. PostLoadBindings caches this binding as Particles.
	const ENiagaraRendererSourceDataMode SourceMode = ENiagaraRendererSourceDataMode::Particles;

	FScopedTransaction Transaction(LOCTEXT("SetRibbonLinkOrderBinding", "Set Ribbon Link Order Binding"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Ribbon->Modify();
	Ribbon->PreEditChange(Property);
	Ribbon->RibbonLinkOrderBinding.SetValue(FName(*CanonicalName), VersionedEmitter, SourceMode);
	FPropertyChangedEvent ChangeEvent(Property, EPropertyChangeType::ValueSet);
	Ribbon->PostEditChangeProperty(ChangeEvent);

	auto Restore = [&]() -> bool
	{
		if (!ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult) || !Ribbon || !Property)
		{
			Transaction.Cancel();
			return false;
		}
		Ribbon->PreEditChange(Property);
		Ribbon->RibbonLinkOrderBinding = Snapshot;
		FPropertyChangedEvent RevertEvent(Property, EPropertyChangeType::ValueSet);
		Ribbon->PostEditChangeProperty(RevertEvent);
		Transaction.Cancel();

		Target.System->RequestCompile(false, nullptr, nullptr);
		Target.System->WaitForCompilationComplete(false, false);
		if (Target.System->HasOutstandingCompilationRequests(false)
			|| Target.System->HasOutstandingCompilationRequests(true)
			|| !ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult)
			|| !Ribbon
			|| !Property
			|| !Property->Identical(&Ribbon->RibbonLinkOrderBinding, &Snapshot, 0))
		{
			return false;
		}

		// The restored compile can dirty the package. Put the baseline back only after that finishes.
		if (!Target.Package)
		{
			return false;
		}
		Target.Package->SetDirtyFlag(bPackageWasDirty);
		return Target.Package->IsDirty() == bPackageWasDirty;
	};

	auto FailAndRestore = [&](const FString& Code, const FString& Cause) -> bool
	{
		const bool bRestored = Restore();
		OutResult = RPError(
			bRestored ? Code : TEXT("ROLLBACK_FAILED"),
			bRestored
				? Cause + TEXT(" The previous RibbonLinkOrderBinding was restored.")
				: Cause + TEXT(" Rollback did not verify the previous binding or dirty baseline."));
		return false;
	};

	bPending = false;
	if (!CompileRendererMutation(Target, CompileDetail, bPending)
		|| !ResolveRibbonLinkTarget(Input, Target, RendererIndex, Ribbon, Property, OutResult))
	{
		return FailAndRestore(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("NIAGARA_COMPILE_ERROR"),
			TEXT("The compile after SetValue failed."));
	}

	FLinkAttributeIndex FreshIndex;
	if (!BuildLinkAttributeIndex(*Target.Data, FreshIndex, CompiledError))
	{
		return FailAndRestore(
			TEXT("COMPILED_DATA_INCOMPLETE"),
			TEXT("Compiled particle attributes could not be reread after the binding write."));
	}

	const FNiagaraVariableAttributeBinding& Fresh = Ribbon->RibbonLinkOrderBinding;
	// SetValue strips a Particles. name when the source mode is Particles and stores ImplicitFromSource.
	// ExplicitParticles is the branch for a particle name whose source mode is not Particles.
	const bool bRetained =
		Fresh.GetParamMapBindableVariable().GetName().ToString() == CanonicalName
		&& Fresh.GetDataSetBindableVariable().GetName().ToString() == DatasetName
		&& Fresh.GetType() == FNiagaraTypeDefinition::GetFloatDef()
		&& Fresh.GetBindingSourceMode() == ENiagaraBindingSource::ImplicitFromSource
		&& Fresh.IsParticleBinding()
		&& BindingDatasetMember(Fresh, FreshIndex);
	if (!bRetained)
	{
		return FailAndRestore(
			TEXT("VALUE_NOT_PERSISTED"),
			FString::Printf(
				TEXT("After compile the binding was source=%s canonical=%s dataset=%s type=%s cached_particle=%s."),
				*BindingSourceText(Fresh.GetBindingSourceMode()),
				*Fresh.GetParamMapBindableVariable().GetName().ToString(),
				*Fresh.GetDataSetBindableVariable().GetName().ToString(),
				*Fresh.GetType().GetName(),
				Fresh.IsParticleBinding() ? TEXT("true") : TEXT("false")));
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = SaveRendererMutation(Target);
		if (!bSaved)
		{
			return FailAndRestore(TEXT("SAVE_FAILED"), TEXT("Saving failed."));
		}
	}

	OutResult = BindingResult(Target, *Ribbon, RendererIndex, FreshIndex);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Target.Package->IsDirty());
	return true;
}

namespace
{
bool ResolveLight(const TSharedPtr<FJsonObject>& Input, FRendererEmitterTarget& Target, int32& Index,
	UNiagaraLightRendererProperties*& Light, TSharedPtr<FJsonObject>& Out)
{
	if (!ResolveRendererEmitter(Input, Target, Out) || !ReadRequiredIndex(Input, TEXT("renderer_index"), Index, Out)) return false;
	const auto& Renderers = Target.Data->GetRenderers();
	Light = Renderers.IsValidIndex(Index) ? Cast<UNiagaraLightRendererProperties>(Renderers[Index]) : nullptr;
	if (!Light) { Out = RPError(TEXT("LIGHT_RENDERER_REQUIRED"), TEXT("Exact index must identify a Light renderer.")); return false; }
	if (Target.Data->SimTarget != ENiagaraSimTarget::CPUSim || Light->GetCurrentSourceMode() != ENiagaraRendererSourceDataMode::Particles)
	{ Out = RPError(TEXT("LIGHT_SOURCE_UNSUPPORTED"), TEXT("This binding tool supports stateful CPU particle Light renderers only.")); return false; }
	return true;
}

FNiagaraVariableAttributeBinding* LightBinding(UNiagaraLightRendererProperties& Light, const FString& Name)
{
	if (Name == TEXT("ColorBinding")) return &Light.ColorBinding;
	if (Name == TEXT("RadiusBinding")) return &Light.RadiusBinding;
	if (Name == TEXT("LightExponentBinding")) return &Light.LightExponentBinding;
	return nullptr;
}
}

bool FVFXForgeNiagaraRendererOperations::GetLightRendererBindings(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread() || !Input.IsValid()) { Out = RPError(TEXT("INVALID_CONTEXT"), TEXT("Game thread and input required.")); return false; }
	FRendererEmitterTarget Target; int32 Index; UNiagaraLightRendererProperties* Light = nullptr;
	if (!ResolveLight(Input, Target, Index, Light, Out)) return false;
	if (Target.System->HasOutstandingCompilationRequests(false) || Target.System->HasOutstandingCompilationRequests(true))
	{ Out = RPError(TEXT("COMPILE_PENDING"), TEXT("Complete compilation before reading compiled candidates.")); return false; }
	FLinkAttributeIndex Attributes; FString Error;
	if (!BuildLinkAttributeIndex(*Target.Data, Attributes, Error)) { Out = RPError(TEXT("COMPILED_DATA_INCOMPLETE"), Error); return false; }
	Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), Target.System->GetPathName()); Out->SetNumberField(TEXT("renderer_index"), Index);
	TArray<TSharedPtr<FJsonValue>> Bindings;
	for (const TCHAR* Name : { TEXT("ColorBinding"), TEXT("RadiusBinding"), TEXT("LightExponentBinding") })
	{
		const auto& Binding = *LightBinding(*Light, Name);
		const auto* Types = Attributes.TypesByDataset.Find(Binding.GetDataSetBindableVariable().GetName().ToString());
		const bool Member = Types && Types->Num() == 1 && (*Types)[0] == Binding.GetType();
		auto Row = MakeShared<FJsonObject>(); WriteBindingObject(Binding, Member, Row);
		Row->SetStringField(TEXT("binding_name"), Name);
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (const auto& Pair : Attributes.TypesByDataset)
			if (Pair.Value.Num() == 1 && Pair.Value[0] == Binding.GetType()) Candidates.Add(MakeShared<FJsonValueString>(TEXT("Particles.") + Pair.Key));
		Row->SetArrayField(TEXT("candidates"), Candidates); Bindings.Add(MakeShared<FJsonValueObject>(Row));
	}
	Out->SetArrayField(TEXT("bindings"), Bindings);
	Out->SetNumberField(TEXT("RadiusScale"), Light->RadiusScale);
	Out->SetBoolField(TEXT("bUseInverseSquaredFalloff"), Light->bUseInverseSquaredFalloff);
	Out->SetStringField(TEXT("intensity_semantics"), TEXT("Runtime color RGB times Color.A when bAlphaScalesBrightness, plus ColorAdd; no IntensityBinding. Exponent ignored when inverse squared falloff is enabled."));
	return true;
}

bool FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread() || !Input.IsValid()) { Out = RPError(TEXT("INVALID_CONTEXT"), TEXT("Game thread and input required.")); return false; }
	bool Save = false; FString Name, Canonical, Dataset;
	if (!ReadRequiredSaveFlag(Input, Save, Out) || !ReadParticlesAttributeName(Input, Canonical, Dataset, Out)) return false;
	Input->TryGetStringField(TEXT("binding_name"), Name);
	FRendererEmitterTarget Target; int32 Index; UNiagaraLightRendererProperties* Light = nullptr;
	if (!ResolveLight(Input, Target, Index, Light, Out) || !VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*Target.System, Out)) return false;
	auto* Binding = LightBinding(*Light, Name);
	if (!Binding) { Out = RPError(TEXT("BINDING_NOT_SUPPORTED"), TEXT("Only ColorBinding, RadiusBinding, LightExponentBinding are supported; no IntensityBinding exists.")); return false; }
	FLinkAttributeIndex Attributes; FString Error;
	if (Target.System->HasOutstandingCompilationRequests(false) || Target.System->HasOutstandingCompilationRequests(true))
	{ Out = RPError(TEXT("COMPILE_PENDING"), TEXT("Compile before changing bindings.")); return false; }
	if (!BuildLinkAttributeIndex(*Target.Data, Attributes, Error)) { Out = RPError(TEXT("COMPILED_DATA_INCOMPLETE"), Error); return false; }
	const auto* Types = Attributes.TypesByDataset.Find(Dataset);
	if (!Types || Types->Num() != 1 || (*Types)[0] != Binding->GetType())
	{ Out = RPError(TEXT("ATTRIBUTE_TYPE_MISMATCH"), TEXT("Attribute must exist unambiguously in the compiled particle dataset with the binding's exact Niagara type.")); return false; }
	auto* Property = FindFProperty<FStructProperty>(Light->GetClass(), *Name);
	if (!Property || !Light->GetOuterEmitterBase().IsValid()) { Out = RPError(TEXT("BINDING_UNAVAILABLE"), TEXT("Native binding property or versioned emitter unavailable.")); return false; }
	const FNiagaraVariableAttributeBinding Snapshot = *Binding; const bool Dirty = Target.Package->IsDirty();
	FScopedTransaction Transaction(LOCTEXT("LightBinding", "Set Niagara Light Binding"));
	Target.System->Modify(); Target.Emitter->Modify(); Light->Modify(); Light->PreEditChange(Property);
	Binding->SetValue(*Canonical, Light->GetOuterEmitterBase(), ENiagaraRendererSourceDataMode::Particles);
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet); Light->PostEditChangeProperty(Event);
	FString Detail; bool Pending = false;
	const bool Compiled = CompileRendererMutation(Target, Detail, Pending);
	bool Retained = Compiled && ResolveLight(Input, Target, Index, Light, Out);
	Binding = Retained ? LightBinding(*Light, Name) : nullptr;
	Retained = Binding && Binding->GetParamMapBindableVariable().GetName().ToString() == Canonical
		&& Binding->GetDataSetBindableVariable().GetName().ToString() == Dataset && Binding->GetType() == Snapshot.GetType()
		&& Binding->IsParticleBinding() && Binding->GetBindingSourceMode() == ENiagaraBindingSource::ImplicitFromSource;
	const bool Saved = Retained && Save && SaveRendererMutation(Target);
	if (!Retained || (Save && !Saved))
	{
		bool Restored = ResolveLight(Input, Target, Index, Light, Out);
		if (Restored)
		{
			Binding = LightBinding(*Light, Name); Light->PreEditChange(Property); *Binding = Snapshot; Light->PostEditChangeProperty(Event);
			Restored = CompileRendererMutation(Target, Detail, Pending) && ResolveLight(Input, Target, Index, Light, Out)
				&& Property->Identical(LightBinding(*Light, Name), &Snapshot, 0);
			if (Restored) Target.Package->SetDirtyFlag(Dirty);
		}
		Transaction.Cancel(); Out = RPError(Restored ? TEXT("LIGHT_WRITE_FAILED") : TEXT("ROLLBACK_FAILED"), TEXT("Compile/readback/save failed; inspect recovery fields."));
		Out->SetBoolField(TEXT("binding_restored"), Restored); Out->SetBoolField(TEXT("disk_state_unknown"), Save); return false;
	}
	if (!GetLightRendererBindings(Input, Out)) return false;
	Out->SetBoolField(TEXT("saved"), Saved); Out->SetStringField(TEXT("compile_status"), TEXT("compiled")); return true;
}

bool FVFXForgeNiagaraRendererOperations::SetSpriteRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread() || !Input.IsValid()) { Out = RPError(TEXT("INVALID_CONTEXT"), TEXT("Game thread and input required.")); return false; }
	FRendererEmitterTarget Target; int32 Index; FString Name, Canonical, Dataset; bool Save = false;
	if (!ReadRequiredSaveFlag(Input, Save, Out) || !ReadParticlesAttributeName(Input, Canonical, Dataset, Out) || !Input->TryGetStringField(TEXT("binding_name"), Name)) return false;
	if (!ResolveRendererEmitter(Input, Target, Out) || !ReadRequiredIndex(Input, TEXT("renderer_index"), Index, Out)) return false;
	UNiagaraSpriteRendererProperties* Sprite = Target.Data->GetRenderers().IsValidIndex(Index) ? Cast<UNiagaraSpriteRendererProperties>(Target.Data->GetRenderers()[Index]) : nullptr;
	if (!Sprite) { Out = RPError(TEXT("SPRITE_RENDERER_REQUIRED"), TEXT("renderer_index must identify a Sprite renderer.")); return false; }
	static const TSet<FString> Allowed = {TEXT("SpriteFacingBinding"),TEXT("DynamicMaterialBinding"),TEXT("DynamicMaterial1Binding"),TEXT("DynamicMaterial2Binding"),TEXT("DynamicMaterial3Binding")};
	if (!Allowed.Contains(Name)) { Out = RPError(TEXT("BINDING_NOT_SUPPORTED"), TEXT("Only SpriteFacingBinding and DynamicMaterial[0-3]Binding are supported.")); return false; }
	FProperty* Raw = Sprite->GetClass()->FindPropertyByName(*Name); FStructProperty* Property = CastField<FStructProperty>(Raw);
	if (!Property || Property->Struct != FNiagaraVariableAttributeBinding::StaticStruct()) { Out = RPError(TEXT("PROPERTY_MISMATCH"), TEXT("The requested Sprite binding is not an FNiagaraVariableAttributeBinding.")); return false; }
	FLinkAttributeIndex Attributes; FString Error; if (!BuildLinkAttributeIndex(*Target.Data, Attributes, Error)) { Out = RPError(TEXT("COMPILED_DATA_INCOMPLETE"), Error); return false; }
	const TArray<FNiagaraTypeDefinition>* Types = Attributes.TypesByDataset.Find(Dataset);
	const FNiagaraTypeDefinition Expected = Name == TEXT("SpriteFacingBinding") ? FNiagaraTypeDefinition::GetVec3Def() : FNiagaraTypeDefinition::GetVec4Def();
	if (!Types || Types->Num() != 1 || (*Types)[0] != Expected) { Out = RPError(TEXT("ATTRIBUTE_TYPE_MISMATCH"), TEXT("The compiled Particles attribute is absent, ambiguous, or has the wrong type.")); return false; }
	FNiagaraVariableAttributeBinding* Binding = Property->ContainerPtrToValuePtr<FNiagaraVariableAttributeBinding>(Sprite);
	if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*Target.System, Out)) return false;
	if (Target.System->HasOutstandingCompilationRequests(false) || Target.System->HasOutstandingCompilationRequests(true)) { Out = RPError(TEXT("COMPILE_PENDING"), TEXT("Compile before changing bindings.")); return false; }
	FNiagaraVariableAttributeBinding Candidate = *Binding;
	const FVersionedNiagaraEmitterBase VersionedEmitter = Sprite->GetOuterEmitterBase();
	if (!VersionedEmitter.IsValid()) { Out = RPError(TEXT("EMITTER_NOT_FOUND"), TEXT("The Sprite renderer has no versioned emitter base.")); return false; }
	Candidate.SetValue(FName(*Canonical), VersionedEmitter, ENiagaraRendererSourceDataMode::Particles);
	if (Candidate.GetType() != Expected || !Candidate.DoesBindingExistOnSource()) { Out = RPError(TEXT("BINDING_SOURCE_UNAVAILABLE"), TEXT("The typed binding does not exist on its particle source.")); return false; }
	const FNiagaraVariableAttributeBinding Snapshot = *Binding; const bool Dirty = Target.Package->IsDirty();
	FScopedTransaction Transaction(LOCTEXT("SpriteBinding", "Set Niagara Sprite Binding")); Target.System->Modify(); Target.Emitter->Modify(); Sprite->Modify();
	Sprite->PreEditChange(Property); *Binding = Candidate;
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet); Sprite->PostEditChangeProperty(Event);
	FString Detail; bool Pending = false; const bool Compiled = CompileRendererMutation(Target, Detail, Pending);
	FNiagaraVariableAttributeBinding* Fresh = nullptr; if (Compiled) Fresh = Property->ContainerPtrToValuePtr<FNiagaraVariableAttributeBinding>(Sprite);
	const bool Retained = Fresh && Fresh->GetParamMapBindableVariable().GetName().ToString() == Canonical && Fresh->GetDataSetBindableVariable().GetName().ToString() == Dataset && Fresh->GetType() == Expected && Fresh->DoesBindingExistOnSource();
	const bool Saved = Retained && Save && SaveRendererMutation(Target);
	if (!Retained || (Save && !Saved)) { *Binding = Snapshot; CompileRendererMutation(Target, Detail, Pending); Target.Package->SetDirtyFlag(Dirty); Transaction.Cancel(); Out = RPError(TEXT("SPRITE_BINDING_WRITE_FAILED"), TEXT("Binding failed compile/readback/save validation and was restored.")); return false; }
	Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true); Out->SetStringField(TEXT("binding_name"), Name); Out->SetStringField(TEXT("attribute_name"), Canonical); Out->SetStringField(TEXT("type"), Expected.GetName()); Out->SetBoolField(TEXT("saved"), Saved); Out->SetStringField(TEXT("compile_status"), TEXT("compiled")); return true;
}

#undef LOCTEXT_NAMESPACE
