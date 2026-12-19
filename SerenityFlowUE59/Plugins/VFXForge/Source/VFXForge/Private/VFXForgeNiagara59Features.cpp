#include "VFXForgeNiagara59Features.h"
#include "VFXForgeNiagaraModuleTarget.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NiagaraCommon.h"
#include "NiagaraConstants.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraScript.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraTypes.h"
#include "Runtime/Launch/Resources/Version.h"
#include "ScopedTransaction.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "Stateless/NiagaraStatelessEmitterTemplate.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagara59Features"

namespace
{
TSharedRef<FJsonObject> MakeN59Error(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Err = MakeShared<FJsonObject>();
	Err->SetBoolField(TEXT("success"), false);
	Err->SetStringField(TEXT("error_code"), Code);
	Err->SetStringField(TEXT("error_message"), Message);
	return Err;
}

bool ValidateEmitterHandleName(const FString& NameString, FString& OutError)
{
	const FString Trimmed = NameString.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		OutError = TEXT("Emitter name cannot be empty.");
		return false;
	}
	if (Trimmed.Len() >= NAME_SIZE)
	{
		OutError = FString::Printf(TEXT("Emitter name must be shorter than %d characters."), NAME_SIZE);
		return false;
	}

	static const FName ReservedNamespaces[] =
	{
		FNiagaraConstants::ArrayNamespace,
		FName(PARAM_MAP_RAPID_ITERATION_BASE_STR),
		FNiagaraConstants::DataInstanceNamespace,
		FNiagaraConstants::EmitterNamespace,
		FNiagaraConstants::EngineNamespace,
		FNiagaraConstants::InitialNamespace,
		FNiagaraConstants::LocalNamespace,
		FNiagaraConstants::ModuleNamespace,
		FNiagaraConstants::OutputNamespace,
		FNiagaraConstants::OwnerNamespace,
		FNiagaraConstants::ParameterCollectionNamespace,
		FNiagaraConstants::ParticleAttributeNamespace,
		FNiagaraConstants::PreviousNamespace,
		FNiagaraConstants::SharedNamespace,
		FNiagaraConstants::StackContextNamespace,
		FNiagaraConstants::StaticSwitchNamespace,
		FNiagaraConstants::SystemNamespace,
		FNiagaraConstants::TransientNamespace,
		FNiagaraConstants::UserNamespace
	};

	const FName Candidate(*Trimmed);
	const FName Sanitized(*FNiagaraUtilities::SanitizeNameForObjectsAndPackages(Trimmed));
	for (const FName Reserved : ReservedNamespaces)
	{
		if (Candidate == Reserved || Sanitized == Reserved)
		{
			OutError = FString::Printf(TEXT("'%s' is a reserved Niagara parameter namespace and cannot be used as an emitter name."), *Trimmed);
			return false;
		}
	}
	return true;
}

FName MakeUniqueSafeHandleName(UNiagaraSystem& System, const FName BaseName)
{
	TSet<FName> ExistingNames;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		ExistingNames.Add(Handle.GetName());
	}
	FName UniqueName = FNiagaraUtilities::GetUniqueName(BaseName, ExistingNames);
	while (FindObjectFast<UObject>(&System, UniqueName))
	{
		UniqueName.SetNumber(UniqueName.GetNumber() + 1);
	}
	return UniqueName;
}

void RepairOverviewAndNodes(UNiagaraSystem& System)
{
	if (UNiagaraSystemEditorData* SystemEditorData = Cast<UNiagaraSystemEditorData>(System.GetEditorData()))
	{
		SystemEditorData->SynchronizeOverviewGraphWithSystem(System);
	}
}

FString JoinContextErrors(const FNiagaraExternalEditContext& Context)
{
	TArray<FString> Parts;
	for (const FText& Err : Context.Errors)
	{
		Parts.Add(Err.ToString());
	}
	return FString::Join(Parts, TEXT(" | "));
}

FString IssueSeverityToString(const ENiagaraExt_StackIssueSeverity Sev)
{
	switch (Sev)
	{
	case ENiagaraExt_StackIssueSeverity::Error: return TEXT("error");
	case ENiagaraExt_StackIssueSeverity::Warning: return TEXT("warning");
	case ENiagaraExt_StackIssueSeverity::Info: return TEXT("info");
	default: return TEXT("none");
	}
}

TSharedRef<FJsonObject> SerializeStackIssues(const FNiagaraExt_StackIssues& InIssues)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetNumberField(TEXT("num_errors"), InIssues.NumErrors);
	Obj->SetNumberField(TEXT("num_warnings"), InIssues.NumWarnings);
	Obj->SetNumberField(TEXT("num_infos"), InIssues.NumInfos);
	Obj->SetNumberField(TEXT("total_issues"), InIssues.Issues.Num());

	TArray<TSharedPtr<FJsonValue>> Items;
	int32 AutoFixableCount = 0;
	for (const FNiagaraExt_StackIssue& Issue : InIssues.Issues)
	{
		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("issue_id"), Issue.IssueId);
		Row->SetStringField(TEXT("severity"), IssueSeverityToString(Issue.Severity));
		Row->SetStringField(TEXT("short_description"), Issue.ShortDescription);
		Row->SetStringField(TEXT("long_description"), Issue.LongDescription);
		Row->SetStringField(TEXT("stack_display_path"), Issue.StackDisplayPath);
		Row->SetBoolField(TEXT("can_be_dismissed"), Issue.bCanBeDismissed);
		Row->SetBoolField(TEXT("is_dismissed"), Issue.bIsDismissed);
		Row->SetStringField(TEXT("emitter_name"), Issue.Location.EmitterName.IsNone() ? TEXT("") : Issue.Location.EmitterName.ToString());
		Row->SetStringField(TEXT("script_name"), Issue.Location.ScriptName.IsNone() ? TEXT("") : Issue.Location.ScriptName.ToString());
		Row->SetStringField(TEXT("module_name"), Issue.Location.ModuleName.IsNone() ? TEXT("") : Issue.Location.ModuleName.ToString());

		TArray<TSharedPtr<FJsonValue>> FixArr;
		bool bHasProgrammaticFix = false;
		for (const FNiagaraExt_StackIssueFix& Fix : Issue.Fixes)
		{
			const bool bIsProgrammatic = (Fix.Style == ENiagaraExt_StackIssueFixStyle::Fix);
			bHasProgrammaticFix = bHasProgrammaticFix || bIsProgrammatic;
			TSharedRef<FJsonObject> FixObj = MakeShared<FJsonObject>();
			FixObj->SetStringField(TEXT("fix_id"), Fix.FixId);
			FixObj->SetStringField(TEXT("description"), Fix.Description);
			FixObj->SetStringField(TEXT("style"), bIsProgrammatic ? TEXT("fix") : TEXT("link"));
			FixObj->SetBoolField(TEXT("can_apply_programmatically"), bIsProgrammatic);
			FixArr.Add(MakeShared<FJsonValueObject>(FixObj));
		}
		if (bHasProgrammaticFix)
		{
			++AutoFixableCount;
		}
		Row->SetArrayField(TEXT("fixes"), FixArr);
		Items.Add(MakeShared<FJsonValueObject>(Row));
	}
	Obj->SetNumberField(TEXT("auto_fixable_issue_count"), AutoFixableCount);
	Obj->SetArrayField(TEXT("issues"), Items);
	return Obj;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
