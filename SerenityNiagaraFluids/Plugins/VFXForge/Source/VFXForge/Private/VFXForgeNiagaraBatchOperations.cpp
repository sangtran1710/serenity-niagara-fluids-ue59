#include "VFXForgeNiagaraBatchOperations.h"

#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeNiagara59Features.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeExit.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSourceBase.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraBatch"

namespace
{
TSharedRef<FJsonObject> MakeBatchError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetBoolField(TEXT("success"), false);
	Error->SetStringField(TEXT("error_code"), Code);
	Error->SetStringField(TEXT("error_message"), Message);
	return Error;
}

bool NamesEqualCI(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}

struct FSavedParamBytes
{
	FNiagaraVariable Variable;
	TArray<uint8> Bytes;
};

struct FSavedScriptStore
{
	TWeakObjectPtr<UNiagaraScript> Script;
	TArray<FSavedParamBytes> Params;
};

struct FSavedEmitterConfig
{
	FGuid HandleId;
	TWeakObjectPtr<UNiagaraEmitter> Emitter;
	FGuid Version;
	bool bLocalSpace = false;
	ENiagaraSimTarget SimTarget = ENiagaraSimTarget::CPUSim;
	ENiagaraEmitterCalculateBoundMode BoundsMode = ENiagaraEmitterCalculateBoundMode::Dynamic;
	FBox FixedBounds = FBox(ForceInit);
	bool bDeterminism = false;
	int32 RandomSeed = 0;
};

struct FSystemBatchSnapshot
{
	bool bDirtyBefore = false;
	bool bSystemFixedBounds = false;
	FBox SystemFixedBounds = FBox(ForceInit);
	bool bHadAnyGpuEmitter = false;
	TSet<FGuid> InitialHandleIds;
	TArray<FSavedParamBytes> ExposedParams;
	TArray<FSavedEmitterConfig> EmitterConfigs;
	TArray<FSavedScriptStore> ScriptStores;
};

void CaptureStoreBytes(const FNiagaraParameterStore& Store, TArray<FSavedParamBytes>& OutSaved)
{
	OutSaved.Reset();
	for (const FNiagaraVariableWithOffset& VarWithOffset : Store.ReadParameterVariables())
	{
		const int32 Size = VarWithOffset.GetType().GetSize();
		const uint8* Data = Store.GetParameterData(VarWithOffset);
		if (VarWithOffset.GetType().IsDataInterface() || VarWithOffset.GetType().IsUObject() || Size <= 0 || !Data)
		{
			continue;
		}
		FSavedParamBytes Entry;
		Entry.Variable = FNiagaraVariable(VarWithOffset.GetType(), VarWithOffset.GetName());
		Entry.Bytes.Append(Data, Size);
		OutSaved.Add(MoveTemp(Entry));
	}
}

void RestoreParameterStoreBytes(FNiagaraParameterStore& Store, const TArray<FSavedParamBytes>& Saved, bool bIsUserRedirectionStore)
{
	TArray<FNiagaraVariable> ToRemove;
	for (const FNiagaraVariableWithOffset& Current : Store.ReadParameterVariables())
	{
		if (Current.GetType().IsDataInterface() || Current.GetType().IsUObject())
		{
			continue;
		}
		const bool bExistedBefore = Saved.ContainsByPredicate(
			[&Current](const FSavedParamBytes& Item) { return Item.Variable == Current; });
		if (!bExistedBefore)
		{
			ToRemove.Add(FNiagaraVariable(Current.GetType(), Current.GetName()));
		}
	}
	for (const FNiagaraVariable& Rem : ToRemove)
	{
		Store.FNiagaraParameterStore::RemoveParameter(Rem);
	}
	for (const FSavedParamBytes& Item : Saved)
	{
		if (Store.IndexOf(Item.Variable) == INDEX_NONE)
		{
			FNiagaraVariable CopyVar = Item.Variable;
			CopyVar.SetData(Item.Bytes.GetData());
			Store.FNiagaraParameterStore::AddParameter(CopyVar);
		}
		else
		{
			Store.SetParameterData(Item.Bytes.GetData(), Item.Variable, /*bAdd=*/true);
		}
	}
	if (bIsUserRedirectionStore)
	{
		static_cast<FNiagaraUserRedirectionParameterStore&>(Store).RecreateRedirections();
	}
	Store.PostGenericEditChange();
}

void CollectAllSystemScripts(UNiagaraSystem& System, TArray<UNiagaraScript*>& OutScripts, bool& bOutAnyGpu)
{
	OutScripts.Reset();
	bOutAnyGpu = false;
	if (UNiagaraScript* SysSpawn = System.GetSystemSpawnScript())
	{
		OutScripts.AddUnique(SysSpawn);
	}
	if (UNiagaraScript* SysUpdate = System.GetSystemUpdateScript())
	{
		OutScripts.AddUnique(SysUpdate);
	}
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr)
		{
			if (Data->SimTarget == ENiagaraSimTarget::GPUComputeSim)
			{
				bOutAnyGpu = true;
			}
			TArray<UNiagaraScript*> EmitterScripts;
			Data->GetScripts(EmitterScripts, /*bCompilableOnly=*/false, /*bEnabledOnly=*/false);
			for (UNiagaraScript* Script : EmitterScripts)
			{
				if (Script)
				{
					OutScripts.AddUnique(Script);
				}
			}
		}
	}
}

void CaptureSystemSnapshot(UNiagaraSystem& System, UPackage& Package, FSystemBatchSnapshot& OutSnapshot)
{
	OutSnapshot.bDirtyBefore = Package.IsDirty();
	OutSnapshot.bSystemFixedBounds = System.bFixedBounds;
	OutSnapshot.SystemFixedBounds = System.GetFixedBounds();
	CaptureStoreBytes(System.GetExposedParameters(), OutSnapshot.ExposedParams);

	OutSnapshot.InitialHandleIds.Reset();
	OutSnapshot.EmitterConfigs.Reset();
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		OutSnapshot.InitialHandleIds.Add(Handle.GetId());
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Instance.Emitter || !Data)
		{
			continue;
		}
		FSavedEmitterConfig Cfg;
		Cfg.HandleId = Handle.GetId();
		Cfg.Emitter = Instance.Emitter;
		Cfg.Version = Instance.Version;
		Cfg.bLocalSpace = Data->bLocalSpace;
		Cfg.SimTarget = Data->SimTarget;
		Cfg.BoundsMode = Data->CalculateBoundsMode;
		Cfg.FixedBounds = Data->FixedBounds;
		Cfg.bDeterminism = Data->bDeterminism;
		Cfg.RandomSeed = Data->RandomSeed;
		OutSnapshot.EmitterConfigs.Add(Cfg);
	}

	TArray<UNiagaraScript*> AllScripts;
	CollectAllSystemScripts(System, AllScripts, OutSnapshot.bHadAnyGpuEmitter);
	OutSnapshot.ScriptStores.Reset();
	for (UNiagaraScript* Script : AllScripts)
	{
		if (!Script)
		{
			continue;
		}
		FSavedScriptStore StoreSnap;
		StoreSnap.Script = Script;
		CaptureStoreBytes(Script->RapidIterationParameters, StoreSnap.Params);
		OutSnapshot.ScriptStores.Add(MoveTemp(StoreSnap));
	}
}

