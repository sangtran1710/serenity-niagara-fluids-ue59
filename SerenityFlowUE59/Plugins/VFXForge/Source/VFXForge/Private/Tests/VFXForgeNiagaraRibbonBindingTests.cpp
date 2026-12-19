#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraConstants.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraRendererOperations.h"

namespace VFXForgeRibbonBindingTest
{
const TCHAR* FloatCanonical = TEXT("Particles.CustomLinkOrder");
const TCHAR* IntCanonical = TEXT("Particles.CustomLinkOrderInt");
const TCHAR* EmitterName = TEXT("LinkOrder");

struct FFixture
{
	FString ScratchFolder;
	UPackage* SystemPackage = nullptr;
	UPackage* EmitterPackage = nullptr;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* SourceEmitter = nullptr;
	bool bAttributesAuthored = false;

	FFixture()
	{
		ScratchFolder = FString::Printf(
			TEXT("/Game/VFXForge/Tests/RibbonLink_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		SystemPackage = CreatePackage(*(ScratchFolder / TEXT("NS_RibbonLink")));
		EmitterPackage = CreatePackage(*(ScratchFolder / TEXT("NE_RibbonLink")));
		if (!SystemPackage || !EmitterPackage)
		{
			return;
		}
		SystemPackage->MarkAsFullyLoaded();
		EmitterPackage->MarkAsFullyLoaded();
		System = NewObject<UNiagaraSystem>(
			SystemPackage, TEXT("NS_RibbonLink"), RF_Public | RF_Standalone | RF_Transactional);
		SourceEmitter = NewObject<UNiagaraEmitter>(
			EmitterPackage, TEXT("NE_RibbonLink"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System || !SourceEmitter)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter, false);
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, true);
		FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
		if (Handle)
		{
			Handle->SetName(FName(EmitterName), *System);
		}
	}

	~FFixture()
	{
		auto ReleaseOwned = [](UObject* Object)
		{
			if (!Object)
			{
				return;
			}
			Object->ClearFlags(RF_Public | RF_Standalone);
			if (UPackage* Package = Object->GetOutermost())
			{
				Package->SetDirtyFlag(false);
				Package->ClearFlags(RF_Public | RF_Standalone);
			}
			Object->MarkAsGarbage();
		};

		if (System && System->GetEmitterHandles().Num() == 1)
		{
			ReleaseOwned(System->GetEmitterHandles()[0].GetInstance().Emitter);
		}
		ReleaseOwned(System);
		ReleaseOwned(SourceEmitter);
		System = nullptr;
		SourceEmitter = nullptr;
		SystemPackage = nullptr;
		EmitterPackage = nullptr;
	}

	bool IsValid() const
	{
		return System && SourceEmitter && System->GetEmitterHandles().Num() == 1 && Data() != nullptr;
	}

	FVersionedNiagaraEmitterData* Data() const
	{
		return System && System->GetEmitterHandles().Num() == 1
			? System->GetEmitterHandles()[0].GetInstance().GetEmitterData()
			: nullptr;
	}

	bool AuthorSpawnAttributes()
	{
		if (!System)
		{
			return false;
		}
		// Load and merge before writing the instance graph. A later EnsureFullyLoaded can replace
		// emitter data with the parent and drop attributes authored on the pre-merge instance.
		System->EnsureFullyLoaded();
		FVersionedNiagaraEmitterData* EmitterData = Data();
		UNiagaraScriptSource* Source = EmitterData ? Cast<UNiagaraScriptSource>(EmitterData->GraphSource) : nullptr;
		UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
		UNiagaraScript* SpawnScript = EmitterData ? EmitterData->SpawnScriptProps.Script : nullptr;
		if (!Graph || !SpawnScript)
		{
			return false;
		}
		UNiagaraNodeOutput* SpawnOutput = Graph->FindEquivalentOutputNode(
			ENiagaraScriptUsage::ParticleSpawnScript, SpawnScript->GetUsageId());
		if (!SpawnOutput)
		{
			SpawnOutput = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
		}
		if (!SpawnOutput)
		{
			return false;
		}

		// Write-only outputs are removed when cook trim is on. The preserve strings are copied
		// verbatim into PreserveAttribute= and matched before names are reduced to dataset keys.
#if WITH_EDITORONLY_DATA
		EmitterData->AttributesToPreserve.AddUnique(FloatCanonical);
		EmitterData->AttributesToPreserve.AddUnique(IntCanonical);
#else
		return false;
#endif

		const TArray<FNiagaraVariable> Variables = {
			FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), FloatCanonical),
			FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), IntCanonical)
		};
		const TArray<FString> Defaults = { TEXT("0.0"), TEXT("0") };
		bAttributesAuthored = FNiagaraStackGraphUtilities::AddParameterModuleToStack(
			Variables, *SpawnOutput, INDEX_NONE, Defaults) != nullptr;
		if (!bAttributesAuthored)
		{
			return false;
		}

		// Normal compile. RequestCompile(true) and MarkScriptAndSourceDesynchronized are intentionally unused.
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
		return !System->HasOutstandingCompilationRequests(false);
	}
};

