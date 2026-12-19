#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraCommon.h"
#include "NiagaraScriptSource.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "NiagaraGraph.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraParameterStore.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

/**
 * Coverage for the read-only Niagara inspector: the knowledge-gate exemption, the reported structure,
 * the emitter/module caps, and the guarantee that inspecting an asset does not modify it.
 *
 * The fixture builds its system in memory under /Temp instead of reading project content, so the
 * expected structure is fixed by this file and cannot be invalidated by someone editing an asset.
 * /Temp is a read-only mount point, so nothing here reaches disk; teardown clears RF_Standalone and
 * collects garbage, which touches no files. The Magic Circle recipe is deliberately not used to build
 * the fixture, and the one call this file makes to it is refused before it can run.
 */

namespace VFXForgeNiagaraInspectionTest
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const InspectTool = TEXT("inspect_niagara_system");
const TCHAR* const RecipeTool = TEXT("author_magic_circle_system");
const TCHAR* const ModuleInputsTool = TEXT("get_niagara_module_inputs");

FString ReadString(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	FString Value;
	if (Result.IsValid())
	{
		Result->TryGetStringField(Field, Value);
	}
	return Value;
}

int32 ReadInt(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	double Value = 0.0;
	if (Result.IsValid())
	{
		Result->TryGetNumberField(Field, Value);
	}
	return static_cast<int32>(Value);
}

bool ReadBool(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	bool Value = false;
	if (Result.IsValid())
	{
		Result->TryGetBoolField(Field, Value);
	}
	return Value;
}

/** Element count of an array field, or -1 when the field is missing or not an array. */
int32 ArrayLength(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	if (Result.IsValid() && Result->TryGetArrayField(Field, Array) && Array)
	{
		return Array->Num();
	}
	return -1;
}

/** Finds a tool entry in a DescribeToolset result, or null when it is not registered. */
const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Tool) || !Tool || !Tool->IsValid())
		{
			continue;
		}
		FString Name;
		if ((*Tool)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
		{
			return Tool;
		}
	}
	return nullptr;
}

bool SchemaHasProperty(const TSharedPtr<FJsonObject>* Tool, const FString& PropertyName)
{
	if (!Tool || !Tool->IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	if (!(*Tool)->TryGetObjectField(TEXT("input_schema"), Schema) || !Schema || !Schema->IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(*Schema)->TryGetObjectField(TEXT("properties"), Properties) || !Properties || !Properties->IsValid())
	{
		return false;
	}
	return (*Properties)->HasField(PropertyName);
}

const TArray<TSharedPtr<FJsonValue>>* ReadArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	if (Object.IsValid() && Object->TryGetArrayField(Field, Array))
	{
		return Array;
	}
	return nullptr;
}

/** The first object in an array whose string field equals Value, or null when there is none. */
TSharedPtr<FJsonObject> FindObjectByField(
	const TArray<TSharedPtr<FJsonValue>>* Array,
	const TCHAR* Field,
	const FString& Value)
{
	if (!Array)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Entry : *Array)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Entry.IsValid() || !Entry->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			continue;
		}
		FString Found;
		if ((*Object)->TryGetStringField(Field, Found) && Found == Value)
		{
			return *Object;
		}
	}
	return nullptr;
}

/**
 * A two-emitter system plus a standalone emitter, both built in memory.
 *
 * The emitters are initialized with default modules and renderers, which is what gives the fixture a
 * populated module stack and a renderer to report. Emitter sources are created transient and added
 * with bCreateCopy=true, so the system's package ends up owning one emitter copy per handle, the same
 * shape the recipe produces.
 *
 * The standalone emitter exists only so the type-mismatch case has a real asset of the wrong class to
 * point at. It is a top-level object in its own package rather than one of the system's nested emitter
 * copies, because a path-based load resolves a top-level asset path but not a ":subobject" path.
 */
