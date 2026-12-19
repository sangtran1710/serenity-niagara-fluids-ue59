#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeNiagaraInputResolver.h"
#include "VFXForgeNiagaraCurveChannels.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "NiagaraComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "Curves/RichCurve.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "NiagaraCommon.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraVariableMetaData.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

#include <limits>

/**
 * Coverage for set_niagara_module_input_curve and get_niagara_module_input_curve: attaching a float
 * curve to an input that held a constant, round-tripping a four-channel colour curve, re-applying a
 * curve, refusing an input another kind of override already drives, argument and target validation,
 * read-only behaviour, and the knowledge gate split between writer and reader.
 *
 * Every test builds its own UNiagaraSystem in an in-memory /Game package with a default-stack emitter
 * from UNiagaraEmitterFactoryNew, and tears it down before returning. No persistent project content is
 * loaded or edited.
 *
 * Two things are asserted after every successful call, and they are the reason this file is worth its
 * length. First, get_niagara_module_inputs - walking the stack again from scratch - has to report the
 * input as driven by a dynamic input, because a curve the reader cannot see is a curve no agent can
 * inspect afterwards. Second, the curve data interfaces owned by the system are counted directly rather
 * than through the writer's own pin walk: attaching a curve twice must leave one curve object holding
 * the second set of keys, not two objects with the graph reading whichever it happens to reach.
 *
 * What is not covered, and why: COMPILE_ERRORS, VALUE_NOT_PERSISTED and SAVE_FAILED cannot be provoked
 * from outside the system - there is no way to make a correct Niagara compile or an in-memory package
 * save fail on demand - so the rollback they share is exercised only through the paths that can be
 * provoked, each of which is asserted to leave the input as it was found.
 */

namespace VFXForgeNiagaraCurveInputTest
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const SetCurveTool = TEXT("set_niagara_module_input_curve");
const TCHAR* const GetCurveTool = TEXT("get_niagara_module_input_curve");
const TCHAR* const EmitterName = TEXT("CurveTarget");

/**
 * A Niagara System with one default-stack emitter, built in memory and removed again.
 *
 * The same shape the constant-writer tests use, for the same reasons: a /Game folder because the tool
 * refuses anything outside it, nothing ever saved, and a destructor that removes the folder either way.
 */
struct FCurveInputFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemObjectPath;
	FString ScratchFolder;

	FCurveInputFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/CurveScratch_%s"), *Unique);

		Package = CreatePackage(*(ScratchFolder / TEXT("NS_CurveProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_CurveProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		SystemObjectPath = System->GetPathName();

		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
			GetTransientPackage(), *FString::Printf(TEXT("NE_CurveSrc_%s"), *Unique), RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(Source, /*bAddDefaultModulesAndRenderers=*/true);

		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *Source, Source->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
		if (FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; }))
		{
			Handle->SetName(FName(EmitterName), *System);
		}

		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	}
	~FCurveInputFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		System = nullptr;
		Package = nullptr;
		CollectGarbage(RF_NoFlags);

		FString ScratchDirectory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory)
			&& IFileManager::Get().DirectoryExists(*ScratchDirectory))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return Package && System && System->GetEmitterHandles().Num() == 1;
	}
};

FString ResultErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

/** "CODE: message" so a failing assertion names the reason rather than only the code. */
FString ResultErrorDetail(const TSharedPtr<FJsonObject>& Result)
{
	FString Message;
	if (Result.IsValid() && Result->TryGetStringField(TEXT("error_message"), Message))
	{
		return FString::Printf(TEXT("%s: %s"), *ResultErrorCode(Result), *Message);
	}
	return ResultErrorCode(Result);
}

bool ResultSucceeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

/** One key as the tool takes it. */
struct FTestKey
{
	double Time = 0.0;
	double Value = 0.0;
	const TCHAR* Interp = nullptr;
};

TSharedPtr<FJsonValue> MakeKeyValue(const FTestKey& Key)
{
	const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("time"), Key.Time);
	Object->SetNumberField(TEXT("value"), Key.Value);
	if (Key.Interp)
	{
		Object->SetStringField(TEXT("interp"), Key.Interp);
	}
	return MakeShared<FJsonValueObject>(Object);
}

TArray<TSharedPtr<FJsonValue>> MakeKeyArray(const TArray<FTestKey>& Keys)
{
	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(Keys.Num());
	for (const FTestKey& Key : Keys)
	{
		Values.Add(MakeKeyValue(Key));
	}
	return Values;
}

/**
 * A well-formed request. save_asset is never true in these tests: the fixture package has no file on
 * disk, and a test that wrote one would leave content behind if it failed part way.
 */
TSharedPtr<FJsonObject> MakeCurveInput(
	const FString& AssetPath, const FString& Stage, const FString& ModuleName,
	const FString& InputName, const TArray<FTestKey>& Keys)
{
	const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetStringField(TEXT("stage"), Stage);
	Input->SetStringField(TEXT("module_name"), ModuleName);
	Input->SetStringField(TEXT("input_name"), InputName);
	Input->SetArrayField(TEXT("keys"), MakeKeyArray(Keys));
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

TSharedPtr<FJsonObject> MakeCurveReadInput(
	const FString& AssetPath, const FString& Stage, const FString& ModuleName,
	const FString& InputName, const FString& InputType)
{
	const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetStringField(TEXT("stage"), Stage);
	Input->SetStringField(TEXT("module_name"), ModuleName);
	Input->SetStringField(TEXT("input_name"), InputName);
	Input->SetStringField(TEXT("input_type"), InputType);
	return Input;
}

TSharedPtr<FJsonObject> MakeColorCurveInput(
	const FString& AssetPath, const FString& Stage, const FString& ModuleName, const FString& InputName)
{
	const TSharedPtr<FJsonObject> Input = MakeCurveInput(
		AssetPath, Stage, ModuleName, InputName,
		TArray<FTestKey>{ { 0.0, 0.0, nullptr }, { 1.0, 0.0, nullptr } });
	Input->SetStringField(TEXT("input_type"), TEXT("color"));

	TArray<TSharedPtr<FJsonValue>> Keys;
	const TArray<FLinearColor> Colors{
		FLinearColor(0.02f, 0.08f, 0.20f, 0.25f),
		FLinearColor(0.80f, 0.12f, 0.03f, 0.75f),
		FLinearColor(0.95f, 0.90f, 0.65f, 1.00f)
	};
	for (int32 Index = 0; Index < Colors.Num(); ++Index)
	{
		const FLinearColor& Color = Colors[Index];
		const TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		Value->SetNumberField(TEXT("r"), Color.R);
		Value->SetNumberField(TEXT("g"), Color.G);
		Value->SetNumberField(TEXT("b"), Color.B);
		Value->SetNumberField(TEXT("a"), Color.A);

		const TSharedRef<FJsonObject> Key = MakeShared<FJsonObject>();
		Key->SetNumberField(TEXT("time"), static_cast<double>(Index) * 0.5);
		Key->SetObjectField(TEXT("value"), Value);
		Key->SetStringField(TEXT("interp"), Index == 1 ? TEXT("linear") : TEXT("cubic"));
		Keys.Add(MakeShared<FJsonValueObject>(Key));
	}
	Input->SetArrayField(TEXT("keys"), Keys);
	return Input;
}

/** The two-key ramp most cases here apply. */
TArray<FTestKey> DefaultKeys()
{
	return TArray<FTestKey>{ { 0.0, 0.0, nullptr }, { 1.0, 25.0, nullptr } };
}
/**
 * Walks every input get_niagara_module_inputs reports for the fixture emitter and hands each one, with the
 * stage and module it sits under, to the visitor. Stops as soon as the visitor returns true.
 *
 * One walker rather than one per lookup: the reader's response is four levels deep, and every helper below
 * needs the same descent with a different predicate at the bottom.
 */
void ForEachReportedInput(
	const FString& ObjectPath,
	TFunctionRef<bool(const FString& Stage, const FString& ModuleName, const TSharedPtr<FJsonObject>& Input)> Visitor)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ObjectPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = FVFXForgeNiagaraInspection::HardMaxModules;
	Query.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		return;
	}

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter)
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* StageObject = nullptr;
			if (!StageValue.IsValid() || !StageValue->TryGetObject(StageObject) || !StageObject)
			{
				continue;
			}
			FString StageLabel;
			(*StageObject)->TryGetStringField(TEXT("stage"), StageLabel);

			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!(*StageObject)->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
			{
				const TSharedPtr<FJsonObject>* Module = nullptr;
				if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(Module) || !Module)
				{
					continue;
				}
				FString ModuleName;
				(*Module)->TryGetStringField(TEXT("function_name"), ModuleName);

				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* InputObject = nullptr;
					if (!InputValue.IsValid() || !InputValue->TryGetObject(InputObject) || !InputObject)
					{
						continue;
					}
					if (Visitor(StageLabel, ModuleName, *InputObject))
					{
						return;
					}
				}
			}
		}
	}
}