TSharedRef<FJsonObject> BaseInput(const FFixture& Fixture)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetNumberField(TEXT("renderer_index"), 0);
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

const TSharedPtr<FJsonObject>* BindingOf(const TSharedPtr<FJsonObject>& Result)
{
	if (!Result.IsValid())
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject>* Binding = nullptr;
	if (!Result->TryGetObjectField(TEXT("binding"), Binding) || Binding == nullptr || !Binding->IsValid())
	{
		return nullptr;
	}
	return Binding;
}

bool BindingEquals(const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B)
{
	const TSharedPtr<FJsonObject>* Left = BindingOf(A);
	const TSharedPtr<FJsonObject>* Right = BindingOf(B);
	if (!Left || !Right || !Left->IsValid() || !Right->IsValid())
	{
		return false;
	}
	const TCHAR* Fields[] = { TEXT("canonical_name"), TEXT("dataset_name"), TEXT("type"), TEXT("source_mode") };
	for (const TCHAR* Field : Fields)
	{
		FString LeftValue;
		FString RightValue;
		if (!(*Left)->TryGetStringField(Field, LeftValue) || !(*Right)->TryGetStringField(Field, RightValue)
			|| LeftValue != RightValue)
		{
			return false;
		}
	}
	bool bLeftMember = false;
	bool bRightMember = false;
	bool bLeftExists = false;
	bool bRightExists = false;
	return (*Left)->TryGetBoolField(TEXT("dataset_member"), bLeftMember)
		&& (*Right)->TryGetBoolField(TEXT("dataset_member"), bRightMember)
		&& bLeftMember == bRightMember
		&& (*Left)->TryGetBoolField(TEXT("exists_on_source"), bLeftExists)
		&& (*Right)->TryGetBoolField(TEXT("exists_on_source"), bRightExists)
		&& bLeftExists == bRightExists;
}

bool FindCandidate(
	const TSharedPtr<FJsonObject>& Result,
	const FString& Canonical,
	FString& OutDataset,
	FString& OutType)
{
	const TArray<TSharedPtr<FJsonValue>>* Candidates = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("candidates"), Candidates))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Candidates)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		FString Name;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !(*Object).IsValid()
			|| !(*Object)->TryGetStringField(TEXT("attribute_name"), Name) || Name != Canonical)
		{
			continue;
		}
		return (*Object)->TryGetStringField(TEXT("dataset_name"), OutDataset)
			&& (*Object)->TryGetStringField(TEXT("type"), OutType);
	}
	return false;
}

bool HasExactCompiledDatasetMember(
	const FVersionedNiagaraEmitterData& EmitterData,
	const TCHAR* DatasetKey,
	const FNiagaraTypeDefinition& Type)
{
	if (EmitterData.SimTarget == ENiagaraSimTarget::GPUComputeSim)
	{
		if (!EmitterData.GetGPUComputeScript())
		{
			return false;
		}
	}
	else if (!EmitterData.SpawnScriptProps.Script || !EmitterData.UpdateScriptProps.Script)
	{
		return false;
	}

	TArray<FNiagaraVariableBase> Gathered;
	EmitterData.GatherCompiledParticleAttributes(Gathered);
	bool bFound = false;
	for (const FNiagaraVariableBase& Variable : Gathered)
	{
		const FString Key = FNiagaraConstants::GetAttributeAsParticleDataSetKey(Variable).GetName().ToString();
		if (Key != DatasetKey)
		{
			continue;
		}
		if (Variable.GetType() != Type || bFound)
		{
			return false;
		}
		bFound = true;
	}
	return bFound;
}

FString EnumText(const UEnum* Enum, int64 Value)
{
	return Enum ? Enum->GetNameStringByValue(Value) : FString::FromInt(static_cast<int32>(Value));
}

FString AttributeListText(const TArray<FNiagaraVariableBase>& Attributes)
{
	FString Text;
	for (int32 Index = 0; Index < Attributes.Num(); ++Index)
	{
		if (Index > 0)
		{
			Text += TEXT(" ");
		}
		Text += Attributes[Index].GetName().ToString();
		Text += TEXT(":");
		Text += Attributes[Index].GetType().GetName();
	}
	return Text;
}

