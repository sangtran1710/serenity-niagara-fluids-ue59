#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraRecipeInspection.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeReflectionSnapshot.h"
#include "VFXForgeToolRegistry.h"

namespace
{
struct FRecipeFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;

	FRecipeFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Package = CreatePackage(*FString::Printf(TEXT("/Temp/VFXForgeRecipe_%s/NS_Recipe"), *Unique));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_Recipe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
			GetTransientPackage(), NAME_None, RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(Source, true);
		FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *Source, Source->GetExposedVersion().VersionGuid, true);
	}

	~FRecipeFixture()
	{
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);
	}
};

const TSharedPtr<FJsonObject>* FindTool(
	const TSharedRef<FJsonObject>& Describe,
	const FString& Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		FString FoundName;
		if (Value.IsValid()
			&& Value->TryGetObject(Object)
			&& Object
			&& Object->IsValid()
			&& (*Object)->TryGetStringField(TEXT("name"), FoundName)
			&& FoundName == Name)
		{
			return Object;
		}
	}
	return nullptr;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraReflectionRecipeTest,
	"VFXForge.Niagara.RecipeReflection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraReflectionRecipeTest::RunTest(const FString& Parameters)
{
	UNiagaraDataInterfaceCurve* Curve = NewObject<UNiagaraDataInterfaceCurve>();
	Curve->Curve.AddKey(0.0f, 1.0f);
	Curve->Curve.AddKey(1.0f, 0.0f);
	VFXForgeReflectionSnapshot::FOptions Options;
	Options.bEditableOnly = true;
	VFXForgeReflectionSnapshot::FStats Stats;
	const TSharedRef<FJsonObject> Snapshot =
		VFXForgeReflectionSnapshot::SnapshotObject(*Curve, Options, Stats);
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	const TSharedPtr<FJsonObject>* CurveValue = nullptr;
	TestTrue(TEXT("Curve properties object exists"), Snapshot->TryGetObjectField(TEXT("properties"), Properties));
	TestTrue(
		TEXT("Direct curve Data Interface serializes its FRichCurve"),
		Properties && (*Properties)->TryGetObjectField(TEXT("Curve"), CurveValue));
	double KeyCount = 0.0;
	if (CurveValue)
	{
		(*CurveValue)->TryGetNumberField(TEXT("key_count"), KeyCount);
	}
	TestEqual(TEXT("Direct curve has two keys"), static_cast<int32>(KeyCount), 2);
	TestEqual(TEXT("Curve snapshot has no truncation"), Stats.TruncatedValues, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraFullRecipeExportTest,
	"VFXForge.Niagara.FullRecipeExport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraFullRecipeExportTest::RunTest(const FString& Parameters)
{
	FRecipeFixture Fixture;
	if (!Fixture.System || Fixture.System->GetEmitterHandles().Num() != 1)
	{
		AddError(TEXT("Could not create the in-memory Niagara recipe fixture."));
		return false;
	}

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	for (const FString ToolName : { TEXT("inspect_niagara_script_graph"), TEXT("export_niagara_recipe") })
	{
		const TSharedPtr<FJsonObject>* Tool = FindTool(Describe, ToolName);
		TestNotNull(*FString::Printf(TEXT("%s is registered"), *ToolName), Tool);
		bool bGated = true;
		if (Tool)
		{
			(*Tool)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
		}
		TestFalse(*FString::Printf(TEXT("%s is read-only and ungated"), *ToolName), bGated);
	}

	FString ScriptPath;
	const FVersionedNiagaraEmitter Instance = Fixture.System->GetEmitterHandles()[0].GetInstance();
	const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
	if (Data)
	{
		if (UNiagaraGraph* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource))
		{
			for (const VFXForgeNiagaraStackAccess::FStageRequest& Stage :
				VFXForgeNiagaraStackAccess::BuildEmitterStages(*Data))
			{
				UNiagaraNodeOutput* Output = Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
				if (!Output)
				{
					continue;
				}
				for (UNiagaraNodeFunctionCall* Module :
					VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output))
				{
					if (Module && Module->FunctionScript)
					{
						ScriptPath = Module->FunctionScript->GetPathName();
						break;
					}
				}
				if (!ScriptPath.IsEmpty())
				{
					break;
				}
			}
		}
	}
	TestFalse(TEXT("Fixture exposes at least one module script"), ScriptPath.IsEmpty());
	if (!ScriptPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> GraphResult;
		TestTrue(
			TEXT("Script graph inspector succeeds"),
			FVFXForgeNiagaraInspection::InspectScriptGraph(ScriptPath, 1000, 256, GraphResult));
		TestTrue(TEXT("Script graph result is valid"), GraphResult.IsValid());
	}

	const bool bDirtyBefore = Fixture.Package->IsDirty();
	TSharedPtr<FJsonObject> ExportResult;
	TestTrue(
		TEXT("Full recipe export succeeds"),
		FVFXForgeNiagaraRecipeInspection::ExportRecipe(
			Fixture.System->GetPathName(), false, 1000, ExportResult));
	TestTrue(TEXT("Recipe result is valid"), ExportResult.IsValid());
	TestEqual(TEXT("Recipe export preserves dirty state"), Fixture.Package->IsDirty(), bDirtyBefore);

	FString ReportPath;
	if (ExportResult.IsValid())
	{
		ExportResult->TryGetStringField(TEXT("report_path"), ReportPath);
	}
	TestFalse(TEXT("Recipe report path is returned"), ReportPath.IsEmpty());
	TestTrue(TEXT("Recipe report exists"), !ReportPath.IsEmpty() && IFileManager::Get().FileExists(*ReportPath));
	if (!ReportPath.IsEmpty())
	{
		IFileManager::Get().Delete(*ReportPath, false, true, true);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