/** One input as get_niagara_module_inputs reports it, or null when the walk does not list it. */
TSharedPtr<FJsonObject> ReadInput(
	const FString& ObjectPath,
	const FString& Stage,
	const FString& ModuleName,
	const FString& InputName)
{
	TSharedPtr<FJsonObject> Match;
	ForEachReportedInput(ObjectPath,
		[&Match, &Stage, &ModuleName, &InputName](
			const FString& FoundStage, const FString& FoundModule, const TSharedPtr<FJsonObject>& Input)
		{
			if (FoundStage != Stage || FoundModule != ModuleName)
			{
				return false;
			}
			FString Name;
			if (Input->TryGetStringField(TEXT("name"), Name) && Name.Equals(InputName, ESearchCase::IgnoreCase))
			{
				Match = Input;
				return true;
			}
			return false;
		});
	return Match;
}

/** Whatever the reader says drives an input: rapid_iteration, script_default, dynamic_input, and so on. */
FString ReadInputSource(
	const FString& ObjectPath, const FString& Stage, const FString& ModuleName, const FString& InputName)
{
	FString Source;
	if (const TSharedPtr<FJsonObject> Input = ReadInput(ObjectPath, Stage, ModuleName, InputName))
	{
		Input->TryGetStringField(TEXT("source"), Source);
	}
	return Source;
}

/** Describes one input of the fixture's default stack, found by shape rather than by name. */
struct FFoundInput
{
	FString Stage;
	FString ModuleName;
	FString InputName;
	FString Source;
	bool bFound = false;
};

/**
 * Finds a Module.* input of the given reported type, optionally restricted to one source.
 *
 * The default module stack is the engine's, not ours, so which modules and inputs exist is the engine's
 * choice and can change between versions. Searching by shape keeps these tests testing the tool rather
 * than the contents of a factory template.
 */
FFoundInput FindModuleInput(
	const FString& ObjectPath, const FString& TypeName, const TCHAR* WantedSource = nullptr)
{
	FFoundInput Found;
	ForEachReportedInput(ObjectPath,
		[&Found, &TypeName, WantedSource](
			const FString& Stage, const FString& ModuleName, const TSharedPtr<FJsonObject>& Input)
		{
			FString FoundType, Source, Name;
			Input->TryGetStringField(TEXT("type"), FoundType);
			Input->TryGetStringField(TEXT("source"), Source);
			Input->TryGetStringField(TEXT("name"), Name);

			if (FoundType != TypeName || Name.IsEmpty())
			{
				return false;
			}
			if (WantedSource && Source != WantedSource)
			{
				return false;
			}
			// Only Module.* inputs are values the module owns and the writer accepts; the rest are reads of
			// other namespaces that the reader lists too.
			if (!Name.StartsWith(TEXT("Module."), ESearchCase::IgnoreCase))
			{
				return false;
			}

			Found.Stage = Stage;
			Found.ModuleName = ModuleName;
			Found.InputName = Name;
			Found.Source = Source;
			Found.bFound = true;
			return true;
		});
	return Found;
}

/** A float input the writer will accept, preferring one still on its script default. */
FFoundInput FindWritableFloatInput(const FString& ObjectPath)
{
	const FFoundInput ScriptDefault = FindModuleInput(ObjectPath, TEXT("NiagaraFloat"), TEXT("script_default"));
	return ScriptDefault.bFound ? ScriptDefault : FindModuleInput(ObjectPath, TEXT("NiagaraFloat"));
}

/**
 * Counts the float curves the system's graph actually reads, and reports the keys of the last one found.
 *
 * This looks past the tool rather than through it. The writer reports what it did; this says what the asset
 * now holds. A second call that created a second curve object instead of rewriting the first would still
 * report success, and only a count taken independently catches that.
 *
 * Counting live references rather than curve objects is deliberate, because two kinds of extra curve object
 * legitimately exist in a compiled package: compiling copies every data interface into
 * UNiagaraScript::CachedDefaultDataInterfaces, and creating an input node leaves behind the curve it was
 * constructed with once a named one replaces it. Neither is reachable by the simulation, so neither belongs
 * in a count that is asserting how many curves drive the input.
 */
int32 CountCurveDataInterfaces(const UPackage& Package, FRichCurve* OutLastCurve = nullptr)
{
	int32 Count = 0;
	for (TObjectIterator<UNiagaraNodeInput> It; It; ++It)
	{
		const UNiagaraNodeInput* Node = *It;
		if (!Node || Node->GetPackage() != &Package)
		{
			continue;
		}
		const UNiagaraDataInterfaceCurve* Curve = Cast<UNiagaraDataInterfaceCurve>(
			VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*Node));
		if (Curve)
		{
			++Count;
			if (OutLastCurve)
			{
				*OutLastCurve = Curve->Curve;
			}
		}
	}
	return Count;
}

UNiagaraDataInterfaceColorCurve* FindLiveColorCurve(const UPackage& Package)
{
	for (TObjectIterator<UNiagaraNodeInput> It; It; ++It)
	{
		UNiagaraNodeInput* Node = *It;
		if (!Node || Node->GetPackage() != &Package)
		{
			continue;
		}
		if (UNiagaraDataInterfaceColorCurve* Curve = Cast<UNiagaraDataInterfaceColorCurve>(
			VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*Node)))
		{
			return Curve;
		}
	}
	return nullptr;
}

/** A module input the test has deliberately given a linked override, so the refusal path always has a target. */
struct FEstablishedOverride
{
	FString Stage;
	FString ModuleName;
	FString InputName;
	bool bEstablished = false;
};

/**
 * Links one float input of one update-stage module to Engine.DeltaTime, and reports what it touched.
 *
 * The refusal this drives has to be tested against an override the test created, not against whatever the
 * engine's default stack happens to contain, or the test silently stops asserting anything the moment that
 * stack changes. The graph edit uses the same two exported entry points the Niagara editor uses for a link,
 * so what the test creates is the shape an artist creates.
 *
 * Update stages only, and Engine.DeltaTime specifically, because a per-frame delta is meaningless in a spawn
 * script - the point is a legitimate override, not merely a linked pin.
 */
FEstablishedOverride EstablishLinkedOverride(UNiagaraSystem& System)
{
	FEstablishedOverride Established;

	if (System.GetEmitterHandles().Num() == 0)
	{
		return Established;
	}
	const FVersionedNiagaraEmitter Instance = System.GetEmitterHandles()[0].GetInstance();
	const FVersionedNiagaraEmitterData* EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
	UNiagaraGraph* Graph = EmitterData
		? VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource)
		: nullptr;
	if (!Graph)
	{
		return Established;
	}

	const FNiagaraTypeDefinition FloatDef = FNiagaraTypeDefinition::GetFloatDef();
	const FNiagaraVariableBase LinkedParameter(FloatDef, TEXT("Engine.DeltaTime"));
	TSet<FNiagaraVariableBase> KnownParameters;
	KnownParameters.Add(LinkedParameter);

	for (const VFXForgeNiagaraStackAccess::FStageRequest& Stage :
		VFXForgeNiagaraStackAccess::BuildEmitterStages(*EmitterData))
	{
		if (!Stage.Label.Contains(TEXT("Update")))
		{
			continue;
		}
		UNiagaraNodeOutput* OutputNode = Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
		if (!OutputNode)
		{
			continue;
		}

		for (UNiagaraNodeFunctionCall* ModuleNode :
			VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutputNode))
		{
			if (!ModuleNode)
			{
				continue;
			}

			TArray<FNiagaraVariable> InputVariables;
			TSet<FNiagaraVariable> HiddenVariables;
			const FCompileConstantResolver Resolver(Instance, Stage.Usage);
			FNiagaraStackGraphUtilities::GetStackFunctionInputs(
				*ModuleNode,
				InputVariables,
				HiddenVariables,
				Resolver,
				FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
				/*bIgnoreDisabled=*/true);

			for (const FNiagaraVariable& InputVariable : InputVariables)
			{
				if (InputVariable.GetType() != FloatDef)
				{
					continue;
				}
				const FNiagaraParameterHandle InputHandle(InputVariable.GetName());
				if (!InputHandle.IsModuleHandle())
				{
					continue;
				}
				const FNiagaraParameterHandle AliasedHandle =
					FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
						InputVariable.GetName(),
						FName(*ModuleNode->GetFunctionName()));
				// An input the stack already drives is no use here: the point is to create the override.
				if (VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(
					*ModuleNode,
					AliasedHandle.GetParameterHandleString()))
				{
					continue;
				}

				// The override pin has to carry the input's own script variable id, which is how the stack
				// follows an input through a rename. The called graph's metadata is where that id lives.
				FGuid InputScriptVariableId;
				if (const UNiagaraGraph* CalledGraph = ModuleNode->GetCalledGraph())
				{
					if (const TOptional<FNiagaraVariableMetaData> MetaData = CalledGraph->GetMetaData(InputVariable))
					{
						InputScriptVariableId = MetaData->GetVariableGuid();
					}
				}

				UEdGraphPin& OverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
					*ModuleNode,
					AliasedHandle,
					FloatDef,
					InputScriptVariableId,
					FGuid());
				FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(
					OverridePin,
					LinkedParameter,
					KnownParameters,
					ENiagaraDefaultMode::FailIfPreviouslyNotSet,
					FGuid());

				Established.Stage = Stage.Label;
				Established.ModuleName = ModuleNode->GetFunctionName();
				Established.InputName = InputVariable.GetName().ToString();
				Established.bEstablished = true;
				return Established;
			}
		}
	}

	return Established;
}

/** The registered tool entry with this name, or null when the toolset does not declare it. */
const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		if (!ToolValue.IsValid() || !ToolValue->TryGetObject(Tool) || !Tool)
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
} // namespace VFXForgeNiagaraCurveInputTest

