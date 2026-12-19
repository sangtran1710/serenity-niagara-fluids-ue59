#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Editor/TransBuffer.h"
#include "NiagaraCommon.h"
#include "NiagaraComponent.h"
#include "Engine/World.h"
#include "NiagaraDataInterfaceCurlNoise.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraVariableMetaData.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraInputGuard.h"
#include "UObject/UnrealType.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMcpServer.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeToolRegistry.h"

#include <limits>

/**
 * Coverage for set_niagara_module_input: the success path on an input that already has a rapid
 * iteration constant, the create path on an input that only had a module default, the refusal when
 * something else already drives the input, target and argument validation, and the knowledge gate.
 *
 * Every test builds its own UNiagaraSystem in a /Temp package that is never written to disk, with a
 * default-module emitter from UNiagaraEmitterFactoryNew, and tears it down before returning. No
 * persistent project content is loaded or edited: a tool whose purpose is to write an existing asset
 * must be proven against disposable fixtures.
 *
 * The tests read values back through get_niagara_module_inputs rather than out of the parameter store
 * directly. That is deliberate: the pair is only useful if the value one reports is the value the
 * other wrote, and asserting against the store would let the two drift apart while both tests pass.
 *
 * What is not covered here, and why: there is no way to make a correct Niagara compile fail on demand
 * from outside the system, so COMPILE_ERRORS and VALUE_NOT_PERSISTED have no test that provokes them.
 * The rollback code they share is exercised through the paths that can be provoked - a rejected call
 * at each validation stage leaves the stored value untouched, which is asserted below.
 */

namespace VFXForgeNiagaraModuleInputTest
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const SetInputTool = TEXT("set_niagara_module_input");
const TCHAR* const ReadInputsTool = TEXT("get_niagara_module_inputs");
const TCHAR* const EmitterName = TEXT("Writable");

/**
 * A system with one emitter carrying the factory's default module stack.
 *
 * bAddDefaultModulesAndRenderers=true is what makes this fixture worth anything: the default stack
 * brings real modules with real inputs (spawn rate, lifetime, velocity), so the tool is tested
 * against the same modules an artist would edit rather than against a hand-built stand-in.
 */
struct FModuleInputFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemObjectPath;
	FString ScratchFolder;

	FModuleInputFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		// A /Game/ folder rather than /Temp/, because the tool under test refuses anything outside
		// /Game/ by design. Nothing is ever saved, so the folder exists in memory only, and the
		// destructor removes it either way.
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/ModuleInputScratch_%s"), *Unique);
		const FString Folder = ScratchFolder;

		Package = CreatePackage(*(Folder / TEXT("NS_InputProbe")));
		if (!Package)
		{
			return;
		}
		// Marking the package loaded keeps a path-based load resolving the in-memory object instead of
		// searching for a file this fixture deliberately never writes.
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_InputProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		SystemObjectPath = System->GetPathName();

		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
			GetTransientPackage(),
			*FString::Printf(TEXT("NE_InputSrc_%s"), *Unique),
			RF_Transactional);
		if (!Source)
		{
			return;
		}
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

	~FModuleInputFixture()
	{
		// Nothing was ever saved, so teardown is purely in memory: drop the flags that keep the objects
		// rooted and let GC reclaim the package.
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);

		// Belt and braces: if a test did somehow put a file on disk under the scratch folder, remove the
		// folder rather than leave content behind in /Game/.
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

/** Error code plus message, for failures a test did not expect and whoever reads the log has to diagnose. */
FString ResultErrorDetail(const TSharedPtr<FJsonObject>& Result)
{
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	const FString Code = ResultErrorCode(Result);
	return Message.IsEmpty() ? Code : FString::Printf(TEXT("%s: %s"), *Code, *Message);
}

bool ResultSucceeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

TSharedRef<FJsonObject> MakeInput(
	const FString& ObjectPath,
	const FString& Stage,
	const FString& ModuleName,
	const FString& InputName,
	const FString& InputType,
	const TSharedPtr<FJsonValue>& Value)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), ObjectPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetStringField(TEXT("stage"), Stage);
	Input->SetStringField(TEXT("module_name"), ModuleName);
	Input->SetStringField(TEXT("input_name"), InputName);
	Input->SetStringField(TEXT("input_type"), InputType);
	Input->SetField(TEXT("value"), Value);
	// Never true in these tests: the fixture package has no file on disk, and a test that writes one
	// would leave content behind if it failed part way.
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

TSharedRef<FJsonObject> MakeFloatInput(
	const FString& ObjectPath,
	const FString& Stage,
	const FString& ModuleName,
	const FString& InputName,
	const double Value)
{
	return MakeInput(
		ObjectPath, Stage, ModuleName, InputName, TEXT("float"),
		MakeShared<FJsonValueNumber>(Value));
}

/** One input as get_niagara_module_inputs reports it, or null when the walk does not list it. */
TSharedPtr<FJsonObject> ReadInput(
	const FString& ObjectPath,
	const FString& Stage,
	const FString& ModuleName,
	const FString& InputName)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ObjectPath;
	Query.EmitterName = EmitterName;
	Query.StageLabel = Stage;
	Query.ModuleName = ModuleName;

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		return nullptr;
	}

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return nullptr;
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
					FString Name;
					if ((*InputObject)->TryGetStringField(TEXT("name"), Name)
						&& Name.Equals(InputName, ESearchCase::IgnoreCase))
					{
						return *InputObject;
					}
				}
			}
		}
	}
	return nullptr;
}

/** A module input the test has deliberately given an override, so the refusal path always has a target. */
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
 * The refusal path used to be tested against whatever override the engine's own default stack happened
 * to contain, which meant the test silently passed without asserting anything whenever that stack
 * changed. Building the override here makes the path unconditional: the graph edit uses the same two
 * exported entry points the Niagara editor uses for a link (GetOrCreateStackFunctionInputOverridePin and
 * SetLinkedParameterValueForFunctionInput), so what the test creates is the same shape an artist creates.
 *
 * Update stages only, and Engine.DeltaTime specifically, because a per-frame delta is meaningless in a
 * spawn script - the point is a legitimate override, not merely a linked pin.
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
				// An input the stack already drives is no use here: the point is to create the override, and
				// reusing an existing one would put the old guesswork back.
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

/** Describes one writable float input the fixture's default stack actually has. */
struct FFoundInput
{
	FString Stage;
	FString ModuleName;
	FString InputName;
	FString Source;
	bool bFound = false;
};

/**
 * Finds a float input on the fixture emitter, preferring one whose value already lives in the rapid
 * iteration store when bWantRapidIteration is true and one still on its script default otherwise.
 *
 * The default module stack is the engine's, not ours, so which modules and inputs exist is the
 * engine's choice and can change between versions. Searching for an input by shape rather than naming
 * one keeps these tests testing the tool instead of testing the contents of a factory template.
 */
FFoundInput FindFloatInput(const FString& ObjectPath, const bool bWantRapidIteration)
{
	FFoundInput Found;

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ObjectPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = FVFXForgeNiagaraInspection::HardMaxModules;
	Query.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		return Found;
	}

	const TCHAR* const WantedSource = bWantRapidIteration ? TEXT("rapid_iteration") : TEXT("script_default");

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return Found;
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
					FString TypeName, Source, Name;
					(*InputObject)->TryGetStringField(TEXT("type"), TypeName);
					(*InputObject)->TryGetStringField(TEXT("source"), Source);
					(*InputObject)->TryGetStringField(TEXT("name"), Name);
					if (TypeName != TEXT("NiagaraFloat") || Source != WantedSource || Name.IsEmpty())
					{
						continue;
					}
					// Only Module.* inputs are values the module owns and the writer accepts; the rest are
					// reads of other namespaces that the reader lists too.
					if (!Name.StartsWith(TEXT("Module."), ESearchCase::IgnoreCase))
					{
						continue;
					}

					Found.Stage = StageLabel;
					Found.ModuleName = ModuleName;
					Found.InputName = Name;
					Found.Source = Source;
					Found.bFound = true;
					return Found;
				}
			}
		}
	}
	return Found;
}

/**
 * Finds a float input on the given module that is NOT in the Module namespace - something the module reads
 * from elsewhere, like Emitter.Age or Particles.Position.
 *
 * These are reported by the reader alongside real inputs but are not values the module owns, so the writer
 * refuses them. Returns an empty string when the module has none.
 */
FString FindNonModuleFloatInput(const FString& ObjectPath, const FString& Stage, const FString& ModuleName)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ObjectPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = FVFXForgeNiagaraInspection::HardMaxModules;
	Query.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		return FString();
	}

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	Result->TryGetArrayField(TEXT("emitters"), Emitters);
	for (const TSharedPtr<FJsonValue>& EmitterValue : Emitters ? *Emitters : TArray<TSharedPtr<FJsonValue>>())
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
			if (StageLabel != Stage)
			{
				continue;
			}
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
				FString FoundModuleName;
				(*Module)->TryGetStringField(TEXT("function_name"), FoundModuleName);
				if (FoundModuleName != ModuleName)
				{
					continue;
				}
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
					FString TypeName, Name;
					(*InputObject)->TryGetStringField(TEXT("type"), TypeName);
					(*InputObject)->TryGetStringField(TEXT("name"), Name);
					if (TypeName == TEXT("NiagaraFloat")
						&& !Name.IsEmpty()
						&& !Name.StartsWith(TEXT("Module."), ESearchCase::IgnoreCase))
					{
						return Name;
					}
				}
			}
		}
	}
	return FString();
}

/** A value the writer will accept for one of the short type names in the tool schema. */
TSharedPtr<FJsonValue> MakeValueForType(const FString& WriteType)
{
	if (WriteType == TEXT("float")) return MakeShared<FJsonValueNumber>(5.0);
	if (WriteType == TEXT("int")) return MakeShared<FJsonValueNumber>(5);
	if (WriteType == TEXT("bool")) return MakeShared<FJsonValueBoolean>(true);

	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	if (WriteType == TEXT("color"))
	{
		Object->SetNumberField(TEXT("r"), 0.5);
		Object->SetNumberField(TEXT("g"), 0.5);
		Object->SetNumberField(TEXT("b"), 0.5);
		return MakeShared<FJsonValueObject>(Object);
	}
	Object->SetNumberField(TEXT("x"), 1.0);
	Object->SetNumberField(TEXT("y"), 2.0);
	if (WriteType == TEXT("vec3") || WriteType == TEXT("vec4") || WriteType == TEXT("position"))
	{
		Object->SetNumberField(TEXT("z"), 3.0);
	}
	if (WriteType == TEXT("vec4"))
	{
		Object->SetNumberField(TEXT("w"), 4.0);
	}
	return MakeShared<FJsonValueObject>(Object);
}

/** The float a reported input holds, or unset when the reader could not decode one. */
bool ReadReportedFloat(const TSharedPtr<FJsonObject>& InputObject, double& OutValue)
{
	return InputObject.IsValid() && InputObject->TryGetNumberField(TEXT("value"), OutValue);
}

/** A boolean value reported by inspection, or unset when the row cannot be decoded. */
bool ReadReportedBool(const TSharedPtr<FJsonObject>& InputObject, bool& bOutValue)
{
	return InputObject.IsValid() && InputObject->TryGetBoolField(TEXT("value"), bOutValue);
}

const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
		{
			FString Name;
			if ((*Entry)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
			{
				return Entry;
			}
		}
	}
	return nullptr;
}

struct FScopedEditorUndoBarrier
{
	UTransBuffer* Buffer = nullptr;

	explicit FScopedEditorUndoBarrier(UTransBuffer* InBuffer)
		: Buffer(InBuffer)
	{
		if (Buffer)
		{
			Buffer->SetUndoBarrier();
		}
	}

	~FScopedEditorUndoBarrier()
	{
		if (Buffer)
		{
			Buffer->RemoveUndoBarrier();
		}
	}
};

struct FCurlNoiseBinding
{
	FString ObjectPath;
	double Seed = 0.0;
};

bool ReadCurlNoiseBinding(
	FAutomationTestBase& Test,
	const FString& SystemPath,
	const FString& ModuleName,
	const FString& InputName,
	FCurlNoiseBinding& OutBinding)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SystemPath;
	Query.EmitterName = EmitterName;
	Query.StageLabel = TEXT("ParticleUpdate");
	Query.ModuleName = ModuleName;
	Query.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;
	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		Test.AddError(TEXT("CurlNoise module input read failed."));
		return false;
	}
	bool bModulesTruncated = true;
	if (!Result->TryGetBoolField(TEXT("modules_truncated"), bModulesTruncated) || bModulesTruncated)
	{
		Test.AddError(TEXT("CurlNoise module list is truncated."));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	const TSharedPtr<FJsonObject>* Emitter = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
	const TSharedPtr<FJsonObject>* Stage = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
	const TSharedPtr<FJsonObject>* Module = nullptr;
	bool bInputsTruncated = true;
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters || Emitters->Num() != 1
		|| !(*Emitters)[0]->TryGetObject(Emitter) || !Emitter
		|| !(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages || Stages->Num() != 1
		|| !(*Stages)[0]->TryGetObject(Stage) || !Stage
		|| !(*Stage)->TryGetArrayField(TEXT("modules"), Modules) || !Modules || Modules->Num() != 1
		|| !(*Modules)[0]->TryGetObject(Module) || !Module
		|| !(*Module)->TryGetBoolField(TEXT("inputs_truncated"), bInputsTruncated) || bInputsTruncated
		|| !(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
	{
		Test.AddError(TEXT("CurlNoise input list is truncated or missing."));
		return false;
	}
	const TSharedPtr<FJsonObject>* Input = nullptr;
	for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
	{
		const TSharedPtr<FJsonObject>* Candidate = nullptr;
		FString Name;
		if (InputValue.IsValid() && InputValue->TryGetObject(Candidate) && Candidate
			&& (*Candidate)->TryGetStringField(TEXT("name"), Name)
			&& Name.Equals(InputName, ESearchCase::IgnoreCase))
		{
			Input = Candidate;
			break;
		}
	}
	if (!Input)
	{
		Test.AddError(TEXT("CurlNoise input disappeared."));
		return false;
	}
	const TSharedPtr<FJsonObject>* Tree = nullptr;
	if (!(*Input)->TryGetObjectField(TEXT("source_tree"), Tree) || !Tree)
	{
		Test.AddError(TEXT("CurlNoise source_tree is missing."));
		return false;
	}
	FString Kind;
	FString ClassName;
	(*Tree)->TryGetStringField(TEXT("kind"), Kind);
	(*Tree)->TryGetStringField(TEXT("class"), ClassName);
	(*Tree)->TryGetStringField(TEXT("object_path"), OutBinding.ObjectPath);
	if (Kind != TEXT("data_interface") || ClassName != TEXT("NiagaraDataInterfaceCurlNoise") || OutBinding.ObjectPath.IsEmpty())
	{
		Test.AddError(FString::Printf(TEXT("CurlNoise ownership is %s %s %s."), *Kind, *ClassName, *OutBinding.ObjectPath));
		return false;
	}
	const TSharedPtr<FJsonObject>* Interface = nullptr;
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(*Tree)->TryGetObjectField(TEXT("data_interface"), Interface) || !Interface
		|| !(*Interface)->TryGetObjectField(TEXT("properties"), Properties) || !Properties
		|| !(*Properties)->TryGetNumberField(TEXT("Seed"), OutBinding.Seed))
	{
		Test.AddError(TEXT("CurlNoise Seed snapshot is missing."));
		return false;
	}
	const TSharedPtr<FJsonObject>* Stats = nullptr;
	bool bComplete = false;
	if (!(*Interface)->TryGetObjectField(TEXT("snapshot_stats"), Stats) || !Stats
		|| !(*Stats)->TryGetBoolField(TEXT("complete"), bComplete) || !bComplete)
	{
		Test.AddError(TEXT("CurlNoise snapshot is not complete."));
		return false;
	}
	return true;
}

TSharedRef<FJsonObject> MakeCurlSource(const FString& InterfaceName, const TSharedRef<FJsonObject>& Properties)
{
	TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
	Source->SetStringField(TEXT("kind"), TEXT("data_interface"));
	Source->SetStringField(TEXT("interface"), InterfaceName);
	Source->SetObjectField(TEXT("properties"), Properties);
	return Source;
}

TSharedRef<FJsonObject> MakeCurlRequest(
	const FString& SystemPath,
	const FString& ModuleName,
	const FString& InputName,
	const TSharedRef<FJsonObject>& Source)
{
	TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("asset_path"), SystemPath);
	Request->SetStringField(TEXT("emitter_name"), EmitterName);
	Request->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Request->SetStringField(TEXT("module_name"), ModuleName);
	Request->SetStringField(TEXT("input_name"), InputName);
	Request->SetStringField(TEXT("expected_input_type"), TEXT("NiagaraDataInterfaceCurlNoise"));
	Request->SetObjectField(TEXT("source"), Source);
	Request->SetBoolField(TEXT("save_asset"), false);
	return Request;
}

bool PrepareCurlNoiseForceInput(
	FAutomationTestBase& Test,
	const FString& SystemPath,
	FString& OutModuleName,
	FString& OutInputName)
{
	OutModuleName.Reset();
	OutInputName.Reset();
	FVFXForgeNiagaraInspection::FModuleInputQuery StackQuery;
	StackQuery.AssetPath = SystemPath;
	StackQuery.EmitterName = EmitterName;
	StackQuery.StageLabel = TEXT("ParticleUpdate");
	StackQuery.MaxInputsPerModule = 1;
	TSharedPtr<FJsonObject> Stack;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(StackQuery, Stack) || !Stack.IsValid())
	{
		Test.AddError(TEXT("Could not read the factory ParticleUpdate stack."));
		return false;
	}
	bool bModulesTruncated = true;
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Stack->TryGetBoolField(TEXT("modules_truncated"), bModulesTruncated) || bModulesTruncated
		|| !Stack->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters || Emitters->Num() != 1)
	{
		Test.AddError(TEXT("Factory ParticleUpdate stack is truncated or unowned."));
		return false;
	}
	const TSharedPtr<FJsonObject>* Emitter = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
	const TSharedPtr<FJsonObject>* Stage = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
	if (!(*Emitters)[0]->TryGetObject(Emitter) || !Emitter
		|| !(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages || Stages->Num() != 1
		|| !(*Stages)[0]->TryGetObject(Stage) || !Stage
		|| !(*Stage)->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
	{
		Test.AddError(TEXT("Factory ParticleUpdate module list is missing."));
		return false;
	}
	double ModuleCount = -1.0;
	(*Stage)->TryGetNumberField(TEXT("module_count"), ModuleCount);
	if (ModuleCount != static_cast<double>(Modules->Num()))
	{
		Test.AddError(TEXT("Factory ParticleUpdate module list does not match module_count."));
		return false;
	}
	const FString SolverScript = TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity");
	int32 SolverIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Modules->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Module = nullptr;
		if (!(*Modules)[Index].IsValid() || !(*Modules)[Index]->TryGetObject(Module) || !Module)
		{
			continue;
		}
		FString ScriptPath;
		FString FunctionName;
		bool bEnabled = false;
		(*Module)->TryGetStringField(TEXT("script_path"), ScriptPath);
		(*Module)->TryGetStringField(TEXT("function_name"), FunctionName);
		(*Module)->TryGetBoolField(TEXT("enabled"), bEnabled);
		if (ScriptPath == SolverScript && FunctionName == TEXT("SolveForcesAndVelocity") && bEnabled)
		{
			if (SolverIndex != INDEX_NONE)
			{
				Test.AddError(TEXT("More than one enabled SolveForcesAndVelocity is on ParticleUpdate."));
				return false;
			}
			SolverIndex = Index;
		}
	}
	if (SolverIndex == INDEX_NONE)
	{
		Test.AddError(TEXT("The factory ParticleUpdate stack has no enabled SolveForcesAndVelocity."));
		return false;
	}

	TSharedRef<FJsonObject> AddCurl = MakeShared<FJsonObject>();
	AddCurl->SetStringField(TEXT("asset_path"), SystemPath);
	AddCurl->SetStringField(TEXT("emitter_name"), EmitterName);
	AddCurl->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddCurl->SetStringField(
		TEXT("module_script_path"),
		TEXT("/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce"));
	AddCurl->SetNumberField(TEXT("target_index"), SolverIndex);
	AddCurl->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddResult;
	if (!Test.TestTrue(TEXT("CurlNoiseForce inserts at the solver index"),
		FVFXForgeNiagaraStructureOperations::AddModule(AddCurl, AddResult))
		|| !ResultSucceeded(AddResult))
	{
		Test.AddError(ResultErrorDetail(AddResult));
		return false;
	}
	if (!AddResult->TryGetStringField(TEXT("module_name"), OutModuleName) || OutModuleName.IsEmpty())
	{
		Test.AddError(TEXT("CurlNoise add receipt has no module_name."));
		return false;
	}

	FVFXForgeNiagaraInspection::FModuleInputQuery PinQuery;
	PinQuery.AssetPath = SystemPath;
	PinQuery.EmitterName = EmitterName;
	PinQuery.StageLabel = TEXT("ParticleUpdate");
	PinQuery.ModuleName = OutModuleName;
	PinQuery.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;
	TSharedPtr<FJsonObject> PinRead;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(PinQuery, PinRead) || !PinRead.IsValid())
	{
		Test.AddError(TEXT("Could not read CurlNoise inputs."));
		return false;
	}
	int32 CurlPins = 0;
	const TArray<TSharedPtr<FJsonValue>>* PinEmitters = nullptr;
	if (PinRead->TryGetArrayField(TEXT("emitters"), PinEmitters) && PinEmitters)
	{
		for (const TSharedPtr<FJsonValue>& EmitterValue : *PinEmitters)
		{
			const TSharedPtr<FJsonObject>* PinEmitter = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* PinStages = nullptr;
			if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(PinEmitter) || !PinEmitter
				|| !(*PinEmitter)->TryGetArrayField(TEXT("stages"), PinStages) || !PinStages)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& StageValue : *PinStages)
			{
				const TSharedPtr<FJsonObject>* PinStage = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* PinModules = nullptr;
				if (!StageValue.IsValid() || !StageValue->TryGetObject(PinStage) || !PinStage
					|| !(*PinStage)->TryGetArrayField(TEXT("modules"), PinModules) || !PinModules)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& ModuleValue : *PinModules)
				{
					const TSharedPtr<FJsonObject>* PinModule = nullptr;
					bool bInputsTruncated = true;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(PinModule) || !PinModule
						|| !(*PinModule)->TryGetBoolField(TEXT("inputs_truncated"), bInputsTruncated) || bInputsTruncated
						|| !(*PinModule)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
					{
						Test.AddError(TEXT("CurlNoise input list is truncated or missing."));
						return false;
					}
					for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
					{
						const TSharedPtr<FJsonObject>* Input = nullptr;
						FString TypeName;
						FString Name;
						bool bModuleInput = false;
						if (!InputValue.IsValid() || !InputValue->TryGetObject(Input) || !Input)
						{
							continue;
						}
						(*Input)->TryGetStringField(TEXT("type"), TypeName);
						(*Input)->TryGetStringField(TEXT("name"), Name);
						(*Input)->TryGetBoolField(TEXT("is_module_input"), bModuleInput);
						if (TypeName == TEXT("NiagaraDataInterfaceCurlNoise") && bModuleInput && !Name.IsEmpty())
						{
							++CurlPins;
							OutInputName = Name;
						}
					}
				}
			}
		}
	}
	if (CurlPins != 1 || OutInputName.IsEmpty())
	{
		Test.AddError(FString::Printf(TEXT("CurlNoise data-interface input count is %d."), CurlPins));
		return false;
	}
	return true;
}