TSharedPtr<FJsonValue> SerializeStackInputValue59(const FNiagaraExt_StackInputValue& Val)
{
	if (!Val.IsValid())
	{
		return MakeShared<FJsonValueNull>();
	}
	const UScriptStruct* Struct = Val.GetScriptStruct();
	const uint8* Mem = Val.GetMemory();
	if (!Struct || !Mem)
	{
		return MakeShared<FJsonValueNull>();
	}
	if (Struct == FNiagaraFloat::StaticStruct())
	{
		return MakeShared<FJsonValueNumber>(reinterpret_cast<const FNiagaraFloat*>(Mem)->Value);
	}
	if (Struct == FNiagaraInt32::StaticStruct())
	{
		return MakeShared<FJsonValueNumber>(reinterpret_cast<const FNiagaraInt32*>(Mem)->Value);
	}
	if (Struct == FNiagaraBool::StaticStruct())
	{
		return MakeShared<FJsonValueBoolean>(reinterpret_cast<const FNiagaraBool*>(Mem)->GetValue());
	}
	if (Struct == FNiagaraExt_StackInputData_Enum::StaticStruct())
	{
		const auto* E = reinterpret_cast<const FNiagaraExt_StackInputData_Enum*>(Mem);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("mode"), TEXT("enum"));
		Obj->SetStringField(TEXT("enum_name"), E->EnumName.ToString());
		Obj->SetStringField(TEXT("display_name"), E->DisplayName.ToString());
		return MakeShared<FJsonValueObject>(Obj);
	}
	if (Struct == FNiagaraExt_StackInputData_Linked::StaticStruct())
	{
		const auto* L = reinterpret_cast<const FNiagaraExt_StackInputData_Linked*>(Mem);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("mode"), TEXT("linked"));
		Obj->SetStringField(TEXT("parameter_name"), L->LinkedVariable.Name.ToString());
		return MakeShared<FJsonValueObject>(Obj);
	}
	if (Struct == FNiagaraExt_StackInputData_HlslExpression::StaticStruct())
	{
		const auto* H = reinterpret_cast<const FNiagaraExt_StackInputData_HlslExpression*>(Mem);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("mode"), TEXT("hlsl_expression"));
		Obj->SetStringField(TEXT("hlsl_expression"), H->HlslExpression);
		return MakeShared<FJsonValueObject>(Obj);
	}
	if (Struct == FNiagaraExt_StackInputData_DynamicInput::StaticStruct())
	{
		const auto* D = reinterpret_cast<const FNiagaraExt_StackInputData_DynamicInput*>(Mem);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("mode"), TEXT("dynamic_input"));
		Obj->SetStringField(TEXT("script_path"), D->DynamicInputAsset ? D->DynamicInputAsset->GetPathName() : TEXT(""));
		return MakeShared<FJsonValueObject>(Obj);
	}
	TSharedRef<FJsonObject> StructJson = MakeShared<FJsonObject>();
	FJsonObjectConverter::UStructToJsonObject(Struct, Mem, StructJson, 0, 0);
	return MakeShared<FJsonValueObject>(StructJson);
}

bool ParseDoubleVec59(const TSharedPtr<FJsonValue>& Val, TArray<double>& OutNums, int32 ExpectedCount)
{
	OutNums.Reset();
	if (!Val.IsValid())
	{
		return false;
	}
	if (Val->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& Arr = Val->AsArray();
		if (Arr.Num() != ExpectedCount)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Elem : Arr)
		{
			double V = 0.0;
			if (!Elem.IsValid() || !Elem->TryGetNumber(V) || !FMath::IsFinite(V))
			{
				return false;
			}
			OutNums.Add(V);
		}
		return true;
	}
	if (Val->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject> Obj = Val->AsObject();
		if (!Obj.IsValid())
		{
			return false;
		}
		const TCHAR* XYZW[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
		const TCHAR* RGBA[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
		const bool bColor = Obj->HasField(TEXT("r")) || Obj->HasField(TEXT("g")) || Obj->HasField(TEXT("b"));
		const TCHAR* const* Keys = bColor ? RGBA : XYZW;
		for (int32 i = 0; i < ExpectedCount; ++i)
		{
			double V = (bColor && i == 3 && !Obj->HasField(TEXT("a"))) ? 1.0 : 0.0;
			if (!(bColor && i == 3 && !Obj->HasField(TEXT("a"))))
			{
				if (!Obj->TryGetNumberField(Keys[i], V) || !FMath::IsFinite(V))
				{
					return false;
				}
			}
			OutNums.Add(V);
		}
		return true;
	}
	return false;
}
#endif
} // namespace