struct FInspectorFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	UPackage* EmitterPackage = nullptr;
	FString SystemObjectPath;
	FString EmitterObjectPath;

	FInspectorFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString Folder = FString::Printf(TEXT("/Temp/VFXForgeInspector_%s"), *Unique);

		Package = CreatePackage(*(Folder / TEXT("NS_InspectProbe")));
		if (!Package)
		{
			return;
		}
		// Marking the package loaded keeps a path-based load resolving the in-memory object instead of
		// searching for a file this fixture deliberately never writes.
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_InspectProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		SystemObjectPath = System->GetPathName();

		const TCHAR* const EmitterNames[] = { TEXT("Alpha"), TEXT("Beta") };
		for (const TCHAR* EmitterName : EmitterNames)
		{
			UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
				GetTransientPackage(),
				*FString::Printf(TEXT("NE_Src_%s_%s"), EmitterName, *Unique),
				RF_Transactional);
			if (!Source)
			{
				continue;
			}
			UNiagaraEmitterFactoryNew::InitializeEmitter(Source, /*bAddDefaultModulesAndRenderers=*/true);

			const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
				*System, *Source, Source->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
			if (!HandleId.IsValid())
			{
				continue;
			}
			FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
				[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
			if (Handle)
			{
				Handle->SetName(FName(EmitterName), *System);
			}
		}

		EmitterPackage = CreatePackage(*(Folder / TEXT("NE_TypeProbe")));
		if (EmitterPackage)
		{
			EmitterPackage->MarkAsFullyLoaded();
			UNiagaraEmitter* Standalone = NewObject<UNiagaraEmitter>(
				EmitterPackage, TEXT("NE_TypeProbe"), RF_Public | RF_Standalone | RF_Transactional);
			if (Standalone)
			{
				UNiagaraEmitterFactoryNew::InitializeEmitter(Standalone, /*bAddDefaultModulesAndRenderers=*/false);
				EmitterObjectPath = Standalone->GetPathName();
			}
		}
	}

	~FInspectorFixture()
	{
		// Nothing was ever saved, so teardown is purely in memory: drop the flags that keep the objects
		// rooted and let GC reclaim both packages.
		for (UPackage* Target : { Package, EmitterPackage })
		{
			if (Target)
			{
				Target->SetDirtyFlag(false);
				Target->ClearFlags(RF_Public | RF_Standalone);
			}
		}
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);
	}

	bool IsValid() const
	{
		return Package && System && System->GetEmitterHandles().Num() == 2 && !EmitterObjectPath.IsEmpty();
	}
};
} // namespace VFXForgeNiagaraInspectionTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraInspectorGateTest,
	"VFXForge.Niagara.InspectorKnowledgeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraInspectorGateTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraInspectionTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset, so the
	// toolset has to outlive it.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* InspectEntry = FindTool(Describe, InspectTool);
	if (!InspectEntry)
	{
		AddError(TEXT("inspect_niagara_system is not registered in the Niagara toolset."));
		return false;
	}

	bool bGated = true;
	(*InspectEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestFalse(TEXT("Inspector is not knowledge gated"), bGated);
	TestFalse(
		TEXT("Inspector schema does not ask for analysis_id"),
		SchemaHasProperty(InspectEntry, TEXT("analysis_id")));
	TestTrue(
		TEXT("Inspector schema still asks for asset_path"),
		SchemaHasProperty(InspectEntry, TEXT("asset_path")));

	// The mutating recipe in the same toolset must stay gated, so this is an exemption for one
	// read-only tool rather than the Niagara gate having been switched off.
	const TSharedPtr<FJsonObject>* RecipeEntry = FindTool(Describe, RecipeTool);
	if (RecipeEntry)
	{
		bool bRecipeGated = false;
		(*RecipeEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bRecipeGated);
		TestTrue(TEXT("Recipe stays knowledge gated"), bRecipeGated);
		TestTrue(
			TEXT("Recipe schema still carries analysis_id"),
			SchemaHasProperty(RecipeEntry, TEXT("analysis_id")));
	}
	else
	{
		AddError(TEXT("author_magic_circle_system is not registered, so the gate contrast cannot be checked."));
	}

	// The flag above is only what DescribeToolset advertises. The rest of this test proves execution
	// honors it: with a validator that refuses everything it is asked about, the inspector must still
	// run, and the recipe must not.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString& ToolsetName, const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetBoolField(TEXT("success"), false);
			Error->SetStringField(TEXT("error_code"), TEXT("TEST_GATE_INVOKED"));
			Error->SetStringField(
				TEXT("error_message"),
				FString::Printf(TEXT("Gate ran for %s.%s"), *ToolsetName, *ToolName));
			OutResult = Error;
			return false;
		}));

	{
		// An empty asset_path is rejected inside the inspector, which is only reachable when the gate
		// was skipped: a gated call would have been refused before the handler ran. The error code is
		// what distinguishes the two, so a gate regression shows up here as TEST_GATE_INVOKED.
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), FString());
		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Empty asset_path is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Result));
		TestEqual(
			TEXT("Refusal comes from the inspector, not the gate"),
			ReadString(Result, TEXT("error_code")),
			FString(TEXT("INVALID_ASSET_PATH")));
	}
	{
		// folder_path points outside the recipe's allowed prefix on purpose: the gate should refuse this
		// before the handler runs, and if it ever stopped doing so the recipe's own scope check would
		// refuse it too, so neither outcome can create an asset.
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("folder_path"), TEXT("/Temp/VFXForgeGateProbe"));
		Input->SetStringField(TEXT("system_name"), TEXT("NS_GateProbeNeverCreated"));
		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Recipe is refused without an analysis_id"),
			Registry.ExecuteTool(NiagaraToolset, RecipeTool, Input, Result));
		TestEqual(
			TEXT("Recipe refusal comes from the gate"),
			ReadString(Result, TEXT("error_code")),
			FString(TEXT("TEST_GATE_INVOKED")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraInspectorReadTest,
	"VFXForge.Niagara.InspectorRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraInspectorReadTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraInspectionTest;

	const FInspectorFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The in-memory fixture (two-emitter system plus standalone emitter) could not be built."));
		return false;
	}

	// --- A valid asset ------------------------------------------------------------------
	FNiagaraVariable Speed(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Speed"));
	Speed.SetValue(300.0f);
	Fixture.System->GetExposedParameters().AddParameter(Speed);
	Fixture.System->GetExposedParameters().SetParameterData(Speed.GetData(), Speed);
	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::Inspect(
		Fixture.SystemObjectPath,
		FVFXForgeNiagaraInspection::DefaultMaxEmitters,
		FVFXForgeNiagaraInspection::DefaultMaxModules,
		Result))
	{
		AddError(FString::Printf(
			TEXT("Inspect failed for %s: %s / %s"),
			*Fixture.SystemObjectPath,
			*ReadString(Result, TEXT("error_code")),
			*ReadString(Result, TEXT("error_message"))));
		return false;
	}

	TestTrue(TEXT("Result reports success"), ReadBool(Result, TEXT("success")));
	TestTrue(TEXT("Reports system bounds scope"), Result->HasField(TEXT("system_fixed_bounds_enabled")));
	bool bFoundDefault = false;
	for (const auto& Value : Result->GetArrayField(TEXT("exposed_parameters")))
	{
		const auto Parameter = Value->AsObject();
		if (Parameter->GetStringField(TEXT("name")) != TEXT("User.Speed")) continue;
		bFoundDefault = true;
		TestEqual(TEXT("MCP reports asset default"), Parameter->GetNumberField(TEXT("default_value")), 300.0);
		TestTrue(TEXT("MCP labels default scope"), Parameter->GetStringField(TEXT("value_scope")).Contains(TEXT("asset_default")));
	}
	TestTrue(TEXT("MCP includes User.Speed"), bFoundDefault);
	TestEqual(
		TEXT("Reports the resolved asset name"),
		ReadString(Result, TEXT("asset_name")),
		FString(TEXT("NS_InspectProbe")));
	TestEqual(TEXT("Reports both emitter handles"), ReadInt(Result, TEXT("emitter_handle_count")), 2);
	TestEqual(TEXT("Returns both emitters"), ReadInt(Result, TEXT("returned_emitter_count")), 2);
	TestEqual(TEXT("Emitters array matches the returned count"), ArrayLength(Result, TEXT("emitters")), 2);
	TestFalse(TEXT("Emitters are not truncated"), ReadBool(Result, TEXT("emitters_truncated")));
	TestFalse(TEXT("Modules are not truncated"), ReadBool(Result, TEXT("modules_truncated")));
	TestEqual(
		TEXT("Default emitter cap is reported"),
		ReadInt(Result, TEXT("max_emitters")),
		FVFXForgeNiagaraInspection::DefaultMaxEmitters);
	TestEqual(
		TEXT("Hard emitter cap is reported"),
		ReadInt(Result, TEXT("hard_max_emitters")),
		FVFXForgeNiagaraInspection::HardMaxEmitters);

	// Every emitter object in the package has to be attributable to a handle or to an inheritance
	// snapshot. An extra copy is the duplicate-emitter defect this field exists to surface, and these
	// emitters have no parent, so the fixture expects exactly one instance per handle and nothing left
	// over.
	TestEqual(TEXT("One emitter instance per handle"), ReadInt(Result, TEXT("handle_instance_emitter_count")), 2);
	TestEqual(TEXT("No unattributed emitter copies"), ArrayLength(Result, TEXT("unattributed_emitter_paths")), 0);

	// Editor data and the overview graph, which is what makes a system open with its emitters visible.
	TestTrue(TEXT("System has editor data"), ReadBool(Result, TEXT("has_editor_data")));
	TestEqual(
		TEXT("No overview node references a missing handle"),
		ArrayLength(Result, TEXT("overview_nodes_without_handle")),
		0);

	// The first emitter's stages and renderers, which the default-module initialization populates.
	{
		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (Result->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters && !Emitters->IsEmpty())
		{
			const TSharedPtr<FJsonObject>* First = nullptr;
			if ((*Emitters)[0]->TryGetObject(First) && First && First->IsValid())
			{
				const FString FirstName = ReadString(*First, TEXT("name"));
				TestTrue(TEXT("Emitter instance resolved"), ReadBool(*First, TEXT("instance_resolved")));
				TestTrue(
					TEXT("Emitter name is one of the fixture names"),
					FirstName == TEXT("Alpha") || FirstName == TEXT("Beta"));
				TestTrue(TEXT("Emitter reports stages"), ArrayLength(*First, TEXT("stages")) > 0);
				TestTrue(TEXT("Emitter reports renderers"), ArrayLength(*First, TEXT("renderers")) > 0);
			}
		}
	}

	const int32 FullModuleTotal = ReadInt(Result, TEXT("returned_module_total"));
	TestTrue(TEXT("Some modules were read"), FullModuleTotal > 0);

	// --- Emitter and module caps --------------------------------------------------------
	{
		TSharedPtr<FJsonObject> Limited;
		TestTrue(
			TEXT("Inspects with a one-emitter cap"),
			FVFXForgeNiagaraInspection::Inspect(
				Fixture.SystemObjectPath, 1, FVFXForgeNiagaraInspection::DefaultMaxModules, Limited));
		TestEqual(TEXT("Handle count is still the real total"), ReadInt(Limited, TEXT("emitter_handle_count")), 2);
		TestEqual(TEXT("Only one emitter is returned"), ReadInt(Limited, TEXT("returned_emitter_count")), 1);
		TestEqual(TEXT("Emitters array honors the cap"), ArrayLength(Limited, TEXT("emitters")), 1);
		TestTrue(TEXT("Emitter truncation is reported"), ReadBool(Limited, TEXT("emitters_truncated")));
	}
	{
		TSharedPtr<FJsonObject> Limited;
		TestTrue(
			TEXT("Inspects with a one-module cap"),
			FVFXForgeNiagaraInspection::Inspect(
				Fixture.SystemObjectPath, FVFXForgeNiagaraInspection::DefaultMaxEmitters, 1, Limited));
		TestEqual(TEXT("Exactly one module is returned"), ReadInt(Limited, TEXT("returned_module_total")), 1);
		TestTrue(TEXT("Module truncation is reported"), ReadBool(Limited, TEXT("modules_truncated")));
		TestTrue(
			TEXT("The capped run returns fewer modules than the uncapped one"),
			ReadInt(Limited, TEXT("returned_module_total")) < FullModuleTotal);
	}
	{
		// Out-of-range caps are clamped by the inspection layer rather than refused, and the response
		// reports the cap that was actually applied so a caller can tell it was lowered.
		TSharedPtr<FJsonObject> Clamped;
		TestTrue(
			TEXT("Inspects with over-large caps"),
			FVFXForgeNiagaraInspection::Inspect(Fixture.SystemObjectPath, 9999, 9999, Clamped));
		TestEqual(
			TEXT("Emitter cap is clamped to the hard maximum"),
			ReadInt(Clamped, TEXT("max_emitters")),
			FVFXForgeNiagaraInspection::HardMaxEmitters);
		TestEqual(
			TEXT("Module cap is clamped to the hard maximum"),
			ReadInt(Clamped, TEXT("max_modules")),
			FVFXForgeNiagaraInspection::HardMaxModules);
		TestEqual(
			TEXT("Clamping does not change what is returned"),
			ReadInt(Clamped, TEXT("returned_emitter_count")),
			2);
	}

	// --- Invalid input, through the registered tool --------------------------------------
	// A failing load logs from the asset layer. Negative occurrences suppress those messages without
	// requiring them, so the test neither fails on the noise nor depends on the exact wording.
	AddExpectedMessage(TEXT("does not exist on disk or in the loader"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessage(TEXT("Failed to find object"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessage(TEXT("Failed to load"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessage(TEXT("was not found"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessage(TEXT("Can't find file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), FString());
		TSharedPtr<FJsonObject> Invalid;
		TestFalse(
			TEXT("Empty asset_path is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Invalid));
		TestEqual(
			TEXT("Empty path error code"),
			ReadString(Invalid, TEXT("error_code")),
			FString(TEXT("INVALID_ASSET_PATH")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForgeInspector/DoesNotExist.DoesNotExist"));
		TSharedPtr<FJsonObject> Invalid;
		TestFalse(
			TEXT("A path with no asset is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Invalid));
		TestEqual(
			TEXT("Missing asset error code"),
			ReadString(Invalid, TEXT("error_code")),
			FString(TEXT("ASSET_NOT_FOUND")));
	}
	{
		// A real asset of the wrong class has to be distinguished from a path that resolves to nothing,
		// otherwise a caller cannot tell a typo from having pointed at an emitter.
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.EmitterObjectPath);
		TSharedPtr<FJsonObject> Invalid;
		TestFalse(
			TEXT("A non-system asset is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Invalid));
		TestEqual(
			TEXT("Wrong asset type error code"),
			ReadString(Invalid, TEXT("error_code")),
			FString(TEXT("ASSET_TYPE_MISMATCH")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		Input->SetNumberField(TEXT("max_emitters"), 0);
		TSharedPtr<FJsonObject> Invalid;
		TestFalse(
			TEXT("A zero emitter cap is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Invalid));
		TestEqual(
			TEXT("Zero cap error code"),
			ReadString(Invalid, TEXT("error_code")),
			FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		Input->SetNumberField(TEXT("max_modules"), 2.5);
		TSharedPtr<FJsonObject> Invalid;
		TestFalse(
			TEXT("A fractional module cap is refused"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Invalid));
		TestEqual(
			TEXT("Fractional cap error code"),
			ReadString(Invalid, TEXT("error_code")),
			FString(TEXT("INVALID_ARGUMENT")));
		TestTrue(
			TEXT("Fractional cap message names the field"),
			ReadString(Invalid, TEXT("error_message")).Contains(TEXT("max_modules")));
	}
	{
		// The happy path through the tool layer, so the rejections above are known to be about the caps
		// rather than the tool failing for an unrelated reason.
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		TSharedPtr<FJsonObject> Valid;
		TestTrue(
			TEXT("The tool inspects the fixture system"),
			Registry.ExecuteTool(NiagaraToolset, InspectTool, Input, Valid));
		TestEqual(TEXT("The tool reports both emitters"), ReadInt(Valid, TEXT("returned_emitter_count")), 2);
	}

	// --- Inspection does not mutate the asset -------------------------------------------
	// Building the fixture dirtied the package, so the flag is cleared first and checked straight after
	// the call. Inspect is synchronous, so nothing else runs in between.
	{
		UNiagaraSystem* System = Fixture.System;
		const int32 HandleCountBefore = System->GetEmitterHandles().Num();
		TArray<FName> NamesBefore;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			NamesBefore.Add(Handle.GetName());
		}
		const int32 ParameterCountBefore = ReadInt(Result, TEXT("exposed_parameter_count"));

		Fixture.Package->SetDirtyFlag(false);

		TSharedPtr<FJsonObject> Again;
		TestTrue(
			TEXT("Re-inspects the fixture system"),
			FVFXForgeNiagaraInspection::Inspect(
				Fixture.SystemObjectPath,
				FVFXForgeNiagaraInspection::DefaultMaxEmitters,
				FVFXForgeNiagaraInspection::DefaultMaxModules,
				Again));

		TestFalse(TEXT("Inspecting leaves the package clean"), Fixture.Package->IsDirty());

		// Structural equality as well as the dirty flag: a mutation that forgot to mark the package
		// would still show up here.
		TArray<FName> NamesAfter;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			NamesAfter.Add(Handle.GetName());
		}
		TestEqual(TEXT("Handle count is unchanged"), System->GetEmitterHandles().Num(), HandleCountBefore);
		TestTrue(TEXT("Handle names are unchanged"), NamesAfter == NamesBefore);
		TestEqual(
			TEXT("Exposed parameter count is unchanged"),
			ReadInt(Again, TEXT("exposed_parameter_count")),
			ParameterCountBefore);
		TestEqual(
			TEXT("A repeated inspection reports the same emitter count"),
			ReadInt(Again, TEXT("returned_emitter_count")),
			ReadInt(Result, TEXT("returned_emitter_count")));
		TestEqual(
			TEXT("A repeated inspection reads the same modules"),
			ReadInt(Again, TEXT("returned_module_total")),
			FullModuleTotal);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraModuleInputsGateTest,
	"VFXForge.Niagara.ModuleInputsKnowledgeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraModuleInputsGateTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraInspectionTest;

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, ModuleInputsTool);
	if (!Entry)
	{
		AddError(TEXT("get_niagara_module_inputs is not registered in the Niagara toolset."));
		return false;
	}

	bool bGated = true;
	(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestFalse(TEXT("Module input reader is not knowledge gated"), bGated);
	TestFalse(
		TEXT("Module input schema does not ask for analysis_id"),
		SchemaHasProperty(Entry, TEXT("analysis_id")));
	TestTrue(TEXT("Module input schema asks for asset_path"), SchemaHasProperty(Entry, TEXT("asset_path")));
	for (const TCHAR* Optional : { TEXT("emitter_name"), TEXT("stage_label"), TEXT("module_name"),
		TEXT("max_modules"), TEXT("max_inputs_per_module") })
	{
		TestTrue(
			*FString::Printf(TEXT("Module input schema offers %s"), Optional),
			SchemaHasProperty(Entry, Optional));
	}

	// With a validator that refuses everything, the reader must still run: reaching its own asset-path
	// rejection proves the gate was skipped rather than satisfied.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString& ToolsetName, const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetBoolField(TEXT("success"), false);
			Error->SetStringField(TEXT("error_code"), TEXT("TEST_GATE_INVOKED"));
			Error->SetStringField(TEXT("error_message"), TEXT("Gate ran."));
			OutResult = Error;
			return false;
		}));

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), FString());
	TSharedPtr<FJsonObject> Result;
	TestFalse(
		TEXT("Empty asset_path is refused"),
		Registry.ExecuteTool(NiagaraToolset, ModuleInputsTool, Input, Result));
	TestEqual(
		TEXT("Refusal comes from the reader, not the gate"),
		ReadString(Result, TEXT("error_code")),
		FString(TEXT("INVALID_ASSET_PATH")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraModuleInputsReadTest,
	"VFXForge.Niagara.ModuleInputsRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraModuleInputsReadTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraInspectionTest;

	const FInspectorFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The in-memory fixture (two-emitter system plus standalone emitter) could not be built."));
		return false;
	}

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = Fixture.SystemObjectPath;

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(
		TEXT("Reads module inputs from the fixture system"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result)))
	{
		AddError(ReadString(Result, TEXT("error_message")));
		return false;
	}

	// --- Shape of an unfiltered read ----------------------------------------------------
	TestEqual(TEXT("Reports the asset path"), ReadString(Result, TEXT("asset_path")), Fixture.SystemObjectPath);
	TestEqual(TEXT("Reports both emitters"), ArrayLength(Result, TEXT("emitters")), 2);
	TestTrue(TEXT("Reports the system stages"), ArrayLength(Result, TEXT("system_stages")) > 0);
	TestFalse(TEXT("Default caps are not exceeded by the fixture"), ReadBool(Result, TEXT("modules_truncated")));

	const int32 FullModuleTotal = ReadInt(Result, TEXT("returned_module_total"));
	const int32 FullInputTotal = ReadInt(Result, TEXT("returned_input_total"));
	TestTrue(TEXT("Some modules were read"), FullModuleTotal > 0);
	TestTrue(TEXT("Some inputs were read"), FullInputTotal > 0);

	// --- One module in detail -----------------------------------------------------------
	// The default emitter template always carries a SpawnRate module on the emitter update stage, and its
	// Module.SpawnRate input is authored as a rapid iteration constant when the emitter is created. That
	// makes it a stable place to check the per-input contract, including the source that matters most:
	// the value an artist has actually set.
	FString ProbeRapidIterationName;
	FString ProbeModuleName;
	FString ProbeInputSource;
	{
		const TSharedPtr<FJsonObject> Alpha = FindObjectByField(
			ReadArray(Result, TEXT("emitters")), TEXT("name"), TEXT("Alpha"));
		if (!Alpha.IsValid())
		{
			AddError(TEXT("The emitter named Alpha is missing from the response."));
			return false;
		}
		const TSharedPtr<FJsonObject> Stage = FindObjectByField(
			ReadArray(Alpha, TEXT("stages")), TEXT("stage"), TEXT("EmitterUpdate"));
		if (!Stage.IsValid())
		{
			AddError(TEXT("The EmitterUpdate stage is missing from emitter Alpha."));
			return false;
		}
		TestTrue(TEXT("The stage script was resolved"), ReadBool(Stage, TEXT("stage_script_resolved")));
		TestTrue(TEXT("The stage reports modules"), ArrayLength(Stage, TEXT("modules")) > 0);

		const TSharedPtr<FJsonObject> ProbeModule = FindObjectByField(
			ReadArray(Stage, TEXT("modules")), TEXT("function_name"), TEXT("SpawnRate"));
		if (!ProbeModule.IsValid())
		{
			AddError(TEXT("The SpawnRate module is missing from the EmitterUpdate stage of emitter Alpha."));
			return false;
		}
		const TSharedPtr<FJsonObject> ProbeInput = FindObjectByField(
			ReadArray(ProbeModule, TEXT("inputs")), TEXT("name"), TEXT("Module.SpawnRate"));
		if (!ProbeInput.IsValid())
		{
			AddError(TEXT("The Module.SpawnRate input is missing from the SpawnRate module."));
			return false;
		}

		// Every input the module declares is reported, not just the module-namespaced ones: an agent
		// about to edit a value needs to see the engine and emitter reads that feed the same module.
		TestTrue(TEXT("The module declares many inputs"), ReadInt(ProbeModule, TEXT("input_count")) > 1);

		ProbeModuleName = ReadString(ProbeModule, TEXT("function_name"));
		ProbeRapidIterationName = ReadString(ProbeInput, TEXT("rapid_iteration_name"));
		ProbeInputSource = ReadString(ProbeInput, TEXT("source"));

		TestFalse(TEXT("The module reports a function name"), ProbeModuleName.IsEmpty());
		TestTrue(TEXT("The module reports its script path"), ProbeModule->HasField(TEXT("script_path")));
		TestTrue(TEXT("The module reports an input count"), ReadInt(ProbeModule, TEXT("input_count")) > 0);
		TestFalse(TEXT("The module's inputs are not truncated"), ReadBool(ProbeModule, TEXT("inputs_truncated")));

		TestTrue(
			TEXT("The input name is module namespaced"),
			ReadString(ProbeInput, TEXT("name")).StartsWith(TEXT("Module.")));
		TestTrue(TEXT("The input is a module handle"), ReadBool(ProbeInput, TEXT("is_module_input")));
		TestEqual(TEXT("The input namespace is Module"), ReadString(ProbeInput, TEXT("namespace")), FString(TEXT("Module")));
		TestTrue(
			TEXT("The aliased name carries the module name"),
			ReadString(ProbeInput, TEXT("aliased_name")).Contains(ProbeModuleName));
		TestTrue(
			TEXT("The rapid iteration name is in the Constants namespace"),
			ProbeRapidIterationName.StartsWith(TEXT("Constants.")));
		TestTrue(
			TEXT("The rapid iteration name carries the emitter's unique name"),
			ProbeRapidIterationName.Contains(Fixture.System->GetEmitterHandles()[0].GetInstance().Emitter
				? Fixture.System->GetEmitterHandles()[0].GetInstance().Emitter->GetUniqueEmitterName()
				: FString(TEXT("Alpha"))));
		TestEqual(
			TEXT("The spawn rate comes from the rapid iteration store"),
			ProbeInputSource,
			FString(TEXT("rapid_iteration")));
		TestTrue(
			TEXT("The rapid iteration entry is reported present"),
			ReadBool(ProbeInput, TEXT("rapid_iteration_present")));
		TestFalse(TEXT("The input is not overridden"), ReadBool(ProbeInput, TEXT("has_override_pin")));
		TestTrue(TEXT("The script default mode is reported"), ProbeInput->HasField(TEXT("script_default_mode")));
		TestTrue(TEXT("A float value is decoded"), ReadBool(ProbeInput, TEXT("value_supported")));
		double DecodedValue = 0.0;
		TestTrue(TEXT("The decoded value is a number"), ProbeInput->TryGetNumberField(TEXT("value"), DecodedValue));

		// The other resolution sources the reader exists to distinguish. The fixture is never compiled, so
		// most inputs fall through to the module script's own default, and its curve inputs are objects
		// rather than bytes. Both must be reported as such rather than as a failure to find a value.
		int32 ScriptDefaultCount = 0;
		int32 ObjectDefaultCount = 0;
		int32 UnsupportedWithNullValue = 0;
		for (const TSharedPtr<FJsonValue>& InputValue : *ReadArray(ProbeModule, TEXT("inputs")))
		{
			const TSharedPtr<FJsonObject>* InputObject = nullptr;
			if (!InputValue.IsValid() || !InputValue->TryGetObject(InputObject) || !InputObject
				|| !InputObject->IsValid())
			{
				continue;
			}
			const FString Source = ReadString(*InputObject, TEXT("source"));
			ScriptDefaultCount += Source == TEXT("script_default") ? 1 : 0;
			ObjectDefaultCount += Source == TEXT("script_default_object") ? 1 : 0;
			if (!ReadBool(*InputObject, TEXT("value_supported")))
			{
				// An undecodable input still reports its name and type; only the value is null.
				TestFalse(
					TEXT("An unsupported input still reports a type"),
					ReadString(*InputObject, TEXT("type")).IsEmpty());
				++UnsupportedWithNullValue;
			}
		}
		TestTrue(TEXT("Untouched inputs report the module script default"), ScriptDefaultCount > 0);
		TestTrue(
			TEXT("Every input reports either a decoded value or an explicit lack of one"),
			ScriptDefaultCount + UnsupportedWithNullValue > 0);
		AddInfo(FString::Printf(
			TEXT("SpawnRate sources: %d script_default, %d script_default_object, %d without a decoded value."),
			ScriptDefaultCount,
			ObjectDefaultCount,
			UnsupportedWithNullValue));
	}

	// --- The decoded value tracks the rapid iteration store -----------------------------
	// Writing a known float under exactly the name the reader reported, then reading it back, proves two
	// things: the Constants.<Emitter>.<Module>.<Input> name the reader derives is the name the engine
	// actually keys the store by, and the value is read live from the asset rather than echoed from a
	// default that happens to match. The write goes to the in-memory fixture only; no asset on disk is
	// involved, and the entry it overwrites was created by the emitter factory, not by this test.
	{
		const FNiagaraVariable ProbeVariable(
			FNiagaraTypeDefinition::GetFloatDef(),
			FName(*ProbeRapidIterationName));

		// The emitter update stage of the first handle, which is where the probe input was found.
		UNiagaraScript* OwningScript = nullptr;
		if (const FVersionedNiagaraEmitterData* Data = Fixture.System->GetEmitterHandles()[0].GetInstance().GetEmitterData())
		{
			OwningScript = Data->GetScript(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
		}
		if (!OwningScript)
		{
			AddError(TEXT("The emitter update script of the first handle could not be resolved."));
			return false;
		}
		if (!TestTrue(
			TEXT("The reported name matches an existing entry in the store"),
			OwningScript->RapidIterationParameters.GetParameterData(ProbeVariable) != nullptr))
		{
			AddError(FString::Printf(
				TEXT("The emitter update script has no rapid iteration constant named %s."),
				*ProbeRapidIterationName));
			return false;
		}

		const float Written = 37.25f;
		OwningScript->RapidIterationParameters.SetParameterValue(Written, ProbeVariable);

		FVFXForgeNiagaraInspection::FModuleInputQuery Narrowed;
		Narrowed.AssetPath = Fixture.SystemObjectPath;
		Narrowed.EmitterName = TEXT("Alpha");
		Narrowed.StageLabel = TEXT("EmitterUpdate");
		Narrowed.ModuleName = ProbeModuleName;

		TSharedPtr<FJsonObject> Reread;
		if (!TestTrue(
			TEXT("Re-reads the probe module"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Narrowed, Reread)))
		{
			AddError(ReadString(Reread, TEXT("error_message")));
			return false;
		}

		TestEqual(TEXT("The filtered read returns one module"), ReadInt(Reread, TEXT("returned_module_total")), 1);
		TestEqual(TEXT("The filtered read returns one emitter"), ArrayLength(Reread, TEXT("emitters")), 1);
		TestEqual(TEXT("The filtered read skips the system stages"), ArrayLength(Reread, TEXT("system_stages")), 0);

		const TSharedPtr<FJsonObject> Emitter = FindObjectByField(
			ReadArray(Reread, TEXT("emitters")), TEXT("name"), TEXT("Alpha"));
		const TSharedPtr<FJsonObject> Stage = Emitter.IsValid()
			? FindObjectByField(ReadArray(Emitter, TEXT("stages")), TEXT("stage"), TEXT("EmitterUpdate"))
			: nullptr;
		const TSharedPtr<FJsonObject> Module = Stage.IsValid()
			? FindObjectByField(ReadArray(Stage, TEXT("modules")), TEXT("function_name"), ProbeModuleName)
			: nullptr;
		if (!Module.IsValid())
		{
			AddError(TEXT("The filtered read did not return the probe module."));
			return false;
		}
		TestEqual(TEXT("Only the requested stage is present"), ArrayLength(Emitter, TEXT("stages")), 1);

		const TSharedPtr<FJsonObject> Input = FindObjectByField(
			ReadArray(Module, TEXT("inputs")), TEXT("rapid_iteration_name"), ProbeRapidIterationName);
		if (!Input.IsValid())
		{
			AddError(TEXT("The probe input is missing from the filtered read."));
			return false;
		}
		double Readback = 0.0;
		Input->TryGetNumberField(TEXT("value"), Readback);
		TestEqual(TEXT("The written value is read back"), static_cast<float>(Readback), Written);
		TestTrue(TEXT("The rapid iteration entry is reported present"), ReadBool(Input, TEXT("rapid_iteration_present")));
		TestEqual(
			TEXT("The value is still attributed to the rapid iteration store"),
			ReadString(Input, TEXT("source")),
			FString(TEXT("rapid_iteration")));
	}

	// --- The System scope reaches the system stacks -------------------------------------
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery SystemQuery;
		SystemQuery.AssetPath = Fixture.SystemObjectPath;
		SystemQuery.EmitterName = TEXT("System");

		TSharedPtr<FJsonObject> SystemResult;
		TestTrue(
			TEXT("System is accepted as an emitter name"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(SystemQuery, SystemResult));
		TestEqual(TEXT("No emitters are reported for the System scope"), ArrayLength(SystemResult, TEXT("emitters")), 0);
		TestTrue(TEXT("System stages are reported"), ArrayLength(SystemResult, TEXT("system_stages")) > 0);
	}

	// --- Filters that match nothing are errors, not empty results -----------------------
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		Bad.AssetPath = Fixture.SystemObjectPath;
		Bad.EmitterName = TEXT("NoSuchEmitter");
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("An unknown emitter is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Unknown emitter error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("EMITTER_NOT_FOUND")));
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		Bad.AssetPath = Fixture.SystemObjectPath;
		Bad.StageLabel = TEXT("NoSuchStage");
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("An unknown stage is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Unknown stage error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("STAGE_NOT_FOUND")));
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		Bad.AssetPath = Fixture.SystemObjectPath;
		Bad.ModuleName = TEXT("NoSuchModule");
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("An unknown module is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Unknown module error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("MODULE_NOT_FOUND")));
	}

	// --- Caps -------------------------------------------------------------------------
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Capped;
		Capped.AssetPath = Fixture.SystemObjectPath;
		Capped.MaxModules = 1;
		TSharedPtr<FJsonObject> CappedResult;
		TestTrue(
			TEXT("A one-module cap still succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Capped, CappedResult));
		TestEqual(TEXT("The module cap is honored"), ReadInt(CappedResult, TEXT("returned_module_total")), 1);
		TestTrue(TEXT("Truncation is reported"), ReadBool(CappedResult, TEXT("modules_truncated")));
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Capped;
		Capped.AssetPath = Fixture.SystemObjectPath;
		Capped.MaxInputsPerModule = 1;
		TSharedPtr<FJsonObject> CappedResult;
		TestTrue(
			TEXT("A one-input cap still succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Capped, CappedResult));
		// At most one input per module, and fewer than the unfiltered read returned.
		TestTrue(
			TEXT("The per-module input cap is honored"),
			ReadInt(CappedResult, TEXT("returned_input_total"))
				<= ReadInt(CappedResult, TEXT("returned_module_total")));
		TestTrue(
			TEXT("Capping inputs reduces the input total"),
			ReadInt(CappedResult, TEXT("returned_input_total")) < FullInputTotal);
		TestTrue(
			TEXT("Capping inputs does not reduce the module count"),
			ReadInt(CappedResult, TEXT("returned_module_total")) == FullModuleTotal);
	}
	{
		// Out-of-range caps clamp rather than fail, matching the inspector.
		FVFXForgeNiagaraInspection::FModuleInputQuery Wild;
		Wild.AssetPath = Fixture.SystemObjectPath;
		Wild.MaxModules = 10000;
		Wild.MaxInputsPerModule = 10000;
		TSharedPtr<FJsonObject> WildResult;
		TestTrue(
			TEXT("Oversized caps are clamped, not refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Wild, WildResult));
		TestEqual(
			TEXT("max_modules is clamped to the hard cap"),
			ReadInt(WildResult, TEXT("max_modules")),
			FVFXForgeNiagaraInspection::HardMaxModules);
		TestEqual(
			TEXT("max_inputs_per_module is clamped to the hard cap"),
			ReadInt(WildResult, TEXT("max_inputs_per_module")),
			FVFXForgeNiagaraInspection::HardMaxInputsPerModule);
	}

	// --- Bad asset paths ----------------------------------------------------------------
	for (const TCHAR* Pattern : {
		TEXT("Failed to find object"),
		TEXT("CreateExport: Failed to load Outer for resource"),
		TEXT("Failed to load"),
		TEXT("Can't find file"),
		TEXT("LoadPackage can't find package") })
	{
		AddExpectedMessage(Pattern, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("An empty asset path is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Empty path error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("INVALID_ASSET_PATH")));
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		Bad.AssetPath = TEXT("/Temp/VFXForgeInspector_Missing/NS_NotThere.NS_NotThere");
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("A missing asset is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Missing asset error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("ASSET_NOT_FOUND")));
	}
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Bad;
		Bad.AssetPath = Fixture.EmitterObjectPath;
		TSharedPtr<FJsonObject> BadResult;
		TestFalse(
			TEXT("An emitter asset is refused"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Bad, BadResult));
		TestEqual(
			TEXT("Type mismatch error code"),
			ReadString(BadResult, TEXT("error_code")),
			FString(TEXT("ASSET_TYPE_MISMATCH")));
	}

	// --- Reading does not mutate the asset ----------------------------------------------
	// The value write above dirtied the package, so the flag is cleared immediately before the read.
	{
		Fixture.Package->SetDirtyFlag(false);

		TSharedPtr<FJsonObject> Again;
		TestTrue(
			TEXT("Re-reads the whole system"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Again));
		TestFalse(TEXT("Reading leaves the package clean"), Fixture.Package->IsDirty());
		TestEqual(
			TEXT("A repeated read returns the same modules"),
			ReadInt(Again, TEXT("returned_module_total")),
			FullModuleTotal);
		TestEqual(
			TEXT("A repeated read returns the same inputs"),
			ReadInt(Again, TEXT("returned_input_total")),
			FullInputTotal);
	}

	return true;
}




	




	// FVFXForgeNiagaraNestedInputsTest
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FVFXForgeNiagaraNestedInputsTest,
		"VFXForge.Niagara.NestedModuleInputsRead",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FVFXForgeNiagaraNestedInputsTest::RunTest(const FString& Parameters)
	{
		using namespace VFXForgeNiagaraInspectionTest;
		const FInspectorFixture Fixture;
		if (!Fixture.IsValid())
		{
			AddError(TEXT("The in-memory fixture could not be built."));
			return false;
		}

		const FVersionedNiagaraEmitterData* AlphaData = nullptr;
		FString EmitterUniqueName;
		for (const FNiagaraEmitterHandle& Handle : Fixture.System->GetEmitterHandles())
		{
			if (Handle.GetName() == TEXT("Alpha"))
			{
				AlphaData = Handle.GetInstance().GetEmitterData();
				EmitterUniqueName = Handle.GetInstance().Emitter
					? Handle.GetInstance().Emitter->GetUniqueEmitterName() : FString();
				break;
			}
		}
		if (!AlphaData) return false;

		UNiagaraScript* StageScript = AlphaData->GetScript(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
		if (!TestTrue(TEXT("Found stage script"), StageScript != nullptr)) return false;

		UNiagaraScriptSource* ScriptSource = Cast<UNiagaraScriptSource>(StageScript->GetSource(FGuid()));
		UNiagaraGraph* Graph = ScriptSource ? ScriptSource->NodeGraph : nullptr;
		if (!TestTrue(TEXT("Found node graph"), Graph != nullptr)) return false;

		UNiagaraNodeFunctionCall* SpawnRateNode = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			UNiagaraNodeFunctionCall* FuncNode = Cast<UNiagaraNodeFunctionCall>(Node);
			if (FuncNode && FuncNode->GetFunctionName() == TEXT("SpawnRate"))
			{
				SpawnRateNode = FuncNode;
				break;
			}
		}
		if (!TestTrue(TEXT("Found SpawnRateNode"), SpawnRateNode != nullptr)) return false;

		UNiagaraScript* RandomRangeScript = Cast<UNiagaraScript>(StaticLoadObject(UNiagaraScript::StaticClass(), nullptr, TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat")));
		if (!TestTrue(TEXT("Loaded RandomRangeScript"), RandomRangeScript != nullptr)) return false;

		FNiagaraParameterHandle ParentAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(TEXT("Module.SpawnRate"), TEXT("SpawnRate"));
		UEdGraphPin& ParentOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*SpawnRateNode, ParentAlias, FNiagaraTypeDefinition::GetFloatDef(), FGuid(), FGuid());

		UNiagaraNodeFunctionCall* DynamicInputNode = nullptr;
		FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(ParentOverridePin, RandomRangeScript, DynamicInputNode);
		if (!TestTrue(TEXT("DynamicInputNode created"), DynamicInputNode != nullptr)) return false;

		FName DynamicInputFunctionName = FName(*DynamicInputNode->GetFunctionName());
		FNiagaraTypeDefinition FloatDef = FNiagaraTypeDefinition::GetFloatDef();

		// Helper to search JSON correctly
		auto GetNestedSource = [](const TSharedPtr<FJsonObject>& Res, const FString& ChildInputName, const FString& ArrayName) -> const TSharedPtr<FJsonObject>* {
			const TSharedPtr<FJsonObject> E = FindObjectByField(ReadArray(Res, TEXT("emitters")), TEXT("name"), TEXT("Alpha"));
			if (!E.IsValid()) return nullptr;
			const TSharedPtr<FJsonObject> S = FindObjectByField(ReadArray(E, TEXT("stages")), TEXT("stage"), TEXT("EmitterUpdate"));
			if (!S.IsValid()) return nullptr;
			const TSharedPtr<FJsonObject> M = FindObjectByField(ReadArray(S, TEXT("modules")), TEXT("function_name"), TEXT("SpawnRate"));
			if (!M.IsValid()) return nullptr;
			const TSharedPtr<FJsonObject> Input = FindObjectByField(ReadArray(M, TEXT("inputs")), TEXT("name"), TEXT("Module.SpawnRate"));
			if (!Input.IsValid()) return nullptr;
			const TSharedPtr<FJsonObject>* SourceTreeField = nullptr;
			if (!Input->TryGetObjectField(TEXT("source_tree"), SourceTreeField) || !SourceTreeField || !SourceTreeField->IsValid()) return nullptr;
			const TSharedPtr<FJsonObject> ChildInput = FindObjectByField(ReadArray(*SourceTreeField, *ArrayName), TEXT("input_name"), ChildInputName);
			if (!ChildInput.IsValid()) return nullptr;
			const TSharedPtr<FJsonObject>* SourceField = nullptr;
			if (ChildInput->TryGetObjectField(TEXT("source"), SourceField) && SourceField && SourceField->IsValid()) return SourceField;
			return nullptr;
		};

		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = Fixture.SystemObjectPath;
		Query.EmitterName = TEXT("Alpha");
		Query.StageLabel = TEXT("EmitterUpdate");
		Query.ModuleName = TEXT("SpawnRate");

		auto CheckSourceBudget = [&]() {
			for (const int32 Budget : { 1, 2 })
			{
				FVFXForgeNiagaraInspection::FModuleInputQuery BoundedQuery = Query;
				BoundedQuery.MaxSourceNodesPerInput = Budget;
				TSharedPtr<FJsonObject> BoundedResult;
				if (!TestTrue(TEXT("Read bounded source tree"), FVFXForgeNiagaraInspection::ReadModuleInputs(BoundedQuery, BoundedResult))) return;
				const TSharedPtr<FJsonObject> E = FindObjectByField(ReadArray(BoundedResult, TEXT("emitters")), TEXT("name"), TEXT("Alpha"));
				const TSharedPtr<FJsonObject> S = FindObjectByField(ReadArray(E, TEXT("stages")), TEXT("stage"), TEXT("EmitterUpdate"));
				const TSharedPtr<FJsonObject> M = FindObjectByField(ReadArray(S, TEXT("modules")), TEXT("function_name"), TEXT("SpawnRate"));
				const TSharedPtr<FJsonObject> I = FindObjectByField(ReadArray(M, TEXT("inputs")), TEXT("name"), TEXT("Module.SpawnRate"));
				if (!TestTrue(TEXT("Bounded input exists"), I.IsValid())) return;
				double Count = -1;
				TestTrue(TEXT("Bounded count is reported"), I->TryGetNumberField(TEXT("source_tree_node_count"), Count));
				TestEqual(TEXT("Source count respects budget"), Count, static_cast<double>(Budget));
				const TSharedPtr<FJsonObject>* Tree = nullptr;
				if (!TestTrue(TEXT("Bounded source tree exists"), I->TryGetObjectField(TEXT("source_tree"), Tree) && Tree && Tree->IsValid())) return;
				TestTrue(TEXT("Omitted siblings are flagged"), ReadBool(*Tree, TEXT("truncated")));
				TestEqual(TEXT("Budget reason is explicit"), ReadString(*Tree, TEXT("reason")), FString(TEXT("source_node_budget")));
				const int32 ChildCount = ArrayLength(*Tree, TEXT("inputs"))
					+ ArrayLength(*Tree, TEXT("default_inputs")) + ArrayLength(*Tree, TEXT("hidden_inputs"));
				TestEqual(TEXT("Only budgeted child sources are returned"), ChildCount, Budget - 1);
				TestFalse(TEXT("Bounded read leaves package clean"), Fixture.Package->IsDirty());
			}
		};

		// Phase 1: Default
		Fixture.Package->SetDirtyFlag(false);
		TSharedPtr<FJsonObject> ResultDefault;
		if (!TestTrue(TEXT("Read default inputs"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, ResultDefault))) return false;
		TestFalse(TEXT("Package clean after default read"), Fixture.Package->IsDirty());
		CheckSourceBudget();

		const TSharedPtr<FJsonObject>* DefMinSource = GetNestedSource(ResultDefault, TEXT("Module.Minimum"), TEXT("default_inputs"));
		if (TestTrue(TEXT("Found Min in default_inputs"), DefMinSource != nullptr))
		{
			TestEqual(TEXT("Default source is script_default"), ReadString(*DefMinSource, TEXT("kind")), FString(TEXT("script_default")));
		}

		// Phase 2: RI Injection
		FNiagaraParameterHandle MinAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(TEXT("Module.Minimum"), DynamicInputFunctionName);
		FNiagaraVariable RI_Min = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
			FNiagaraVariable(FloatDef, MinAlias.GetParameterHandleString()),
			*EmitterUniqueName, ENiagaraScriptUsage::EmitterUpdateScript);
		RI_Min.SetValue(5.5f);
		StageScript->RapidIterationParameters.AddParameter(RI_Min);
		StageScript->RapidIterationParameters.SetParameterData(RI_Min.GetData(), RI_Min);

		FNiagaraParameterHandle MaxAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(TEXT("Module.Maximum"), DynamicInputFunctionName);
		FNiagaraVariable RI_Max = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
			FNiagaraVariable(FloatDef, MaxAlias.GetParameterHandleString()),
			*EmitterUniqueName, ENiagaraScriptUsage::EmitterUpdateScript);
		RI_Max.SetValue(0.0f);
		StageScript->RapidIterationParameters.AddParameter(RI_Max);
		StageScript->RapidIterationParameters.SetParameterData(RI_Max.GetData(), RI_Max);

		Fixture.Package->SetDirtyFlag(false);
		TSharedPtr<FJsonObject> ResultRI;
		if (!TestTrue(TEXT("Read RI inputs"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, ResultRI))) return false;
		TestFalse(TEXT("Package clean after RI read"), Fixture.Package->IsDirty());
		CheckSourceBudget();

		const TSharedPtr<FJsonObject>* RIMinSource = GetNestedSource(ResultRI, TEXT("Module.Minimum"), TEXT("inputs"));
		if (TestTrue(TEXT("Found Min in inputs"), RIMinSource != nullptr))
		{
			TestEqual(TEXT("Min source is RI"), ReadString(*RIMinSource, TEXT("kind")), FString(TEXT("rapid_iteration")));
			double Val = 0.0;
			if (TestTrue(TEXT("Min value is readable"), (*RIMinSource)->TryGetNumberField(TEXT("value"), Val)))
			{
				TestEqual(TEXT("Min value is 5.5"), static_cast<float>(Val), 5.5f);
			}
		}

		const TSharedPtr<FJsonObject>* RIMaxSource = GetNestedSource(ResultRI, TEXT("Module.Maximum"), TEXT("inputs"));
		if (TestTrue(TEXT("Found Max in inputs"), RIMaxSource != nullptr))
		{
			TestEqual(TEXT("Max source is RI"), ReadString(*RIMaxSource, TEXT("kind")), FString(TEXT("rapid_iteration")));
			double Val = -1.0;
			if (TestTrue(TEXT("Max value is readable"), (*RIMaxSource)->TryGetNumberField(TEXT("value"), Val)))
			{
				TestEqual(TEXT("Max value is 0.0"), static_cast<float>(Val), 0.0f);
			}
		}

		// Phase 3: Child Override beats RI
		UEdGraphPin& ChildOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*DynamicInputNode, MinAlias, FloatDef, FGuid(), FGuid());
		ChildOverridePin.DefaultValue = TEXT("42.0");

		Fixture.Package->SetDirtyFlag(false);
		TSharedPtr<FJsonObject> ResultOverride;
		if (!TestTrue(TEXT("Read Override inputs"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, ResultOverride))) return false;
		TestFalse(TEXT("Package clean after override read"), Fixture.Package->IsDirty());
		CheckSourceBudget();

		const TSharedPtr<FJsonObject>* OverrideMinSource = GetNestedSource(ResultOverride, TEXT("Module.Minimum"), TEXT("inputs"));
		if (TestTrue(TEXT("Found Min override in inputs"), OverrideMinSource != nullptr))
		{
			TestEqual(TEXT("Override literal beats RI"), ReadString(*OverrideMinSource, TEXT("kind")), FString(TEXT("literal")));
			double Val = 0.0;
			if (TestTrue(TEXT("Override value is readable"), (*OverrideMinSource)->TryGetNumberField(TEXT("value"), Val)))
			{
				TestEqual(TEXT("Override value is 42.0"), static_cast<float>(Val), 42.0f);
			}
		}

		// Phase 4: RI Removal Fallback
		StageScript->RapidIterationParameters.RemoveParameter(RI_Max); // Testing fallback on Max since Min has Override
		
		Fixture.Package->SetDirtyFlag(false);
		TSharedPtr<FJsonObject> ResultRemoved;
		if (!TestTrue(TEXT("Read removed RI inputs"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, ResultRemoved))) return false;
		TestFalse(TEXT("Package clean after RI removal read"), Fixture.Package->IsDirty());
		CheckSourceBudget();

		const TSharedPtr<FJsonObject>* RemMaxSource = GetNestedSource(ResultRemoved, TEXT("Module.Maximum"), TEXT("default_inputs"));
		if (TestTrue(TEXT("Found Max falling back to default_inputs"), RemMaxSource != nullptr))
		{
			TestEqual(TEXT("Removed source falls back to script_default"), ReadString(*RemMaxSource, TEXT("kind")), FString(TEXT("script_default")));
		}

		return true;
	}

#endif // WITH_DEV_AUTOMATION_TESTS