bool RestoreSystemSnapshot(
	UNiagaraSystem& System,
	UPackage& Package,
	const FSystemBatchSnapshot& Snapshot,
	const TArray<TFunction<void()>>& RendererReverts,
	bool bUndoEditorTransaction,
	bool bAnyMutated,
	int32& InOutCompileRequests)
{
	for (int32 Idx = RendererReverts.Num() - 1; Idx >= 0; --Idx)
	{
		if (RendererReverts[Idx])
		{
			RendererReverts[Idx]();
		}
	}

	bool bUndoOk = true;
	if (bUndoEditorTransaction)
	{
		if (!GEditor || !GEditor->Trans)
		{
			bUndoOk = false;
		}
		else if (GEditor->Trans->IsActive())
		{
			// Nested inside an outer open transaction; never undo or cancel an outer caller's transaction.
			bUndoOk = !bAnyMutated;
		}
		else
		{
			// UTransBuffer stores undoable transactions in UndoBuffer[0 .. QueueLen - UndoCount - 1]
			// (verified against UE 5.8.3 EditorTransaction.cpp:1538-1566,1638 & Transactor.h:413,578,596,620).
			const int32 QueueLen = GEditor->Trans->GetQueueLength();
			const int32 UndoCount = GEditor->Trans->GetUndoCount();
			const int32 TopUndoIdx = QueueLen - UndoCount - 1;
			const FTransaction* TopTx = (TopUndoIdx >= 0 && TopUndoIdx < QueueLen)
				? GEditor->Trans->GetTransaction(TopUndoIdx)
				: nullptr;
			const FText ExpectedTitle = LOCTEXT("ApplyNiagaraBatch", "Apply Niagara Batch");
			if (TopTx && TopTx->GetTitle().EqualTo(ExpectedTitle))
			{
				bUndoOk = GEditor->Trans->CanUndo() && GEditor->UndoTransaction();
			}
			else
			{
				// UTransBuffer::End() automatically pops transactions that recorded zero UObject property diffs.
				// Never call UndoTransaction() when the top queue entry belongs to an unrelated prior user action.
				bUndoOk = true;
			}
		}
	}

	TSet<FGuid> HandlesToRemove;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (!Snapshot.InitialHandleIds.Contains(Handle.GetId()))
		{
			HandlesToRemove.Add(Handle.GetId());
		}
	}
	if (!HandlesToRemove.IsEmpty())
	{
		System.RemoveEmitterHandlesById(HandlesToRemove);
		if (UNiagaraSystemEditorData* SystemEditorData = Cast<UNiagaraSystemEditorData>(System.GetEditorData()))
		{
			SystemEditorData->SynchronizeOverviewGraphWithSystem(System);
		}
	}

	System.bFixedBounds = Snapshot.bSystemFixedBounds;
	System.SetFixedBounds(Snapshot.SystemFixedBounds);
	RestoreParameterStoreBytes(System.GetExposedParameters(), Snapshot.ExposedParams, /*bIsUserRedirectionStore=*/true);

	for (const FSavedEmitterConfig& Cfg : Snapshot.EmitterConfigs)
	{
		UNiagaraEmitter* Em = Cfg.Emitter.Get();
		FVersionedNiagaraEmitterData* Data = Em ? Em->GetEmitterData(Cfg.Version) : nullptr;
		if (!Em || !Data)
		{
			continue;
		}
		const bool bSpaceOrTargetChanged = (Data->bLocalSpace != Cfg.bLocalSpace || Data->SimTarget != Cfg.SimTarget || Data->bDeterminism != Cfg.bDeterminism);
		Data->bLocalSpace = Cfg.bLocalSpace;
		Data->SimTarget = Cfg.SimTarget;
		Data->CalculateBoundsMode = Cfg.BoundsMode;
		Data->FixedBounds = Cfg.FixedBounds;
		Data->bDeterminism = Cfg.bDeterminism;
		Data->RandomSeed = Cfg.RandomSeed;
		if (bSpaceOrTargetChanged && Data->GraphSource)
		{
			Data->GraphSource->MarkNotSynchronized(TEXT("BatchRollbackEmitterSettings"));
		}
	}

	for (const FSavedScriptStore& StoreSnap : Snapshot.ScriptStores)
	{
		if (UNiagaraScript* Script = StoreSnap.Script.Get())
		{
			RestoreParameterStoreBytes(Script->RapidIterationParameters, StoreSnap.Params, /*bIsUserRedirectionStore=*/false);
		}
	}

	++InOutCompileRequests;
	System.RequestCompile(false, nullptr, nullptr);
	System.WaitForCompilationComplete(Snapshot.bHadAnyGpuEmitter, false);

	const bool bClean = !System.HasOutstandingCompilationRequests(Snapshot.bHadAnyGpuEmitter);
	if (bUndoOk && bClean)
	{
		Package.SetDirtyFlag(Snapshot.bDirtyBefore);
	}
	return bUndoOk && bClean;
}

bool FindEditableEmitterData(
	UNiagaraSystem& System,
	const FString& EmitterName,
	UNiagaraEmitter*& OutEmitter,
	FVersionedNiagaraEmitterData*& OutData,
	FGuid& OutVersion,
	FString& OutDisplayName,
	TSharedPtr<FJsonObject>& OutError)
{
	OutEmitter = nullptr;
	OutData = nullptr;
	int32 Matches = 0;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (Handle.GetEmitterMode() != ENiagaraEmitterMode::Standard)
		{
			continue;
		}
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
		if (NamesEqualCI(EmitterName, HandleName) || (!UniqueName.IsEmpty() && NamesEqualCI(EmitterName, UniqueName)))
		{
			++Matches;
			OutEmitter = Instance.Emitter;
			OutData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			OutVersion = Instance.Version;
			OutDisplayName = HandleName;
		}
	}
	if (Matches == 0 || !OutEmitter || !OutData)
	{
		OutError = MakeBatchError(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("No standard editable emitter named '%s' found."), *EmitterName));
		return false;
	}
	if (Matches > 1)
	{
		OutError = MakeBatchError(TEXT("EMITTER_AMBIGUOUS"), FString::Printf(TEXT("Emitter name '%s' matched multiple handles."), *EmitterName));
		return false;
	}
	return true;
}