bool FVFXForgeNiagara59Features::AddStatelessEmitter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutCode, FString& OutMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = MakeN59Error(TEXT("GAME_THREAD_REQUIRED"), TEXT("add_stateless_emitter must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	FString RequestedNameStr = TEXT("Lightweight");
	if (Input->HasField(TEXT("emitter_name")))
	{
		if (!Input->TryGetStringField(TEXT("emitter_name"), RequestedNameStr))
		{
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("emitter_name must be a string when supplied."));
			return false;
		}
	}
	FString NameErr;
	if (!ValidateEmitterHandleName(RequestedNameStr, NameErr))
	{
		OutResult = MakeN59Error(TEXT("INVALID_EMITTER_NAME"), NameErr);
		return false;
	}

	bool bAllowLive = false;
	Input->TryGetBoolField(TEXT("allow_live_editor"), bAllowLive);

	VFXForgeNiagaraModuleTarget::FResolvedSystem Resolved;
	if (!VFXForgeNiagaraModuleTarget::ResolveSystemForEdit(AssetPath, Resolved, OutResult, bAllowLive, bSaveAsset))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;
	System->EnsureFullyLoaded();

	const bool bDeferCompile = (OutPostCompileVerify != nullptr);

	const FName UniqueHandleName = MakeUniqueSafeHandleName(*System, FName(*RequestedNameStr.TrimStartAndEnd()));
	FScopedTransaction Transaction(LOCTEXT("AddStatelessEmitter", "Add Stateless Niagara Emitter"), !bDeferCompile);
	System->Modify();

	UNiagaraEmitter* BackingEmptyEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage());
	UNiagaraEmitterFactoryNew::InitializeEmitter(BackingEmptyEmitter, false);
	BackingEmptyEmitter->SetUniqueEmitterName(UniqueHandleName.ToString());
	BackingEmptyEmitter->SetFlags(RF_Transactional);
	BackingEmptyEmitter->bIsInheritable = false;

	const FGuid AddedHandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
		*System,
		*BackingEmptyEmitter,
		BackingEmptyEmitter->GetExposedVersion().VersionGuid,
		/*bCreateCopy=*/false);
	FNiagaraEmitterHandle* AddedHandle = System->GetEmitterHandles().FindByPredicate(
		[&AddedHandleId](const FNiagaraEmitterHandle& H) { return H.GetId() == AddedHandleId; });
	if (AddedHandle && AddedHandle->GetName() != UniqueHandleName)
	{
		AddedHandle->SetName(UniqueHandleName, *System);
	}
	if (!AddedHandle)
	{
		if (!bDeferCompile)
		{
			Transaction.Cancel();
		}
		OutResult = MakeN59Error(TEXT("HANDLE_REGISTRATION_FAILED"), TEXT("Failed registering Stateless emitter handle on UNiagaraSystem."));
		return false;
	}

	const FName StatelessObjName = MakeUniqueObjectName(System, UNiagaraStatelessEmitter::StaticClass(), UniqueHandleName);
	UNiagaraStatelessEmitter* StatelessEmitter = NewObject<UNiagaraStatelessEmitter>(System, StatelessObjName, RF_Transactional);
	StatelessEmitter->SetUniqueEmitterName(*UniqueHandleName.ToString());
	StatelessEmitter->AddSpawnInfo();
	if (UClass* TemplateClass = FindObject<UClass>(nullptr, TEXT("/Script/Niagara.NiagaraStatelessEmitterDefault")))
	{
		StatelessEmitter->SetEmitterTemplate(Cast<UNiagaraStatelessEmitterTemplate>(TemplateClass->GetDefaultObject()));
	}

	FString MaterialPath = TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial");
	Input->TryGetStringField(TEXT("material_path"), MaterialPath);
	UNiagaraSpriteRendererProperties* DefaultSprite = NewObject<UNiagaraSpriteRendererProperties>(StatelessEmitter, TEXT("Renderer"), RF_Transactional);
	DefaultSprite->Material = Cast<UMaterialInterface>(FSoftObjectPath(MaterialPath).TryLoad());
	StatelessEmitter->AddRenderer(DefaultSprite, FGuid());

	AddedHandle->SetStatelessEmitter(StatelessEmitter);
	AddedHandle->SetEmitterMode(*System, ENiagaraEmitterMode::Stateless);
	RepairOverviewAndNodes(*System);

	if (bDeferCompile)
	{
		TWeakObjectPtr<UNiagaraSystem> WeakSys(System);
		*OutPostCompileVerify = [WeakSys, AddedHandleId, UniqueHandleName](FString& OutCode, FString& OutMsg) -> bool
		{
			UNiagaraSystem* LiveSys = WeakSys.Get();
			if (!LiveSys)
			{
				OutCode = TEXT("SYSTEM_UNLOADED");
				OutMsg = TEXT("System became invalid before post-compile verification.");
				return false;
			}
			const FNiagaraEmitterHandle* Found = LiveSys->GetEmitterHandles().FindByPredicate(
				[&AddedHandleId](const FNiagaraEmitterHandle& H) { return H.GetId() == AddedHandleId; });
			if (!Found || Found->GetEmitterMode() != ENiagaraEmitterMode::Stateless || Found->GetStatelessEmitter() == nullptr)
			{
				OutCode = TEXT("STATELESS_EMITTER_NOT_PERSISTED");
				OutMsg = FString::Printf(TEXT("Stateless emitter '%s' did not survive batch compilation."), *UniqueHandleName.ToString());
				return false;
			}
			return true;
		};

		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetBoolField(TEXT("success"), true);
		Out->SetStringField(TEXT("asset_path"), System->GetPathName());
		Out->SetStringField(TEXT("emitter_name"), UniqueHandleName.ToString());
		Out->SetStringField(TEXT("emitter_handle_id"), AddedHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Out->SetStringField(TEXT("emitter_mode"), TEXT("Stateless"));
		Out->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		Out->SetBoolField(TEXT("saved"), false);
		OutResult = Out;
		return true;
	}

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, false);

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			System->RemoveEmitterHandlesById({ AddedHandleId });
			RepairOverviewAndNodes(*System);
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("SAVE_FAILED"), TEXT("Failed saving Niagara System package after adding Stateless emitter."));
			return false;
		}
	}

	if (bAllowLive)
	{
		VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetStringField(TEXT("emitter_name"), UniqueHandleName.ToString());
	Out->SetStringField(TEXT("emitter_handle_id"), AddedHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Out->SetStringField(TEXT("emitter_mode"), TEXT("Stateless"));
	Out->SetStringField(TEXT("template_class"), StatelessEmitter->GetEmitterTemplate() ? StatelessEmitter->GetEmitterTemplate()->GetClass()->GetPathName() : TEXT(""));
	Out->SetNumberField(TEXT("renderer_count"), StatelessEmitter->GetRenderers().Num());
	Out->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	Out->SetBoolField(TEXT("saved"), bSaved);
	Out->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	OutResult = Out;
	return true;
}

bool FVFXForgeNiagara59Features::InspectSimulationStageStack(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeN59Error(TEXT("GAME_THREAD_REQUIRED"), TEXT("inspect_simulation_stage_stack must execute on the game thread."));
		return false;
	}
#if !(ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9)
	(void)Input;
	OutResult = MakeN59Error(
		TEXT("ENGINE_59_REQUIRED"),
		TEXT("Direct SimulationStage External Stack inspection (FNiagaraExt_StackItemReference::SimulationStage + FNiagaraExt_EnumEntry) requires Unreal Engine 5.9+."));
	return false;
#else
	if (!Input.IsValid())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath, EmitterName;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	if (!Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("emitter_name is required."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeN59Error(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	const bool bDirtyBefore = Package ? Package->IsDirty() : false;
	ON_SCOPE_EXIT
	{
		if (Package && Package->IsDirty() != bDirtyBefore)
		{
			Package->SetDirtyFlag(bDirtyBefore);
		}
	};

	const FNiagaraEmitterHandle* MatchedHandle = nullptr;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FString HName = Handle.GetName().ToString();
		const FString UName = Handle.GetInstance().Emitter ? Handle.GetInstance().Emitter->GetUniqueEmitterName() : FString();
		if (HName.Equals(EmitterName, ESearchCase::IgnoreCase) || (!UName.IsEmpty() && UName.Equals(EmitterName, ESearchCase::IgnoreCase)))
		{
			MatchedHandle = &Handle;
			break;
		}
	}
	if (!MatchedHandle)
	{
		OutResult = MakeN59Error(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("No emitter named '%s' found in '%s'."), *EmitterName, *AssetPath));
		return false;
	}
	if (MatchedHandle->GetEmitterMode() == ENiagaraEmitterMode::Stateless)
	{
		OutResult = MakeN59Error(TEXT("STATELESS_EMITTER_NO_SIM_STAGES"), TEXT("Stateless (Lightweight) emitters do not have Simulation Stages."));
		return false;
	}

	FVersionedNiagaraEmitterData* EmitterData = MatchedHandle->GetEmitterData();
	if (!EmitterData)
	{
		OutResult = MakeN59Error(TEXT("EMITTER_DATA_MISSING"), TEXT("Emitter has no versioned emitter data."));
		return false;
	}

	FString StageNameFilter;
	Input->TryGetStringField(TEXT("stage_name"), StageNameFilter);
	int32 StageIndexFilter = INDEX_NONE;
	if (Input->HasField(TEXT("stage_index")))
	{
		double RawIdx = -1.0;
		if (!Input->TryGetNumberField(TEXT("stage_index"), RawIdx) || RawIdx < 0.0 || FMath::FloorToDouble(RawIdx) != RawIdx)
		{
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("stage_index must be a non-negative integer when supplied."));
			return false;
		}
		StageIndexFilter = static_cast<int32>(RawIdx);
	}

	const TArray<UNiagaraSimulationStageBase*>& Stages = EmitterData->GetSimulationStages();
	FNiagaraExternalEditContext Context(System);
	TArray<TSharedPtr<FJsonValue>> StageReports;

	for (int32 StageIdx = 0; StageIdx < Stages.Num(); ++StageIdx)
	{
		UNiagaraSimulationStageBase* Stage = Stages[StageIdx];
		if (!Stage)
		{
			continue;
		}
		const FString CurStageName = Stage->SimulationStageName.ToString();
		if (StageIndexFilter != INDEX_NONE && StageIdx != StageIndexFilter)
		{
			continue;
		}
		if (!StageNameFilter.IsEmpty() && !CurStageName.Equals(StageNameFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}

		FNiagaraExt_StackItemReference StageRef;
		StageRef.System = System;
		StageRef.EmitterName = MatchedHandle->GetName();
		StageRef.SimulationStage = Stage;

		FNiagaraExt_ScriptStackTopology StackTopo;
		UNiagaraExternalEditUtilities::GetScriptStackTopology(StageRef, StackTopo, Context);

		TArray<FNiagaraExt_ModuleInputValues> ModValues;
		UNiagaraExternalEditUtilities::GetScriptStackInputValues(StageRef, ModValues, Context);

		TArray<TSharedPtr<FJsonValue>> ModuleArr;
		for (int32 ModIdx = 0; ModIdx < StackTopo.Modules.Num(); ++ModIdx)
		{
			const FNiagaraExt_ModuleTopology& ModTopo = StackTopo.Modules[ModIdx];
			const FNiagaraExt_ModuleInputValues* MatchedVals = ModValues.IsValidIndex(ModIdx) ? &ModValues[ModIdx] : nullptr;

			TSharedRef<FJsonObject> ModObj = MakeShared<FJsonObject>();
			ModObj->SetStringField(TEXT("module_name"), ModTopo.ModuleName.ToString());
			ModObj->SetBoolField(TEXT("enabled"), ModTopo.Enabled);
			ModObj->SetBoolField(TEXT("is_set_parameters_module"), ModTopo.bIsSetParametersModule);
			ModObj->SetStringField(TEXT("script_path"), ModTopo.ModuleScript ? ModTopo.ModuleScript->GetPathName() : TEXT(""));

			TArray<TSharedPtr<FJsonValue>> InputArr;
			for (int32 InIdx = 0; InIdx < ModTopo.Inputs.Num(); ++InIdx)
			{
				const FNiagaraExt_StackInputTopology& InTopo = ModTopo.Inputs[InIdx];
				TSharedRef<FJsonObject> InObj = MakeShared<FJsonObject>();
				InObj->SetStringField(TEXT("input_name"), InTopo.Name.ToString());
				InObj->SetStringField(TEXT("niagara_type"), InTopo.Type.GetName());
				InObj->SetBoolField(TEXT("visible"), InTopo.bIsVisible);
				InObj->SetBoolField(TEXT("editable"), InTopo.bIsEditable);
				InObj->SetBoolField(TEXT("is_dynamic"), InTopo.bIsDynamic);
				InObj->SetBoolField(TEXT("is_static_switch"), InTopo.bIsStaticSwitch);

				if (MatchedVals && MatchedVals->Inputs.IsValidIndex(InIdx))
				{
					InObj->SetField(TEXT("value"), SerializeStackInputValue59(MatchedVals->Inputs[InIdx].Value));
				}

				FNiagaraExt_StackItemReference InRef = StageRef;
				InRef.ModuleName = ModTopo.ModuleName;
				InRef.InputNameStack = { InTopo.Name };
				FNiagaraExt_StackInputSchema Schema;
				UNiagaraExternalEditUtilities::GetStackInputSchema(InRef, Schema, Context);
				InObj->SetBoolField(TEXT("supports_hlsl_expressions"), Schema.bSupportsExpressions);

				if (!Schema.EnumEntries.IsEmpty())
				{
					TArray<TSharedPtr<FJsonValue>> EnumArr;
					for (const FNiagaraExt_EnumEntry& EEntry : Schema.EnumEntries)
					{
						TSharedRef<FJsonObject> EObj = MakeShared<FJsonObject>();
						EObj->SetStringField(TEXT("name"), EEntry.Name.ToString());
						EObj->SetStringField(TEXT("display_name"), EEntry.DisplayName.ToString());
						EnumArr.Add(MakeShared<FJsonValueObject>(EObj));
					}
					InObj->SetArrayField(TEXT("enum_entries"), EnumArr);
				}

				InputArr.Add(MakeShared<FJsonValueObject>(InObj));
			}
			ModObj->SetArrayField(TEXT("inputs"), InputArr);
			ModuleArr.Add(MakeShared<FJsonValueObject>(ModObj));
		}

		TSharedRef<FJsonObject> StageObj = MakeShared<FJsonObject>();
		StageObj->SetNumberField(TEXT("stage_index"), StageIdx);
		StageObj->SetStringField(TEXT("stage_name"), CurStageName);
		StageObj->SetStringField(TEXT("stage_class"), Stage->GetClass()->GetPathName());
		StageObj->SetBoolField(TEXT("enabled"), Stage->bEnabled);
		StageObj->SetNumberField(TEXT("module_count"), ModuleArr.Num());
		StageObj->SetArrayField(TEXT("modules"), ModuleArr);
		StageReports.Add(MakeShared<FJsonValueObject>(StageObj));
	}

	if ((!StageNameFilter.IsEmpty() || StageIndexFilter != INDEX_NONE) && StageReports.IsEmpty())
	{
		OutResult = MakeN59Error(TEXT("SIMULATION_STAGE_NOT_FOUND"), TEXT("No matching Simulation Stage found on the requested emitter."));
		return false;
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetStringField(TEXT("emitter_name"), MatchedHandle->GetName().ToString());
	Out->SetNumberField(TEXT("total_simulation_stages"), Stages.Num());
	Out->SetArrayField(TEXT("simulation_stages"), StageReports);
	if (Context.HasErrors())
	{
		Out->SetStringField(TEXT("context_warnings"), JoinContextErrors(Context));
	}
	OutResult = Out;
	return true;
#endif
}

bool FVFXForgeNiagara59Features::EditSimulationStageStack(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeN59Error(TEXT("GAME_THREAD_REQUIRED"), TEXT("edit_simulation_stage_stack must execute on the game thread."));
		return false;
	}
#if !(ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9)
	(void)Input;
	OutResult = MakeN59Error(
		TEXT("ENGINE_59_REQUIRED"),
		TEXT("Direct SimulationStage External Stack editing (FNiagaraExt_StackItemReference::SimulationStage) requires Unreal Engine 5.9+."));
	return false;
#else
	if (!Input.IsValid())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath, EmitterName, Action;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	if (!Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("action"), Action) || Action.IsEmpty())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("emitter_name and action ('add_module' | 'remove_module' | 'set_module_enabled' | 'set_input') are required."));
		return false;
	}
	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be a boolean."));
		return false;
	}
	bool bAllowLive = false;
	Input->TryGetBoolField(TEXT("allow_live_editor"), bAllowLive);

	VFXForgeNiagaraModuleTarget::FResolvedSystem Resolved;
	if (!VFXForgeNiagaraModuleTarget::ResolveSystemForEdit(AssetPath, Resolved, OutResult, bAllowLive, bSaveAsset))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;
	System->EnsureFullyLoaded();

	const FNiagaraEmitterHandle* MatchedHandle = nullptr;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FString HName = Handle.GetName().ToString();
		const FString UName = Handle.GetInstance().Emitter ? Handle.GetInstance().Emitter->GetUniqueEmitterName() : FString();
		if (HName.Equals(EmitterName, ESearchCase::IgnoreCase) || (!UName.IsEmpty() && UName.Equals(EmitterName, ESearchCase::IgnoreCase)))
		{
			MatchedHandle = &Handle;
			break;
		}
	}
	if (!MatchedHandle || !MatchedHandle->GetEmitterData())
	{
		OutResult = MakeN59Error(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("Editable standard emitter '%s' not found in '%s'."), *EmitterName, *AssetPath));
		return false;
	}

	FString StageName;
	Input->TryGetStringField(TEXT("stage_name"), StageName);
	int32 StageIndex = INDEX_NONE;
	if (Input->HasField(TEXT("stage_index")))
	{
		double RawIdx = -1.0;
		if (!Input->TryGetNumberField(TEXT("stage_index"), RawIdx) || RawIdx < 0.0 || FMath::FloorToDouble(RawIdx) != RawIdx)
		{
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("stage_index must be a non-negative integer."));
			return false;
		}
		StageIndex = static_cast<int32>(RawIdx);
	}

	UNiagaraSimulationStageBase* TargetStage = nullptr;
	const TArray<UNiagaraSimulationStageBase*>& Stages = MatchedHandle->GetEmitterData()->GetSimulationStages();
	if (StageIndex != INDEX_NONE && Stages.IsValidIndex(StageIndex))
	{
		TargetStage = Stages[StageIndex];
	}
	else if (!StageName.IsEmpty())
	{
		for (UNiagaraSimulationStageBase* S : Stages)
		{
			if (S && S->SimulationStageName.ToString().Equals(StageName, ESearchCase::IgnoreCase))
			{
				TargetStage = S;
				break;
			}
		}
	}
	if (!TargetStage)
	{
		OutResult = MakeN59Error(TEXT("SIMULATION_STAGE_NOT_FOUND"), TEXT("Specify a valid stage_name or stage_index matching an existing Simulation Stage on the emitter."));
		return false;
	}

	FNiagaraExt_StackItemReference Ref;
	Ref.System = System;
	Ref.EmitterName = MatchedHandle->GetName();
	Ref.SimulationStage = TargetStage;

	FScopedTransaction Transaction(LOCTEXT("EditSimulationStageStack", "Edit Niagara Simulation Stage Stack"));
	System->Modify();
	if (MatchedHandle->GetInstance().Emitter)
	{
		MatchedHandle->GetInstance().Emitter->Modify();
	}
	TargetStage->Modify();

	FNiagaraExternalEditContext Context(System);
	const FString LowerAction = Action.ToLower();
	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();

	if (LowerAction == TEXT("add_module"))
	{
		FString ScriptPath;
		if (!Input->TryGetStringField(TEXT("module_script_path"), ScriptPath) || ScriptPath.IsEmpty())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("module_script_path is required when action='add_module'."));
			return false;
		}
		const UNiagaraScript* ModuleScript = LoadObject<UNiagaraScript>(nullptr, *ScriptPath);
		if (!ModuleScript)
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("MODULE_ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraScript at '%s'."), *ScriptPath));
			return false;
		}

		FNiagaraExt_ModuleTopology AddedTopo;
		UNiagaraExternalEditUtilities::AddModule(Ref, ModuleScript, AddedTopo, Context);
		if (Context.HasErrors() || AddedTopo.ModuleName.IsNone())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("EXTERNAL_EDIT_FAILED"), JoinContextErrors(Context));
			return false;
		}
		Out->SetStringField(TEXT("added_module_name"), AddedTopo.ModuleName.ToString());
		Out->SetNumberField(TEXT("input_count"), AddedTopo.Inputs.Num());
	}
	else if (LowerAction == TEXT("remove_module"))
	{
		FString ModuleName;
		if (!Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("module_name is required when action='remove_module'."));
			return false;
		}
		Ref.ModuleName = FName(*ModuleName);
		UNiagaraExternalEditUtilities::RemoveModule(Ref, Context);
		if (Context.HasErrors())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("EXTERNAL_EDIT_FAILED"), JoinContextErrors(Context));
			return false;
		}
		Out->SetStringField(TEXT("removed_module_name"), ModuleName);
	}
	else if (LowerAction == TEXT("set_module_enabled"))
	{
		FString ModuleName;
		bool bEnabled = true;
		if (!Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
			|| !Input->TryGetBoolField(TEXT("enabled"), bEnabled))
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("module_name and boolean enabled are required when action='set_module_enabled'."));
			return false;
		}
		Ref.ModuleName = FName(*ModuleName);
		UNiagaraExternalEditUtilities::SetModuleEnabled(Ref, bEnabled, Context);
		if (Context.HasErrors())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("EXTERNAL_EDIT_FAILED"), JoinContextErrors(Context));
			return false;
		}
		Out->SetStringField(TEXT("module_name"), ModuleName);
		Out->SetBoolField(TEXT("enabled"), bEnabled);
	}
	else if (LowerAction == TEXT("set_input"))
	{
		FString ModuleName, InputName;
		if (!Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
			|| !Input->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("module_name and input_name are required when action='set_input'."));
			return false;
		}
		Ref.ModuleName = FName(*ModuleName);
		Ref.InputNameStack = { FName(*InputName) };

		FNiagaraExt_StackInputSchema Schema;
		UNiagaraExternalEditUtilities::GetStackInputSchema(Ref, Schema, Context);
		if (Context.HasErrors())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("INPUT_SCHEMA_FAILED"), JoinContextErrors(Context));
			return false;
		}

		FString ValueMode = TEXT("literal");
		Input->TryGetStringField(TEXT("value_mode"), ValueMode);
		ValueMode = ValueMode.ToLower();

		FNiagaraExt_StackInputValue StackVal;
		if (ValueMode == TEXT("linked"))
		{
			FString LinkedParam;
			if (!Input->TryGetStringField(TEXT("parameter_name"), LinkedParam) || LinkedParam.IsEmpty())
			{
				Transaction.Cancel();
				OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("parameter_name is required when value_mode='linked'."));
				return false;
			}
			FNiagaraExt_StackInputData_Linked& Linked = StackVal.InitializeAs<FNiagaraExt_StackInputData_Linked>();
			Linked.LinkedVariable.Name = FName(*LinkedParam);
			Linked.LinkedVariable.Type = Schema.Type;
		}
		else if (ValueMode == TEXT("hlsl_expression"))
		{
			FString Expr;
			if (!Input->TryGetStringField(TEXT("hlsl_expression"), Expr) || Expr.IsEmpty())
			{
				Transaction.Cancel();
				OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("hlsl_expression is required when value_mode='hlsl_expression'."));
				return false;
			}
			FNiagaraExt_StackInputData_HlslExpression& Hlsl = StackVal.InitializeAs<FNiagaraExt_StackInputData_HlslExpression>();
			Hlsl.HlslExpression = Expr;
		}
		else
		{
			const TSharedPtr<FJsonValue> RawVal = Input->TryGetField(TEXT("value"));
			if (!RawVal.IsValid())
			{
				Transaction.Cancel();
				OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("value is required when value_mode='literal'."));
				return false;
			}

			const FNiagaraTypeDefinition& T = Schema.Type;
			if (UEnum* EnumType = T.GetEnum())
			{
				FString WantedEnum;
				if (!RawVal->TryGetString(WantedEnum) || WantedEnum.IsEmpty())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Enum input requires a string matching either display_name or authored name."));
					return false;
				}
				FName MatchedAuthored = NAME_None;
				FText MatchedDisplay;
				for (const FNiagaraExt_EnumEntry& Entry : Schema.EnumEntries)
				{
					const FString AuthStr = Entry.Name.ToString();
					const FString DispStr = Entry.DisplayName.ToString();
					if (DispStr.Equals(WantedEnum, ESearchCase::IgnoreCase)
						|| AuthStr.Equals(WantedEnum, ESearchCase::IgnoreCase)
						|| AuthStr.EndsWith(TEXT("::") + WantedEnum, ESearchCase::IgnoreCase))
					{
						MatchedAuthored = Entry.Name;
						MatchedDisplay = Entry.DisplayName;
						break;
					}
				}
				if (MatchedAuthored.IsNone())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("INVALID_ENUM_VALUE"), FString::Printf(TEXT("'%s' does not match any EnumEntries on input '%s'."), *WantedEnum, *InputName));
					return false;
				}
				FNiagaraExt_StackInputData_Enum& EnumVal = StackVal.InitializeAs<FNiagaraExt_StackInputData_Enum>();
				EnumVal.Enum = EnumType;
				EnumVal.EnumName = MatchedAuthored;
				EnumVal.DisplayName = MatchedDisplay;
			}
			else if (T == FNiagaraTypeDefinition::GetFloatDef() || T.GetStruct() == FNiagaraFloat::StaticStruct())
			{
				double Num = 0.0;
				if (RawVal->Type == EJson::Boolean || !RawVal->TryGetNumber(Num) || !FMath::IsFinite(Num))
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Float input requires a finite number."));
					return false;
				}
				StackVal.InitializeAs<FNiagaraFloat>().Value = static_cast<float>(Num);
			}
			else if (T == FNiagaraTypeDefinition::GetIntDef() || T.GetStruct() == FNiagaraInt32::StaticStruct())
			{
				double Num = 0.0;
				if (RawVal->Type == EJson::Boolean || !RawVal->TryGetNumber(Num) || !FMath::IsFinite(Num) || FMath::FloorToDouble(Num) != Num)
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Int32 input requires an integer."));
					return false;
				}
				StackVal.InitializeAs<FNiagaraInt32>().Value = static_cast<int32>(Num);
			}
			else if (T == FNiagaraTypeDefinition::GetBoolDef() || T.GetStruct() == FNiagaraBool::StaticStruct())
			{
				bool bV = false;
				if (!RawVal->TryGetBool(bV))
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Bool input requires a boolean."));
					return false;
				}
				StackVal.InitializeAs<FNiagaraBool>().SetValue(bV);
			}
			else if (T == FNiagaraTypeDefinition::GetVec2Def())
			{
				TArray<double> Nums;
				if (!ParseDoubleVec59(RawVal, Nums, 2) || !T.GetScriptStruct())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Vec2 input requires [x,y] or {x,y}."));
					return false;
				}
				const FVector2f Vec(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]));
				StackVal.InitializeAs(T.GetScriptStruct(), reinterpret_cast<const uint8*>(&Vec));
			}
			else if (T == FNiagaraTypeDefinition::GetVec3Def())
			{
				TArray<double> Nums;
				if (!ParseDoubleVec59(RawVal, Nums, 3) || !T.GetScriptStruct())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Vec3 input requires [x,y,z] or {x,y,z}."));
					return false;
				}
				const FVector3f Vec(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]), static_cast<float>(Nums[2]));
				StackVal.InitializeAs(T.GetScriptStruct(), reinterpret_cast<const uint8*>(&Vec));
			}
			else if (T == FNiagaraTypeDefinition::GetPositionDef())
			{
				TArray<double> Nums;
				if (!ParseDoubleVec59(RawVal, Nums, 3) || !T.GetScriptStruct())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Position input requires [x,y,z] or {x,y,z}."));
					return false;
				}
				const FNiagaraPosition Pos(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]), static_cast<float>(Nums[2]));
				StackVal.InitializeAs(T.GetScriptStruct(), reinterpret_cast<const uint8*>(&Pos));
			}
			else if (T == FNiagaraTypeDefinition::GetVec4Def())
			{
				TArray<double> Nums;
				if (!ParseDoubleVec59(RawVal, Nums, 4) || !T.GetScriptStruct())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("Vec4 input requires [x,y,z,w] or {x,y,z,w}."));
					return false;
				}
				const FVector4f Vec(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]), static_cast<float>(Nums[2]), static_cast<float>(Nums[3]));
				StackVal.InitializeAs(T.GetScriptStruct(), reinterpret_cast<const uint8*>(&Vec));
			}
			else if (T == FNiagaraTypeDefinition::GetColorDef())
			{
				TArray<double> Nums;
				if (!ParseDoubleVec59(RawVal, Nums, 4) || !T.GetScriptStruct())
				{
					Transaction.Cancel();
					OutResult = MakeN59Error(TEXT("TYPE_MISMATCH"), TEXT("LinearColor input requires [r,g,b,a] or {r,g,b,a?}."));
					return false;
				}
				const FLinearColor Col(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]), static_cast<float>(Nums[2]), static_cast<float>(Nums[3]));
				StackVal.InitializeAs(T.GetScriptStruct(), reinterpret_cast<const uint8*>(&Col));
			}
			else
			{
				Transaction.Cancel();
				OutResult = MakeN59Error(TEXT("UNSUPPORTED_LITERAL_TYPE"), FString::Printf(TEXT("Input '%s' has Niagara type '%s'; use value_mode='linked' or 'hlsl_expression'."), *InputName, *T.GetName()));
				return false;
			}
		}

		UNiagaraExternalEditUtilities::SetStackInputData(Ref, StackVal, Context);
		if (Context.HasErrors())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("EXTERNAL_EDIT_FAILED"), JoinContextErrors(Context));
			return false;
		}

		FNiagaraExt_StackInputValue ReadbackVal;
		UNiagaraExternalEditUtilities::GetStackInputData(Ref, ReadbackVal, Context);
		Out->SetStringField(TEXT("module_name"), ModuleName);
		Out->SetStringField(TEXT("input_name"), InputName);
		Out->SetField(TEXT("applied_value"), SerializeStackInputValue59(ReadbackVal));
	}
	else
	{
		Transaction.Cancel();
		OutResult = MakeN59Error(TEXT("UNKNOWN_ACTION"), FString::Printf(TEXT("Unsupported action '%s'. Expected add_module, remove_module, set_module_enabled, or set_input."), *Action));
		return false;
	}

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, false);

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("SAVE_FAILED"), TEXT("Failed saving Niagara System package after Simulation Stage edit."));
			return false;
		}
	}

	if (bAllowLive)
	{
		VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
	}

	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetStringField(TEXT("emitter_name"), MatchedHandle->GetName().ToString());
	Out->SetStringField(TEXT("stage_name"), TargetStage->SimulationStageName.ToString());
	Out->SetStringField(TEXT("action"), LowerAction);
	Out->SetBoolField(TEXT("saved"), bSaved);
	Out->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	OutResult = Out;
	return true;