bool NativeCurlSeedOffset(FAutomationTestBase& Test, uint32 Seed, FVector3f& OutOffset)
{
	UNiagaraDataInterfaceCurlNoise* Reference = NewObject<UNiagaraDataInterfaceCurlNoise>(GetTransientPackage());
	if (!Reference || !Reference->GetClass())
	{
		Test.AddError(TEXT("Could not construct the CurlNoise offset reference."));
		return false;
	}
	FProperty* SeedProperty = Reference->GetClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceCurlNoise, Seed));
	if (!SeedProperty)
	{
		Test.AddError(TEXT("CurlNoise Seed property is missing on the reference object."));
		return false;
	}
	Reference->Seed = Seed;
	FPropertyChangedEvent SeedChanged(SeedProperty, EPropertyChangeType::ValueSet);
	Reference->PostEditChangeProperty(SeedChanged);
	OutOffset = Reference->OffsetFromSeed;
	return true;
}

UNiagaraDataInterfaceCurlNoise* FindAuthoredCurlNoise(FAutomationTestBase& Test, const FString& ObjectPath)
{
	if (ObjectPath.IsEmpty())
	{
		Test.AddError(TEXT("CurlNoise object path is empty."));
		return nullptr;
	}
	UNiagaraDataInterfaceCurlNoise* Curl = Cast<UNiagaraDataInterfaceCurlNoise>(
		StaticFindObject(UNiagaraDataInterfaceCurlNoise::StaticClass(), nullptr, *ObjectPath));
	if (!Curl)
	{
		Test.AddError(FString::Printf(TEXT("Authored CurlNoise object was not found at %s."), *ObjectPath));
		return nullptr;
	}
	return Curl;
}