void LogSpawnAssignmentTargets(FAutomationTestBase& Test, UNiagaraNodeOutput* SpawnOutput)
{
	if (!SpawnOutput)
	{
		Test.AddInfo(TEXT("Spawn output node is missing. Assignment targets were not read."));
		return;
	}

	TArray<UNiagaraNodeAssignment*> Assignments;
	TArray<UEdGraphNode*> Pending;
	TSet<UEdGraphNode*> Seen;
	Pending.Add(SpawnOutput);
	Seen.Add(SpawnOutput);
	while (Pending.Num() > 0)
	{
		UEdGraphNode* Node = Pending.Pop(EAllowShrinking::No);
		if (!Node)
		{
			continue;
		}
		if (UNiagaraNodeAssignment* Assignment = Cast<UNiagaraNodeAssignment>(Node))
		{
			Assignments.Add(Assignment);
		}
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin)
			{
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				UEdGraphNode* Next = Linked ? Linked->GetOwningNode() : nullptr;
				if (Next && !Seen.Contains(Next))
				{
					Seen.Add(Next);
					Pending.Add(Next);
				}
			}
		}
	}

	Test.AddInfo(FString::Printf(TEXT("Spawn-stack assignment nodes=%d"), Assignments.Num()));
	for (int32 NodeIndex = 0; NodeIndex < Assignments.Num(); ++NodeIndex)
	{
		UNiagaraNodeAssignment* Assignment = Assignments[NodeIndex];
		if (!Assignment)
		{
			Test.AddInfo(FString::Printf(TEXT("Spawn-stack assignment[%d] is null."), NodeIndex));
			continue;
		}
		const TArray<FNiagaraVariable>& Targets = Assignment->GetAssignmentTargets();
		const TArray<FString>& Defaults = Assignment->GetAssignmentDefaults();
		FString Body;
		for (int32 TargetIndex = 0; TargetIndex < Targets.Num(); ++TargetIndex)
		{
			if (TargetIndex > 0)
			{
				Body += TEXT(" ");
			}
			Body += Targets[TargetIndex].GetName().ToString();
			Body += TEXT(":");
			Body += Targets[TargetIndex].GetType().GetName();
			Body += TEXT("=");
			Body += Defaults.IsValidIndex(TargetIndex) ? Defaults[TargetIndex] : TEXT("<default missing>");
		}
		Test.AddInfo(FString::Printf(
			TEXT("Spawn-stack assignment[%d] targets=%d defaults=%d %s"),
			NodeIndex,
			Targets.Num(),
			Defaults.Num(),
			*Body));
	}
}

void LogExecutableAttributes(FAutomationTestBase& Test, const TCHAR* Label, const UNiagaraScript* Script)
{
	if (!Script)
	{
		Test.AddInfo(FString::Printf(TEXT("%s script is missing. VM attributes were not read."), Label));
		return;
	}
	const FNiagaraVMExecutableData& Executable = Script->GetVMExecutableData();
	Test.AddInfo(FString::Printf(
		TEXT("%s VM valid=%s count=%d %s"),
		Label,
		Executable.IsValid() ? TEXT("true") : TEXT("false"),
		Executable.Attributes.Num(),
		*AttributeListText(Executable.Attributes)));
}