#endif
}

bool FVFXForgeNiagara59Features::ApplyStackIssueFix(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeN59Error(TEXT("GAME_THREAD_REQUIRED"), TEXT("apply_stack_issue_fix must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}

	FString IssueId, FixId;
	Input->TryGetStringField(TEXT("issue_id"), IssueId);
	Input->TryGetStringField(TEXT("fix_id"), FixId);
	bool bApplyAllFixes = false;
	Input->TryGetBoolField(TEXT("apply_all_fixes"), bApplyAllFixes);

	bool bListOnly = (IssueId.IsEmpty() && FixId.IsEmpty() && !bApplyAllFixes);
	if (Input->HasField(TEXT("list_only")))
	{
		Input->TryGetBoolField(TEXT("list_only"), bListOnly);
	}

	if (bListOnly)
	{
		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
		if (!System)
		{
			OutResult = MakeN59Error(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
			return false;
		}
		UPackage* Package = System->GetOutermost();
		const bool bDirtyBefore = Package ? Package->IsDirty() : false;
		ON_SCOPE_EXIT
		{
			if (Package && Package->IsDirty() != bDirtyBefore)
			{
				Package->SetDirtyFlag(bDirtyBefore);
			}
		};

		if (System->HasOutstandingCompilationRequests())
		{
			System->WaitForCompilationComplete(false, false);
		}

		FNiagaraExternalEditContext Context(System);
		FNiagaraExt_StackIssues Issues;
		UNiagaraExternalEditUtilities::GetStackIssues(System, Issues, Context);
		if (Context.HasErrors())
		{
			OutResult = MakeN59Error(TEXT("STACK_ISSUES_READ_FAILED"), JoinContextErrors(Context));
			return false;
		}

		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetBoolField(TEXT("success"), true);
		Out->SetStringField(TEXT("asset_path"), System->GetPathName());
		Out->SetBoolField(TEXT("list_only"), true);
		Out->SetObjectField(TEXT("stack_issues"), SerializeStackIssues(Issues));
		OutResult = Out;
		return true;
	}

	if (!bApplyAllFixes && (IssueId.IsEmpty() || FixId.IsEmpty()))
	{
		OutResult = MakeN59Error(TEXT("INVALID_ARGUMENT"), TEXT("Provide both issue_id and fix_id, set apply_all_fixes=true, or set list_only=true."));
		return false;
	}

	bool bSaveAsset = false;
	Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset);
	bool bAllowLive = false;
	Input->TryGetBoolField(TEXT("allow_live_editor"), bAllowLive);

	VFXForgeNiagaraModuleTarget::FResolvedSystem Resolved;
	if (!VFXForgeNiagaraModuleTarget::ResolveSystemForEdit(AssetPath, Resolved, OutResult, bAllowLive, bSaveAsset))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;
	System->EnsureFullyLoaded();

	if (System->HasOutstandingCompilationRequests())
	{
		System->WaitForCompilationComplete(false, false);
	}

	FScopedTransaction Transaction(LOCTEXT("ApplyNiagaraStackIssueFix", "Apply Niagara Stack Issue Fix"));
	System->Modify();

	TArray<TSharedPtr<FJsonValue>> AppliedFixes;
	if (!bApplyAllFixes)
	{
		FNiagaraExternalEditContext Context(System);
		FNiagaraExt_ApplyStackIssueFixResult ApplyRes;
		UNiagaraExternalEditUtilities::ApplyStackIssueFix(System, IssueId, FixId, ApplyRes, Context);
		if (!ApplyRes.bApplied || Context.HasErrors())
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(
				TEXT("FIX_NOT_APPLIED"),
				Context.HasErrors() ? JoinContextErrors(Context) : TEXT("Requested stack issue fix could not be applied (issue_id/fix_id missing or Link-style fix)."));
			return false;
		}
		System->WaitForCompilationComplete(false, false);

		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("issue_id"), IssueId);
		Row->SetStringField(TEXT("fix_id"), FixId);
		Row->SetStringField(TEXT("applied_description"), ApplyRes.AppliedFixDescription);
		AppliedFixes.Add(MakeShared<FJsonValueObject>(Row));
	}
	else
	{
		// Iteratively apply up to 16 first-available Fix-style delegates, recompiling after each fix
		for (int32 Pass = 0; Pass < 16; ++Pass)
		{
			if (System->HasOutstandingCompilationRequests())
			{
				System->WaitForCompilationComplete(false, false);
			}
			FNiagaraExternalEditContext ReadCtx(System);
			FNiagaraExt_StackIssues CurIssues;
			UNiagaraExternalEditUtilities::GetStackIssues(System, CurIssues, ReadCtx);
			if (ReadCtx.HasErrors())
			{
				break;
			}

			FString NextIssueId, NextFixId;
			for (const FNiagaraExt_StackIssue& Issue : CurIssues.Issues)
			{
				for (const FNiagaraExt_StackIssueFix& Fix : Issue.Fixes)
				{
					if (Fix.Style == ENiagaraExt_StackIssueFixStyle::Fix)
					{
						NextIssueId = Issue.IssueId;
						NextFixId = Fix.FixId;
						break;
					}
				}
				if (!NextIssueId.IsEmpty())
				{
					break;
				}
			}
			if (NextIssueId.IsEmpty())
			{
				break;
			}

			FNiagaraExternalEditContext FixCtx(System);
			FNiagaraExt_ApplyStackIssueFixResult ApplyRes;
			UNiagaraExternalEditUtilities::ApplyStackIssueFix(System, NextIssueId, NextFixId, ApplyRes, FixCtx);
			if (!ApplyRes.bApplied || FixCtx.HasErrors())
			{
				break;
			}
			System->WaitForCompilationComplete(false, false);

			TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("issue_id"), NextIssueId);
			Row->SetStringField(TEXT("fix_id"), NextFixId);
			Row->SetStringField(TEXT("applied_description"), ApplyRes.AppliedFixDescription);
			AppliedFixes.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	if (System->HasOutstandingCompilationRequests())
	{
		System->WaitForCompilationComplete(false, false);
	}

	FNiagaraExternalEditContext PostCtx(System);
	FNiagaraExt_StackIssues PostIssues;
	UNiagaraExternalEditUtilities::GetStackIssues(System, PostIssues, PostCtx);

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			Transaction.Cancel();
			OutResult = MakeN59Error(TEXT("SAVE_FAILED"), TEXT("Failed saving Niagara System package after applying stack issue fix."));
			return false;
		}
	}

	if (bAllowLive)
	{
		VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetBoolField(TEXT("list_only"), false);
	Out->SetNumberField(TEXT("applied_fix_count"), AppliedFixes.Num());
	Out->SetArrayField(TEXT("applied_fixes"), AppliedFixes);
	Out->SetObjectField(TEXT("post_fix_stack_issues"), SerializeStackIssues(PostIssues));
	Out->SetBoolField(TEXT("saved"), bSaved);
	Out->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	OutResult = Out;
	return true;
}

#undef LOCTEXT_NAMESPACE