bool ReadVec3BoxBound(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector& OutVec)
{
	const TSharedPtr<FJsonObject>* Sub = nullptr;
	double X = 0.0, Y = 0.0, Z = 0.0;
	if (!Obj.IsValid() || !Obj->TryGetObjectField(Key, Sub) || !Sub || !Sub->IsValid()
		|| !(*Sub)->TryGetNumberField(TEXT("x"), X)
		|| !(*Sub)->TryGetNumberField(TEXT("y"), Y)
		|| !(*Sub)->TryGetNumberField(TEXT("z"), Z)
		|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
	{
		return false;
	}
	OutVec = FVector(X, Y, Z);
	return true;
}

void CollectLinkedKillWarningsFromOp(
	const FString& OpKind,
	const TSharedPtr<FJsonObject>& OpObj,
	int32 OpIndex,
	TArray<TSharedPtr<FJsonValue>>& InOutWarnings)
{
	if (OpKind != TEXT("set_module_input_source"))
	{
		return;
	}
	FString ModuleName, InputName;
	const TSharedPtr<FJsonObject>* Source = nullptr;
	if (!OpObj->TryGetStringField(TEXT("module_name"), ModuleName)
		|| !ModuleName.Contains(TEXT("kill"), ESearchCase::IgnoreCase)
		|| !OpObj->TryGetStringField(TEXT("input_name"), InputName)
		|| !OpObj->TryGetObjectField(TEXT("source"), Source) || !Source || !Source->IsValid())
	{
		return;
	}
	TArray<FString> Linked;
	TFunction<void(const TSharedPtr<FJsonObject>&)> Walk = [&](const TSharedPtr<FJsonObject>& Node)
	{
		if (!Node.IsValid()) return;
		FString Kind;
		Node->TryGetStringField(TEXT("kind"), Kind);
		if (Kind.Equals(TEXT("linked_parameter"), ESearchCase::IgnoreCase))
		{
			FString Param;
			if (Node->TryGetStringField(TEXT("parameter_name"), Param) && !Param.IsEmpty())
			{
				Linked.AddUnique(Param);
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if (Node->TryGetArrayField(TEXT("inputs"), Children) && Children)
		{
			for (const TSharedPtr<FJsonValue>& ChildVal : *Children)
			{
				const TSharedPtr<FJsonObject>* ChildObj = nullptr;
				const TSharedPtr<FJsonObject>* Nested = nullptr;
				if (ChildVal.IsValid() && ChildVal->TryGetObject(ChildObj) && ChildObj && *ChildObj
					&& (*ChildObj)->TryGetObjectField(TEXT("source"), Nested) && Nested && *Nested)
				{
					Walk(*Nested);
				}
			}
		}
	};
	Walk(*Source);
	for (const FString& Param : Linked)
	{
		TSharedRef<FJsonObject> Warn = MakeShared<FJsonObject>();
		Warn->SetNumberField(TEXT("op_index"), OpIndex);
		Warn->SetStringField(TEXT("code"), TEXT("PARAMETER_FEEDS_KILL_CONDITION"));
		Warn->SetStringField(TEXT("module"), ModuleName);
		Warn->SetStringField(TEXT("path"), FString::Printf(TEXT("%s -> %s.%s"), *Param, *ModuleName, *InputName));
		Warn->SetStringField(TEXT("message"), TEXT("This edit links a parameter into a kill condition; verify the comparison and resulting live particle count."));
		InOutWarnings.Add(MakeShared<FJsonValueObject>(Warn));
	}
}

FString MakeModuleKey(const FString& Emitter, const FString& Stage, const FString& Module)
{
	return FString::Printf(TEXT("%s|%s|%s"), *Emitter.ToLower(), *Stage.ToLower(), *Module.ToLower());
}

TSharedRef<FJsonObject> MakeCompactReceipt(int32 OpIndex, const FString& OpKind, const TSharedPtr<FJsonObject>& FullReceipt)
{
	TSharedRef<FJsonObject> Compact = MakeShared<FJsonObject>();
	Compact->SetNumberField(TEXT("op_index"), OpIndex);
	Compact->SetStringField(TEXT("op"), OpKind);
	if (!FullReceipt.IsValid())
	{
		return Compact;
	}
	for (const TCHAR* Key : {
		TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("module_index"),
		TEXT("input_name"), TEXT("input_type"), TEXT("storage"), TEXT("source_kind"),
		TEXT("param_name"), TEXT("resolved_param_name"), TEXT("param_type"),
		TEXT("renderer_index"), TEXT("renderer_class"), TEXT("property_name"),
		TEXT("previous_value"), TEXT("applied_value"), TEXT("default_value"),
		TEXT("key_count"), TEXT("replaced_existing_curve"), TEXT("value_changed"),
		TEXT("local_space"), TEXT("sim_target"), TEXT("enabled"),
		TEXT("emitter_handle_id"), TEXT("emitter_mode") })
	{
		if (FullReceipt->HasField(Key))
		{
			Compact->SetField(Key, FullReceipt->TryGetField(Key));
		}
	}
	return Compact;
}

struct FTouchedModuleRef
{
	FString EmitterName;
	FString StageLabel;
	FString ModuleName;
};

void BuildResolvedTouchedModulesCatalog(
	const FString& AssetPath,
	const TArray<FTouchedModuleRef>& TouchedModules,
	TArray<TSharedPtr<FJsonValue>>& OutCatalog)
{
	OutCatalog.Reset();
	TSet<FString> Seen;
	for (const FTouchedModuleRef& Ref : TouchedModules)
	{
		const FString Key = MakeModuleKey(Ref.EmitterName, Ref.StageLabel, Ref.ModuleName);
		if (Seen.Contains(Key))
		{
			continue;
		}
		Seen.Add(Key);

		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = AssetPath;
		Query.EmitterName = Ref.EmitterName;
		Query.StageLabel = Ref.StageLabel;
		Query.ModuleName = Ref.ModuleName;
		Query.MaxModules = 4;
		Query.MaxInputsPerModule = 64;

		TSharedPtr<FJsonObject> ReadOut;
		if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, ReadOut) || !ReadOut.IsValid())
		{
			continue;
		}

		auto ExtractFromStages = [&](const TArray<TSharedPtr<FJsonValue>>& Stages)
		{
			for (const TSharedPtr<FJsonValue>& StageVal : Stages)
			{
				const TSharedPtr<FJsonObject>* StageObj = nullptr;
				if (!StageVal.IsValid() || !StageVal->TryGetObject(StageObj) || !StageObj) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const TSharedPtr<FJsonValue>& ModVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* ModObj = nullptr;
					if (!ModVal.IsValid() || !ModVal->TryGetObject(ModObj) || !ModObj) continue;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!(*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;

					TArray<TSharedPtr<FJsonValue>> ActiveWritableInputs;
					for (const TSharedPtr<FJsonValue>& InVal : *Inputs)
					{
						const TSharedPtr<FJsonObject>* InObj = nullptr;
						if (!InVal.IsValid() || !InVal->TryGetObject(InObj) || !InObj) continue;
						bool bIsModuleInput = false;
						bool bIsStaticSwitch = false;
						bool bIsHiddenBySwitch = false;
						(*InObj)->TryGetBoolField(TEXT("is_module_input"), bIsModuleInput);
						(*InObj)->TryGetBoolField(TEXT("is_static_switch_input"), bIsStaticSwitch);
						(*InObj)->TryGetBoolField(TEXT("is_hidden"), bIsHiddenBySwitch);
						if ((!bIsModuleInput && !bIsStaticSwitch) || (bIsHiddenBySwitch && !bIsStaticSwitch))
						{
							continue;
						}
						TSharedRef<FJsonObject> PinSummary = MakeShared<FJsonObject>();
						FString PinName, PinType, WriteType, Source;
						(*InObj)->TryGetStringField(TEXT("name"), PinName);
						(*InObj)->TryGetStringField(TEXT("type"), PinType);
						(*InObj)->TryGetStringField(TEXT("write_type"), WriteType);
						(*InObj)->TryGetStringField(TEXT("source"), Source);
						PinSummary->SetStringField(TEXT("input_name"), PinName);
						PinSummary->SetStringField(TEXT("niagara_type"), PinType);
						PinSummary->SetStringField(TEXT("write_type"), WriteType);
						PinSummary->SetBoolField(TEXT("is_static_switch"), bIsStaticSwitch);
						PinSummary->SetStringField(TEXT("source"), Source);
						if ((*InObj)->HasField(TEXT("value")))
						{
							PinSummary->SetField(TEXT("value"), (*InObj)->TryGetField(TEXT("value")));
						}
						if ((*InObj)->HasField(TEXT("enum_choices")))
						{
							PinSummary->SetField(TEXT("enum_choices"), (*InObj)->TryGetField(TEXT("enum_choices")));
						}
						ActiveWritableInputs.Add(MakeShared<FJsonValueObject>(PinSummary));
					}

					TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
					Entry->SetStringField(TEXT("emitter_name"), Ref.EmitterName);
					Entry->SetStringField(TEXT("stage"), Ref.StageLabel);
					Entry->SetStringField(TEXT("module_name"), Ref.ModuleName);
					Entry->SetArrayField(TEXT("active_writable_inputs"), ActiveWritableInputs);
					OutCatalog.Add(MakeShared<FJsonValueObject>(Entry));
				}
			}
		};

		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (ReadOut->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters)
		{
			for (const TSharedPtr<FJsonValue>& EmVal : *Emitters)
			{
				const TSharedPtr<FJsonObject>* EmObj = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
				if (EmVal.IsValid() && EmVal->TryGetObject(EmObj) && EmObj && (*EmObj)->TryGetArrayField(TEXT("stages"), Stages) && Stages)
				{
					ExtractFromStages(*Stages);
				}
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* SysStages = nullptr;
		if (ReadOut->TryGetArrayField(TEXT("system_stages"), SysStages) && SysStages)
		{
			ExtractFromStages(*SysStages);
		}
	}
}
} // namespace

bool FVFXForgeNiagaraBatchOperations::ApplyBatch(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	const double StartTimeSeconds = FPlatformTime::Seconds();

	if (!IsInGameThread())
	{
		OutResult = MakeBatchError(TEXT("GAME_THREAD_REQUIRED"), TEXT("apply_niagara_batch must execute on the game thread."));
		return false;
	}
	if (!GEditor)
	{
		OutResult = MakeBatchError(TEXT("NO_EDITOR"), TEXT("GEditor is required for transactional Niagara batch editing."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}

	bool bSaveAsset = false;
	if (!Input->HasTypedField<EJson::Boolean>(TEXT("save_asset")) || !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	FString Phase = TEXT("auto");
	if (Input->HasField(TEXT("phase")))
	{
		if (!Input->TryGetStringField(TEXT("phase"), Phase) || Phase.IsEmpty())
		{
			OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("phase must be a string when supplied."));
			return false;
		}
		Phase = Phase.ToLower();
		if (Phase != TEXT("auto")
			&& Phase != TEXT("structure_and_switches")
			&& Phase != TEXT("parameters_and_renderers")
			&& Phase != TEXT("mixed"))
		{
			OutResult = MakeBatchError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("phase must be one of: auto, structure_and_switches, parameters_and_renderers, mixed."));
			return false;
		}
	}

	bool bCompactReceipts = true;
	if (Input->HasField(TEXT("compact_receipts"))
		&& (!Input->HasTypedField<EJson::Boolean>(TEXT("compact_receipts")) || !Input->TryGetBoolField(TEXT("compact_receipts"), bCompactReceipts)))
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("compact_receipts must be a boolean when supplied."));
		return false;
	}

	bool bIncludeStackIssues = true;
	if (Input->HasField(TEXT("include_stack_issues"))
		&& (!Input->HasTypedField<EJson::Boolean>(TEXT("include_stack_issues")) || !Input->TryGetBoolField(TEXT("include_stack_issues"), bIncludeStackIssues)))
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("include_stack_issues must be a boolean when supplied."));
		return false;
	}

	bool bAllowHiddenInputs = false;
	if (Input->HasField(TEXT("allow_hidden_inputs"))
		&& (!Input->HasTypedField<EJson::Boolean>(TEXT("allow_hidden_inputs")) || !Input->TryGetBoolField(TEXT("allow_hidden_inputs"), bAllowHiddenInputs)))
	{
		OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("allow_hidden_inputs must be a boolean when supplied."));
		return false;
	}

	bool bExplicitIncludeResolved = false;
	bool bIncludeResolvedInputs = false;
	if (Input->HasField(TEXT("include_resolved_inputs")))
	{
		if (!Input->HasTypedField<EJson::Boolean>(TEXT("include_resolved_inputs"))
			|| !Input->TryGetBoolField(TEXT("include_resolved_inputs"), bIncludeResolvedInputs))
		{
			OutResult = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("include_resolved_inputs must be a boolean when supplied."));
			return false;
		}
		bExplicitIncludeResolved = true;
	}

	const TArray<TSharedPtr<FJsonValue>>* Operations = nullptr;
	if (!Input->TryGetArrayField(TEXT("operations"), Operations) || !Operations || Operations->Num() < 1 || Operations->Num() > MaxBatchOperations)
	{
		OutResult = MakeBatchError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("operations must be a non-empty array of 1 to %d items."), MaxBatchOperations));
		return false;
	}

	VFXForgeNiagaraModuleTarget::FResolvedSystem Resolved;
	if (!VFXForgeNiagaraModuleTarget::ResolveSystemForEdit(AssetPath, Resolved, OutResult, /*AllowLive=*/false, bSaveAsset))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;
	System->EnsureFullyLoaded();

	if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*System, OutResult))
	{
		return false;
	}

	// Pre-validate every operation's JSON object and op name before opening any transaction.
	static const TSet<FString> Phase1Ops = {
		TEXT("add_module"), TEXT("add_stateless_emitter"), TEXT("set_module_enabled"), TEXT("set_static_switch"),
		TEXT("add_renderer"), TEXT("add_user_parameter"),
		TEXT("set_emitter_local_space"), TEXT("set_emitter_simulation")
	};
	static const TSet<FString> Phase2Ops = {
		TEXT("set_module_input"), TEXT("set_module_input_curve"),
		TEXT("set_module_input_source"), TEXT("set_module_input_random_range"),
		TEXT("set_renderer_property"), TEXT("set_user_parameter_default"),
		TEXT("set_emitter_randomness")
	};

	for (int32 Idx = 0; Idx < Operations->Num(); ++Idx)
	{
		const TSharedPtr<FJsonObject>* OpObj = nullptr;
		FString OpKind;
		if (!(*Operations)[Idx].IsValid()
			|| !(*Operations)[Idx]->TryGetObject(OpObj) || !OpObj || !OpObj->IsValid()
			|| !(*OpObj)->TryGetStringField(TEXT("op"), OpKind) || OpKind.IsEmpty())
		{
			OutResult = MakeBatchError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("Operation %d must be a JSON object with a non-empty 'op' string."), Idx));
			OutResult->SetNumberField(TEXT("failed_op_index"), Idx);
			return false;
		}
		const FString LowerOp = OpKind.ToLower();
		if (!Phase1Ops.Contains(LowerOp) && !Phase2Ops.Contains(LowerOp))
		{
			OutResult = MakeBatchError(
				TEXT("UNSUPPORTED_BATCH_OP"),
				FString::Printf(TEXT("Operation %d has unsupported op '%s'."), Idx, *OpKind));
			OutResult->SetNumberField(TEXT("failed_op_index"), Idx);
			OutResult->SetStringField(TEXT("failed_op_kind"), LowerOp);
			return false;
		}
		if (Phase == TEXT("structure_and_switches") && !Phase1Ops.Contains(LowerOp) && LowerOp != TEXT("set_module_input"))
		{
			OutResult = MakeBatchError(
				TEXT("PHASE_MISMATCH"),
				FString::Printf(TEXT("Operation %d ('%s') is a Phase 2 value/curve/renderer edit, which is not permitted when phase='structure_and_switches'."), Idx, *LowerOp));
			OutResult->SetNumberField(TEXT("failed_op_index"), Idx);
			OutResult->SetStringField(TEXT("failed_op_kind"), LowerOp);
			return false;
		}
		if (Phase == TEXT("parameters_and_renderers") && Phase1Ops.Contains(LowerOp))
		{
			OutResult = MakeBatchError(
				TEXT("PHASE_MISMATCH"),
				FString::Printf(TEXT("Operation %d ('%s') is a Phase 1 structural/switch edit, which is not permitted when phase='parameters_and_renderers'."), Idx, *LowerOp));
			OutResult->SetNumberField(TEXT("failed_op_index"), Idx);
			OutResult->SetStringField(TEXT("failed_op_kind"), LowerOp);
			return false;
		}
	}

	FSystemBatchSnapshot SystemSnapshot;
	CaptureSystemSnapshot(*System, *Package, SystemSnapshot);

	int32 CompileRequests = 0;
	int32 ObservedCompileCompletions = 0;
	const FDelegateHandle CompileDelegate = System->OnSystemCompiled().AddLambda(
		[&ObservedCompileCompletions](UNiagaraSystem*) { ++ObservedCompileCompletions; });
	ON_SCOPE_EXIT { System->OnSystemCompiled().Remove(CompileDelegate); };

	struct FPendingVerifyItem
	{
		int32 OpIndex = INDEX_NONE;
		FString OpKind;
		TFunction<bool(FString& OutCode, FString& OutMessage)> VerifyFn;
	};

	struct FWrittenRuntimeInputCheck
	{
		int32 OpIndex = INDEX_NONE;
		FString OpKind;
		FString EmitterName;
		FString StageLabel;
		FString ModuleName;
		FString InputName;
	};

	TArray<FPendingVerifyItem> Verifiers;
	TArray<FWrittenRuntimeInputCheck> WrittenRuntimeInputs;
	TArray<TFunction<void()>> RendererReverts;
	TArray<TSharedPtr<FJsonValue>> Receipts;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	TArray<FTouchedModuleRef> TopologyTouchedModules;
	TSet<FString> TopologyChangedModuleKeys;

	bool bForceFullCompile = false;
	bool bAnyMutated = false;
	int32 FailedOpIndex = INDEX_NONE;
	FString FailedOpKind;
	TSharedPtr<FJsonObject> PreCompileFailure;

	{
		FScopedTransaction BatchTransaction(LOCTEXT("ApplyNiagaraBatch", "Apply Niagara Batch"));
		System->Modify();
		if (UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData()))
		{
			EditorData->Modify();
			if (UEdGraph* Overview = EditorData->GetSystemOverviewGraph())
			{
				Overview->Modify();
			}
		}

		for (int32 Idx = 0; Idx < Operations->Num(); ++Idx)
		{
			const TSharedPtr<FJsonObject> RawOp = (*Operations)[Idx]->AsObject();
			FString OpKind;
			RawOp->TryGetStringField(TEXT("op"), OpKind);
			OpKind = OpKind.ToLower();

			// Construct canonical sub-request with asset_path and save_asset=false (batch owns final save).
			TSharedRef<FJsonObject> SubInput = MakeShared<FJsonObject>();
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : RawOp->Values)
			{
				if (!Pair.Key.Equals(TEXT("op"), ESearchCase::IgnoreCase)
					&& !Pair.Key.Equals(TEXT("asset_path"), ESearchCase::IgnoreCase)
					&& !Pair.Key.Equals(TEXT("save_asset"), ESearchCase::IgnoreCase)
					&& !Pair.Key.Equals(TEXT("allow_live_editor"), ESearchCase::IgnoreCase))
				{
					SubInput->SetField(Pair.Key, Pair.Value);
				}
			}
			SubInput->SetStringField(TEXT("asset_path"), System->GetPathName());
			SubInput->SetBoolField(TEXT("save_asset"), false);

			// Phase-separation check in 'auto' mode: block writing non-static Phase 2 values onto a module
			// whose topology or static switches changed earlier in this same uncompiled batch.
			if (Phase == TEXT("auto")
				&& (OpKind == TEXT("set_module_input_curve")
					|| OpKind == TEXT("set_module_input_source")
					|| OpKind == TEXT("set_module_input_random_range")))
			{
				FString Em, St, Mod;
				SubInput->TryGetStringField(TEXT("emitter_name"), Em);
				SubInput->TryGetStringField(TEXT("stage"), St);
				SubInput->TryGetStringField(TEXT("module_name"), Mod);
				if (TopologyChangedModuleKeys.Contains(MakeModuleKey(Em, St, Mod)))
				{
					FailedOpIndex = Idx;
					FailedOpKind = OpKind;
					PreCompileFailure = MakeBatchError(
						TEXT("PHASE_SEPARATION_REQUIRED"),
						FString::Printf(
							TEXT("Operation %d ('%s') writes to module '%s', which was added or had a static switch changed earlier in this batch. Commit Phase 1 first (include_resolved_inputs=true) to inspect exact post-switch pins, or pass phase='mixed' when exact pin names are already verified."),
							Idx, *OpKind, *Mod));
					break;
				}
			}

			TSharedPtr<FJsonObject> OpReceipt;
			TFunction<bool(FString&, FString&)> OpVerifier;
			bool bOpOk = false;

			if (OpKind == TEXT("add_module"))
			{
				bOpOk = FVFXForgeNiagaraStructureOperations::AddModule(SubInput, OpReceipt, &OpVerifier);
				if (bOpOk && OpReceipt.IsValid())
				{
					FString Em, St, Mod;
					OpReceipt->TryGetStringField(TEXT("emitter_name"), Em);
					OpReceipt->TryGetStringField(TEXT("stage"), St);
					OpReceipt->TryGetStringField(TEXT("module_name"), Mod);
					TopologyTouchedModules.Add({ Em, St, Mod });
					TopologyChangedModuleKeys.Add(MakeModuleKey(Em, St, Mod));
				}
			}
			else if (OpKind == TEXT("set_module_enabled"))
			{
				bOpOk = FVFXForgeNiagaraStructureOperations::SetModuleEnabled(SubInput, OpReceipt, &OpVerifier);
				if (bOpOk)
				{
					FString Em, St, Mod;
					SubInput->TryGetStringField(TEXT("emitter_name"), Em);
					SubInput->TryGetStringField(TEXT("stage"), St);
					SubInput->TryGetStringField(TEXT("module_name"), Mod);
					if (!Em.IsEmpty() && !St.IsEmpty() && !Mod.IsEmpty())
					{
						TopologyTouchedModules.Add({ Em, St, Mod });
					}
				}
			}
			else if (OpKind == TEXT("set_static_switch") || OpKind == TEXT("set_module_input"))
			{
				bool bIsStaticSwitch = false;
				FString Em, St, Mod;
				SubInput->TryGetStringField(TEXT("emitter_name"), Em);
				SubInput->TryGetStringField(TEXT("stage"), St);
				SubInput->TryGetStringField(TEXT("module_name"), Mod);

				bOpOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
					SubInput, OpReceipt, /*bDeferCompilation=*/true, &OpVerifier, &bIsStaticSwitch);
				if (bOpOk)
				{
					if (OpKind == TEXT("set_static_switch") && !bIsStaticSwitch)
					{
						bOpOk = false;
						OpReceipt = MakeBatchError(
							TEXT("NOT_STATIC_SWITCH"),
							TEXT("set_static_switch requires a compile-time static switch pin; use set_module_input for runtime inputs."));
					}
					else if (Phase == TEXT("structure_and_switches") && !bIsStaticSwitch)
					{
						bOpOk = false;
						OpReceipt = MakeBatchError(
							TEXT("PHASE_MISMATCH"),
							TEXT("Non-static runtime module inputs belong to Phase 2 (parameters_and_renderers), not structure_and_switches."));
					}
					else if (Phase == TEXT("parameters_and_renderers") && bIsStaticSwitch)
					{
						bOpOk = false;
						OpReceipt = MakeBatchError(
							TEXT("PHASE_MISMATCH"),
							TEXT("Static switches alter available child pins and belong to Phase 1 (structure_and_switches)."));
					}
					else if (Phase == TEXT("auto") && !bIsStaticSwitch && TopologyChangedModuleKeys.Contains(MakeModuleKey(Em, St, Mod)))
					{
						bOpOk = false;
						OpReceipt = MakeBatchError(
							TEXT("PHASE_SEPARATION_REQUIRED"),
							FString::Printf(
								TEXT("Operation %d writes a runtime literal on module '%s', which was added or had a static switch changed earlier in this batch. Commit Phase 1 first to verify post-switch pin names, or pass phase='mixed'."),
								Idx, *Mod));
					}
					else if (bIsStaticSwitch)
					{
						FString CanonEm = Em, CanonSt = St, CanonMod = Mod;
						if (OpReceipt.IsValid())
						{
							OpReceipt->TryGetStringField(TEXT("emitter_name"), CanonEm);
							OpReceipt->TryGetStringField(TEXT("stage"), CanonSt);
							OpReceipt->TryGetStringField(TEXT("module_name"), CanonMod);
						}
						TopologyTouchedModules.Add({ CanonEm, CanonSt, CanonMod });
						TopologyChangedModuleKeys.Add(MakeModuleKey(CanonEm, CanonSt, CanonMod));
					}
					else
					{
						FString InName;
						SubInput->TryGetStringField(TEXT("input_name"), InName);
						WrittenRuntimeInputs.Add({ Idx, OpKind, Em, St, Mod, InName });
					}
				}
			}
			else if (OpKind == TEXT("set_module_input_curve"))
			{
				bool bCurveForce = false;
				bOpOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(SubInput, OpReceipt, &OpVerifier, &bCurveForce);
				bForceFullCompile = bForceFullCompile || bCurveForce;
				if (bOpOk)
				{
					FString Em, St, Mod, InName;
					SubInput->TryGetStringField(TEXT("emitter_name"), Em);
					SubInput->TryGetStringField(TEXT("stage"), St);
					SubInput->TryGetStringField(TEXT("module_name"), Mod);
					SubInput->TryGetStringField(TEXT("input_name"), InName);
					WrittenRuntimeInputs.Add({ Idx, OpKind, Em, St, Mod, InName });
				}
			}
			else if (OpKind == TEXT("set_module_input_source"))
			{
				bOpOk = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(SubInput, OpReceipt, &OpVerifier);
				if (bOpOk)
				{
					CollectLinkedKillWarningsFromOp(OpKind, SubInput, Idx, Warnings);
					FString Em, St, Mod, InName;
					SubInput->TryGetStringField(TEXT("emitter_name"), Em);
					SubInput->TryGetStringField(TEXT("stage"), St);
					SubInput->TryGetStringField(TEXT("module_name"), Mod);
					SubInput->TryGetStringField(TEXT("input_name"), InName);
					WrittenRuntimeInputs.Add({ Idx, OpKind, Em, St, Mod, InName });
				}
			}
			else if (OpKind == TEXT("set_module_input_random_range"))
			{
				bOpOk = FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(SubInput, OpReceipt, &OpVerifier);
				if (bOpOk)
				{
					FString Em, St, Mod, InName;
					SubInput->TryGetStringField(TEXT("emitter_name"), Em);
					SubInput->TryGetStringField(TEXT("stage"), St);
					SubInput->TryGetStringField(TEXT("module_name"), Mod);
					SubInput->TryGetStringField(TEXT("input_name"), InName);
					WrittenRuntimeInputs.Add({ Idx, OpKind, Em, St, Mod, InName });
				}
			}
			else if (OpKind == TEXT("add_renderer"))
			{
				bOpOk = FVFXForgeNiagaraRendererOperations::AddRenderer(SubInput, OpReceipt, &OpVerifier);
			}
			else if (OpKind == TEXT("add_stateless_emitter"))
			{
				bOpOk = FVFXForgeNiagara59Features::AddStatelessEmitter(SubInput, OpReceipt, &OpVerifier);
			}
			else if (OpKind == TEXT("set_renderer_property"))
			{
				TFunction<void()> RevertFn;
				bOpOk = FVFXForgeNiagaraRendererOperations::SetRendererProperty(SubInput, OpReceipt, &OpVerifier, &RevertFn);
				if (bOpOk && RevertFn)
				{
					RendererReverts.Add(MoveTemp(RevertFn));
				}
			}
			else if (OpKind == TEXT("add_user_parameter"))
			{
				bOpOk = FVFXForgeNiagaraUserParameterOperations::AddUserParameter(SubInput, OpReceipt, &OpVerifier);
			}
			else if (OpKind == TEXT("set_user_parameter_default"))
			{
				bOpOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(SubInput, OpReceipt, &OpVerifier);
			}
			else if (OpKind == TEXT("set_emitter_local_space"))
			{
				FString EmitterName;
				bool bLocalSpace = false;
				if (!SubInput->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
					|| !SubInput->HasTypedField<EJson::Boolean>(TEXT("local_space"))
					|| !SubInput->TryGetBoolField(TEXT("local_space"), bLocalSpace))
				{
					OpReceipt = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("set_emitter_local_space requires emitter_name and boolean local_space."));
				}
				else
				{
					UNiagaraEmitter* Em = nullptr;
					FVersionedNiagaraEmitterData* Data = nullptr;
					FGuid Ver;
					FString DispName;
					if (FindEditableEmitterData(*System, EmitterName, Em, Data, Ver, DispName, OpReceipt))
					{
						Em->Modify();
						const bool bPrev = Data->bLocalSpace;
						Data->bLocalSpace = bLocalSpace;
						if (bPrev != bLocalSpace && Data->GraphSource)
						{
							Data->GraphSource->MarkNotSynchronized(TEXT("BatchSetEmitterLocalSpace"));
						}
						TWeakObjectPtr<UNiagaraEmitter> WeakEm(Em);
						OpVerifier = [WeakEm, Ver, bLocalSpace, DispName](FString& OutCode, FString& OutMessage) -> bool
						{
							UNiagaraEmitter* LiveEm = WeakEm.Get();
							const FVersionedNiagaraEmitterData* LiveData = LiveEm ? LiveEm->GetEmitterData(Ver) : nullptr;
							if (!LiveData || LiveData->bLocalSpace != bLocalSpace)
							{
								OutCode = TEXT("VALUE_NOT_PERSISTED");
								OutMessage = FString::Printf(TEXT("Emitter %s local_space did not persist after batch compilation."), *DispName);
								return false;
							}
							return true;
						};
						OpReceipt = MakeShared<FJsonObject>();
						OpReceipt->SetBoolField(TEXT("success"), true);
						OpReceipt->SetStringField(TEXT("emitter_name"), DispName);
						OpReceipt->SetBoolField(TEXT("local_space"), bLocalSpace);
						OpReceipt->SetBoolField(TEXT("value_changed"), bPrev != bLocalSpace);
						bOpOk = true;
					}
				}
			}
			else if (OpKind == TEXT("set_emitter_simulation"))
			{
				FString EmitterName, SimTargetStr;
				if (!SubInput->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
					|| !SubInput->TryGetStringField(TEXT("sim_target"), SimTargetStr) || SimTargetStr.IsEmpty())
				{
					OpReceipt = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("set_emitter_simulation requires emitter_name and sim_target (CPUSim | GPUComputeSim)."));
				}
				else if (!SimTargetStr.Equals(TEXT("CPUSim"), ESearchCase::IgnoreCase)
					&& !SimTargetStr.Equals(TEXT("GPUComputeSim"), ESearchCase::IgnoreCase))
				{
					OpReceipt = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("sim_target must be CPUSim or GPUComputeSim."));
				}
				else
				{
					const ENiagaraSimTarget TargetSim = SimTargetStr.Equals(TEXT("GPUComputeSim"), ESearchCase::IgnoreCase)
						? ENiagaraSimTarget::GPUComputeSim
						: ENiagaraSimTarget::CPUSim;
					const bool bHasBounds = SubInput->HasField(TEXT("min")) || SubInput->HasField(TEXT("max"));
					FVector MinBound = FVector::ZeroVector, MaxBound = FVector::ZeroVector;
					bool bBoundsValid = true;
					if (TargetSim == ENiagaraSimTarget::GPUComputeSim || bHasBounds)
					{
						bBoundsValid = ReadVec3BoxBound(SubInput, TEXT("min"), MinBound)
							&& ReadVec3BoxBound(SubInput, TEXT("max"), MaxBound)
							&& MinBound.X < MaxBound.X && MinBound.Y < MaxBound.Y && MinBound.Z < MaxBound.Z;
					}
					if (!bBoundsValid)
					{
						OpReceipt = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("GPUComputeSim or explicit bounds require finite min and max with min < max on all axes."));
					}
					else
					{
						UNiagaraEmitter* Em = nullptr;
						FVersionedNiagaraEmitterData* Data = nullptr;
						FGuid Ver;
						FString DispName;
						if (FindEditableEmitterData(*System, EmitterName, Em, Data, Ver, DispName, OpReceipt))
						{
							Em->Modify();
							const ENiagaraSimTarget PrevSim = Data->SimTarget;
							Data->SimTarget = TargetSim;
							if (TargetSim == ENiagaraSimTarget::GPUComputeSim || bHasBounds)
							{
								Data->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
								Data->FixedBounds = FBox(MinBound, MaxBound);
								bool bApplySys = false;
								if (SubInput->TryGetBoolField(TEXT("apply_system_fixed_bounds"), bApplySys) && bApplySys)
								{
									System->bFixedBounds = true;
									System->SetFixedBounds(FBox(MinBound, MaxBound));
								}
							}
							if (Data->GraphSource)
							{
								Data->GraphSource->MarkNotSynchronized(TEXT("BatchSetEmitterSimulation"));
							}
							TWeakObjectPtr<UNiagaraEmitter> WeakEm(Em);
							OpVerifier = [WeakEm, Ver, TargetSim, DispName](FString& OutCode, FString& OutMessage) -> bool
							{
								UNiagaraEmitter* LiveEm = WeakEm.Get();
								const FVersionedNiagaraEmitterData* LiveData = LiveEm ? LiveEm->GetEmitterData(Ver) : nullptr;
								if (!LiveData || LiveData->SimTarget != TargetSim)
								{
									OutCode = TEXT("VALUE_NOT_PERSISTED");
									OutMessage = FString::Printf(TEXT("Emitter %s sim_target did not persist after batch compilation."), *DispName);
									return false;
								}
								return true;
							};
							OpReceipt = MakeShared<FJsonObject>();
							OpReceipt->SetBoolField(TEXT("success"), true);
							OpReceipt->SetStringField(TEXT("emitter_name"), DispName);
							OpReceipt->SetStringField(TEXT("sim_target"), TargetSim == ENiagaraSimTarget::GPUComputeSim ? TEXT("GPUComputeSim") : TEXT("CPUSim"));
							OpReceipt->SetBoolField(TEXT("value_changed"), PrevSim != TargetSim || bHasBounds);
							bOpOk = true;
						}
					}
				}
			}
			else if (OpKind == TEXT("set_emitter_randomness"))
			{
				FString EmitterName;
				const bool bHasDet = SubInput->HasField(TEXT("determinism"));
				const bool bHasSeed = SubInput->HasField(TEXT("random_seed"));
				bool bDet = false;
				double SeedNum = 0.0;
				if (!SubInput->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
					|| (!bHasDet && !bHasSeed)
					|| (bHasDet && (!SubInput->HasTypedField<EJson::Boolean>(TEXT("determinism")) || !SubInput->TryGetBoolField(TEXT("determinism"), bDet)))
					|| (bHasSeed && (!SubInput->TryGetNumberField(TEXT("random_seed"), SeedNum) || !FMath::IsFinite(SeedNum) || FMath::FloorToDouble(SeedNum) != SeedNum || SeedNum < static_cast<double>(MIN_int32) || SeedNum > static_cast<double>(MAX_int32))))
				{
					OpReceipt = MakeBatchError(TEXT("INVALID_ARGUMENT"), TEXT("set_emitter_randomness requires emitter_name and valid boolean determinism and/or int32 random_seed."));
				}
				else
				{
					UNiagaraEmitter* Em = nullptr;
					FVersionedNiagaraEmitterData* Data = nullptr;
					FGuid Ver;
					FString DispName;
					if (FindEditableEmitterData(*System, EmitterName, Em, Data, Ver, DispName, OpReceipt))
					{
						Em->Modify();
						const bool TargetDet = bHasDet ? bDet : Data->bDeterminism;
						const int32 TargetSeed = bHasSeed ? static_cast<int32>(SeedNum) : Data->RandomSeed;
						const bool bDetChanged = (Data->bDeterminism != TargetDet);
						Data->bDeterminism = TargetDet;
						Data->RandomSeed = TargetSeed;
						if (bDetChanged && Data->GraphSource)
						{
							Data->GraphSource->MarkNotSynchronized(TEXT("BatchSetEmitterRandomness"));
						}
						TWeakObjectPtr<UNiagaraEmitter> WeakEm(Em);
						OpVerifier = [WeakEm, Ver, TargetDet, TargetSeed, DispName](FString& OutCode, FString& OutMessage) -> bool
						{
							UNiagaraEmitter* LiveEm = WeakEm.Get();
							const FVersionedNiagaraEmitterData* LiveData = LiveEm ? LiveEm->GetEmitterData(Ver) : nullptr;
							if (!LiveData || LiveData->bDeterminism != TargetDet || LiveData->RandomSeed != TargetSeed)
							{
								OutCode = TEXT("VALUE_NOT_PERSISTED");
								OutMessage = FString::Printf(TEXT("Emitter %s randomness settings did not persist after batch compilation."), *DispName);
								return false;
							}
							return true;
						};
						OpReceipt = MakeShared<FJsonObject>();
						OpReceipt->SetBoolField(TEXT("success"), true);
						OpReceipt->SetStringField(TEXT("emitter_name"), DispName);
						OpReceipt->SetBoolField(TEXT("determinism"), TargetDet);
						OpReceipt->SetNumberField(TEXT("random_seed"), TargetSeed);
						bOpOk = true;
					}
				}
			}

			if (!bOpOk)
			{
				FailedOpIndex = Idx;
				FailedOpKind = OpKind;
				PreCompileFailure = OpReceipt.IsValid()
					? OpReceipt
					: MakeBatchError(TEXT("APPLY_FAILED"), FString::Printf(TEXT("Batch operation %d ('%s') failed."), Idx, *OpKind));
				break;
			}

			bAnyMutated = true;
			if (OpVerifier)
			{
				Verifiers.Add({ Idx, OpKind, MoveTemp(OpVerifier) });
			}
			Receipts.Add(MakeShared<FJsonValueObject>(
				bCompactReceipts ? MakeCompactReceipt(Idx, OpKind, OpReceipt) : OpReceipt.ToSharedRef()));
		}
	} // BatchTransaction closes here so GEditor->UndoTransaction() can undo atomically if needed.

	auto FailAndRollback = [&](
		int32 FailIdx,
		const FString& FailKind,
		const FString& Code,
		const FString& Message,
		const TSharedPtr<FJsonObject>& CauseDetail) -> bool
	{
		const bool bRolledBack = RestoreSystemSnapshot(
			*System,
			*Package,
			SystemSnapshot,
			RendererReverts,
			/*bUndoEditorTransaction=*/true,
			bAnyMutated,
			CompileRequests);

		OutResult = MakeBatchError(Code, Message);
		if (FailIdx != INDEX_NONE)
		{
			OutResult->SetNumberField(TEXT("failed_op_index"), FailIdx);
		}
		if (!FailKind.IsEmpty())
		{
			OutResult->SetStringField(TEXT("failed_op_kind"), FailKind);
		}
		if (CauseDetail.IsValid())
		{
			OutResult->SetObjectField(TEXT("failed_op_cause"), CauseDetail);
		}
		OutResult->SetBoolField(TEXT("rollback_attempted"), true);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		OutResult->SetNumberField(TEXT("completed_in_memory_ops_before_failure"), Receipts.Num());
		OutResult->SetNumberField(TEXT("batch_compile_request_count"), CompileRequests);
		OutResult->SetNumberField(TEXT("observed_system_compile_completions"), ObservedCompileCompletions);
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
		return false;
	};

	if (PreCompileFailure.IsValid())
	{
		FString ErrCode = TEXT("BATCH_OP_FAILED");
		FString ErrMsg = TEXT("A batch operation failed before compilation.");
		PreCompileFailure->TryGetStringField(TEXT("error_code"), ErrCode);
		PreCompileFailure->TryGetStringField(TEXT("error_message"), ErrMsg);
		return FailAndRollback(FailedOpIndex, FailedOpKind, ErrCode, ErrMsg, PreCompileFailure);
	}

	// Shared ONE-TIME compilation across all operations in the batch!
	TArray<UNiagaraScript*> AllScripts;
	bool bAnyGpuNow = false;
	CollectAllSystemScripts(*System, AllScripts, bAnyGpuNow);

	++CompileRequests;
	System->RequestCompile(bForceFullCompile, nullptr, nullptr);
	System->WaitForCompilationComplete(bAnyGpuNow, false);

	if (System->HasOutstandingCompilationRequests(bAnyGpuNow))
	{
		return FailAndRollback(
			INDEX_NONE,
			TEXT("compile"),
			TEXT("COMPILE_PENDING"),
			TEXT("Niagara compilation remained pending after batch edits; all edits were rolled back."),
			nullptr);
	}

	FString CompileErrorDetail;
	for (const UNiagaraScript* Script : AllScripts)
	{
		if (VFXForgeNiagaraModuleTarget::ScriptCompileFailed(Script, CompileErrorDetail))
		{
			return FailAndRollback(
				INDEX_NONE,
				TEXT("compile"),
				TEXT("COMPILE_ERRORS"),
				FString::Printf(TEXT("Niagara compilation reported errors after batch edits (%s); all edits were rolled back."), *CompileErrorDetail),
				nullptr);
		}
	}

	// Post-Compile Multi-Invariant Verification (Pruned Dead-Input Check, Curve Key Retention, Renderer Retention, Topology Check)
	for (const FPendingVerifyItem& Item : Verifiers)
	{
		FString VerifyCode, VerifyMessage;
		if (!Item.VerifyFn(VerifyCode, VerifyMessage))
		{
			TSharedRef<FJsonObject> VerifyCause = MakeBatchError(
				VerifyCode.IsEmpty() ? TEXT("VALUE_NOT_PERSISTED") : VerifyCode,
				VerifyMessage);
			VerifyCause->SetNumberField(TEXT("op_index"), Item.OpIndex);
			VerifyCause->SetStringField(TEXT("op"), Item.OpKind);
			return FailAndRollback(
				Item.OpIndex,
				Item.OpKind,
				VerifyCode.IsEmpty() ? TEXT("VALUE_NOT_PERSISTED") : VerifyCode,
				FString::Printf(TEXT("Post-compile verification failed at operation %d ('%s'): %s All batch edits were rolled back."),
					Item.OpIndex, *Item.OpKind, *VerifyMessage),
				VerifyCause);
		}
	}

	// Post-Compile Dead-Input Static-Switch Lint (catches runtime Module.* writes that UE 5.8 Editor keeps
	// in RapidIterationParameters as UI slider backups even though an inactive static switch compiles them out!).
	if (!bAllowHiddenInputs && !WrittenRuntimeInputs.IsEmpty())
	{
		for (const FWrittenRuntimeInputCheck& CheckItem : WrittenRuntimeInputs)
		{
			VFXForgeNiagaraModuleTarget::FResolvedModule ResolvedMod;
			TSharedPtr<FJsonObject> ResolveErr;
			if (!VFXForgeNiagaraModuleTarget::ResolveModule(
				*System,
				CheckItem.EmitterName,
				CheckItem.StageLabel,
				CheckItem.ModuleName,
				ResolvedMod,
				ResolveErr) || !ResolvedMod.ModuleNode)
			{
				continue;
			}

			TArray<FNiagaraVariable> AllVars;
			TSet<FNiagaraVariable> HiddenVars;
			const FCompileConstantResolver Resolver = ResolvedMod.Emitter.Emitter
				? FCompileConstantResolver(ResolvedMod.Emitter, ResolvedMod.Stage.Usage)
				: FCompileConstantResolver(System, ResolvedMod.Stage.Usage);
			FNiagaraStackGraphUtilities::GetStackFunctionInputs(
				*ResolvedMod.ModuleNode,
				AllVars,
				HiddenVars,
				Resolver,
				FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
				/*bIgnoreDisabled=*/true);

			for (const FNiagaraVariable& HiddenVar : HiddenVars)
			{
				if (HiddenVar.GetType().IsStatic())
				{
					continue;
				}
				const FNiagaraParameterHandle Handle(HiddenVar.GetName());
				const FString FullName = HiddenVar.GetName().ToString();
				const FString ShortName = Handle.GetName().ToString();
				if (NamesEqualCI(CheckItem.InputName, FullName)
					|| (!CheckItem.InputName.Contains(TEXT(".")) && NamesEqualCI(CheckItem.InputName, ShortName)))
				{
					const FString DeadMsg = FString::Printf(
						TEXT("Runtime input '%s' on module '%s' (%s.%s) is gated off / hidden by an inactive static switch after compilation and has zero runtime effect. Enable its parent static switch in Phase 1 first (or pass allow_hidden_inputs=true)."),
						*FullName, *ResolvedMod.ModuleNode->GetFunctionName(), *ResolvedMod.EmitterDisplayName, *ResolvedMod.Stage.Label);
					TSharedRef<FJsonObject> DeadCause = MakeBatchError(TEXT("DEAD_INPUT_HIDDEN_BY_SWITCH"), DeadMsg);
					DeadCause->SetNumberField(TEXT("op_index"), CheckItem.OpIndex);
					DeadCause->SetStringField(TEXT("op"), CheckItem.OpKind);
					DeadCause->SetStringField(TEXT("emitter_name"), ResolvedMod.EmitterDisplayName);
					DeadCause->SetStringField(TEXT("stage"), ResolvedMod.Stage.Label);
					DeadCause->SetStringField(TEXT("module_name"), ResolvedMod.ModuleNode->GetFunctionName());
					DeadCause->SetStringField(TEXT("input_name"), FullName);
					return FailAndRollback(
						CheckItem.OpIndex,
						CheckItem.OpKind,
						TEXT("DEAD_INPUT_HIDDEN_BY_SWITCH"),
						FString::Printf(TEXT("Post-compile Dead-Input lint failed at operation %d ('%s'): %s All batch edits were rolled back."),
							CheckItem.OpIndex, *CheckItem.OpKind, *DeadMsg),
						DeadCause);
				}
			}
		}
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			return FailAndRollback(
				INDEX_NONE,
				TEXT("save"),
				TEXT("SAVE_FAILED"),
				TEXT("Saving the Niagara System package failed after batch compilation; all edits were rolled back."),
				nullptr);
		}
	}

	const bool bShouldEmitResolved = bExplicitIncludeResolved
		? bIncludeResolvedInputs
		: (TopologyTouchedModules.Num() > 0);

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("phase"), Phase);
	OutResult->SetNumberField(TEXT("operation_count"), Operations->Num());
	OutResult->SetNumberField(TEXT("verified_invariant_count"), Verifiers.Num());
	OutResult->SetNumberField(TEXT("batch_compile_request_count"), CompileRequests);
	OutResult->SetNumberField(TEXT("observed_system_compile_completions"), ObservedCompileCompletions);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	OutResult->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartTimeSeconds) * 1000.0);
	OutResult->SetArrayField(TEXT("receipts"), Receipts);
	if (!Warnings.IsEmpty())
	{
		OutResult->SetArrayField(TEXT("warnings"), Warnings);
	}

	if (bShouldEmitResolved && !TopologyTouchedModules.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> ResolvedCatalog;
		BuildResolvedTouchedModulesCatalog(System->GetPathName(), TopologyTouchedModules, ResolvedCatalog);
		OutResult->SetArrayField(TEXT("resolved_touched_modules"), ResolvedCatalog);
	}

	if (bIncludeStackIssues)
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