void LogRibbonCandidateDiagnostics(FAutomationTestBase& Test, const FFixture& Fixture, const TSharedPtr<FJsonObject>& GetterResult)
{
	if (!Fixture.System)
	{
		Test.AddInfo(TEXT("System is missing. Candidate diagnostics were not read."));
		return;
	}

	FVersionedNiagaraEmitterData* EmitterData = Fixture.Data();
	if (!EmitterData)
	{
		Test.AddInfo(TEXT("Emitter data is missing after ribbon add. Candidate diagnostics were not read."));
		return;
	}

	FString PreserveText;
#if WITH_EDITORONLY_DATA
	for (int32 Index = 0; Index < EmitterData->AttributesToPreserve.Num(); ++Index)
	{
		if (Index > 0)
		{
			PreserveText += TEXT(" ");
		}
		PreserveText += EmitterData->AttributesToPreserve[Index];
	}
	Test.AddInfo(FString::Printf(
		TEXT("compile_for_edit=%s trim=%s sim=%s preserve_count=%d %s"),
		Fixture.System->GetCompileForEdit() ? TEXT("true") : TEXT("false"),
		Fixture.System->ShouldTrimAttributes() ? TEXT("true") : TEXT("false"),
		*EnumText(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(EmitterData->SimTarget)),
		EmitterData->AttributesToPreserve.Num(),
		*PreserveText));
#else
	Test.AddInfo(TEXT("AttributesToPreserve is editor-only and was not read."));
#endif

	UNiagaraScript* SpawnScript = EmitterData->SpawnScriptProps.Script;
	UNiagaraScript* UpdateScript = EmitterData->UpdateScriptProps.Script;
	UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(EmitterData->GraphSource);
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	if (!SpawnScript)
	{
		Test.AddInfo(TEXT("Spawn script is missing. Output usage and assignment targets were not read."));
	}
	else if (!Graph)
	{
		Test.AddInfo(FString::Printf(
			TEXT("Spawn script usage=%s id=%s. Instance graph is missing. Output usage and assignment targets were not read."),
			*EnumText(StaticEnum<ENiagaraScriptUsage>(), static_cast<int64>(SpawnScript->GetUsage())),
			*SpawnScript->GetUsageId().ToString(EGuidFormats::Digits)));
	}
	else
	{
		UNiagaraNodeOutput* SpawnOutput = Graph->FindEquivalentOutputNode(
			ENiagaraScriptUsage::ParticleSpawnScript, SpawnScript->GetUsageId());
		if (!SpawnOutput)
		{
			SpawnOutput = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
		}
		Test.AddInfo(FString::Printf(
			TEXT("Spawn script usage=%s id=%s output=%s output_usage=%s output_id=%s"),
			*EnumText(StaticEnum<ENiagaraScriptUsage>(), static_cast<int64>(SpawnScript->GetUsage())),
			*SpawnScript->GetUsageId().ToString(EGuidFormats::Digits),
			SpawnOutput ? TEXT("present") : TEXT("missing"),
			SpawnOutput ? *EnumText(StaticEnum<ENiagaraScriptUsage>(), static_cast<int64>(SpawnOutput->GetUsage())) : TEXT("missing"),
			SpawnOutput ? *SpawnOutput->GetUsageId().ToString(EGuidFormats::Digits) : TEXT("missing")));
		LogSpawnAssignmentTargets(Test, SpawnOutput);
	}

	LogExecutableAttributes(Test, TEXT("Spawn"), SpawnScript);
	LogExecutableAttributes(Test, TEXT("Update"), UpdateScript);
	if (EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim)
	{
		const UNiagaraScript* GpuScript = EmitterData->GetGPUComputeScript();
		if (!GpuScript)
		{
			Test.AddInfo(TEXT("GPU script is missing. Gathered attributes were not read."));
		}
		else
		{
			TArray<FNiagaraVariableBase> Gathered;
			EmitterData->GatherCompiledParticleAttributes(Gathered);
			Test.AddInfo(FString::Printf(
				TEXT("Gathered count=%d %s"),
				Gathered.Num(),
				*AttributeListText(Gathered)));
		}
	}
	else if (!SpawnScript || !UpdateScript)
	{
		Test.AddInfo(TEXT("CPU gather was skipped because spawn or update script is missing."));
	}
	else
	{
		TArray<FNiagaraVariableBase> Gathered;
		EmitterData->GatherCompiledParticleAttributes(Gathered);
		Test.AddInfo(FString::Printf(
			TEXT("Gathered count=%d %s"),
			Gathered.Num(),
			*AttributeListText(Gathered)));
	}

	const TArray<TSharedPtr<FJsonValue>>* Candidates = nullptr;
	if (!GetterResult.IsValid() || !GetterResult->TryGetArrayField(TEXT("candidates"), Candidates) || Candidates == nullptr)
	{
		Test.AddInfo(TEXT("Getter candidates array is missing."));
	}
	else
	{
		Test.AddInfo(FString::Printf(TEXT("Getter candidates=%d"), Candidates->Num()));
		for (int32 Index = 0; Index < Candidates->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& Value = (*Candidates)[Index];
			const TSharedPtr<FJsonObject>* Object = nullptr;
			FString Name;
			FString Dataset;
			FString Type;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || Object == nullptr || !Object->IsValid()
				|| !(*Object)->TryGetStringField(TEXT("attribute_name"), Name)
				|| !(*Object)->TryGetStringField(TEXT("dataset_name"), Dataset)
				|| !(*Object)->TryGetStringField(TEXT("type"), Type))
			{
				Test.AddInfo(FString::Printf(TEXT("Getter candidate[%d] is missing name, dataset, or type."), Index));
				continue;
			}
			Test.AddInfo(FString::Printf(
				TEXT("Getter candidate[%d] %s dataset=%s type=%s"),
				Index,
				*Name,
				*Dataset,
				*Type));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Ambiguous = nullptr;
	if (!GetterResult.IsValid() || !GetterResult->TryGetArrayField(TEXT("ambiguous_dataset_names"), Ambiguous) || Ambiguous == nullptr)
	{
		Test.AddInfo(TEXT("Getter ambiguous_dataset_names array is missing."));
	}
	else
	{
		FString Names;
		for (int32 Index = 0; Index < Ambiguous->Num(); ++Index)
		{
			FString Name;
			if (!(*Ambiguous)[Index].IsValid() || !(*Ambiguous)[Index]->TryGetString(Name))
			{
				Test.AddInfo(FString::Printf(TEXT("Getter ambiguous[%d] is not a string."), Index));
				continue;
			}
			if (!Names.IsEmpty())
			{
				Names += TEXT(" ");
			}
			Names += Name;
		}
		Test.AddInfo(FString::Printf(TEXT("Getter ambiguous=%d %s"), Ambiguous->Num(), *Names));
	}
}

void LogNativeLinkBinding(FAutomationTestBase& Test, const FFixture& Fixture, const TCHAR* Label)
{
	FVersionedNiagaraEmitterData* EmitterData = Fixture.Data();
	if (!EmitterData)
	{
		Test.AddInfo(FString::Printf(TEXT("%s emitter data is missing."), Label));
		return;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = EmitterData->GetRenderers();
	if (Renderers.Num() < 1 || !Renderers[0])
	{
		Test.AddInfo(FString::Printf(TEXT("%s renderer 0 is missing."), Label));
		return;
	}
	const UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderers[0]);
	if (!Ribbon)
	{
		Test.AddInfo(FString::Printf(TEXT("%s renderer 0 is not a ribbon."), Label));
		return;
	}
	const FNiagaraVariableAttributeBinding& Binding = Ribbon->RibbonLinkOrderBinding;
	Test.AddInfo(FString::Printf(
		TEXT("%s source=%s canonical=%s dataset=%s type=%s cached_particle=%s"),
		Label,
		*EnumText(StaticEnum<ENiagaraBindingSource>(), static_cast<int64>(Binding.GetBindingSourceMode())),
		*Binding.GetParamMapBindableVariable().GetName().ToString(),
		*Binding.GetDataSetBindableVariable().GetName().ToString(),
		*Binding.GetType().GetName(),
		Binding.IsParticleBinding() ? TEXT("true") : TEXT("false")));
}
} // namespace VFXForgeRibbonBindingTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRibbonLinkOrderBindingTest,
	"VFXForge.Niagara.RibbonLinkOrderBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRibbonLinkOrderBindingTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeRibbonBindingTest;
	FFixture Fixture;
	if (!TestTrue(TEXT("Ribbon link fixture is constructed"), Fixture.IsValid())
		|| !TestTrue(TEXT("Spawn Set Parameter module authors float and int particle attributes"), Fixture.AuthorSpawnAttributes()))
	{
		return false;
	}

	TSharedRef<FJsonObject> AddRibbon = BaseInput(Fixture);
	AddRibbon->SetStringField(TEXT("renderer_type"), TEXT("ribbon"));
	TSharedPtr<FJsonObject> AddResult;
	if (!TestTrue(TEXT("Add ribbon renderer"), FVFXForgeNiagaraRendererOperations::AddRenderer(AddRibbon, AddResult))
		|| !TestTrue(TEXT("Add ribbon reports success"), Succeeded(AddResult)))
	{
		return false;
	}
	FVersionedNiagaraEmitterData* EmitterData = Fixture.Data();
	if (!TestNotNull(TEXT("Emitter data exists after adding the ribbon"), EmitterData))
	{
		return false;
	}
	const TArray<UNiagaraRendererProperties*>& Renderers = EmitterData->GetRenderers();
	if (!TestEqual(TEXT("Ribbon add leaves exactly one renderer"), Renderers.Num(), 1)
		|| !TestNotNull(TEXT("Renderer 0 exists"), Renderers[0]))
	{
		return false;
	}
	UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderers[0]);
	if (!TestNotNull(TEXT("Renderer 0 is a ribbon"), Ribbon))
	{
		return false;
	}

	bool bPendingBranchObserved = false;
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	if (Fixture.System->HasOutstandingCompilationRequests(false)
		|| Fixture.System->HasOutstandingCompilationRequests(true))
	{
		bPendingBranchObserved = true;
		TSharedPtr<FJsonObject> Pending;
		const TArray<TSharedPtr<FJsonValue>>* PendingCandidates = nullptr;
		TestFalse(
			TEXT("Getter refuses an outstanding compile"),
			FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(BaseInput(Fixture), Pending) && Succeeded(Pending));
		TestEqual(TEXT("Outstanding compile is COMPILE_PENDING"), ErrorCode(Pending), FString(TEXT("COMPILE_PENDING")));
		TestFalse(
			TEXT("Pending getter does not advertise candidates"),
			Pending.IsValid() && Pending->TryGetArrayField(TEXT("candidates"), PendingCandidates));
	}
	Fixture.System->WaitForCompilationComplete(false, false);
	if (!bPendingBranchObserved)
	{
		AddInfo(TEXT("COMPILE_PENDING was not observed. RequestCompile(false) left no outstanding request, so that getter branch is untested."));
	}
	if (!TestFalse(TEXT("Normal compile is finished before candidate reads"),
		Fixture.System->HasOutstandingCompilationRequests(false) || Fixture.System->HasOutstandingCompilationRequests(true)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Baseline;
	if (!TestTrue(TEXT("Getter reads the compiled ribbon binding"), FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(BaseInput(Fixture), Baseline))
		|| !TestTrue(TEXT("Getter succeeds on compiled data"), Succeeded(Baseline)))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* BaselineBinding = BindingOf(Baseline);
	FString BaselineCanonical;
	FString BaselineDataset;
	FString BaselineType;
	bool bBaselineMember = true;
	bool bBaselineExists = true;
	bool bRendererOutput = true;
	if (!TestTrue(TEXT("Baseline binding object is present"), BaselineBinding && BaselineBinding->IsValid())
		|| !TestTrue(TEXT("Baseline canonical is the default Particles.RibbonLinkOrder"), (*BaselineBinding)->TryGetStringField(TEXT("canonical_name"), BaselineCanonical) && BaselineCanonical == TEXT("Particles.RibbonLinkOrder"))
		|| !TestTrue(TEXT("Baseline dataset key is unqualified RibbonLinkOrder"), (*BaselineBinding)->TryGetStringField(TEXT("dataset_name"), BaselineDataset) && BaselineDataset == TEXT("RibbonLinkOrder"))
		|| !TestTrue(TEXT("Baseline binding type is NiagaraFloat"), (*BaselineBinding)->TryGetStringField(TEXT("type"), BaselineType) && BaselineType == FNiagaraTypeDefinition::GetFloatDef().GetName())
		|| !TestTrue(TEXT("Default RibbonLinkOrder is not advertised as a compiled member"), (*BaselineBinding)->TryGetBoolField(TEXT("dataset_member"), bBaselineMember) && !bBaselineMember)
		|| !TestTrue(TEXT("exists_on_source is reported separately and is false for the unwritten default"), (*BaselineBinding)->TryGetBoolField(TEXT("exists_on_source"), bBaselineExists) && !bBaselineExists)
		|| !TestTrue(TEXT("Dataset membership is not claimed as renderer output"), Baseline->TryGetBoolField(TEXT("dataset_membership_is_renderer_output"), bRendererOutput) && !bRendererOutput))
	{
		return false;
	}

	LogRibbonCandidateDiagnostics(*this, Fixture, Baseline);

	FVersionedNiagaraEmitterData* CompiledData = Fixture.Data();
	if (!TestNotNull(TEXT("Emitter data still resolves before compiled membership"), CompiledData)
		|| !TestTrue(TEXT("Attribute trimming stays enabled"), Fixture.System->ShouldTrimAttributes()))
	{
		return false;
	}
#if WITH_EDITORONLY_DATA
	if (!TestTrue(TEXT("Preserve list still contains Particles.CustomLinkOrder"), CompiledData->AttributesToPreserve.Contains(FString(FloatCanonical)))
		|| !TestTrue(TEXT("Preserve list still contains Particles.CustomLinkOrderInt"), CompiledData->AttributesToPreserve.Contains(FString(IntCanonical)))
		|| !TestTrue(TEXT("Compiled dataset contains CustomLinkOrder as NiagaraFloat"), HasExactCompiledDatasetMember(*CompiledData, TEXT("CustomLinkOrder"), FNiagaraTypeDefinition::GetFloatDef()))
		|| !TestTrue(TEXT("Compiled dataset contains CustomLinkOrderInt as NiagaraInt32"), HasExactCompiledDatasetMember(*CompiledData, TEXT("CustomLinkOrderInt"), FNiagaraTypeDefinition::GetIntDef())))
	{
		return false;
	}
#else
	AddError(TEXT("AttributesToPreserve is editor-only, so the fixture preserve contract cannot be checked."));
	return false;
#endif

	FString FloatDataset;
	FString FloatType;
	FString IntDataset;
	FString IntType;
	if (!TestTrue(TEXT("Compiled float candidate is Particles.CustomLinkOrder"), FindCandidate(Baseline, FloatCanonical, FloatDataset, FloatType))
		|| !TestEqual(TEXT("Float candidate dataset key is unqualified"), FloatDataset, FString(TEXT("CustomLinkOrder")))
		|| !TestNotEqual(TEXT("Canonical name is not compared as the raw dataset key"), FString(FloatCanonical), FloatDataset)
		|| !TestEqual(TEXT("Float candidate type is NiagaraFloat"), FloatType, FNiagaraTypeDefinition::GetFloatDef().GetName())
		|| !TestFalse(TEXT("Compiled int attribute is not a float candidate"), FindCandidate(Baseline, IntCanonical, IntDataset, IntType)))
	{
		return false;
	}

	auto ExpectPreserved = [this, &Fixture](const TCHAR* Label, const TSharedRef<FJsonObject>& Input, const TCHAR* ExpectedCode, const TSharedPtr<FJsonObject>& Previous)
	{
		TSharedPtr<FJsonObject> Refused;
		const bool bCall = !FVFXForgeNiagaraRendererOperations::SetRibbonLinkOrderBinding(Input, Refused);
		const bool bCode = ErrorCode(Refused) == ExpectedCode;
		TSharedPtr<FJsonObject> After;
		const bool bRead = FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(BaseInput(Fixture), After);
		TestTrue(FString::Printf(TEXT("%s is refused"), Label), bCall && !Succeeded(Refused) && bCode);
		TestTrue(FString::Printf(TEXT("%s leaves the current binding"), Label), bRead && Succeeded(After) && BindingEquals(Previous, After));
	};

	{
		TSharedRef<FJsonObject> Absent = BaseInput(Fixture);
		Absent->SetStringField(TEXT("attribute_name"), TEXT("Particles.NotAuthoredLink"));
		ExpectPreserved(TEXT("Absent attribute"), Absent, TEXT("ATTRIBUTE_ABSENT"), Baseline);
	}
	{
		TSharedRef<FJsonObject> NonParticle = BaseInput(Fixture);
		NonParticle->SetStringField(TEXT("attribute_name"), TEXT("Emitter.Age"));
		ExpectPreserved(TEXT("Non-particle attribute"), NonParticle, TEXT("ATTRIBUTE_NOT_PARTICLE"), Baseline);
	}
	{
		TSharedRef<FJsonObject> WrongJson = BaseInput(Fixture);
		WrongJson->SetNumberField(TEXT("attribute_name"), 1.0);
		ExpectPreserved(TEXT("Non-string attribute_name"), WrongJson, TEXT("INVALID_ARGUMENT"), Baseline);
	}

	TSharedRef<FJsonObject> AddSprite = BaseInput(Fixture);
	AddSprite->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	TSharedPtr<FJsonObject> SpriteResult;
	if (!TestTrue(TEXT("Add sprite renderer beside the ribbon"), FVFXForgeNiagaraRendererOperations::AddRenderer(AddSprite, SpriteResult) && Succeeded(SpriteResult)))
	{
		return false;
	}
	EmitterData = Fixture.Data();
	if (!TestNotNull(TEXT("Emitter data exists after adding the sprite"), EmitterData))
	{
		return false;
	}
	const TArray<UNiagaraRendererProperties*>& RenderersAfterSprite = EmitterData->GetRenderers();
	if (!TestEqual(TEXT("Sprite add leaves the ribbon and one sprite"), RenderersAfterSprite.Num(), 2)
		|| !TestNotNull(TEXT("Renderer 1 exists"), RenderersAfterSprite[1]))
	{
		return false;
	}
	if (!TestNotNull(TEXT("Renderer 1 is a sprite"), Cast<UNiagaraSpriteRendererProperties>(RenderersAfterSprite[1])))
	{
		return false;
	}
	{
		TSharedRef<FJsonObject> SpriteBind = BaseInput(Fixture);
		SpriteBind->SetNumberField(TEXT("renderer_index"), 1);
		SpriteBind->SetStringField(TEXT("attribute_name"), FloatCanonical);
		ExpectPreserved(TEXT("Sprite renderer"), SpriteBind, TEXT("NOT_RIBBON"), Baseline);
	}

	TSharedRef<FJsonObject> Bind = BaseInput(Fixture);
	Bind->SetStringField(TEXT("attribute_name"), FloatCanonical);
	TSharedPtr<FJsonObject> Bound;
	LogNativeLinkBinding(*this, Fixture, TEXT("Before setter"));
	if (!TestTrue(TEXT("Setter binds the compiled float"), FVFXForgeNiagaraRendererOperations::SetRibbonLinkOrderBinding(Bind, Bound))
		|| !TestTrue(TEXT("Setter reports success"), Succeeded(Bound)))
	{
		LogNativeLinkBinding(*this, Fixture, TEXT("After setter failure"));
		FString SetterCode;
		FString SetterMessage;
		if (!Bound.IsValid())
		{
			AddInfo(TEXT("Setter result object is missing."));
		}
		else if (!Bound->TryGetStringField(TEXT("error_code"), SetterCode) || !Bound->TryGetStringField(TEXT("error_message"), SetterMessage))
		{
			AddInfo(TEXT("Setter failure omitted error_code or error_message."));
		}
		else
		{
			AddInfo(FString::Printf(TEXT("Setter error_code=%s error_message=%s"), *SetterCode, *SetterMessage));
		}
		return false;
	}
	bool bSaved = true;
	TestTrue(TEXT("save_asset false does not save"), Bound->TryGetBoolField(TEXT("saved"), bSaved) && !bSaved);
	TestFalse(TEXT("RAM fixture has no package on disk"), FPackageName::DoesPackageExist(Fixture.SystemPackage->GetName()));

	TSharedPtr<FJsonObject> Fresh;
	if (!TestTrue(TEXT("Fresh getter after the setter compile"), FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(BaseInput(Fixture), Fresh))
		|| !TestTrue(TEXT("Fresh getter succeeds"), Succeeded(Fresh))
		|| !TestTrue(TEXT("Fresh getter matches the setter binding"), BindingEquals(Bound, Fresh)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* FreshBinding = BindingOf(Fresh);
	FString FreshCanonical;
	FString FreshDataset;
	FString FreshType;
	FString FreshSource;
	bool bFreshMember = false;
	bool bFreshExists = false;
	if (!TestTrue(TEXT("Fresh binding object is present"), FreshBinding && FreshBinding->IsValid())
		|| !TestTrue(TEXT("Fresh canonical name"), (*FreshBinding)->TryGetStringField(TEXT("canonical_name"), FreshCanonical) && FreshCanonical == FloatCanonical)
		|| !TestTrue(TEXT("Fresh dataset name"), (*FreshBinding)->TryGetStringField(TEXT("dataset_name"), FreshDataset) && FreshDataset == FloatDataset)
		|| !TestTrue(TEXT("Fresh type"), (*FreshBinding)->TryGetStringField(TEXT("type"), FreshType) && FreshType == FloatType)
		|| !TestTrue(TEXT("Fresh source mode is ImplicitFromSource"), (*FreshBinding)->TryGetStringField(TEXT("source_mode"), FreshSource) && FreshSource == TEXT("ImplicitFromSource"))
		|| !TestTrue(TEXT("Bound dataset key is a compiled NiagaraFloat member"), (*FreshBinding)->TryGetBoolField(TEXT("dataset_member"), bFreshMember) && bFreshMember)
		|| !TestTrue(TEXT("Spawn-authored attribute exists on the spawn source"), (*FreshBinding)->TryGetBoolField(TEXT("exists_on_source"), bFreshExists) && bFreshExists))
	{
		return false;
	}

	{
		TSharedRef<FJsonObject> IntBind = BaseInput(Fixture);
		IntBind->SetStringField(TEXT("attribute_name"), IntCanonical);
		ExpectPreserved(TEXT("Compiled int attribute"), IntBind, TEXT("ATTRIBUTE_TYPE_MISMATCH"), Fresh);
	}

	FVFXForgeNiagaraInspection::FRendererQuery Query;
	Query.AssetPath = Fixture.System->GetPathName();
	Query.EmitterName = EmitterName;
	Query.RendererIndex = 0;
	Query.PropertyName = TEXT("RibbonLinkOrderBinding");
	TSharedPtr<FJsonObject> Properties;
	if (!TestTrue(TEXT("Generic property reader still lists the binding"), FVFXForgeNiagaraInspection::ReadRendererProperties(Query, Properties) && Succeeded(Properties)))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Properties.IsValid() || !Properties->TryGetArrayField(TEXT("emitters"), Emitters) || Emitters == nullptr || Emitters->Num() == 0 || !(*Emitters)[0].IsValid())
	{
		AddError(TEXT("Generic property reader returned no emitters."));
		return false;
	}
	const TSharedPtr<FJsonObject>* EmitterObject = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* RendererValues = nullptr;
	if (!(*Emitters)[0]->TryGetObject(EmitterObject) || EmitterObject == nullptr || !EmitterObject->IsValid()
		|| !(*EmitterObject)->TryGetArrayField(TEXT("renderers"), RendererValues) || RendererValues == nullptr
		|| RendererValues->Num() == 0 || !(*RendererValues)[0].IsValid())
	{
		AddError(TEXT("Generic property reader returned no renderers."));
		return false;
	}
	const TSharedPtr<FJsonObject>* RendererObject = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* PropertyValues = nullptr;
	if (!(*RendererValues)[0]->TryGetObject(RendererObject) || RendererObject == nullptr || !RendererObject->IsValid()
		|| !(*RendererObject)->TryGetArrayField(TEXT("properties"), PropertyValues) || PropertyValues == nullptr
		|| PropertyValues->Num() != 1 || !(*PropertyValues)[0].IsValid())
	{
		AddError(TEXT("Generic property reader did not return RibbonLinkOrderBinding."));
		return false;
	}
	const TSharedPtr<FJsonObject>* PropertyObject = nullptr;
	bool bWritable = true;
	if (!(*PropertyValues)[0]->TryGetObject(PropertyObject) || PropertyObject == nullptr || !PropertyObject->IsValid()
		|| !(*PropertyObject)->TryGetBoolField(TEXT("writable"), bWritable))
	{
		AddError(TEXT("Generic property reader omitted the writable flag."));
		return false;
	}
	TestFalse(TEXT("Generic property reader marks RibbonLinkOrderBinding unwritable"), bWritable);

	TSharedRef<FJsonObject> GenericWrite = BaseInput(Fixture);
	GenericWrite->SetStringField(TEXT("property_name"), TEXT("RibbonLinkOrderBinding"));
	GenericWrite->SetStringField(TEXT("value"), FloatCanonical);
	TSharedPtr<FJsonObject> GenericResult;
	TestFalse(TEXT("Generic property writer refuses the binding struct"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(GenericWrite, GenericResult) && Succeeded(GenericResult));
	TestEqual(TEXT("Generic writer error is PROPERTY_NOT_WRITABLE"), ErrorCode(GenericResult), FString(TEXT("PROPERTY_NOT_WRITABLE")));
	TSharedPtr<FJsonObject> AfterGeneric;
	TestTrue(TEXT("Generic refusal keeps the bound state"), FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(BaseInput(Fixture), AfterGeneric) && BindingEquals(Fresh, AfterGeneric));

	TestFalse(TEXT("System package remains absent on disk"), FPackageName::DoesPackageExist(Fixture.SystemPackage->GetName()));
	TestFalse(TEXT("Emitter package remains absent on disk"), FPackageName::DoesPackageExist(Fixture.EmitterPackage->GetName()));
	FString FixtureDirectory;
	const bool bFixtureDirectoryExists = FPackageName::TryConvertLongPackageNameToFilename(Fixture.ScratchFolder / TEXT(""), FixtureDirectory)
		&& !FixtureDirectory.IsEmpty()
		&& IFileManager::Get().DirectoryExists(*FixtureDirectory);
	TestFalse(TEXT("Fixture directory remains absent"), bFixtureDirectoryExists);
	return true;
}

#endif