/**
 * Drives a float input that held a constant from a curve, and checks the asset afterwards rather than
 * trusting the report.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurveInputCreateTest,
	"VFXForge.Niagara.CurveInputCreate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurveInputCreateTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	FCurveInputFixture Fixture;
	if (!TestTrue(TEXT("The fixture system was built"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Path = Fixture.SystemObjectPath;

	const FFoundInput Target = FindWritableFloatInput(Path);
	if (!Target.bFound)
	{
		AddError(TEXT("The default emitter stack offers no writable float module input to drive from a curve."));
		return false;
	}

	// Nothing in this system owns a float curve yet, so the count after the call says whether the tool created
	// exactly one.
	TestEqual(TEXT("No curve exists before the call"), CountCurveDataInterfaces(*Fixture.Package), 0);

	const TArray<FTestKey> Keys{ { 0.0, 0.0, TEXT("linear") }, { 0.5, 12.5, nullptr }, { 1.0, 25.0, TEXT("constant") } };
	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, Keys), Result);

	if (!TestTrue(FString::Printf(TEXT("Driving %s from a curve succeeded: %s"),
		*Target.InputName, *ResultErrorDetail(Result)), bOk))
	{
		return false;
	}
	TestTrue(TEXT("The result reports success"), ResultSucceeded(Result));

	FString CompileStatus, DynamicInputScript, CurveInputName, ReportedInput;
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	Result->TryGetStringField(TEXT("dynamic_input_script"), DynamicInputScript);
	Result->TryGetStringField(TEXT("curve_input_name"), CurveInputName);
	Result->TryGetStringField(TEXT("input_name"), ReportedInput);

	TestEqual(TEXT("The system compiled"), CompileStatus, FString(TEXT("compiled")));
	TestEqual(TEXT("The dynamic input is the engine float curve"),
		DynamicInputScript, FString(FVFXForgeNiagaraCurveInputOperations::GetFloatCurveDynamicInputPath()));
	TestFalse(TEXT("The curve input on the dynamic input was named"), CurveInputName.IsEmpty());
	TestEqual(TEXT("The reported input is the one asked for"), ReportedInput, Target.InputName);

	double KeyCount = 0.0;
	Result->TryGetNumberField(TEXT("key_count"), KeyCount);
	TestEqual(TEXT("Every key was persisted"), static_cast<int32>(KeyCount), Keys.Num());

	bool bReplaced = true;
	Result->TryGetBoolField(TEXT("replaced_existing_curve"), bReplaced);
	TestFalse(TEXT("Nothing was replaced: this input held a constant"), bReplaced);

	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("The asset was not saved"), bSaved);

	// The asset itself, read independently of the tool.
	FRichCurve WrittenCurve;
	TestEqual(TEXT("Exactly one curve now lives in the system's package"),
		CountCurveDataInterfaces(*Fixture.Package, &WrittenCurve), 1);
	if (TestEqual(TEXT("The curve holds the requested keys"), WrittenCurve.GetNumKeys(), Keys.Num()))
	{
		int32 Index = 0;
		for (auto KeyIt = WrittenCurve.GetKeyIterator(); KeyIt; ++KeyIt, ++Index)
		{
			TestEqual(FString::Printf(TEXT("Key %d time"), Index), static_cast<double>(KeyIt->Time), Keys[Index].Time);
			TestEqual(FString::Printf(TEXT("Key %d value"), Index), static_cast<double>(KeyIt->Value), Keys[Index].Value);
		}
		TestEqual(TEXT("The first key kept its linear interpolation"),
			static_cast<int32>(WrittenCurve.GetFirstKey().InterpMode.GetValue()), static_cast<int32>(RCIM_Linear));
	}

	// The check that matters for an agent: the reader, walking the stack again from scratch, sees the curve.
	const TSharedPtr<FJsonObject> Reported = ReadInput(Path, Target.Stage, Target.ModuleName, Target.InputName);
	if (TestTrue(TEXT("The reader still lists the input"), Reported.IsValid()))
	{
		FString Source, ScriptPath;
		Reported->TryGetStringField(TEXT("source"), Source);
		Reported->TryGetStringField(TEXT("dynamic_input_script_path"), ScriptPath);
		TestEqual(TEXT("The reader reports the input as driven by a dynamic input"),
			Source, FString(TEXT("dynamic_input")));
		TestTrue(FString::Printf(TEXT("The reader names the curve dynamic input, got '%s'"), *ScriptPath),
			ScriptPath.Contains(TEXT("FloatFromCurve")));
	}

	return true;
}

/**
 * Applies a curve twice to the same input.
 *
 * The user asked for a second curve to overwrite the first rather than be refused, so this is the case that
 * defines the tool's behaviour: the keys change, the report says a curve was replaced, and the asset still
 * holds exactly one curve object.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurveInputReapplyTest,
	"VFXForge.Niagara.CurveInputReapply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurveInputReapplyTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	FCurveInputFixture Fixture;
	if (!TestTrue(TEXT("The fixture system was built"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Path = Fixture.SystemObjectPath;

	const FFoundInput Target = FindWritableFloatInput(Path);
	if (!Target.bFound)
	{
		AddError(TEXT("The default emitter stack offers no writable float module input to drive from a curve."));
		return false;
	}

	TSharedPtr<FJsonObject> FirstResult;
	if (!TestTrue(TEXT("The first curve was applied"),
		FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys()), FirstResult)))
	{
		AddError(FString::Printf(TEXT("First apply failed: %s"), *ResultErrorDetail(FirstResult)));
		return false;
	}

	// A different key count as well as different values, so a stale curve cannot pass by coincidence.
	const TArray<FTestKey> SecondKeys{
		{ 0.0, 100.0, nullptr }, { 0.25, 40.0, TEXT("linear") }, { 0.75, 8.0, nullptr }, { 1.0, 1.0, nullptr } };

	TSharedPtr<FJsonObject> SecondResult;
	const bool bOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, SecondKeys), SecondResult);

	if (!TestTrue(FString::Printf(TEXT("The second curve was applied: %s"), *ResultErrorDetail(SecondResult)), bOk))
	{
		return false;
	}

	bool bReplaced = false;
	SecondResult->TryGetBoolField(TEXT("replaced_existing_curve"), bReplaced);
	TestTrue(TEXT("The result reports that an existing curve was replaced"), bReplaced);

	double KeyCount = 0.0;
	SecondResult->TryGetNumberField(TEXT("key_count"), KeyCount);
	TestEqual(TEXT("The reported key count is the second curve's"),
		static_cast<int32>(KeyCount), SecondKeys.Num());

	// The point of the whole test: one curve object, holding the second set of keys. Two objects would mean
	// the graph reads whichever it reaches while the tool reports the other.
	FRichCurve WrittenCurve;
	TestEqual(TEXT("Applying twice left exactly one curve in the package"),
		CountCurveDataInterfaces(*Fixture.Package, &WrittenCurve), 1);
	if (TestEqual(TEXT("The curve holds the second set of keys"), WrittenCurve.GetNumKeys(), SecondKeys.Num()))
	{
		int32 Index = 0;
		for (auto KeyIt = WrittenCurve.GetKeyIterator(); KeyIt; ++KeyIt, ++Index)
		{
			TestEqual(FString::Printf(TEXT("Key %d value"), Index),
				static_cast<double>(KeyIt->Value), SecondKeys[Index].Value);
		}
	}

	FString FirstDynamicInput, SecondDynamicInput;
	FirstResult->TryGetStringField(TEXT("dynamic_input"), FirstDynamicInput);
	SecondResult->TryGetStringField(TEXT("dynamic_input"), SecondDynamicInput);
	TestEqual(TEXT("The same dynamic input node was reused"), SecondDynamicInput, FirstDynamicInput);

	TestEqual(TEXT("The reader still reports a dynamic input"),
		ReadInputSource(Path, Target.Stage, Target.ModuleName, Target.InputName), FString(TEXT("dynamic_input")));

	return true;
}

/**
 * An input a linked parameter already drives is refused, and the link survives.
 *
 * The user's decision was that only a curve may be overwritten. Everything else the artist put on the input
 * has to be left exactly as found, which is what the second half of this test checks.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurveInputOverrideRefusalTest,
	"VFXForge.Niagara.CurveInputOverrideRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurveInputOverrideRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	FCurveInputFixture Fixture;
	if (!TestTrue(TEXT("The fixture system was built"), Fixture.IsValid()))
	{
		return false;
	}

	const FEstablishedOverride Established = EstablishLinkedOverride(*Fixture.System);
	if (!Established.bEstablished)
	{
		// A fixture failure, not an engine-version difference: the helper needs one float input on one update
		// module, and an emitter with default modules always has that.
		AddError(TEXT("Could not link a float input to Engine.DeltaTime, so the refusal path has no target."));
		return false;
	}
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	const FString Path = Fixture.SystemObjectPath;
	TestEqual(TEXT("The input is linked before the call"),
		ReadInputSource(Path, Established.Stage, Established.ModuleName, Established.InputName),
		FString(TEXT("linked_parameter")));

	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
		MakeCurveInput(Path, Established.Stage, Established.ModuleName, Established.InputName, DefaultKeys()),
		Result);

	TestFalse(TEXT("A linked input is refused"), bOk);
	TestEqual(TEXT("The refusal names the override"), ResultErrorCode(Result), FString(TEXT("INPUT_HAS_OVERRIDE")));

	FString OverrideSource;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("override_source"), OverrideSource);
	}
	TestEqual(TEXT("The refusal says what kind of override it found"),
		OverrideSource, FString(TEXT("linked_parameter")));

	// The artist's graph is still there, and no curve was left behind on the way out.
	TestEqual(TEXT("The link is intact after the refusal"),
		ReadInputSource(Path, Established.Stage, Established.ModuleName, Established.InputName),
		FString(TEXT("linked_parameter")));
	TestEqual(TEXT("No curve was created by the refused call"),
		CountCurveDataInterfaces(*Fixture.Package), 0);

	return true;
}

/**
 * Every refusal that can be provoked from outside the system, each followed by a check that the asset is
 * unchanged.
 *
 * The malformed-keys cases matter more than they look: a tool that half-applies a bad request leaves an
 * artist with a graph edit and an error message, so each case asserts no curve was created.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurveInputRefusalTest,
	"VFXForge.Niagara.CurveInputRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurveInputRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	FCurveInputFixture Fixture;
	if (!TestTrue(TEXT("The fixture system was built"), Fixture.IsValid()))
	{
		return false;
	}
	const FString Path = Fixture.SystemObjectPath;

	const FFoundInput Target = FindWritableFloatInput(Path);
	if (!Target.bFound)
	{
		AddError(TEXT("The default emitter stack offers no writable float module input to build refusals against."));
		return false;
	}

	struct FCase
	{
		const TCHAR* Description;
		const TCHAR* ExpectedCode;
		TSharedPtr<FJsonObject> Input;
	};
	TArray<FCase> Cases;

	// A path outside /Game, which the tool refuses before it loads anything.
	Cases.Add({ TEXT("an engine asset path"), TEXT("TARGET_NOT_PROJECT_ASSET"),
		MakeCurveInput(TEXT("/Engine/Transient.NS_Nope"), Target.Stage, Target.ModuleName,
			Target.InputName, DefaultKeys()) });

	// An asset that does not exist, inside /Game.
	Cases.Add({ TEXT("a missing asset"), TEXT("ASSET_NOT_FOUND"),
		MakeCurveInput(TEXT("/Game/VFXForge/Tests/NoSuchSystem.NoSuchSystem"), Target.Stage, Target.ModuleName,
			Target.InputName, DefaultKeys()) });

	Cases.Add({ TEXT("a module that does not exist"), TEXT("MODULE_NOT_FOUND"),
		MakeCurveInput(Path, Target.Stage, TEXT("NoSuchModule_VFXForge"), Target.InputName, DefaultKeys()) });

	Cases.Add({ TEXT("an input that does not exist"), TEXT("INPUT_NOT_FOUND"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, TEXT("Module.NoSuchInput_VFXForge"), DefaultKeys()) });

	// A single key is a constant, which the other tool writes more directly.
	Cases.Add({ TEXT("one key"), TEXT("INVALID_ARGUMENT"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName,
			TArray<FTestKey>{ { 0.0, 1.0, nullptr } }) });

	Cases.Add({ TEXT("no keys at all"), TEXT("INVALID_ARGUMENT"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, TArray<FTestKey>()) });

	Cases.Add({ TEXT("times that do not increase"), TEXT("INVALID_ARGUMENT"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName,
			TArray<FTestKey>{ { 1.0, 0.0, nullptr }, { 0.0, 1.0, nullptr } }) });

	Cases.Add({ TEXT("two keys at the same time"), TEXT("INVALID_ARGUMENT"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName,
			TArray<FTestKey>{ { 0.5, 0.0, nullptr }, { 0.5, 1.0, nullptr } }) });

	Cases.Add({ TEXT("an interpolation mode that does not exist"), TEXT("INVALID_ARGUMENT"),
		MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName,
			TArray<FTestKey>{ { 0.0, 0.0, TEXT("bezier") }, { 1.0, 1.0, nullptr } }) });

	// More keys than the cap, so a malformed request cannot bloat the asset.
	{
		TArray<FTestKey> TooMany;
		const int32 OverCap = FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount() + 1;
		for (int32 Index = 0; Index < OverCap; ++Index)
		{
			TooMany.Add({ static_cast<double>(Index), static_cast<double>(Index), nullptr });
		}
		Cases.Add({ TEXT("more keys than the cap"), TEXT("INVALID_ARGUMENT"),
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, TooMany) });
	}

	// A non-finite value, which would poison the curve and the baked lookup table with it.
	{
		const TSharedPtr<FJsonObject> Input =
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys());
		TArray<TSharedPtr<FJsonValue>> Keys = MakeKeyArray(DefaultKeys());
		const TSharedPtr<FJsonObject> BadKey = MakeShared<FJsonObject>();
		BadKey->SetNumberField(TEXT("time"), 0.5);
		BadKey->SetNumberField(TEXT("value"), std::numeric_limits<double>::infinity());
		Keys.Insert(MakeShared<FJsonValueObject>(BadKey), 1);
		Input->SetArrayField(TEXT("keys"), Keys);
		Cases.Add({ TEXT("an infinite value"), TEXT("INVALID_ARGUMENT"), Input });
	}

	// A key that is not an object at all.
	{
		const TSharedPtr<FJsonObject> Input =
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys());
		TArray<TSharedPtr<FJsonValue>> Keys;
		Keys.Add(MakeShared<FJsonValueNumber>(0.0));
		Keys.Add(MakeShared<FJsonValueNumber>(1.0));
		Input->SetArrayField(TEXT("keys"), Keys);
		Cases.Add({ TEXT("keys that are bare numbers"), TEXT("INVALID_ARGUMENT"), Input });
	}

	// keys present but not an array.
	{
		const TSharedPtr<FJsonObject> Input =
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys());
		Input->SetStringField(TEXT("keys"), TEXT("0,1"));
		Cases.Add({ TEXT("keys as a string"), TEXT("INVALID_ARGUMENT"), Input });
	}

	// A key missing its value.
	{
		const TSharedPtr<FJsonObject> Input =
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys());
		TArray<TSharedPtr<FJsonValue>> Keys = MakeKeyArray(DefaultKeys());
		const TSharedPtr<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("time"), 2.0);
		Keys.Add(MakeShared<FJsonValueObject>(Partial));
		Input->SetArrayField(TEXT("keys"), Keys);
		Cases.Add({ TEXT("a key with no value"), TEXT("INVALID_ARGUMENT"), Input });
	}

	// Each required argument in turn, removed from an otherwise valid request.
	for (const TCHAR* const Required :
		{ TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
			TEXT("input_name"), TEXT("keys"), TEXT("save_asset") })
	{
		const TSharedPtr<FJsonObject> Input =
			MakeCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName, DefaultKeys());
		Input->RemoveField(Required);
		Cases.Add({ Required, TEXT("INVALID_ARGUMENT"), Input });
	}

	// A non-float input of the same module, if it has one: the type check has to hold before the graph is touched.
	const FFoundInput IntInput = FindModuleInput(Path, TEXT("NiagaraInt32"));
	if (IntInput.bFound)
	{
		Cases.Add({ TEXT("an int input"), TEXT("INPUT_TYPE_MISMATCH"),
			MakeCurveInput(Path, IntInput.Stage, IntInput.ModuleName, IntInput.InputName, DefaultKeys()) });
	}
	else
	{
		AddWarning(TEXT("The default stack offers no int module input, so INPUT_TYPE_MISMATCH is not covered here."));
	}

	for (const FCase& Case : Cases)
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(Case.Input, Result);
		TestFalse(FString::Printf(TEXT("Rejected: %s"), Case.Description), bOk);
		TestEqual(FString::Printf(TEXT("Error code for %s"), Case.Description),
			ResultErrorCode(Result), FString(Case.ExpectedCode));

		// Nothing was half-applied on the way to the refusal.
		TestEqual(FString::Printf(TEXT("No curve exists after rejecting %s"), Case.Description),
			CountCurveDataInterfaces(*Fixture.Package), 0);
	}

	// The target still holds its constant, so none of the refusals disturbed it.
	TestEqual(TEXT("The target input is untouched after every refusal"),
		ReadInputSource(Path, Target.Stage, Target.ModuleName, Target.InputName), Target.Source);

	return true;
}

/** Writes a real four-channel colour curve, then reads it back through the public read-only operation. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeColorCurveRoundTripTest,
	"VFXForge.Niagara.CurveInputColorRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeColorCurveRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	FCurveInputFixture Fixture;
	if (!TestTrue(TEXT("The fixture system was built"), Fixture.IsValid()))
	{
		return false;
	}

	const FString Path = Fixture.SystemObjectPath;
	const FString ReportedColorType = FNiagaraTypeDefinition::GetColorDef().GetName();
	FFoundInput Target = FindModuleInput(Path, ReportedColorType, TEXT("script_default"));
	if (!Target.bFound)
	{
		Target = FindModuleInput(Path, ReportedColorType);
	}
	if (!Target.bFound)
	{
		AddError(FString::Printf(
			TEXT("The default emitter stack offers no writable %s input for the color-curve round trip."),
			*ReportedColorType));
		return false;
	}

	TSharedPtr<FJsonObject> WriteResult;
	const bool bWriteOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
		MakeColorCurveInput(Path, Target.Stage, Target.ModuleName, Target.InputName), WriteResult);
	if (!TestTrue(
		FString::Printf(TEXT("The colour curve was written: %s"), *ResultErrorDetail(WriteResult)),
		bWriteOk))
	{
		return false;
	}

	UNiagaraDataInterfaceColorCurve* LiveCurve = FindLiveColorCurve(*Fixture.Package);
	if (TestNotNull(TEXT("The graph reads a color curve data interface"), LiveCurve))
	{
		TestEqual(TEXT("Red channel key count"), LiveCurve->RedCurve.GetNumKeys(), 3);
		TestEqual(TEXT("Green channel key count"), LiveCurve->GreenCurve.GetNumKeys(), 3);
		TestEqual(TEXT("Blue channel key count"), LiveCurve->BlueCurve.GetNumKeys(), 3);
		TestEqual(TEXT("Alpha channel key count"), LiveCurve->AlphaCurve.GetNumKeys(), 3);
		TestEqual(TEXT("The middle green key persisted"),
			static_cast<double>(LiveCurve->GreenCurve.GetConstRefOfKeys()[1].Value), 0.12);
		TestEqual(TEXT("The last alpha key persisted"),
			static_cast<double>(LiveCurve->AlphaCurve.GetConstRefOfKeys()[2].Value), 1.0);
	}

	// A reader must not make a clean package dirty or add another curve while inspecting it.
	Fixture.Package->SetDirtyFlag(false);
	UNiagaraDataInterfaceColorCurve* const CurveBeforeRead = FindLiveColorCurve(*Fixture.Package);
	TSharedPtr<FJsonObject> ReadResult;
	const bool bReadOk = FVFXForgeNiagaraCurveInputOperations::GetModuleInputCurve(
		MakeCurveReadInput(Path, Target.Stage, Target.ModuleName, Target.InputName, TEXT("color")),
		ReadResult);
	if (!TestTrue(
		FString::Printf(TEXT("The colour curve was read back: %s"), *ResultErrorDetail(ReadResult)),
		bReadOk))
	{
		return false;
	}
	TestFalse(TEXT("Reading the curve did not dirty the package"), Fixture.Package->IsDirty());
	TestTrue(TEXT("Reading reused the existing data interface"),
		FindLiveColorCurve(*Fixture.Package) == CurveBeforeRead);

	bool bAligned = false;
	ReadResult->TryGetBoolField(TEXT("keys_aligned"), bAligned);
	TestTrue(TEXT("All four color channels remain aligned"), bAligned);
	double KeyCount = 0.0;
	ReadResult->TryGetNumberField(TEXT("key_count"), KeyCount);
	TestEqual(TEXT("The reader reports all color keys"), static_cast<int32>(KeyCount), 3);

	const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
	if (TestTrue(TEXT("The reader returns aligned keys"),
		ReadResult->TryGetArrayField(TEXT("keys"), Keys) && Keys && Keys->Num() == 3))
	{
		const TSharedPtr<FJsonObject>* MiddleKey = nullptr;
		const TSharedPtr<FJsonObject>* MiddleValue = nullptr;
		if (TestTrue(TEXT("The middle key is an object"),
			(*Keys)[1]->TryGetObject(MiddleKey) && MiddleKey)
			&& TestTrue(TEXT("The middle value is an object"),
				(*MiddleKey)->TryGetObjectField(TEXT("value"), MiddleValue) && MiddleValue))
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 0.0;
			(*MiddleValue)->TryGetNumberField(TEXT("r"), R);
			(*MiddleValue)->TryGetNumberField(TEXT("g"), G);
			(*MiddleValue)->TryGetNumberField(TEXT("b"), B);
			(*MiddleValue)->TryGetNumberField(TEXT("a"), A);
			TestTrue(TEXT("The reader returns the authored middle color"),
				FLinearColor(R, G, B, A).Equals(FLinearColor(0.80f, 0.12f, 0.03f, 0.75f), 0.0001f));
		}
	}

	return true;
}

/** The writer stays gated; the curve reader is registered as a truly read-only ungated tool. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurveInputRegistrationTest,
	"VFXForge.Niagara.CurveInputRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurveInputRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraCurveInputTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset, so the toolset
	// has to outlive it.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, SetCurveTool);
	if (!TestNotNull(TEXT("set_niagara_module_input_curve is registered"), Entry))
	{
		return false;
	}

	FString Description;
	(*Entry)->TryGetStringField(TEXT("description"), Description);
	TestFalse(TEXT("The tool describes itself"), Description.IsEmpty());

	// This tool writes an asset, so it keeps the knowledge gate.
	bool bGated = false;
	(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("The curve writer is knowledge gated"), bGated);

	// Every argument the operation reads has to be declared required, or a caller can send a request the
	// schema accepts and the tool refuses.
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	if ((*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema)
	{
		const TArray<TSharedPtr<FJsonValue>>* RequiredNames = nullptr;
		if (TestTrue(TEXT("The schema lists required arguments"),
			(*Schema)->TryGetArrayField(TEXT("required"), RequiredNames) && RequiredNames != nullptr))
		{
			TSet<FString> Required;
			for (const TSharedPtr<FJsonValue>& Value : *RequiredNames)
			{
				FString Name;
				if (Value.IsValid() && Value->TryGetString(Name))
				{
					Required.Add(Name);
				}
			}
			// asset_path is intentionally NOT required: it is aliased with system_path, and
			// requiring either would reject a caller who supplies the other. It is verified as
			// an accepted property below instead.
			for (const TCHAR* const Expected :
				{ TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
					TEXT("input_name"), TEXT("keys"), TEXT("save_asset") })
			{
				TestTrue(FString::Printf(TEXT("%s is required"), Expected), Required.Contains(Expected));
			}
		}
		const TSharedPtr<FJsonObject>* PropsForAlias = nullptr;
		if ((*Schema)->TryGetObjectField(TEXT("properties"), PropsForAlias) && PropsForAlias)
		{
			TestTrue(TEXT("asset_path is an accepted property"), (*PropsForAlias)->HasField(TEXT("asset_path")));
			TestTrue(TEXT("system_path alias is an accepted property"), (*PropsForAlias)->HasField(TEXT("system_path")));
		}

		// The cap the operation enforces has to be the cap the schema advertises, or a caller sizes a curve
		// against one number and is refused by another.
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		const TSharedPtr<FJsonObject>* KeysSchema = nullptr;
		if ((*Schema)->TryGetObjectField(TEXT("properties"), Properties) && Properties
			&& (*Properties)->TryGetObjectField(TEXT("keys"), KeysSchema) && KeysSchema)
		{
			double MaxItems = 0.0;
			(*KeysSchema)->TryGetNumberField(TEXT("maxItems"), MaxItems);
			TestEqual(TEXT("The advertised key cap matches the enforced one"),
				static_cast<int32>(MaxItems), FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount());
		}
		else
		{
			AddError(TEXT("The schema declares no keys property."));
		}
	}
	else
	{
		AddError(TEXT("The tool entry declares no input schema."));
	}

	const TSharedPtr<FJsonObject>* ReadEntry = FindTool(Describe, GetCurveTool);
	if (!TestNotNull(TEXT("get_niagara_module_input_curve is registered"), ReadEntry))
	{
		return false;
	}
	bool bReaderGated = true;
	(*ReadEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bReaderGated);
	TestFalse(TEXT("The read-only curve inspector is not knowledge gated"), bReaderGated);

	const TSharedPtr<FJsonObject>* ReadSchema = nullptr;
	const TSharedPtr<FJsonObject>* ReadProperties = nullptr;
	if (TestTrue(TEXT("The reader declares an input schema"),
		(*ReadEntry)->TryGetObjectField(TEXT("input_schema"), ReadSchema) && ReadSchema)
		&& TestTrue(TEXT("The reader schema declares properties"),
			(*ReadSchema)->TryGetObjectField(TEXT("properties"), ReadProperties) && ReadProperties))
	{
		TestFalse(TEXT("The ungated reader schema has no analysis_id"),
			(*ReadProperties)->HasField(TEXT("analysis_id")));
		for (const TCHAR* const Expected :
			{ TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
				TEXT("input_name"), TEXT("input_type") })
		{
			TestTrue(FString::Printf(TEXT("Reader schema declares %s"), Expected),
				(*ReadProperties)->HasField(Expected));
		}
	}

	return true;
}

// Behavioural contract for the asset_path / system_path alias on Niagara tools.
// This exercises the registry's normalization directly rather than asserting schema
// `required` membership, which the alias makes impossible.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraAssetPathAliasContractTest,
	"VFXForge.Niagara.AssetPathAliasContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraAssetPathAliasContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// A dummy Niagara tool that echoes the asset_path it actually received after the
	// registry's alias normalization, and refuses when neither key resolved one. This
	// models a real tool that needs the path without depending on any live asset.
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeToolDefinition Def;
	Def.ToolsetName = TEXT("Niagara");
	Def.Name = TEXT("__alias_probe");
	Def.Description = TEXT("Test-only alias probe.");
	Def.InputSchema = MakeShared<FJsonObject>();
	Def.Execute = FVFXForgeToolExecute::CreateLambda(
		[](const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) -> bool
		{
			Out = MakeShared<FJsonObject>();
			FString AssetPath;
			if (!In.IsValid() || !In->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
			{
				Out->SetBoolField(TEXT("success"), false);
				Out->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
				Out->SetStringField(TEXT("error_message"), TEXT("asset_path is required."));
				return false;
			}
			Out->SetBoolField(TEXT("success"), true);
			Out->SetStringField(TEXT("resolved_asset_path"), AssetPath);
			return true;
		});
	FString RegErr;
	TestTrue(TEXT("alias probe registers"), Registry.RegisterTool(Def, RegErr));

	auto Run = [&Registry](const TSharedPtr<FJsonObject>& In, FString& OutResolved, FString& OutErr) -> bool
	{
		TSharedPtr<FJsonObject> Out;
		const bool bOk = Registry.ExecuteTool(TEXT("Niagara"), TEXT("__alias_probe"), In, Out);
		OutResolved.Reset();
		OutErr.Reset();
		if (Out.IsValid())
		{
			Out->TryGetStringField(TEXT("resolved_asset_path"), OutResolved);
			Out->TryGetStringField(TEXT("error_code"), OutErr);
		}
		return bOk;
	};

	const FString Path = TEXT("/Game/Fx/NS_Probe.NS_Probe");
	FString Resolved, Err;

	// 1. asset_path only -> accepted, resolves to asset_path.
	{
		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("asset_path"), Path);
		TestTrue(TEXT("asset_path only is accepted"), Run(In, Resolved, Err));
		TestEqual(TEXT("asset_path only resolves"), Resolved, Path);
	}
	// 2. system_path only -> accepted, normalized to asset_path.
	{
		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("system_path"), Path);
		TestTrue(TEXT("system_path only is accepted"), Run(In, Resolved, Err));
		TestEqual(TEXT("system_path only normalizes to asset_path"), Resolved, Path);
	}
	// 3. neither -> refused with a clear error.
	{
		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		TestFalse(TEXT("neither key is refused"), Run(In, Resolved, Err));
		TestEqual(TEXT("neither key yields INVALID_ARGUMENT"), Err, FString(TEXT("INVALID_ARGUMENT")));
	}
	// 4. both, same value -> accepted per contract.
	{
		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("asset_path"), Path);
		In->SetStringField(TEXT("system_path"), Path);
		TestTrue(TEXT("both matching is accepted"), Run(In, Resolved, Err));
		TestEqual(TEXT("both matching resolves"), Resolved, Path);
	}
	// 5. both, different values -> refused by the registry before the tool runs.
	{
		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("asset_path"), Path);
		In->SetStringField(TEXT("system_path"), TEXT("/Game/Fx/NS_Other.NS_Other"));
		TestFalse(TEXT("both mismatched is refused"), Run(In, Resolved, Err));
		TestEqual(TEXT("mismatch yields INVALID_ARGUMENT"), Err, FString(TEXT("INVALID_ARGUMENT")));
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFlatCurveTest, "VFXForge.Niagara.Automation.FlatCurves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeFlatCurveTest::RunTest(const FString&)
{
    using namespace VFXForgeNiagaraCurveInputTest;
    FCurveInputFixture Fixture;
    if (!Fixture.IsValid()) return false;
    const auto Target = FindModuleInput(Fixture.SystemObjectPath, FNiagaraTypeDefinition::GetColorDef().GetName());
    if (!TestTrue(TEXT("Color input fixture"), Target.bFound)) return false;
    auto Input = MakeColorCurveInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
    TSharedPtr<FJsonObject> Result;
    if (!TestTrue(TEXT("Native curve fixture"), FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(Input, Result))) return false;
    auto* Curve = FindLiveColorCurve(*Fixture.Package);
    if (!TestNotNull(TEXT("Real authored DI"), Curve)) return false;
    FVFXForgeToolRegistry CurveRegistry;
    FVFXForgeNiagaraCurveInputOperations::RegisterCurveHelpers(CurveRegistry);
    const auto CurveManifest = CurveRegistry.DescribeToolset(TEXT("Niagara"));
    for (const auto& Value : CurveManifest->GetArrayField(TEXT("tools")))
    {
        const auto Tool = Value->AsObject();
        TestEqual(TEXT("Read is ungated and write is gated"), Tool->GetBoolField(TEXT("requires_knowledge_gate")), Tool->GetStringField(TEXT("name")) == TEXT("set_niagara_curve_keys"));
    }
    const FRichCurve GreenBefore = Curve->GreenCurve;
    const int32 NodeCount = Curve->GetTypedOuter<UEdGraph>()->Nodes.Num();
    if (!TestTrue(TEXT("Flat read"), FVFXForgeNiagaraCurveInputOperations::GetCurveData(Input, Result))) return false;
    const auto& Rows = Result->GetArrayField(TEXT("curves"));
    if (!TestEqual(TEXT("One reachable curve"), Rows.Num(), 1)) return false;
    Input->SetStringField(TEXT("curve_id"), Rows[0]->AsObject()->GetStringField(TEXT("curve_id")));
    auto Channel = MakeShared<FJsonObject>(); Channel->SetStringField(TEXT("name"), TEXT("r"));
    Channel->SetArrayField(TEXT("keys"), MakeKeyArray({{0, 0.25, TEXT("linear")}, {0.7, 0.75, TEXT("constant")}}));
    Input->SetArrayField(TEXT("channels"), {MakeShared<FJsonValueObject>(Channel)});
    if (!TestTrue(TEXT("Flat single-channel write"), FVFXForgeNiagaraCurveInputOperations::SetCurveKeys(Input, Result))) return false;
    TestEqual(TEXT("Requested red curve evaluated"), Curve->RedCurve.Eval(0), 0.25f);
    TestTrue(TEXT("Unrequested channel preserved"), Curve->GreenCurve == GreenBefore);
    TestEqual(TEXT("Graph topology preserved"), Curve->GetTypedOuter<UEdGraph>()->Nodes.Num(), NodeCount);
    const FRichCurve RedBefore = Curve->RedCurve;
    Channel->SetArrayField(TEXT("keys"), MakeKeyArray({{1, 0, nullptr}, {0, 1, nullptr}}));
    TestFalse(TEXT("Unsorted keys refused"), FVFXForgeNiagaraCurveInputOperations::SetCurveKeys(Input, Result));
    TestTrue(TEXT("Invalid request preserves keys"), Curve->RedCurve == RedBefore);
    Input->SetStringField(TEXT("curve_id"), TEXT("stale"));
    TestFalse(TEXT("Stale identity refused"), FVFXForgeNiagaraCurveInputOperations::SetCurveKeys(Input, Result));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeStackIdentityTest, "VFXForge.Niagara.Automation.StackIdentity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeStackIdentityTest::RunTest(const FString&)
{
    using namespace VFXForgeNiagaraCurveInputTest;
    FCurveInputFixture Fixture; if (!Fixture.IsValid()) return false;
    // Reproduce the exact identity failure: valid FunctionScript, no soft-path
    // cache. Native validation accepts the original path, while a remapped
    // transient FunctionScript needs its original asset identity preserved.
    auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Fixture.System->GetSystemUpdateScript()->GetLatestSource());
    for (UEdGraphNode* Item : Graph->Nodes) if (auto* Call = Cast<UNiagaraNodeFunctionCall>(Item))
        Call->FunctionScriptAssetObjectPath = NAME_None;
    auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
    TSharedPtr<FJsonObject> Out;
    if (!TestTrue(TEXT("Native isolated stack read"), VFXForgeNiagaraStackIssues::Read(Input, Out))) return false;
    for (const auto& Value : Out->GetArrayField(TEXT("issues")))
    {
        const auto Row = Value->AsObject();
        TestFalse(TEXT("No false missing SystemState"), Row->GetStringField(TEXT("short_text")).Contains(TEXT("stack needs a SystemState")));
        TestTrue(TEXT("Stage field exists"), Row->HasField(TEXT("stage")));
        TestEqual(TEXT("Native severity retained"), Row->GetStringField(TEXT("severity")), Row->GetStringField(TEXT("native_severity")));
    }
    return TestTrue(TEXT("Source unchanged"), Out->GetBoolField(TEXT("source_unchanged")));
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeVec2FlatCurveTest, "VFXForge.Niagara.Automation.SpeedCurves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeVec2FlatCurveTest::RunTest(const FString&)
{
    using namespace VFXForgeNiagaraCurveInputTest;
    FCurveInputFixture Fixture; if (!Fixture.IsValid()) return false;
    auto Instance = Fixture.System->GetEmitterHandles()[0].GetInstance();
    auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Instance.GetEmitterData()->GraphSource);
    auto* Script = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSizeBySpeed.ScaleSpriteSizeBySpeed"));
    auto* Output = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
    if (!Script || !Output) return false;
    auto* Node = FNiagaraStackGraphUtilities::AddScriptModuleToStack(Script, *Output, INDEX_NONE, FString());
    if (!Node) return false;
    TSharedPtr<FJsonObject> Result, Input;
    for (const TCHAR* Name : {TEXT("Module.Min Scale Factor"), TEXT("Module.Max Scale Factor")})
    {
        Input = MakeCurveInput(Fixture.SystemObjectPath, TEXT("ParticleUpdate"), Node->GetFunctionName(), Name, {});
        Input->SetStringField(TEXT("input_type"), TEXT("vec2"));
        TArray<TSharedPtr<FJsonValue>> Keys;
        for (int32 Index = 0; Index < 2; ++Index)
        {
            auto Key = MakeShared<FJsonObject>(); auto Value = MakeShared<FJsonObject>();
            Key->SetNumberField(TEXT("time"), Index); Value->SetNumberField(TEXT("x"), 1.0 - Index * 0.5); Value->SetNumberField(TEXT("y"), 1.0 - Index * 0.8);
            Key->SetObjectField(TEXT("value"), Value); Key->SetStringField(TEXT("interp"), TEXT("linear")); Keys.Add(MakeShared<FJsonValueObject>(Key));
        }
        Input->SetArrayField(TEXT("keys"), Keys);
        if (!TestTrue(TEXT("Authored speed curve"), FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(Input, Result))) return false;
    }
    if (!TestTrue(TEXT("Read both nested speed curves"), FVFXForgeNiagaraCurveInputOperations::GetCurveData(Input, Result))) return false;
    const auto Rows = Result->GetArrayField(TEXT("curves"));
    if (!TestEqual(TEXT("Two independent curve identities"), Rows.Num(), 2)) return false;
    const auto OtherId = Rows[1]->AsObject()->GetStringField(TEXT("curve_id"));
    const double OtherFirstX = Rows[1]->AsObject()->GetArrayField(TEXT("channels"))[0]->AsObject()->GetArrayField(TEXT("keys"))[0]->AsObject()->GetNumberField(TEXT("value"));
    const int32 NodesBefore = Graph->Nodes.Num();
    Input->SetStringField(TEXT("curve_id"), Rows[0]->AsObject()->GetStringField(TEXT("curve_id")));
    auto Channel = MakeShared<FJsonObject>(); Channel->SetStringField(TEXT("name"), TEXT("x"));
    Channel->SetArrayField(TEXT("keys"), MakeKeyArray({{0, 0.2, TEXT("linear")}, {0.5, 0.1, TEXT("linear")}, {1, 0.01, TEXT("linear")}}));
    Input->SetArrayField(TEXT("channels"), {MakeShared<FJsonValueObject>(Channel)});
    if (!TestTrue(TEXT("Independent X curve write"), FVFXForgeNiagaraCurveInputOperations::SetCurveKeys(Input, Result))) return false;
    TestEqual(TEXT("X now has three keys"), Result->GetArrayField(TEXT("channels"))[0]->AsObject()->GetArrayField(TEXT("keys")).Num(), 3);
    TestEqual(TEXT("Y keeps its own two keys"), Result->GetArrayField(TEXT("channels"))[1]->AsObject()->GetArrayField(TEXT("keys")).Num(), 2);
    TestEqual(TEXT("Nested graph topology unchanged"), Graph->Nodes.Num(), NodesBefore);
    FVFXForgeNiagaraCurveInputOperations::GetCurveData(Input, Result);
    for (const auto& Row : Result->GetArrayField(TEXT("curves"))) if (Row->AsObject()->GetStringField(TEXT("curve_id")) == OtherId)
        TestEqual(TEXT("Sibling curve untouched"), Row->AsObject()->GetArrayField(TEXT("channels"))[0]->AsObject()->GetArrayField(TEXT("keys"))[0]->AsObject()->GetNumberField(TEXT("value")), OtherFirstX);
    FVFXForgeNiagaraInspection::FModuleInputQuery Q;Q.AssetPath=Fixture.SystemObjectPath;Q.EmitterName=EmitterName;Q.ModuleName=Node->GetFunctionName();Q.StageLabel=TEXT("ParticleUpdate");
    if(!TestTrue(TEXT("Resolved nested Vector2D curves"),VFXForgeNiagaraInputResolver::Read(MakeShared<FJsonObject>(),Q,Result)))return false;
    TSet<FString> CurveIds;int32 CurveCount=0;
    for(auto E:Result->GetArrayField(TEXT("emitters")))for(auto S:E->AsObject()->GetArrayField(TEXT("stages")))for(auto M:S->AsObject()->GetArrayField(TEXT("modules")))for(auto I:M->AsObject()->GetArrayField(TEXT("inputs")))
    {const auto R=I->AsObject()->GetObjectField(TEXT("resolution"));if(R->GetStringField(TEXT("kind"))==TEXT("curve")){++CurveCount;CurveIds.Add(R->GetStringField(TEXT("object_path")));TestEqual(TEXT("Both channels retained"),R->GetArrayField(TEXT("channels")).Num(),2);}}
    TestEqual(TEXT("Both speed curves resolved independently"),CurveCount,2);TestEqual(TEXT("Distinct DI identities"),CurveIds.Num(),2);
    TSet<const FJsonObject*> Ancestors;
    TFunction<bool(const TSharedPtr<FJsonValue>&,int32)> Acyclic;
    Acyclic=[&](const TSharedPtr<FJsonValue>& Value,int32 Depth)->bool
    {
        if(!Value||Depth>100)return false;
        if(Value->Type==EJson::Object){auto O=Value->AsObject();if(Ancestors.Contains(O.Get()))return false;Ancestors.Add(O.Get());for(const auto& Pair:O->Values)if(!Acyclic(Pair.Value,Depth+1))return false;Ancestors.Remove(O.Get());}
        else if(Value->Type==EJson::Array)for(auto V:Value->AsArray())if(!Acyclic(V,Depth+1))return false;
        return true;
    };
    if(!TestTrue(TEXT("Resolved curves produce an acyclic transport object"),Acyclic(MakeShared<FJsonValueObject>(Result),0)))return false;
    FString Wire;auto Writer=TJsonWriterFactory<>::Create(&Wire);TestTrue(TEXT("Complete resolved response serializes"),FJsonSerializer::Serialize(Result.ToSharedRef(),Writer));TestTrue(TEXT("Resolved fixture transport remains bounded"),Wire.Len()<1024*1024);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeResolvedInputsTest,"VFXForge.ResolvedInputs.Native.ContextAndRange",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeResolvedInputsTest::RunTest(const FString&)
{
    using namespace VFXForgeNiagaraCurveInputTest;
    FCurveInputFixture F;if(!F.IsValid())return false;
    auto T=FindWritableFloatInput(F.SystemObjectPath);if(!T.bFound)return false;
    for(const auto& Pair:TArray<TPair<FString,float>>{{TEXT("User.SpeedMin"),700},{TEXT("User.SpeedMax"),1600}})
    {
        FNiagaraVariable V(FNiagaraTypeDefinition::GetFloatDef(),FName(*Pair.Key));
        F.System->GetExposedParameters().AddParameter(V);F.System->GetExposedParameters().SetParameterData(reinterpret_cast<const uint8*>(&Pair.Value),V);
    }
    auto Link=[](const TCHAR* Name){auto O=MakeShared<FJsonObject>();O->SetStringField(TEXT("kind"),TEXT("linked_parameter"));O->SetStringField(TEXT("parameter_name"),Name);return O;};
    auto Child=[](const TCHAR* Name,const TSharedPtr<FJsonObject>& Source){auto O=MakeShared<FJsonObject>();O->SetStringField(TEXT("input_name"),Name);O->SetObjectField(TEXT("source"),Source);return MakeShared<FJsonValueObject>(O);};
    auto Source=MakeShared<FJsonObject>();Source->SetStringField(TEXT("kind"),TEXT("dynamic_input"));Source->SetStringField(TEXT("script_path"),TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
    Source->SetArrayField(TEXT("inputs"),{Child(TEXT("Minimum"),Link(TEXT("User.SpeedMin"))),Child(TEXT("Maximum"),Link(TEXT("User.SpeedMax")))});
    auto Write=MakeCurveInput(F.SystemObjectPath,T.Stage,T.ModuleName,T.InputName,{});Write->SetStringField(TEXT("input_type"),TEXT("float"));Write->SetObjectField(TEXT("source"),Source);
    TSharedPtr<FJsonObject> Result;if(!TestTrue(TEXT("Native random-range graph fixture"),FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Write,Result))){AddError(ResultErrorDetail(Result));return false;}
    FVFXForgeToolRegistry Registry;FVFXForgeNiagaraToolset Tools;Tools.RegisterTools(Registry);
    auto Read=MakeShared<FJsonObject>();Read->SetStringField(TEXT("asset_path"),F.SystemObjectPath);Read->SetStringField(TEXT("emitter_name"),EmitterName);Read->SetStringField(TEXT("stage_label"),T.Stage);Read->SetStringField(TEXT("module_name"),T.ModuleName);
    auto Find=[&]()->TSharedPtr<FJsonObject>{for(auto E:Result->GetArrayField(TEXT("emitters")))for(auto S:E->AsObject()->GetArrayField(TEXT("stages")))for(auto M:S->AsObject()->GetArrayField(TEXT("modules")))for(auto I:M->AsObject()->GetArrayField(TEXT("inputs")))if(I->AsObject()->GetStringField(TEXT("name"))==T.InputName)return I->AsObject();return nullptr;};
    TestTrue(TEXT("Legacy raw read"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result));const auto Raw=Find();
    if(!Raw)return false;TestFalse(TEXT("Legacy null supported flag unchanged"),Raw->GetBoolField(TEXT("value_supported")));
    Read->SetStringField(TEXT("view"),TEXT("resolved"));
    const bool Dirty=F.Package->IsDirty();
    if(!TestTrue(TEXT("Asset resolved read"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    auto R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Native range recognized"),R->GetStringField(TEXT("kind")),FString(TEXT("range")));
    if(R->GetStringField(TEXT("kind"))!=TEXT("range")){AddError(ResultErrorDetail(R));return false;}
    TestEqual(TEXT("Asset min"),R->GetNumberField(TEXT("min")),700.0);TestEqual(TEXT("Asset max"),R->GetNumberField(TEXT("max")),1600.0);
    auto* World=UWorld::CreateWorld(EWorldType::Editor,false,FName(*FString::Printf(TEXT("ResolvedFixture_%s"),*FGuid::NewGuid().ToString(EGuidFormats::Digits))));
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    auto* Actor=World->SpawnActor<AActor>();auto* Component=NewObject<UNiagaraComponent>(Actor,TEXT("ResolvedProbe"));Component->SetAsset(F.System);
    for(const auto& Pair:TArray<TPair<FString,float>>{{TEXT("User.SpeedMin"),2200},{TEXT("User.SpeedMax"),4800}})
    {FNiagaraVariable V(FNiagaraTypeDefinition::GetFloatDef(),FName(*Pair.Key));Component->GetOverrideParameters().SetParameterData(reinterpret_cast<const uint8*>(&Pair.Value),V,true);}
    auto Context=MakeShared<FJsonObject>();Context->SetStringField(TEXT("scope"),TEXT("component"));Context->SetStringField(TEXT("component_path"),Component->GetPathName());Read->SetObjectField(TEXT("resolution_context"),Context);
    if(!TestTrue(TEXT("Component resolved read"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Component min"),R->GetNumberField(TEXT("min")),2200.0);TestEqual(TEXT("Component max"),R->GetNumberField(TEXT("max")),4800.0);
    auto MinDependency=[&]()->TSharedPtr<FJsonObject>{for(auto D:R->GetArrayField(TEXT("dependencies")))if(D->AsObject()->GetStringField(TEXT("name"))==TEXT("Module.Minimum"))return D->AsObject()->GetObjectField(TEXT("resolution"));return MakeShared<FJsonObject>();};
    TestEqual(TEXT("Read preserves package dirty flag"),F.Package->IsDirty(),Dirty);
    const FNiagaraVariable FloatMin(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.SpeedMin"));Component->GetOverrideParameters().RemoveParameter(FloatMin);
    if(!TestTrue(TEXT("Missing component store entry read"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Verified missing-entry asset fallback"),R->GetNumberField(TEXT("min")),700.0);
    TestEqual(TEXT("Fallback provenance stays explicit"),MinDependency()->GetStringField(TEXT("scope")),FString(TEXT("asset_default_fallback_missing_component_entry")));
    const FNiagaraVariable IntMin(FNiagaraTypeDefinition::GetIntDef(),TEXT("User.SpeedMin"));const int32 BadTypeValue=7;Component->GetOverrideParameters().AddParameter(IntMin);Component->GetOverrideParameters().SetParameterData(reinterpret_cast<const uint8*>(&BadTypeValue),IntMin);
    if(!TestTrue(TEXT("Typed mismatch inspection succeeds symbolically"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Type mismatch never becomes asset value"),MinDependency()->GetStringField(TEXT("reason")),FString(TEXT("parameter_type_mismatch")));
    Context->SetStringField(TEXT("expected_world_package"),TEXT("/Game/WrongWorld"));TestFalse(TEXT("Wrong resolver world refused"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result));Context->RemoveField(TEXT("expected_world_package"));
    Component->SetAsset(nullptr);TestFalse(TEXT("Wrong resolver asset refused"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result));TestEqual(TEXT("Asset mismatch code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("COMPONENT_ASSET_MISMATCH")));Component->SetAsset(F.System);
    Context->SetStringField(TEXT("component_path"),TEXT("/Engine/Transient.DoesNotExist"));TestFalse(TEXT("Invalid component does not silently read asset"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result));
    TestEqual(TEXT("Explicit missing context"),Result->GetStringField(TEXT("error_code")),FString(TEXT("COMPONENT_CONTEXT_NOT_FOUND")));
    Read->RemoveField(TEXT("resolution_context"));
    auto Literal=[](double Value){auto O=MakeShared<FJsonObject>();O->SetStringField(TEXT("kind"),TEXT("literal"));O->SetNumberField(TEXT("value"),Value);return O;};
    Source->SetStringField(TEXT("script_path"),TEXT("/Niagara/DynamicInputs/Multiply/Multiply_Float.Multiply_Float"));Source->SetArrayField(TEXT("inputs"),{Child(TEXT("A"),Link(TEXT("User.SpeedMin"))),Child(TEXT("B"),Literal(2))});
    if(!TestTrue(TEXT("Native arithmetic fixture"),FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Write,Result)))return false;
    if(!TestTrue(TEXT("Resolve arithmetic in one call"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("700 multiplied by 2"),R->GetNumberField(TEXT("value")),1400.0);
    Source->SetStringField(TEXT("script_path"),TEXT("/Niagara/DynamicInputs/Lerp/Lerp_Float.Lerp_Float"));Source->SetArrayField(TEXT("inputs"),{Child(TEXT("A"),Literal(10)),Child(TEXT("B"),Literal(30)),Child(TEXT("Alpha"),Literal(0.25))});
    if(!TestTrue(TEXT("Native lerp fixture"),FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Write,Result)))return false;
    if(!TestTrue(TEXT("Resolve lerp"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Lerp control value"),R->GetNumberField(TEXT("value")),15.0);
    const auto Runtime=EstablishLinkedOverride(*F.System);
    if(!TestTrue(TEXT("Native runtime dependency fixture"),Runtime.bEstablished))return false;
    T.Stage=Runtime.Stage;T.ModuleName=Runtime.ModuleName;T.InputName=Runtime.InputName;Read->SetStringField(TEXT("stage_label"),T.Stage);Read->SetStringField(TEXT("module_name"),T.ModuleName);
    if(!TestTrue(TEXT("Runtime-dependent resolved read"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Runtime attributes never invented"),R->GetStringField(TEXT("kind")),FString(TEXT("unresolved")));
    auto Instance=F.System->GetEmitterHandles()[0].GetInstance();auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(Instance.GetEmitterData()->GraphSource);
    for(UEdGraphNode* Item:Graph->Nodes)if(auto* Module=Cast<UNiagaraNodeFunctionCall>(Item))if(Module->GetFunctionName()==T.ModuleName)
    {
        const auto Alias=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*T.InputName),FName(*T.ModuleName));
        auto* Pin=VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*Module,Alias.GetParameterHandleString());
        if(!TestNotNull(TEXT("Native linked fixture pin"),Pin))return false;
        Pin->BreakAllPinLinks();const FNiagaraVariableBase Self(FNiagaraTypeDefinition::GetFloatDef(),Alias.GetParameterHandleString());TSet<FNiagaraVariableBase> Known;Known.Add(Self);
        FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(*Pin,Self,Known,ENiagaraDefaultMode::FailIfPreviouslyNotSet,FGuid());break;
    }
    if(!TestTrue(TEXT("Cycle read terminates"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("get_niagara_module_inputs"),Read,Result)))return false;
    R=Find()->GetObjectField(TEXT("resolution"));TestEqual(TEXT("Alias cycle is explicit"),R->GetStringField(TEXT("reason")),FString(TEXT("binding_cycle")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCurveSummaryTest,"VFXForge.ResolvedInputs.Native.CurveExtrema",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeCurveSummaryTest::RunTest(const FString&)
{
    auto* C=NewObject<UNiagaraDataInterfaceColorCurve>();
    auto A=C->RedCurve.AddKey(0,0),B=C->RedCurve.AddKey(1,0);C->RedCurve.SetKeyInterpMode(A,RCIM_Cubic);
    C->RedCurve.GetKey(A).LeaveTangent=8;C->RedCurve.GetKey(B).ArriveTangent=-8;
    C->GreenCurve.AddKey(0,3);C->GreenCurve.AddKey(0.5,4);C->GreenCurve.AddKey(1,5);
    C->GreenCurve.PreInfinityExtrap=RCCE_Linear;C->GreenCurve.PostInfinityExtrap=RCCE_Cycle;
    auto Summary=VFXForgeNiagaraCurveChannels::Summarize(*C,{0.5});const auto Rows=Summary->GetArrayField(TEXT("channels"));
    TestEqual(TEXT("Cubic tangent overshoot included"),Rows[0]->AsObject()->GetNumberField(TEXT("max")),2.0);
    TestEqual(TEXT("Independent red key times"),Rows[0]->AsObject()->GetNumberField(TEXT("key_count")),2.0);
    TestEqual(TEXT("Independent green key times"),Rows[1]->AsObject()->GetNumberField(TEXT("key_count")),3.0);
    TestEqual(TEXT("Pre extrapolation reported"),Rows[1]->AsObject()->GetStringField(TEXT("pre_extrapolation")),FString(TEXT("RCCE_Linear")));TestEqual(TEXT("Post extrapolation reported"),Rows[1]->AsObject()->GetStringField(TEXT("post_extrapolation")),FString(TEXT("RCCE_Cycle")));
    TestEqual(TEXT("Curve-domain sample"),Rows[0]->AsObject()->GetArrayField(TEXT("samples"))[0]->AsObject()->GetNumberField(TEXT("value")),2.0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