bool CurlOffsetIsFinite(const FVector3f& Offset)
{
	return FMath::IsFinite(Offset.X) && FMath::IsFinite(Offset.Y) && FMath::IsFinite(Offset.Z);
}

} // namespace VFXForgeNiagaraModuleInputTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputSetExistingTest,
	"VFXForge.Niagara.ModuleInputSetExisting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputSetExistingTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the scratch Niagara System with a default-stack emitter."));
		return false;
	}

	const FFoundInput Target = FindFloatInput(Fixture.SystemObjectPath, /*bWantRapidIteration=*/true);
	if (!Target.bFound)
	{
		AddError(TEXT("The default emitter stack exposes no float input backed by a rapid iteration constant."));
		return false;
	}

	double PreviousValue = 0.0;
	const bool bReadPrevious = ReadReportedFloat(
		ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName),
		PreviousValue);
	TestTrue(TEXT("The reader reports the input's value before the edit"), bReadPrevious);

	// Offset rather than a fixed number, so the test cannot pass by the input already holding it.
	const double NewValue = PreviousValue + 17.5;

	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
		MakeFloatInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName, NewValue),
		Result);

	TestTrue(TEXT("Setting an existing float module input succeeds"), bOk);
	TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));
	if (!bOk)
	{
		AddError(FString::Printf(TEXT("Unexpected failure: %s"), *ResultErrorCode(Result)));
		return false;
	}

	bool bCreated = true;
	Result->TryGetBoolField(TEXT("created_rapid_iteration_constant"), bCreated);
	TestFalse(TEXT("An input that already had a constant is not reported as created"), bCreated);

	bool bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("The result reports the value changed"), bValueChanged);

	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("save_asset=false leaves the package unsaved"), bSaved);

	FString CompileStatus;
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("The edit compiled"), CompileStatus, FString(TEXT("compiled")));

	double AppliedValue = 0.0;
	TestTrue(
		TEXT("The result reports the applied value"),
		Result->TryGetNumberField(TEXT("applied_value"), AppliedValue));
	TestEqual(TEXT("The applied value is the requested one"), AppliedValue, NewValue);

	double ReportedPrevious = 0.0;
	if (bReadPrevious && Result->TryGetNumberField(TEXT("previous_value"), ReportedPrevious))
	{
		TestEqual(TEXT("previous_value matches what the reader reported"), ReportedPrevious, PreviousValue);
	}

	// The check that matters: the reader, walking the stack again from scratch, sees the new value.
	double ReadBack = 0.0;
	const TSharedPtr<FJsonObject> AfterEdit =
		ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	TestTrue(TEXT("The reader still reports the input after the edit"), ReadReportedFloat(AfterEdit, ReadBack));
	TestEqual(TEXT("The reader reports the value that was written"), ReadBack, NewValue);

	if (AfterEdit.IsValid())
	{
		FString Source;
		AfterEdit->TryGetStringField(TEXT("source"), Source);
		TestEqual(TEXT("The value is held as a rapid iteration constant"), Source, FString(TEXT("rapid_iteration")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputCreateConstantTest,
	"VFXForge.Niagara.ModuleInputCreateConstant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputCreateConstantTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the scratch Niagara System with a default-stack emitter."));
		return false;
	}

	// An input still on its module default has no constant to overwrite, so this is the path that has
	// to create one. It is the riskiest behaviour in the tool: a constant the compiler does not keep
	// would make the edit a silent no-op, which is why the tool reads the value back after compiling.
	const FFoundInput Target = FindFloatInput(Fixture.SystemObjectPath, /*bWantRapidIteration=*/false);
	if (!Target.bFound)
	{
		AddWarning(TEXT("The default emitter stack exposes no float input still on its script default; ")
			TEXT("the create path has nothing to exercise in this engine version."));
		return true;
	}

	AddInfo(FString::Printf(
		TEXT("Creating a constant for %s.%s.%s"),
		*Target.Stage, *Target.ModuleName, *Target.InputName));

	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
		MakeFloatInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName, 42.25),
		Result);

	TestTrue(TEXT("Setting an input that had no constant succeeds"), bOk);
	if (!bOk)
	{
		AddError(FString::Printf(TEXT("Unexpected failure: %s"), *ResultErrorDetail(Result)));
		return false;
	}

	bool bCreated = false;
	Result->TryGetBoolField(TEXT("created_rapid_iteration_constant"), bCreated);
	TestTrue(TEXT("The result reports the constant was created"), bCreated);

	double ReadBack = 0.0;
	const TSharedPtr<FJsonObject> AfterEdit =
		ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	TestTrue(TEXT("The reader reports the input after the edit"), ReadReportedFloat(AfterEdit, ReadBack));
	TestEqual(TEXT("The reader reports the value that was written"), ReadBack, 42.25);

	if (AfterEdit.IsValid())
	{
		FString Source;
		AfterEdit->TryGetStringField(TEXT("source"), Source);
		TestEqual(
			TEXT("The created value is reported as a rapid iteration constant, not a script default"),
			Source,
			FString(TEXT("rapid_iteration")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputRefusalTest,
	"VFXForge.Niagara.ModuleInputRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the scratch Niagara System with a default-stack emitter."));
		return false;
	}

	const FFoundInput Target = FindFloatInput(Fixture.SystemObjectPath, /*bWantRapidIteration=*/true);
	if (!Target.bFound)
	{
		AddError(TEXT("The default emitter stack exposes no float input backed by a rapid iteration constant."));
		return false;
	}

	const FString Path = Fixture.SystemObjectPath;

	// Every rejected call is followed by a read: a refusal that still modified the asset would be worse
	// than a refusal, so the stored value is asserted unchanged after each one.
	double Baseline = 0.0;
	ReadReportedFloat(ReadInput(Path, Target.Stage, Target.ModuleName, Target.InputName), Baseline);

	struct FCase
	{
		const TCHAR* Description;
		const TCHAR* ExpectedCode;
		TSharedRef<FJsonObject> Input;
	};

	// A missing required field, one case per field, since a partially named target is the mistake most
	// likely to reach this tool.
	TArray<FCase> Cases;
	for (const TCHAR* Field : { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"),
		TEXT("module_name"), TEXT("input_name"), TEXT("input_type"), TEXT("value"), TEXT("save_asset") })
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, Target.Stage, Target.ModuleName, Target.InputName, 1.0);
		Input->RemoveField(Field);
		Cases.Add({ Field, TEXT("INVALID_ARGUMENT"), Input });
	}

	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, Target.Stage, Target.ModuleName, Target.InputName, 1.0);
		Input->SetStringField(TEXT("input_type"), TEXT("transform"));
		Cases.Add({ TEXT("an unsupported input_type"), TEXT("INVALID_ARGUMENT"), Input });
	}
	{
		TSharedRef<FJsonObject> Input = MakeInput(
			Path, Target.Stage, Target.ModuleName, Target.InputName, TEXT("float"),
			MakeShared<FJsonValueString>(TEXT("not a number")));
		Cases.Add({ TEXT("a non-numeric float value"), TEXT("INVALID_ARGUMENT"), Input });
	}
	{
		TSharedRef<FJsonObject> Input = MakeFloatInput(
			Path, Target.Stage, Target.ModuleName, Target.InputName,
			std::numeric_limits<double>::infinity());
		Cases.Add({ TEXT("a non-finite float value"), TEXT("INVALID_ARGUMENT"), Input });
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(TEXT("/Engine/Whatever.Whatever"), Target.Stage, Target.ModuleName, Target.InputName, 1.0);
		Cases.Add({ TEXT("a non-project asset"), TEXT("TARGET_NOT_PROJECT_ASSET"), Input });
	}
	{
		TSharedRef<FJsonObject> Input = MakeFloatInput(
			TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), Target.Stage, Target.ModuleName, Target.InputName, 1.0);
		Cases.Add({ TEXT("a missing asset"), TEXT("ASSET_NOT_FOUND"), Input });
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, Target.Stage, Target.ModuleName, Target.InputName, 1.0);
		Input->SetStringField(TEXT("emitter_name"), TEXT("NoSuchEmitter"));
		Cases.Add({ TEXT("an unknown emitter"), TEXT("EMITTER_NOT_FOUND"), Input });
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, TEXT("NoSuchStage"), Target.ModuleName, Target.InputName, 1.0);
		Cases.Add({ TEXT("an unknown stage"), TEXT("STAGE_NOT_FOUND"), Input });
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, Target.Stage, TEXT("NoSuchModule"), Target.InputName, 1.0);
		Cases.Add({ TEXT("an unknown module"), TEXT("MODULE_NOT_FOUND"), Input });
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeFloatInput(Path, Target.Stage, Target.ModuleName, TEXT("Module.NoSuchInput"), 1.0);
		Cases.Add({ TEXT("an unknown input"), TEXT("INPUT_NOT_FOUND"), Input });
	}
	{
		// The right input, the wrong declared type. Refused rather than coerced: a caller who believes
		// an input is a colour when it is a float has misread the stack, and writing four bytes of one
		// into the other would corrupt the value instead of reporting the mistake.
		// A well-formed colour, so the call is rejected for naming the wrong type rather than for an
		// unencodable value.
		TSharedRef<FJsonObject> ColorValue = MakeShared<FJsonObject>();
		ColorValue->SetNumberField(TEXT("r"), 1.0);
		ColorValue->SetNumberField(TEXT("g"), 0.5);
		ColorValue->SetNumberField(TEXT("b"), 0.25);
		TSharedRef<FJsonObject> Input = MakeInput(
			Path, Target.Stage, Target.ModuleName, Target.InputName, TEXT("color"),
			MakeShared<FJsonValueObject>(ColorValue));
		Cases.Add({ TEXT("a mismatched input_type"), TEXT("INPUT_TYPE_MISMATCH"), Input });
	}
	{
		// An input the module reads from another namespace rather than owns. The reader lists these next to
		// real inputs, so a caller can reach for one honestly; it has no rapid iteration constant, and one
		// written for it is removed again by the next compile. Added conditionally because which inputs a
		// module reads is the engine's choice, not ours.
		const FString NonModuleInput = FindNonModuleFloatInput(Path, Target.Stage, Target.ModuleName);
		if (!NonModuleInput.IsEmpty())
		{
			TSharedRef<FJsonObject> Input =
				MakeFloatInput(Path, Target.Stage, Target.ModuleName, NonModuleInput, 1.0);
			Cases.Add({ TEXT("an input outside the Module namespace"), TEXT("INPUT_NOT_WRITABLE"), Input });
		}
		else
		{
			AddWarning(TEXT("The target module reads no float input from another namespace, so the ")
				TEXT("non-Module refusal has nothing to exercise in this engine version."));
		}
	}

	for (const FCase& Case : Cases)
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Case.Input, Result);
		TestFalse(FString::Printf(TEXT("Rejected: %s"), Case.Description), bOk);
		TestEqual(
			FString::Printf(TEXT("Error code for %s"), Case.Description),
			ResultErrorCode(Result),
			FString(Case.ExpectedCode));

		double AfterRejection = 0.0;
		if (ReadReportedFloat(ReadInput(Path, Target.Stage, Target.ModuleName, Target.InputName), AfterRejection))
		{
			TestEqual(
				FString::Printf(TEXT("The stored value is untouched after rejecting %s"), Case.Description),
				AfterRejection,
				Baseline);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputOverrideRefusalTest,
	"VFXForge.Niagara.ModuleInputOverrideRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputOverrideRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the scratch Niagara System with a default-stack emitter."));
		return false;
	}

	// The override under test is created here rather than looked for. Relying on the engine's default stack
	// to contain one made this test skip itself whenever that stack changed, which is the same as no test.
	const FEstablishedOverride Override = EstablishLinkedOverride(*Fixture.System);
	if (!Override.bEstablished)
	{
		AddError(TEXT("Could not link a float module input to Engine.DeltaTime, so the refusal path has ")
			TEXT("no target. This is a fixture failure, not an engine-version difference."));
		return false;
	}
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	// The reader has to agree that the input is now driven by a link, or the writer would be refusing for a
	// reason the test did not set up.
	const FString FoundStage = Override.Stage;
	const FString FoundModule = Override.ModuleName;
	const FString FoundInput = Override.InputName;
	const FString FoundWriteType = TEXT("float");

	const TSharedPtr<FJsonObject> BeforeWrite =
		ReadInput(Fixture.SystemObjectPath, FoundStage, FoundModule, FoundInput);
	if (!BeforeWrite.IsValid())
	{
		AddError(FString::Printf(
			TEXT("The reader does not list %s on %s after the override was created."),
			*FoundInput, *FoundModule));
		return false;
	}

	FString FoundSource;
	BeforeWrite->TryGetStringField(TEXT("source"), FoundSource);
	TestEqual(
		TEXT("The created override reads back as a linked parameter"),
		FoundSource,
		FString(TEXT("linked_parameter")));

	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
		MakeInput(
			Fixture.SystemObjectPath, FoundStage, FoundModule, FoundInput, FoundWriteType,
			MakeValueForType(FoundWriteType)),
		Result);

	TestFalse(TEXT("An already-overridden input is refused"), bOk);
	TestEqual(
		TEXT("The refusal names the override"),
		ResultErrorCode(Result),
		FString(TEXT("INPUT_HAS_OVERRIDE")));

	if (Result.IsValid())
	{
		FString ReportedSource;
		Result->TryGetStringField(TEXT("override_source"), ReportedSource);
		TestEqual(
			TEXT("The reported override source matches what the reader said"),
			ReportedSource,
			FoundSource);
	}

	// The artist's graph is still there. This is the whole point of refusing: the override was not
	// deleted to make room for a constant.
	const TSharedPtr<FJsonObject> AfterRefusal =
		ReadInput(Fixture.SystemObjectPath, FoundStage, FoundModule, FoundInput);
	if (AfterRefusal.IsValid())
	{
		FString SourceAfter;
		AfterRefusal->TryGetStringField(TEXT("source"), SourceAfter);
		TestEqual(TEXT("The override is intact after the refusal"), SourceAfter, FoundSource);
	}
	else
	{
		AddError(TEXT("The input disappeared from the stack after a refused write."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputSourceTreeTest,
	"VFXForge.Niagara.ModuleInputSourceTree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputSourceTreeTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;
	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the source-tree fixture."));
		return false;
	}
	const FFoundInput Target = FindFloatInput(Fixture.SystemObjectPath, /*bWantRapidIteration=*/false);
	if (!Target.bFound)
	{
		AddError(TEXT("The default stack exposes no writable float input for source-tree coverage."));
		return false;
	}

	auto Base = [&]()
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		Input->SetStringField(TEXT("emitter_name"), EmitterName);
		Input->SetStringField(TEXT("stage"), Target.Stage);
		Input->SetStringField(TEXT("module_name"), Target.ModuleName);
		Input->SetStringField(TEXT("input_name"), Target.InputName);
		Input->SetBoolField(TEXT("save_asset"), false);
		return Input;
	};

	TSharedRef<FJsonObject> Range = Base();
	Range->SetStringField(TEXT("range_type"), TEXT("float"));
	Range->SetNumberField(TEXT("minimum"), 2.0);
	Range->SetNumberField(TEXT("maximum"), 7.0);
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Random Range helper compiles"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(Range, Result));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}
	TSharedPtr<FJsonObject> Reported =
		ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	const TSharedPtr<FJsonObject>* Tree = nullptr;
	FString Kind;
	if (!Reported.IsValid() || !Reported->TryGetObjectField(TEXT("source_tree"), Tree) || !Tree)
	{
		AddError(TEXT("Inspector did not return source_tree after Random Range."));
		return false;
	}
	(*Tree)->TryGetStringField(TEXT("kind"), Kind);
	TestEqual(TEXT("Random Range reads back as dynamic_input"), Kind, FString(TEXT("dynamic_input")));
	const TArray<TSharedPtr<FJsonValue>>* RangeChildren = nullptr;
	if ((*Tree)->TryGetArrayField(TEXT("inputs"), RangeChildren) && RangeChildren)
	{
		AddInfo(FString::Printf(TEXT("[ModuleInputSourceTree Diagnostic] RangeChildren count: %d"), RangeChildren->Num()));
		for (int32 Idx = 0; Idx < RangeChildren->Num(); ++Idx)
		{
			const TSharedPtr<FJsonObject>* ChildObj = nullptr;
			if ((*RangeChildren)[Idx]->TryGetObject(ChildObj) && ChildObj)
			{
				FString ChildName, ChildKind;
				const TSharedPtr<FJsonObject>* ChildSource = nullptr;
				(*ChildObj)->TryGetStringField(TEXT("input_name"), ChildName);
				if ((*ChildObj)->TryGetObjectField(TEXT("source"), ChildSource) && ChildSource)
				{
					(*ChildSource)->TryGetStringField(TEXT("kind"), ChildKind);
				}
				AddInfo(FString::Printf(TEXT("[ModuleInputSourceTree Diagnostic] Child[%d]: name='%s', kind='%s'"), Idx, *ChildName, *ChildKind));
			}
		}
	}
	else
	{
		AddInfo(TEXT("[ModuleInputSourceTree Diagnostic] RangeChildren is null or not an array"));
	}
	// UE 5.8 V2 range also exposes its compiled Random Seed RI child.
	TestTrue(TEXT("Random Range reports all three authored child inputs"),
		RangeChildren && RangeChildren->Num() == 3);
	TSet<FString> RangeChildNames;
	if (RangeChildren)
	{
		for (const TSharedPtr<FJsonValue>& ChildValue : *RangeChildren)
		{
			const TSharedPtr<FJsonObject>* ChildObject = nullptr;
			const TSharedPtr<FJsonObject>* ChildSource = nullptr;
			if (!ChildValue.IsValid() || !ChildValue->TryGetObject(ChildObject) || !ChildObject
				|| !(*ChildObject)->TryGetObjectField(TEXT("source"), ChildSource) || !ChildSource)
			{
				AddError(TEXT("Random Range child lacks source metadata."));
				continue;
			}
			const FString Name = (*ChildObject)->GetStringField(TEXT("input_name"));
			TestFalse(TEXT("Random Range child names are unique"), RangeChildNames.Contains(Name));
			RangeChildNames.Add(Name);
			double ChildNumber = 0.0;
			TestTrue(TEXT("Random Range child has numeric readback"), (*ChildSource)->TryGetNumberField(TEXT("value"), ChildNumber));
			if (Name == TEXT("Module.Minimum") || Name == TEXT("Module.Maximum"))
			{
				TestEqual(TEXT("Range bound source is literal"), (*ChildSource)->GetStringField(TEXT("kind")), FString(TEXT("literal")));
				TestEqual(TEXT("Range bound authored value is preserved"), ChildNumber, Name == TEXT("Module.Minimum") ? 2.0 : 7.0);
			}
			else if (Name == TEXT("Module.Random Seed"))
			{
				TestEqual(TEXT("Random Seed source is rapid_iteration"), (*ChildSource)->GetStringField(TEXT("kind")), FString(TEXT("rapid_iteration")));
				TestEqual(TEXT("Random Seed remains default zero"), ChildNumber, 0.0);
			}
			else AddError(FString::Printf(TEXT("Unexpected Random Range child: %s"), *Name));
		}
	}
	for (const FString& RequiredName : { FString(TEXT("Module.Minimum")), FString(TEXT("Module.Maximum")), FString(TEXT("Module.Random Seed")) })
	{
		TestTrue(FString::Printf(TEXT("Random Range contains %s"), *RequiredName), RangeChildNames.Contains(RequiredName));
	}

	auto Literal = [](const double Value)
	{
		TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
		Source->SetStringField(TEXT("kind"), TEXT("literal"));
		Source->SetNumberField(TEXT("value"), Value);
		return Source;
	};
	auto Child = [](const FString& Name, const TSharedRef<FJsonObject>& Source)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("input_name"), Name);
		Entry->SetObjectField(TEXT("source"), Source);
		return MakeShared<FJsonValueObject>(Entry);
	};

	TSharedRef<FJsonObject> Inner = MakeShared<FJsonObject>();
	Inner->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
	Inner->SetStringField(
		TEXT("script_path"),
		TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
	Inner->SetArrayField(TEXT("inputs"), { Child(TEXT("Minimum"), Literal(1.0)), Child(TEXT("Maximum"), Literal(3.0)) });
	TSharedRef<FJsonObject> Outer = MakeShared<FJsonObject>();
	Outer->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
	Outer->SetStringField(
		TEXT("script_path"),
		TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
	Outer->SetArrayField(TEXT("inputs"), { Child(TEXT("Minimum"), Inner), Child(TEXT("Maximum"), Literal(9.0)) });
	TSharedRef<FJsonObject> NestedInput = Base();
	NestedInput->SetObjectField(TEXT("source"), Outer);
	Result.Reset();
	TestTrue(TEXT("Nested Dynamic Input tree compiles"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(NestedInput, Result));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}
	Reported = ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	Tree = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* OuterChildren = nullptr;
	bool bNestedReported = false;
	if (Reported.IsValid() && Reported->TryGetObjectField(TEXT("source_tree"), Tree) && Tree
		&& (*Tree)->TryGetArrayField(TEXT("inputs"), OuterChildren) && OuterChildren)
	{
		for (const TSharedPtr<FJsonValue>& ChildValue : *OuterChildren)
		{
			const TSharedPtr<FJsonObject>* ChildObject = nullptr;
			const TSharedPtr<FJsonObject>* ChildSource = nullptr;
			FString ChildKind;
			if (ChildValue.IsValid() && ChildValue->TryGetObject(ChildObject) && ChildObject
				&& (*ChildObject)->TryGetObjectField(TEXT("source"), ChildSource) && ChildSource
				&& (*ChildSource)->TryGetStringField(TEXT("kind"), ChildKind)
				&& ChildKind == TEXT("dynamic_input"))
			{
				bNestedReported = true;
			}
		}
	}
	TestTrue(TEXT("Inspector round-trips the nested Dynamic Input"), bNestedReported);

	TSharedRef<FJsonObject> AddParameter = MakeShared<FJsonObject>();
	AddParameter->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	AddParameter->SetStringField(TEXT("param_name"), TEXT("RateControl"));
	AddParameter->SetStringField(TEXT("param_type"), TEXT("float"));
	AddParameter->SetNumberField(TEXT("value"), 11.0);
	AddParameter->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("Linked-source fixture adds a user float"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(AddParameter, Result));
	TSharedRef<FJsonObject> LinkSource = MakeShared<FJsonObject>();
	LinkSource->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
	LinkSource->SetStringField(TEXT("parameter_name"), TEXT("User.RateControl"));
	TSharedRef<FJsonObject> LinkInput = Base();
	LinkInput->SetObjectField(TEXT("source"), LinkSource);
	Result.Reset();
	TestTrue(TEXT("Linked user parameter source compiles"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(LinkInput, Result));
	Reported = ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	Tree = nullptr;
	Kind.Reset();
	if (Reported.IsValid() && Reported->TryGetObjectField(TEXT("source_tree"), Tree) && Tree)
	{
		(*Tree)->TryGetStringField(TEXT("kind"), Kind);
	}
	TestEqual(TEXT("Inspector round-trips linked_parameter"), Kind, FString(TEXT("linked_parameter")));

	// Pin text serialization can round a fractional float. This is the same shape used for a
	// gameplay-radius multiplier such as Ribbon Width / ImpactRadius: the dynamic tree must not be
	// rejected merely because its literal child comes back a few float bits away from the request.
	TSharedRef<FJsonObject> PrecisionMultiply = MakeShared<FJsonObject>();
	PrecisionMultiply->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
	PrecisionMultiply->SetStringField(
		TEXT("script_path"),
		TEXT("/Niagara/DynamicInputs/Multiply/Multiply_Float.Multiply_Float"));
	PrecisionMultiply->SetArrayField(TEXT("inputs"), {
		Child(TEXT("A"), Literal(30.0 / 280.0)),
		Child(TEXT("B"), LinkSource) });
	TSharedRef<FJsonObject> PrecisionInput = Base();
	PrecisionInput->SetObjectField(TEXT("source"), PrecisionMultiply);
	Result.Reset();
	TestTrue(TEXT("Fractional Multiply literal survives pin-text round trip"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(PrecisionInput, Result));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}

	TSharedRef<FJsonObject> CurveDI = MakeShared<FJsonObject>();
	CurveDI->SetStringField(TEXT("kind"), TEXT("data_interface"));
	CurveDI->SetStringField(TEXT("interface"), TEXT("curve"));
	TSharedRef<FJsonObject> CurveProperties = MakeShared<FJsonObject>();
	CurveProperties->SetBoolField(TEXT("bUseLUT"), true);
	CurveDI->SetObjectField(TEXT("properties"), CurveProperties);
	TArray<TSharedPtr<FJsonValue>> CurveKeys;
	for (const TPair<double, double>& Pair : {
		TPair<double, double>(0.0, 0.6),
		TPair<double, double>(0.5, 1.4),
		TPair<double, double>(1.0, 2.0) })
	{
		TSharedRef<FJsonObject> Key = MakeShared<FJsonObject>();
		Key->SetNumberField(TEXT("time"), Pair.Key);
		Key->SetNumberField(TEXT("value"), Pair.Value);
		Key->SetStringField(TEXT("interp"), TEXT("cubic"));
		CurveKeys.Add(MakeShared<FJsonValueObject>(Key));
	}
	CurveDI->SetArrayField(TEXT("keys"), CurveKeys);
	TSharedRef<FJsonObject> FloatFromCurve = MakeShared<FJsonObject>();
	FloatFromCurve->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
	FloatFromCurve->SetStringField(
		TEXT("script_path"),
		TEXT("/Niagara/DynamicInputs/ValueFromCurve/FloatFromCurve.FloatFromCurve"));
	FloatFromCurve->SetArrayField(TEXT("inputs"), { Child(TEXT("Curve"), CurveDI) });
	TSharedRef<FJsonObject> CurveInput = Base();
	CurveInput->SetObjectField(TEXT("source"), FloatFromCurve);
	Result.Reset();
	TestTrue(TEXT("Allowlisted Curve Data Interface source compiles"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(CurveInput, Result));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}
	bool bCurveKeysApplied = false;
	for (TObjectIterator<UNiagaraNodeInput> It; It; ++It)
	{
		if (!*It || It->GetPackage() != Fixture.Package)
		{
			continue;
		}
		const UNiagaraDataInterfaceCurve* Curve = Cast<UNiagaraDataInterfaceCurve>(
			VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(**It));
		if (!Curve || Curve->Curve.GetNumKeys() != 3)
		{
			continue;
		}
		const TArray<FRichCurveKey>& Applied = Curve->Curve.GetConstRefOfKeys();
		bCurveKeysApplied = FMath::IsNearlyEqual(Applied[0].Value, 0.6f)
			&& FMath::IsNearlyEqual(Applied[1].Value, 1.4f)
			&& FMath::IsNearlyEqual(Applied[2].Value, 2.0f);
		if (bCurveKeysApplied)
		{
			break;
		}
	}
	TestTrue(TEXT("Curve Data Interface keys are applied"), bCurveKeysApplied);
	Reported = ReadInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName);
	Tree = nullptr;
	OuterChildren = nullptr;
	bool bDataInterfaceReported = false;
	if (Reported.IsValid() && Reported->TryGetObjectField(TEXT("source_tree"), Tree) && Tree
		&& (*Tree)->TryGetArrayField(TEXT("inputs"), OuterChildren) && OuterChildren)
	{
		for (const TSharedPtr<FJsonValue>& ChildValue : *OuterChildren)
		{
			const TSharedPtr<FJsonObject>* ChildObject = nullptr;
			const TSharedPtr<FJsonObject>* ChildSource = nullptr;
			FString ChildKind;
			if (ChildValue.IsValid() && ChildValue->TryGetObject(ChildObject) && ChildObject
				&& (*ChildObject)->TryGetObjectField(TEXT("source"), ChildSource) && ChildSource
				&& (*ChildSource)->TryGetStringField(TEXT("kind"), ChildKind)
				&& ChildKind == TEXT("data_interface"))
			{
				bDataInterfaceReported = true;
			}
		}
	}
	TestTrue(TEXT("Inspector round-trips the Curve Data Interface"), bDataInterfaceReported);

	TSharedRef<FJsonObject> DepthFive = Literal(1.0);
	for (int32 Depth = 0; Depth < 5; ++Depth)
	{
		TSharedRef<FJsonObject> Parent = MakeShared<FJsonObject>();
		Parent->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
		Parent->SetStringField(
			TEXT("script_path"),
			TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
		Parent->SetArrayField(TEXT("inputs"), { Child(TEXT("Minimum"), DepthFive) });
		DepthFive = Parent;
	}
	TSharedRef<FJsonObject> DepthFiveInput = Base();
	DepthFiveInput->SetObjectField(TEXT("source"), DepthFive);
	Result.Reset();
	TestTrue(TEXT("Depth five is now accepted (MaxDepth=10)"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(DepthFiveInput, Result));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}

	TSharedRef<FJsonObject> TooDeep = Literal(1.0);
	for (int32 Depth = 0; Depth < FVFXForgeNiagaraInputSourceOperations::MaxDepth + 1; ++Depth)
	{
		TSharedRef<FJsonObject> Parent = MakeShared<FJsonObject>();
		Parent->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
		Parent->SetStringField(
			TEXT("script_path"),
			TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
		Parent->SetArrayField(TEXT("inputs"), { Child(TEXT("Minimum"), TooDeep) });
		TooDeep = Parent;
	}
	TSharedRef<FJsonObject> DeepInput = Base();
	DeepInput->SetObjectField(TEXT("source"), TooDeep);
	Result.Reset();
	TestFalse(TEXT("Depth greater than MaxDepth (10) is refused before mutation"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(DeepInput, Result));
	TestEqual(TEXT("Depth refusal is an argument error"), ResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputStaticBoolSwitchTest,
	"VFXForge.Niagara.ModuleInputStaticBoolSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputStaticBoolSwitchTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the static-switch scratch Niagara System."));
		return false;
	}

	TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
	Add->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	Add->SetStringField(TEXT("emitter_name"), EmitterName);
	Add->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	Add->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Light/Light_Attributes.Light_Attributes"));
	Add->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Light Attributes fixture module is added"), FVFXForgeNiagaraStructureOperations::AddModule(Add, Result)))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}

	const FString Stage = TEXT("ParticleSpawn");
	const FString Module = TEXT("Light_Attributes");
	const FString Switch = TEXT("Radius");
	const TSharedPtr<FJsonObject> Before = ReadInput(Fixture.SystemObjectPath, Stage, Module, Switch);
	if (!Before.IsValid())
	{
		AddError(TEXT("Light Attributes did not expose its Radius static-switch row."));
		return false;
	}
	bool bStaticSwitch = false;
	bool bModuleInput = true;
	FString WriteType;
	Before->TryGetBoolField(TEXT("is_static_switch_input"), bStaticSwitch);
	Before->TryGetBoolField(TEXT("is_module_input"), bModuleInput);
	Before->TryGetStringField(TEXT("write_type"), WriteType);
	TestTrue(TEXT("Radius is reported as a real static-switch input"), bStaticSwitch);
	TestFalse(TEXT("Radius is not reported as an ordinary Module input"), bModuleInput);
	TestEqual(TEXT("Inspection advertises the exact static-switch row as bool-writable"), WriteType, FString(TEXT("bool")));

	auto Write = [&](const bool bValue)
	{
		Result.Reset();
		return FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
			MakeInput(
				Fixture.SystemObjectPath,
				Stage,
				Module,
				Switch,
				TEXT("bool"),
				MakeShared<FJsonValueBoolean>(bValue)),
			Result);
	};

	TestTrue(TEXT("Exact Radius static switch writes false -> true"), Write(true));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}
	bool bReadBack = false;
	TestTrue(TEXT("Inspection reads Radius=true"), ReadReportedBool(ReadInput(Fixture.SystemObjectPath, Stage, Module, Switch), bReadBack));
	TestTrue(TEXT("Inspection reports the applied true value"), bReadBack);

	TestTrue(TEXT("Exact Radius static switch writes true -> false"), Write(false));
	if (!ResultSucceeded(Result))
	{
		AddError(ResultErrorDetail(Result));
		return false;
	}
	TestTrue(TEXT("Inspection reads Radius=false"), ReadReportedBool(ReadInput(Fixture.SystemObjectPath, Stage, Module, Switch), bReadBack));
	TestFalse(TEXT("Inspection reports the applied false value"), bReadBack);

	Result.Reset();
	TestFalse(
		TEXT("An inexact static-switch name is rejected"),
		FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
			MakeInput(Fixture.SystemObjectPath, Stage, Module, TEXT("Radius Guess"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true)),
			Result));
	TestEqual(TEXT("Inexact-name rejection is structured"), ResultErrorCode(Result), FString(TEXT("INPUT_NOT_FOUND")));

	Result.Reset();
	TestFalse(
		TEXT("A stale stage target is rejected"),
		FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
			MakeInput(Fixture.SystemObjectPath, TEXT("ParticleUpdate"), Module, Switch, TEXT("bool"), MakeShared<FJsonValueBoolean>(true)),
			Result));
	TestEqual(TEXT("Stale-target rejection is structured"), ResultErrorCode(Result), FString(TEXT("MODULE_NOT_FOUND")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputRegistrationTest,
	"VFXForge.Niagara.ModuleInputRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset, so the
	// toolset has to outlive it.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* SetEntry = FindTool(Describe, SetInputTool);
	if (!SetEntry)
	{
		AddError(TEXT("set_niagara_module_input is not registered in the Niagara toolset."));
		return false;
	}

	// This tool writes an asset, so it keeps the knowledge gate. The read-only counterpart does not,
	// and the pair is only correct if that asymmetry holds.
	bool bGated = false;
	(*SetEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("The writer is knowledge gated"), bGated);
	for (const FString ToolName : {
		FString(TEXT("set_niagara_module_input_source")),
		FString(TEXT("set_niagara_module_input_random_range")) })
	{
		const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, ToolName);
		if (!Entry)
		{
			AddError(FString::Printf(TEXT("%s is not registered."), *ToolName));
			continue;
		}
		bool bSourceGated = false;
		(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bSourceGated);
		TestTrue(*FString::Printf(TEXT("%s is knowledge gated"), *ToolName), bSourceGated);
	}

	if (const TSharedPtr<FJsonObject>* ReadEntry = FindTool(Describe, ReadInputsTool))
	{
		bool bReadGated = true;
		(*ReadEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bReadGated);
		TestFalse(TEXT("The read-only counterpart stays ungated"), bReadGated);
	}
	else
	{
		AddError(TEXT("get_niagara_module_inputs is not registered, so the pair is incomplete."));
	}

	// The supported type list is what the description advertises, so a type added to the codec without
	// being reachable from the schema would be a lie in the manifest.
	const TArray<FString>& Types = FVFXForgeNiagaraModuleInputOperations::GetSupportedInputTypes();
	TestTrue(TEXT("At least the scalar types are writable"), Types.Contains(TEXT("float")));
	TestTrue(TEXT("Colour is writable"), Types.Contains(TEXT("color")));
	TestTrue(TEXT("Enum selectors are writable by entry name"), Types.Contains(TEXT("enum")));

	FString Description;
	(*SetEntry)->TryGetStringField(TEXT("description"), Description);
	for (const FString& Type : Types)
	{
		TestTrue(
			FString::Printf(TEXT("The description advertises the writable type %s"), *Type),
			Description.Contains(Type));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraChildLiteralWriteTest,
	"VFXForge.Niagara.ModuleInput.SetChildLiteral",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraChildLiteralWriteTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The disposable fixture could not be initialized."));
		return false;
	}

	UNiagaraScript* StageScript = nullptr;
	FString EmitterUniqueName;
	for (const FNiagaraEmitterHandle& Handle : Fixture.System->GetEmitterHandles())
	{
		if (Handle.GetName() == TEXT("Writable"))
		{
			StageScript = Handle.GetInstance().GetEmitterData()->GetScript(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
			EmitterUniqueName = Handle.GetInstance().Emitter->GetUniqueEmitterName();
			break;
		}
	}
	if (!TestTrue(TEXT("Found StageScript"), StageScript != nullptr)) return false;

	UNiagaraScriptSource* ScriptSource = Cast<UNiagaraScriptSource>(StageScript->GetSource(FGuid()));
	UNiagaraGraph* Graph = ScriptSource ? ScriptSource->NodeGraph : nullptr;
	if (!TestTrue(TEXT("Found Graph"), Graph != nullptr)) return false;

	UNiagaraNodeFunctionCall* SpawnRateNode = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (UNiagaraNodeFunctionCall* FuncNode = Cast<UNiagaraNodeFunctionCall>(Node))
		{
			if (FuncNode->GetFunctionName() == TEXT("SpawnRate"))
			{
				SpawnRateNode = FuncNode;
				break;
			}
		}
	}
	if (!TestTrue(TEXT("Found SpawnRateNode"), SpawnRateNode != nullptr)) return false;

	UNiagaraScript* RandomRangeScript = Cast<UNiagaraScript>(StaticLoadObject(
		UNiagaraScript::StaticClass(), nullptr,
		TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat")));
	if (!TestTrue(TEXT("Loaded RandomRangeScript"), RandomRangeScript != nullptr)) return false;

	const FNiagaraParameterHandle ParentAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.SpawnRate"), TEXT("SpawnRate"));
	UEdGraphPin& ParentOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
		*SpawnRateNode, ParentAlias, FNiagaraTypeDefinition::GetFloatDef(), FGuid(), FGuid());

	UNiagaraNodeFunctionCall* DynamicInputNode = nullptr;
	FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(ParentOverridePin, RandomRangeScript, DynamicInputNode);
	if (!TestTrue(TEXT("DynamicInputNode created"), DynamicInputNode != nullptr)) return false;

	const FGuid DynamicNodeGuid = DynamicInputNode->NodeGuid;
	const FName DynamicFunctionName = FName(*DynamicInputNode->GetFunctionName());
	const FNiagaraTypeDefinition FloatDef = FNiagaraTypeDefinition::GetFloatDef();

	const FNiagaraParameterHandle MinAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.Minimum"), DynamicFunctionName);
	FNiagaraVariable RI_Min = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(FloatDef, MinAlias.GetParameterHandleString()),
		*EmitterUniqueName,
		ENiagaraScriptUsage::EmitterUpdateScript);
	RI_Min.SetValue(2.0f);
	StageScript->RapidIterationParameters.AddParameter(RI_Min);
	StageScript->RapidIterationParameters.SetParameterData(RI_Min.GetData(), RI_Min);

	const FNiagaraParameterHandle MaxAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.Maximum"), DynamicFunctionName);
	FNiagaraVariable RI_Max = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(FloatDef, MaxAlias.GetParameterHandleString()),
		*EmitterUniqueName,
		ENiagaraScriptUsage::EmitterUpdateScript);
	RI_Max.SetValue(3.0f);
	StageScript->RapidIterationParameters.AddParameter(RI_Max);
	StageScript->RapidIterationParameters.SetParameterData(RI_Max.GetData(), RI_Max);
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	const FString DynamicScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat");

	auto MakeChildRequest = [&](const FString& ChildName, const TSharedPtr<FJsonValue>& Val) -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		Req->SetStringField(TEXT("emitter_name"), EmitterName);
		Req->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		Req->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
		Req->SetStringField(TEXT("parent_input_name"), TEXT("Module.SpawnRate"));
		Req->SetStringField(TEXT("child_input_name"), ChildName);
		Req->SetStringField(TEXT("expected_dynamic_script"), DynamicScriptPath);
		Req->SetStringField(TEXT("expected_dynamic_function_name"), DynamicInputNode->GetFunctionName());
		Req->SetStringField(TEXT("input_type"), TEXT("float"));
		Req->SetField(TEXT("value"), Val);
		Req->SetBoolField(TEXT("save_asset"), false);
		Req->SetBoolField(TEXT("dry_run"), false);
		return Req;
	};

	// 1. Identity Rejection (Wrong function name / Wrong script path)
	{
		TSharedRef<FJsonObject> BadReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(1.0));
		BadReq->SetStringField(TEXT("expected_dynamic_function_name"), TEXT("WrongDynamicFunction"));
		TSharedPtr<FJsonObject> BadRes;
		TestFalse(TEXT("Wrong function name is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(BadReq, BadRes));
		TestEqual(TEXT("Error code is DYNAMIC_IDENTITY_MISMATCH"), ResultErrorCode(BadRes), FString(TEXT("DYNAMIC_IDENTITY_MISMATCH")));

		BadReq->SetStringField(TEXT("expected_dynamic_function_name"), DynamicInputNode->GetFunctionName());
		BadReq->SetStringField(TEXT("expected_dynamic_script"), TEXT("/Niagara/DynamicInputs/WrongPath"));
		TestFalse(TEXT("Wrong script path is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(BadReq, BadRes));
		TestEqual(TEXT("Error code is DYNAMIC_IDENTITY_MISMATCH"), ResultErrorCode(BadRes), FString(TEXT("DYNAMIC_IDENTITY_MISMATCH")));
	}

	// 2. Default Rejection (Targeting a child input with no existing RI parameter)
	{
		StageScript->RapidIterationParameters.RemoveParameter(RI_Min);
		TSharedRef<FJsonObject> DefReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(0.0));
		TSharedPtr<FJsonObject> DefRes;
		TestFalse(TEXT("script_default child input is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(DefReq, DefRes));
		TestEqual(TEXT("Error code is RAPID_ITERATION_NOT_FOUND"), ResultErrorCode(DefRes), FString(TEXT("RAPID_ITERATION_NOT_FOUND")));
		StageScript->RapidIterationParameters.SetParameterData(RI_Min.GetData(), RI_Min, true);
	}

	// 3. Malformed Value / Type Mismatch / NaN
	{
		TSharedRef<FJsonObject> TypeMismatchReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueBoolean>(true));
		TypeMismatchReq->SetStringField(TEXT("input_type"), TEXT("bool"));
		TSharedPtr<FJsonObject> TypeRes;
		TestFalse(TEXT("Type mismatch is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(TypeMismatchReq, TypeRes));
		TestEqual(TEXT("Error code is INPUT_TYPE_MISMATCH"), ResultErrorCode(TypeRes), FString(TEXT("INPUT_TYPE_MISMATCH")));

		TSharedRef<FJsonObject> NanReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(std::numeric_limits<double>::quiet_NaN()));
		TSharedPtr<FJsonObject> NanRes;
		TestFalse(TEXT("NaN is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(NanReq, NanRes));
		TestEqual(TEXT("Error code is INVALID_ARGUMENT"), ResultErrorCode(NanRes), FString(TEXT("INVALID_ARGUMENT")));
	}

	// 4. Success Path - Changed Min 1.0 while preserving Sibling Max 3.0 & Node GUID
	{
		TSharedRef<FJsonObject> SuccessReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(1.0));
		TSharedPtr<FJsonObject> SuccessRes;
		if (!TestTrue(TEXT("SetModuleChildLiteral succeeds"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(SuccessReq, SuccessRes)))
		{
			AddError(SuccessRes.IsValid() ? SuccessRes->GetStringField(TEXT("error_message")) : TEXT("Missing result"));
			TArray<FNiagaraVariable> Inputs;
			TSet<FNiagaraVariable> Hidden;
			FCompileConstantResolver Resolver(Fixture.System, ENiagaraScriptUsage::EmitterUpdateScript);
			FNiagaraStackGraphUtilities::GetStackFunctionInputs(*SpawnRateNode, Inputs, Hidden, Resolver,
				FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs, true);
			for (const FNiagaraVariable& Input : Inputs) AddInfo(Input.GetName().ToString());
			return false;
		}
		TestTrue(TEXT("Success field is true"), SuccessRes.IsValid() && SuccessRes->GetBoolField(TEXT("success")));
		TestEqual(TEXT("Compile status is compiled"), SuccessRes->GetStringField(TEXT("compile_status")), FString(TEXT("compiled")));

		const float* NewMinData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("New Min data exists"), NewMinData != nullptr);
		if (NewMinData)
		{
			TestEqual(TEXT("Minimum changed to 1.0"), *NewMinData, 1.0f);
		}

		const float* MaxData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Max));
		TestTrue(TEXT("Sibling Max data exists"), MaxData != nullptr);
		if (MaxData)
		{
			TestEqual(TEXT("Maximum preserved at 3.0"), *MaxData, 3.0f);
		}

		TestEqual(TEXT("Dynamic node GUID preserved"), DynamicInputNode->NodeGuid, DynamicNodeGuid);

		// 4a. Source reader roundtrip verification via get_niagara_module_inputs
		TSharedPtr<FJsonObject> ReaderReported = ReadInput(Fixture.SystemObjectPath, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("Module.SpawnRate"));
		const TSharedPtr<FJsonObject>* TreeObj = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* ChildList = nullptr;
		bool bFoundMinInReader = false;
		if (ReaderReported.IsValid() && ReaderReported->TryGetObjectField(TEXT("source_tree"), TreeObj) && TreeObj
			&& (*TreeObj)->TryGetArrayField(TEXT("inputs"), ChildList) && ChildList)
		{
			for (const TSharedPtr<FJsonValue>& CVal : *ChildList)
			{
				const TSharedPtr<FJsonObject>* CObj = nullptr;
				if (CVal.IsValid() && CVal->TryGetObject(CObj) && CObj)
				{
					FString CName;
					(*CObj)->TryGetStringField(TEXT("input_name"), CName);
					if (CName == TEXT("Minimum") || CName == TEXT("Module.Minimum"))
					{
						const TSharedPtr<FJsonObject>* CSrc = nullptr;
						if ((*CObj)->TryGetObjectField(TEXT("source"), CSrc) && CSrc)
						{
							FString SourceKind;
							(*CSrc)->TryGetStringField(TEXT("kind"), SourceKind);
							TestEqual(TEXT("Reader Minimum source is rapid_iteration"), SourceKind, FString(TEXT("rapid_iteration")));
							double ReadBackVal = 0.0;
							if ((*CSrc)->TryGetNumberField(TEXT("value"), ReadBackVal))
							{
								TestEqual(TEXT("Reader roundtrip reports Minimum == 1.0"), ReadBackVal, 1.0);
								bFoundMinInReader = true;
							}
						}
					}
				}
			}
		}
		TestTrue(TEXT("Reader roundtrip found mutated Minimum child"), bFoundMinInReader);

		// 4b. Surviving mirror byte equality (do not require pruned keys)
		if (Fixture.System)
		{
			for (UNiagaraScript* SysScript : { Fixture.System->GetSystemSpawnScript(), Fixture.System->GetSystemUpdateScript() })
			{
				if (SysScript)
				{
					if (const float* SurvivingSysData = reinterpret_cast<const float*>(SysScript->RapidIterationParameters.GetParameterData(RI_Min)))
					{
						TestEqual(TEXT("Surviving system script mirror matches 1.0"), *SurvivingSysData, 1.0f);
					}
				}
			}
		}

		// 4c. Zero value success path
		TSharedRef<FJsonObject> ZeroReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(0.0));
		TSharedPtr<FJsonObject> ZeroRes;
		TestTrue(TEXT("Setting child literal to 0.0 succeeds"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(ZeroReq, ZeroRes));
		const float* ZeroMinData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("Zero Min data exists"), ZeroMinData != nullptr);
		if (ZeroMinData)
		{
			TestEqual(TEXT("Minimum changed to 0.0"), *ZeroMinData, 0.0f);
		}

		// Restore to 1.0 for subsequent tests
		TSharedRef<FJsonObject> RestoreReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(1.0));
		TSharedPtr<FJsonObject> RestoreRes;
		if (!TestTrue(TEXT("Restoring Minimum to 1.0 succeeds"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(RestoreReq, RestoreRes))) return false;
	}

	// 5. Child Override Rejection (If child has a MapSet override pin)
	{
		UEdGraphPin& ChildOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*DynamicInputNode, MinAlias, FloatDef, FGuid(), FGuid());
		ChildOverridePin.DefaultValue = TEXT("42.0");

		TSharedRef<FJsonObject> OverrideReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(5.0));
		TSharedPtr<FJsonObject> OverrideRes;
		TestFalse(TEXT("Child with MapSet override is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(OverrideReq, OverrideRes));
		TestEqual(TEXT("Error code is CHILD_HAS_OVERRIDE"), ResultErrorCode(OverrideRes), FString(TEXT("CHILD_HAS_OVERRIDE")));

		// Remove only the test override pin, preserving the MapSet node to avoid severing parameter-map chain
		ChildOverridePin.GetOwningNode()->RemovePin(&ChildOverridePin);
	}

	// 6. Rollback, Clean/Dirty Preservation, and Absent Synchronized Key with compile=false
	{
		struct FScopedFailureReset
		{
			~FScopedFailureReset()
			{
				FVFXForgeNiagaraInputSourceOperations::bInjectFailurePostStoreMutation = false;
			}
		} FailureResetGuard;

		// 6a. Clean package preserved on rollback
		Fixture.Package->SetDirtyFlag(false);
		FVFXForgeNiagaraInputSourceOperations::bInjectFailurePostStoreMutation = true;

		TSharedRef<FJsonObject> FailReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(99.0));
		TSharedPtr<FJsonObject> FailRes;
		TestFalse(TEXT("Injected failure causes tool to report failure"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(FailReq, FailRes));
		TestTrue(TEXT("Rollback succeeded flag is true"), FailRes.IsValid() && FailRes->GetBoolField(TEXT("rollback_succeeded")));
		TestFalse(TEXT("Package dirty state remained clean after rollback"), Fixture.Package->IsDirty());

		const float* RestoredMinData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("Restored Min data exists"), RestoredMinData != nullptr);
		if (RestoredMinData)
		{
			TestEqual(TEXT("Minimum restored to 1.0 after rollback"), *RestoredMinData, 1.0f);
		}

		// 6b. Dirty package preserved on rollback
		Fixture.Package->SetDirtyFlag(true);
		TestFalse(TEXT("Dirty-package injected failure is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(FailReq, FailRes));
		TestTrue(TEXT("Dirty-package rollback succeeded"), FailRes.IsValid() && FailRes->GetBoolField(TEXT("rollback_succeeded")));
		TestTrue(TEXT("Rollback preserves an initially dirty package"), Fixture.Package->IsDirty());
		const float* DirtyRestoredMin = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("Dirty-package rollback restores Minimum bytes"), DirtyRestoredMin != nullptr && *DirtyRestoredMin == 1.0f);

		// 6c. Targeted rollback for originally absent synchronized key with compile=false
		UNiagaraScript* SystemSpawnScript = Fixture.System ? Fixture.System->GetSystemSpawnScript() : nullptr;
		TestTrue(TEXT("Absent-key rollback fixture has a system spawn script"), SystemSpawnScript != nullptr);
		if (SystemSpawnScript)
		{
			SystemSpawnScript->RapidIterationParameters.RemoveParameter(RI_Min);
			TestTrue(TEXT("Key absent before test"), SystemSpawnScript->RapidIterationParameters.GetParameterData(RI_Min) == nullptr);

			TSharedRef<FJsonObject> NoCompileFailReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(88.0));
			NoCompileFailReq->SetBoolField(TEXT("compile"), false);

			TSharedPtr<FJsonObject> NoCompileFailRes;
			TestFalse(TEXT("Injected failure with compile=false fails"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(NoCompileFailReq, NoCompileFailRes));
			TestTrue(TEXT("Rollback succeeded with compile=false"), NoCompileFailRes.IsValid() && NoCompileFailRes->GetBoolField(TEXT("rollback_succeeded")));

			// Assert originally absent key was removed upon rollback
			TestTrue(TEXT("Originally absent synchronized key was removed from mirror store"),
				SystemSpawnScript->RapidIterationParameters.GetParameterData(RI_Min) == nullptr);

			// Assert primary store restored its bytes
			const float* SurvivingPrimary = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
			TestTrue(TEXT("Primary store retained 1.0 after compile=false rollback"), SurvivingPrimary != nullptr && *SurvivingPrimary == 1.0f);
		}
	}

	// 7. Dry-Run Mode
	{
		TSharedRef<FJsonObject> DryReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(77.0));
		DryReq->SetBoolField(TEXT("dry_run"), true);
		TSharedPtr<FJsonObject> DryRes;
		TestTrue(TEXT("Dry-run succeeds"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(DryReq, DryRes));
		TestTrue(TEXT("Dry-run flag is reported"), DryRes.IsValid() && DryRes->GetBoolField(TEXT("dry_run")));
		TestEqual(TEXT("Dry-run compile status is not_requested"), DryRes->GetStringField(TEXT("compile_status")), FString(TEXT("not_requested")));

		const float* UnchangedMinData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		if (UnchangedMinData)
		{
			TestEqual(TEXT("Minimum remains 1.0 after dry run"), *UnchangedMinData, 1.0f);
		}
	}

	// 7a. Omitting dry_run must retain the safe, validation-only default.
	{
		Fixture.Package->SetDirtyFlag(false);
		const bool bCompileOutstandingBefore = Fixture.System->HasOutstandingCompilationRequests();
		TSharedRef<FJsonObject> DefaultDryReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(77.0));
		DefaultDryReq->RemoveField(TEXT("dry_run"));
		TSharedPtr<FJsonObject> DefaultDryRes;
		if (!TestTrue(TEXT("Omitted dry_run validates successfully"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(DefaultDryReq, DefaultDryRes))) return false;
		TestTrue(TEXT("Omitted dry_run reports success"), ResultSucceeded(DefaultDryRes));
		TestTrue(TEXT("Omitted dry_run defaults to true"), DefaultDryRes.IsValid() && DefaultDryRes->GetBoolField(TEXT("dry_run")));
		TestEqual(TEXT("Omitted dry_run does not request compile"), DefaultDryRes->GetStringField(TEXT("compile_status")), FString(TEXT("not_requested")));
		const float* DefaultDryMin = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		const float* DefaultDryMax = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Max));
		TestTrue(TEXT("Omitted dry_run preserves Minimum bytes"), DefaultDryMin != nullptr && *DefaultDryMin == 1.0f);
		TestTrue(TEXT("Omitted dry_run preserves sibling Maximum bytes"), DefaultDryMax != nullptr && *DefaultDryMax == 3.0f);
		TestFalse(TEXT("Omitted dry_run leaves clean package clean"), Fixture.Package->IsDirty());
		TestEqual(TEXT("Omitted dry_run preserves dynamic node GUID"), DynamicInputNode->NodeGuid, DynamicNodeGuid);
		TestEqual(TEXT("Omitted dry_run preserves compile-outstanding state"), Fixture.System->HasOutstandingCompilationRequests(), bCompileOutstandingBefore);
	}

	// 8. Fractional Integer Rejection with RandomRangeInt Typed Fixture
	{
		UNiagaraScript* RandomRangeIntScript = Cast<UNiagaraScript>(StaticLoadObject(
			UNiagaraScript::StaticClass(), nullptr,
			TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeInt.RandomRangeInt")));
		if (TestTrue(TEXT("Loaded RandomRangeIntScript"), RandomRangeIntScript != nullptr))
		{
			const FNiagaraParameterHandle GroupAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
				TEXT("Module.SpawnGroup"), TEXT("SpawnRate"));
			UEdGraphPin& GroupOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
				*SpawnRateNode, GroupAlias, FNiagaraTypeDefinition::GetIntDef(), FGuid(), FGuid());

			UNiagaraNodeFunctionCall* IntDynamicNode = nullptr;
			FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(GroupOverridePin, RandomRangeIntScript, IntDynamicNode);
			if (TestTrue(TEXT("IntDynamicNode created"), IntDynamicNode != nullptr))
			{
				const FName IntDynamicFuncName = FName(*IntDynamicNode->GetFunctionName());
				const FNiagaraParameterHandle IntMinAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
					TEXT("Module.Minimum"), IntDynamicFuncName);
				FNiagaraVariable RI_IntMin = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
					FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), IntMinAlias.GetParameterHandleString()),
					*EmitterUniqueName,
					ENiagaraScriptUsage::EmitterUpdateScript);
				int32 InitialIntMin = 2;
				RI_IntMin.SetData(reinterpret_cast<const uint8*>(&InitialIntMin));
				StageScript->RapidIterationParameters.AddParameter(RI_IntMin);
				StageScript->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&InitialIntMin), RI_IntMin);

				// Attempt to pass fractional integer value (1.5)
				TSharedRef<FJsonObject> FracReq = MakeShared<FJsonObject>();
				FracReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
				FracReq->SetStringField(TEXT("emitter_name"), EmitterName);
				FracReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
				FracReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
				FracReq->SetStringField(TEXT("parent_input_name"), TEXT("Module.SpawnGroup"));
				FracReq->SetStringField(TEXT("child_input_name"), TEXT("Module.Minimum"));
				FracReq->SetStringField(TEXT("expected_dynamic_script"), TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeInt.RandomRangeInt"));
				FracReq->SetStringField(TEXT("expected_dynamic_function_name"), IntDynamicNode->GetFunctionName());
				FracReq->SetStringField(TEXT("input_type"), TEXT("int"));
				FracReq->SetNumberField(TEXT("value"), 1.5);
				FracReq->SetBoolField(TEXT("save_asset"), false);
				FracReq->SetBoolField(TEXT("dry_run"), false);

				TSharedPtr<FJsonObject> FracRes;
				TestFalse(TEXT("Fractional integer 1.5 is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(FracReq, FracRes));
				TestEqual(TEXT("Error code is INVALID_ARGUMENT for fractional integer"), ResultErrorCode(FracRes), FString(TEXT("INVALID_ARGUMENT")));

				// Verify store bytes remain untouched at 2
				const int32* StoredIntMin = reinterpret_cast<const int32*>(StageScript->RapidIterationParameters.GetParameterData(RI_IntMin));
				TestTrue(TEXT("RI_IntMin still exists"), StoredIntMin != nullptr);
				if (StoredIntMin)
				{
					TestEqual(TEXT("RI_IntMin remained untouched at 2"), *StoredIntMin, 2);
				}
			}
		}
	}

	// 9. Malformed Flags & Save-Without-Compile Upfront Rejection
	{
		// 9a. save_asset=true with compile=false rejected upfront
		TSharedRef<FJsonObject> BadSaveReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(50.0));
		BadSaveReq->SetBoolField(TEXT("save_asset"), true);
		BadSaveReq->SetBoolField(TEXT("compile"), false);

		TSharedPtr<FJsonObject> BadSaveRes;
		TestFalse(TEXT("Save without compile is rejected upfront"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(BadSaveReq, BadSaveRes));
		TestEqual(TEXT("Error code is INVALID_ARGUMENT"), ResultErrorCode(BadSaveRes), FString(TEXT("INVALID_ARGUMENT")));

		// Verify store bytes remain untouched at 1.0
		const float* UnmodifiedMinData = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("Min data still exists"), UnmodifiedMinData != nullptr);
		if (UnmodifiedMinData)
		{
			TestEqual(TEXT("Minimum remained untouched at 1.0"), *UnmodifiedMinData, 1.0f);
		}

		// 9b. Malformed non-boolean flag rejected upfront
		TSharedRef<FJsonObject> MalformedFlagReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(50.0));
		MalformedFlagReq->SetStringField(TEXT("dry_run"), TEXT("not_a_bool"));

		TSharedPtr<FJsonObject> MalformedFlagRes;
		TestFalse(TEXT("Malformed dry_run flag is rejected"), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(MalformedFlagReq, MalformedFlagRes));
		TestEqual(TEXT("Error code is INVALID_ARGUMENT"), ResultErrorCode(MalformedFlagRes), FString(TEXT("INVALID_ARGUMENT")));
		const float* AfterMalformedFlag = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
		TestTrue(TEXT("Malformed flag leaves Minimum bytes unchanged"), AfterMalformedFlag != nullptr && *AfterMalformedFlag == 1.0f);
		for (const FString& FlagName : { FString(TEXT("dry_run")), FString(TEXT("compile")), FString(TEXT("save_asset")) })
		{
			for (const TSharedPtr<FJsonValue>& BadFlag : { TSharedPtr<FJsonValue>(MakeShared<FJsonValueString>(TEXT("false"))), TSharedPtr<FJsonValue>(MakeShared<FJsonValueNumber>(0.0)), TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>()) })
			{
				TSharedRef<FJsonObject> InvalidControlReq = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(50.0));
				InvalidControlReq->SetField(FlagName, BadFlag);
				TSharedPtr<FJsonObject> InvalidControlRes;
				TestFalse(FString::Printf(TEXT("Non-boolean %s is rejected"), *FlagName), FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(InvalidControlReq, InvalidControlRes));
				TestEqual(TEXT("Non-boolean control returns INVALID_ARGUMENT"), ResultErrorCode(InvalidControlRes), FString(TEXT("INVALID_ARGUMENT")));
				const float* AfterInvalidControl = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(RI_Min));
				TestTrue(TEXT("Non-boolean control leaves Minimum bytes unchanged"), AfterInvalidControl != nullptr && *AfterInvalidControl == 1.0f);
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraChildLiteralViewModelTest,
	"VFXForge.Niagara.ModuleInput.ChildLiteralViewModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraChildLiteralViewModelTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The disposable fixture could not be initialized."));
		return false;
	}

	UNiagaraScript* StageScript = nullptr;
	FString EmitterUniqueName;
	for (const FNiagaraEmitterHandle& Handle : Fixture.System->GetEmitterHandles())
	{
		if (Handle.GetName() == TEXT("Writable"))
		{
			StageScript = Handle.GetInstance().GetEmitterData()->GetScript(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
			EmitterUniqueName = Handle.GetInstance().Emitter->GetUniqueEmitterName();
			break;
		}
	}
	if (!TestTrue(TEXT("Found StageScript"), StageScript != nullptr)) return false;

	UNiagaraScriptSource* ScriptSource = Cast<UNiagaraScriptSource>(StageScript->GetSource(FGuid()));
	UNiagaraGraph* Graph = ScriptSource ? ScriptSource->NodeGraph : nullptr;
	if (!TestTrue(TEXT("Found Graph"), Graph != nullptr)) return false;

	UNiagaraNodeFunctionCall* SpawnRateNode = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (UNiagaraNodeFunctionCall* FuncNode = Cast<UNiagaraNodeFunctionCall>(Node))
		{
			if (FuncNode->GetFunctionName() == TEXT("SpawnRate"))
			{
				SpawnRateNode = FuncNode;
				break;
			}
		}
	}
	if (!TestTrue(TEXT("Found SpawnRateNode"), SpawnRateNode != nullptr)) return false;

	UNiagaraScript* RandomRangeScript = LoadObject<UNiagaraScript>(
		nullptr,
		TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
	if (!TestTrue(TEXT("Loaded RandomRangeFloat script"), RandomRangeScript != nullptr)) return false;

	const FNiagaraParameterHandle ParentAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.SpawnRate"), TEXT("SpawnRate"));
	UEdGraphPin& ParentOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
		*SpawnRateNode, ParentAlias, FNiagaraTypeDefinition::GetFloatDef(), FGuid(), FGuid());

	UNiagaraNodeFunctionCall* DynamicInputNode = nullptr;
	FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(ParentOverridePin, RandomRangeScript, DynamicInputNode);
	if (!TestTrue(TEXT("DynamicInputNode created"), DynamicInputNode != nullptr)) return false;

	const FGuid DynamicNodeGuid = DynamicInputNode->NodeGuid;
	const FName DynamicFunctionName = FName(*DynamicInputNode->GetFunctionName());
	const FNiagaraTypeDefinition FloatDef = FNiagaraTypeDefinition::GetFloatDef();

	const FNiagaraParameterHandle MinAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.Minimum"), DynamicFunctionName);
	FNiagaraVariable RI_Min = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(FloatDef, MinAlias.GetParameterHandleString()),
		*EmitterUniqueName,
		ENiagaraScriptUsage::EmitterUpdateScript);
	RI_Min.SetValue(2.0f);
	StageScript->RapidIterationParameters.AddParameter(RI_Min);
	StageScript->RapidIterationParameters.SetParameterData(RI_Min.GetData(), RI_Min);

	const FNiagaraParameterHandle MaxAlias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		TEXT("Module.Maximum"), DynamicFunctionName);
	FNiagaraVariable RI_Max = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(FloatDef, MaxAlias.GetParameterHandleString()),
		*EmitterUniqueName,
		ENiagaraScriptUsage::EmitterUpdateScript);
	RI_Max.SetValue(3.0f);
	StageScript->RapidIterationParameters.AddParameter(RI_Max);
	StageScript->RapidIterationParameters.SetParameterData(RI_Max.GetData(), RI_Max);
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	// Instantiate data-only SystemViewModel on the disposable fixture.
	// We retain shared ownership and rely on its exported virtual destructor (~FNiagaraSystemViewModel)
	// to call internal Cleanup() cleanly before the temporary Fixture is destroyed.
	TSharedPtr<FNiagaraSystemViewModel> SystemViewModel = MakeShared<FNiagaraSystemViewModel>();
	struct FScopedSystemViewModelReset
	{
		TSharedPtr<FNiagaraSystemViewModel>& VM;
		~FScopedSystemViewModelReset()
		{
			if (VM.IsValid())
			{
				VM.Reset();
			}
		}
	} ScopedReset{ SystemViewModel };

	FNiagaraSystemViewModelOptions ViewModelOptions;
	ViewModelOptions.MessageLogGuid = FGuid::NewGuid();
	ViewModelOptions.bIsForDataProcessingOnly = true;
	ViewModelOptions.bCanAutoCompile = false;
	ViewModelOptions.bCanSimulate = false;
	SystemViewModel->Initialize(*Fixture.System, ViewModelOptions);

	TSharedPtr<FNiagaraEmitterHandleViewModel> EmitterHandleVM;
	for (const TSharedRef<FNiagaraEmitterHandleViewModel>& HandleVM : SystemViewModel->GetEmitterHandleViewModels())
	{
		if (HandleVM->GetName() == TEXT("Writable"))
		{
			EmitterHandleVM = HandleVM;
			break;
		}
	}
	if (!TestTrue(TEXT("Found EmitterHandleViewModel for Writable"), EmitterHandleVM.IsValid()))
	{
		return false;
	}

	UNiagaraStackViewModel* StackViewModel = EmitterHandleVM->GetEmitterStackViewModel();
	if (!TestTrue(TEXT("EmitterStackViewModel exists in data-only mode"), StackViewModel != nullptr))
	{
		return false;
	}

	UNiagaraStackEntry* RootEntry = StackViewModel->GetRootEntry();
	if (!TestTrue(TEXT("Stack RootEntry exists in data-only mode"), RootEntry != nullptr))
	{
		return false;
	}

	// Traverse stack entries to locate exact child inputs by DynamicNodeGuid and parameter handle
	TArray<UNiagaraStackFunctionInput*> AllStackInputs;
	RootEntry->GetUnfilteredChildrenOfType<UNiagaraStackFunctionInput>(AllStackInputs, /*bRecursive=*/true);

	UNiagaraStackFunctionInput* MinInput = nullptr;
	UNiagaraStackFunctionInput* MaxInput = nullptr;
	for (UNiagaraStackFunctionInput* Input : AllStackInputs)
	{
		if (!Input) continue;
		const UNiagaraNodeFunctionCall* FnNode = Input->GetInputFunctionCallNodePtr();
		if (FnNode && FnNode->NodeGuid == DynamicNodeGuid && FnNode->GetFunctionName() == DynamicInputNode->GetFunctionName()
			&& FnNode->FunctionScript == RandomRangeScript && Input->GetInputType() == FloatDef)
		{
			const FString HandleName = Input->GetInputParameterHandle().GetName().ToString();
			if (HandleName == TEXT("Module.Minimum") || HandleName == TEXT("Minimum"))
			{
				MinInput = Input;
			}
			else if (HandleName == TEXT("Module.Maximum") || HandleName == TEXT("Maximum"))
			{
				MaxInput = Input;
			}
		}
	}

	if (!TestTrue(TEXT("Found exact MinInput stack entry for dynamic input"), MinInput != nullptr)) return false;
	if (!TestTrue(TEXT("Found exact MaxInput stack entry for dynamic input"), MaxInput != nullptr)) return false;

	// Initial LocalValueStruct readback comparison
	TSharedPtr<const FStructOnScope> MinStructBefore = MinInput->GetLocalValueStruct();
	TSharedPtr<const FStructOnScope> MaxStructBefore = MaxInput->GetLocalValueStruct();
	if (!TestTrue(TEXT("MinInput has valid LocalValueStruct before write"), MinStructBefore.IsValid() && MinStructBefore->GetStructMemory() != nullptr)) return false;
	if (!TestTrue(TEXT("MaxInput has valid LocalValueStruct before write"), MaxStructBefore.IsValid() && MaxStructBefore->GetStructMemory() != nullptr)) return false;

	const float MinValBefore = *reinterpret_cast<const float*>(MinStructBefore->GetStructMemory());
	const float MaxValBefore = *reinterpret_cast<const float*>(MaxStructBefore->GetStructMemory());
	TestEqual(TEXT("MinInput initial value matches fixture 2.0"), MinValBefore, 2.0f);
	TestEqual(TEXT("MaxInput initial value matches fixture 3.0"), MaxValBefore, 3.0f);

	const FString DynamicScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat");
	auto MakeChildRequest = [&](const FString& ChildName, const TSharedPtr<FJsonValue>& Val) -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		Req->SetStringField(TEXT("emitter_name"), EmitterName);
		Req->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		Req->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
		Req->SetStringField(TEXT("parent_input_name"), TEXT("Module.SpawnRate"));
		Req->SetStringField(TEXT("child_input_name"), ChildName);
		Req->SetStringField(TEXT("expected_dynamic_script"), DynamicScriptPath);
		Req->SetStringField(TEXT("expected_dynamic_function_name"), DynamicInputNode->GetFunctionName());
		Req->SetStringField(TEXT("input_type"), TEXT("float"));
		Req->SetField(TEXT("value"), Val);
		Req->SetBoolField(TEXT("save_asset"), false);
		Req->SetBoolField(TEXT("dry_run"), false);
		return Req;
	};

	bool bImmediateSync1 = false;
	// --- Stage 1: Surgical child write with compile=false ---
	{
		TSharedRef<FJsonObject> ReqCompileFalse = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(2.5));
		ReqCompileFalse->SetBoolField(TEXT("compile"), false);

		TSharedPtr<FJsonObject> ResCompileFalse;
		if (!TestTrue(TEXT("Surgical child write (compile=false) succeeds"),
			FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(ReqCompileFalse, ResCompileFalse))) return false;
		TestTrue(TEXT("compile=false reported success"), ResultSucceeded(ResCompileFalse));

		// Immediate ViewModel readback check
		TSharedPtr<const FStructOnScope> MinStructImm1 = MinInput->GetLocalValueStruct();
		if (!TestTrue(TEXT("Immediate Min buffer exists"), MinStructImm1.IsValid() && MinStructImm1->GetStructMemory() != nullptr)) return false;
		float MinValImm1 = *reinterpret_cast<const float*>(MinStructImm1->GetStructMemory());
		bImmediateSync1 = (MinValImm1 == 2.5f);

		if (!bImmediateSync1)
		{
			AddInfo(FString::Printf(TEXT("[VM Verification] Immediate readback after compile=false was %.2f; ticking StackViewModel..."), MinValImm1));
			StackViewModel->Tick();
		}

		TSharedPtr<const FStructOnScope> MinStructFinal1 = MinInput->GetLocalValueStruct();
		float MinValFinal1 = MinStructFinal1.IsValid() && MinStructFinal1->GetStructMemory() ? *reinterpret_cast<const float*>(MinStructFinal1->GetStructMemory()) : -1.0f;
		TestEqual(TEXT("MinInput reflects 2.5 after compile=false"), MinValFinal1, 2.5f);

		// Sibling Maximum must remain untouched at 3.0
		TSharedPtr<const FStructOnScope> MaxStructFinal1 = MaxInput->GetLocalValueStruct();
		float MaxValFinal1 = MaxStructFinal1.IsValid() && MaxStructFinal1->GetStructMemory() ? *reinterpret_cast<const float*>(MaxStructFinal1->GetStructMemory()) : -1.0f;
		TestEqual(TEXT("Sibling MaxInput remains untouched at 3.0 after compile=false"), MaxValFinal1, 3.0f);
	}

	// --- Stage 2: Surgical child write with compile=true ---
	{
		TSharedRef<FJsonObject> ReqCompileTrue = MakeChildRequest(TEXT("Module.Minimum"), MakeShared<FJsonValueNumber>(1.0));
		ReqCompileTrue->SetBoolField(TEXT("compile"), true);

		TSharedPtr<FJsonObject> ResCompileTrue;
		if (!TestTrue(TEXT("Surgical child write (compile=true) succeeds"),
			FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(ReqCompileTrue, ResCompileTrue))) return false;
		TestTrue(TEXT("compile=true reported success"), ResultSucceeded(ResCompileTrue));

		// Immediate ViewModel readback check
		TSharedPtr<const FStructOnScope> MinStructImm2 = MinInput->GetLocalValueStruct();
		if (!TestTrue(TEXT("Immediate compiled Min buffer exists"), MinStructImm2.IsValid() && MinStructImm2->GetStructMemory() != nullptr)) return false;
		float MinValImm2 = *reinterpret_cast<const float*>(MinStructImm2->GetStructMemory());
		const bool bImmediateSync2 = (MinValImm2 == 1.0f);

		if (!bImmediateSync2)
		{
			AddInfo(FString::Printf(TEXT("[VM Verification] Immediate readback after compile=true was %.2f; ticking StackViewModel..."), MinValImm2));
			StackViewModel->Tick();
		}

		TSharedPtr<const FStructOnScope> MinStructFinal2 = MinInput->GetLocalValueStruct();
		float MinValFinal2 = MinStructFinal2.IsValid() && MinStructFinal2->GetStructMemory() ? *reinterpret_cast<const float*>(MinStructFinal2->GetStructMemory()) : -1.0f;
		TestEqual(TEXT("MinInput reflects 1.0 after compile=true"), MinValFinal2, 1.0f);

		// Sibling Maximum must remain untouched at 3.0
		TSharedPtr<const FStructOnScope> MaxStructFinal2 = MaxInput->GetLocalValueStruct();
		float MaxValFinal2 = MaxStructFinal2.IsValid() && MaxStructFinal2->GetStructMemory() ? *reinterpret_cast<const float*>(MaxStructFinal2->GetStructMemory()) : -1.0f;
		TestEqual(TEXT("Sibling MaxInput remains untouched at 3.0 after compile=true"), MaxValFinal2, 3.0f);

		AddInfo(FString::Printf(TEXT("[VM Verification Summary] compile=false immediate: %s, compile=true immediate: %s"),
			bImmediateSync1 ? TEXT("true") : TEXT("false"),
			bImmediateSync2 ? TEXT("true") : TEXT("false")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputLiteralRoutingTest,
	"VFXForge.Niagara.ModuleInput.LiteralRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputLiteralRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraModuleInputTest;

	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the literal routing scratch Niagara System."));
		return false;
	}

	// 1. Inspection nonmutation: verify inspection query does NOT mutate package dirty state
	const bool bDirtyBefore = Fixture.Package->IsDirty();
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = Fixture.SystemObjectPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 200;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("Initial ReadModuleInputs succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}
	TestEqual(TEXT("Inspection query does not mutate package dirty state"), Fixture.Package->IsDirty(), bDirtyBefore);

	// Helper lambda to find input object by exact name or suffix
	auto FindInputObject = [&](const FString& StageLabel, const FString& ModuleFunctionName, const FString& InputName) -> TSharedPtr<FJsonObject>
	{
		if (!Inspection.IsValid()) return nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (!Inspection->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters) return nullptr;
		for (const TSharedPtr<FJsonValue>& EVal : *Emitters)
		{
			const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
			if (!EVal.IsValid() || !EVal->TryGetObject(EmitterObj) || !EmitterObj) continue;
			const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
			if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
			for (const TSharedPtr<FJsonValue>& SVal : *Stages)
			{
				const TSharedPtr<FJsonObject>* StageObj = nullptr;
				if (!SVal.IsValid() || !SVal->TryGetObject(StageObj) || !StageObj) continue;
				FString SLabel;
				if (!(*StageObj)->TryGetStringField(TEXT("stage"), SLabel) || !SLabel.Equals(StageLabel, ESearchCase::IgnoreCase)) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const TSharedPtr<FJsonValue>& MVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* ModObj = nullptr;
					if (!MVal.IsValid() || !MVal->TryGetObject(ModObj) || !ModObj) continue;
					FString MFn;
					if (!(*ModObj)->TryGetStringField(TEXT("function_name"), MFn) || !MFn.Equals(ModuleFunctionName, ESearchCase::IgnoreCase)) continue;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!(*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
					for (const TSharedPtr<FJsonValue>& IVal : *Inputs)
					{
						const TSharedPtr<FJsonObject>* InputObj = nullptr;
						if (!IVal.IsValid() || !IVal->TryGetObject(InputObj) || !InputObj) continue;
						FString IName;
						if (!(*InputObj)->TryGetStringField(TEXT("name"), IName)) continue;
						if (IName.Equals(InputName, ESearchCase::IgnoreCase)
							|| IName.EndsWith(TEXT(".") + InputName, ESearchCase::IgnoreCase))
						{
							return *InputObj;
						}
					}
				}
			}
		}
		return nullptr;
	};

	// 2. Numeric RI input routing (SpawnRate in EmitterUpdate)
	const TSharedPtr<FJsonObject> SpawnRateInput = FindInputObject(TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"));
	if (!TestTrue(TEXT("Found SpawnRate input"), SpawnRateInput.IsValid())) return false;
	{
		FString Tool, Mode;
		SpawnRateInput->TryGetStringField(TEXT("literal_write_tool"), Tool);
		SpawnRateInput->TryGetStringField(TEXT("literal_write_mode"), Mode);
		TestEqual(TEXT("Numeric RI literal_write_tool is set_niagara_module_input"), Tool, FString(TEXT("set_niagara_module_input")));
		TestEqual(TEXT("Numeric RI literal_write_mode is rapid_iteration"), Mode, FString(TEXT("rapid_iteration")));
	}

	// 3. DI unsupported: find an input with source=script_default_object or DataInterface/Curve type
	bool bFoundDIInput = false;
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (Inspection->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters)
	{
		for (const TSharedPtr<FJsonValue>& EVal : *Emitters)
		{
			const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
			if (!EVal.IsValid() || !EVal->TryGetObject(EmitterObj) || !EmitterObj) continue;
			const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
			if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
			for (const TSharedPtr<FJsonValue>& SVal : *Stages)
			{
				const TSharedPtr<FJsonObject>* StageObj = nullptr;
				if (!SVal.IsValid() || !SVal->TryGetObject(StageObj) || !StageObj) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const TSharedPtr<FJsonValue>& MVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* ModObj = nullptr;
					if (!MVal.IsValid() || !MVal->TryGetObject(ModObj) || !ModObj) continue;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!(*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
					for (const TSharedPtr<FJsonValue>& IVal : *Inputs)
					{
						const TSharedPtr<FJsonObject>* InputObj = nullptr;
						if (!IVal.IsValid() || !IVal->TryGetObject(InputObj) || !InputObj) continue;
						FString Src, IType;
						(*InputObj)->TryGetStringField(TEXT("source"), Src);
						(*InputObj)->TryGetStringField(TEXT("type"), IType);
						if (Src == TEXT("script_default_object") || IType.Contains(TEXT("DataInterface")) || IType.Contains(TEXT("Curve")))
						{
							bFoundDIInput = true;
							FString Tool, Mode;
							bool bWritable = true;
							(*InputObj)->TryGetStringField(TEXT("literal_write_tool"), Tool);
							(*InputObj)->TryGetStringField(TEXT("literal_write_mode"), Mode);
							(*InputObj)->TryGetBoolField(TEXT("literal_writable"), bWritable);
							TestEqual(TEXT("DI input literal_write_tool is none"), Tool, FString(TEXT("none")));
							TestEqual(TEXT("DI input literal_write_mode is none"), Mode, FString(TEXT("none")));
							TestFalse(TEXT("DI input literal_writable is false"), bWritable);
							break;
						}
					}
					if (bFoundDIInput) break;
				}
				if (bFoundDIInput) break;
			}
			if (bFoundDIInput) break;
		}
	}
	TestTrue(TEXT("Found at least one Data Interface or object input in fixture"), bFoundDIInput);

	// 4. Add Collision module to ParticleUpdate to test static bool, non-static enum/bool
	// Collision has a PostDependency on SolveForcesAndVelocity, so it must precede SolveForcesAndVelocity (target_index 1)
	TSharedRef<FJsonObject> AddCol = MakeShared<FJsonObject>();
	AddCol->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	AddCol->SetStringField(TEXT("emitter_name"), EmitterName);
	AddCol->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddCol->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Collision/Collision.Collision"));
	AddCol->SetNumberField(TEXT("target_index"), 1);
	AddCol->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddColResult;
	if (!TestTrue(TEXT("Add Collision module succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCol, AddColResult)))
	{
		return false;
	}

	// Re-inspect after adding Collision
	if (!TestTrue(TEXT("ReadModuleInputs after adding Collision succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	// 4a. Static switch bool test: "Perform 2 Analytical Collision Queries"
	const TSharedPtr<FJsonObject> StaticBoolInput = FindInputObject(TEXT("ParticleUpdate"), TEXT("Collision"), TEXT("Perform 2 Analytical Collision Queries"));
	if (!TestTrue(TEXT("Found Perform 2 Analytical Collision Queries static bool input"), StaticBoolInput.IsValid())) return false;
	{
		bool bIsStaticSwitch = false;
		StaticBoolInput->TryGetBoolField(TEXT("is_static_switch_input"), bIsStaticSwitch);
		TestTrue(TEXT("Perform 2 Analytical Collision Queries is static switch"), bIsStaticSwitch);
		FString Tool, Mode;
		StaticBoolInput->TryGetStringField(TEXT("literal_write_tool"), Tool);
		StaticBoolInput->TryGetStringField(TEXT("literal_write_mode"), Mode);
		TestEqual(TEXT("Static switch bool literal_write_tool is set_niagara_module_input"), Tool, FString(TEXT("set_niagara_module_input")));
		TestEqual(TEXT("Static switch bool literal_write_mode is static_switch"), Mode, FString(TEXT("static_switch")));
	}

	// 4b. Non-static enum test: "Analytical Collision Plane Space"
	const TSharedPtr<FJsonObject> NonStaticEnumInput = FindInputObject(TEXT("ParticleUpdate"), TEXT("Collision"), TEXT("Analytical Collision Plane Space"));
	if (!TestTrue(TEXT("Found Analytical Collision Plane Space non-static enum input"), NonStaticEnumInput.IsValid())) return false;
	{
		bool bIsStaticSwitch = true;
		NonStaticEnumInput->TryGetBoolField(TEXT("is_static_switch_input"), bIsStaticSwitch);
		TestFalse(TEXT("Analytical Collision Plane Space is not static switch"), bIsStaticSwitch);
		FString Tool, Mode;
		NonStaticEnumInput->TryGetStringField(TEXT("literal_write_tool"), Tool);
		NonStaticEnumInput->TryGetStringField(TEXT("literal_write_mode"), Mode);
		TestEqual(TEXT("Non-static enum literal_write_tool is set_niagara_module_input_source"), Tool, FString(TEXT("set_niagara_module_input_source")));
		TestEqual(TEXT("Non-static enum literal_write_mode is replace_source_literal"), Mode, FString(TEXT("replace_source_literal")));
	}

	// 4c. Non-static bool test: "Collision Enabled"
	const TSharedPtr<FJsonObject> NonStaticBoolInput = FindInputObject(TEXT("ParticleUpdate"), TEXT("Collision"), TEXT("Collision Enabled"));
	if (!TestTrue(TEXT("Found Collision Enabled non-static bool input"), NonStaticBoolInput.IsValid())) return false;
	{
		bool bIsStaticSwitch = true;
		NonStaticBoolInput->TryGetBoolField(TEXT("is_static_switch_input"), bIsStaticSwitch);
		TestFalse(TEXT("Collision Enabled is not static switch"), bIsStaticSwitch);
		FString Tool, Mode;
		NonStaticBoolInput->TryGetStringField(TEXT("literal_write_tool"), Tool);
		NonStaticBoolInput->TryGetStringField(TEXT("literal_write_mode"), Mode);
		TestEqual(TEXT("Non-static bool literal_write_tool is set_niagara_module_input_source"), Tool, FString(TEXT("set_niagara_module_input_source")));
		TestEqual(TEXT("Non-static bool literal_write_mode is replace_source_literal"), Mode, FString(TEXT("replace_source_literal")));
	}

	// 5. Dynamic override replacement mode test
	// Add RandomRange override on SpawnRate
	TSharedRef<FJsonObject> RangeReq = MakeShared<FJsonObject>();
	RangeReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	RangeReq->SetStringField(TEXT("emitter_name"), EmitterName);
	RangeReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	RangeReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
	RangeReq->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
	RangeReq->SetStringField(TEXT("range_type"), TEXT("float"));
	RangeReq->SetField(TEXT("minimum"), MakeShared<FJsonValueNumber>(10.0));
	RangeReq->SetField(TEXT("maximum"), MakeShared<FJsonValueNumber>(20.0));
	RangeReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RangeResult;
	if (!TestTrue(TEXT("SetModuleInputRandomRange on SpawnRate succeeds"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(RangeReq, RangeResult)))
	{
		return false;
	}

	// Re-inspect after dynamic input override
	if (!TestTrue(TEXT("ReadModuleInputs after dynamic override succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	const TSharedPtr<FJsonObject> OverriddenSpawnRate = FindInputObject(TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"));
	if (!TestTrue(TEXT("Found overridden SpawnRate input"), OverriddenSpawnRate.IsValid())) return false;
	{
		bool bHasOverride = false;
		OverriddenSpawnRate->TryGetBoolField(TEXT("has_override_pin"), bHasOverride);
		TestTrue(TEXT("SpawnRate reports has_override_pin=true after dynamic input"), bHasOverride);
		FString Tool, Mode;
		OverriddenSpawnRate->TryGetStringField(TEXT("literal_write_tool"), Tool);
		OverriddenSpawnRate->TryGetStringField(TEXT("literal_write_mode"), Mode);
		TestEqual(TEXT("Overridden input literal_write_tool is set_niagara_module_input_source"), Tool, FString(TEXT("set_niagara_module_input_source")));
		TestEqual(TEXT("Overridden input literal_write_mode is replace_source_literal"), Mode, FString(TEXT("replace_source_literal")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurlNoiseDiRefusalPreservesSeedTest,
	"VFXForge.Niagara.ModuleInputSource.CurlNoiseDiRefusalPreservesSeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurlNoiseDiRefusalPreservesSeedTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;
	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the CurlNoise refusal fixture."));
		return false;
	}

	FString ModuleName;
	FString InputName;
	if (!PrepareCurlNoiseForceInput(*this, Fixture.SystemObjectPath, ModuleName, InputName))
	{
		return false;
	}

	UTransBuffer* UndoBuffer = GEditor ? Cast<UTransBuffer>(GEditor->Trans) : nullptr;
	if (!TestNotNull(TEXT("Editor undo buffer is available"), UndoBuffer))
	{
		return false;
	}
	FScopedEditorUndoBarrier Barrier(UndoBuffer);

	auto WriteSeed = [&](const double Seed, const TCHAR* Label) -> bool
	{
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetNumberField(TEXT("Seed"), Seed);
		TSharedPtr<FJsonObject> Result;
		const bool bWrote = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
			MakeCurlRequest(Fixture.SystemObjectPath, ModuleName, InputName, MakeCurlSource(TEXT("curl_noise"), Properties)),
			Result);
		if (!TestTrue(Label, bWrote && ResultSucceeded(Result)))
		{
			AddError(ResultErrorDetail(Result));
			return false;
		}
		return true;
	};
	FCurlNoiseBinding Seed29;
	FCurlNoiseBinding Seed17;
	if (!WriteSeed(17.0, TEXT("Seed 17 is stored"))
		|| !WriteSeed(29.0, TEXT("Seed 29 is stored"))
		|| !ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, Seed29)
		|| !TestTrue(TEXT("Middle Seed is 29"), Seed29.Seed == 29.0)
		|| Seed29.ObjectPath.IsEmpty()
		|| !WriteSeed(17.0, TEXT("Seed 17 is restored"))
		|| !ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, Seed17))
	{
		return false;
	}
	if (Seed29.ObjectPath == Seed17.ObjectPath)
	{
		AddError(TEXT("Seed 29 and restored Seed 17 share an object path, so undo cannot prove which write survived."));
		return false;
	}
	if (!TestTrue(TEXT("Restored Seed is 17"), Seed17.Seed == 17.0) || Seed17.ObjectPath.IsEmpty())
	{
		AddError(FString::Printf(TEXT("Current Seed is %f at %s."), Seed17.Seed, *Seed17.ObjectPath));
		return false;
	}

	auto Refuse = [&](const TSharedRef<FJsonObject>& Source, const TCHAR* Label) -> bool
	{
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
			MakeCurlRequest(Fixture.SystemObjectPath, ModuleName, InputName, Source),
			Result);
		if (!TestFalse(Label, bCall && ResultSucceeded(Result)))
		{
			return false;
		}
		if (!TestEqual(TEXT("Refusal code is APPLY_FAILED"), ResultErrorCode(Result), FString(TEXT("APPLY_FAILED"))))
		{
			AddError(ResultErrorDetail(Result));
			return false;
		}
		bool bRollback = false;
		if (Result.IsValid() && Result->TryGetBoolField(TEXT("rollback_succeeded"), bRollback) && bRollback)
		{
			AddError(TEXT("Prevalidation refusal reported rollback_succeeded true."));
			return false;
		}
		FCurlNoiseBinding After;
		if (!ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, After))
		{
			return false;
		}
		if (After.Seed != 17.0 || After.ObjectPath != Seed17.ObjectPath)
		{
			AddError(FString::Printf(
				TEXT("Refusal changed the current edit to Seed %f at %s."),
				After.Seed, *After.ObjectPath));
			return false;
		}
		return true;
	};

	TSharedRef<FJsonObject> EmptyProperties = MakeShared<FJsonObject>();
	if (!Refuse(MakeCurlSource(TEXT("texture"), EmptyProperties), TEXT("Texture category is refused")))
	{
		return false;
	}
	TSharedRef<FJsonObject> Disallowed = MakeShared<FJsonObject>();
	Disallowed->SetNumberField(TEXT("Seed"), 29.0);
	Disallowed->SetNumberField(TEXT("NoiseStrength"), 1.0);
	if (!Refuse(MakeCurlSource(TEXT("curl_noise"), Disallowed), TEXT("NoiseStrength is refused")))
	{
		return false;
	}

	TSharedRef<FJsonObject> Fractional = MakeShared<FJsonObject>();
	Fractional->SetNumberField(TEXT("Seed"), 17.5);
	TSharedPtr<FJsonObject> FractionalResult;
	const bool bFractional = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
		MakeCurlRequest(
			Fixture.SystemObjectPath, ModuleName, InputName, MakeCurlSource(TEXT("curl_noise"), Fractional)),
		FractionalResult);
	if (!TestFalse(TEXT("Fractional Seed is refused"), bFractional && ResultSucceeded(FractionalResult))
		|| !TestEqual(TEXT("Fractional Seed code is APPLY_FAILED"), ResultErrorCode(FractionalResult), FString(TEXT("APPLY_FAILED"))))
	{
		AddError(ResultErrorDetail(FractionalResult));
		return false;
	}
	FString FractionalMessage;
	if (!FractionalResult.IsValid()
		|| !FractionalResult->TryGetStringField(TEXT("error_message"), FractionalMessage)
		|| FractionalMessage != TEXT("value must be a whole number."))
	{
		AddError(FString::Printf(TEXT("Fractional Seed message is %s."), *FractionalMessage));
		return false;
	}
	FCurlNoiseBinding AfterFractional;
	if (!ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, AfterFractional))
	{
		return false;
	}
	if (AfterFractional.Seed != 17.0 || AfterFractional.ObjectPath != Seed17.ObjectPath)
	{
		AddError(FString::Printf(
			TEXT("Fractional Seed rollback restored Seed %f at %s, not the current Seed 17 edit."),
			AfterFractional.Seed, *AfterFractional.ObjectPath));
		return false;
	}

	if (!TestTrue(TEXT("One undo reaches the preceding Seed write"), GEditor->UndoTransaction()))
	{
		return false;
	}
	FCurlNoiseBinding AfterUndo;
	if (!ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, AfterUndo))
	{
		return false;
	}
	if (AfterUndo.Seed != 29.0 || AfterUndo.ObjectPath != Seed29.ObjectPath)
	{
		AddError(FString::Printf(
			TEXT("Undo landed on Seed %f at %s; Seed 29 was %s."),
			AfterUndo.Seed, *AfterUndo.ObjectPath, *Seed29.ObjectPath));
		return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCurlNoiseSeedDerivedOffsetTest,
	"VFXForge.Niagara.ModuleInputSource.CurlNoiseSeedDerivedOffset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCurlNoiseSeedDerivedOffsetTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;
	FModuleInputFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the CurlNoise offset fixture."));
		return false;
	}
	FString ModuleName;
	FString InputName;
	if (!PrepareCurlNoiseForceInput(*this, Fixture.SystemObjectPath, ModuleName, InputName))
	{
		return false;
	}

	UNiagaraDataInterfaceCurlNoise* DefaultCurl = NewObject<UNiagaraDataInterfaceCurlNoise>(GetTransientPackage());
	if (!DefaultCurl)
	{
		AddError(TEXT("Could not construct the default CurlNoise offset."));
		return false;
	}
	const FVector3f DefaultOffset = DefaultCurl->OffsetFromSeed;
	FVector3f Reference17 = FVector3f::ZeroVector;
	FVector3f Reference29 = FVector3f::ZeroVector;
	if (!NativeCurlSeedOffset(*this, 17, Reference17) || !NativeCurlSeedOffset(*this, 29, Reference29))
	{
		return false;
	}
	if (!CurlOffsetIsFinite(Reference17) || !CurlOffsetIsFinite(Reference29)
		|| Reference17 == DefaultOffset || Reference29 == DefaultOffset || Reference17 == Reference29)
	{
		AddError(TEXT("Native Seed 17 and 29 offsets are not finite, distinct, non-default values."));
		return false;
	}

	auto WriteSeed = [&](const TCHAR* PropertyKey, double Seed, const TCHAR* Label) -> bool
	{
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetNumberField(PropertyKey, Seed);
		TSharedPtr<FJsonObject> Result;
		const bool bWrote = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
			MakeCurlRequest(Fixture.SystemObjectPath, ModuleName, InputName, MakeCurlSource(TEXT("curl_noise"), Properties)),
			Result);
		if (!TestTrue(Label, bWrote && ResultSucceeded(Result)))
		{
			AddError(ResultErrorDetail(Result));
			return false;
		}
		return true;
	};

	struct FAuthoredOffset
	{
		FString ObjectPath;
		FVector3f Offset = FVector3f::ZeroVector;
	};
	auto ReadAuthored = [&](double ExpectedSeed, const FVector3f& ExpectedOffset, FAuthoredOffset& Out) -> bool
	{
		FCurlNoiseBinding Binding;
		if (!ReadCurlNoiseBinding(*this, Fixture.SystemObjectPath, ModuleName, InputName, Binding))
		{
			return false;
		}
		UNiagaraDataInterfaceCurlNoise* Authored = FindAuthoredCurlNoise(*this, Binding.ObjectPath);
		if (!Authored)
		{
			return false;
		}
		if (Binding.Seed != ExpectedSeed || Authored->Seed != static_cast<uint32>(ExpectedSeed))
		{
			AddError(FString::Printf(TEXT("Authored Seed is snapshot %f member %u."), Binding.Seed, Authored->Seed));
			return false;
		}
		if (!CurlOffsetIsFinite(Authored->OffsetFromSeed) || Authored->OffsetFromSeed != ExpectedOffset)
		{
			AddError(TEXT("Authored OffsetFromSeed does not match the native Seed callback."));
			return false;
		}
		Out.ObjectPath = Binding.ObjectPath;
		Out.Offset = Authored->OffsetFromSeed;
		return true;
	};

	FAuthoredOffset First17;
	FAuthoredOffset Middle29;
	FAuthoredOffset Restored17;
	if (!WriteSeed(TEXT("Seed"), 17.0, TEXT("Seed 17 is stored"))
		|| !ReadAuthored(17.0, Reference17, First17)
		|| !WriteSeed(TEXT("SEED"), 29.0, TEXT("Seed 29 is stored through a different property-key case"))
		|| !ReadAuthored(29.0, Reference29, Middle29)
		|| !WriteSeed(TEXT("Seed"), 17.0, TEXT("Seed 17 is restored"))
		|| !ReadAuthored(17.0, Reference17, Restored17))
	{
		return false;
	}
	if (First17.ObjectPath == Middle29.ObjectPath
		|| Middle29.ObjectPath == Restored17.ObjectPath
		|| First17.ObjectPath == Restored17.ObjectPath)
	{
		AddError(TEXT("Seed replacement did not create a distinct data-interface object."));
		return false;
	}
	if (First17.Offset != Restored17.Offset || First17.Offset == Middle29.Offset)
	{
		AddError(TEXT("Replacement offsets did not follow Seed 17, 29, then 17."));
		return false;
	}

	UNiagaraDataInterfaceCurlNoise* Source = FindAuthoredCurlNoise(*this, Restored17.ObjectPath);
	UNiagaraDataInterfaceCurlNoise* Copied = NewObject<UNiagaraDataInterfaceCurlNoise>(GetTransientPackage());
	if (!Source || !Copied || !Source->CopyTo(Copied))
	{
		AddError(TEXT("Public CopyTo from the authored CurlNoise failed."));
		return false;
	}
	if (Copied->Seed != 17 || Copied->OffsetFromSeed != Source->OffsetFromSeed || Copied->OffsetFromSeed == DefaultOffset)
	{
		AddError(TEXT("CopyTo did not preserve the authored Seed and derived offset."));
		return false;
	}

	auto Refuse = [&](const TSharedRef<FJsonObject>& SourceObject, const TCHAR* Label) -> bool
	{
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
			MakeCurlRequest(Fixture.SystemObjectPath, ModuleName, InputName, SourceObject),
			Result);
		if (!TestFalse(Label, bCall && ResultSucceeded(Result)))
		{
			return false;
		}
		if (!TestEqual(TEXT("Offset refusal code is APPLY_FAILED"), ResultErrorCode(Result), FString(TEXT("APPLY_FAILED"))))
		{
			AddError(ResultErrorDetail(Result));
			return false;
		}
		bool bRollback = false;
		if (Result.IsValid() && Result->TryGetBoolField(TEXT("rollback_succeeded"), bRollback) && bRollback)
		{
			AddError(TEXT("Offset refusal reported rollback_succeeded true."));
			return false;
		}
		FAuthoredOffset After;
		if (!ReadAuthored(17.0, Reference17, After) || After.ObjectPath != Restored17.ObjectPath)
		{
			AddError(TEXT("Refusal changed the authored CurlNoise identity, Seed, or offset."));
			return false;
		}
		return true;
	};

	TSharedRef<FJsonObject> EmptyProperties = MakeShared<FJsonObject>();
	if (!Refuse(MakeCurlSource(TEXT("texture"), EmptyProperties), TEXT("Texture category preserves the derived offset")))
	{
		return false;
	}
	TSharedRef<FJsonObject> Disallowed = MakeShared<FJsonObject>();
	Disallowed->SetNumberField(TEXT("Seed"), 29.0);
	Disallowed->SetNumberField(TEXT("NoiseStrength"), 1.0);
	if (!Refuse(MakeCurlSource(TEXT("curl_noise"), Disallowed), TEXT("NoiseStrength preserves the derived offset")))
	{
		return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeModuleInputGuardTest,
	"VFXForge.Niagara.ModuleInputGuard", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeModuleInputGuardTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;
	FModuleInputFixture Fixture;
	if (!Fixture.IsValid()) { AddError(TEXT("Guard fixture unavailable")); return false; }
	const auto Target=FindFloatInput(Fixture.SystemObjectPath,true);
	if (!Target.bFound) { AddError(TEXT("No existing numeric RI input")); return false; }
	double Before=0;
	if (!ReadReportedFloat(ReadInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName),Before)) return false;
	auto Capture=[&](FString& Token)
	{
		Fixture.System->WaitForCompilationComplete(false,false);
		auto Input=MakeFloatInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName,Before+1);
		Input->RemoveField(TEXT("value")); Input->RemoveField(TEXT("save_asset"));
		TSharedPtr<FJsonObject> Result;
		FVFXForgeToolRegistry Registry; VFXForgeNiagaraInputGuard::Register(Registry);
		Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return false;}));
		if (!Registry.ExecuteTool(TEXT("Niagara"),TEXT("capture_niagara_input_guard"),Input,Result)) { AddError(TEXT("Capture: ")+ResultErrorCode(Result)); return false; }
		return Result->TryGetStringField(TEXT("input_guard_token"),Token);
	};
	auto Write=[&](const FString& Token,double Value,TSharedPtr<FJsonObject>& Result)
	{
		auto Input=MakeFloatInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName,Value);
		Input->SetBoolField(TEXT("lock_unmodified_inputs"),true); Input->SetStringField(TEXT("input_guard_token"),Token);
		return FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Input,Result);
	};
	FString Token; TSharedPtr<FJsonObject> Result;
	{
		FVFXForgeToolRegistry Registry; FVFXForgeNiagaraToolset Toolset; Toolset.RegisterTools(Registry);
		bool Found=false;
		const auto Manifest=Registry.DescribeToolset(TEXT("Niagara"));
		for(const auto& Value:Manifest->GetArrayField(TEXT("tools")))
		{
			const auto Tool=Value->AsObject(); const auto Props=Tool->GetObjectField(TEXT("input_schema"))->GetObjectField(TEXT("properties"));
			const bool IsWriter=Tool->GetStringField(TEXT("name"))==TEXT("set_niagara_module_input");
			TestEqual(TEXT("Guard fields only on intended writer"),Props->HasField(TEXT("lock_unmodified_inputs")),IsWriter);
			if(IsWriter) {Found=true; TestTrue(TEXT("Token schema exposed"),Props->HasField(TEXT("input_guard_token"))); TestTrue(TEXT("Writer still gated"),Tool->GetBoolField(TEXT("requires_knowledge_gate")));}
		}
		TestTrue(TEXT("Registered writer found"),Found);
	}
	{
		auto Invalid=MakeFloatInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName,Before+1);
		Invalid->SetStringField(TEXT("lock_unmodified_inputs"),TEXT("true"));
		TestFalse(TEXT("String lock flag refuses"),FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Invalid,Result));
		TestEqual(TEXT("Strict boolean"),ResultErrorCode(Result),FString(TEXT("INVALID_ARGUMENT")));
		Invalid->SetBoolField(TEXT("lock_unmodified_inputs"),true); Invalid->SetBoolField(TEXT("save_asset"),true);
		TestFalse(TEXT("Durable save not silently covered"),FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Invalid,Result));
		TestEqual(TEXT("Save profile refusal"),ResultErrorCode(Result),FString(TEXT("GUARD_SAVE_UNSUPPORTED")));
		Invalid->SetBoolField(TEXT("save_asset"),false);
		TestFalse(TEXT("Missing token refuses"),FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Invalid,Result));
		TestEqual(TEXT("Token required"),ResultErrorCode(Result),FString(TEXT("INPUT_GUARD_REQUIRED")));
	}
	if (!Capture(Token)) return false;
	if (!Write(Token,Before+1,Result)) { AddError(TEXT("Guarded write: ")+ResultErrorCode(Result)); return false; }
	TestTrue(TEXT("Guard verified"),Result->GetBoolField(TEXT("unmodified_input_guard_verified")));
	TestFalse(TEXT("Token cannot be reused"),Write(Token,Before+2,Result));
	TestEqual(TEXT("Reuse refusal"),ResultErrorCode(Result),FString(TEXT("INPUT_GUARD_NOT_FOUND")));
	if (!Capture(Token)) return false;
	VFXForgeNiagaraInputGuard::InjectFailureForTests(true);
	const bool Accepted=Write(Token,Before+2,Result);
	VFXForgeNiagaraInputGuard::InjectFailureForTests(false);
	TestFalse(TEXT("Unexpected unrelated RI change refuses"),Accepted);
	TestEqual(TEXT("Rollback verified"),ResultErrorCode(Result),FString(TEXT("INPUT_INVARIANT_ROLLED_BACK")));
	double After=0;
	TestTrue(TEXT("Reader after rollback"),ReadReportedFloat(ReadInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName),After));
	TestEqual(TEXT("Target restored"),After,Before+1);
	if (!Capture(Token)) return false;
	auto Plain=MakeFloatInput(Fixture.SystemObjectPath,Target.Stage,Target.ModuleName,Target.InputName,Before+3);
	TestTrue(TEXT("Independent write"),FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Plain,Result));
	TestFalse(TEXT("Stale baseline refuses"),Write(Token,Before+4,Result));
	TestEqual(TEXT("Stale reason"),ResultErrorCode(Result),FString(TEXT("INPUT_INVARIANT_CHANGED")));
	VFXForgeNiagaraModuleTarget::FResolvedModule Resolved;
	if (!VFXForgeNiagaraModuleTarget::ResolveModule(*Fixture.System,EmitterName,Target.Stage,Target.ModuleName,Resolved,Result)) return false;
	if (!Capture(Token)) return false;
	const FString OriginalComment=Resolved.ModuleNode->NodeComment;
	Resolved.ModuleNode->NodeComment=TEXT("Deliberately changed source observation");
	const bool SourceAccepted=Write(Token,Before+4,Result);
	Resolved.ModuleNode->NodeComment=OriginalComment;
	TestFalse(TEXT("Graph observation drift refuses before write"),SourceAccepted);
	TestEqual(TEXT("Source drift reason"),ResultErrorCode(Result),FString(TEXT("INPUT_SOURCE_INVARIANT_CHANGED")));
	if (!Capture(Token)) return false;
	VFXForgeNiagaraInputGuard::Shutdown();
	TestFalse(TEXT("Shutdown invalidates token"),Write(Token,Before+4,Result));
	TestEqual(TEXT("Cleared token reason"),ResultErrorCode(Result),FString(TEXT("INPUT_GUARD_NOT_FOUND")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeCpuTimelineAuditTest,
	"VFXForge.Niagara.CpuTimelineAudit",EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeCpuTimelineAuditTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraModuleInputTest;
	FModuleInputFixture Fixture;
	if(!Fixture.IsValid() || Fixture.System->GetEmitterHandles().Num()!=1) return false;
	Fixture.System->WaitForCompilationComplete(false,false);
	const auto& Handle=Fixture.System->GetEmitterHandles()[0];
	auto Request=MakeShared<FJsonObject>(); Request->SetStringField(TEXT("asset_path"),Fixture.SystemObjectPath);
	Request->SetStringField(TEXT("emitter_name"),Handle.GetName().ToString());
	Request->SetStringField(TEXT("expected_emitter_handle_id"),Handle.GetId().ToString(EGuidFormats::DigitsWithHyphens));
	Request->SetArrayField(TEXT("sample_steps"),{MakeShared<FJsonValueNumber>(0),MakeShared<FJsonValueNumber>(15),MakeShared<FJsonValueNumber>(30)});
	const bool Dirty=Fixture.System->GetOutermost()->IsDirty();
	TSharedPtr<FJsonObject> Result;
	if(!VFXForgeNiagaraSimulationAudit::Audit(Request,Result)){AddError(TEXT("CPU audit: ")+ResultErrorCode(Result));return false;}
	TestEqual(TEXT("Continuous timeline"),Result->GetStringField(TEXT("sampling_mode")),FString(TEXT("continuous_single_private_preview")));
	TestTrue(TEXT("Cleanup verified"),Result->GetBoolField(TEXT("cleanup_ok")));
	TestTrue(TEXT("Age matches requested times"),Result->GetBoolField(TEXT("requested_ages_verified")));
	TestEqual(TEXT("Dirty state preserved"),Fixture.System->GetOutermost()->IsDirty(),Dirty);
	const auto& Samples=Result->GetArrayField(TEXT("samples")); TestEqual(TEXT("Three samples including activation"),Samples.Num(),3);
	if(Samples.Num()!=3) return false;
	TestEqual(TEXT("First actual age is activation zero"),Samples[0]->AsObject()->GetNumberField(TEXT("actual_system_age")),0.0);
	TestEqual(TEXT("Last actual age is one second"),Samples[2]->AsObject()->GetNumberField(TEXT("actual_system_age")),1.0);
	for(const auto& Sample:Samples) TestTrue(TEXT("Population fully measured"),Sample->AsObject()->GetObjectField(TEXT("population_metrics"))->GetBoolField(TEXT("full_population_measured")));
	TestTrue(TEXT("Default emitter has real particles at one second"),Samples[2]->AsObject()->GetObjectField(TEXT("population_metrics"))->GetNumberField(TEXT("population_count"))>0);
	auto Threshold=MakeShared<FJsonObject>();Threshold->SetStringField(TEXT("metric_space"),TEXT("private_preview_world"));Threshold->SetNumberField(TEXT("population_min"),0);
	Request->SetObjectField(TEXT("thresholds"),Threshold);
	TestTrue(TEXT("CPU audit explicit count contract"),VFXForgeNiagaraSimulationAudit::Audit(Request,Result));
	TestEqual(TEXT("Count threshold evaluated across timeline"),Result->GetStringField(TEXT("threshold_status")),FString(TEXT("passed")));
	TestFalse(TEXT("Threshold pass never implies art acceptance"),Result->GetBoolField(TEXT("art_accepted")));
	Threshold->SetStringField(TEXT("metric_space"),TEXT("native_simulation"));
	TestFalse(TEXT("CPU refuses GPU coordinate threshold"),VFXForgeNiagaraSimulationAudit::Audit(Request,Result));
	TestEqual(TEXT("Space refusal explicit"),ResultErrorCode(Result),FString(TEXT("THRESHOLD_SPACE_MISMATCH")));
	Request->RemoveField(TEXT("thresholds"));
	auto DependencyRequest=MakeShared<FJsonObject>();DependencyRequest->SetStringField(TEXT("asset_path"),Fixture.SystemObjectPath);
	FVFXForgeToolRegistry Registry;FVFXForgeNiagaraToolset Toolset;Toolset.RegisterTools(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return false;}));
	if(!TestTrue(TEXT("System dependency reader bypasses authoring gate"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("validate_niagara_system_dependencies"),DependencyRequest,Result))) {AddError(TEXT("System dependency refusal: ")+ResultErrorCode(Result));return false;}
	TestEqual(TEXT("One enabled emitter context"),Result->GetArrayField(TEXT("emitters")).Num(),1);
	TestTrue(TEXT("System reader preserves dirty state"),Result->GetBoolField(TEXT("package_dirty_unchanged")));
	TestFalse(TEXT("No invented variable dataflow proof"),Result->GetBoolField(TEXT("variable_dataflow_checked")));
	Request->SetStringField(TEXT("expected_emitter_handle_id"),FGuid::NewGuid().ToString());
	TestFalse(TEXT("Wrong identity refuses"),VFXForgeNiagaraSimulationAudit::Audit(Request,Result));
	TestEqual(TEXT("Identity refusal"),ResultErrorCode(Result),FString(TEXT("EMITTER_IDENTITY_CHANGED")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeMotionNativeTest,"VFXForge.Niagara.Motion.NativeTimelineAndWorldClone",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeMotionNativeTest::RunTest(const FString&)
{
 using namespace VFXForgeNiagaraModuleInputTest;
 FModuleInputFixture Fixture;if(!Fixture.IsValid())return false;
 auto& Handle=Fixture.System->GetEmitterHandles()[0];auto* Data=Handle.GetInstance().GetEmitterData();
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),Fixture.SystemObjectPath);Request->SetStringField(TEXT("emitter_name"),Handle.GetName().ToString());Request->SetStringField(TEXT("expected_emitter_handle_id"),Handle.GetId().ToString());
 auto Options=MakeShared<FJsonObject>();Options->SetNumberField(TEXT("step_count"),30);Options->SetNumberField(TEXT("step_seconds"),1.0/60);Request->SetObjectField(TEXT("motion_trace"),Options);
 TSharedPtr<FJsonObject> R;
 Data->bRequiresPersistentIDs=false;
 TestFalse(TEXT("No ID fabrication"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));TestEqual(TEXT("Explicit ID refusal"),ResultErrorCode(R),FString(TEXT("MOTION_REQUIRES_AUTHORED_PERSISTENT_IDS")));
 Data->bRequiresPersistentIDs=true;Data->GraphSource->MarkNotSynchronized(TEXT("Motion fixture persistent IDs"));Fixture.System->RequestCompile(false);Fixture.System->WaitForCompilationComplete(false,false);
 const bool Dirty=Fixture.System->GetOutermost()->IsDirty();
 if(!TestTrue(TEXT("Native persistent trajectory collected"),VFXForgeNiagaraSimulationAudit::Audit(Request,R))){AddError(ResultErrorCode(R));return false;}
 TestTrue(TEXT("Native particles matched"),R->GetNumberField(TEXT("matched_transition_count"))>0);TestTrue(TEXT("Cleanup"),R->GetBoolField(TEXT("cleanup_ok")));TestEqual(TEXT("Asset dirty unchanged"),Fixture.System->GetOutermost()->IsDirty(),Dirty);
 TestEqual(TEXT("Only3 summary rows"),R->GetArrayField(TEXT("summary_samples")).Num(),3);
 FString Json;TestTrue(TEXT("Durable data file readable"),FFileHelper::LoadFileToString(Json,*R->GetStringField(TEXT("data_path"))));
 Options->SetNumberField(TEXT("step_count"),.5);TestFalse(TEXT("Fractional plan refuses"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));Options->SetNumberField(TEXT("step_count"),30);
 Options->SetStringField(TEXT("component_path"),TEXT("/Missing.Component"));TestFalse(TEXT("World pair mandatory"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));
 Options->SetStringField(TEXT("expected_world_package"),TEXT("/Game/Missing"));TestFalse(TEXT("Missing world refuses"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));
 Options->RemoveField(TEXT("component_path"));Options->RemoveField(TEXT("expected_world_package"));
 Request->SetArrayField(TEXT("sample_steps"),{MakeShared<FJsonValueNumber>(1)});TestFalse(TEXT("No mixed modes"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));Request->RemoveField(TEXT("sample_steps"));
 UWorld* World=GEditor?GEditor->GetEditorWorldContext().World():nullptr;
 if(!TestNotNull(TEXT("Editor world for transform/override fixture"),World))return false;
 auto* Source=NewObject<UNiagaraComponent>(World,NAME_None,RF_Transient);Source->bAutoActivate=false;Source->SetAsset(Fixture.System);Source->SetForceSolo(true);
 Source->SetWorldTransform(FTransform(FRotator(0,60,0),FVector(1000,-2000,300),FVector(2,1,1)));Source->SetVisibility(false);Source->RegisterComponentWithWorld(World);Source->SetComponentTickEnabled(false);
 ON_SCOPE_EXIT{Source->DestroyInstance();Source->UnregisterComponent();Source->DestroyComponent();};
 const FNiagaraVariable UserProbe(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.MotionFixture"));const float ProbeValue=37;
 Source->GetOverrideParameters().AddParameter(UserProbe);Source->GetOverrideParameters().SetParameterData(reinterpret_cast<const uint8*>(&ProbeValue),UserProbe);
 const auto BeforeBytes=Source->GetOverrideParameters().GetParameterDataArray();const FTransform BeforeTransform=Source->GetComponentTransform();
 Options->SetStringField(TEXT("component_path"),Source->GetPathName());Options->SetStringField(TEXT("expected_world_package"),World->GetPackage()->GetName());
 if(!TestTrue(TEXT("Editor-world transient clone measured"),VFXForgeNiagaraSimulationAudit::Audit(Request,R))){AddError(ResultErrorCode(R));return false;}
 TestEqual(TEXT("World context explicitly labelled"),R->GetStringField(TEXT("sampling_context")),FString(TEXT("transient_clone_in_editor_world")));
 TestTrue(TEXT("Source scalar overrides preserved"),Source->GetOverrideParameters().GetParameterDataArray()==BeforeBytes);TestTrue(TEXT("Transform preserved"),Source->GetComponentTransform().Equals(BeforeTransform));TestFalse(TEXT("Source remains inactive"),Source->IsActive());TestFalse(TEXT("Source remains unticked"),Source->IsComponentTickEnabled());
 TestTrue(TEXT("Source and clone teardown verified"),R->GetBoolField(TEXT("source_preserved"))&&R->GetBoolField(TEXT("cleanup_ok")));
 // Public registry path normalizes the exact request rather than bypassing the authoring gate via a new tool.
 FVFXForgeToolRegistry MotionRegistry;VFXForgeNiagaraSimulationAudit::Register(MotionRegistry);MotionRegistry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return false;}));
 TestTrue(TEXT("Public read audit queues under deny-all authoring gate"),MotionRegistry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_simulation"),Request,R));TestEqual(TEXT("Receipt queued, not measured"),R->GetStringField(TEXT("state")),FString(TEXT("queued")));VFXForgeNiagaraSimulationAudit::ShutdownJobs();
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraInputBatchTest,
    "VFXForge.Niagara.InputBatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraInputBatchTest::RunTest(const FString& Parameters)
{
    using namespace VFXForgeNiagaraModuleInputTest;
    FModuleInputFixture Fixture;
    if (!TestTrue(TEXT("Disposable native fixture is valid"), Fixture.IsValid())) return false;
    // The batch profile edits native RI literals; the disposable fixture must use that mode.
    Fixture.System->SetBakeOutRapidIterationOnCook(false);
    Fixture.System->RequestCompile(false);
    Fixture.System->WaitForCompilationComplete(false, false);
    const auto First = FindFloatInput(Fixture.SystemObjectPath, true);
    const auto Second = FindFloatInput(Fixture.SystemObjectPath, false);
    if (!TestTrue(TEXT("Two distinct numeric inputs discovered"), First.bFound && Second.bFound
        && (First.ModuleName != Second.ModuleName || First.Stage != Second.Stage || First.InputName != Second.InputName))) return false;
    double BeforeFirst = 0, BeforeSecond = 0;
    if (!ReadReportedFloat(ReadInput(Fixture.SystemObjectPath, First.Stage, First.ModuleName, First.InputName), BeforeFirst)
        || !ReadReportedFloat(ReadInput(Fixture.SystemObjectPath, Second.Stage, Second.ModuleName, Second.InputName), BeforeSecond)) return false;
    Fixture.System->WaitForCompilationComplete(false, false);
    FVFXForgeToolRegistry Registry; VFXForgeNiagaraInputGuard::Register(Registry);
    bool GateAllowed = true;
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
        [&GateAllowed](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Result)
        {
            if (!GateAllowed) { Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), TEXT("FIXTURE_GATE_REFUSED")); }
            return GateAllowed;
        }));
    FVFXForgeMcpServer Server(Registry);
    bool Notification = false; FString A, B, Unused;
    const FString Init = TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
    Server.HandleJsonRpcRequest(Init, {}, Notification, A); Server.HandleJsonRpcRequest(Init, {}, Notification, B);
    TMap<FString, TArray<FString>> HeadersA, HeadersB;
    HeadersA.Add(TEXT("Mcp-Session-Id"), {A}); HeadersB.Add(TEXT("Mcp-Session-Id"), {B});
    const FString Ready = TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
    Server.HandleJsonRpcRequest(Ready, HeadersA, Notification, Unused); Server.HandleJsonRpcRequest(Ready, HeadersB, Notification, Unused);
    auto Call = [&](const FString& Tool, const TSharedPtr<FJsonObject>& Args, bool Foreign = false)
    {
        auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("Niagara"));
        Meta->SetStringField(TEXT("tool_name"), Tool); Meta->SetObjectField(TEXT("arguments"), Args);
        auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool")); Params->SetObjectField(TEXT("arguments"), Meta);
        auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetNumberField(TEXT("id"), 2);
        Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetObjectField(TEXT("params"), Params);
        FString Body; FJsonSerializer::Serialize(Rpc, TJsonWriterFactory<>::Create(&Body));
        return Server.HandleJsonRpcRequest(Body, Foreign ? HeadersB : HeadersA, Notification, Unused)->GetObjectField(TEXT("result"))->GetObjectField(TEXT("structuredContent"));
    };
    auto Request = [&](double ValueFirst, double ValueSecond)
    {
        auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
        Input->SetStringField(TEXT("analysis_id"), TEXT("approved_fixture"));
        TArray<TSharedPtr<FJsonValue>> Edits;
        for (int32 Index = 0; Index < 2; ++Index)
        {
            const auto& Target = Index == 0 ? First : Second;
            auto Edit = MakeFloatInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName, Index == 0 ? ValueFirst : ValueSecond);
            Edit->RemoveField(TEXT("asset_path")); Edit->RemoveField(TEXT("save_asset"));
            Edits.Add(MakeShared<FJsonValueObject>(Edit));
        }
        Input->SetArrayField(TEXT("edits"), Edits); return Input;
    };
    auto ApplyArgs = [&](const TSharedPtr<FJsonObject>& Plan)
    {
        auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("plan_id"), Plan->GetStringField(TEXT("plan_id")));
        Args->SetStringField(TEXT("checkpoint"), Plan->GetStringField(TEXT("checkpoint")));
        Args->SetStringField(TEXT("analysis_id"), TEXT("approved_fixture")); return Args;
    };
    auto Values = [&](double ExpectedFirst, double ExpectedSecond)
    {
        double ActualFirst = 0, ActualSecond = 0;
        return ReadReportedFloat(ReadInput(Fixture.SystemObjectPath, First.Stage, First.ModuleName, First.InputName), ActualFirst)
            && ReadReportedFloat(ReadInput(Fixture.SystemObjectPath, Second.Stage, Second.ModuleName, Second.InputName), ActualSecond)
            && ActualFirst == ExpectedFirst && ActualSecond == ExpectedSecond;
    };
    auto Duplicate = Request(BeforeFirst + 1, BeforeSecond + 1);
    auto WrongModule = Request(1, 2);
    WrongModule->GetArrayField(TEXT("edits"))[0]->AsObject()->SetStringField(TEXT("module_name"), TEXT("NoSuchModuleForHintTest"));
    auto ModuleError = Call(TEXT("plan_niagara_input_batch"), WrongModule);
    TestEqual(TEXT("Module typo keeps error code"), ModuleError->GetStringField(TEXT("error_code")), FString(TEXT("MODULE_NOT_FOUND")));
    TestEqual(TEXT("Module hints suggest reader"), ModuleError->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("get_niagara_module_inputs")));
    const auto& ModuleCandidates = ModuleError->GetArrayField(TEXT("valid_candidates"));
    TestTrue(TEXT("Module candidates bounded and nonempty"), ModuleCandidates.Num() > 0 && ModuleCandidates.Num() <= 10);
    for (const auto& Candidate : ModuleCandidates)
    {
        FGuid Guid;
        TestTrue(TEXT("Module candidate native GUID"), FGuid::Parse(Candidate->AsObject()->GetStringField(TEXT("module_guid")), Guid) && Guid.IsValid());
    }
    auto WrongInput = Request(1, 2);
    WrongInput->GetArrayField(TEXT("edits"))[0]->AsObject()->SetStringField(TEXT("input_name"), TEXT("Module.NoSuchInputForHintTest"));
    auto InputError = Call(TEXT("plan_niagara_input_batch"), WrongInput);
    TestEqual(TEXT("Input typo keeps error code"), InputError->GetStringField(TEXT("error_code")), FString(TEXT("INPUT_NOT_FOUND")));
    TestEqual(TEXT("Input hints suggest reader"), InputError->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("get_niagara_module_inputs")));
    TestTrue(TEXT("Input hints bounded"), InputError->GetArrayField(TEXT("valid_candidates")).Num() <= 10);
    for (const auto& Candidate : InputError->GetArrayField(TEXT("valid_candidates")))
    {
        FGuid Guid;
        TestTrue(TEXT("Input candidate native GUID"), FGuid::Parse(Candidate->AsObject()->GetStringField(TEXT("variable_guid")), Guid) && Guid.IsValid());
    }
    TestTrue(TEXT("Hints do not perform writes"), Values(BeforeFirst, BeforeSecond));
    auto Malformed = Request(1, 2); Malformed->SetStringField(TEXT("edits"), TEXT("not an array"));
    TestEqual(TEXT("Malformed edits shape refused"), Call(TEXT("plan_niagara_input_batch"), Malformed)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
    auto NonObject = Request(1, 2); NonObject->SetArrayField(TEXT("edits"), {MakeShared<FJsonValueNumber>(1)});
    TestEqual(TEXT("Non-object edit refused"), Call(TEXT("plan_niagara_input_batch"), NonObject)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
    auto Missing = Request(1, 2); Missing->GetArrayField(TEXT("edits"))[1]->AsObject()->RemoveField(TEXT("value"));
    TestEqual(TEXT("Missing edit field refused"), Call(TEXT("plan_niagara_input_batch"), Missing)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
    Duplicate->SetArrayField(TEXT("edits"), {Duplicate->GetArrayField(TEXT("edits"))[0], Duplicate->GetArrayField(TEXT("edits"))[0]});
    TestEqual(TEXT("Canonical duplicate input refused"), Call(TEXT("plan_niagara_input_batch"), Duplicate)->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_DUPLICATE_INPUT")));
    auto TooMany = Request(1, 2); TArray<TSharedPtr<FJsonValue>> Repeated;
    for (int32 Index = 0; Index < 33; ++Index) Repeated.Add(TooMany->GetArrayField(TEXT("edits"))[0]);
    TooMany->SetArrayField(TEXT("edits"), Repeated);
    TestEqual(TEXT("Above32 refused before capturing"), Call(TEXT("plan_niagara_input_batch"), TooMany)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
    auto BadValue = Request(1, 2); BadValue->GetArrayField(TEXT("edits"))[1]->AsObject()->SetStringField(TEXT("value"), TEXT("not numeric"));
    TestEqual(TEXT("Invalid last value rejects whole plan"), Call(TEXT("plan_niagara_input_batch"), BadValue)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
    TestTrue(TEXT("Preflight refusals preserve both inputs"), Values(BeforeFirst, BeforeSecond));
    auto Source = Request(1, 2); Source->GetArrayField(TEXT("edits"))[0]->AsObject()->SetStringField(TEXT("source"), TEXT("curve"));
    TestFalse(TEXT("Curve/source schema refused"), Call(TEXT("plan_niagara_input_batch"), Source)->GetBoolField(TEXT("success")));
    auto Input = Request(BeforeFirst + 1, BeforeSecond + 1);
    auto Plan = Call(TEXT("plan_niagara_input_batch"), Input);
    if (!TestTrue(TEXT("Native numeric plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    TestTrue(TEXT("Plan is read-only"), Values(BeforeFirst, BeforeSecond));
    // Mutating a shared request object must not change its stored plan.
    Input->GetArrayField(TEXT("edits"))[0]->AsObject()->SetNumberField(TEXT("value"), BeforeFirst + 90);
    auto Args = ApplyArgs(Plan);
    TestEqual(TEXT("Foreign authenticated session refused"), Call(TEXT("apply_niagara_input_batch"), Args, true)->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_SESSION_MISMATCH")));
    Args->SetStringField(TEXT("checkpoint"), TEXT("stale"));
    TestEqual(TEXT("Wrong checkpoint refused"), Call(TEXT("apply_niagara_input_batch"), Args)->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_CHECKPOINT_MISMATCH")));
    Args = ApplyArgs(Plan); GateAllowed = false;
    TestEqual(TEXT("Apply keeps Knowledge gate"), Call(TEXT("apply_niagara_input_batch"), Args)->GetStringField(TEXT("error_code")), FString(TEXT("FIXTURE_GATE_REFUSED")));
    GateAllowed = true;
    auto Applied = Call(TEXT("apply_niagara_input_batch"), Args);
    if (!Applied->GetBoolField(TEXT("success")))
    {
        FString FailureJson;
        FJsonSerializer::Serialize(Applied.ToSharedRef(), TJsonWriterFactory<>::Create(&FailureJson));
        AddError(TEXT("Actual batch failure receipt: ") + FailureJson);
    }
    if (!TestTrue(TEXT("Planned batch succeeds"), Applied->GetBoolField(TEXT("success")))) return false;
    TestEqual(TEXT("Batch owns exactly one explicit compile request"), Applied->GetNumberField(TEXT("batch_compile_request_count")), 1.0);
    TestEqual(TEXT("Native system compile delegate observed exactly once"), Applied->GetNumberField(TEXT("observed_system_compile_completions")), 1.0);
    for (const auto& Receipt : Applied->GetArrayField(TEXT("receipts")))
        TestEqual(TEXT("Individual writer defers compilation to the batch"), Receipt->AsObject()->GetStringField(TEXT("compile_status")), FString(TEXT("deferred_to_batch")));
    TestTrue(TEXT("Frozen planned values read back"), Values(BeforeFirst + 1, BeforeSecond + 1));
    TestFalse(TEXT("Batch does not advertise whole system locking"), Applied->GetBoolField(TEXT("full_system_locked")));
    TestFalse(TEXT("Plan cannot be reused"), Call(TEXT("apply_niagara_input_batch"), Args)->GetBoolField(TEXT("success")));
    Plan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 2, BeforeSecond + 2));
    if (!TestTrue(TEXT("Graph drift plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    VFXForgeNiagaraModuleTarget::FResolvedModule Resolved; TSharedPtr<FJsonObject> ResolveError;
    if (!VFXForgeNiagaraModuleTarget::ResolveModule(*Fixture.System, EmitterName, First.Stage, First.ModuleName, Resolved, ResolveError)) return false;
    const FString OriginalComment = Resolved.ModuleNode->NodeComment;
    Resolved.ModuleNode->NodeComment = TEXT("Deliberately changed batch source observation");
    auto Stale = Call(TEXT("apply_niagara_input_batch"), ApplyArgs(Plan));
    Resolved.ModuleNode->NodeComment = OriginalComment;
    TestEqual(TEXT("Real graph drift refused before write"), Stale->GetStringField(TEXT("error_code")), FString(TEXT("INPUT_SOURCE_INVARIANT_CHANGED")));
    TestTrue(TEXT("Graph drift refusal preserves all values"), Values(BeforeFirst + 1, BeforeSecond + 1));
    Plan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 2, BeforeSecond + 2));
    if (!TestTrue(TEXT("Expiry plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    TestTrue(TEXT("Expire exact plan through test seam"), VFXForgeNiagaraInputGuard::ExpireBatchForTests(Plan->GetStringField(TEXT("plan_id"))));
    TestEqual(TEXT("Expired plan refused"), Call(TEXT("apply_niagara_input_batch"), ApplyArgs(Plan))->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_PLAN_EXPIRED")));
    TestTrue(TEXT("Expiry refusal preserves values"), Values(BeforeFirst + 1, BeforeSecond + 1));
    Plan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 2, BeforeSecond + 2));
    if (!TestTrue(TEXT("Shutdown plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    Args = ApplyArgs(Plan); VFXForgeNiagaraInputGuard::Shutdown();
    TestEqual(TEXT("Server lifecycle clears stored plan"), Call(TEXT("apply_niagara_input_batch"), Args)->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_PLAN_NOT_FOUND")));
    // Native assignment modules exercise every remaining advertised numeric profile.
    {
        FModuleInputFixture Typed;
        if (!TestTrue(TEXT("Typed disposable fixture valid"), Typed.IsValid())) return false;
        Typed.System->SetBakeOutRapidIterationOnCook(false);
        const auto Instance = Typed.System->GetEmitterHandles()[0].GetInstance();
        const auto* Data = Instance.GetEmitterData();
        auto* Graph = Data ? VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource) : nullptr;
        auto* Output = Graph ? Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript, FGuid()) : nullptr;
        if (!TestNotNull(TEXT("Typed particle spawn output exists"), Output)) return false;
        const TArray<FNiagaraVariable> Variables = {
            FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(), TEXT("Particles.BatchColor")),
            FNiagaraVariable(FNiagaraTypeDefinition::GetVec4Def(), TEXT("Particles.BatchVector")),
            FNiagaraVariable(FNiagaraTypeDefinition::GetQuatDef(), TEXT("Particles.BatchRotation")),
            FNiagaraVariable(FNiagaraTypeDefinition::GetPositionDef(), TEXT("Particles.BatchPosition")) };
        const TArray<FString> Defaults = {
            TEXT("(R=0.1,G=0.2,B=0.3,A=1.0)"),
            TEXT("(X=0.0,Y=0.0,Z=0.0,W=0.0)"),
            TEXT("(X=0.0,Y=0.0,Z=0.0,W=1.0)"),
            TEXT("(X=0.0,Y=0.0,Z=0.0)") };
        auto* Node = FNiagaraStackGraphUtilities::AddParameterModuleToStack(Variables, *Output, INDEX_NONE, Defaults);
        if (!TestNotNull(TEXT("Native typed assignment module created"), Node)) return false;
        Typed.System->RequestCompile(false); Typed.System->WaitForCompilationComplete(false, false);
        const FString Module = Node->GetFunctionName();
        const TArray<FString> Types = {TEXT("color"), TEXT("vec4"), TEXT("quat"), TEXT("position")};
        const TArray<TArray<FString>> Fields = {
            {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")},
            {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")},
            {TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w")},
            {TEXT("x"), TEXT("y"), TEXT("z")} };
        const TArray<TArray<double>> Desired = {{0.25,0.5,0.75,1.0},{1.0,2.0,3.0,4.0},{0.0,0.0,1.0,0.0},{12.0,-3.0,7.0}};
        TArray<TSharedPtr<FJsonValue>> TypedEdits;
        for (int32 Index = 0; Index < Variables.Num(); ++Index)
        {
            const FString InputName = TEXT("Module.") + Variables[Index].GetName().ToString();
            auto Edit = MakeFloatInput(Typed.SystemObjectPath, TEXT("ParticleSpawn"), Module, InputName, 0);
            Edit->RemoveField(TEXT("asset_path")); Edit->RemoveField(TEXT("save_asset"));
            Edit->SetStringField(TEXT("input_type"), Types[Index]);
            auto Value = MakeShared<FJsonObject>();
            for (int32 Field = 0; Field < Fields[Index].Num(); ++Field) Value->SetNumberField(Fields[Index][Field], Desired[Index][Field]);
            Edit->SetObjectField(TEXT("value"), Value);
            TypedEdits.Add(MakeShared<FJsonValueObject>(Edit));
        }
        auto TypedRequest = MakeShared<FJsonObject>();
        TypedRequest->SetStringField(TEXT("asset_path"), Typed.SystemObjectPath);
        TypedRequest->SetStringField(TEXT("analysis_id"), TEXT("approved_fixture"));
        TypedRequest->SetArrayField(TEXT("edits"), TypedEdits);
        auto TypedPlan = Call(TEXT("plan_niagara_input_batch"), TypedRequest);
        if (!TestTrue(TEXT("Color vec4 quat position native plan succeeds"), TypedPlan->GetBoolField(TEXT("success"))))
        { AddError(ResultErrorDetail(TypedPlan)); return false; }
        auto TypedApply = Call(TEXT("apply_niagara_input_batch"), ApplyArgs(TypedPlan));
        if (!TestTrue(TEXT("Color vec4 quat position native batch applies"), TypedApply->GetBoolField(TEXT("success"))))
        { AddError(ResultErrorDetail(TypedApply)); return false; }
        TestEqual(TEXT("Four typed write receipts"), TypedApply->GetArrayField(TEXT("receipts")).Num(), 4);
        for (int32 Index = 0; Index < Variables.Num(); ++Index)
        {
            auto Row = ReadInput(Typed.SystemObjectPath, TEXT("ParticleSpawn"), Module, TEXT("Module.") + Variables[Index].GetName().ToString());
            if (!TestTrue(TEXT("Typed input independently readable"), Row.IsValid() && Row->GetBoolField(TEXT("value_supported")))) return false;
            auto Actual = Row->GetObjectField(TEXT("value"));
            for (int32 Field = 0; Field < Fields[Index].Num(); ++Field)
                TestEqual(TEXT("Every typed component survives final compile"), Actual->GetNumberField(Fields[Index][Field]), Desired[Index][Field]);
        }
        TestFalse(TEXT("Typed batch does not save"), TypedApply->GetBoolField(TEXT("saved")));
        if (FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistBatchTypedFixture")))
        {
            FString Marker;
            FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
            FPaths::NormalizeDirectoryName(Project);
            if (!TestTrue(TEXT("Typed transport marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
            Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
            if (!TestTrue(TEXT("Typed transport marker binds exact trial"), Marker.Equals(Project, ESearchCase::IgnoreCase))) return false;
            const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
            const FString PackageName = TEXT("/Game/VFXForge/Tests/BatchTransport_") + Id + TEXT("/NS_BatchProbe");
            const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
            if (!TestFalse(TEXT("Typed transport never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
            UPackage* PersistedPackage = CreatePackage(*PackageName);
            PersistedPackage->MarkAsFullyLoaded();
            auto* Persisted = Cast<UNiagaraSystem>(StaticDuplicateObject(Typed.System, PersistedPackage, TEXT("NS_BatchProbe")));
            if (!TestNotNull(TEXT("Typed transport duplicate exists"), Persisted)) return false;
            Persisted->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
            Persisted->RequestCompile(false); Persisted->WaitForCompilationComplete(false, false);
            FSavePackageArgs Save;
            Save.TopLevelFlags = RF_Public | RF_Standalone;
            Save.SaveFlags = SAVE_NoError;
            if (!TestTrue(TEXT("Typed transport fixture saved"), UPackage::SavePackage(PersistedPackage, Persisted, *Filename, Save))) return false;
            auto Discovery = MakeShared<FJsonObject>();
            Discovery->SetStringField(TEXT("asset_path"), Persisted->GetPathName());
            Discovery->SetStringField(TEXT("emitter_name"), EmitterName);
            Discovery->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
            Discovery->SetStringField(TEXT("module_name"), Module);
            Discovery->SetStringField(TEXT("scope"), TEXT("isolated_numeric_transport_fixture_not_visual_certificate"));
            FString Json;
            auto Writer = TJsonWriterFactory<>::Create(&Json);
            if (!TestTrue(TEXT("Typed transport discovery serialized"), FJsonSerializer::Serialize(Discovery, Writer))) return false;
            if (!TestTrue(TEXT("Typed transport discovery saved"), FFileHelper::SaveStringToFile(Json, *(Project / TEXT("Saved") / (TEXT("Package2TypedFixture_") + Id + TEXT(".json")))))) return false;
        }
    }
    // Exercise all 32 distinct targets with native modules, not repeated writes to one input.
    {
        FModuleInputFixture Large;
        if (!TestTrue(TEXT("32-item disposable fixture valid"), Large.IsValid())) return false;
        Large.System->SetBakeOutRapidIterationOnCook(false);
        const auto Instance = Large.System->GetEmitterHandles()[0].GetInstance();
        const auto* Data = Instance.GetEmitterData();
        auto* Graph = Data ? VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource) : nullptr;
        auto* Output = Graph ? Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid()) : nullptr;
        auto* RateScript = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate"));
        if (!TestTrue(TEXT("Native SpawnRate and update output available"), Output && RateScript)) return false;
        TArray<FString> Names;
        for (int32 Index = 0; Index < 32; ++Index)
        {
            auto* Node = FNiagaraStackGraphUtilities::AddScriptModuleToStack(RateScript, *Output, INDEX_NONE,
                FString::Printf(TEXT("BatchRate%d"), Index + 1));
            if (!TestNotNull(TEXT("Native batch module created"), Node)) return false;
            Names.Add(Node->GetFunctionName());
        }
        Large.System->RequestCompile(false);
        Large.System->WaitForCompilationComplete(false, false);
        auto LargeRequest = MakeShared<FJsonObject>();
        // Ambiguous legacy display names must refuse, never choose the first module.
        // Reflection is confined to this disposable malformed fixture; no source asset is changed.
        auto* DisplayName = FindFProperty<FStrProperty>(UNiagaraNodeFunctionCall::StaticClass(), TEXT("FunctionDisplayName"));
        if (!TestNotNull(TEXT("Native display-name property available for ambiguity fixture"), DisplayName)) return false;
        auto Ordered = VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output);
        auto** DuplicateNode = Ordered.FindByPredicate([&](const UNiagaraNodeFunctionCall* Node)
        {
            return Node && Node->GetFunctionName() == Names[1];
        });
        if (!TestTrue(TEXT("Second distinct module found for ambiguity fixture"), DuplicateNode != nullptr)) return false;
        DisplayName->SetPropertyValue_InContainer(*DuplicateNode, Names[0]);
        auto AmbiguousRequest = MakeShared<FJsonObject>();
        AmbiguousRequest->SetStringField(TEXT("asset_path"), Large.SystemObjectPath);
        AmbiguousRequest->SetStringField(TEXT("analysis_id"), TEXT("approved_fixture"));
        auto AmbiguousEdit = MakeFloatInput(Large.SystemObjectPath, TEXT("EmitterUpdate"), Names[0], TEXT("Module.SpawnRate"), 99);
        AmbiguousEdit->RemoveField(TEXT("asset_path")); AmbiguousEdit->RemoveField(TEXT("save_asset"));
        AmbiguousRequest->SetArrayField(TEXT("edits"), {MakeShared<FJsonValueObject>(AmbiguousEdit)});
        auto AmbiguousResult = Call(TEXT("plan_niagara_input_batch"), AmbiguousRequest);
        DisplayName->SetPropertyValue_InContainer(*DuplicateNode, Names[1]);
        TestFalse(TEXT("Ambiguous module refuses plan"), AmbiguousResult->GetBoolField(TEXT("success")));
        TestEqual(TEXT("Ambiguous module keeps existing code"), AmbiguousResult->GetStringField(TEXT("error_code")), FString(TEXT("TARGET_AMBIGUOUS")));
        TestEqual(TEXT("Ambiguous module suggests inspection"), AmbiguousResult->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("get_niagara_module_inputs")));
        TestTrue(TEXT("Ambiguous candidates bounded"), AmbiguousResult->GetArrayField(TEXT("valid_candidates")).Num() <= 10);
        LargeRequest->SetStringField(TEXT("asset_path"), Large.SystemObjectPath);
        LargeRequest->SetStringField(TEXT("analysis_id"), TEXT("approved_fixture"));
        TArray<TSharedPtr<FJsonValue>> Edits;
        for (int32 Index = 0; Index < Names.Num(); ++Index)
        {
            auto Edit = MakeFloatInput(Large.SystemObjectPath, TEXT("EmitterUpdate"), Names[Index], TEXT("Module.SpawnRate"), Index + 1);
            Edit->RemoveField(TEXT("asset_path")); Edit->RemoveField(TEXT("save_asset"));
            Edits.Add(MakeShared<FJsonValueObject>(Edit));
        }
        LargeRequest->SetArrayField(TEXT("edits"), Edits);
        auto LargePlan = Call(TEXT("plan_niagara_input_batch"), LargeRequest);
        if (!TestTrue(TEXT("32 distinct native inputs plan successfully"), LargePlan->GetBoolField(TEXT("success"))))
        {
            AddError(ResultErrorDetail(LargePlan)); return false;
        }
        TestEqual(TEXT("Plan includes exactly32 targets"), LargePlan->GetArrayField(TEXT("edits")).Num(), 32);
        auto LargeApply = Call(TEXT("apply_niagara_input_batch"), ApplyArgs(LargePlan));
        if (!TestTrue(TEXT("32-item native batch applies"), LargeApply->GetBoolField(TEXT("success"))))
        {
            AddError(ResultErrorDetail(LargeApply)); return false;
        }
        TestEqual(TEXT("32 successful write receipts"), LargeApply->GetArrayField(TEXT("receipts")).Num(), 32);
        for (int32 Index = 0; Index < Names.Num(); ++Index)
        {
            double Actual = 0;
            TestTrue(TEXT("Each batch value independently readable"),
                ReadReportedFloat(ReadInput(Large.SystemObjectPath, TEXT("EmitterUpdate"), Names[Index], TEXT("Module.SpawnRate")), Actual));
            TestEqual(TEXT("Every target survives final compile"), Actual, double(Index + 1));
        }
        TestFalse(TEXT("32-item batch never saves"), LargeApply->GetBoolField(TEXT("saved")));
    }
    for (int32 Index = 0; Index < 8; ++Index)
    {
        auto CapacityPlan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 2, BeforeSecond + 2));
        if (!TestTrue(TEXT("Capacity admits each of8 plans"), CapacityPlan->GetBoolField(TEXT("success")))) return false;
    }
    TestEqual(TEXT("Ninth concurrent plan refused"), Call(TEXT("plan_niagara_input_batch"), Request(1, 2))->GetStringField(TEXT("error_code")), FString(TEXT("GUARD_CAPACITY")));
    TestTrue(TEXT("Capacity refusal does not write"), Values(BeforeFirst + 1, BeforeSecond + 1));
    VFXForgeNiagaraInputGuard::Shutdown();
    Plan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 2, BeforeSecond + 2));
    if (!TestTrue(TEXT("Recovery plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    VFXForgeNiagaraInputGuard::InjectBatchFailureForTests(1, false);
    auto Failed = Call(TEXT("apply_niagara_input_batch"), ApplyArgs(Plan));
    VFXForgeNiagaraInputGuard::InjectBatchFailureForTests(INDEX_NONE, false);
    TestFalse(TEXT("Mid-batch failure is not success"), Failed->GetBoolField(TEXT("success")));
    TestEqual(TEXT("Verified recovery reported"), Failed->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_APPLY_ROLLED_BACK")));
    TestTrue(TEXT("Recovery actually restores both inputs"), Values(BeforeFirst + 1, BeforeSecond + 1));
    Plan = Call(TEXT("plan_niagara_input_batch"), Request(BeforeFirst + 3, BeforeSecond + 3));
    if (!TestTrue(TEXT("Failed-recovery plan succeeds"), Plan->GetBoolField(TEXT("success")))) return false;
    VFXForgeNiagaraInputGuard::InjectBatchFailureForTests(1, true);
    Failed = Call(TEXT("apply_niagara_input_batch"), ApplyArgs(Plan));
    VFXForgeNiagaraInputGuard::InjectBatchFailureForTests(INDEX_NONE, false);
    TestEqual(TEXT("Recovery failure not hidden"), Failed->GetStringField(TEXT("error_code")), FString(TEXT("BATCH_ROLLBACK_FAILED")));
    TestFalse(TEXT("Recovery failure never success"), Failed->GetBoolField(TEXT("success")));
    TestFalse(TEXT("Recovery flag is truthful"), Failed->GetBoolField(TEXT("rollback_succeeded")));
    VFXForgeNiagaraInputGuard::Shutdown();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraEditSafetyTest,
    "VFXForge.Niagara.EditSafety", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraEditSafetyTest::RunTest(const FString&)
{
    using namespace VFXForgeNiagaraModuleInputTest;
    FModuleInputFixture Fixture;
    if (!Fixture.IsValid()) return false;
    auto* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
    if (!TestNotNull(TEXT("Real native editor subsystem available"), Editors)) return false;
    struct FRegisteredFixtureEditor final : IAssetEditorInstance
    {
        bool Focused = false, Closed = false;
        FName GetEditorName() const override { return TEXT("NiagaraEditor"); }
        void FocusWindow(UObject*) override { Focused = true; }
        bool CloseWindow(EAssetEditorCloseReason) override { Closed = true; return false; }
        bool IsPrimaryEditor() const override { return true; }
        void InvokeTab(const FTabId&) override {}
        TSharedPtr<FTabManager> GetAssociatedTabManager() override { return nullptr; }
        double GetLastActivationTime() override { return 0; }
        void RemoveEditingAsset(UObject*) override {}
    } Registered;
    TSharedPtr<FJsonObject> Result;
    TestTrue(TEXT("Closed target permitted"), VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*Fixture.System, Result));
    const bool CompileForEditBefore = Fixture.System->GetCompileForEdit();
    Editors->NotifyAssetOpened(Fixture.System, &Registered);
    ON_SCOPE_EXIT { Editors->NotifyAssetClosed(Fixture.System, &Registered); };
    VFXForgeNiagaraModuleTarget::FResolvedSystem Resolved;
    TestFalse(TEXT("Writer resolver refuses registered editor"), VFXForgeNiagaraModuleTarget::ResolveSystemForEdit(Fixture.SystemObjectPath, Resolved, Result));
    TestEqual(TEXT("Actionable refusal code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NIAGARA_EDITOR_OPEN")));
    TestEqual(TEXT("Refusal preserves compile mode"), Fixture.System->GetCompileForEdit(), CompileForEditBefore);
    FVFXForgeNiagaraInspection::FModuleInputQuery Query; Query.AssetPath = Fixture.SystemObjectPath;
    TestTrue(TEXT("Module inspection remains available"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result));

    TestFalse(TEXT("Opt-in still refuses missing native VM"), VFXForgeNiagaraModuleTarget::CheckSystemEditorAccess(*Fixture.System, true, false, Result));
    TestEqual(TEXT("Missing VM is explicit"), Result->GetStringField(TEXT("error_code")), FString(TEXT("LIVE_VIEW_MODEL_UNAVAILABLE")));
    auto VM = MakeShared<FNiagaraSystemViewModel>(); FNiagaraSystemViewModelOptions Options;
    Options.bCanAutoCompile = false; Options.bCanSimulate = false; Options.MessageLogGuid = FGuid::NewGuid();
    VM->Initialize(*Fixture.System, Options); Fixture.System->WaitForCompilationComplete(false, false);
    TestTrue(TEXT("Exact active native VM accepted"), VFXForgeNiagaraModuleTarget::CheckSystemEditorAccess(*Fixture.System, true, false, Result));
    Fixture.System->MarkPackageDirty();
    TestFalse(TEXT("Dirty artist package is not implicitly saved"), VFXForgeNiagaraModuleTarget::CheckSystemEditorAccess(*Fixture.System, true, true, Result));
    const auto Target = FindFloatInput(Fixture.SystemObjectPath, true);
    if (TestTrue(TEXT("Live input target"), Target.bFound))
    {
        auto Write = MakeInput(Fixture.SystemObjectPath, Target.Stage, Target.ModuleName, Target.InputName, TEXT("float"), MakeShared<FJsonValueNumber>(2.5));
        Write->SetBoolField(TEXT("allow_live_editor"), true);
        TestTrue(TEXT("Writer edits while registered native model stays open"), FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Write, Result));
        TestTrue(TEXT("Live visibility query"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result));
        int32 Mapped = 0;
        for (const auto& E : Result->GetArrayField(TEXT("emitters")))
            for (const auto& Stage : E->AsObject()->GetArrayField(TEXT("stages")))
                for (const auto& M : Stage->AsObject()->GetArrayField(TEXT("modules")))
                    for (const auto& I : M->AsObject()->GetArrayField(TEXT("inputs")))
                        if (I->AsObject()->GetStringField(TEXT("stack_visibility_source")) == TEXT("live_editor_stack_filters")) ++Mapped;
        TestTrue(TEXT("Actual native inputs mapped to live stack"), Mapped > 0);
    }

    auto RendererWrite = MakeShared<FJsonObject>();
    RendererWrite->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
    RendererWrite->SetStringField(TEXT("emitter_name"), Fixture.System->GetEmitterHandles()[0].GetName().ToString());
    RendererWrite->SetNumberField(TEXT("renderer_index"), 0);
    RendererWrite->SetStringField(TEXT("property_name"), TEXT("SubImageSize"));
    auto Size = MakeShared<FJsonObject>(); Size->SetNumberField(TEXT("x"), 2); Size->SetNumberField(TEXT("y"), 3);
    RendererWrite->SetObjectField(TEXT("value"), Size); RendererWrite->SetBoolField(TEXT("save_asset"), false);
    TestFalse(TEXT("Renderer default still refuses open editor"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(RendererWrite, Result));
    RendererWrite->SetBoolField(TEXT("allow_live_editor"), true);
    TestTrue(TEXT("Renderer edits through active native model"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(RendererWrite, Result));
    auto* Sprite = Cast<UNiagaraSpriteRendererProperties>(Fixture.System->GetEmitterHandles()[0].GetInstance().GetEmitterData()->GetRenderers()[0]);
    if (TestNotNull(TEXT("Live sprite renderer"), Sprite)) TestEqual(TEXT("Live renderer readback"), Sprite->SubImageSize, FVector2D(2, 3));
    TestFalse(TEXT("No focus stolen"), Registered.Focused);
    TestFalse(TEXT("No editor closed"), Registered.Closed);
    AddInfo(TEXT("Native subsystem registration fixture; real tab and capture verification remain separate live acceptance."));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
