#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_Niagara.h"
#include "GraphEditor.h"
#include "SGraphNode.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "VFXForgeTestProjectGuard.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOp.h"
#include "NiagaraNodeParameterMapGet.h"
#include "NiagaraNodeParameterMapSet.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeInput.h"
#include "EdGraph/EdGraphPin.h"
#include "NiagaraNodeReroute.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSettings.h"
#include "NiagaraScalabilitySettings.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraSimulationStageBase.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraReadPin.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeNiagaraStructureTest
{
const TCHAR* const ModuleSpawnRate =
	TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate");
const TCHAR* const ModuleEmitterState =
	TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState");
const TCHAR* const ModuleScaleColor =
	TEXT("/Niagara/Modules/Update/Color/ScaleColor.ScaleColor");
const TCHAR* const ModuleScaleSpriteSize =
	TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize");
const TCHAR* const ModuleColor =
	TEXT("/Niagara/Modules/Update/Color/Color.Color");
const TCHAR* const ModuleSolveForcesAndVelocity =
	TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity");
const TCHAR* const ModuleGravityForce =
	TEXT("/Niagara/Modules/Update/Forces/GravityForce.GravityForce");
const TCHAR* const ModuleInitializeParticle =
	TEXT("/Niagara/Modules/Spawn/Initialization/InitializeParticle.InitializeParticle");
const TCHAR* const ModuleSystemLifeCycle =
	TEXT("/Niagara/Modules/System/SystemLifeCycle.SystemLifeCycle");

struct FPersistenceMountPoint
{
	FString RootPath;
	FString ContentPath;
	bool bMounted = false;

	FPersistenceMountPoint(const FString& InRoot, const FString& InContent)
		: RootPath(InRoot), ContentPath(InContent)
	{
		bMounted = FPackageName::RegisterMountPoint(RootPath, ContentPath).IsValid();
	}
};

inline bool ValidatePersistenceId(FAutomationTestBase& Test, FString& OutId)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("ForgePersistenceTests")))
	{
		Test.AddError(TEXT("ForgePersistenceTests command-line flag is required."));
		return false;
	}

	if (!FParse::Value(FCommandLine::Get(), TEXT("ForgePersistenceId="), OutId) || OutId.Len() != 32)
	{
		Test.AddError(TEXT("ForgePersistenceId must be a 32-hex character string."));
		return false;
	}

	bool bNonZero = false;
	for (TCHAR Ch : OutId)
	{
		if (!FChar::IsHexDigit(Ch))
		{
			Test.AddError(FString::Printf(TEXT("ForgePersistenceId contains non-hex char: %c"), Ch));
			return false;
		}
		if (Ch != '0')
		{
			bNonZero = true;
		}
	}
	if (!bNonZero)
	{
		Test.AddError(TEXT("ForgePersistenceId must be non-zero."));
		return false;
	}
	return true;
}

inline bool ValidatePersistenceRunnerWorld(FAutomationTestBase& Test, UWorld*& OutWorld)
{
	if (!VFXForgeTestProjectGuard::RequireApprovedSandbox(Test)) return false;
	if (!GEditor)
	{
		Test.AddError(TEXT("GEditor is not available."));
		return false;
	}
	OutWorld = GEditor->GetEditorWorldContext().World();
	if (!OutWorld)
	{
		Test.AddError(TEXT("No active editor world available."));
		return false;
	}
	const FString WorldPkgName = OutWorld->GetPackage()->GetName();
	if (WorldPkgName != TEXT("/Engine/Maps/Entry") || OutWorld->GetPackage()->IsDirty())
	{
		Test.AddError(FString::Printf(TEXT("Current runner world must be /Engine/Maps/Entry, got: %s"), *WorldPkgName));
		return false;
	}
	return true;
}

inline FString GetErrorMessageOnFailure(const TSharedPtr<FJsonObject>& Result, bool bSuccess)
{
	if (bSuccess || !Result.IsValid())
	{
		return TEXT("None");
	}
	FString Message;
	Result->TryGetStringField(TEXT("error_message"), Message);
	return Message.IsEmpty() ? TEXT("Unknown error") : Message;
}

inline bool GetRequiredJsonStringField(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Obj, const FString& FieldName, FString& OutVal)
{
	if (!Obj.IsValid() || !Obj->TryGetStringField(FieldName, OutVal) || OutVal.IsEmpty())
	{
		Test.AddError(FString::Printf(TEXT("Required JSON string field '%s' missing or empty."), *FieldName));
		return false;
	}
	return true;
}

inline bool GetRequiredJsonBoolField(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Obj, const FString& FieldName, bool& OutVal)
{
	if (!Obj.IsValid() || !Obj->TryGetBoolField(FieldName, OutVal))
	{
		Test.AddError(FString::Printf(TEXT("Required JSON bool field '%s' missing."), *FieldName));
		return false;
	}
	return true;
}

inline bool GetRequiredJsonNumberField(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Obj, const FString& FieldName, double& OutVal)
{
	if (!Obj.IsValid() || !Obj->TryGetNumberField(FieldName, OutVal))
	{
		Test.AddError(FString::Printf(TEXT("Required JSON number field '%s' missing."), *FieldName));
		return false;
	}
	return true;
}

inline bool GetRequiredJsonObject(FAutomationTestBase& Test, const TSharedPtr<FJsonValue>& Val, const TSharedPtr<FJsonObject>*& OutObj, const FString& Context)
{
	if (!Val.IsValid() || !Val->TryGetObject(OutObj) || !OutObj || !(*OutObj).IsValid())
	{
		Test.AddError(FString::Printf(TEXT("Required JSON object missing or malformed: %s"), *Context));
		return false;
	}
	return true;
}

struct FFixture
{
	FString ScratchFolder;
	UPackage* SystemPackage = nullptr;
	UPackage* EmitterPackage = nullptr;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* SourceEmitter = nullptr;

	FFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/StructureScratch_%s"), *Unique);

		SystemPackage = CreatePackage(*(ScratchFolder / TEXT("NS_StructureProbe")));
		EmitterPackage = CreatePackage(*(ScratchFolder / TEXT("NE_Source")));
		if (!SystemPackage || !EmitterPackage)
		{
			return;
		}
		SystemPackage->MarkAsFullyLoaded();
		EmitterPackage->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			SystemPackage, TEXT("NS_StructureProbe"), RF_Public | RF_Standalone | RF_Transactional);
		SourceEmitter = NewObject<UNiagaraEmitter>(
			EmitterPackage, TEXT("NE_Source"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System || !SourceEmitter)
		{
			return;
		}

		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		UNiagaraEmitterFactoryNew::InitializeEmitter(
			SourceEmitter, /*bAddDefaultModulesAndRenderers=*/false);
	}

	~FFixture()
	{
		for (UPackage* Package : { SystemPackage, EmitterPackage })
		{
			if (Package)
			{
				Package->SetDirtyFlag(false);
				Package->ClearFlags(RF_Public | RF_Standalone);
			}
		}
		if (System) System->ClearFlags(RF_Public | RF_Standalone);
		if (SourceEmitter) SourceEmitter->ClearFlags(RF_Public | RF_Standalone);
		CollectGarbage(RF_NoFlags);

		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return SystemPackage && EmitterPackage && System && SourceEmitter;
	}

	bool AttachSource(const FString& HandleName)
	{
		if (!IsValid())
		{
			return false;
		}
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System,
			*SourceEmitter,
			SourceEmitter->GetExposedVersion().VersionGuid,
			/*bCreateCopy=*/true);
		FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
		if (!Handle)
		{
			return false;
		}
		Handle->SetName(FName(*HandleName), *System);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
		return true;
	}

	int32 ModuleCount(const FString& HandleName, const ENiagaraScriptUsage Usage) const
	{
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (!Handle.GetName().ToString().Equals(HandleName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
			UNiagaraNodeOutput* Output = Source && Source->NodeGraph
				? Source->NodeGraph->FindEquivalentOutputNode(Usage, FGuid())
				: nullptr;
			return Output
				? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output).Num()
				: INDEX_NONE;
		}
		return INDEX_NONE;
	}

	TArray<UNiagaraNodeFunctionCall*> Modules(
		const FString& HandleName,
		const ENiagaraScriptUsage Usage) const
	{
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (!Handle.GetName().ToString().Equals(HandleName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
			UNiagaraNodeOutput* Output = Source && Source->NodeGraph
				? Source->NodeGraph->FindEquivalentOutputNode(Usage, FGuid())
				: nullptr;
			return Output
				? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output)
				: TArray<UNiagaraNodeFunctionCall*>();
		}
		return {};
	}

	int32 RendererCount(const FString& HandleName) const
	{
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (!Handle.GetName().ToString().Equals(HandleName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			return Data ? Data->GetRenderers().Num() : INDEX_NONE;
		}
		return INDEX_NONE;
	}
};

struct FCreationFixture
{
	FString ScratchFolder;
	TArray<TObjectPtr<UObject>> CreatedAssets;

	FCreationFixture()
	{
		ScratchFolder = FString::Printf(
			TEXT("/Game/VFXForge/Tests/CreationScratch_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	~FCreationFixture()
	{
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			UObject* Asset = CreatedAssets[Index].Get();
			if (!Asset)
			{
				continue;
			}
			if (UPackage* Package = Asset->GetOutermost())
			{
				Package->SetDirtyFlag(false);
			}
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->Rename(
				nullptr,
				GetTransientPackage(),
				REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Asset->MarkAsGarbage();
		}
		CreatedAssets.Reset();
		CollectGarbage(RF_NoFlags);

		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	template <typename TAsset>
	TAsset* Track(const FString& ObjectPath)
	{
		TAsset* Asset = LoadObject<TAsset>(nullptr, *ObjectPath);
		if (Asset)
		{
			CreatedAssets.Add(Asset);
		}
		return Asset;
	}
};

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
	return Code;
}

const TSharedPtr<FJsonObject>* FindTool(
	const TSharedRef<FJsonObject>& Describe,
	const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		FString Name;
		if (Value.IsValid() && Value->TryGetObject(Tool) && Tool
			&& (*Tool)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
		{
			return Tool;
		}
	}
	return nullptr;
}
} // namespace VFXForgeNiagaraStructureTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateAndAssembleTest,
	"VFXForge.Niagara.StructureCreateAndAssemble",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateAndAssembleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FCreationFixture Fixture;
	const FString SystemPackagePath = Fixture.ScratchFolder / TEXT("NS_Generic");
	const FString SystemObjectPath = SystemPackagePath + TEXT(".NS_Generic");
	const FString EmitterPackagePath = Fixture.ScratchFolder / TEXT("NE_DefaultSprite");
	const FString EmitterObjectPath = EmitterPackagePath + TEXT(".NE_DefaultSprite");

	TSharedRef<FJsonObject> CreateSystemInput = MakeShared<FJsonObject>();
	CreateSystemInput->SetStringField(TEXT("asset_path"), SystemPackagePath);
	CreateSystemInput->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	TestTrue(
		TEXT("CreateSystem succeeds in memory"),
		FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSystemInput, Result));
	TestTrue(TEXT("CreateSystem reports success"), Succeeded(Result));
	UNiagaraSystem* System = Fixture.Track<UNiagaraSystem>(SystemObjectPath);
	if (!TestNotNull(TEXT("The created System resolves by object path"), System))
	{
		return false;
	}
	TestEqual(TEXT("A new generic System starts with no emitters"), System->GetEmitterHandles().Num(), 0);
	TestNotNull(TEXT("System Spawn script exists"), System->GetSystemSpawnScript());
	TestNotNull(TEXT("System Update script exists"), System->GetSystemUpdateScript());

	TSharedRef<FJsonObject> CreateEmitterInput = MakeShared<FJsonObject>();
	CreateEmitterInput->SetStringField(TEXT("asset_path"), EmitterPackagePath);
	CreateEmitterInput->SetBoolField(TEXT("add_default_modules_and_renderer"), true);
	CreateEmitterInput->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(
		TEXT("CreateEmitter creates the default sprite starter in memory"),
		FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitterInput, Result));
	TestTrue(TEXT("CreateEmitter reports success"), Succeeded(Result));
	UNiagaraEmitter* Emitter = Fixture.Track<UNiagaraEmitter>(EmitterObjectPath);
	if (!TestNotNull(TEXT("The created Emitter resolves by object path"), Emitter))
	{
		return false;
	}
	const FGuid VersionGuid = Emitter->GetExposedVersion().VersionGuid;
	const FVersionedNiagaraEmitterData* EmitterData = Emitter->GetEmitterData(VersionGuid);
	TestTrue(TEXT("The created Emitter has a valid exposed version"), VersionGuid.IsValid());
	if (!TestNotNull(TEXT("The created Emitter exposes versioned data"), EmitterData))
	{
		return false;
	}
	TestTrue(TEXT("The default sprite starter owns a renderer"), EmitterData->GetRenderers().Num() > 0);
	bool bHasRenderableSprite = false;
	for (const UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
	{
		const UNiagaraSpriteRendererProperties* Sprite =
			Cast<UNiagaraSpriteRendererProperties>(Renderer);
		bHasRenderableSprite = bHasRenderableSprite || (Sprite && Sprite->Material);
	}
	TestTrue(TEXT("The default sprite starter owns a sprite renderer with a material"), bHasRenderableSprite);

	TSharedRef<FJsonObject> AddInput = MakeShared<FJsonObject>();
	AddInput->SetStringField(TEXT("asset_path"), SystemObjectPath);
	AddInput->SetStringField(TEXT("source_emitter_path"), EmitterObjectPath);
	AddInput->SetStringField(TEXT("emitter_name"), TEXT("Starter"));
	AddInput->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(
		TEXT("The newly created emitter attaches to the newly created System"),
		FVFXForgeNiagaraStructureOperations::AddEmitter(AddInput, Result));
	TestTrue(TEXT("The assembled System compiles"), Succeeded(Result));
	TestEqual(TEXT("The assembled System has one emitter"), System->GetEmitterHandles().Num(), 1);
	if (System->GetEmitterHandles().Num() == 1)
	{
		TestEqual(
			TEXT("The attached handle uses the requested name"),
			System->GetEmitterHandles()[0].GetName().ToString(),
			FString(TEXT("Starter")));
	}

	const FString EmptyEmitterPackagePath = Fixture.ScratchFolder / TEXT("NE_Empty");
	const FString EmptyEmitterObjectPath = EmptyEmitterPackagePath + TEXT(".NE_Empty");
	TSharedRef<FJsonObject> EmptyEmitterInput = MakeShared<FJsonObject>();
	EmptyEmitterInput->SetStringField(TEXT("asset_path"), EmptyEmitterPackagePath);
	EmptyEmitterInput->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	EmptyEmitterInput->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("CreateEmitter also supports an empty editable skeleton"),
		FVFXForgeNiagaraStructureOperations::CreateEmitter(EmptyEmitterInput, Result));
	UNiagaraEmitter* EmptyEmitter = Fixture.Track<UNiagaraEmitter>(EmptyEmitterObjectPath);
	if (!TestNotNull(TEXT("The empty Emitter resolves by object path"), EmptyEmitter))
	{
		return false;
	}
	const FGuid EmptyVersionGuid = EmptyEmitter->GetExposedVersion().VersionGuid;
	const FVersionedNiagaraEmitterData* EmptyData = EmptyEmitter->GetEmitterData(EmptyVersionGuid);
	if (!TestNotNull(TEXT("The empty Emitter exposes versioned data"), EmptyData))
	{
		return false;
	}
	TestEqual(TEXT("The empty Emitter has no renderer"), EmptyData->GetRenderers().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateRefusalTest,
	"VFXForge.Niagara.StructureCreateRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FCreationFixture Fixture;
	const FString PackagePath = Fixture.ScratchFolder / TEXT("NS_Unique");
	const FString ObjectPath = PackagePath + TEXT(".NS_Unique");

	TSharedRef<FJsonObject> Valid = MakeShared<FJsonObject>();
	Valid->SetStringField(TEXT("asset_path"), PackagePath);
	Valid->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("The first create succeeds"),
		FVFXForgeNiagaraStructureOperations::CreateSystem(Valid, Result));
	UNiagaraSystem* Created = Fixture.Track<UNiagaraSystem>(ObjectPath);
	if (!TestNotNull(TEXT("The first System exists"), Created))
	{
		return false;
	}

	Result.Reset();
	TestFalse(TEXT("A duplicate destination is refused"),
		FVFXForgeNiagaraStructureOperations::CreateSystem(Valid, Result));
	TestEqual(TEXT("Duplicate destination error"), ErrorCode(Result), FString(TEXT("ASSET_ALREADY_EXISTS")));
	TestEqual(TEXT("The original System remains intact"),
		LoadObject<UNiagaraSystem>(nullptr, *ObjectPath), Created);

	TSharedRef<FJsonObject> MismatchedObject = MakeShared<FJsonObject>();
	MismatchedObject->SetStringField(
		TEXT("asset_path"), Fixture.ScratchFolder / TEXT("NS_Mismatch.NotTheAssetName"));
	MismatchedObject->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("A mismatched object path is refused"),
		FVFXForgeNiagaraStructureOperations::CreateSystem(MismatchedObject, Result));
	TestEqual(TEXT("Mismatched object path error"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> CoercedBool = MakeShared<FJsonObject>();
	CoercedBool->SetStringField(TEXT("asset_path"), Fixture.ScratchFolder / TEXT("NS_BadBool"));
	CoercedBool->SetStringField(TEXT("save_asset"), TEXT("false"));
	Result.Reset();
	TestFalse(TEXT("A string save flag is refused rather than coerced"),
		FVFXForgeNiagaraStructureOperations::CreateSystem(CoercedBool, Result));
	TestEqual(TEXT("String save flag error"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> MissingTemplateChoice = MakeShared<FJsonObject>();
	MissingTemplateChoice->SetStringField(TEXT("asset_path"), Fixture.ScratchFolder / TEXT("NE_MissingChoice"));
	MissingTemplateChoice->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("Emitter creation requires an explicit template choice"),
		FVFXForgeNiagaraStructureOperations::CreateEmitter(MissingTemplateChoice, Result));
	TestEqual(TEXT("Missing template choice error"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAddEmitterTest,
	"VFXForge.Niagara.StructureAddEmitter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAddEmitterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not create the add-emitter fixture."));
		return false;
	}

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("source_emitter_path"), Fixture.SourceEmitter->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("Added"));
	Input->SetBoolField(TEXT("save_asset"), false);

	TSharedPtr<FJsonObject> Result;
	const bool bCall = FVFXForgeNiagaraStructureOperations::AddEmitter(Input, Result);
	TestTrue(TEXT("AddEmitter returns true"), bCall);
	TestTrue(TEXT("AddEmitter reports success"), Succeeded(Result));
	TestEqual(TEXT("Exactly one emitter is present"), Fixture.System->GetEmitterHandles().Num(), 1);
	if (Fixture.System->GetEmitterHandles().Num() == 1)
	{
		TestEqual(
			TEXT("The requested handle name is used"),
			Fixture.System->GetEmitterHandles()[0].GetName().ToString(),
			FString(TEXT("Added")));
	}
	TestTrue(TEXT("The in-memory edit marks the package dirty"), Fixture.SystemPackage->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCloneEmitterInstanceTest,
	"VFXForge.Niagara.StructureCloneEmitterInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCloneEmitterInstanceTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Authored")))
	{
		AddError(TEXT("Could not create the clone-emitter fixture."));
		return false;
	}

	TSharedRef<FJsonObject> AddModuleInput = MakeShared<FJsonObject>();
	AddModuleInput->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	AddModuleInput->SetStringField(TEXT("emitter_name"), TEXT("Authored"));
	AddModuleInput->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddModuleInput->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddModuleInput->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(
		TEXT("The source instance receives an authored module"),
		FVFXForgeNiagaraStructureOperations::AddModule(AddModuleInput, Result)))
	{
		return false;
	}

	FNiagaraEmitterHandle* SourceHandle = Fixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& Handle)
		{
			return Handle.GetName().ToString().Equals(TEXT("Authored"), ESearchCase::IgnoreCase);
		});
	if (!SourceHandle)
	{
		AddError(TEXT("Could not resolve the authored source handle."));
		return false;
	}
	const FGuid SourceId = SourceHandle->GetId();
	const FVersionedNiagaraEmitter SourceInstance = SourceHandle->GetInstance();
	FVersionedNiagaraEmitterData* SourceData = SourceInstance.Emitter ? SourceInstance.GetEmitterData() : nullptr;
	if (!SourceData)
	{
		AddError(TEXT("The authored source handle has no emitter data."));
		return false;
	}
	UNiagaraSpriteRendererProperties* Renderer = NewObject<UNiagaraSpriteRendererProperties>(
		SourceInstance.Emitter, NAME_None, RF_Transactional);
	SourceInstance.Emitter->AddRenderer(Renderer, SourceInstance.Version);
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	TSharedRef<FJsonObject> StaleInput = MakeShared<FJsonObject>();
	StaleInput->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	StaleInput->SetStringField(TEXT("source_emitter_name"), TEXT("Authored"));
	StaleInput->SetStringField(
		TEXT("expected_source_emitter_handle_id"),
		FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	StaleInput->SetStringField(TEXT("emitter_name"), TEXT("StaleClone"));
	StaleInput->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(
		TEXT("A stale source handle id is refused"),
		FVFXForgeNiagaraStructureOperations::CloneEmitterInstance(StaleInput, Result));
	TestEqual(TEXT("A stale request adds nothing"), Fixture.System->GetEmitterHandles().Num(), 1);

	TSharedRef<FJsonObject> CloneInput = MakeShared<FJsonObject>();
	CloneInput->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	CloneInput->SetStringField(TEXT("source_emitter_name"), TEXT("Authored"));
	CloneInput->SetStringField(
		TEXT("expected_source_emitter_handle_id"),
		SourceId.ToString(EGuidFormats::DigitsWithHyphens));
	CloneInput->SetStringField(TEXT("emitter_name"), TEXT("AuthoredClone"));
	CloneInput->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	const bool bCall = FVFXForgeNiagaraStructureOperations::CloneEmitterInstance(CloneInput, Result);
	TestTrue(TEXT("CloneEmitterInstance returns true"), bCall);
	TestTrue(TEXT("CloneEmitterInstance reports success"), Succeeded(Result));
	TestEqual(TEXT("The clone adds exactly one handle"), Fixture.System->GetEmitterHandles().Num(), 2);
	TestEqual(
		TEXT("The cloned module stack matches the authored instance"),
		Fixture.ModuleCount(TEXT("AuthoredClone"), ENiagaraScriptUsage::ParticleUpdateScript),
		Fixture.ModuleCount(TEXT("Authored"), ENiagaraScriptUsage::ParticleUpdateScript));
	TestEqual(
		TEXT("The cloned renderer stack matches the authored instance"),
		Fixture.RendererCount(TEXT("AuthoredClone")),
		Fixture.RendererCount(TEXT("Authored")));

	const FNiagaraEmitterHandle* CloneHandle = Fixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& Handle)
		{
			return Handle.GetName().ToString().Equals(TEXT("AuthoredClone"), ESearchCase::IgnoreCase);
		});
	TestTrue(
		TEXT("The clone owns a distinct emitter object"),
		CloneHandle
		&& CloneHandle->GetInstance().Emitter
		&& CloneHandle->GetInstance().Emitter != SourceInstance.Emitter);
	TestFalse(TEXT("Compilation is complete"), Fixture.System->HasOutstandingCompilationRequests());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCopyEmitterInstanceBetweenSystemsTest,
	"VFXForge.Niagara.StructureCopyEmitterInstanceBetweenSystems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCopyEmitterInstanceBetweenSystemsTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture SourceFixture;
	FFixture DestinationFixture;
	if (!SourceFixture.IsValid() || !DestinationFixture.IsValid() || !SourceFixture.AttachSource(TEXT("Authored")))
	{
		AddError(TEXT("Could not create the cross-system copy fixtures."));
		return false;
	}

	TSharedRef<FJsonObject> AddModuleInput = MakeShared<FJsonObject>();
	AddModuleInput->SetStringField(TEXT("asset_path"), SourceFixture.System->GetPathName());
	AddModuleInput->SetStringField(TEXT("emitter_name"), TEXT("Authored"));
	AddModuleInput->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddModuleInput->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddModuleInput->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Source supports an authored module"), FVFXForgeNiagaraStructureOperations::AddModule(AddModuleInput, Result)))
	{
		return false;
	}

	FNiagaraEmitterHandle* SourceHandle = SourceFixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& Handle) { return Handle.GetName().ToString().Equals(TEXT("Authored"), ESearchCase::IgnoreCase); });
	if (!SourceHandle)
	{
		AddError(TEXT("Could not resolve the source fixture handle."));
		return false;
	}
	const FVersionedNiagaraEmitter SourceInstance = SourceHandle->GetInstance();
	UNiagaraSpriteRendererProperties* Renderer = SourceInstance.Emitter
		? NewObject<UNiagaraSpriteRendererProperties>(SourceInstance.Emitter, NAME_None, RF_Transactional)
		: nullptr;
	if (!Renderer)
	{
		AddError(TEXT("Could not add the source fixture renderer."));
		return false;
	}
	SourceInstance.Emitter->AddRenderer(Renderer, SourceInstance.Version);
	SourceFixture.System->RequestCompile(false, nullptr, nullptr);
	SourceFixture.System->WaitForCompilationComplete(false, false);
	SourceFixture.SystemPackage->SetDirtyFlag(false);
	DestinationFixture.SystemPackage->SetDirtyFlag(false);

	auto MakeInput = [&SourceFixture, &DestinationFixture, SourceHandle](const FString& DestinationName)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("source_asset_path"), SourceFixture.System->GetPathName());
		Input->SetStringField(TEXT("source_emitter_name"), TEXT("Authored"));
		Input->SetStringField(TEXT("expected_source_emitter_handle_id"), SourceHandle->GetId().ToString(EGuidFormats::DigitsWithHyphens));
		Input->SetStringField(TEXT("destination_asset_path"), DestinationFixture.System->GetPathName());
		Input->SetStringField(TEXT("emitter_name"), DestinationName);
		Input->SetBoolField(TEXT("save_asset"), false);
		return Input;
	};

	TSharedRef<FJsonObject> StaleInput = MakeInput(TEXT("Copied"));
	StaleInput->SetStringField(TEXT("expected_source_emitter_handle_id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	TestFalse(TEXT("A stale source GUID is refused"), FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(StaleInput, Result));
	TestEqual(TEXT("Stale input error"), ErrorCode(Result), FString(TEXT("STALE_EMITTER_HANDLE")));

	TSharedRef<FJsonObject> SameInput = MakeInput(TEXT("SameSystem"));
	SameInput->SetStringField(TEXT("destination_asset_path"), SourceFixture.System->GetPathName());
	TestFalse(TEXT("A same-system copy is refused"), FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(SameInput, Result));
	TestEqual(TEXT("Same-system error"), ErrorCode(Result), FString(TEXT("SAME_SYSTEM_UNSUPPORTED")));

	TSharedRef<FJsonObject> CopyInput = MakeInput(TEXT("Copied"));
	TestTrue(TEXT("Cross-system instance copy succeeds"), FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(CopyInput, Result));
	TestTrue(TEXT("Cross-system result reports success"), Succeeded(Result));
	TestFalse(TEXT("Source package remains clean"), SourceFixture.SystemPackage->IsDirty());
	TestTrue(TEXT("Destination becomes dirty for an unsaved copy"), DestinationFixture.SystemPackage->IsDirty());
	TestEqual(TEXT("Destination has one copied handle"), DestinationFixture.System->GetEmitterHandles().Num(), 1);
	TestEqual(TEXT("Copied modules match source"), DestinationFixture.ModuleCount(TEXT("Copied"), ENiagaraScriptUsage::ParticleUpdateScript), SourceFixture.ModuleCount(TEXT("Authored"), ENiagaraScriptUsage::ParticleUpdateScript));
	TestEqual(TEXT("Copied renderers match source"), DestinationFixture.RendererCount(TEXT("Copied")), SourceFixture.RendererCount(TEXT("Authored")));
	TestFalse(TEXT("Destination compile completes"), DestinationFixture.System->HasOutstandingCompilationRequests());
	const FNiagaraEmitterHandle* CopiedHandle = DestinationFixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& Handle) { return Handle.GetName().ToString().Equals(TEXT("Copied"), ESearchCase::IgnoreCase); });
	TestTrue(
		TEXT("Copied instance is owned by the destination system"),
		CopiedHandle
		&& CopiedHandle->GetInstance().Emitter
		&& CopiedHandle->GetInstance().Emitter->GetOuter() == DestinationFixture.System);
	TestTrue(
		TEXT("Copied instance does not retain the private source emitter"),
		CopiedHandle
		&& CopiedHandle->GetInstance().Emitter
		&& CopiedHandle->GetInstance().Emitter != SourceHandle->GetInstance().Emitter);
	bool bCopiedOverviewNodeExists = false;
	if (const UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(DestinationFixture.System->GetEditorData()))
	{
		if (const UEdGraph* OverviewGraph = EditorData->GetSystemOverviewGraph())
		{
			for (const UEdGraphNode* Node : OverviewGraph->Nodes)
			{
				const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
				bCopiedOverviewNodeExists |= OverviewNode && CopiedHandle && OverviewNode->GetEmitterHandleGuid() == CopiedHandle->GetId();
			}
		}
	}
	TestTrue(TEXT("Copied emitter has an executable overview node"), bCopiedOverviewNodeExists);

	TSharedRef<FJsonObject> DuplicateInput = MakeInput(TEXT("Copied"));
	TestFalse(TEXT("A duplicate destination name is refused"), FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(DuplicateInput, Result));
	TestEqual(TEXT("Duplicate destination error"), ErrorCode(Result), FString(TEXT("EMITTER_ALREADY_EXISTS")));
	TestFalse(TEXT("Duplicate refusal leaves source clean"), SourceFixture.SystemPackage->IsDirty());

	SourceHandle->SetInstanceVersion(FGuid());
	TestFalse(TEXT("Legacy fixture has no versioned instance GUID"), SourceHandle->GetInstance().Version.IsValid());
	SourceFixture.SystemPackage->SetDirtyFlag(false);
	DestinationFixture.SystemPackage->SetDirtyFlag(false);
	TSharedRef<FJsonObject> LegacyCopyInput = MakeInput(TEXT("LegacyCopied"));
	TestTrue(TEXT("A legacy embedded handle resolves through its exposed emitter version"), FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(LegacyCopyInput, Result));
	TestTrue(TEXT("Legacy copy reports success"), Succeeded(Result));
	TestFalse(TEXT("Legacy source remains clean"), SourceFixture.SystemPackage->IsDirty());
	TestEqual(TEXT("Legacy destination has two copied handles"), DestinationFixture.System->GetEmitterHandles().Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRemoveEmitterTest,
	"VFXForge.Niagara.StructureRemoveEmitter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRemoveEmitterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid()
		|| !Fixture.AttachSource(TEXT("Keep"))
		|| !Fixture.AttachSource(TEXT("DeleteMe")))
	{
		AddError(TEXT("Could not create the remove-emitter fixture."));
		return false;
	}

	const FNiagaraEmitterHandle* Target = Fixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& Handle)
		{
			return Handle.GetName().ToString().Equals(TEXT("DeleteMe"), ESearchCase::IgnoreCase);
		});
	if (!Target)
	{
		AddError(TEXT("Could not resolve the emitter selected for removal."));
		return false;
	}
	const FGuid TargetId = Target->GetId();
	Fixture.SystemPackage->SetDirtyFlag(false);

	TSharedRef<FJsonObject> StaleInput = MakeShared<FJsonObject>();
	StaleInput->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	StaleInput->SetStringField(TEXT("emitter_name"), TEXT("DeleteMe"));
	StaleInput->SetStringField(
		TEXT("expected_emitter_handle_id"),
		FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	StaleInput->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	TestFalse(
		TEXT("A stale emitter handle id is refused"),
		FVFXForgeNiagaraStructureOperations::RemoveEmitter(StaleInput, Result));
	TestEqual(TEXT("Stale handle error"), ErrorCode(Result), FString(TEXT("STALE_EMITTER_HANDLE")));
	TestEqual(TEXT("A stale request removes nothing"), Fixture.System->GetEmitterHandles().Num(), 2);
	TestFalse(TEXT("A stale request leaves the package clean"), Fixture.SystemPackage->IsDirty());

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("DeleteMe"));
	Input->SetStringField(
		TEXT("expected_emitter_handle_id"),
		TargetId.ToString(EGuidFormats::DigitsWithHyphens));
	Input->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	const bool bCall = FVFXForgeNiagaraStructureOperations::RemoveEmitter(Input, Result);
	TestTrue(TEXT("RemoveEmitter returns true"), bCall);
	TestTrue(TEXT("RemoveEmitter reports success"), Succeeded(Result));
	TestEqual(TEXT("Exactly one emitter remains"), Fixture.System->GetEmitterHandles().Num(), 1);
	TestTrue(
		TEXT("The retained emitter remains"),
		Fixture.System->GetEmitterHandles().Num() == 1
		&& Fixture.System->GetEmitterHandles()[0].GetName().ToString() == TEXT("Keep"));
	TestFalse(
		TEXT("The removed handle id is absent"),
		Fixture.System->GetEmitterHandles().ContainsByPredicate(
			[&TargetId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == TargetId; }));

	bool bRemovedOverviewNodeExists = false;
	const UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(Fixture.System->GetEditorData());
	if (EditorData && EditorData->GetSystemOverviewGraph())
	{
		for (const UEdGraphNode* Node : EditorData->GetSystemOverviewGraph()->Nodes)
		{
			const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
			bRemovedOverviewNodeExists |= OverviewNode && OverviewNode->GetEmitterHandleGuid() == TargetId;
		}
	}
	TestFalse(TEXT("The removed emitter has no stale overview node"), bRemovedOverviewNodeExists);
	TestFalse(TEXT("Compilation is complete"), Fixture.System->HasOutstandingCompilationRequests());
	TestTrue(TEXT("The in-memory removal marks the package dirty"), Fixture.SystemPackage->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAddModuleTest,
	"VFXForge.Niagara.StructureAddModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAddModuleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Editable")))
	{
		AddError(TEXT("Could not create the add-module fixture."));
		return false;
	}

	const int32 Before = Fixture.ModuleCount(TEXT("Editable"), ENiagaraScriptUsage::EmitterUpdateScript);
	TestEqual(TEXT("The empty emitter starts with no EmitterUpdate modules"), Before, 0);

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("Editable"));
	Input->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	Input->SetStringField(TEXT("module_script_path"), ModuleSpawnRate);
	Input->SetBoolField(TEXT("save_asset"), false);

	TSharedPtr<FJsonObject> Result;
	const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Input, Result);
	TestTrue(TEXT("AddModule returns true"), bCall);
	TestTrue(TEXT("AddModule reports success"), Succeeded(Result));
	TestEqual(
		TEXT("One module was appended"),
		Fixture.ModuleCount(TEXT("Editable"), ENiagaraScriptUsage::EmitterUpdateScript),
		Before + 1);
	TestTrue(TEXT("The in-memory edit marks the package dirty"), Fixture.SystemPackage->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateScratchPadModuleTest,
	"VFXForge.Niagara.StructureCreateScratchPadModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateScratchPadModuleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("ScratchEditable")))
	{
		AddError(TEXT("Could not create the Scratch Pad fixture."));
		return false;
	}
	TSharedPtr<FNiagaraSystemViewModel> ViewModel = MakeShared<FNiagaraSystemViewModel>();
	FNiagaraSystemViewModelOptions Options;
	Options.bIsForDataProcessingOnly = false;
	Options.bCanAutoCompile = false;
	Options.bCanSimulate = false;
	Options.MessageLogGuid = FGuid::NewGuid();
	ViewModel->Initialize(*Fixture.System, Options);

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("ScratchEditable"));
	Input->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Input->SetStringField(TEXT("module_name"), TEXT("ScratchProbe"));
	Input->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Scratch Pad creation succeeds"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result)))
	{
		if (Result.IsValid())
		{
			AddError(Result->GetStringField(TEXT("error_message")));
		}
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> Modules = Fixture.Modules(
		TEXT("ScratchEditable"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("One module was inserted"), Modules.Num(), 1);
	TestEqual(TEXT("One local script is owned by the System"), Fixture.System->ScratchPadScripts.Num(), 1);
	if (Modules.Num() == 1 && Fixture.System->ScratchPadScripts.Num() == 1)
	{
		UNiagaraScript* Script = Fixture.System->ScratchPadScripts[0];
		TestEqual(TEXT("The local script has the requested name"), Script->GetName(), FString(TEXT("ScratchProbe")));
		TestTrue(TEXT("The stack node references that local script"), Modules[0]->FunctionScript == Script);
		TestTrue(TEXT("The script owns an editable Niagara graph"),
			Cast<UNiagaraScriptSource>(Script->GetLatestSource()) != nullptr);
	}
	TestFalse(TEXT("Compilation completed"), Fixture.System->HasOutstandingCompilationRequests());
	TestFalse(TEXT("A duplicate name is refused"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result));
	TestEqual(TEXT("Duplicate refusal leaves one local script"), Fixture.System->ScratchPadScripts.Num(), 1);
	Input->SetStringField(TEXT("module_name"), TEXT("ScratchSaved"));
	Input->SetBoolField(TEXT("save_asset"), true);
	TestTrue(TEXT("A second Scratch Pad can be saved"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result));
	FString SavedFilename;
	TestTrue(TEXT("The saved System package exists on disk"),
		FPackageName::DoesPackageExist(Fixture.SystemPackage->GetName(), &SavedFilename)
		&& IFileManager::Get().FileExists(*SavedFilename));
	TestEqual(TEXT("Saved System owns both local scripts"), Fixture.System->ScratchPadScripts.Num(), 2);
	Input->SetStringField(TEXT("module_name"), TEXT("ScratchAddDemo"));
	Input->SetBoolField(TEXT("save_asset"), false);
	Input->SetBoolField(TEXT("sample_add_graph"), true);
	if (TestTrue(TEXT("A Scratch Pad with a connected Add node compiles"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result)))
	{
		UNiagaraScript* DemoScript = Fixture.System->ScratchPadScripts.Last();
		UNiagaraScriptSource* DemoSource = Cast<UNiagaraScriptSource>(DemoScript->GetLatestSource());
		TArray<UNiagaraNodeOp*> OpNodes;
		if (DemoSource && DemoSource->NodeGraph)
		{
			DemoSource->NodeGraph->GetNodesOfClass(OpNodes);
		}
		TestEqual(TEXT("Demo graph contains one math operation"), OpNodes.Num(), 1);
		if (OpNodes.Num() == 1)
		{
			TestEqual(TEXT("The operation is Add"), OpNodes[0]->OpName, FName(TEXT("Numeric::Add")));
			UEdGraphPin* ResultPin = OpNodes[0]->FindPin(FName(TEXT("Result")), EGPD_Output);
			TestTrue(TEXT("Add result is connected into the Parameter Map"), ResultPin && ResultPin->LinkedTo.Num() == 1);
		}
		TestFalse(TEXT("Demo compile completed"), Fixture.System->HasOutstandingCompilationRequests());
		Input->SetBoolField(TEXT("save_asset"), true);
		ViewModel.Reset();
		if (TestTrue(TEXT("Module.A/B exposure compiles and saves"),
			FVFXForgeNiagaraStructureOperations::ExposeScratchPadAddInputs(Input, Result)))
		{
			DemoScript = Fixture.System->ScratchPadScripts.Last();
			DemoSource = Cast<UNiagaraScriptSource>(DemoScript->GetLatestSource());
			TArray<UNiagaraNodeParameterMapGet*> Gets;
			DemoSource->NodeGraph->GetNodesOfClass(Gets);
			TestEqual(TEXT("One Map Get survives apply"), Gets.Num(), 1);
			if (Gets.Num() == 1)
			{
				for (const TCHAR* Name : { TEXT("Module.A"), TEXT("Module.B") })
				{
					UEdGraphPin* Pin = Gets[0]->FindPin(FName(Name), EGPD_Output);
					TestTrue(FString::Printf(TEXT("%s is connected"), Name), Pin && Pin->LinkedTo.Num() == 1);
				}
			}
			TestFalse(TEXT("Repeated exposure is refused without altering the graph"),
				FVFXForgeNiagaraStructureOperations::ExposeScratchPadAddInputs(Input, Result));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateScratchPadHeadlessTest,
	"VFXForge.Niagara.StructureCreateScratchPadHeadless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateScratchPadHeadlessTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	(void)Parameters;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("HeadlessScratch")))
	{
		AddError(TEXT("Could not create the headless Scratch Pad fixture."));
		return false;
	}

	FNiagaraEditorModule& NiagaraEditor = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor"));
	UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	auto NoModelOrEditor = [this, &NiagaraEditor, &Fixture, AssetEditors](const TCHAR* Label) -> bool
	{
		if (NiagaraEditor.GetExistingViewModelForSystem(Fixture.System).IsValid())
		{
			AddError(FString::Printf(TEXT("%s: a system view model is still registered."), Label));
			return false;
		}
		if (AssetEditors && AssetEditors->FindEditorForAsset(Fixture.System, /*bFocusIfOpen=*/false))
		{
			AddError(FString::Printf(TEXT("%s: an asset editor is open for the fixture system."), Label));
			return false;
		}
		return true;
	};
	if (!NoModelOrEditor(TEXT("Before create")))
	{
		return false;
	}

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("HeadlessScratch"));
	Input->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Input->SetStringField(TEXT("module_name"), TEXT("HeadlessClamp"));
	Input->SetBoolField(TEXT("sample_add_graph"), false);
	Input->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Headless Scratch Pad creation succeeds"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result)))
	{
		if (Result.IsValid())
		{
			AddError(Result->GetStringField(TEXT("error_message")));
		}
		return false;
	}
	bool bSaved = true;
	bool bSample = true;
	FString ScriptPath;
	if (!Result.IsValid()
		|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved
		|| !Result->TryGetBoolField(TEXT("sample_add_graph_created"), bSample) || bSample
		|| !Result->TryGetStringField(TEXT("scratch_pad_script_path"), ScriptPath) || ScriptPath.IsEmpty())
	{
		AddError(TEXT("Headless create receipt was not an unsaved blank module."));
		return false;
	}
	if (!NoModelOrEditor(TEXT("After create")))
	{
		return false;
	}
	TestEqual(TEXT("One local script is owned by the System"), Fixture.System->ScratchPadScripts.Num(), 1);
	UNiagaraScript* Script = Fixture.System->ScratchPadScripts.Num() == 1 ? Fixture.System->ScratchPadScripts[0] : nullptr;
	TestTrue(TEXT("The local script is the created object"), Script && Script->GetOuter() == Fixture.System && Script->GetPathName() == ScriptPath);
	const TArray<UNiagaraNodeFunctionCall*> CreatedModules = Fixture.Modules(
		TEXT("HeadlessScratch"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("One module was inserted"), CreatedModules.Num(), 1);
	TestTrue(TEXT("The stack node references the local script"),
		CreatedModules.Num() == 1 && CreatedModules[0]->FunctionScript == Script);

	Input->SetStringField(TEXT("recipe"), TEXT("multiply_clamp"));
	if (!TestTrue(TEXT("multiply_clamp builds without an open model"),
		FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result)))
	{
		if (Result.IsValid())
		{
			AddError(Result->GetStringField(TEXT("error_message")));
		}
		return false;
	}
	if (!NoModelOrEditor(TEXT("After multiply_clamp")))
	{
		return false;
	}
	const TSharedPtr<FJsonValue> MultiplyCount = Result.IsValid() ? Result->TryGetField(TEXT("operation_count")) : nullptr;
	double MultiplyOps = 0.0;
	TestTrue(TEXT("multiply_clamp operation_count is a JSON number"),
		MultiplyCount.IsValid() && MultiplyCount->Type == EJson::Number && MultiplyCount->TryGetNumber(MultiplyOps) && MultiplyOps == 2.0);

	Input->SetStringField(TEXT("recipe"), TEXT("compact_layout"));
	if (!TestTrue(TEXT("compact_layout runs without an open model"),
		FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result)))
	{
		if (Result.IsValid())
		{
			AddError(Result->GetStringField(TEXT("error_message")));
		}
		return false;
	}
	if (!NoModelOrEditor(TEXT("After compact_layout")))
	{
		return false;
	}
	const TSharedPtr<FJsonValue> LayoutCount = Result.IsValid() ? Result->TryGetField(TEXT("operation_count")) : nullptr;
	double LayoutOps = 0.0;
	TestTrue(TEXT("compact_layout operation_count is a JSON number"),
		LayoutCount.IsValid() && LayoutCount->Type == EJson::Number && LayoutCount->TryGetNumber(LayoutOps) && LayoutOps == 2.0);
	TestTrue(TEXT("Layout stayed unsaved"), Result.IsValid() && Result->TryGetBoolField(TEXT("saved"), bSaved) && !bSaved);

	UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	TArray<UNiagaraNodeOp*> OpNodes;
	if (Graph)
	{
		Graph->GetNodesOfClass(OpNodes);
	}
	bool bMul = false;
	bool bClamp = false;
	bool bCustomHlsl = false;
	for (UNiagaraNodeOp* Node : OpNodes)
	{
		bMul |= Node && Node->OpName == FName(TEXT("Numeric::Mul"));
		bClamp |= Node && Node->OpName == FName(TEXT("Numeric::Clamp"));
	}
	if (Graph)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			bCustomHlsl |= Node && Node->GetClass()->GetName() == TEXT("NiagaraNodeCustomHlsl");
		}
	}
	TestTrue(TEXT("Numeric::Mul is present"), bMul);
	TestTrue(TEXT("Numeric::Clamp is present"), bClamp);
	TestFalse(TEXT("No Custom HLSL node was added"), bCustomHlsl);

	const int32 ScriptCount = Fixture.System->ScratchPadScripts.Num();
	TestFalse(TEXT("Duplicate name is refused"),
		FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result));
	TestEqual(TEXT("Duplicate refusal leaves the script count unchanged"), Fixture.System->ScratchPadScripts.Num(), ScriptCount);
	if (!NoModelOrEditor(TEXT("After duplicate refusal")))
	{
		return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleLifecycleTest,
	"VFXForge.Niagara.StructureModuleLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeScratchExamplesTest,
	"VFXForge.Niagara.StructureScratchExamples",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeScratchExamplesTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Examples"))) return false;
	const TCHAR* Recipes[] = { TEXT("multiply_clamp"), TEXT("pulse_size"), TEXT("vector_scale"), TEXT("color_lerp"), TEXT("spring_home"), TEXT("spring_attraction") };
	const int32 ExpectedOps[] = { 2, 6, 1, 2, 0, 23 };
	const TCHAR* ExpectedOutputs[] = { TEXT("Particles.VFXForgeClampedValue"), TEXT("Particles.SpriteSize"), TEXT("Particles.Velocity"), TEXT("Particles.Color"), TEXT("Particles.HomePosition"), TEXT("Transient.PhysicsForce") };
	TSharedPtr<FNiagaraSystemViewModel> VM = MakeShared<FNiagaraSystemViewModel>();
	FNiagaraSystemViewModelOptions Options;
	Options.bIsForDataProcessingOnly = false; Options.bCanAutoCompile = false; Options.bCanSimulate = false;
	Options.MessageLogGuid = FGuid::NewGuid(); VM->Initialize(*Fixture.System, Options);
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("Examples"));
	Input->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Recipes); ++Index)
	{
		Input->SetStringField(TEXT("module_name"), Recipes[Index]);
		Input->SetStringField(TEXT("stage"), (Index == 2 || Index == 4) ? TEXT("ParticleSpawn") : TEXT("ParticleUpdate"));
		if (!TestTrue(TEXT("Blank example is created"), FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(Input, Result))) return false;
	}
	Input->SetStringField(TEXT("recipe"), TEXT("multiply_clamp"));
	TestFalse(TEXT("Open-editor authoring is refused"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
	VM.Reset();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Recipes); ++Index)
	{
		Input->SetStringField(TEXT("module_name"), Recipes[Index]); Input->SetStringField(TEXT("recipe"), Recipes[Index]);
		Input->SetBoolField(TEXT("save_asset"), true);
		if (!TestTrue(FString::Printf(TEXT("%s compiles and saves"), Recipes[Index]),
			FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result)))
		{
			if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
			return false;
		}
		UNiagaraScript* Script = Fixture.System->ScratchPadScripts[Index];
		UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Script->GetLatestSource())->NodeGraph;
		TArray<UNiagaraNodeOp*> Ops; Graph->GetNodesOfClass(Ops);
		TArray<UNiagaraNodeParameterMapSet*> Sets; Graph->GetNodesOfClass(Sets);
		TArray<UNiagaraNodeOutput*> Outputs; Graph->GetNodesOfClass(Outputs);
		TestEqual(TEXT("Expected operation count"), Ops.Num(), ExpectedOps[Index]);
		UEdGraphPin* Write = Sets[0]->FindPin(FName(ExpectedOutputs[Index]), EGPD_Input);
		TestTrue(TEXT("Output attribute is wired"), Write && Write->LinkedTo.Num() == 1);
		if (Index == 3)
		{
			UNiagaraNodeOp** FoundClamp = Ops.FindByPredicate([](UNiagaraNodeOp* N) { return N->OpName == FName(TEXT("Numeric::Clamp")); });
			UNiagaraNodeOp* Clamp = FoundClamp ? *FoundClamp : nullptr;
			TestNotNull(TEXT("Color Alpha clamp exists"), Clamp);
			if (Clamp)
			{
				TestEqual(TEXT("Alpha lower bound"), FCString::Atof(*Clamp->FindPin(FName(TEXT("Min")))->DefaultValue), 0.0f);
				TestEqual(TEXT("Alpha upper bound"), FCString::Atof(*Clamp->FindPin(FName(TEXT("Max")))->DefaultValue), 1.0f);
				UEdGraphPin* Alpha = Clamp->FindPin(FName(TEXT("Result")), EGPD_Output);
				TestTrue(TEXT("Clamp drives Lerp C (Alpha)"), Alpha && Alpha->LinkedTo.Num() == 1 && Alpha->LinkedTo[0]->PinName == FName(TEXT("C")));
			}
		}
		if (Index == 4 || Index == 5)
		{
			TArray<UNiagaraNodeParameterMapGet*> Gets; Graph->GetNodesOfClass(Gets);
			const TCHAR* HomeName = Index == 4 ? TEXT("Particles.Position") : TEXT("Particles.HomePosition");
			UEdGraphPin* Home = Gets[0]->FindPin(FName(HomeName), EGPD_Output);
			TestTrue(TEXT("Position data is linked between Spawn and Update"), Home && !Home->LinkedTo.IsEmpty());
			TestTrue(TEXT("Home remains Niagara Position, not raw vector"), Home && UEdGraphSchema_Niagara::PinTypeToTypeDefinition(Home->PinType) == FNiagaraTypeDefinition::GetPositionDef());
		}
		if (Index == 5)
		{
			TestNull(TEXT("Force recipe does not integrate Position again"), Sets[0]->FindPin(FName(TEXT("Particles.Position")), EGPD_Input));
			TestNull(TEXT("Force recipe does not integrate Velocity again"), Sets[0]->FindPin(FName(TEXT("Particles.Velocity")), EGPD_Input));
		}
		TestTrue(TEXT("Map Set and Output do not overlap"), Outputs[0]->NodePosX - Sets[0]->NodePosX >= 460);
		TestFalse(TEXT("Authored graph cannot be overwritten"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
		TMap<UEdGraphPin*, TArray<UEdGraphPin*>> Links;
		TMap<UEdGraphPin*, FString> Defaults;
		TMap<UEdGraphPin*, FEdGraphPinType> Types;
		for (UEdGraphNode* Node : Graph->Nodes) for (UEdGraphPin* Pin : Node->Pins) if (Pin)
		{
			Links.Add(Pin, Pin->LinkedTo); Defaults.Add(Pin, Pin->DefaultValue); Types.Add(Pin, Pin->PinType);
		}
		Input->SetStringField(TEXT("recipe"), TEXT("layout_only"));
		TestTrue(TEXT("Layout-only preserves and compiles existing math"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
		TestEqual(TEXT("Layout preserves operation count"), Ops.Num(), ExpectedOps[Index]);
		for (const auto& Entry : Links)
		{
			TestTrue(TEXT("Layout preserves exact pin links"), Entry.Key->LinkedTo == Entry.Value);
			TestTrue(TEXT("Layout preserves pin type"), Entry.Key->PinType == Types[Entry.Key]);
			TestEqual(TEXT("Layout preserves literal"), Entry.Key->DefaultValue, Defaults[Entry.Key]);
		}
		TMap<UEdGraphNode*, FIntPoint> Positions;
		for (UEdGraphNode* Node : Graph->Nodes) Positions.Add(Node, FIntPoint(Node->NodePosX, Node->NodePosY));
		const int32 NodeCount = Graph->Nodes.Num();
		TestTrue(TEXT("Repeated layout succeeds"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
		TestEqual(TEXT("Repeated layout does not duplicate comments"), Graph->Nodes.Num(), NodeCount);
		for (const auto& Entry : Positions)
			TestTrue(TEXT("Repeated layout is stable"), Entry.Value == FIntPoint(Entry.Key->NodePosX, Entry.Key->NodePosY));
		for (UNiagaraNodeOp* Node : Ops) for (UEdGraphPin* Pin : Node->Pins)
			if (Pin && Pin->Direction == EGPD_Input) for (UEdGraphPin* Linked : Pin->LinkedTo)
				if (Linked && Linked->GetOwningNode()->IsA<UNiagaraNodeOp>())
					TestTrue(TEXT("Upstream math is left of consumer"), Linked->GetOwningNode()->NodePosX < Node->NodePosX);
		if (Index != 5)
		{
			Input->SetStringField(TEXT("recipe"), TEXT("compact_layout"));
			if (!TestTrue(TEXT("Small compact layout compiles and saves"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result))) return false;
			for (const auto& Entry : Links)
			{
				TestTrue(TEXT("Small compact layout preserves exact links"), Entry.Key->LinkedTo == Entry.Value);
				TestTrue(TEXT("Small compact layout preserves types"), Entry.Key->PinType == Types[Entry.Key]);
				TestEqual(TEXT("Small compact layout preserves defaults"), Entry.Key->DefaultValue, Defaults[Entry.Key]);
			}
			TArray<UNiagaraNode*> Nodes;
			TMap<UNiagaraNode*, FIntPoint> Sizes;
			Positions.Empty();
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				Positions.Add(Node, FIntPoint(Node->NodePosX, Node->NodePosY));
				if (auto* Native = Cast<UNiagaraNode>(Node))
				{
					auto Widget = Native->CreateVisualWidget(); Widget->SlatePrepass(1.0f);
					const FVector2D S = Widget->GetDesiredSize();
					Nodes.Add(Native); Sizes.Add(Native, FIntPoint(FMath::CeilToInt(S.X), FMath::CeilToInt(S.Y)));
				}
			}
			for (int32 A = 0; A < Nodes.Num(); ++A) for (int32 B = A + 1; B < Nodes.Num(); ++B)
			{
				const auto* N = Nodes[A]; const auto* M = Nodes[B];
				const bool bOverlap = N->NodePosX < M->NodePosX + Sizes[Nodes[B]].X && M->NodePosX < N->NodePosX + Sizes[Nodes[A]].X
					&& N->NodePosY < M->NodePosY + Sizes[Nodes[B]].Y && M->NodePosY < N->NodePosY + Sizes[Nodes[A]].Y;
				TestFalse(TEXT("Measured native rectangles never overlap"), bOverlap);
			}
			TestTrue(TEXT("Small map trunk is horizontal"), Outputs[0]->NodePosY == Sets[0]->NodePosY);
			TestTrue(TEXT("Repeated small compact layout compiles"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			TestEqual(TEXT("Repeated small compact node count"), Graph->Nodes.Num(), NodeCount);
			for (const auto& Entry : Positions)
				TestTrue(TEXT("Repeated small compact positions are stable"), Entry.Value == FIntPoint(Entry.Key->NodePosX, Entry.Key->NodePosY));
			if (Index == 0)
			{
				auto* Extra = NewObject<UNiagaraNodeParameterMapGet>(Graph, NAME_None, RF_Transactional);
				Extra->CreateNewGuid(); Graph->AddNode(Extra, false, false); Extra->AllocateDefaultPins();
				TestFalse(TEXT("Unrecognized multiple readers are refused"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
				TestEqual(TEXT("Reader refusal has a specific error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("LAYOUT_UNSUPPORTED_READERS")));
				for (const auto& Entry : Positions)
					TestTrue(TEXT("Reader refusal does not move nodes"), Entry.Value == FIntPoint(Entry.Key->NodePosX, Entry.Key->NodePosY));
				Graph->RemoveNode(Extra);
				TestTrue(TEXT("Supported graph still compiles after rejection"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			}
			if (Index == 1 && FParse::Param(FCommandLine::Get(), TEXT("ScratchLayoutCapture")))
			{
				auto Panel = SNew(SGraphEditor).GraphToEdit(Graph).IsEditable(false);
				auto Window = SNew(SWindow).ClientSize(FVector2D(1280, 720)).CreateTitleBar(false).FocusWhenFirstShown(false)[Panel];
				FSlateApplication::Get().AddWindow(Window, true);
				Panel->SetViewLocation(FVector2f(-400, -200), FMath::Min(0.6f, 1200.0f / (Outputs[0]->NodePosX + 800)));
				FSlateApplication::Get().Tick();
				TArray<FColor> Pixels; FIntVector CaptureSize;
				if (TestTrue(TEXT("Pulse compact screenshot"), FSlateApplication::Get().TakeScreenshot(Panel, Pixels, CaptureSize)) && !Pixels.IsEmpty())
				{
					for (FColor& Pixel : Pixels) Pixel.A = 255;
					auto Wrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
					const FString Dir = FPaths::ProjectSavedDir() / TEXT("ScratchLayoutQA"); IFileManager::Get().MakeDirectory(*Dir, true);
					TestTrue(TEXT("Pulse compact PNG saved"), Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), CaptureSize.X, CaptureSize.Y, ERGBFormat::BGRA, 8)
						&& FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *(Dir / TEXT("PulseCompact.png"))));
				}
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}
		if (Index == 1)
		{
			TestTrue(TEXT("Construct legacy real-time clock fixture"), Graph->RenameParameter(
				FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("System.Age"))), FName(TEXT("Engine.Time"))));
			Input->SetStringField(TEXT("recipe"), TEXT("pulse_simulation_time"));
			TestTrue(TEXT("Legacy pulse clock migration compiles and saves"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			TArray<UNiagaraNodeParameterMapGet*> Gets; Graph->GetNodesOfClass(Gets);
			UEdGraphPin* Time = Gets[0]->FindPin(FName(TEXT("System.Age")), EGPD_Output);
			TestTrue(TEXT("Simulation age retains its Sine connection"), Time && Time->LinkedTo.Num() == 1);
			TestNull(TEXT("Old Engine.Time pin is removed"), Gets[0]->FindPin(FName(TEXT("Engine.Time")), EGPD_Output));
			TestFalse(TEXT("Repeated migration is refused"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
		}
		if (Index == 5)
		{
			if (FParse::Param(FCommandLine::Get(), TEXT("ScratchLayoutCapture")))
			{
				auto Panel = SNew(SGraphEditor).GraphToEdit(Graph).IsEditable(false);
				auto Window = SNew(SWindow).ClientSize(FVector2D(1680, 1050)).CreateTitleBar(false).FocusWhenFirstShown(false)[Panel];
				FSlateApplication::Get().AddWindow(Window, true);
				Panel->SetViewLocation(FVector2f(-1200, -360), 0.25f);
				FSlateApplication::Get().Tick();
				TArray<FColor> Pixels; FIntVector Size;
				if (TestTrue(TEXT("Spring graph capture"), FSlateApplication::Get().TakeScreenshot(Panel, Pixels, Size)) && !Pixels.IsEmpty())
				{
					for (FColor& Pixel : Pixels) Pixel.A = 255;
					auto& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
					auto Wrapper = Images.CreateImageWrapper(EImageFormat::PNG);
					const FString Dir = FPaths::ProjectSavedDir() / TEXT("ScratchLayoutQA");
					IFileManager::Get().MakeDirectory(*Dir, true);
					TestTrue(TEXT("Spring graph PNG saved"), Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8)
						&& FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *(Dir / TEXT("Spring.png"))));
				}
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
			TestTrue(TEXT("Construct legacy force namespace fixture"), Graph->RenameParameter(
				FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), FName(TEXT("Transient.PhysicsForce"))), FName(TEXT("Physics.Force"))));
			Input->SetStringField(TEXT("recipe"), TEXT("spring_solver_force"));
			TestTrue(TEXT("Solver force namespace migration compiles"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			TestTrue(TEXT("Force write remains wired"), Sets[0]->FindPin(FName(TEXT("Transient.PhysicsForce")), EGPD_Input)->LinkedTo.Num() == 1);
			TestFalse(TEXT("Repeated force migration is refused"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			auto Signature = [&]()
			{
				TArray<FString> Lines;
				for (UNiagaraNodeOp* Node : Ops) for (UEdGraphPin* Pin : Node->Pins)
				{
					if (!Pin || Pin->Direction != EGPD_Input) continue;
					FString Line = Node->NodeGuid.ToString() + Pin->PinName.ToString() + Pin->DefaultValue;
					for (UEdGraphPin* Link : Pin->LinkedTo)
					{
						for (int32 Hop = 0; Link && Link->GetOwningNode()->IsA<UNiagaraNodeReroute>() && Hop < 128; ++Hop)
						{
							UEdGraphPin* In = CastChecked<UNiagaraNodeReroute>(Link->GetOwningNode())->GetPassThroughPin(Link);
							Link = In && In->LinkedTo.Num() == 1 ? In->LinkedTo[0] : nullptr;
						}
						if (!Link) { Line += TEXT("missing"); continue; }
						if (auto* Get = Cast<UNiagaraNodeParameterMapGet>(Link->GetOwningNode()))
						{
							UEdGraphPin* D = VFXForgeNiagaraReadPin::Default(Get, Link);
							Line += Link->PinName.ToString() + UEdGraphSchema_Niagara::PinTypeToTypeDefinition(Link->PinType).GetName();
							if (D) Line += D->DefaultValue + D->DefaultTextValue.ToString() + GetPathNameSafe(D->DefaultObject);
						}
						else Line += Link->GetOwningNode()->NodeGuid.ToString() + Link->PinName.ToString();
					}
					Lines.Add(Line);
				}
				Lines.Sort(); return FString::Join(Lines, TEXT("\n"));
			};
			const FString Before = Signature();
			Input->SetStringField(TEXT("recipe"), TEXT("compact_layout"));
			if (!TestTrue(TEXT("Compact layout compiles"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result)))
			{
				if (Result) AddError(Result->GetStringField(TEXT("error_message"))); return false;
			}
			TestEqual(TEXT("Local reads preserve math sources and fallback values"), Signature(), Before);
			TArray<UNiagaraNodeParameterMapGet*> LocalReads; Graph->GetNodesOfClass(LocalReads);
			TestEqual(TEXT("Six local Map Gets replace the shared reader"), LocalReads.Num(), 6);
			const int32 CompactCount = Graph->Nodes.Num();
			TestTrue(TEXT("Repeated compact layout compiles"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
			TestEqual(TEXT("Compact layout is structurally repeatable"), Graph->Nodes.Num(), CompactCount);
			TestEqual(TEXT("Repeated compact layout preserves semantics"), Signature(), Before);
			TestTrue(TEXT("Parameter Map trunk is horizontal"), Fixture.System->ScratchPadScripts[Index] && Outputs[0]->NodePosY == Sets[0]->NodePosY);
			if (FParse::Param(FCommandLine::Get(), TEXT("ScratchLayoutCapture")))
			{
				int32 Left = MAX_int32, Top = MAX_int32, Right = MIN_int32, Bottom = MIN_int32;
				for (UEdGraphNode* Node : Graph->Nodes)
				{
					Left = FMath::Min(Left, Node->NodePosX); Top = FMath::Min(Top, Node->NodePosY);
					Right = FMath::Max(Right, Node->NodePosX + FMath::Max(Node->NodeWidth, 300));
					Bottom = FMath::Max(Bottom, Node->NodePosY + FMath::Max(Node->NodeHeight, 200));
				}
				auto Panel = SNew(SGraphEditor).GraphToEdit(Graph).IsEditable(false);
				auto Window = SNew(SWindow).ClientSize(FVector2D(1280, 720)).CreateTitleBar(false).FocusWhenFirstShown(false)[Panel];
				FSlateApplication::Get().AddWindow(Window, true);
				Panel->SetViewLocation(FVector2f(Left - 80, Top - 80), FMath::Min(1200.0f / (Right - Left + 160), 640.0f / (Bottom - Top + 160)));
				FSlateApplication::Get().Tick();
				TArray<FColor> Pixels; FIntVector CaptureSize;
				if (TestTrue(TEXT("Compact graph screenshot"), FSlateApplication::Get().TakeScreenshot(Panel, Pixels, CaptureSize)) && !Pixels.IsEmpty())
				{
					for (FColor& Pixel : Pixels) Pixel.A = 255;
					auto Wrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
					const FString Dir = FPaths::ProjectSavedDir() / TEXT("ScratchLayoutQA"); IFileManager::Get().MakeDirectory(*Dir, true);
					TestTrue(TEXT("Compact PNG saved"), Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), CaptureSize.X, CaptureSize.Y, ERGBFormat::BGRA, 8)
						&& FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *(Dir / TEXT("SpringCompact.png"))));
				}
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}
	}
	Input->SetStringField(TEXT("recipe"), TEXT("invalid"));
	TestFalse(TEXT("Unknown recipe is refused"), FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Input, Result));
	TestFalse(TEXT("Compilation requests completed"), Fixture.System->HasOutstandingCompilationRequests());
	TestFalse(TEXT("Package was saved clean"), Fixture.SystemPackage->IsDirty());
	return true;
}

bool FVFXForgeModuleLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Lifecycle")))
	{
		AddError(TEXT("Could not create the module lifecycle fixture."));
		return false;
	}

	auto Add = [&Fixture, this](const TCHAR* ScriptPath, const TCHAR* SuggestedName)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		Input->SetStringField(TEXT("emitter_name"), TEXT("Lifecycle"));
		Input->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Input->SetStringField(TEXT("module_script_path"), ScriptPath);
		Input->SetStringField(TEXT("suggested_name"), SuggestedName);
		Input->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		return TestTrue(
			FString::Printf(TEXT("Add %s succeeds"), ScriptPath),
			FVFXForgeNiagaraStructureOperations::AddModule(Input, Result));
	};
	if (!Add(ModuleScaleColor, TEXT("ColorScale"))
		|| !Add(ModuleSolveForcesAndVelocity, TEXT("SolveForces")))
	{
		return false;
	}

	TArray<UNiagaraNodeFunctionCall*> Modules =
		Fixture.Modules(TEXT("Lifecycle"), ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Two modules were added"), Modules.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("First script path"),
		Modules[0]->FunctionScript ? Modules[0]->FunctionScript->GetPathName() : FString(),
		FString(ModuleScaleColor));
	TestEqual(TEXT("Second script path"),
		Modules[1]->FunctionScript ? Modules[1]->FunctionScript->GetPathName() : FString(),
		FString(ModuleSolveForcesAndVelocity));

	TSharedRef<FJsonObject> StaleMove = MakeShared<FJsonObject>();
	StaleMove->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	StaleMove->SetStringField(TEXT("emitter_name"), TEXT("Lifecycle"));
	StaleMove->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	StaleMove->SetNumberField(TEXT("module_index"), 1);
	StaleMove->SetNumberField(TEXT("target_index"), 0);
	StaleMove->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	StaleMove->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("A stale module-script precondition is refused"),
		FVFXForgeNiagaraStructureOperations::MoveModule(StaleMove, Result));
	TestEqual(TEXT("Stale refusal keeps module count"), Fixture.Modules(
		TEXT("Lifecycle"), ENiagaraScriptUsage::ParticleUpdateScript).Num(), 2);

	TSharedRef<FJsonObject> Move = MakeShared<FJsonObject>();
	Move->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Move->SetStringField(TEXT("emitter_name"), TEXT("Lifecycle"));
	Move->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Move->SetNumberField(TEXT("module_index"), 1);
	Move->SetNumberField(TEXT("target_index"), 0);
	Move->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
	Move->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("Guarded module move succeeds"),
		FVFXForgeNiagaraStructureOperations::MoveModule(Move, Result));
	Modules = Fixture.Modules(TEXT("Lifecycle"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(TEXT("Move preserves both nodes and reverses their order"),
		Modules.Num() == 2
		&& Modules[0]->FunctionScript && Modules[0]->FunctionScript->GetPathName() == ModuleSolveForcesAndVelocity
		&& Modules[1]->FunctionScript && Modules[1]->FunctionScript->GetPathName() == ModuleScaleColor);

	TSharedRef<FJsonObject> Remove = MakeShared<FJsonObject>();
	Remove->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Remove->SetStringField(TEXT("emitter_name"), TEXT("Lifecycle"));
	Remove->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Remove->SetNumberField(TEXT("module_index"), 1);
	Remove->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	Remove->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("Guarded module remove succeeds"),
		FVFXForgeNiagaraStructureOperations::RemoveModule(Remove, Result));
	Modules = Fixture.Modules(TEXT("Lifecycle"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(TEXT("Only the moved SolveForces module remains"),
		Modules.Num() == 1
		&& Modules[0]->FunctionScript
		&& Modules[0]->FunctionScript->GetPathName() == ModuleSolveForcesAndVelocity);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeReplaceModuleTest,
	"VFXForge.Niagara.StructureReplaceModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeReplaceModuleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Replaceable")))
	{
		AddError(TEXT("Could not create the replace-module fixture."));
		return false;
	}

	TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
	Add->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Add->SetStringField(TEXT("emitter_name"), TEXT("Replaceable"));
	Add->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Add->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	Add->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("The original module is added"), FVFXForgeNiagaraStructureOperations::AddModule(Add, Result)))
	{
		return false;
	}

	TSharedRef<FJsonObject> Stale = MakeShared<FJsonObject>();
	Stale->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Stale->SetStringField(TEXT("emitter_name"), TEXT("Replaceable"));
	Stale->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Stale->SetNumberField(TEXT("module_index"), 0);
	Stale->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
	Stale->SetStringField(TEXT("new_module_script_path"), ModuleSolveForcesAndVelocity);
	Stale->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(
		TEXT("A stale replacement precondition is refused"),
		FVFXForgeNiagaraStructureOperations::ReplaceModule(Stale, Result));
	TArray<UNiagaraNodeFunctionCall*> Modules =
		Fixture.Modules(TEXT("Replaceable"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(
		TEXT("A stale refusal preserves the original module"),
		Modules.Num() == 1
		&& Modules[0]->FunctionScript
		&& Modules[0]->FunctionScript->GetPathName() == ModuleScaleColor);

	TSharedRef<FJsonObject> Replace = MakeShared<FJsonObject>();
	Replace->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Replace->SetStringField(TEXT("emitter_name"), TEXT("Replaceable"));
	Replace->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Replace->SetNumberField(TEXT("module_index"), 0);
	Replace->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	Replace->SetStringField(TEXT("new_module_script_path"), ModuleSolveForcesAndVelocity);
	Replace->SetStringField(TEXT("suggested_name"), TEXT("ReplacementSolve"));
	Replace->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(
		TEXT("A guarded module replacement succeeds"),
		FVFXForgeNiagaraStructureOperations::ReplaceModule(Replace, Result));
	TestTrue(TEXT("The replacement reports success"), Succeeded(Result));
	Modules = Fixture.Modules(TEXT("Replaceable"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(
		TEXT("Replacement preserves count and index while changing the script"),
		Modules.Num() == 1
		&& Modules[0]->FunctionScript
		&& Modules[0]->FunctionScript->GetPathName() == ModuleSolveForcesAndVelocity);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeStructureRefusalTest,
	"VFXForge.Niagara.StructureRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeStructureRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("Existing")))
	{
		AddError(TEXT("Could not create the refusal fixture."));
		return false;
	}
	Fixture.SystemPackage->SetDirtyFlag(false);
	const int32 EmitterCount = Fixture.System->GetEmitterHandles().Num();
	const int32 ModuleCountBefore =
		Fixture.ModuleCount(TEXT("Existing"), ENiagaraScriptUsage::EmitterUpdateScript);

	TSharedRef<FJsonObject> DuplicateEmitter = MakeShared<FJsonObject>();
	DuplicateEmitter->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	DuplicateEmitter->SetStringField(TEXT("source_emitter_path"), Fixture.SourceEmitter->GetPathName());
	DuplicateEmitter->SetStringField(TEXT("emitter_name"), TEXT("Existing"));
	DuplicateEmitter->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	TestFalse(
		TEXT("A duplicate emitter name is refused"),
		FVFXForgeNiagaraStructureOperations::AddEmitter(DuplicateEmitter, Result));
	TestEqual(TEXT("Duplicate name error"), ErrorCode(Result), FString(TEXT("EMITTER_ALREADY_EXISTS")));

	TSharedRef<FJsonObject> BadStage = MakeShared<FJsonObject>();
	BadStage->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BadStage->SetStringField(TEXT("emitter_name"), TEXT("Existing"));
	BadStage->SetStringField(TEXT("stage"), TEXT("NotAStage"));
	BadStage->SetStringField(TEXT("module_script_path"), ModuleSpawnRate);
	BadStage->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(
		TEXT("An unknown stage is refused"),
		FVFXForgeNiagaraStructureOperations::AddModule(BadStage, Result));
	TestEqual(TEXT("Bad stage error"), ErrorCode(Result), FString(TEXT("STAGE_NOT_FOUND")));

	TestEqual(TEXT("No emitter was added by refusals"), Fixture.System->GetEmitterHandles().Num(), EmitterCount);
	TestEqual(
		TEXT("No module was added by refusals"),
		Fixture.ModuleCount(TEXT("Existing"), ENiagaraScriptUsage::EmitterUpdateScript),
		ModuleCountBefore);
	TestFalse(TEXT("Refusals leave the target package clean"), Fixture.SystemPackage->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleEnabledTest,
	"VFXForge.Niagara.StructureModuleEnabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleEnabledTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("EnabledTest")))
	{
		AddError(TEXT("Could not create the module enabled test fixture."));
		return false;
	}

	// Add ScaleColor (idx 0)
	TSharedRef<FJsonObject> AddColor = MakeShared<FJsonObject>();
	AddColor->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	AddColor->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	AddColor->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddColor->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddColor->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Add ScaleColor succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddColor, Result)))
	{
		return false;
	}

	// Add SolveForcesAndVelocity (idx 1)
	TSharedRef<FJsonObject> AddSolve = MakeShared<FJsonObject>();
	AddSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	AddSolve->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	AddSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddSolve->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
	AddSolve->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	if (!TestTrue(TEXT("Add SolveForcesAndVelocity succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSolve, Result)))
	{
		return false;
	}

	TArray<UNiagaraNodeFunctionCall*> Modules =
		Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Initial modules count is 2"), Modules.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("Module 0 is initially enabled"), Modules[0]->IsNodeEnabled());
	TestTrue(TEXT("Module 1 is initially enabled"), Modules[1]->IsNodeEnabled());

	// Attach dynamic input RandomRangeFloat on Scale Alpha with Minimum = 2.0, Maximum = 7.0
	TSharedRef<FJsonObject> RangeReq = MakeShared<FJsonObject>();
	RangeReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	RangeReq->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	RangeReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RangeReq->SetStringField(TEXT("module_name"), TEXT("ScaleColor"));
	RangeReq->SetStringField(TEXT("input_name"), TEXT("Scale Alpha"));
	RangeReq->SetStringField(TEXT("range_type"), TEXT("float"));
	RangeReq->SetNumberField(TEXT("minimum"), 2.0);
	RangeReq->SetNumberField(TEXT("maximum"), 7.0);
	RangeReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RangeResult;
	if (!FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(RangeReq, RangeResult))
	{
		RangeReq->SetStringField(TEXT("input_name"), TEXT("ScaleAlpha"));
		if (!TestTrue(TEXT("Attach RandomRangeFloat to ScaleAlpha succeeds"),
			FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(RangeReq, RangeResult)))
		{
			return false;
		}
	}

	// Re-read modules and locate DynamicNode (RandomRangeFloat)
	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	UNiagaraNodeFunctionCall* ScaleColorNode = Modules[0];
	UNiagaraNodeFunctionCall* DynamicNode = nullptr;
	if (UNiagaraGraph* Graph = ScaleColorNode->GetNiagaraGraph())
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UNiagaraNodeFunctionCall* FuncNode = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				if (FuncNode->GetFunctionName().Contains(TEXT("RandomRangeFloat")))
				{
					DynamicNode = FuncNode;
					break;
				}
			}
		}
	}
	if (!TestTrue(TEXT("Found DynamicNode RandomRangeFloat in graph"), DynamicNode != nullptr))
	{
		return false;
	}
	const FGuid DynamicNodeGuid = DynamicNode->NodeGuid;

	// Capture pin link counts
	TMap<FName, int32> DynamicPinLinks;
	for (UEdGraphPin* Pin : DynamicNode->Pins)
	{
		if (Pin)
		{
			DynamicPinLinks.Add(Pin->PinName, Pin->LinkedTo.Num());
		}
	}

	// Locate StageScript for RI parameters
	UNiagaraScript* StageScript = nullptr;
	for (const FNiagaraEmitterHandle& Handle : Fixture.System->GetEmitterHandles())
	{
		if (Handle.GetName() == TEXT("EnabledTest"))
		{
			if (const FVersionedNiagaraEmitterData* EmitterData = Handle.GetInstance().GetEmitterData())
			{
				StageScript = EmitterData->GetScript(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
			}
			break;
		}
	}
	TestTrue(TEXT("Found StageScript"), StageScript != nullptr);

	auto ReadDynamicChildValue = [&](const FString& ChildInputName, float ExpectedFallback) -> float
	{
		if (StageScript)
		{
			for (const FNiagaraVariableWithOffset& Var : StageScript->RapidIterationParameters.ReadParameterVariables())
			{
				const FString VarName = Var.GetName().ToString();
				if (VarName.Contains(DynamicNode->GetFunctionName()) && VarName.Contains(ChildInputName))
				{
					if (const float* Data = reinterpret_cast<const float*>(StageScript->RapidIterationParameters.GetParameterData(Var)))
					{
						return *Data;
					}
				}
			}
		}
		// Literal children are authored on an upstream parameter-map override,
		// not necessarily on the dynamic function's own input pins or RI store.
		const FName OverrideName(*(DynamicNode->GetFunctionName() + TEXT(".") + ChildInputName));
		for (UEdGraphNode* Node : DynamicNode->GetNiagaraGraph()->Nodes)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == OverrideName
					&& Pin->LinkedTo.IsEmpty() && Pin->DefaultValue.IsNumeric())
				{
					return FCString::Atof(*Pin->DefaultValue);
				}
			}
		}
		for (UEdGraphPin* Pin : DynamicNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Input && Pin->PinName.ToString().Contains(ChildInputName))
			{
				if (!Pin->DefaultValue.IsEmpty() && Pin->DefaultValue.IsNumeric())
				{
					return FCString::Atof(*Pin->DefaultValue);
				}
			}
		}
		AddError(FString::Printf(TEXT("Cannot read authored child input %s"), *ChildInputName));
		return ExpectedFallback;
	};

	const float InitialMinVal = ReadDynamicChildValue(TEXT("Minimum"), 2.0f);
	const float InitialMaxVal = ReadDynamicChildValue(TEXT("Maximum"), 7.0f);
	TestEqual(TEXT("Initial Minimum is 2.0"), InitialMinVal, 2.0f);
	TestEqual(TEXT("Initial Maximum is 7.0"), InitialMaxVal, 7.0f);

	// Test 0 (Mixed Group Synchronization): DynamicNode intentionally disabled while Module is enabled
	DynamicNode->SetEnabledState(ENodeEnabledState::Disabled);
	TestFalse(TEXT("DynamicNode is intentionally set to disabled"), DynamicNode->IsNodeEnabled());
	TestTrue(TEXT("Module 0 is currently enabled"), ScaleColorNode->IsNodeEnabled());

	TSharedRef<FJsonObject> SyncEnableReq = MakeShared<FJsonObject>();
	SyncEnableReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	SyncEnableReq->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	SyncEnableReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	SyncEnableReq->SetNumberField(TEXT("module_index"), 0);
	SyncEnableReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	SyncEnableReq->SetBoolField(TEXT("enabled"), true);
	SyncEnableReq->SetBoolField(TEXT("save_asset"), false);

	Result.Reset();
	TestTrue(TEXT("Sync enable succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(SyncEnableReq, Result));
	TestTrue(TEXT("Sync enable reports success"), Succeeded(Result));
	bool bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("Mixed group reports value_changed true (not false no-op)"), bValueChanged);
	TestTrue(TEXT("Module 0 is enabled after sync"), ScaleColorNode->IsNodeEnabled());
	TestTrue(TEXT("DynamicNode is re-enabled by whole-group sync"), DynamicNode->IsNodeEnabled());

	Fixture.SystemPackage->SetDirtyFlag(false);

	// Test 1 (Toggle false): Disable idx 0 (ScaleColor)
	TSharedRef<FJsonObject> DisableReq = MakeShared<FJsonObject>();
	DisableReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	DisableReq->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	DisableReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	DisableReq->SetNumberField(TEXT("module_index"), 0);
	DisableReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	DisableReq->SetBoolField(TEXT("enabled"), false);
	DisableReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("Disable module succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableReq, Result));
	TestTrue(TEXT("Disable reports success"), Succeeded(Result));
	bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("Disable reports value_changed true"), bValueChanged);
	FString CompileStatus;
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("Disable reports compile_status compiled"), CompileStatus, FString(TEXT("compiled")));

	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestFalse(TEXT("Module 0 is now disabled"), Modules[0]->IsNodeEnabled());
	TestFalse(TEXT("DynamicNode is disabled with group"), DynamicNode->IsNodeEnabled());
	TestTrue(TEXT("Unrelated module 1 remains enabled"), Modules[1]->IsNodeEnabled());

	// Invariant assertions: GUID, pin links, RI/child values preserved
	TestEqual(TEXT("DynamicNode GUID is preserved after disable"), DynamicNode->NodeGuid, DynamicNodeGuid);
	for (const TPair<FName, int32>& Pair : DynamicPinLinks)
	{
		UEdGraphPin* CurrentPin = DynamicNode->FindPin(Pair.Key);
		TestTrue(*FString::Printf(TEXT("Pin %s exists after disable"), *Pair.Key.ToString()), CurrentPin != nullptr);
		if (CurrentPin)
		{
			TestEqual(*FString::Printf(TEXT("Pin %s link count preserved after disable"), *Pair.Key.ToString()),
				CurrentPin->LinkedTo.Num(), Pair.Value);
		}
	}
	TestEqual(TEXT("Minimum value preserved after disable"), ReadDynamicChildValue(TEXT("Minimum"), 0.0f), 2.0f);
	TestEqual(TEXT("Maximum value preserved after disable"), ReadDynamicChildValue(TEXT("Maximum"), 0.0f), 7.0f);

	Fixture.SystemPackage->SetDirtyFlag(false);

	// Test 2 (No-op): Call disable again on idx 0
	Result.Reset();
	TestTrue(TEXT("No-op disable succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableReq, Result));
	TestTrue(TEXT("No-op reports success"), Succeeded(Result));
	bValueChanged = true;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestFalse(TEXT("No-op reports value_changed false"), bValueChanged);
	CompileStatus.Reset();
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("No-op reports compile_status not_requested"), CompileStatus, FString(TEXT("not_requested")));
	TestFalse(TEXT("No-op does not dirty package"), Fixture.SystemPackage->IsDirty());
	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestFalse(TEXT("Module 0 remains disabled after no-op"), Modules[0]->IsNodeEnabled());
	TestFalse(TEXT("DynamicNode remains disabled after no-op"), DynamicNode->IsNodeEnabled());

	// Test 3 (Toggle true): Re-enable idx 0
	TSharedRef<FJsonObject> EnableReq = MakeShared<FJsonObject>();
	EnableReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	EnableReq->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	EnableReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	EnableReq->SetNumberField(TEXT("module_index"), 0);
	EnableReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	EnableReq->SetBoolField(TEXT("enabled"), true);
	EnableReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("Enable module succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(EnableReq, Result));
	TestTrue(TEXT("Enable reports success"), Succeeded(Result));
	bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("Enable reports value_changed true"), bValueChanged);
	CompileStatus.Reset();
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("Enable reports compile_status compiled"), CompileStatus, FString(TEXT("compiled")));

	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(TEXT("Module 0 is re-enabled"), Modules[0]->IsNodeEnabled());
	TestTrue(TEXT("DynamicNode is re-enabled with group"), DynamicNode->IsNodeEnabled());
	TestTrue(TEXT("Module 1 remains enabled"), Modules[1]->IsNodeEnabled());

	// Invariant assertions: GUID, pin links, RI/child values preserved
	TestEqual(TEXT("DynamicNode GUID is preserved after enable"), DynamicNode->NodeGuid, DynamicNodeGuid);
	for (const TPair<FName, int32>& Pair : DynamicPinLinks)
	{
		UEdGraphPin* CurrentPin = DynamicNode->FindPin(Pair.Key);
		TestTrue(*FString::Printf(TEXT("Pin %s exists after enable"), *Pair.Key.ToString()), CurrentPin != nullptr);
		if (CurrentPin)
		{
			TestEqual(*FString::Printf(TEXT("Pin %s link count preserved after enable"), *Pair.Key.ToString()),
				CurrentPin->LinkedTo.Num(), Pair.Value);
		}
	}
	TestEqual(TEXT("Minimum value preserved after enable"), ReadDynamicChildValue(TEXT("Minimum"), 0.0f), 2.0f);
	TestEqual(TEXT("Maximum value preserved after enable"), ReadDynamicChildValue(TEXT("Maximum"), 0.0f), 7.0f);

	// Test 4 (Stale Guard Refusal): Call with mismatched expected_module_script_path = ModuleSolveForcesAndVelocity on idx 0
	TSharedRef<FJsonObject> StaleReq = MakeShared<FJsonObject>();
	StaleReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	StaleReq->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	StaleReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	StaleReq->SetNumberField(TEXT("module_index"), 0);
	StaleReq->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
	StaleReq->SetBoolField(TEXT("enabled"), false);
	StaleReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("Mismatched expected_module_script_path is refused"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(StaleReq, Result));
	TestEqual(TEXT("Stale guard error code is PRECONDITION_FAILED"), ErrorCode(Result), FString(TEXT("PRECONDITION_FAILED")));
	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(TEXT("Module 0 remains enabled after precondition failure"), Modules[0]->IsNodeEnabled());

	// Test 5 (Strict Coercion Refusal): Test non-boolean enabled and non-boolean save_asset
	// String "false"
	TSharedRef<FJsonObject> BadEnabledStr = MakeShared<FJsonObject>();
	BadEnabledStr->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BadEnabledStr->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	BadEnabledStr->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	BadEnabledStr->SetNumberField(TEXT("module_index"), 0);
	BadEnabledStr->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	BadEnabledStr->SetStringField(TEXT("enabled"), TEXT("false"));
	BadEnabledStr->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("String enabled is refused"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(BadEnabledStr, Result));
	TestEqual(TEXT("String enabled error is INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Number 0.0
	TSharedRef<FJsonObject> BadEnabledNum = MakeShared<FJsonObject>();
	BadEnabledNum->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BadEnabledNum->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	BadEnabledNum->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	BadEnabledNum->SetNumberField(TEXT("module_index"), 0);
	BadEnabledNum->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	BadEnabledNum->SetNumberField(TEXT("enabled"), 0.0);
	BadEnabledNum->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("Number enabled is refused"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(BadEnabledNum, Result));
	TestEqual(TEXT("Number enabled error is INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Null
	TSharedRef<FJsonObject> BadEnabledNull = MakeShared<FJsonObject>();
	BadEnabledNull->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BadEnabledNull->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	BadEnabledNull->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	BadEnabledNull->SetNumberField(TEXT("module_index"), 0);
	BadEnabledNull->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	BadEnabledNull->SetField(TEXT("enabled"), MakeShared<FJsonValueNull>());
	BadEnabledNull->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("Null enabled is refused"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(BadEnabledNull, Result));
	TestEqual(TEXT("Null enabled error is INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Non-boolean save_asset: String "false"
	TSharedRef<FJsonObject> BadSaveStr = MakeShared<FJsonObject>();
	BadSaveStr->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BadSaveStr->SetStringField(TEXT("emitter_name"), TEXT("EnabledTest"));
	BadSaveStr->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	BadSaveStr->SetNumberField(TEXT("module_index"), 0);
	BadSaveStr->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	BadSaveStr->SetBoolField(TEXT("enabled"), false);
	BadSaveStr->SetStringField(TEXT("save_asset"), TEXT("false"));
	Result.Reset();
	TestFalse(TEXT("String save_asset is refused"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(BadSaveStr, Result));
	TestEqual(TEXT("String save_asset error is INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// State unchanged
	Modules = Fixture.Modules(TEXT("EnabledTest"), ENiagaraScriptUsage::ParticleUpdateScript);
	TestTrue(TEXT("Module 0 remains enabled after invalid argument refusals"), Modules[0]->IsNodeEnabled());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeStructureRegistrationTest,
	"VFXForge.Niagara.StructureRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeStructureRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	for (const FString ToolName : {
		FString(TEXT("create_niagara_system")), FString(TEXT("create_niagara_emitter")),
		FString(TEXT("add_niagara_emitter")), FString(TEXT("clone_niagara_emitter_instance")),
		FString(TEXT("copy_niagara_emitter_instance_between_systems")),
		FString(TEXT("remove_niagara_emitter")),
		FString(TEXT("add_niagara_module")),
		FString(TEXT("remove_niagara_module")), FString(TEXT("replace_niagara_module")),
		FString(TEXT("move_niagara_module")),
		FString(TEXT("set_niagara_module_enabled")),
		FString(TEXT("add_niagara_renderer")), FString(TEXT("remove_niagara_renderer")),
		FString(TEXT("move_niagara_renderer")) })
	{
		const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, ToolName);
		if (!Entry)
		{
			AddError(FString::Printf(TEXT("%s is not registered."), *ToolName));
			continue;
		}
		bool bGated = false;
		(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
		TestTrue(*FString::Printf(TEXT("%s is knowledge gated"), *ToolName), bGated);
	}
	return true;
}

namespace
{
static UNiagaraNodeOutput* SetupTestStackGraphForScript(UNiagaraGraph* NiagaraGraph, ENiagaraScriptUsage ScriptUsage, FGuid ScriptUsageId)
{
	check(NiagaraGraph);
	NiagaraGraph->Modify();

	UNiagaraNodeOutput* OutputNode = NewObject<UNiagaraNodeOutput>(NiagaraGraph, NAME_None, RF_Transactional);
	OutputNode->SetUsage(ScriptUsage);
	OutputNode->SetUsageId(ScriptUsageId);
	OutputNode->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Out")));
	OutputNode->CreateNewGuid();
	NiagaraGraph->AddNode(OutputNode, false, false);
	OutputNode->AllocateDefaultPins();

	UNiagaraNodeInput* InputNode = NewObject<UNiagaraNodeInput>(NiagaraGraph, NAME_None, RF_Transactional);
	InputNode->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("InputMap"));
	InputNode->Usage = ENiagaraInputNodeUsage::Parameter;
	InputNode->CreateNewGuid();
	NiagaraGraph->AddNode(InputNode, false, false);
	InputNode->AllocateDefaultPins();

	UEdGraphPin* OutputNodeInputPin = nullptr;
	for (UEdGraphPin* Pin : OutputNode->GetAllPins())
	{
		if (Pin && Pin->Direction == EGPD_Input)
		{
			OutputNodeInputPin = Pin;
			break;
		}
	}

	UEdGraphPin* InputNodeOutputPin = nullptr;
	for (UEdGraphPin* Pin : InputNode->GetAllPins())
	{
		if (Pin && Pin->Direction == EGPD_Output)
		{
			InputNodeOutputPin = Pin;
			break;
		}
	}

	if (OutputNodeInputPin && InputNodeOutputPin)
	{
		OutputNodeInputPin->MakeLinkTo(InputNodeOutputPin);
		OutputNode->PinConnectionListChanged(OutputNodeInputPin);
		InputNode->PinConnectionListChanged(InputNodeOutputPin);
	}

	return OutputNode;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAddModulePreflightTest,
	"VFXForge.Niagara.StructureAddModulePreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAddModulePreflightTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("PreflightEmitter")))
	{
		AddError(TEXT("Could not create the module preflight test fixture."));
		return false;
	}
	Fixture.SystemPackage->SetDirtyFlag(false);

	// 1. Incompatible Stage Refusal: GravityForce only supports ParticleUpdate; adding to EmitterSpawn must be refused
	{
		TSharedRef<FJsonObject> BadStage = MakeShared<FJsonObject>();
		BadStage->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		BadStage->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		BadStage->SetStringField(TEXT("stage"), TEXT("EmitterSpawn"));
		BadStage->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		BadStage->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce to EmitterSpawn is refused before mutation"),
			FVFXForgeNiagaraStructureOperations::AddModule(BadStage, Result));
		TestEqual(TEXT("Error code is STAGE_INCOMPATIBLE"), ErrorCode(Result), FString(TEXT("STAGE_INCOMPATIBLE")));
		TestFalse(TEXT("Target package remains clean after stage refusal"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("EmitterSpawn module count unchanged"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::EmitterSpawnScript),
			0);
	}

	// 2. Controlled Zero-Provider Refusal (ParticleUpdate currently has 0 modules):
	// GravityForce requires SolveForcesAndVelocity as a PostDependency, but stack has 0 providers.
	// 2a. With explicit target_index: 0
	{
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> ZeroProviderExplicit = MakeShared<FJsonObject>();
		ZeroProviderExplicit->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		ZeroProviderExplicit->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		ZeroProviderExplicit->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ZeroProviderExplicit->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		ZeroProviderExplicit->SetNumberField(TEXT("target_index"), 0);
		ZeroProviderExplicit->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce to empty stack (explicit index 0) is refused with MISSING_DEPENDENCY"),
			FVFXForgeNiagaraStructureOperations::AddModule(ZeroProviderExplicit, Result));
		TestEqual(TEXT("Zero provider error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
		TestFalse(TEXT("Zero provider refusal leaves package clean"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("ParticleUpdate module count remains 0"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			0);
	}

	// 2b. With omitted target_index (append to empty stack)
	{
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> ZeroProviderOmitted = MakeShared<FJsonObject>();
		ZeroProviderOmitted->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		ZeroProviderOmitted->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		ZeroProviderOmitted->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ZeroProviderOmitted->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		ZeroProviderOmitted->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce to empty stack (omitted index) is refused with MISSING_DEPENDENCY"),
			FVFXForgeNiagaraStructureOperations::AddModule(ZeroProviderOmitted, Result));
		TestEqual(TEXT("Zero provider error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
		TestFalse(TEXT("Zero provider refusal leaves package clean"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("ParticleUpdate module count remains 0"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			0);
	}

	// 2c. Initial Dirty Flag Preservation: If package was initially dirty, refusal must preserve dirty state
	{
		Fixture.SystemPackage->SetDirtyFlag(true);
		TSharedRef<FJsonObject> ZeroProviderDirtyCheck = MakeShared<FJsonObject>();
		ZeroProviderDirtyCheck->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		ZeroProviderDirtyCheck->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		ZeroProviderDirtyCheck->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ZeroProviderDirtyCheck->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		ZeroProviderDirtyCheck->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Refused call on dirty package returns false"),
			FVFXForgeNiagaraStructureOperations::AddModule(ZeroProviderDirtyCheck, Result));
		TestTrue(TEXT("Initially dirty package remains dirty after refusal"), Fixture.SystemPackage->IsDirty());
		Fixture.SystemPackage->SetDirtyFlag(false);
	}

	// 3. Positive Provider Add: Add SolveForcesAndVelocity to ParticleUpdate
	{
		TSharedRef<FJsonObject> AddSolve = MakeShared<FJsonObject>();
		AddSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddSolve->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddSolve->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
		AddSolve->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestTrue(
			TEXT("Adding SolveForcesAndVelocity succeeds"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddSolve, Result));
		TestEqual(
			TEXT("ParticleUpdate module count is 1"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			1);
	}

	// 4. Disabled Provider Refusal: Disable SolveForcesAndVelocity, then try adding GravityForce before it
	{
		TSharedRef<FJsonObject> DisableSolve = MakeShared<FJsonObject>();
		DisableSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		DisableSolve->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		DisableSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		DisableSolve->SetNumberField(TEXT("module_index"), 0);
		DisableSolve->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
		DisableSolve->SetBoolField(TEXT("enabled"), false);
		DisableSolve->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> DisableResult;
		TestTrue(
			TEXT("Disabling SolveForcesAndVelocity succeeds"),
			FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableSolve, DisableResult));

		// Now attempt adding GravityForce before the disabled provider (index 0)
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> AddGravityWithDisabled = MakeShared<FJsonObject>();
		AddGravityWithDisabled->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddGravityWithDisabled->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddGravityWithDisabled->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddGravityWithDisabled->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		AddGravityWithDisabled->SetNumberField(TEXT("target_index"), 0);
		AddGravityWithDisabled->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce with disabled provider is refused before mutation"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddGravityWithDisabled, Result));
		TestEqual(TEXT("Error code is MISSING_DEPENDENCY for disabled provider"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
		TestFalse(TEXT("Disabled provider refusal leaves package clean"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("ParticleUpdate module count remains 1"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			1);

		// Re-enable SolveForcesAndVelocity for subsequent tests
		DisableSolve->SetBoolField(TEXT("enabled"), true);
		TestTrue(
			TEXT("Re-enabling SolveForcesAndVelocity succeeds"),
			FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableSolve, DisableResult));
	}

	// 5. Omitted Index PostDependency Refusal: Attempt to add GravityForce WITHOUT target_index
	// SolveForcesAndVelocity is at index 0. Omitted target_index appends GravityForce at index 1 (AFTER SolveForcesAndVelocity).
	// Since GravityForce requires SolveForcesAndVelocity as a PostDependency, appending after it violates dependency order.
	{
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> OmittedIndexOrder = MakeShared<FJsonObject>();
		OmittedIndexOrder->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		OmittedIndexOrder->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		OmittedIndexOrder->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		OmittedIndexOrder->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		OmittedIndexOrder->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce with omitted index (appends after SolveForcesAndVelocity) is refused with order violation"),
			FVFXForgeNiagaraStructureOperations::AddModule(OmittedIndexOrder, Result));
		TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
		if (Result.IsValid())
		{
			TestEqual(
				TEXT("Violated dependency ID is SolveForcesAndVelocity"),
				Result->GetStringField(TEXT("dependency_id")),
				FString(TEXT("SolveForcesAndVelocity")));
			TestEqual(
				TEXT("Dependency type is PostDependency"),
				Result->GetStringField(TEXT("dependency_type")),
				FString(TEXT("PostDependency")));
		}
		TestFalse(TEXT("Omitted index order refusal leaves package clean"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("ParticleUpdate module count remains 1"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			1);
	}

	// 6. Explicit Index Wrong Order Refusal: Attempt to add GravityForce AFTER SolveForcesAndVelocity (target_index 1)
	{
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> WrongOrder = MakeShared<FJsonObject>();
		WrongOrder->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		WrongOrder->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		WrongOrder->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		WrongOrder->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		WrongOrder->SetNumberField(TEXT("target_index"), 1);
		WrongOrder->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Adding GravityForce after SolveForcesAndVelocity (target_index 1) is refused with order violation"),
			FVFXForgeNiagaraStructureOperations::AddModule(WrongOrder, Result));
		TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
		if (Result.IsValid())
		{
			TestEqual(
				TEXT("Violated dependency ID is SolveForcesAndVelocity"),
				Result->GetStringField(TEXT("dependency_id")),
				FString(TEXT("SolveForcesAndVelocity")));
			TestEqual(
				TEXT("Dependency type is PostDependency"),
				Result->GetStringField(TEXT("dependency_type")),
				FString(TEXT("PostDependency")));
		}
		TestFalse(TEXT("Wrong order refusal leaves package clean"), Fixture.SystemPackage->IsDirty());
		TestEqual(
			TEXT("ParticleUpdate module count remains 1"),
			Fixture.ModuleCount(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript),
			1);
	}

	// 7. Positive Insertion with Valid Explicit Order: Add GravityForce at index 0 (BEFORE SolveForcesAndVelocity)
	{
		TSharedRef<FJsonObject> ValidOrder = MakeShared<FJsonObject>();
		ValidOrder->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		ValidOrder->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		ValidOrder->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ValidOrder->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		ValidOrder->SetNumberField(TEXT("target_index"), 0);
		ValidOrder->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestTrue(
			TEXT("Adding GravityForce before SolveForcesAndVelocity succeeds"),
			FVFXForgeNiagaraStructureOperations::AddModule(ValidOrder, Result));
		if (Result.IsValid())
		{
			TestEqual(TEXT("GravityForce inserted at explicit target index 0"), Result->GetIntegerField(TEXT("module_index")), 0);
		}

		const TArray<UNiagaraNodeFunctionCall*> Modules =
			Fixture.Modules(TEXT("PreflightEmitter"), ENiagaraScriptUsage::ParticleUpdateScript);
		TestEqual(TEXT("ParticleUpdate module count is now 2"), Modules.Num(), 2);
		if (Modules.Num() == 2)
		{
			TestEqual(
				TEXT("Module 0 is GravityForce"),
				Modules[0]->FunctionScript ? Modules[0]->FunctionScript->GetPathName() : FString(),
				FString(ModuleGravityForce));
			TestEqual(
				TEXT("Module 1 is SolveForcesAndVelocity"),
				Modules[1]->FunctionScript ? Modules[1]->FunctionScript->GetPathName() : FString(),
				FString(ModuleSolveForcesAndVelocity));
		}
	}

	// 8. OnlyEvaluate Not-Applicable Bypass:
	// Candidate requires a dependency whose OnlyEvaluateInScriptUsage mask does NOT include ParticleUpdate.
	// Because the requirement is not applicable to the target stage, addition should bypass dependency checks and succeed.
	{
		UNiagaraScript* BaseGravity = LoadObject<UNiagaraScript>(nullptr, ModuleGravityForce);
		UNiagaraScript* TransientOnlyEval = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientOnlyEval"));
		FVersionedNiagaraScriptData* ScriptData = TransientOnlyEval->GetScriptData(TransientOnlyEval->GetExposedVersion().VersionGuid);
		if (ScriptData)
		{
			ScriptData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("FakeSpawnDependency"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			// Only evaluate in Spawn, not Update
			Dep.OnlyEvaluateInScriptUsage = (1 << static_cast<int32>(ENiagaraModuleDependencyUsage::Spawn));
			ScriptData->RequiredDependencies.Add(Dep);
		}

		TSharedRef<FJsonObject> AddOnlyEval = MakeShared<FJsonObject>();
		AddOnlyEval->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddOnlyEval->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddOnlyEval->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddOnlyEval->SetStringField(TEXT("module_script_path"), TransientOnlyEval->GetPathName());
		AddOnlyEval->SetNumberField(TEXT("target_index"), 0);
		AddOnlyEval->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestTrue(
			TEXT("OnlyEvaluate not-applicable dependency bypasses stack requirement"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddOnlyEval, Result));
	}

	// 9. Simulation Stage Setup and Disabled SimStage Provider Refusal:
	// Attach a simulation stage with bEnabled = false. Place a provider in it.
	// A candidate in ParticleUpdate requiring that dependency via AllScripts PostDependency must fail with MISSING_DEPENDENCY.
	FNiagaraEmitterHandle* Handle = Fixture.System->GetEmitterHandles().FindByPredicate(
		[](const FNiagaraEmitterHandle& H) { return H.GetName().ToString() == TEXT("PreflightEmitter"); });
	TestTrue(TEXT("Found PreflightEmitter handle"), Handle != nullptr);

	if (Handle)
	{
		FVersionedNiagaraEmitter Instance = Handle->GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter;
		FVersionedNiagaraEmitterData* EmitterData = Instance.GetEmitterData();
		UNiagaraGraph* EmitterGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource);

		UNiagaraSimulationStageGeneric* SimStage = NewObject<UNiagaraSimulationStageGeneric>(Emitter, NAME_None, RF_Transactional);
		SimStage->SimulationStageName = FName(TEXT("SimStageTest"));
		SimStage->bEnabled = false; // Initially disabled
		SimStage->Script = NewObject<UNiagaraScript>(SimStage, MakeUniqueObjectName(SimStage, UNiagaraScript::StaticClass(), TEXT("SimulationStage")), RF_Transactional);
		SimStage->Script->SetUsage(ENiagaraScriptUsage::ParticleSimulationStageScript);
		SimStage->Script->SetUsageId(SimStage->GetMergeId());
		SimStage->Script->SetLatestSource(EmitterData->GraphSource);
		Emitter->AddSimulationStage(SimStage, Instance.Version);
		UNiagaraNodeOutput* SimOutput = SetupTestStackGraphForScript(EmitterGraph, ENiagaraScriptUsage::ParticleSimulationStageScript, SimStage->Script->GetUsageId());

		// Create in-memory module providing SimStageCustomDep inside the simulation stage
		UNiagaraScript* BaseSolve = LoadObject<UNiagaraScript>(nullptr, ModuleSolveForcesAndVelocity);
		UNiagaraScript* TransientSimProvider = DuplicateObject<UNiagaraScript>(BaseSolve, Fixture.SystemPackage, TEXT("TransientSimProvider"));
		FVersionedNiagaraScriptData* ProvScriptData = TransientSimProvider->GetScriptData(TransientSimProvider->GetExposedVersion().VersionGuid);
		if (ProvScriptData)
		{
			ProvScriptData->ProvidedDependencies.Add(FName(TEXT("SimStageCustomDep")));
		}

		TestTrue(TEXT("Found SimOutput node"), SimOutput != nullptr);
		if (SimOutput)
		{
			FNiagaraStackGraphUtilities::AddScriptModuleToStack(TransientSimProvider, *SimOutput, INDEX_NONE, TEXT("SimProviderNode"));
		}

		// Candidate requiring SimStageCustomDep via AllScripts PostDependency in ParticleUpdate
		UNiagaraScript* BaseGravity = LoadObject<UNiagaraScript>(nullptr, ModuleGravityForce);
		UNiagaraScript* TransientConsumer = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientSimConsumer"));
		FVersionedNiagaraScriptData* ConsScriptData = TransientConsumer->GetScriptData(TransientConsumer->GetExposedVersion().VersionGuid);
		if (ConsScriptData)
		{
			ConsScriptData->RequiredDependencies.Empty();
			FNiagaraModuleDependency ReqDep;
			ReqDep.Id = FName(TEXT("SimStageCustomDep"));
			ReqDep.Type = ENiagaraModuleDependencyType::PostDependency;
			ReqDep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ConsScriptData->RequiredDependencies.Add(ReqDep);
		}

		TSharedRef<FJsonObject> AddConsumer = MakeShared<FJsonObject>();
		AddConsumer->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddConsumer->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddConsumer->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddConsumer->SetStringField(TEXT("module_script_path"), TransientConsumer->GetPathName());
		AddConsumer->SetBoolField(TEXT("save_asset"), false);

		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("Consumer requiring SimStageCustomDep is refused when sim stage is disabled"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddConsumer, Result));
		TestEqual(TEXT("Error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
		TestFalse(TEXT("Package remains clean on refusal"), Fixture.SystemPackage->IsDirty());

		// 10. Enabled SimStage Provider Positive Add:
		// Enable the simulation stage. Now the provider in the sim stage is recognized.
		SimStage->bEnabled = true;
		Result.Reset();
		TestTrue(
			TEXT("Consumer succeeds when sim stage is enabled"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddConsumer, Result));

		// 11. Disabled Target Simulation Stage Refusal with Applicable Dependency:
		// When candidate has applicable dependency for SimulationStage and target stage is disabled, refuse SIMULATION_STAGE_DISABLED.
		SimStage->bEnabled = false;
		UNiagaraScript* TransientStageCandidate = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientStageCandidate"));
		FVersionedNiagaraScriptData* StageCandData = TransientStageCandidate->GetScriptData(TransientStageCandidate->GetExposedVersion().VersionGuid);
		if (StageCandData)
		{
			StageCandData->RequiredDependencies.Empty();
			FNiagaraModuleDependency ReqDep;
			ReqDep.Id = FName(TEXT("SolveForcesAndVelocity"));
			ReqDep.Type = ENiagaraModuleDependencyType::PreDependency;
			ReqDep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ReqDep.OnlyEvaluateInScriptUsage = (1 << static_cast<int32>(ENiagaraModuleDependencyUsage::SimulationStage));
			StageCandData->RequiredDependencies.Add(ReqDep);
		}

		TSharedRef<FJsonObject> AddDisabledTarget = MakeShared<FJsonObject>();
		AddDisabledTarget->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddDisabledTarget->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddDisabledTarget->SetStringField(TEXT("stage"), TEXT("SimulationStage[SimStageTest]"));
		AddDisabledTarget->SetStringField(TEXT("module_script_path"), TransientStageCandidate->GetPathName());
		AddDisabledTarget->SetBoolField(TEXT("save_asset"), false);

		Fixture.SystemPackage->SetDirtyFlag(false);
		Result.Reset();
		TestFalse(
			TEXT("Adding module with applicable dependency to disabled sim stage is refused"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddDisabledTarget, Result));
		TestEqual(TEXT("Error code is SIMULATION_STAGE_DISABLED"), ErrorCode(Result), FString(TEXT("SIMULATION_STAGE_DISABLED")));
		TestFalse(TEXT("Package remains clean on disabled target refusal"), Fixture.SystemPackage->IsDirty());

		// 12. Disabled Target Simulation Stage Positive Add WITHOUT Applicable Dependency:
		// Adding a module without applicable dependency to disabled sim stage succeeds without needing pipeline chronology.
		TSharedRef<FJsonObject> AddNoDepTarget = MakeShared<FJsonObject>();
		AddNoDepTarget->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddNoDepTarget->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddNoDepTarget->SetStringField(TEXT("stage"), TEXT("SimulationStage[SimStageTest]"));
		AddNoDepTarget->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
		AddNoDepTarget->SetBoolField(TEXT("save_asset"), false);

		Result.Reset();
		TestTrue(
			TEXT("Adding module with 0 dependencies to disabled sim stage succeeds"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddNoDepTarget, Result));

		// 13. Event Target Refusal with Applicable Dependency:
		// Add an Event handler script to the emitter. Attempt to add a module requiring dependency in Event stage.
		FNiagaraEventScriptProperties EventHandlerProps;
		EventHandlerProps.Script = NewObject<UNiagaraScript>(Emitter, MakeUniqueObjectName(Emitter, UNiagaraScript::StaticClass(), TEXT("EventScript")), RF_Transactional);
		EventHandlerProps.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
		EventHandlerProps.Script->SetUsageId(FGuid::NewGuid());
		EventHandlerProps.Script->SetLatestSource(EmitterData->GraphSource);
		Emitter->AddEventHandler(EventHandlerProps, Instance.Version);
		SetupTestStackGraphForScript(EmitterGraph, ENiagaraScriptUsage::ParticleEventScript, EventHandlerProps.Script->GetUsageId());

		const FString EventStageLabel = FString::Printf(TEXT("ParticleEvent[%s]"), *EventHandlerProps.Script->GetUsageId().ToString());
		UNiagaraScript* TransientEventCand = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientEventCand"));
		FVersionedNiagaraScriptData* EventCandData = TransientEventCand->GetScriptData(TransientEventCand->GetExposedVersion().VersionGuid);
		if (EventCandData)
		{
			EventCandData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::ParticleEventScript));
			EventCandData->RequiredDependencies.Empty();
			FNiagaraModuleDependency ReqDep;
			ReqDep.Id = FName(TEXT("SolveForcesAndVelocity"));
			ReqDep.Type = ENiagaraModuleDependencyType::PreDependency;
			ReqDep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ReqDep.OnlyEvaluateInScriptUsage = (1 << static_cast<int32>(ENiagaraModuleDependencyUsage::Event));
			EventCandData->RequiredDependencies.Add(ReqDep);
		}

		TSharedRef<FJsonObject> AddEventTarget = MakeShared<FJsonObject>();
		AddEventTarget->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddEventTarget->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddEventTarget->SetStringField(TEXT("stage"), EventStageLabel);
		AddEventTarget->SetStringField(TEXT("module_script_path"), TransientEventCand->GetPathName());
		AddEventTarget->SetBoolField(TEXT("save_asset"), false);

		Fixture.SystemPackage->SetDirtyFlag(false);
		Result.Reset();
		TestFalse(
			TEXT("Adding module with applicable dependency to event stage is refused with UNSUPPORTED_STAGE_TYPE"),
			FVFXForgeNiagaraStructureOperations::AddModule(AddEventTarget, Result));
		TestEqual(TEXT("Error code is UNSUPPORTED_STAGE_TYPE"), ErrorCode(Result), FString(TEXT("UNSUPPORTED_STAGE_TYPE")));
		TestFalse(TEXT("Package remains clean on event target refusal"), Fixture.SystemPackage->IsDirty());

		// 14. Provider Version Mismatch Refusal & Version Match:
		// Provider has version 1.0, consumer requires version "2.0". Refused.
		// Update provider version to 2.0. Succeeded.
		UNiagaraScript* TransientVerProv = DuplicateObject<UNiagaraScript>(BaseSolve, Fixture.SystemPackage, TEXT("TransientVerProv"));
		FVersionedNiagaraScriptData* VerProvData = TransientVerProv->GetScriptData(TransientVerProv->GetExposedVersion().VersionGuid);
		if (VerProvData)
		{
			VerProvData->Version.MajorVersion = 1;
			VerProvData->Version.MinorVersion = 0;
			VerProvData->ProvidedDependencies.Add(FName(TEXT("VersionedTestDep")));
		}

		// Insert provider at index 0 of ParticleUpdate
		TSharedRef<FJsonObject> AddVerProv = MakeShared<FJsonObject>();
		AddVerProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddVerProv->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddVerProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddVerProv->SetStringField(TEXT("module_script_path"), TransientVerProv->GetPathName());
		AddVerProv->SetNumberField(TEXT("target_index"), 0);
		AddVerProv->SetBoolField(TEXT("save_asset"), false);
		Result.Reset();
		TestTrue(TEXT("Add versioned provider at index 0 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddVerProv, Result));

		// Consumer requires VersionedTestDep with RequiredVersion "2.0"
		UNiagaraScript* TransientVerCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientVerCons"));
		FVersionedNiagaraScriptData* VerConsData = TransientVerCons->GetScriptData(TransientVerCons->GetExposedVersion().VersionGuid);
		if (VerConsData)
		{
			VerConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency ReqDep;
			ReqDep.Id = FName(TEXT("VersionedTestDep"));
			ReqDep.Type = ENiagaraModuleDependencyType::PreDependency;
			ReqDep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ReqDep.RequiredVersion = TEXT("2.0");
			VerConsData->RequiredDependencies.Add(ReqDep);
		}

		TSharedRef<FJsonObject> AddVerCons = MakeShared<FJsonObject>();
		AddVerCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		AddVerCons->SetStringField(TEXT("emitter_name"), TEXT("PreflightEmitter"));
		AddVerCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddVerCons->SetStringField(TEXT("module_script_path"), TransientVerCons->GetPathName());
		AddVerCons->SetNumberField(TEXT("target_index"), 1); // After provider at 0
		AddVerCons->SetBoolField(TEXT("save_asset"), false);

		Fixture.SystemPackage->SetDirtyFlag(false);
		Result.Reset();
		TestFalse(TEXT("Version 1.0 provider does not satisfy required 2.0"), FVFXForgeNiagaraStructureOperations::AddModule(AddVerCons, Result));
		TestEqual(TEXT("Error code is MISSING_DEPENDENCY for version mismatch"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
		TestFalse(TEXT("Package remains clean on version mismatch refusal"), Fixture.SystemPackage->IsDirty());

		// Now update provider version to 2.0
		if (VerProvData)
		{
			VerProvData->Version.MajorVersion = 2;
			VerProvData->Version.MinorVersion = 0;
		}
		Result.Reset();
		TestTrue(TEXT("Version 2.0 provider satisfies required 2.0"), FVFXForgeNiagaraStructureOperations::AddModule(AddVerCons, Result));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeStructureMoveRemovePreflightTest,
	"VFXForge.Niagara.StructureMoveRemovePreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeStructureMoveRemovePreflightTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not create the Move/Remove preflight test fixture."));
		return false;
	}

	UNiagaraScript* BaseGravity = LoadObject<UNiagaraScript>(nullptr, ModuleGravityForce);
	if (!BaseGravity)
	{
		AddError(TEXT("Could not load base GravityForce module."));
		return false;
	}

	// =========================================================================
	// Part 1: Pre-Dependency Tests (MoveRemovePre)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemovePre")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProv"));
		FVersionedNiagaraScriptData* PreProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (PreProvData)
		{
			PreProvData->ProvidedDependencies.Empty();
			PreProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			PreProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreCons"));
		FVersionedNiagaraScriptData* PreConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (PreConsData)
		{
			PreConsData->ProvidedDependencies.Empty();
			PreConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			PreConsData->RequiredDependencies.Add(Dep);
		}

		// Add PreProv at index 0 in ParticleUpdate
		{
			TSharedRef<FJsonObject> AddProv = MakeShared<FJsonObject>();
			AddProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			AddProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddProv->SetNumberField(TEXT("target_index"), 0);
			AddProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv at index 0 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv, Result));
		}

		// Add PreCons at index 1 in ParticleUpdate (after PreProv)
		{
			TSharedRef<FJsonObject> AddCons = MakeShared<FJsonObject>();
			AddCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			AddCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddCons->SetStringField(TEXT("module_script_path"), TransientPreCons->GetPathName());
			AddCons->SetNumberField(TEXT("target_index"), 1);
			AddCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreCons at index 1 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCons, Result));
		}

		TestEqual(TEXT("ParticleUpdate count is 2"), Fixture.ModuleCount(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript), 2);

		// Case 1: Remove required Pre provider rejection
		{
			const TArray<UNiagaraNodeFunctionCall*> SnapshotBefore =
				Fixture.Modules(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript);

			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> RemoveReqPreProv = MakeShared<FJsonObject>();
			RemoveReqPreProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveReqPreProv->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			RemoveReqPreProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveReqPreProv->SetNumberField(TEXT("module_index"), 0);
			RemoveReqPreProv->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			RemoveReqPreProv->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Removing required Pre provider is refused"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveReqPreProv, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("CustomPreDep")));
				TestEqual(TEXT("Dependency type is PreDependency"), Result->GetStringField(TEXT("dependency_type")), FString(TEXT("PreDependency")));
			}
			TestFalse(TEXT("Package remains clean on removal refusal"), Fixture.SystemPackage->IsDirty());

			// Snapshot ordered pointer and count equality
			const TArray<UNiagaraNodeFunctionCall*> SnapshotAfter =
				Fixture.Modules(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript);
			TestEqual(TEXT("Module count unchanged after refusal"), SnapshotAfter.Num(), SnapshotBefore.Num());
			bool bPointersMatch = (SnapshotAfter.Num() == SnapshotBefore.Num());
			if (bPointersMatch)
			{
				for (int32 Idx = 0; Idx < SnapshotBefore.Num(); ++Idx)
				{
					if (SnapshotBefore[Idx] != SnapshotAfter[Idx])
					{
						bPointersMatch = false;
						break;
					}
				}
			}
			TestTrue(TEXT("Ordered module pointers identical after removal refusal"), bPointersMatch);

			// Initially-dirty preservation for Remove
			Fixture.SystemPackage->SetDirtyFlag(true);
			Result.Reset();
			TestFalse(TEXT("Removing required Pre provider is refused (initially dirty)"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveReqPreProv, Result));
			TestTrue(TEXT("Initially-dirty package remains dirty on removal refusal"), Fixture.SystemPackage->IsDirty());
			Fixture.SystemPackage->SetDirtyFlag(false);
		}

		// Case 2: Move causing consumer Pre provider violation
		{
			const TArray<UNiagaraNodeFunctionCall*> SnapshotBefore =
				Fixture.Modules(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript);

			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> MoveProvAfterCons = MakeShared<FJsonObject>();
			MoveProvAfterCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveProvAfterCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			MoveProvAfterCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveProvAfterCons->SetNumberField(TEXT("module_index"), 0);
			MoveProvAfterCons->SetNumberField(TEXT("target_index"), 1);
			MoveProvAfterCons->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			MoveProvAfterCons->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Moving Pre provider after consumer is refused"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveProvAfterCons, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
			TestFalse(TEXT("Package remains clean on move refusal"), Fixture.SystemPackage->IsDirty());

			// Snapshot ordered pointer and count equality
			const TArray<UNiagaraNodeFunctionCall*> SnapshotAfter =
				Fixture.Modules(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript);
			TestEqual(TEXT("Module count unchanged after move refusal"), SnapshotAfter.Num(), SnapshotBefore.Num());
			bool bPointersMatch = (SnapshotAfter.Num() == SnapshotBefore.Num());
			if (bPointersMatch)
			{
				for (int32 Idx = 0; Idx < SnapshotBefore.Num(); ++Idx)
				{
					if (SnapshotBefore[Idx] != SnapshotAfter[Idx])
					{
						bPointersMatch = false;
						break;
					}
				}
			}
			TestTrue(TEXT("Ordered module pointers identical after move refusal"), bPointersMatch);

			// Initially-dirty preservation for Move
			Fixture.SystemPackage->SetDirtyFlag(true);
			Result.Reset();
			TestFalse(TEXT("Moving Pre provider after consumer is refused (initially dirty)"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveProvAfterCons, Result));
			TestTrue(TEXT("Initially-dirty package remains dirty on move refusal"), Fixture.SystemPackage->IsDirty());
			Fixture.SystemPackage->SetDirtyFlag(false);
		}

		// Case 3: Move causing invalid own requirement rejection
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> MoveConsBeforeProv = MakeShared<FJsonObject>();
			MoveConsBeforeProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveConsBeforeProv->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			MoveConsBeforeProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveConsBeforeProv->SetNumberField(TEXT("module_index"), 1);
			MoveConsBeforeProv->SetNumberField(TEXT("target_index"), 0);
			MoveConsBeforeProv->SetStringField(TEXT("expected_module_script_path"), TransientPreCons->GetPathName());
			MoveConsBeforeProv->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Moving consumer before its Pre provider is refused"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveConsBeforeProv, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
			TestFalse(TEXT("Package remains clean on move refusal"), Fixture.SystemPackage->IsDirty());
		}

		// Case 4: No-op Move
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> NoOpMove = MakeShared<FJsonObject>();
			NoOpMove->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			NoOpMove->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			NoOpMove->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			NoOpMove->SetNumberField(TEXT("module_index"), 0);
			NoOpMove->SetNumberField(TEXT("target_index"), 0);
			NoOpMove->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			NoOpMove->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("No-op move succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(NoOpMove, Result));
			if (Result.IsValid())
			{
				TestEqual(TEXT("compile_status is not_required"), Result->GetStringField(TEXT("compile_status")), FString(TEXT("not_required")));
				TestFalse(TEXT("value_changed is false"), Result->GetBoolField(TEXT("value_changed")));
			}
			TestFalse(TEXT("Package remains clean after no-op move"), Fixture.SystemPackage->IsDirty());
		}

		// Case 5: Alternate Provider positive Move & Remove
		UNiagaraScript* TransientPreProv2 = DuplicateObject<UNiagaraScript>(TransientPreProv, Fixture.SystemPackage, TEXT("TransientPreProv2"));
		{
			TSharedRef<FJsonObject> AddProv2 = MakeShared<FJsonObject>();
			AddProv2->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv2->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			AddProv2->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv2->SetStringField(TEXT("module_script_path"), TransientPreProv2->GetPathName());
			AddProv2->SetNumberField(TEXT("target_index"), 0);
			AddProv2->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add second provider at index 0 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv2, Result));
		}
		TestEqual(TEXT("Module count is 3"), Fixture.ModuleCount(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript), 3);

		// Moving Prov2 from index 0 to index 2 (after Cons) leaves Prov1 at index 0 (still before Cons).
		{
			TSharedRef<FJsonObject> MoveWithAlt = MakeShared<FJsonObject>();
			MoveWithAlt->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveWithAlt->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			MoveWithAlt->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveWithAlt->SetNumberField(TEXT("module_index"), 0);
			MoveWithAlt->SetNumberField(TEXT("target_index"), 2);
			MoveWithAlt->SetStringField(TEXT("expected_module_script_path"), TransientPreProv2->GetPathName());
			MoveWithAlt->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Move provider after consumer succeeds when alternate provider exists"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveWithAlt, Result));
		}

		// Removing Prov2 from index 2 SUCCEEDS because Prov1 still satisfies Cons
		{
			TSharedRef<FJsonObject> RemoveWithAlt = MakeShared<FJsonObject>();
			RemoveWithAlt->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveWithAlt->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePre"));
			RemoveWithAlt->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveWithAlt->SetNumberField(TEXT("module_index"), 2);
			RemoveWithAlt->SetStringField(TEXT("expected_module_script_path"), TransientPreProv2->GetPathName());
			RemoveWithAlt->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Remove provider succeeds when alternate provider exists"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveWithAlt, Result));
			TestEqual(TEXT("Module count is back to 2"), Fixture.ModuleCount(TEXT("MoveRemovePre"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
		}
	}

	// =========================================================================
	// Part 2: Post-Dependency Tests (MoveRemovePost)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemovePost")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		// Add SolveForcesAndVelocity (provider)
		{
			TSharedRef<FJsonObject> AddSolve = MakeShared<FJsonObject>();
			AddSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddSolve->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			AddSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddSolve->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
			AddSolve->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add SolveForcesAndVelocity succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSolve, Result));
		}

		// Add GravityForce at index 0 (consumer with PostDependency on SolveForcesAndVelocity)
		{
			TSharedRef<FJsonObject> AddGravity = MakeShared<FJsonObject>();
			AddGravity->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddGravity->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			AddGravity->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddGravity->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
			AddGravity->SetNumberField(TEXT("target_index"), 0);
			AddGravity->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add GravityForce before SolveForces succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddGravity, Result));
		}
		TestEqual(TEXT("Post stack count is 2"), Fixture.ModuleCount(TEXT("MoveRemovePost"), ENiagaraScriptUsage::ParticleUpdateScript), 2);

		// Case 6: Remove PostDependency provider (SolveForcesAndVelocity at index 1) -> rejected!
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> RemoveSolve = MakeShared<FJsonObject>();
			RemoveSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveSolve->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			RemoveSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveSolve->SetNumberField(TEXT("module_index"), 1);
			RemoveSolve->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
			RemoveSolve->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Removing PostDependency provider is refused"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveSolve, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID is SolveForcesAndVelocity"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("SolveForcesAndVelocity")));
				TestEqual(TEXT("Dependency type is PostDependency"), Result->GetStringField(TEXT("dependency_type")), FString(TEXT("PostDependency")));
			}
			TestFalse(TEXT("Package remains clean on post-provider remove refusal"), Fixture.SystemPackage->IsDirty());
		}

		// Case 7: Move PostDependency provider before consumer (SolveForcesAndVelocity to index 0) -> rejected!
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> MoveSolveBeforeGravity = MakeShared<FJsonObject>();
			MoveSolveBeforeGravity->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveSolveBeforeGravity->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			MoveSolveBeforeGravity->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveSolveBeforeGravity->SetNumberField(TEXT("module_index"), 1);
			MoveSolveBeforeGravity->SetNumberField(TEXT("target_index"), 0);
			MoveSolveBeforeGravity->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
			MoveSolveBeforeGravity->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Moving PostDependency provider before consumer is refused"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveSolveBeforeGravity, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
			TestFalse(TEXT("Package remains clean on post-provider move refusal"), Fixture.SystemPackage->IsDirty());
		}

		// Case 8: Alternate Post-Provider Move
		// Add a second SolveForcesAndVelocity at index 2
		{
			TSharedRef<FJsonObject> AddSolve2 = MakeShared<FJsonObject>();
			AddSolve2->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddSolve2->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			AddSolve2->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddSolve2->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
			AddSolve2->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add second SolveForcesAndVelocity succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSolve2, Result));
		}
		// Stack: [GravityForce (0), SolveForces1 (1), SolveForces2 (2)]
		// Moving SolveForces1 to index 0 leaves SolveForces2 at index 2 (after GravityForce) -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> MoveSolveWithAlt = MakeShared<FJsonObject>();
			MoveSolveWithAlt->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveSolveWithAlt->SetStringField(TEXT("emitter_name"), TEXT("MoveRemovePost"));
			MoveSolveWithAlt->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveSolveWithAlt->SetNumberField(TEXT("module_index"), 1);
			MoveSolveWithAlt->SetNumberField(TEXT("target_index"), 0);
			MoveSolveWithAlt->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForcesAndVelocity);
			MoveSolveWithAlt->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Moving Post-provider before consumer succeeds when alternate provider exists"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveSolveWithAlt, Result));
		}
	}

	// =========================================================================
	// Part 3: Neutral Module Move & Remove (MoveRemoveNeutral)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemoveNeutral")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		// Add SolveForcesAndVelocity
		{
			TSharedRef<FJsonObject> AddSolve = MakeShared<FJsonObject>();
			AddSolve->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddSolve->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveNeutral"));
			AddSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddSolve->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
			AddSolve->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add SolveForcesAndVelocity succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSolve, Result));
		}

		// Add GravityForce at index 0 (before Solve)
		{
			TSharedRef<FJsonObject> AddGravity = MakeShared<FJsonObject>();
			AddGravity->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddGravity->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveNeutral"));
			AddGravity->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddGravity->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
			AddGravity->SetNumberField(TEXT("target_index"), 0);
			AddGravity->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add GravityForce succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddGravity, Result));
		}

		// Add ScaleColor at index 0 (neutral module with 0 dependencies)
		{
			TSharedRef<FJsonObject> AddScaleColor = MakeShared<FJsonObject>();
			AddScaleColor->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddScaleColor->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveNeutral"));
			AddScaleColor->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddScaleColor->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
			AddScaleColor->SetNumberField(TEXT("target_index"), 0);
			AddScaleColor->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add ScaleColor at index 0 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddScaleColor, Result));
		}
		// Stack: [ScaleColor (0), GravityForce (1), SolveForcesAndVelocity (2)]

		// Move ScaleColor from index 0 to index 1 (between Gravity and Solve)
		// Gravity's PostDependency Solve is still at index 2 (after Gravity)!
		{
			TSharedRef<FJsonObject> MoveNeutral = MakeShared<FJsonObject>();
			MoveNeutral->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveNeutral->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveNeutral"));
			MoveNeutral->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveNeutral->SetNumberField(TEXT("module_index"), 0);
			MoveNeutral->SetNumberField(TEXT("target_index"), 1);
			MoveNeutral->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
			MoveNeutral->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Moving neutral module preserves dependencies and succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveNeutral, Result));
		}

		// Remove ScaleColor from index 1 -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> RemoveNeutral = MakeShared<FJsonObject>();
			RemoveNeutral->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveNeutral->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveNeutral"));
			RemoveNeutral->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveNeutral->SetNumberField(TEXT("module_index"), 1);
			RemoveNeutral->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
			RemoveNeutral->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Removing neutral module preserves dependencies and succeeds"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveNeutral, Result));
		}
	}

	// =========================================================================
	// Part 4: System Provider Affects Emitter Consumer (MoveRemoveSystem)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemoveSystem")))
	{
		UNiagaraScript* SysSpawnScript = Fixture.System->GetSystemSpawnScript();
		UNiagaraGraph* SysGraph = SysSpawnScript ? VFXForgeNiagaraStackAccess::GetGraphForSource(SysSpawnScript->GetLatestSource()) : nullptr;
		if (SysGraph)
		{
			if (!SysGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::SystemSpawnScript, FGuid()))
			{
				SetupTestStackGraphForScript(SysGraph, ENiagaraScriptUsage::SystemSpawnScript, FGuid());
			}

			UNiagaraScript* BaseSysScript = LoadObject<UNiagaraScript>(nullptr, ModuleSystemLifeCycle);
			if (!BaseSysScript)
			{
				BaseSysScript = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/System/SystemState.SystemState"));
			}
			TestNotNull(TEXT("BaseSysScript is loaded"), BaseSysScript);

			if (BaseSysScript)
			{
				UNiagaraScript* TransientSysProv = DuplicateObject<UNiagaraScript>(BaseSysScript, Fixture.SystemPackage, TEXT("TransientSysProv"));
				FVersionedNiagaraScriptData* SysProvData = TransientSysProv->GetScriptData(TransientSysProv->GetExposedVersion().VersionGuid);
				if (SysProvData)
				{
					SysProvData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::SystemSpawnScript));
					SysProvData->ProvidedDependencies.Empty();
					SysProvData->ProvidedDependencies.Add(FName(TEXT("SystemGlobalDep")));
					SysProvData->RequiredDependencies.Empty();
				}

			// Add TransientSysProv to SystemSpawn
			TSharedRef<FJsonObject> AddSysProv = MakeShared<FJsonObject>();
			AddSysProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddSysProv->SetStringField(TEXT("emitter_name"), TEXT("System"));
			AddSysProv->SetStringField(TEXT("stage"), TEXT("SystemSpawn"));
			AddSysProv->SetStringField(TEXT("module_script_path"), TransientSysProv->GetPathName());
			AddSysProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add TransientSysProv to SystemSpawn succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSysProv, Result));

			// Add consumer in MoveRemoveSystem's ParticleUpdate requiring SystemGlobalDep
			UNiagaraScript* TransientSysCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientSysCons"));
			FVersionedNiagaraScriptData* SysConsData = TransientSysCons->GetScriptData(TransientSysCons->GetExposedVersion().VersionGuid);
			if (SysConsData)
			{
				SysConsData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
				SysConsData->ProvidedDependencies.Empty();
				SysConsData->RequiredDependencies.Empty();
				FNiagaraModuleDependency Dep;
				Dep.Id = FName(TEXT("SystemGlobalDep"));
				Dep.Type = ENiagaraModuleDependencyType::PreDependency;
				Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
				SysConsData->RequiredDependencies.Add(Dep);
			}

			TSharedRef<FJsonObject> AddSysCons = MakeShared<FJsonObject>();
			AddSysCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddSysCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveSystem"));
			AddSysCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddSysCons->SetStringField(TEXT("module_script_path"), TransientSysCons->GetPathName());
			AddSysCons->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Add consumer requiring SystemGlobalDep to emitter succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSysCons, Result));

			// Now attempt removing TransientSysProv from SystemSpawn!
			// Must be REFUSED because emitter consumer requires SystemGlobalDep!
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> RemoveSysProv = MakeShared<FJsonObject>();
			RemoveSysProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveSysProv->SetStringField(TEXT("emitter_name"), TEXT("System"));
			RemoveSysProv->SetStringField(TEXT("stage"), TEXT("SystemSpawn"));
			RemoveSysProv->SetNumberField(TEXT("module_index"), 0);
			RemoveSysProv->SetStringField(TEXT("expected_module_script_path"), TransientSysProv->GetPathName());
			RemoveSysProv->SetBoolField(TEXT("save_asset"), false);

			Result.Reset();
			TestFalse(TEXT("Removing System provider required by emitter consumer is refused"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveSysProv, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches SystemGlobalDep"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("SystemGlobalDep")));
			}
			TestFalse(TEXT("Package remains clean on system provider refusal"), Fixture.SystemPackage->IsDirty());
		}
	}
}

	// =========================================================================
	// Part 5: Disabled Consumer Allows Provider Removal/Movement (MoveRemoveDisabled)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemoveDisabled")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientDisProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientDisProv"));
		FVersionedNiagaraScriptData* DisProvData = TransientDisProv->GetScriptData(TransientDisProv->GetExposedVersion().VersionGuid);
		if (DisProvData)
		{
			DisProvData->ProvidedDependencies.Empty();
			DisProvData->ProvidedDependencies.Add(FName(TEXT("DisConsumerDep")));
			DisProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientDisCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientDisCons"));
		FVersionedNiagaraScriptData* DisConsData = TransientDisCons->GetScriptData(TransientDisCons->GetExposedVersion().VersionGuid);
		if (DisConsData)
		{
			DisConsData->ProvidedDependencies.Empty();
			DisConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("DisConsumerDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			DisConsData->RequiredDependencies.Add(Dep);
		}

		// Add DisProv at index 0
		{
			TSharedRef<FJsonObject> AddProv = MakeShared<FJsonObject>();
			AddProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			AddProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv->SetStringField(TEXT("module_script_path"), TransientDisProv->GetPathName());
			AddProv->SetNumberField(TEXT("target_index"), 0);
			AddProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add DisProv at index 0 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv, Result));
		}

		// Add DisCons at index 1
		{
			TSharedRef<FJsonObject> AddCons = MakeShared<FJsonObject>();
			AddCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			AddCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddCons->SetStringField(TEXT("module_script_path"), TransientDisCons->GetPathName());
			AddCons->SetNumberField(TEXT("target_index"), 1);
			AddCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add DisCons at index 1 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCons, Result));
		}

		// 1. When consumer is ACTIVE: removing provider is REFUSED
		{
			TSharedRef<FJsonObject> RemoveProv = MakeShared<FJsonObject>();
			RemoveProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveProv->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			RemoveProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveProv->SetNumberField(TEXT("module_index"), 0);
			RemoveProv->SetStringField(TEXT("expected_module_script_path"), TransientDisProv->GetPathName());
			RemoveProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Removing provider when consumer is active is refused"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveProv, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
		}

		// 2. DISABLE the consumer module via SetModuleEnabled
		{
			TSharedRef<FJsonObject> DisableConsReq = MakeShared<FJsonObject>();
			DisableConsReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			DisableConsReq->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			DisableConsReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			DisableConsReq->SetNumberField(TEXT("module_index"), 1);
			DisableConsReq->SetStringField(TEXT("expected_module_script_path"), TransientDisCons->GetPathName());
			DisableConsReq->SetBoolField(TEXT("enabled"), false);
			DisableConsReq->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Disabling consumer module succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableConsReq, Result));
		}

		// 3. When consumer is DISABLED: moving provider after disabled consumer SUCCEEDS!
		{
			TSharedRef<FJsonObject> MoveProvAfterDisCons = MakeShared<FJsonObject>();
			MoveProvAfterDisCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveProvAfterDisCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			MoveProvAfterDisCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveProvAfterDisCons->SetNumberField(TEXT("module_index"), 0);
			MoveProvAfterDisCons->SetNumberField(TEXT("target_index"), 1);
			MoveProvAfterDisCons->SetStringField(TEXT("expected_module_script_path"), TransientDisProv->GetPathName());
			MoveProvAfterDisCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Moving provider after disabled consumer succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveProvAfterDisCons, Result));
		}

		// 4. When consumer is DISABLED: removing provider SUCCEEDS!
		{
			TSharedRef<FJsonObject> RemoveProvDis = MakeShared<FJsonObject>();
			RemoveProvDis->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveProvDis->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveDisabled"));
			RemoveProvDis->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveProvDis->SetNumberField(TEXT("module_index"), 1); // DisProv is now at index 1
			RemoveProvDis->SetStringField(TEXT("expected_module_script_path"), TransientDisProv->GetPathName());
			RemoveProvDis->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Removing provider when consumer is disabled succeeds"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveProvDis, Result));
		}

		TestEqual(TEXT("MoveRemoveDisabled count is now 1 (only disabled consumer remains)"), Fixture.ModuleCount(TEXT("MoveRemoveDisabled"), ENiagaraScriptUsage::ParticleUpdateScript), 1);
	}

	// =========================================================================
	// Part 6: Unrelated Already-Broken Baseline Move & Remove (MoveRemoveBrokenBaseline)
	// =========================================================================
	if (Fixture.AttachSource(TEXT("MoveRemoveBrokenBaseline")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		// Add BrokenCons initially without dependencies so AddModule passes
		UNiagaraScript* TransientBrokenCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientBrokenCons"));
		FVersionedNiagaraScriptData* BrokenData = TransientBrokenCons->GetScriptData(TransientBrokenCons->GetExposedVersion().VersionGuid);
		if (BrokenData)
		{
			BrokenData->ProvidedDependencies.Empty();
			BrokenData->RequiredDependencies.Empty();
		}

		{
			TSharedRef<FJsonObject> AddBrokenCons = MakeShared<FJsonObject>();
			AddBrokenCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddBrokenCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			AddBrokenCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddBrokenCons->SetStringField(TEXT("module_script_path"), TransientBrokenCons->GetPathName());
			AddBrokenCons->SetNumberField(TEXT("target_index"), 0);
			AddBrokenCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add initial candidate for BrokenCons succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddBrokenCons, Result));
		}

		// Inject an unsatisfied dependency into BrokenCons to create an authentic already-broken baseline
		if (BrokenData)
		{
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("GhostMissingDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			BrokenData->RequiredDependencies.Add(Dep);
		}

		// Add two neutral modules (ScaleColor and a duplicate)
		{
			TSharedRef<FJsonObject> AddNeutral1 = MakeShared<FJsonObject>();
			AddNeutral1->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddNeutral1->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			AddNeutral1->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddNeutral1->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
			AddNeutral1->SetNumberField(TEXT("target_index"), 1);
			AddNeutral1->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral1 succeeds under broken baseline"), FVFXForgeNiagaraStructureOperations::AddModule(AddNeutral1, Result));
		}

		UNiagaraScript* BaseScaleColor = LoadObject<UNiagaraScript>(nullptr, ModuleScaleColor);
		UNiagaraScript* TransientNeutral2 = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutral2"));
		{
			TSharedRef<FJsonObject> AddNeutral2 = MakeShared<FJsonObject>();
			AddNeutral2->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddNeutral2->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			AddNeutral2->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddNeutral2->SetStringField(TEXT("module_script_path"), TransientNeutral2->GetPathName());
			AddNeutral2->SetNumberField(TEXT("target_index"), 2);
			AddNeutral2->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral2 succeeds under broken baseline"), FVFXForgeNiagaraStructureOperations::AddModule(AddNeutral2, Result));
		}
		// Stack: [BrokenCons (0), Neutral1 (1), Neutral2 (2)]

		// 1. Move unrelated neutral module (Neutral1 from 1 to 2) -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> MoveNeutral = MakeShared<FJsonObject>();
			MoveNeutral->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveNeutral->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			MoveNeutral->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveNeutral->SetNumberField(TEXT("module_index"), 1);
			MoveNeutral->SetNumberField(TEXT("target_index"), 2);
			MoveNeutral->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
			MoveNeutral->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Moving unrelated module under already-broken baseline succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveNeutral, Result));
		}
		// Stack is now: [BrokenCons (0), Neutral2 (1), Neutral1 (2)]

		// 2. Move already-broken consumer itself (BrokenCons from 0 to 1) -> SUCCEEDS!
		// Since BrokenCons's requirement was never satisfied, prospective delta does not lose any satisfied requirement!
		{
			TSharedRef<FJsonObject> MoveBrokenCons = MakeShared<FJsonObject>();
			MoveBrokenCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			MoveBrokenCons->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			MoveBrokenCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			MoveBrokenCons->SetNumberField(TEXT("module_index"), 0);
			MoveBrokenCons->SetNumberField(TEXT("target_index"), 1);
			MoveBrokenCons->SetStringField(TEXT("expected_module_script_path"), TransientBrokenCons->GetPathName());
			MoveBrokenCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Moving already-broken consumer itself without worsening satisfied requirements succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(MoveBrokenCons, Result));
		}
		// Stack is now: [Neutral2 (0), BrokenCons (1), Neutral1 (2)]

		// 3. Remove unrelated neutral module (Neutral1 at index 2) -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> RemoveNeutral = MakeShared<FJsonObject>();
			RemoveNeutral->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			RemoveNeutral->SetStringField(TEXT("emitter_name"), TEXT("MoveRemoveBrokenBaseline"));
			RemoveNeutral->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			RemoveNeutral->SetNumberField(TEXT("module_index"), 2);
			RemoveNeutral->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
			RemoveNeutral->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Removing unrelated module under already-broken baseline succeeds"), FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveNeutral, Result));
		}

		TestEqual(TEXT("MoveRemoveBrokenBaseline count is now 2"), Fixture.ModuleCount(TEXT("MoveRemoveBrokenBaseline"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
	}


	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeStructureReplacePreflightTest,
	"VFXForge.Niagara.StructureReplacePreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeStructureReplacePreflightTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not create the Replace preflight test fixture."));
		return false;
	}

	UNiagaraScript* BaseGravity = LoadObject<UNiagaraScript>(nullptr, ModuleGravityForce);
	UNiagaraScript* BaseScaleColor = LoadObject<UNiagaraScript>(nullptr, ModuleScaleColor);
	UNiagaraScript* BaseSolve = LoadObject<UNiagaraScript>(nullptr, ModuleSolveForcesAndVelocity);
	UNiagaraScript* BaseSystemLife = LoadObject<UNiagaraScript>(nullptr, ModuleSystemLifeCycle);
	if (!BaseGravity || !BaseScaleColor || !BaseSolve || !BaseSystemLife)
	{
		AddError(TEXT("Could not load base Niagara scripts for Replace preflight test."));
		return false;
	}

	// =========================================================================
	// 1. Positive Provider Retained Replacement: Replace provider with another provider providing the same dependency
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceRetain")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvRetain"));
		FVersionedNiagaraScriptData* PreProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (PreProvData)
		{
			PreProvData->ProvidedDependencies.Empty();
			PreProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			PreProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsRetain"));
		FVersionedNiagaraScriptData* PreConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (PreConsData)
		{
			PreConsData->ProvidedDependencies.Empty();
			PreConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			PreConsData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientAltPreProv = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientAltPreProvRetain"));
		FVersionedNiagaraScriptData* AltPreProvData = TransientAltPreProv->GetScriptData(TransientAltPreProv->GetExposedVersion().VersionGuid);
		if (AltPreProvData)
		{
			AltPreProvData->ProvidedDependencies.Empty();
			AltPreProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			AltPreProvData->RequiredDependencies.Empty();
		}

		// Add PreProv at index 0
		{
			TSharedRef<FJsonObject> AddProv = MakeShared<FJsonObject>();
			AddProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceRetain"));
			AddProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddProv->SetNumberField(TEXT("target_index"), 0);
			AddProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv, Result));
		}

		// Add PreCons at index 1
		{
			TSharedRef<FJsonObject> AddCons = MakeShared<FJsonObject>();
			AddCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddCons->SetStringField(TEXT("emitter_name"), TEXT("ReplaceRetain"));
			AddCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddCons->SetStringField(TEXT("module_script_path"), TransientPreCons->GetPathName());
			AddCons->SetNumberField(TEXT("target_index"), 1);
			AddCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreCons succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCons, Result));
		}
		const FString PrevName = Fixture.Modules(TEXT("ReplaceRetain"), ENiagaraScriptUsage::ParticleUpdateScript)[0]->GetFunctionName();
		TestEqual(TEXT("ReplaceRetain count is 2"), Fixture.ModuleCount(TEXT("ReplaceRetain"), ENiagaraScriptUsage::ParticleUpdateScript), 2);

		// Case 1: Replace PreProv at 0 with AltPreProv (which also provides CustomPreDep) -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> ReplaceProv = MakeShared<FJsonObject>();
			ReplaceProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceRetain"));
			ReplaceProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceProv->SetNumberField(TEXT("module_index"), 0);
			ReplaceProv->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			ReplaceProv->SetStringField(TEXT("new_module_script_path"), TransientAltPreProv->GetPathName());
			ReplaceProv->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Replacing provider with alternate provider supplying same dependency succeeds"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceProv, Result));
			TestEqual(TEXT("Module count remains 2 after replace"), Fixture.ModuleCount(TEXT("ReplaceRetain"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
			if (Result.IsValid())
			{
				TestEqual(TEXT("Operation is replace"), Result->GetStringField(TEXT("operation")), FString(TEXT("replace")));
				TestEqual(TEXT("Previous module name matches"), Result->GetStringField(TEXT("previous_module_name")), PrevName);
			}
		}
	}

	// =========================================================================
	// 2. Negative Provider Lost Refusal: Replace provider with non-provider refuses with DEPENDENCY_PROVIDER_REQUIRED
	//    Assert clean package preservation, snapshot pointer equality, and initially-dirty preservation.
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceLost")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvLost"));
		FVersionedNiagaraScriptData* PreProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (PreProvData)
		{
			PreProvData->ProvidedDependencies.Empty();
			PreProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			PreProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsLost"));
		FVersionedNiagaraScriptData* PreConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (PreConsData)
		{
			PreConsData->ProvidedDependencies.Empty();
			PreConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			PreConsData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralLost"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		// Add PreProv at 0, PreCons at 1
		{
			TSharedRef<FJsonObject> AddProv = MakeShared<FJsonObject>();
			AddProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceLost"));
			AddProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddProv->SetNumberField(TEXT("target_index"), 0);
			AddProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv, Result));
		}
		{
			TSharedRef<FJsonObject> AddCons = MakeShared<FJsonObject>();
			AddCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddCons->SetStringField(TEXT("emitter_name"), TEXT("ReplaceLost"));
			AddCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddCons->SetStringField(TEXT("module_script_path"), TransientPreCons->GetPathName());
			AddCons->SetNumberField(TEXT("target_index"), 1);
			AddCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreCons succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCons, Result));
		}

		const TArray<UNiagaraNodeFunctionCall*> SnapshotBefore =
			Fixture.Modules(TEXT("ReplaceLost"), ENiagaraScriptUsage::ParticleUpdateScript);
		TestEqual(TEXT("ReplaceLost initial module count is 2"), SnapshotBefore.Num(), 2);

		// Case 2a: Refusal on clean package
		Fixture.SystemPackage->SetDirtyFlag(false);
		TSharedRef<FJsonObject> ReplaceLostReq = MakeShared<FJsonObject>();
		ReplaceLostReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
		ReplaceLostReq->SetStringField(TEXT("emitter_name"), TEXT("ReplaceLost"));
		ReplaceLostReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ReplaceLostReq->SetNumberField(TEXT("module_index"), 0);
		ReplaceLostReq->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
		ReplaceLostReq->SetStringField(TEXT("new_module_script_path"), TransientNeutral->GetPathName());
		ReplaceLostReq->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Replacing required provider with neutral module is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceLostReq, Result));
		TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
		if (Result.IsValid())
		{
			TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("CustomPreDep")));
			TestEqual(TEXT("Consumer name matches"), Result->GetStringField(TEXT("consumer_module_name")), SnapshotBefore[1]->GetFunctionName());
		}
		TestFalse(TEXT("Package remains clean on replacement refusal"), Fixture.SystemPackage->IsDirty());

		// Snapshot pointer and count equality
		const TArray<UNiagaraNodeFunctionCall*> SnapshotAfter =
			Fixture.Modules(TEXT("ReplaceLost"), ENiagaraScriptUsage::ParticleUpdateScript);
		TestEqual(TEXT("Module count unchanged after refusal"), SnapshotAfter.Num(), SnapshotBefore.Num());
		bool bPointersMatch = (SnapshotAfter.Num() == SnapshotBefore.Num());
		if (bPointersMatch)
		{
			for (int32 Idx = 0; Idx < SnapshotBefore.Num(); ++Idx)
			{
				if (SnapshotBefore[Idx] != SnapshotAfter[Idx])
				{
					bPointersMatch = false;
					break;
				}
			}
		}
		TestTrue(TEXT("Ordered module pointers identical after replacement refusal"), bPointersMatch);

		// Case 2b: Initially-dirty preservation
		Fixture.SystemPackage->SetDirtyFlag(true);
		Result.Reset();
		TestFalse(TEXT("Replacing required provider is refused when initially dirty"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceLostReq, Result));
		TestTrue(TEXT("Initially-dirty package remains dirty on replacement refusal"), Fixture.SystemPackage->IsDirty());
	}

	// =========================================================================
	// 3. Positive Alternative in Stack: Old provider replaced by neutral module, but alternate provider earlier in stack satisfies consumer
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceAltProv")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv1 = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProv1Alt"));
		FVersionedNiagaraScriptData* Prov1Data = TransientPreProv1->GetScriptData(TransientPreProv1->GetExposedVersion().VersionGuid);
		if (Prov1Data)
		{
			Prov1Data->ProvidedDependencies.Empty();
			Prov1Data->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			Prov1Data->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreProv2 = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientPreProv2Alt"));
		FVersionedNiagaraScriptData* Prov2Data = TransientPreProv2->GetScriptData(TransientPreProv2->GetExposedVersion().VersionGuid);
		if (Prov2Data)
		{
			Prov2Data->ProvidedDependencies.Empty();
			Prov2Data->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			Prov2Data->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsAlt"));
		FVersionedNiagaraScriptData* ConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (ConsData)
		{
			ConsData->ProvidedDependencies.Empty();
			ConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ConsData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralAlt"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		// Stack: Prov1 (0), Prov2 (1), Cons (2)
		{
			TSharedRef<FJsonObject> AddP1 = MakeShared<FJsonObject>();
			AddP1->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP1->SetStringField(TEXT("emitter_name"), TEXT("ReplaceAltProv"));
			AddP1->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP1->SetStringField(TEXT("module_script_path"), TransientPreProv1->GetPathName());
			AddP1->SetNumberField(TEXT("target_index"), 0);
			AddP1->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Prov1 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP1, Result));
		}
		{
			TSharedRef<FJsonObject> AddP2 = MakeShared<FJsonObject>();
			AddP2->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP2->SetStringField(TEXT("emitter_name"), TEXT("ReplaceAltProv"));
			AddP2->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP2->SetStringField(TEXT("module_script_path"), TransientPreProv2->GetPathName());
			AddP2->SetNumberField(TEXT("target_index"), 1);
			AddP2->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Prov2 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP2, Result));
		}
		{
			TSharedRef<FJsonObject> AddC = MakeShared<FJsonObject>();
			AddC->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddC->SetStringField(TEXT("emitter_name"), TEXT("ReplaceAltProv"));
			AddC->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddC->SetStringField(TEXT("module_script_path"), TransientPreCons->GetPathName());
			AddC->SetNumberField(TEXT("target_index"), 2);
			AddC->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Cons succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddC, Result));
		}
		TestEqual(TEXT("ReplaceAltProv count is 3"), Fixture.ModuleCount(TEXT("ReplaceAltProv"), ENiagaraScriptUsage::ParticleUpdateScript), 3);

		// Case 3: Replace Prov1 at 0 with Neutral -> Prov2 at 1 still satisfies Cons at 2!
		{
			TSharedRef<FJsonObject> ReplaceP1 = MakeShared<FJsonObject>();
			ReplaceP1->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceP1->SetStringField(TEXT("emitter_name"), TEXT("ReplaceAltProv"));
			ReplaceP1->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceP1->SetNumberField(TEXT("module_index"), 0);
			ReplaceP1->SetStringField(TEXT("expected_module_script_path"), TransientPreProv1->GetPathName());
			ReplaceP1->SetStringField(TEXT("new_module_script_path"), TransientNeutral->GetPathName());
			ReplaceP1->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Replacing Prov1 succeeds because alternate Prov2 exists in stack"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceP1, Result));
			TestEqual(TEXT("ReplaceAltProv count remains 3"), Fixture.ModuleCount(TEXT("ReplaceAltProv"), ENiagaraScriptUsage::ParticleUpdateScript), 3);
		}
	}

	// =========================================================================
	// 4. Candidate Missing Dependency & Order Violation
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceCandidateReq")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralCandReq"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvCandReq"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientReqMissing = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientReqMissingCand"));
		FVersionedNiagaraScriptData* ReqMissingData = TransientReqMissing->GetScriptData(TransientReqMissing->GetExposedVersion().VersionGuid);
		if (ReqMissingData)
		{
			ReqMissingData->ProvidedDependencies.Empty();
			ReqMissingData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("GhostDepCand"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ReqMissingData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsCand"));
		FVersionedNiagaraScriptData* PreConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (PreConsData)
		{
			PreConsData->ProvidedDependencies.Empty();
			PreConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			PreConsData->RequiredDependencies.Add(Dep);
		}

		// Stack: Neutral (0), PreProv (1)
		{
			TSharedRef<FJsonObject> AddN = MakeShared<FJsonObject>();
			AddN->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddN->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandidateReq"));
			AddN->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddN->SetStringField(TEXT("module_script_path"), TransientNeutral->GetPathName());
			AddN->SetNumberField(TEXT("target_index"), 0);
			AddN->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddN, Result));
		}
		{
			TSharedRef<FJsonObject> AddP = MakeShared<FJsonObject>();
			AddP->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandidateReq"));
			AddP->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddP->SetNumberField(TEXT("target_index"), 1);
			AddP->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP, Result));
		}

		// Case 4a: Candidate missing dependency -> MISSING_DEPENDENCY
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceMissing = MakeShared<FJsonObject>();
			ReplaceMissing->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceMissing->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandidateReq"));
			ReplaceMissing->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceMissing->SetNumberField(TEXT("module_index"), 0);
			ReplaceMissing->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceMissing->SetStringField(TEXT("new_module_script_path"), TransientReqMissing->GetPathName());
			ReplaceMissing->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Candidate with missing dependency is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceMissing, Result));
			TestEqual(TEXT("Error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("GhostDepCand")));
			}
			TestFalse(TEXT("Package remains clean on missing candidate dependency"), Fixture.SystemPackage->IsDirty());
		}

		// Case 4b: Candidate order violation: PreCons requires PreDependency, but provider is at index 1 -> DEPENDENCY_ORDER_VIOLATION
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceOrder = MakeShared<FJsonObject>();
			ReplaceOrder->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceOrder->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandidateReq"));
			ReplaceOrder->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceOrder->SetNumberField(TEXT("module_index"), 0);
			ReplaceOrder->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceOrder->SetStringField(TEXT("new_module_script_path"), TransientPreCons->GetPathName());
			ReplaceOrder->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Candidate with order violation is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceOrder, Result));
			TestEqual(TEXT("Error code is DEPENDENCY_ORDER_VIOLATION"), ErrorCode(Result), FString(TEXT("DEPENDENCY_ORDER_VIOLATION")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("CustomPreDep")));
				TestEqual(TEXT("Target index is 0"), Result->GetIntegerField(TEXT("target_index")), 0);
			}
			TestFalse(TEXT("Package remains clean on order violation"), Fixture.SystemPackage->IsDirty());
		}
	}

	// =========================================================================
	// 5. Candidate Cannot Rely on Removed Old Provider or Self
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceNoOldOrSelf")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvNoOld"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsNoOld"));
		FVersionedNiagaraScriptData* ConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (ConsData)
		{
			ConsData->ProvidedDependencies.Empty();
			ConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ConsData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientReqSelf = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientReqSelfCand"));
		FVersionedNiagaraScriptData* SelfData = TransientReqSelf->GetScriptData(TransientReqSelf->GetExposedVersion().VersionGuid);
		if (SelfData)
		{
			SelfData->ProvidedDependencies.Empty();
			SelfData->ProvidedDependencies.Add(FName(TEXT("SelfDep")));
			SelfData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("SelfDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			SelfData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralNoOld"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		// Stack: PreProv (0), Neutral (1)
		{
			TSharedRef<FJsonObject> AddP = MakeShared<FJsonObject>();
			AddP->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP->SetStringField(TEXT("emitter_name"), TEXT("ReplaceNoOldOrSelf"));
			AddP->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddP->SetNumberField(TEXT("target_index"), 0);
			AddP->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP, Result));
		}
		{
			TSharedRef<FJsonObject> AddN = MakeShared<FJsonObject>();
			AddN->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddN->SetStringField(TEXT("emitter_name"), TEXT("ReplaceNoOldOrSelf"));
			AddN->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddN->SetStringField(TEXT("module_script_path"), TransientNeutral->GetPathName());
			AddN->SetNumberField(TEXT("target_index"), 1);
			AddN->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddN, Result));
		}

		// Case 5a: Candidate requires CustomPreDep. Replaces PreProv at index 0. Old PreProv is removed, so candidate cannot rely on it!
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceOldProv = MakeShared<FJsonObject>();
			ReplaceOldProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceOldProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceNoOldOrSelf"));
			ReplaceOldProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceOldProv->SetNumberField(TEXT("module_index"), 0);
			ReplaceOldProv->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			ReplaceOldProv->SetStringField(TEXT("new_module_script_path"), TransientPreCons->GetPathName());
			ReplaceOldProv->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Candidate cannot rely on removed old provider"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceOldProv, Result));
			TestEqual(TEXT("Error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("CustomPreDep")));
			}
			TestFalse(TEXT("Package remains clean on refusal"), Fixture.SystemPackage->IsDirty());
		}

		// Case 5b: Candidate provides and requires SelfDep. Candidate cannot self-satisfy!
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceSelf = MakeShared<FJsonObject>();
			ReplaceSelf->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceSelf->SetStringField(TEXT("emitter_name"), TEXT("ReplaceNoOldOrSelf"));
			ReplaceSelf->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceSelf->SetNumberField(TEXT("module_index"), 1);
			ReplaceSelf->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceSelf->SetStringField(TEXT("new_module_script_path"), TransientReqSelf->GetPathName());
			ReplaceSelf->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Candidate cannot self-satisfy its own dependency"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceSelf, Result));
			TestEqual(TEXT("Error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
			if (Result.IsValid())
			{
				TestEqual(TEXT("Dependency ID matches"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("SelfDep")));
			}
			TestFalse(TEXT("Package remains clean on refusal"), Fixture.SystemPackage->IsDirty());
		}
	}

	// =========================================================================
	// 6. Removed Consumer Requirements Not Falsely Retained
	//    Old module is a consumer whose requirement WAS SATISFIED at baseline.
	//    Replacing it with a neutral module must succeed by skipping the removed
	//    consumer's requirement (Key.ConsumerNodeGuid == OldModule.NodeGuid).
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceOldCons")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvForOldCons"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientOldCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientOldConsToReplace"));
		FVersionedNiagaraScriptData* OldConsData = TransientOldCons->GetScriptData(TransientOldCons->GetExposedVersion().VersionGuid);
		if (OldConsData)
		{
			OldConsData->ProvidedDependencies.Empty();
			OldConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			OldConsData->RequiredDependencies.Add(Dep);
		}

		// Add PreProv at index 0
		{
			TSharedRef<FJsonObject> AddProv = MakeShared<FJsonObject>();
			AddProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceOldCons"));
			AddProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddProv->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddProv->SetNumberField(TEXT("target_index"), 0);
			AddProv->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddProv, Result));
		}

		// Add OldCons at index 1 (satisfied by PreProv at index 0)
		{
			TSharedRef<FJsonObject> AddOld = MakeShared<FJsonObject>();
			AddOld->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddOld->SetStringField(TEXT("emitter_name"), TEXT("ReplaceOldCons"));
			AddOld->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddOld->SetStringField(TEXT("module_script_path"), TransientOldCons->GetPathName());
			AddOld->SetNumberField(TEXT("target_index"), 1);
			AddOld->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add OldCons with satisfied dependency succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddOld, Result));
		}
		TestEqual(TEXT("ReplaceOldCons initial count is 2"), Fixture.ModuleCount(TEXT("ReplaceOldCons"), ENiagaraScriptUsage::ParticleUpdateScript), 2);

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralReplaceOld"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		// Case 6: Replace OldCons at index 1 with neutral module.
		// OldCons's requirement CustomPreDep was satisfied in BaselineSatisfied!
		// Preflight must skip OldCons requirements (Key.ConsumerNodeGuid == OldModule.NodeGuid) and SUCCEED.
		{
			TSharedRef<FJsonObject> ReplaceOld = MakeShared<FJsonObject>();
			ReplaceOld->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceOld->SetStringField(TEXT("emitter_name"), TEXT("ReplaceOldCons"));
			ReplaceOld->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceOld->SetNumberField(TEXT("module_index"), 1);
			ReplaceOld->SetStringField(TEXT("expected_module_script_path"), TransientOldCons->GetPathName());
			ReplaceOld->SetStringField(TEXT("new_module_script_path"), TransientNeutral->GetPathName());
			ReplaceOld->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Replacing baseline-satisfied consumer with neutral module succeeds via skip-removed-consumer branch"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceOld, Result));
			TestEqual(TEXT("ReplaceOldCons count remains 2"), Fixture.ModuleCount(TEXT("ReplaceOldCons"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
		}
	}

	// =========================================================================
	// 7. Stage & Version Mismatch Refusal
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceStageVersion")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvStageVer"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
			ProvData->Version.MajorVersion = 1;
			ProvData->Version.MinorVersion = 0;
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralStageVer"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientReqVer2 = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientReqVer2Cand"));
		FVersionedNiagaraScriptData* Ver2Data = TransientReqVer2->GetScriptData(TransientReqVer2->GetExposedVersion().VersionGuid);
		if (Ver2Data)
		{
			Ver2Data->ProvidedDependencies.Empty();
			Ver2Data->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			Dep.RequiredVersion = TEXT("2.0");
			Ver2Data->RequiredDependencies.Add(Dep);
		}

		// Stack: PreProv (0), Neutral (1)
		{
			TSharedRef<FJsonObject> AddP = MakeShared<FJsonObject>();
			AddP->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP->SetStringField(TEXT("emitter_name"), TEXT("ReplaceStageVersion"));
			AddP->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddP->SetNumberField(TEXT("target_index"), 0);
			AddP->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP, Result));
		}
		{
			TSharedRef<FJsonObject> AddN = MakeShared<FJsonObject>();
			AddN->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddN->SetStringField(TEXT("emitter_name"), TEXT("ReplaceStageVersion"));
			AddN->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddN->SetStringField(TEXT("module_script_path"), TransientNeutral->GetPathName());
			AddN->SetNumberField(TEXT("target_index"), 1);
			AddN->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddN, Result));
		}

		// Case 7a: Stage incompatible refusal: SystemLifeCycle in ParticleUpdate stage -> STAGE_INCOMPATIBLE
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceStageBad = MakeShared<FJsonObject>();
			ReplaceStageBad->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceStageBad->SetStringField(TEXT("emitter_name"), TEXT("ReplaceStageVersion"));
			ReplaceStageBad->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceStageBad->SetNumberField(TEXT("module_index"), 1);
			ReplaceStageBad->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceStageBad->SetStringField(TEXT("new_module_script_path"), BaseSystemLife->GetPathName());
			ReplaceStageBad->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Replacing with stage-incompatible module is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceStageBad, Result));
			TestEqual(TEXT("Error code is STAGE_INCOMPATIBLE"), ErrorCode(Result), FString(TEXT("STAGE_INCOMPATIBLE")));
			TestFalse(TEXT("Package remains clean on STAGE_INCOMPATIBLE refusal"), Fixture.SystemPackage->IsDirty());
		}

		// Case 7b: Version mismatch refusal: Provider is 1.0, candidate requires 2.0 -> MISSING_DEPENDENCY
		{
			Fixture.SystemPackage->SetDirtyFlag(false);
			TSharedRef<FJsonObject> ReplaceVerMismatch = MakeShared<FJsonObject>();
			ReplaceVerMismatch->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceVerMismatch->SetStringField(TEXT("emitter_name"), TEXT("ReplaceStageVersion"));
			ReplaceVerMismatch->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceVerMismatch->SetNumberField(TEXT("module_index"), 1);
			ReplaceVerMismatch->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceVerMismatch->SetStringField(TEXT("new_module_script_path"), TransientReqVer2->GetPathName());
			ReplaceVerMismatch->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestFalse(TEXT("Candidate requiring version 2.0 against version 1.0 provider is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceVerMismatch, Result));
			TestEqual(TEXT("Error code is MISSING_DEPENDENCY"), ErrorCode(Result), FString(TEXT("MISSING_DEPENDENCY")));
			TestFalse(TEXT("Package remains clean on version mismatch refusal"), Fixture.SystemPackage->IsDirty());
		}
	}

	// =========================================================================
	// 8. Disabled Existing Consumer Boundary: Replacing provider when consumer is disabled succeeds
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceDisabledCons")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvDis"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsDis"));
		FVersionedNiagaraScriptData* ConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (ConsData)
		{
			ConsData->ProvidedDependencies.Empty();
			ConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ConsData->RequiredDependencies.Add(Dep);
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralDis"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		// Stack: PreProv (0), PreCons (1)
		{
			TSharedRef<FJsonObject> AddP = MakeShared<FJsonObject>();
			AddP->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP->SetStringField(TEXT("emitter_name"), TEXT("ReplaceDisabledCons"));
			AddP->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddP->SetNumberField(TEXT("target_index"), 0);
			AddP->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP, Result));
		}
		{
			TSharedRef<FJsonObject> AddC = MakeShared<FJsonObject>();
			AddC->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddC->SetStringField(TEXT("emitter_name"), TEXT("ReplaceDisabledCons"));
			AddC->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddC->SetStringField(TEXT("module_script_path"), TransientPreCons->GetPathName());
			AddC->SetNumberField(TEXT("target_index"), 1);
			AddC->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreCons succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddC, Result));
		}

		// Disable PreCons at index 1
		{
			TSharedRef<FJsonObject> DisableCons = MakeShared<FJsonObject>();
			DisableCons->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			DisableCons->SetStringField(TEXT("emitter_name"), TEXT("ReplaceDisabledCons"));
			DisableCons->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			DisableCons->SetNumberField(TEXT("module_index"), 1);
			DisableCons->SetStringField(TEXT("expected_module_script_path"), TransientPreCons->GetPathName());
			DisableCons->SetBoolField(TEXT("enabled"), false);
			DisableCons->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Disabling consumer succeeds"), FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableCons, Result));
		}

		// Case 8: When consumer is disabled, replacing provider with neutral module SUCCEEDS!
		{
			TSharedRef<FJsonObject> ReplaceProv = MakeShared<FJsonObject>();
			ReplaceProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceProv->SetStringField(TEXT("emitter_name"), TEXT("ReplaceDisabledCons"));
			ReplaceProv->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceProv->SetNumberField(TEXT("module_index"), 0);
			ReplaceProv->SetStringField(TEXT("expected_module_script_path"), TransientPreProv->GetPathName());
			ReplaceProv->SetStringField(TEXT("new_module_script_path"), TransientNeutral->GetPathName());
			ReplaceProv->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Replacing provider when dependent consumer is disabled succeeds"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceProv, Result));
			TestEqual(TEXT("ReplaceDisabledCons count is 2"), Fixture.ModuleCount(TEXT("ReplaceDisabledCons"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
		}
	}

	// =========================================================================
	// 9. Multi-Emitter System Provider Closure (Two Emitters, Distinct Dependencies)
	//    System provider in SystemSpawn provides SysDepA and SysDepB.
	//    Emitter A consumes SysDepA. Emitter B consumes SysDepB.
	//    Partial candidate provides SysDepA but drops SysDepB:
	//      -> Emitter A closure passes, but Emitter B closure fails!
	//      -> Refuses with DEPENDENCY_PROVIDER_REQUIRED for SysDepB on Emitter B.
	//    Equivalent candidate provides both SysDepA and SysDepB:
	//      -> Both emitters satisfied -> SUCCEEDS!
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceSysMulti_A")) && Fixture.AttachSource(TEXT("ReplaceSysMulti_B")))
	{
		UNiagaraScript* SysSpawnScript = Fixture.System->GetSystemSpawnScript();
		UNiagaraGraph* SysGraph = SysSpawnScript ? VFXForgeNiagaraStackAccess::GetGraphForSource(SysSpawnScript->GetLatestSource()) : nullptr;
		if (SysGraph)
		{
			if (!SysGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::SystemSpawnScript, FGuid()))
			{
				SetupTestStackGraphForScript(SysGraph, ENiagaraScriptUsage::SystemSpawnScript, FGuid());
			}

			UNiagaraScript* BaseSysScript = LoadObject<UNiagaraScript>(nullptr, ModuleSystemLifeCycle);
			if (!BaseSysScript)
			{
				BaseSysScript = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/System/SystemState.SystemState"));
			}
			TestNotNull(TEXT("BaseSysScript is loaded for multi-emitter test"), BaseSysScript);

			if (BaseSysScript)
			{
				// 1. System Provider providing BOTH SysDepA and SysDepB
				UNiagaraScript* TransientSysDualProv = DuplicateObject<UNiagaraScript>(BaseSysScript, Fixture.SystemPackage, TEXT("TransientSysDualProv"));
				FVersionedNiagaraScriptData* DualProvData = TransientSysDualProv->GetScriptData(TransientSysDualProv->GetExposedVersion().VersionGuid);
				if (DualProvData)
				{
					DualProvData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::SystemSpawnScript));
					DualProvData->ProvidedDependencies.Empty();
					DualProvData->ProvidedDependencies.Add(FName(TEXT("SysDepA")));
					DualProvData->ProvidedDependencies.Add(FName(TEXT("SysDepB")));
					DualProvData->RequiredDependencies.Empty();
				}

				// Add TransientSysDualProv to SystemSpawn
				{
					TSharedRef<FJsonObject> AddSysProv = MakeShared<FJsonObject>();
					AddSysProv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
					AddSysProv->SetStringField(TEXT("emitter_name"), TEXT("System"));
					AddSysProv->SetStringField(TEXT("stage"), TEXT("SystemSpawn"));
					AddSysProv->SetStringField(TEXT("module_script_path"), TransientSysDualProv->GetPathName());
					AddSysProv->SetBoolField(TEXT("save_asset"), false);
					TSharedPtr<FJsonObject> Result;
					TestTrue(TEXT("Add TransientSysDualProv to SystemSpawn succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddSysProv, Result));
				}

				// 2. Consumer in Emitter A requiring SysDepA (AllScripts)
				UNiagaraScript* TransientConsA = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientConsA_Multi"));
				FVersionedNiagaraScriptData* ConsAData = TransientConsA->GetScriptData(TransientConsA->GetExposedVersion().VersionGuid);
				if (ConsAData)
				{
					ConsAData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
					ConsAData->ProvidedDependencies.Empty();
					ConsAData->RequiredDependencies.Empty();
					FNiagaraModuleDependency DepA;
					DepA.Id = FName(TEXT("SysDepA"));
					DepA.Type = ENiagaraModuleDependencyType::PreDependency;
					DepA.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
					ConsAData->RequiredDependencies.Add(DepA);
				}
				{
					TSharedRef<FJsonObject> AddConsA = MakeShared<FJsonObject>();
					AddConsA->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
					AddConsA->SetStringField(TEXT("emitter_name"), TEXT("ReplaceSysMulti_A"));
					AddConsA->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
					AddConsA->SetStringField(TEXT("module_script_path"), TransientConsA->GetPathName());
					AddConsA->SetBoolField(TEXT("save_asset"), false);
					TSharedPtr<FJsonObject> Result;
					TestTrue(TEXT("Add ConsA to Emitter A succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddConsA, Result));
				}

				// 3. Consumer in Emitter B requiring SysDepB (AllScripts)
				UNiagaraScript* TransientConsB = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientConsB_Multi"));
				FVersionedNiagaraScriptData* ConsBData = TransientConsB->GetScriptData(TransientConsB->GetExposedVersion().VersionGuid);
				if (ConsBData)
				{
					ConsBData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
					ConsBData->ProvidedDependencies.Empty();
					ConsBData->RequiredDependencies.Empty();
					FNiagaraModuleDependency DepB;
					DepB.Id = FName(TEXT("SysDepB"));
					DepB.Type = ENiagaraModuleDependencyType::PreDependency;
					DepB.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
					ConsBData->RequiredDependencies.Add(DepB);
				}
				{
					TSharedRef<FJsonObject> AddConsB = MakeShared<FJsonObject>();
					AddConsB->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
					AddConsB->SetStringField(TEXT("emitter_name"), TEXT("ReplaceSysMulti_B"));
					AddConsB->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
					AddConsB->SetStringField(TEXT("module_script_path"), TransientConsB->GetPathName());
					AddConsB->SetBoolField(TEXT("save_asset"), false);
					TSharedPtr<FJsonObject> Result;
					TestTrue(TEXT("Add ConsB to Emitter B succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddConsB, Result));
				}

				// Candidate 1: Partial candidate provides SysDepA, drops SysDepB
				UNiagaraScript* TransientSysPartialCand = DuplicateObject<UNiagaraScript>(BaseSysScript, Fixture.SystemPackage, TEXT("TransientSysPartialCand"));
				FVersionedNiagaraScriptData* PartialData = TransientSysPartialCand->GetScriptData(TransientSysPartialCand->GetExposedVersion().VersionGuid);
				if (PartialData)
				{
					PartialData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::SystemSpawnScript));
					PartialData->ProvidedDependencies.Empty();
					PartialData->ProvidedDependencies.Add(FName(TEXT("SysDepA"))); // Has A, missing B!
					PartialData->RequiredDependencies.Empty();
				}

				// Case 9a: Replace in SystemSpawn with partial candidate -> Must refuse because Emitter B loses SysDepB!
				{
					Fixture.SystemPackage->SetDirtyFlag(false);
					TSharedRef<FJsonObject> ReplacePartial = MakeShared<FJsonObject>();
					ReplacePartial->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
					ReplacePartial->SetStringField(TEXT("emitter_name"), TEXT("System"));
					ReplacePartial->SetStringField(TEXT("stage"), TEXT("SystemSpawn"));
					ReplacePartial->SetNumberField(TEXT("module_index"), 0);
					ReplacePartial->SetStringField(TEXT("expected_module_script_path"), TransientSysDualProv->GetPathName());
					ReplacePartial->SetStringField(TEXT("new_module_script_path"), TransientSysPartialCand->GetPathName());
					ReplacePartial->SetBoolField(TEXT("save_asset"), false);

					TSharedPtr<FJsonObject> Result;
					TestFalse(TEXT("Replacing System provider with candidate dropping Emitter B dependency is refused"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplacePartial, Result));
					TestEqual(TEXT("Error code is DEPENDENCY_PROVIDER_REQUIRED"), ErrorCode(Result), FString(TEXT("DEPENDENCY_PROVIDER_REQUIRED")));
					if (Result.IsValid())
					{
						TestEqual(TEXT("Identified lost dependency is SysDepB"), Result->GetStringField(TEXT("dependency_id")), FString(TEXT("SysDepB")));
						const TArray<UNiagaraNodeFunctionCall*> EmitterBModules = Fixture.Modules(TEXT("ReplaceSysMulti_B"), ENiagaraScriptUsage::ParticleUpdateScript);
						if (EmitterBModules.Num() > 0)
						{
							TestEqual(TEXT("Consumer identified is Emitter B's consumer"), Result->GetStringField(TEXT("consumer_module_name")), EmitterBModules[0]->GetFunctionName());
						}
					}
					TestFalse(TEXT("Package remains clean on multi-emitter closure refusal"), Fixture.SystemPackage->IsDirty());
				}

				// Candidate 2: Equivalent candidate provides BOTH SysDepA and SysDepB
				UNiagaraScript* TransientSysEquivCand = DuplicateObject<UNiagaraScript>(BaseSysScript, Fixture.SystemPackage, TEXT("TransientSysEquivCand"));
				FVersionedNiagaraScriptData* EquivData = TransientSysEquivCand->GetScriptData(TransientSysEquivCand->GetExposedVersion().VersionGuid);
				if (EquivData)
				{
					EquivData->ModuleUsageBitmask |= (1 << static_cast<int32>(ENiagaraScriptUsage::SystemSpawnScript));
					EquivData->ProvidedDependencies.Empty();
					EquivData->ProvidedDependencies.Add(FName(TEXT("SysDepA")));
					EquivData->ProvidedDependencies.Add(FName(TEXT("SysDepB")));
					EquivData->RequiredDependencies.Empty();
				}

				// Case 9b: Replace in SystemSpawn with equivalent candidate -> Succeeded!
				{
					TSharedRef<FJsonObject> ReplaceEquiv = MakeShared<FJsonObject>();
					ReplaceEquiv->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
					ReplaceEquiv->SetStringField(TEXT("emitter_name"), TEXT("System"));
					ReplaceEquiv->SetStringField(TEXT("stage"), TEXT("SystemSpawn"));
					ReplaceEquiv->SetNumberField(TEXT("module_index"), 0);
					ReplaceEquiv->SetStringField(TEXT("expected_module_script_path"), TransientSysDualProv->GetPathName());
					ReplaceEquiv->SetStringField(TEXT("new_module_script_path"), TransientSysEquivCand->GetPathName());
					ReplaceEquiv->SetBoolField(TEXT("save_asset"), false);

					TSharedPtr<FJsonObject> Result;
					TestTrue(TEXT("Replacing System provider with candidate preserving all emitter dependencies succeeds"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceEquiv, Result));
				}
			}
		}
	}

	// =========================================================================
	// 10. Candidate-Own Supported Requirement Satisfied by Existing Provider (Positive)
	//     Stack: [Provider (0), Neutral (1)]. Provider provides CustomPreDep.
	//     Candidate requires CustomPreDep as PreDependency.
	//     Replacing Neutral (1) with Candidate:
	//       -> Track 2 evaluates Candidate requirements against prospective stack.
	//       -> Provider (0) precedes Candidate (1) and satisfies requirement.
	//       -> Track 1 has no broken existing consumers.
	//       -> SUCCEEDS! Proves Track 2 is not a universal refusal.
	// =========================================================================
	if (Fixture.AttachSource(TEXT("ReplaceCandReqSatisfied")))
	{
		Fixture.SystemPackage->SetDirtyFlag(false);

		UNiagaraScript* TransientPreProv = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreProvForCandSat"));
		FVersionedNiagaraScriptData* ProvData = TransientPreProv->GetScriptData(TransientPreProv->GetExposedVersion().VersionGuid);
		if (ProvData)
		{
			ProvData->ProvidedDependencies.Empty();
			ProvData->ProvidedDependencies.Add(FName(TEXT("CustomPreDep")));
			ProvData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientNeutral = DuplicateObject<UNiagaraScript>(BaseScaleColor, Fixture.SystemPackage, TEXT("TransientNeutralForCandSat"));
		FVersionedNiagaraScriptData* NeutralData = TransientNeutral->GetScriptData(TransientNeutral->GetExposedVersion().VersionGuid);
		if (NeutralData)
		{
			NeutralData->ProvidedDependencies.Empty();
			NeutralData->RequiredDependencies.Empty();
		}

		UNiagaraScript* TransientPreCons = DuplicateObject<UNiagaraScript>(BaseGravity, Fixture.SystemPackage, TEXT("TransientPreConsForCandSat"));
		FVersionedNiagaraScriptData* ConsData = TransientPreCons->GetScriptData(TransientPreCons->GetExposedVersion().VersionGuid);
		if (ConsData)
		{
			ConsData->ProvidedDependencies.Empty();
			ConsData->RequiredDependencies.Empty();
			FNiagaraModuleDependency Dep;
			Dep.Id = FName(TEXT("CustomPreDep"));
			Dep.Type = ENiagaraModuleDependencyType::PreDependency;
			Dep.ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
			ConsData->RequiredDependencies.Add(Dep);
		}

		// Stack: PreProv (0), Neutral (1)
		{
			TSharedRef<FJsonObject> AddP = MakeShared<FJsonObject>();
			AddP->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddP->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandReqSatisfied"));
			AddP->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddP->SetStringField(TEXT("module_script_path"), TransientPreProv->GetPathName());
			AddP->SetNumberField(TEXT("target_index"), 0);
			AddP->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add PreProv succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddP, Result));
		}
		{
			TSharedRef<FJsonObject> AddN = MakeShared<FJsonObject>();
			AddN->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			AddN->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandReqSatisfied"));
			AddN->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			AddN->SetStringField(TEXT("module_script_path"), TransientNeutral->GetPathName());
			AddN->SetNumberField(TEXT("target_index"), 1);
			AddN->SetBoolField(TEXT("save_asset"), false);
			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Add Neutral succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddN, Result));
		}

		// Replace Neutral at index 1 with Candidate TransientPreCons (which requires CustomPreDep) -> SUCCEEDS!
		{
			TSharedRef<FJsonObject> ReplaceCand = MakeShared<FJsonObject>();
			ReplaceCand->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
			ReplaceCand->SetStringField(TEXT("emitter_name"), TEXT("ReplaceCandReqSatisfied"));
			ReplaceCand->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			ReplaceCand->SetNumberField(TEXT("module_index"), 1);
			ReplaceCand->SetStringField(TEXT("expected_module_script_path"), TransientNeutral->GetPathName());
			ReplaceCand->SetStringField(TEXT("new_module_script_path"), TransientPreCons->GetPathName());
			ReplaceCand->SetBoolField(TEXT("save_asset"), false);

			TSharedPtr<FJsonObject> Result;
			TestTrue(TEXT("Replacing neutral module with candidate whose requirement is satisfied by preceding provider succeeds"), FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceCand, Result));
			TestEqual(TEXT("ReplaceCandReqSatisfied count remains 2"), Fixture.ModuleCount(TEXT("ReplaceCandReqSatisfied"), ENiagaraScriptUsage::ParticleUpdateScript), 2);
		}
	}

	return true;
}

// ---------------------------------------------------------------------------
// 2-Process Structure Roundtrip Persistence Tests (Write / Read)
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraStructurePersistenceWriteTest,
	"VFXForge.Niagara.StructurePersistenceWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraStructurePersistenceWriteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraStructureTest;

	FString PersistenceId;
	if (!ValidatePersistenceId(*this, PersistenceId))
	{
		return false;
	}

	UWorld* RunnerWorld = nullptr;
	if (!ValidatePersistenceRunnerWorld(*this, RunnerWorld))
	{
		return false;
	}

	const FString MountDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgePersistence") / PersistenceId);
	const FString MountRoot = FString::Printf(TEXT("/Game/ForgePersistence_%s/"), *PersistenceId);

	FPersistenceMountPoint MountScope(MountRoot, MountDir);
	if (!MountScope.bMounted)
	{
		AddError(FString::Printf(TEXT("Failed to register mount point %s -> %s"), *MountRoot, *MountDir));
		return false;
	}

	const FString SystemAssetPath = MountRoot + TEXT("NS_RoundtripSystem");
	FString SystemFilename;
	FPackageName::TryConvertLongPackageNameToFilename(SystemAssetPath, SystemFilename, FPackageName::GetAssetPackageExtension());

	// Writer refuses existing target files
	if (FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename))
	{
		AddError(TEXT("Target persistence file already exists on disk; writer refuses overwrite."));
		return false;
	}

	IFileManager::Get().MakeDirectory(*MountDir, true);

	// 1. Create System and Emitter
	UPackage* SysPackage = CreatePackage(*SystemAssetPath);
	if (!TestNotNull(TEXT("CreatePackage SysPackage succeeded"), SysPackage))
	{
		return false;
	}
	SysPackage->MarkAsFullyLoaded();

	UNiagaraSystem* System = NewObject<UNiagaraSystem>(
		SysPackage, TEXT("NS_RoundtripSystem"), RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("System created"), System))
	{
		return false;
	}

	UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);

	UNiagaraEmitter* SourceEmitter = NewObject<UNiagaraEmitter>(
		GetTransientPackage(), TEXT("NE_SourceEmitter"), RF_Transactional);
	if (!TestNotNull(TEXT("SourceEmitter created"), SourceEmitter))
	{
		return false;
	}
	UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter, /*bAddDefaultModulesAndRenderers=*/false);

	const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
		*System, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
	FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
		[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
	if (!TestNotNull(TEXT("Emitter handle found"), Handle))
	{
		return false;
	}
	Handle->SetName(FName(TEXT("RoundtripEmitter")), *System);

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	// 2. Add Modules via public operations
	// (a) EmitterUpdate: Add EmitterState at index 0 (satisfies EmitterLifeCycle dependency), then SpawnRate at index 1
	{
		TSharedRef<FJsonObject> AddState = MakeShared<FJsonObject>();
		AddState->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddState->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddState->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		AddState->SetStringField(TEXT("module_script_path"), ModuleEmitterState);
		AddState->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddState, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add EmitterState succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	{
		TSharedRef<FJsonObject> AddSpawn = MakeShared<FJsonObject>();
		AddSpawn->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddSpawn->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddSpawn->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		AddSpawn->SetStringField(TEXT("module_script_path"), ModuleSpawnRate);
		AddSpawn->SetNumberField(TEXT("target_index"), 1);
		AddSpawn->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddSpawn, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add SpawnRate succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}

	// (b) ParticleUpdate: Build chain
	// Add SolveForcesAndVelocity at index 0
	{
		TSharedRef<FJsonObject> AddSolve = MakeShared<FJsonObject>();
		AddSolve->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddSolve->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddSolve->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddSolve->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
		AddSolve->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddSolve, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add SolveForcesAndVelocity succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Add GravityForce at index 0 (PostDependency on SolveForces satisfied: 0 < 1)
	{
		TSharedRef<FJsonObject> AddGravity = MakeShared<FJsonObject>();
		AddGravity->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddGravity->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddGravity->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddGravity->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		AddGravity->SetNumberField(TEXT("target_index"), 0);
		AddGravity->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddGravity, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add GravityForce succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Add Neutral A: ScaleColor at index 0 (stack: [ScaleColor, GravityForce, SolveForces])
	{
		TSharedRef<FJsonObject> AddColor = MakeShared<FJsonObject>();
		AddColor->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddColor->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddColor->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddColor->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
		AddColor->SetNumberField(TEXT("target_index"), 0);
		AddColor->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddColor, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add ScaleColor succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Add Neutral B: ModuleColor at index 0 (stack: [Color, ScaleColor, GravityForce, SolveForces])
	{
		TSharedRef<FJsonObject> AddColorB = MakeShared<FJsonObject>();
		AddColorB->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddColorB->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddColorB->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddColorB->SetStringField(TEXT("module_script_path"), ModuleColor);
		AddColorB->SetNumberField(TEXT("target_index"), 0);
		AddColorB->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddColorB, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add ModuleColor succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Add Disposable Neutral C: ScaleColor at index 0 (stack: [ScaleColor_Disposable, Color, ScaleColor, GravityForce, SolveForces])
	{
		TSharedRef<FJsonObject> AddDisp = MakeShared<FJsonObject>();
		AddDisp->SetStringField(TEXT("asset_path"), System->GetPathName());
		AddDisp->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		AddDisp->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		AddDisp->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
		AddDisp->SetNumberField(TEXT("target_index"), 0);
		AddDisp->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(AddDisp, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("Add Disposable ScaleColor succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}

	// (c) Author ONE supported finite literal on a SURVIVING module (SpawnRate in EmitterUpdate)
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery InputQuery;
		InputQuery.AssetPath = System->GetPathName();
		InputQuery.EmitterName = TEXT("RoundtripEmitter");
		InputQuery.StageLabel = TEXT("EmitterUpdate");
		InputQuery.ModuleName = TEXT("SpawnRate");
		TSharedPtr<FJsonObject> InputInspectResult;
		const bool bInspectCall = FVFXForgeNiagaraInspection::ReadModuleInputs(InputQuery, InputInspectResult);
		if (!TestTrue(
			*FString::Printf(TEXT("ReadModuleInputs before write succeeds: %s"),
				InputInspectResult.IsValid() ? *ErrorCode(InputInspectResult) : TEXT("None")),
			bInspectCall && InputInspectResult.IsValid()))
		{
			return false;
		}

		FString SpawnRateInputName = TEXT("SpawnRate");
		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (InputInspectResult->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters && Emitters->Num() > 0)
		{
			const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
			if ((*Emitters)[0]->TryGetObject(EmitterObj) && EmitterObj)
			{
				const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
				if ((*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) && Stages && Stages->Num() > 0)
				{
					const TSharedPtr<FJsonObject>* StageObj = nullptr;
					if ((*Stages)[0]->TryGetObject(StageObj) && StageObj)
					{
						const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
						if ((*StageObj)->TryGetArrayField(TEXT("modules"), Modules) && Modules && Modules->Num() > 0)
						{
							const TSharedPtr<FJsonObject>* ModObj = nullptr;
							if ((*Modules)[0]->TryGetObject(ModObj) && ModObj)
							{
								const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
								if ((*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs)
								{
									for (const TSharedPtr<FJsonValue>& InVal : *Inputs)
									{
										const TSharedPtr<FJsonObject>* InObj = nullptr;
										if (InVal->TryGetObject(InObj) && InObj)
										{
											FString InName;
											if ((*InObj)->TryGetStringField(TEXT("name"), InName))
											{
												if (InName.Equals(TEXT("SpawnRate"), ESearchCase::IgnoreCase)
													|| InName.EndsWith(TEXT(".SpawnRate"), ESearchCase::IgnoreCase))
												{
													SpawnRateInputName = InName;
													break;
												}
											}
										}
									}
								}
							}
						}
					}
				}
			}
		}

		TSharedRef<FJsonObject> SetInputReq = MakeShared<FJsonObject>();
		SetInputReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		SetInputReq->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		SetInputReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		SetInputReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
		SetInputReq->SetStringField(TEXT("input_name"), SpawnRateInputName);
		SetInputReq->SetStringField(TEXT("input_type"), TEXT("float"));
		SetInputReq->SetField(TEXT("value"), MakeShared<FJsonValueNumber>(45.0));
		SetInputReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SetInputResult;
		const bool bSetCall = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetInputReq, SetInputResult);
		if (!TestTrue(
			*FString::Printf(TEXT("SetModuleInput SpawnRate to 45.0 succeeds: %s (%s)"),
				*ErrorCode(SetInputResult), *GetErrorMessageOnFailure(SetInputResult, bSetCall)),
			bSetCall))
		{
			return false;
		}
	}

	// (d) Move dependency-neutral module: Move ScaleColor at index 2 to index 1
	// Current stack: [ScaleColor_Disposable (0), Color (1), ScaleColor (2), GravityForce (3), SolveForces (4)]
	{
		TSharedRef<FJsonObject> MoveReq = MakeShared<FJsonObject>();
		MoveReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		MoveReq->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		MoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		MoveReq->SetNumberField(TEXT("module_index"), 2);
		MoveReq->SetNumberField(TEXT("target_index"), 1);
		MoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		MoveReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::MoveModule(MoveReq, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("MoveModule ScaleColor from 2 to 1 succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Stack is now: [ScaleColor_Disposable (0), ScaleColor (1), Color (2), GravityForce (3), SolveForces (4)]

	// (e) Toggle chosen surviving module to known enabled/disabled final state: Disable ScaleColor at index 1
	{
		TSharedRef<FJsonObject> DisableReq = MakeShared<FJsonObject>();
		DisableReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		DisableReq->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		DisableReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		DisableReq->SetNumberField(TEXT("module_index"), 1);
		DisableReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		DisableReq->SetBoolField(TEXT("enabled"), false);
		DisableReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::SetModuleEnabled(DisableReq, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("SetModuleEnabled ScaleColor to false succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}

	// (f) Replace a DIFFERENT neutral module: Replace ModuleColor at index 2 with ModuleScaleColor
	{
		TSharedRef<FJsonObject> ReplaceReq = MakeShared<FJsonObject>();
		ReplaceReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		ReplaceReq->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		ReplaceReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ReplaceReq->SetNumberField(TEXT("module_index"), 2);
		ReplaceReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
		ReplaceReq->SetStringField(TEXT("new_module_script_path"), ModuleScaleColor);
		ReplaceReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceReq, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("ReplaceModule ModuleColor with ScaleColor succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Stack is now: [ScaleColor_Disposable (0), ScaleColor (disabled) (1), ScaleColor (replaced, enabled) (2), GravityForce (3), SolveForces (4)]

	// (g) Remove disposable neutral module: Remove module at index 0 (ScaleColor_Disposable)
	{
		TSharedRef<FJsonObject> RemoveReq = MakeShared<FJsonObject>();
		RemoveReq->SetStringField(TEXT("asset_path"), System->GetPathName());
		RemoveReq->SetStringField(TEXT("emitter_name"), TEXT("RoundtripEmitter"));
		RemoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		RemoveReq->SetNumberField(TEXT("module_index"), 0);
		RemoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		RemoveReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Result;
		const bool bCall = FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveReq, Result);
		if (!TestTrue(
			*FString::Printf(TEXT("RemoveModule disposable ScaleColor succeeds: %s (%s)"),
				*ErrorCode(Result), *GetErrorMessageOnFailure(Result, bCall)),
			bCall))
		{
			return false;
		}
	}
	// Final stack in ParticleUpdate:
	// index 0: ScaleColor (enabled: false)
	// index 1: ScaleColor (enabled: true, replaced)
	// index 2: GravityForce (enabled: true)
	// index 3: SolveForcesAndVelocity (enabled: true)

	// Collect surviving node GUIDs for manifest
	TArray<FString> EmitterUpdateGuids;
	TArray<FString> ParticleUpdateGuids;
	{
		const FVersionedNiagaraEmitter Instance = System->GetEmitterHandles()[0].GetInstance();
		const FVersionedNiagaraEmitterData* EmitterData = Instance.GetEmitterData();
		if (UNiagaraGraph* EmitterGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource))
		{
			if (UNiagaraNodeOutput* OutE = EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid()))
			{
				for (UNiagaraNodeFunctionCall* Node : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutE))
				{
					if (Node && Node->NodeGuid.IsValid())
					{
						EmitterUpdateGuids.Add(Node->NodeGuid.ToString(EGuidFormats::Digits));
					}
				}
			}
			if (UNiagaraNodeOutput* OutP = EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid()))
			{
				for (UNiagaraNodeFunctionCall* Node : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutP))
				{
					if (Node && Node->NodeGuid.IsValid())
					{
						ParticleUpdateGuids.Add(Node->NodeGuid.ToString(EGuidFormats::Digits));
					}
				}
			}
		}
	}

	if (!TestEqual(TEXT("Manifest EmitterUpdate GUID count is 2"), EmitterUpdateGuids.Num(), 2))
	{
		return false;
	}
	if (!TestEqual(TEXT("Manifest ParticleUpdate GUID count is 4"), ParticleUpdateGuids.Num(), 4))
	{
		return false;
	}

	// (h) Compile and Save exact fixture
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(System->GetPackage(), System, *SystemFilename, SaveArgs);
	if (!TestTrue(TEXT("System asset saved to disk"), bSaved && FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename)))
	{
		return false;
	}

	// Write manifest to Saved folder
	const FString ManifestPath = MountDir / TEXT("RoundtripManifest.json");
	TSharedRef<FJsonObject> ManifestObj = MakeShared<FJsonObject>();
	ManifestObj->SetStringField(TEXT("persistence_id"), PersistenceId);
	ManifestObj->SetStringField(TEXT("system_asset_path"), SystemAssetPath);
	ManifestObj->SetNumberField(TEXT("authored_spawn_rate"), 45.0);

	TArray<TSharedPtr<FJsonValue>> EmitterGuidVals;
	for (const FString& G : EmitterUpdateGuids) EmitterGuidVals.Add(MakeShared<FJsonValueString>(G));
	ManifestObj->SetArrayField(TEXT("emitter_update_guids"), EmitterGuidVals);

	TArray<TSharedPtr<FJsonValue>> ParticleGuidVals;
	for (const FString& G : ParticleUpdateGuids) ParticleGuidVals.Add(MakeShared<FJsonValueString>(G));
	ManifestObj->SetArrayField(TEXT("particle_update_guids"), ParticleGuidVals);

	FString ManifestJson;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ManifestJson);
	if (!TestTrue(TEXT("Serialize manifest JSON succeeds"), FJsonSerializer::Serialize(ManifestObj, Writer)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Save manifest to file succeeds"), FFileHelper::SaveStringToFile(ManifestJson, *ManifestPath)))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("[ROUNDTRIP_WRITE] PID=%u GUID=%s System=%s FileSize=%lld"),
		FPlatformProcess::GetCurrentProcessId(), *PersistenceId, *SystemFilename,
		IFileManager::Get().FileSize(*SystemFilename)));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraStructurePersistenceReadTest,
	"VFXForge.Niagara.StructurePersistenceRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraStructurePersistenceReadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraStructureTest;

	FString PersistenceId;
	if (!ValidatePersistenceId(*this, PersistenceId))
	{
		return false;
	}

	UWorld* RunnerWorld = nullptr;
	if (!ValidatePersistenceRunnerWorld(*this, RunnerWorld))
	{
		return false;
	}

	const FString MountDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgePersistence") / PersistenceId);
	const FString MountRoot = FString::Printf(TEXT("/Game/ForgePersistence_%s/"), *PersistenceId);

	FPersistenceMountPoint MountScope(MountRoot, MountDir);
	if (!MountScope.bMounted)
	{
		AddError(FString::Printf(TEXT("Failed to register mount point %s -> %s"), *MountRoot, *MountDir));
		return false;
	}

	const FString SystemAssetPath = MountRoot + TEXT("NS_RoundtripSystem");
	FString SystemFilename;
	FPackageName::TryConvertLongPackageNameToFilename(SystemAssetPath, SystemFilename, FPackageName::GetAssetPackageExtension());

	if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename))
	{
		AddError(TEXT("Target persistence file does not exist on disk for Read phase."));
		return false;
	}

	// Read required manifest for fail-closed verification
	const FString ManifestPath = MountDir / TEXT("RoundtripManifest.json");
	if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*ManifestPath))
	{
		AddError(FString::Printf(TEXT("Required manifest file does not exist: %s"), *ManifestPath));
		return false;
	}

	FString ManifestContent;
	if (!FFileHelper::LoadFileToString(ManifestContent, *ManifestPath) || ManifestContent.IsEmpty())
	{
		AddError(TEXT("Failed to load manifest file or manifest content is empty."));
		return false;
	}

	TSharedPtr<FJsonObject> ManifestObj;
	TSharedRef<TJsonReader<>> ManifestReader = TJsonReaderFactory<>::Create(ManifestContent);
	if (!FJsonSerializer::Deserialize(ManifestReader, ManifestObj) || !ManifestObj.IsValid())
	{
		AddError(TEXT("Failed to deserialize manifest JSON."));
		return false;
	}

	FString ManifestPersistenceId;
	if (!GetRequiredJsonStringField(*this, ManifestObj, TEXT("persistence_id"), ManifestPersistenceId)
		|| !TestEqual(TEXT("Manifest persistence_id matches runner PersistenceId"), ManifestPersistenceId, PersistenceId))
	{
		return false;
	}

	FString ManifestSystemAssetPath;
	if (!GetRequiredJsonStringField(*this, ManifestObj, TEXT("system_asset_path"), ManifestSystemAssetPath)
		|| !TestEqual(TEXT("Manifest system_asset_path matches SystemAssetPath"), ManifestSystemAssetPath, SystemAssetPath))
	{
		return false;
	}

	double ManifestAuthoredSpawnRate = 0.0;
	if (!GetRequiredJsonNumberField(*this, ManifestObj, TEXT("authored_spawn_rate"), ManifestAuthoredSpawnRate)
		|| !TestEqual(TEXT("Manifest authored_spawn_rate equals 45.0"), ManifestAuthoredSpawnRate, 45.0))
	{
		return false;
	}

	TArray<FString> ExpectedEmitterGuids;
	const TArray<TSharedPtr<FJsonValue>>* EGuids = nullptr;
	if (!ManifestObj->TryGetArrayField(TEXT("emitter_update_guids"), EGuids) || !EGuids || EGuids->Num() != 2)
	{
		AddError(TEXT("Manifest emitter_update_guids missing or count != 2"));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *EGuids)
	{
		FString G = V.IsValid() ? V->AsString() : TEXT("");
		FGuid ParsedG;
		if (!FGuid::ParseExact(G, EGuidFormats::Digits, ParsedG) || !ParsedG.IsValid())
		{
			AddError(FString::Printf(TEXT("Manifest emitter GUID invalid: %s"), *G));
			return false;
		}
		ExpectedEmitterGuids.Add(G);
	}

	TArray<FString> ExpectedParticleGuids;
	const TArray<TSharedPtr<FJsonValue>>* PGuids = nullptr;
	if (!ManifestObj->TryGetArrayField(TEXT("particle_update_guids"), PGuids) || !PGuids || PGuids->Num() != 4)
	{
		AddError(TEXT("Manifest particle_update_guids missing or count != 4"));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *PGuids)
	{
		FString G = V.IsValid() ? V->AsString() : TEXT("");
		FGuid ParsedG;
		if (!FGuid::ParseExact(G, EGuidFormats::Digits, ParsedG) || !ParsedG.IsValid())
		{
			AddError(FString::Printf(TEXT("Manifest particle GUID invalid: %s"), *G));
			return false;
		}
		ExpectedParticleGuids.Add(G);
	}

	// Load System from real .uasset bytes on disk
	UNiagaraSystem* LoadedSystem = Cast<UNiagaraSystem>(StaticLoadObject(
		UNiagaraSystem::StaticClass(), nullptr, *SystemAssetPath));
	if (!TestNotNull(TEXT("StaticLoadObject LoadedSystem succeeded"), LoadedSystem))
	{
		return false;
	}
	TestEqual(TEXT("LoadedSystem outermost name matches SystemAssetPath"),
		LoadedSystem->GetOutermost()->GetName(), SystemAssetPath);

	// 1. Verify via Public Reader: FVFXForgeNiagaraInspection::Inspect
	TSharedPtr<FJsonObject> InspectResult;
	if (!TestTrue(TEXT("FVFXForgeNiagaraInspection::Inspect succeeds"),
		FVFXForgeNiagaraInspection::Inspect(SystemAssetPath, 32, 200, InspectResult))
		|| !InspectResult.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!TestTrue(TEXT("Inspection contains emitters"), InspectResult->TryGetArrayField(TEXT("emitters"), Emitters))
		|| !Emitters || !TestEqual(TEXT("Exactly 1 emitter"), Emitters->Num(), 1))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
	if (!(*Emitters)[0]->TryGetObject(EmitterObj) || !EmitterObj)
	{
		AddError(TEXT("Invalid emitter object in inspection."));
		return false;
	}

	FString EmitterName;
	if (!GetRequiredJsonStringField(*this, *EmitterObj, TEXT("name"), EmitterName)
		|| !TestEqual(TEXT("Emitter name is RoundtripEmitter"), EmitterName, TEXT("RoundtripEmitter")))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
	if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
	{
		AddError(TEXT("Stages array not found in emitter inspection."));
		return false;
	}

	// Helper to find stage object in inspection
	auto FindStage = [&](const FString& InStageLabel) -> const TSharedPtr<FJsonObject>*
	{
		for (const TSharedPtr<FJsonValue>& SVal : *Stages)
		{
			const TSharedPtr<FJsonObject>* SObj = nullptr;
			if (SVal->TryGetObject(SObj) && SObj)
			{
				FString Lbl;
				if ((*SObj)->TryGetStringField(TEXT("stage"), Lbl) && Lbl.Equals(InStageLabel, ESearchCase::IgnoreCase))
				{
					return SObj;
				}
			}
		}
		return nullptr;
	};

	// (a) Verify EmitterUpdate stage
	const TSharedPtr<FJsonObject>* EmitterUpdateStage = FindStage(TEXT("EmitterUpdate"));
	if (!TestNotNull(TEXT("EmitterUpdate stage found in inspection"), EmitterUpdateStage))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* EmitterUpdateModules = nullptr;
	if (!(*EmitterUpdateStage)->TryGetArrayField(TEXT("modules"), EmitterUpdateModules) || !EmitterUpdateModules)
	{
		AddError(TEXT("EmitterUpdate modules array missing"));
		return false;
	}
	TestEqual(TEXT("EmitterUpdate has exactly 2 modules"), EmitterUpdateModules->Num(), 2);
	if (EmitterUpdateModules->Num() != 2)
	{
		return false;
	}
	{
		// Module 0: EmitterState, enabled
		const TSharedPtr<FJsonObject>* Mod0Obj = nullptr;
		if (!GetRequiredJsonObject(*this, (*EmitterUpdateModules)[0], Mod0Obj, TEXT("EmitterUpdate module 0")) || !Mod0Obj)
		{
			return false;
		}
		FString ScriptPath;
		if (!GetRequiredJsonStringField(*this, *Mod0Obj, TEXT("script_path"), ScriptPath))
		{
			return false;
		}
		TestEqual(TEXT("EmitterUpdate module 0 exact script is EmitterState"), ScriptPath, FString(ModuleEmitterState));
		bool bEnabled = false;
		if (!GetRequiredJsonBoolField(*this, *Mod0Obj, TEXT("enabled"), bEnabled))
		{
			return false;
		}
		TestTrue(TEXT("EmitterState is enabled"), bEnabled);

		// Module 1: SpawnRate, enabled
		const TSharedPtr<FJsonObject>* Mod1Obj = nullptr;
		if (!GetRequiredJsonObject(*this, (*EmitterUpdateModules)[1], Mod1Obj, TEXT("EmitterUpdate module 1")) || !Mod1Obj)
		{
			return false;
		}
		if (!GetRequiredJsonStringField(*this, *Mod1Obj, TEXT("script_path"), ScriptPath))
		{
			return false;
		}
		TestEqual(TEXT("EmitterUpdate module 1 exact script is SpawnRate"), ScriptPath, FString(ModuleSpawnRate));
		bEnabled = false;
		if (!GetRequiredJsonBoolField(*this, *Mod1Obj, TEXT("enabled"), bEnabled))
		{
			return false;
		}
		TestTrue(TEXT("SpawnRate is enabled"), bEnabled);
	}

	// (b) Verify ParticleUpdate stage
	const TSharedPtr<FJsonObject>* ParticleUpdateStage = FindStage(TEXT("ParticleUpdate"));
	if (!TestNotNull(TEXT("ParticleUpdate stage found in inspection"), ParticleUpdateStage))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* ParticleUpdateModules = nullptr;
	if (!(*ParticleUpdateStage)->TryGetArrayField(TEXT("modules"), ParticleUpdateModules) || !ParticleUpdateModules)
	{
		AddError(TEXT("ParticleUpdate modules array missing"));
		return false;
	}
	TestEqual(TEXT("ParticleUpdate has exactly 4 surviving modules"), ParticleUpdateModules->Num(), 4);
	if (ParticleUpdateModules->Num() != 4)
	{
		return false;
	}

	// Require all 4 module objects fail-closed
	const TSharedPtr<FJsonObject>* Mod0Obj = nullptr;
	const TSharedPtr<FJsonObject>* Mod1Obj = nullptr;
	const TSharedPtr<FJsonObject>* Mod2Obj = nullptr;
	const TSharedPtr<FJsonObject>* Mod3Obj = nullptr;
	if (!GetRequiredJsonObject(*this, (*ParticleUpdateModules)[0], Mod0Obj, TEXT("ParticleUpdate module 0")) || !Mod0Obj
		|| !GetRequiredJsonObject(*this, (*ParticleUpdateModules)[1], Mod1Obj, TEXT("ParticleUpdate module 1")) || !Mod1Obj
		|| !GetRequiredJsonObject(*this, (*ParticleUpdateModules)[2], Mod2Obj, TEXT("ParticleUpdate module 2")) || !Mod2Obj
		|| !GetRequiredJsonObject(*this, (*ParticleUpdateModules)[3], Mod3Obj, TEXT("ParticleUpdate module 3")) || !Mod3Obj)
	{
		return false;
	}

	// Module 0: ScaleColor, DISABLED
	{
		FString ScriptPath;
		if (!GetRequiredJsonStringField(*this, *Mod0Obj, TEXT("script_path"), ScriptPath)) return false;
		TestEqual(TEXT("Module 0 exact script is ScaleColor"), ScriptPath, FString(ModuleScaleColor));
		bool bEnabled = true;
		if (!GetRequiredJsonBoolField(*this, *Mod0Obj, TEXT("enabled"), bEnabled)) return false;
		TestFalse(TEXT("Module 0 (ScaleColor) is disabled as authored"), bEnabled);
	}
	// Module 1: ScaleColor (replacement), ENABLED
	{
		FString ScriptPath;
		if (!GetRequiredJsonStringField(*this, *Mod1Obj, TEXT("script_path"), ScriptPath)) return false;
		TestEqual(TEXT("Module 1 exact script is ScaleColor (replacement)"), ScriptPath, FString(ModuleScaleColor));
		bool bEnabled = false;
		if (!GetRequiredJsonBoolField(*this, *Mod1Obj, TEXT("enabled"), bEnabled)) return false;
		TestTrue(TEXT("Module 1 (replacement ScaleColor) is enabled"), bEnabled);
	}
	// Module 2: GravityForce, ENABLED
	{
		FString ScriptPath;
		if (!GetRequiredJsonStringField(*this, *Mod2Obj, TEXT("script_path"), ScriptPath)) return false;
		TestEqual(TEXT("Module 2 exact script is GravityForce"), ScriptPath, FString(ModuleGravityForce));
		bool bEnabled = false;
		if (!GetRequiredJsonBoolField(*this, *Mod2Obj, TEXT("enabled"), bEnabled)) return false;
		TestTrue(TEXT("Module 2 (GravityForce) is enabled"), bEnabled);
	}
	// Module 3: SolveForcesAndVelocity, ENABLED
	{
		FString ScriptPath;
		if (!GetRequiredJsonStringField(*this, *Mod3Obj, TEXT("script_path"), ScriptPath)) return false;
		TestEqual(TEXT("Module 3 exact script is SolveForcesAndVelocity"), ScriptPath, FString(ModuleSolveForcesAndVelocity));
		bool bEnabled = false;
		if (!GetRequiredJsonBoolField(*this, *Mod3Obj, TEXT("enabled"), bEnabled)) return false;
		TestTrue(TEXT("Module 3 (SolveForcesAndVelocity) is enabled"), bEnabled);
	}

	// 2. Real Non-Tautological Dependency Order Validity Check: Dynamically resolve indices by script path
	int32 ParsedGravityIndex = INDEX_NONE;
	int32 ParsedSolverIndex = INDEX_NONE;
	for (int32 ModIdx = 0; ModIdx < ParticleUpdateModules->Num(); ++ModIdx)
	{
		const TSharedPtr<FJsonObject>* MObj = nullptr;
		if (GetRequiredJsonObject(*this, (*ParticleUpdateModules)[ModIdx], MObj, TEXT("Dynamic lookup")) && MObj)
		{
			FString Path;
			if ((*MObj)->TryGetStringField(TEXT("script_path"), Path))
			{
				if (Path.Equals(ModuleGravityForce, ESearchCase::IgnoreCase))
				{
					ParsedGravityIndex = ModIdx;
				}
				else if (Path.Equals(ModuleSolveForcesAndVelocity, ESearchCase::IgnoreCase))
				{
					ParsedSolverIndex = ModIdx;
				}
			}
		}
	}

	TestTrue(TEXT("Parsed GravityForce index is valid"), ParsedGravityIndex != INDEX_NONE);
	TestTrue(TEXT("Parsed SolveForcesAndVelocity index is valid"), ParsedSolverIndex != INDEX_NONE);
	TestTrue(
		TEXT("Dependency order preserved: GravityForce precedes SolveForcesAndVelocity"),
		ParsedGravityIndex != INDEX_NONE && ParsedSolverIndex != INDEX_NONE && ParsedGravityIndex < ParsedSolverIndex);

	// 3. Verify Surviving Node GUIDs and Exposed Script Versions from Graph
	{
		const FVersionedNiagaraEmitter Instance = LoadedSystem->GetEmitterHandles()[0].GetInstance();
		const FVersionedNiagaraEmitterData* EmitterData = Instance.GetEmitterData();
		if (!TestNotNull(TEXT("EmitterData is valid"), EmitterData))
		{
			return false;
		}
		UNiagaraGraph* EmitterGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource);
		if (!TestNotNull(TEXT("EmitterGraph is valid"), EmitterGraph))
		{
			return false;
		}

		// (a) Check EmitterUpdate graph nodes
		UNiagaraNodeOutput* OutE = EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
		if (!TestNotNull(TEXT("EmitterUpdate output node exists"), OutE))
		{
			return false;
		}
		const TArray<UNiagaraNodeFunctionCall*> EmitterNodes = VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutE);
		if (!TestEqual(TEXT("EmitterUpdate node count equals 2"), EmitterNodes.Num(), 2))
		{
			return false;
		}
		for (int32 Idx = 0; Idx < EmitterNodes.Num() && Idx < ExpectedEmitterGuids.Num(); ++Idx)
		{
			UNiagaraNodeFunctionCall* Node = EmitterNodes[Idx];
			if (TestNotNull(*FString::Printf(TEXT("EmitterUpdate Node %d not null"), Idx), Node))
			{
				TestEqual(
					*FString::Printf(TEXT("EmitterUpdate Module %d NodeGuid matches manifest GUID"), Idx),
					Node->NodeGuid.ToString(EGuidFormats::Digits),
					ExpectedEmitterGuids[Idx]);

				if (TestNotNull(*FString::Printf(TEXT("EmitterUpdate Node %d FunctionScript not null"), Idx), Node->FunctionScript.Get()))
				{
					const bool bScriptVersioning = Node->FunctionScript->IsVersioningEnabled();
					if (bScriptVersioning)
					{
						const FGuid ExposedVersion = Node->FunctionScript->GetExposedVersion().VersionGuid;
						TestTrue(*FString::Printf(TEXT("EmitterUpdate Node %d SelectedScriptVersion is valid"), Idx), Node->SelectedScriptVersion.IsValid());
						TestEqual(
							*FString::Printf(TEXT("EmitterUpdate Node %d SelectedScriptVersion matches exposed script version"), Idx),
							Node->SelectedScriptVersion,
							ExposedVersion);
					}
					else
					{
						TestFalse(*FString::Printf(TEXT("EmitterUpdate Node %d SelectedScriptVersion is empty for unversioned script"), Idx), Node->SelectedScriptVersion.IsValid());
					}
				}
			}
		}

		// (b) Check ParticleUpdate graph nodes
		UNiagaraNodeOutput* OutP = EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
		if (!TestNotNull(TEXT("ParticleUpdate output node exists"), OutP))
		{
			return false;
		}
		const TArray<UNiagaraNodeFunctionCall*> ParticleNodes = VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutP);
		if (!TestEqual(TEXT("ParticleUpdate node count equals 4"), ParticleNodes.Num(), 4))
		{
			return false;
		}
		for (int32 Idx = 0; Idx < ParticleNodes.Num() && Idx < ExpectedParticleGuids.Num(); ++Idx)
		{
			UNiagaraNodeFunctionCall* Node = ParticleNodes[Idx];
			if (TestNotNull(*FString::Printf(TEXT("ParticleUpdate Node %d not null"), Idx), Node))
			{
				TestEqual(
					*FString::Printf(TEXT("ParticleUpdate Module %d NodeGuid matches manifest GUID"), Idx),
					Node->NodeGuid.ToString(EGuidFormats::Digits),
					ExpectedParticleGuids[Idx]);

				if (TestNotNull(*FString::Printf(TEXT("ParticleUpdate Node %d FunctionScript not null"), Idx), Node->FunctionScript.Get()))
				{
					const bool bScriptVersioning = Node->FunctionScript->IsVersioningEnabled();
					if (bScriptVersioning)
					{
						const FGuid ExposedVersion = Node->FunctionScript->GetExposedVersion().VersionGuid;
						TestTrue(*FString::Printf(TEXT("ParticleUpdate Node %d SelectedScriptVersion is valid"), Idx), Node->SelectedScriptVersion.IsValid());
						TestEqual(
							*FString::Printf(TEXT("ParticleUpdate Node %d SelectedScriptVersion matches exposed script version"), Idx),
							Node->SelectedScriptVersion,
							ExposedVersion);
					}
					else
					{
						TestFalse(*FString::Printf(TEXT("ParticleUpdate Node %d SelectedScriptVersion is empty for unversioned script"), Idx), Node->SelectedScriptVersion.IsValid());
					}
				}
			}
		}
	}

	// 4. Verify Authored Literal Value via Public Reader: FVFXForgeNiagaraInspection::ReadModuleInputs
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery InputQuery;
		InputQuery.AssetPath = SystemAssetPath;
		InputQuery.EmitterName = TEXT("RoundtripEmitter");
		InputQuery.StageLabel = TEXT("EmitterUpdate");
		InputQuery.ModuleName = TEXT("SpawnRate");
		TSharedPtr<FJsonObject> InputInspectResult;
		if (!TestTrue(TEXT("ReadModuleInputs for SpawnRate succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(InputQuery, InputInspectResult))
			|| !InputInspectResult.IsValid())
		{
			return false;
		}

		FString InspectedInputName;
		FString InspectedInputType;
		FString InspectedWriteType;
		FString InspectedSource;
		double ReadValue = 0.0;
		bool bFoundAuthoredInput = false;

		const TArray<TSharedPtr<FJsonValue>>* InEmitters = nullptr;
		if (InputInspectResult->TryGetArrayField(TEXT("emitters"), InEmitters) && InEmitters && InEmitters->Num() > 0)
		{
			const TSharedPtr<FJsonObject>* InEmitterObj = nullptr;
			if ((*InEmitters)[0]->TryGetObject(InEmitterObj) && InEmitterObj)
			{
				const TArray<TSharedPtr<FJsonValue>>* InStages = nullptr;
				if ((*InEmitterObj)->TryGetArrayField(TEXT("stages"), InStages) && InStages && InStages->Num() > 0)
				{
					const TSharedPtr<FJsonObject>* InStageObj = nullptr;
					if ((*InStages)[0]->TryGetObject(InStageObj) && InStageObj)
					{
						const TArray<TSharedPtr<FJsonValue>>* InModules = nullptr;
						if ((*InStageObj)->TryGetArrayField(TEXT("modules"), InModules) && InModules && InModules->Num() > 0)
						{
							const TSharedPtr<FJsonObject>* InModObj = nullptr;
							if ((*InModules)[0]->TryGetObject(InModObj) && InModObj)
							{
								const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
								if ((*InModObj)->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs)
								{
									for (const TSharedPtr<FJsonValue>& InVal : *Inputs)
									{
										const TSharedPtr<FJsonObject>* InObj = nullptr;
										if (InVal->TryGetObject(InObj) && InObj)
										{
											FString InName;
											if ((*InObj)->TryGetStringField(TEXT("name"), InName))
											{
												if (InName.Equals(TEXT("SpawnRate"), ESearchCase::IgnoreCase)
													|| InName.EndsWith(TEXT(".SpawnRate"), ESearchCase::IgnoreCase))
												{
													InspectedInputName = InName;
													(*InObj)->TryGetStringField(TEXT("type"), InspectedInputType);
													(*InObj)->TryGetStringField(TEXT("write_type"), InspectedWriteType);
													(*InObj)->TryGetStringField(TEXT("source"), InspectedSource);
													if ((*InObj)->TryGetNumberField(TEXT("value"), ReadValue))
													{
														bFoundAuthoredInput = true;
														break;
													}
												}
											}
										}
									}
								}
							}
						}
					}
				}
			}
		}

		TestTrue(TEXT("Found authored SpawnRate input in public reader"), bFoundAuthoredInput);
		TestEqual(TEXT("Authored SpawnRate input type is NiagaraFloat"), InspectedInputType, TEXT("NiagaraFloat"));
		TestEqual(TEXT("Authored SpawnRate input write_type is float"), InspectedWriteType, TEXT("float"));
		TestEqual(TEXT("Authored SpawnRate input source is rapid_iteration"), InspectedSource, TEXT("rapid_iteration"));
		TestEqual(TEXT("Authored SpawnRate value equals hardcoded expected 45.0"), ReadValue, 45.0);
	}

	// 5. Reader never saves: package remains clean
	TestFalse(TEXT("Reader never dirties loaded package"), LoadedSystem->GetPackage()->IsDirty());

	AddInfo(FString::Printf(TEXT("[ROUNDTRIP_READ] PID=%u GUID=%s Verified 4 modules and SpawnRate=45.0"),
		FPlatformProcess::GetCurrentProcessId(), *PersistenceId));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraStructureCompileValidityTest,
	"VFXForge.Niagara.StructureCompileValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraStructureCompileValidityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraStructureTest;

	FFixture Fix;
	if (!TestTrue(TEXT("FFixture initialized successfully"), Fix.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("AttachSource CompileEmitter succeeds"), Fix.AttachSource(TEXT("CompileEmitter"))))
	{
		return false;
	}

	// 1. EmitterUpdate stage: EmitterState (0), SpawnRate (1)
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleEmitterState);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add EmitterState: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleSpawnRate);
		Req->SetNumberField(TEXT("target_index"), 1);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add SpawnRate: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}

	// 2. ParticleSpawn stage: Native InitializeParticle (0)
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
		Req->SetStringField(TEXT("module_script_path"), ModuleInitializeParticle);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add InitializeParticle: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}

	// 3. ParticleUpdate stage: SolveForcesAndVelocity (0), GravityForce (0), ScaleColor (0)
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleSolveForcesAndVelocity);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add SolveForcesAndVelocity: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add GravityForce: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add ScaleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}

	// 4. Meaningful edit sequence: move, disable, replace, remove neutral modules
	// (a) Move ScaleColor from 0 to 1
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetNumberField(TEXT("module_index"), 0);
		Req->SetNumberField(TEXT("target_index"), 1);
		Req->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::MoveModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Move ScaleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	// (b) Disable ScaleColor at index 1
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetNumberField(TEXT("module_index"), 1);
		Req->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		Req->SetBoolField(TEXT("enabled"), false);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::SetModuleEnabled(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Disable ScaleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	// (c) Add disposable ScaleColor at index 0
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
		Req->SetNumberField(TEXT("target_index"), 0);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Add Disposable ScaleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	// (d) Replace disposable ScaleColor at index 0 with ModuleColor
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetNumberField(TEXT("module_index"), 0);
		Req->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
		Req->SetStringField(TEXT("new_module_script_path"), ModuleColor);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Replace ScaleColor with ModuleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}
	// (e) Remove ModuleColor at index 0
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		Req->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		Req->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Req->SetNumberField(TEXT("module_index"), 0);
		Req->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bCall = FVFXForgeNiagaraStructureOperations::RemoveModule(Req, Res);
		if (!TestTrue(*FString::Printf(TEXT("Remove ModuleColor: %s (%s)"), *ErrorCode(Res), *GetErrorMessageOnFailure(Res, bCall)), bCall))
		{
			return false;
		}
	}

	// 5. Author module input on surviving SpawnRate
	{
		TSharedRef<FJsonObject> SetInputReq = MakeShared<FJsonObject>();
		SetInputReq->SetStringField(TEXT("asset_path"), Fix.System->GetPathName());
		SetInputReq->SetStringField(TEXT("emitter_name"), TEXT("CompileEmitter"));
		SetInputReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		SetInputReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
		SetInputReq->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
		SetInputReq->SetStringField(TEXT("input_type"), TEXT("float"));
		SetInputReq->SetField(TEXT("value"), MakeShared<FJsonValueNumber>(50.0));
		SetInputReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SetInputRes;
		const bool bSetCall = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetInputReq, SetInputRes);
		if (!TestTrue(*FString::Printf(TEXT("SetModuleInput SpawnRate to 50.0: %s (%s)"), *ErrorCode(SetInputRes), *GetErrorMessageOnFailure(SetInputRes, bSetCall)), bSetCall))
		{
			return false;
		}
	}

	// Helper to find stage object in inspection
	auto FindStageInInspection = [](const TArray<TSharedPtr<FJsonValue>>& Stages, const FString& InStageLabel) -> const TSharedPtr<FJsonObject>*
	{
		for (const TSharedPtr<FJsonValue>& SVal : Stages)
		{
			const TSharedPtr<FJsonObject>* SObj = nullptr;
			if (SVal->TryGetObject(SObj) && SObj)
			{
				FString Lbl;
				if ((*SObj)->TryGetStringField(TEXT("stage"), Lbl) && Lbl.Equals(InStageLabel, ESearchCase::IgnoreCase))
				{
					return SObj;
				}
			}
		}
		return nullptr;
	};

	// Semantic verification helper: inspects exact stage ordered native paths/enabled flags
	// and SpawnRate=50.0 input value, type, write_type, source via public inspection
	auto VerifyAuthoredSemantics = [&](const FString& PhaseLabel) -> bool
	{
		TSharedPtr<FJsonObject> InspectResult;
		if (!TestTrue(*FString::Printf(TEXT("[%s] Public Inspect succeeds"), *PhaseLabel),
				FVFXForgeNiagaraInspection::Inspect(Fix.System->GetPathName(), 32, 200, InspectResult))
			|| !InspectResult.IsValid())
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (!InspectResult->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters || Emitters->IsEmpty())
		{
			AddError(FString::Printf(TEXT("[%s] Emitters array missing in inspection"), *PhaseLabel));
			return false;
		}

		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (!(*Emitters)[0]->TryGetObject(EmitterObj) || !EmitterObj)
		{
			AddError(FString::Printf(TEXT("[%s] Emitter object invalid in inspection"), *PhaseLabel));
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
		{
			AddError(FString::Printf(TEXT("[%s] Stages array missing in inspection"), *PhaseLabel));
			return false;
		}

		// 1. EmitterUpdate Stage: exactly 2 modules (EmitterState enabled, SpawnRate enabled)
		const TSharedPtr<FJsonObject>* EmUpdateStage = FindStageInInspection(*Stages, TEXT("EmitterUpdate"));
		if (!TestNotNull(*FString::Printf(TEXT("[%s] EmitterUpdate stage found in inspection"), *PhaseLabel), EmUpdateStage))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* EmUpdateModules = nullptr;
		if (!(*EmUpdateStage)->TryGetArrayField(TEXT("modules"), EmUpdateModules) || !EmUpdateModules)
		{
			AddError(FString::Printf(TEXT("[%s] EmitterUpdate modules array missing"), *PhaseLabel));
			return false;
		}
		TestEqual(*FString::Printf(TEXT("[%s] EmitterUpdate module count is exactly 2"), *PhaseLabel), EmUpdateModules->Num(), 2);
		if (EmUpdateModules->Num() != 2)
		{
			return false;
		}

		const TSharedPtr<FJsonObject>* EmMod0 = nullptr;
		const TSharedPtr<FJsonObject>* EmMod1 = nullptr;
		if (!(*EmUpdateModules)[0]->TryGetObject(EmMod0) || !EmMod0 ||
			!(*EmUpdateModules)[1]->TryGetObject(EmMod1) || !EmMod1)
		{
			AddError(FString::Printf(TEXT("[%s] EmitterUpdate module objects invalid"), *PhaseLabel));
			return false;
		}
		FString EmMod0Path, EmMod1Path;
		bool bEmMod0Enabled = false, bEmMod1Enabled = false;
		(*EmMod0)->TryGetStringField(TEXT("script_path"), EmMod0Path);
		(*EmMod0)->TryGetBoolField(TEXT("enabled"), bEmMod0Enabled);
		(*EmMod1)->TryGetStringField(TEXT("script_path"), EmMod1Path);
		(*EmMod1)->TryGetBoolField(TEXT("enabled"), bEmMod1Enabled);

		TestEqual(*FString::Printf(TEXT("[%s] EmitterUpdate[0] is EmitterState"), *PhaseLabel), EmMod0Path, FString(ModuleEmitterState));
		TestTrue(*FString::Printf(TEXT("[%s] EmitterUpdate[0] is enabled"), *PhaseLabel), bEmMod0Enabled);
		TestEqual(*FString::Printf(TEXT("[%s] EmitterUpdate[1] is SpawnRate"), *PhaseLabel), EmMod1Path, FString(ModuleSpawnRate));
		TestTrue(*FString::Printf(TEXT("[%s] EmitterUpdate[1] is enabled"), *PhaseLabel), bEmMod1Enabled);

		// 2. ParticleSpawn Stage: exactly 1 module (InitializeParticle enabled)
		const TSharedPtr<FJsonObject>* PartSpawnStage = FindStageInInspection(*Stages, TEXT("ParticleSpawn"));
		if (!TestNotNull(*FString::Printf(TEXT("[%s] ParticleSpawn stage found in inspection"), *PhaseLabel), PartSpawnStage))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* PartSpawnModules = nullptr;
		if (!(*PartSpawnStage)->TryGetArrayField(TEXT("modules"), PartSpawnModules) || !PartSpawnModules)
		{
			AddError(FString::Printf(TEXT("[%s] ParticleSpawn modules array missing"), *PhaseLabel));
			return false;
		}
		TestEqual(*FString::Printf(TEXT("[%s] ParticleSpawn module count is exactly 1"), *PhaseLabel), PartSpawnModules->Num(), 1);
		if (PartSpawnModules->Num() != 1)
		{
			return false;
		}

		const TSharedPtr<FJsonObject>* PartSpawnMod0 = nullptr;
		if (!(*PartSpawnModules)[0]->TryGetObject(PartSpawnMod0) || !PartSpawnMod0)
		{
			AddError(FString::Printf(TEXT("[%s] ParticleSpawn module object invalid"), *PhaseLabel));
			return false;
		}
		FString PartSpawnMod0Path;
		bool bPartSpawnMod0Enabled = false;
		(*PartSpawnMod0)->TryGetStringField(TEXT("script_path"), PartSpawnMod0Path);
		(*PartSpawnMod0)->TryGetBoolField(TEXT("enabled"), bPartSpawnMod0Enabled);
		TestEqual(*FString::Printf(TEXT("[%s] ParticleSpawn[0] is InitializeParticle"), *PhaseLabel), PartSpawnMod0Path, FString(ModuleInitializeParticle));
		TestTrue(*FString::Printf(TEXT("[%s] ParticleSpawn[0] is enabled"), *PhaseLabel), bPartSpawnMod0Enabled);

		// 3. ParticleUpdate Stage: exactly 3 modules (GravityForce enabled, ScaleColor disabled, SolveForcesAndVelocity enabled)
		const TSharedPtr<FJsonObject>* PartUpdateStage = FindStageInInspection(*Stages, TEXT("ParticleUpdate"));
		if (!TestNotNull(*FString::Printf(TEXT("[%s] ParticleUpdate stage found in inspection"), *PhaseLabel), PartUpdateStage))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* PartUpdateModules = nullptr;
		if (!(*PartUpdateStage)->TryGetArrayField(TEXT("modules"), PartUpdateModules) || !PartUpdateModules)
		{
			AddError(FString::Printf(TEXT("[%s] ParticleUpdate modules array missing"), *PhaseLabel));
			return false;
		}
		TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate module count is exactly 3"), *PhaseLabel), PartUpdateModules->Num(), 3);
		if (PartUpdateModules->Num() != 3)
		{
			return false;
		}

		const TSharedPtr<FJsonObject>* PUMod0 = nullptr;
		const TSharedPtr<FJsonObject>* PUMod1 = nullptr;
		const TSharedPtr<FJsonObject>* PUMod2 = nullptr;
		if (!(*PartUpdateModules)[0]->TryGetObject(PUMod0) || !PUMod0 ||
			!(*PartUpdateModules)[1]->TryGetObject(PUMod1) || !PUMod1 ||
			!(*PartUpdateModules)[2]->TryGetObject(PUMod2) || !PUMod2)
		{
			AddError(FString::Printf(TEXT("[%s] ParticleUpdate module objects invalid"), *PhaseLabel));
			return false;
		}

		FString PUMod0Path, PUMod1Path, PUMod2Path;
		bool bPUMod0Enabled = false, bPUMod1Enabled = false, bPUMod2Enabled = false;
		(*PUMod0)->TryGetStringField(TEXT("script_path"), PUMod0Path);
		(*PUMod0)->TryGetBoolField(TEXT("enabled"), bPUMod0Enabled);
		(*PUMod1)->TryGetStringField(TEXT("script_path"), PUMod1Path);
		(*PUMod1)->TryGetBoolField(TEXT("enabled"), bPUMod1Enabled);
		(*PUMod2)->TryGetStringField(TEXT("script_path"), PUMod2Path);
		(*PUMod2)->TryGetBoolField(TEXT("enabled"), bPUMod2Enabled);

		TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate[0] is GravityForce"), *PhaseLabel), PUMod0Path, FString(ModuleGravityForce));
		TestTrue(*FString::Printf(TEXT("[%s] ParticleUpdate[0] is enabled"), *PhaseLabel), bPUMod0Enabled);

		TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate[1] is ScaleColor"), *PhaseLabel), PUMod1Path, FString(ModuleScaleColor));
		TestFalse(*FString::Printf(TEXT("[%s] ParticleUpdate[1] is disabled as authored"), *PhaseLabel), bPUMod1Enabled);

		TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate[2] is SolveForcesAndVelocity"), *PhaseLabel), PUMod2Path, FString(ModuleSolveForcesAndVelocity));
		TestTrue(*FString::Printf(TEXT("[%s] ParticleUpdate[2] is enabled"), *PhaseLabel), bPUMod2Enabled);

		// 4. Verify SpawnRate Input 50.0 via public ReadModuleInputs
		FVFXForgeNiagaraInspection::FModuleInputQuery InputQuery;
		InputQuery.AssetPath = Fix.System->GetPathName();
		InputQuery.EmitterName = TEXT("CompileEmitter");
		InputQuery.StageLabel = TEXT("EmitterUpdate");
		InputQuery.ModuleName = TEXT("SpawnRate");
		TSharedPtr<FJsonObject> InputInspectResult;
		if (!TestTrue(*FString::Printf(TEXT("[%s] ReadModuleInputs for SpawnRate succeeds"), *PhaseLabel),
				FVFXForgeNiagaraInspection::ReadModuleInputs(InputQuery, InputInspectResult))
			|| !InputInspectResult.IsValid())
		{
			return false;
		}

		FString InspectedInputType;
		FString InspectedWriteType;
		FString InspectedSource;
		double ReadValue = 0.0;
		bool bFoundAuthoredInput = false;

		const TArray<TSharedPtr<FJsonValue>>* InEmitters = nullptr;
		if (InputInspectResult->TryGetArrayField(TEXT("emitters"), InEmitters) && InEmitters && InEmitters->Num() > 0)
		{
			const TSharedPtr<FJsonObject>* InEmitterObj = nullptr;
			if ((*InEmitters)[0]->TryGetObject(InEmitterObj) && InEmitterObj)
			{
				const TArray<TSharedPtr<FJsonValue>>* InStages = nullptr;
				if ((*InEmitterObj)->TryGetArrayField(TEXT("stages"), InStages) && InStages && InStages->Num() > 0)
				{
					for (const TSharedPtr<FJsonValue>& StageVal : *InStages)
					{
						const TSharedPtr<FJsonObject>* InStageObj = nullptr;
						if (StageVal->TryGetObject(InStageObj) && InStageObj)
						{
							const TArray<TSharedPtr<FJsonValue>>* InModules = nullptr;
							if ((*InStageObj)->TryGetArrayField(TEXT("modules"), InModules) && InModules)
							{
								for (const TSharedPtr<FJsonValue>& ModVal : *InModules)
								{
									const TSharedPtr<FJsonObject>* InModObj = nullptr;
									if (ModVal->TryGetObject(InModObj) && InModObj)
									{
										const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
										if ((*InModObj)->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs)
										{
											for (const TSharedPtr<FJsonValue>& InVal : *Inputs)
											{
												const TSharedPtr<FJsonObject>* InObj = nullptr;
												if (InVal->TryGetObject(InObj) && InObj)
												{
													FString InName;
													if ((*InObj)->TryGetStringField(TEXT("name"), InName))
													{
														if (InName.Equals(TEXT("SpawnRate"), ESearchCase::IgnoreCase)
															|| InName.EndsWith(TEXT(".SpawnRate"), ESearchCase::IgnoreCase))
														{
															(*InObj)->TryGetStringField(TEXT("type"), InspectedInputType);
															(*InObj)->TryGetStringField(TEXT("write_type"), InspectedWriteType);
															(*InObj)->TryGetStringField(TEXT("source"), InspectedSource);
															if ((*InObj)->TryGetNumberField(TEXT("value"), ReadValue))
															{
																bFoundAuthoredInput = true;
																break;
															}
														}
													}
												}
											}
										}
									}
									if (bFoundAuthoredInput) break;
								}
							}
						}
						if (bFoundAuthoredInput) break;
					}
				}
			}
		}

		TestTrue(*FString::Printf(TEXT("[%s] Found authored SpawnRate input"), *PhaseLabel), bFoundAuthoredInput);
		TestEqual(*FString::Printf(TEXT("[%s] SpawnRate input type is NiagaraFloat"), *PhaseLabel), InspectedInputType, TEXT("NiagaraFloat"));
		TestEqual(*FString::Printf(TEXT("[%s] SpawnRate input write_type is float"), *PhaseLabel), InspectedWriteType, TEXT("float"));
		TestEqual(*FString::Printf(TEXT("[%s] SpawnRate input source is rapid_iteration"), *PhaseLabel), InspectedSource, TEXT("rapid_iteration"));
		TestEqual(*FString::Printf(TEXT("[%s] SpawnRate input value equals hardcoded expected 50.0"), *PhaseLabel), ReadValue, 50.0);

		AddInfo(FString::Printf(TEXT("[AUTHORED_SEMANTICS_%s] EmitterUpdate: 2 mods (SpawnRate=%.1f %s), PartSpawn: 1 mod, PartUpdate: 3 mods (GF, SC[dis], SFV)"),
			*PhaseLabel, ReadValue, *InspectedSource));

		return bFoundAuthoredInput && (ReadValue == 50.0);
	};

	// 1. Capture narrow authored semantic baseline via actual public inspection BEFORE load merge
	if (!TestTrue(TEXT("Authored semantic baseline verified before load"), VerifyAuthoredSemantics(TEXT("BASELINE_BEFORE_LOAD"))))
	{
		return false;
	}

	// 2. Post-Authoring Load and Normal Flush: EnsureFullyLoaded once -> WaitForCompilationComplete(false, false)
	Fix.System->EnsureFullyLoaded();
	Fix.System->WaitForCompilationComplete(/*bIncludingGPUShaders=*/false, /*bShowProgress=*/false);

	// 3. Re-fetch ALL system/emitter/particle scripts and graphs after load flush
	UNiagaraScript* SysSpawn = Fix.System->GetSystemSpawnScript();
	UNiagaraScript* SysUpdate = Fix.System->GetSystemUpdateScript();
	if (!TestNotNull(TEXT("SystemSpawnScript is non-null after load flush"), SysSpawn) ||
		!TestNotNull(TEXT("SystemUpdateScript is non-null after load flush"), SysUpdate))
	{
		return false;
	}

	if (Fix.System->GetEmitterHandles().IsEmpty())
	{
		AddError(TEXT("No emitter handles in compiled system."));
		return false;
	}
	const FNiagaraEmitterHandle& Handle = Fix.System->GetEmitterHandles()[0];
	const FVersionedNiagaraEmitterData* EmitterData = Handle.GetEmitterData();
	if (!TestNotNull(TEXT("EmitterData is non-null after load flush"), EmitterData))
	{
		return false;
	}

	UNiagaraScript* EmSpawn = EmitterData->EmitterSpawnScriptProps.Script;
	UNiagaraScript* EmUpdate = EmitterData->EmitterUpdateScriptProps.Script;
	UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
	UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
	if (!TestNotNull(TEXT("EmitterSpawn script is non-null after load flush"), EmSpawn) ||
		!TestNotNull(TEXT("EmitterUpdate script is non-null after load flush"), EmUpdate) ||
		!TestNotNull(TEXT("ParticleSpawn script is non-null after load flush"), PartSpawn) ||
		!TestNotNull(TEXT("ParticleUpdate script is non-null after load flush"), PartUpdate))
	{
		return false;
	}

	// Derive expected spawn usage from actual authored flag UsesInterpolatedSpawning
	const bool bUsesInterpolatedSpawning = EmitterData->UsesInterpolatedSpawning();
	const ENiagaraScriptUsage ExpectedSpawnUsage = bUsesInterpolatedSpawning
		? ENiagaraScriptUsage::ParticleSpawnScriptInterpolated
		: ENiagaraScriptUsage::ParticleSpawnScript;

	AddInfo(FString::Printf(TEXT("[SPAWN_USAGE_FLAG] UsesInterpolatedSpawning flag: %s | Derived ExpectedUsage: %s (%d) | ActualUsage: %s (%d)"),
		bUsesInterpolatedSpawning ? TEXT("true") : TEXT("false"),
		*UEnum::GetValueAsString(ExpectedSpawnUsage), (int32)ExpectedSpawnUsage,
		*UEnum::GetValueAsString(PartSpawn->GetUsage()), (int32)PartSpawn->GetUsage()));

	// Strict audit of exactly 4 executable CPU VM scripts
	struct FExecutableScriptAudit
	{
		FString Label;
		UNiagaraScript* Script;
		ENiagaraScriptUsage ExpectedUsage;
	};
	TArray<FExecutableScriptAudit> ExecutableScripts = {
		{ TEXT("SystemSpawn"), SysSpawn, ENiagaraScriptUsage::SystemSpawnScript },
		{ TEXT("SystemUpdate"), SysUpdate, ENiagaraScriptUsage::SystemUpdateScript },
		{ TEXT("ParticleSpawn"), PartSpawn, ExpectedSpawnUsage },
		{ TEXT("ParticleUpdate"), PartUpdate, ENiagaraScriptUsage::ParticleUpdateScript }
	};
	TestEqual(TEXT("Exactly 4 executable CPU VM scripts evaluated for compile status"), ExecutableScripts.Num(), 4);

	// Verify CPU Simulation Target
	TestEqual(TEXT("Emitter simulation target is CPUSim"), EmitterData->SimTarget, ENiagaraSimTarget::CPUSim);

	for (const FExecutableScriptAudit& Entry : ExecutableScripts)
	{
		if (!TestNotNull(*FString::Printf(TEXT("Executable script %s is non-null"), *Entry.Label), Entry.Script))
		{
			return false;
		}

		const ENiagaraScriptUsage ActualUsage = Entry.Script->GetUsage();
		TestEqual(*FString::Printf(TEXT("Executable script %s usage matches expected derived usage"), *Entry.Label), ActualUsage, Entry.ExpectedUsage);

		const ENiagaraScriptCompileStatus Status = Entry.Script->GetLastCompileStatus();
		const int32 StatusInt = (int32)Status;
		const FString StatusName = UEnum::GetValueAsString(Status);
		const FString UsageName = UEnum::GetValueAsString(ActualUsage);

		int32 ErrorEventCount = 0;
		int32 WarningEventCount = 0;
		for (const FNiagaraCompileEvent& Evt : Entry.Script->GetVMExecutableData().LastCompileEvents)
		{
			if (Evt.Severity == FNiagaraCompileEventSeverity::Error)
			{
				ErrorEventCount++;
				AddError(FString::Printf(TEXT("Compile error on %s: %s"), *Entry.Label, *Evt.Message));
			}
			else if (Evt.Severity == FNiagaraCompileEventSeverity::Warning)
			{
				WarningEventCount++;
			}
		}

		AddInfo(FString::Printf(TEXT("[SCRIPT_AUDIT_POST_LOAD] Script: %s | Path: %s | Name: %s | Usage: %s (%d) | Status: %s (%d) | Errors: %d | Warnings: %d"),
			*Entry.Label,
			*Entry.Script->GetPathName(),
			*Entry.Script->GetName(),
			*UsageName,
			(int32)ActualUsage,
			*StatusName,
			StatusInt,
			ErrorEventCount,
			WarningEventCount));

		// Strict exact assertion: must be NCS_UpToDate (reject NCS_UpToDateWithWarnings, Error, Dirty)
		TestEqual(*FString::Printf(TEXT("Executable script %s compile status is strictly NCS_UpToDate"), *Entry.Label),
			Status, ENiagaraScriptCompileStatus::NCS_UpToDate);
		TestFalse(*FString::Printf(TEXT("Executable script %s compile status is not Error"), *Entry.Label),
			Status == ENiagaraScriptCompileStatus::NCS_Error);
		TestFalse(*FString::Printf(TEXT("Executable script %s compile status is not Dirty"), *Entry.Label),
			Status == ENiagaraScriptCompileStatus::NCS_Dirty);
		TestFalse(*FString::Printf(TEXT("Executable script %s compile status is not UpToDateWithWarnings"), *Entry.Label),
			Status == ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings);
		TestEqual(*FString::Printf(TEXT("Executable script %s has 0 compile error events"), *Entry.Label), ErrorEventCount, 0);
		TestEqual(*FString::Printf(TEXT("Executable script %s has 0 compile warning events"), *Entry.Label), WarningEventCount, 0);

		// Assert VM Executable Data is valid
		TestTrue(*FString::Printf(TEXT("Executable script %s VM executable data is valid"), *Entry.Label),
			Entry.Script->GetVMExecutableData().IsValid());
	}

	// Verify no pending compilation requests on System or individual scripts
	TestFalse(TEXT("No outstanding compilation requests (false)"), Fix.System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false));
	TestFalse(TEXT("No outstanding compilation requests (true)"), Fix.System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true));
	TestFalse(TEXT("No outstanding compilation requests (default)"), Fix.System->HasOutstandingCompilationRequests());
	TestFalse(TEXT("SysSpawn compilation not pending"), SysSpawn->IsScriptCompilationPending(false));
	TestFalse(TEXT("SysUpdate compilation not pending"), SysUpdate->IsScriptCompilationPending(false));
	TestFalse(TEXT("PartSpawn compilation not pending"), PartSpawn->IsScriptCompilationPending(false));
	TestFalse(TEXT("PartUpdate compilation not pending"), PartUpdate->IsScriptCompilationPending(false));

	// Record merged emitter scripts status for full audit transparency
	{
		const ENiagaraScriptCompileStatus EmSpawnStatus = EmSpawn->GetLastCompileStatus();
		const ENiagaraScriptCompileStatus EmUpdateStatus = EmUpdate->GetLastCompileStatus();
		int32 EmSpawnErrors = 0, EmSpawnWarnings = 0;
		for (const FNiagaraCompileEvent& Evt : EmSpawn->GetVMExecutableData().LastCompileEvents)
		{
			if (Evt.Severity == FNiagaraCompileEventSeverity::Error) EmSpawnErrors++;
			else if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) EmSpawnWarnings++;
		}
		int32 EmUpdateErrors = 0, EmUpdateWarnings = 0;
		for (const FNiagaraCompileEvent& Evt : EmUpdate->GetVMExecutableData().LastCompileEvents)
		{
			if (Evt.Severity == FNiagaraCompileEventSeverity::Error) EmUpdateErrors++;
			else if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) EmUpdateWarnings++;
		}

		AddInfo(FString::Printf(TEXT("[SCRIPT_AUDIT_MERGED_POST_LOAD] Script: EmitterSpawn | Path: %s | Usage: %s (%d) | Status: %s (%d) | Errors: %d | Warnings: %d (Merged template)"),
			*EmSpawn->GetPathName(), *UEnum::GetValueAsString(EmSpawn->GetUsage()), (int32)EmSpawn->GetUsage(),
			*UEnum::GetValueAsString(EmSpawnStatus), (int32)EmSpawnStatus, EmSpawnErrors, EmSpawnWarnings));
		AddInfo(FString::Printf(TEXT("[SCRIPT_AUDIT_MERGED_POST_LOAD] Script: EmitterUpdate | Path: %s | Usage: %s (%d) | Status: %s (%d) | Errors: %d | Warnings: %d (Merged template)"),
			*EmUpdate->GetPathName(), *UEnum::GetValueAsString(EmUpdate->GetUsage()), (int32)EmUpdate->GetUsage(),
			*UEnum::GetValueAsString(EmUpdateStatus), (int32)EmUpdateStatus, EmUpdateErrors, EmUpdateWarnings));
	}

	// 4. Assert actual IsReadyToRun TRUE, capture pointer identities and verify idempotency
	// Fresh pre-readiness pointer capture
	UNiagaraScript* PtrSysSpawnPre = Fix.System->GetSystemSpawnScript();
	UNiagaraScript* PtrSysUpdatePre = Fix.System->GetSystemUpdateScript();
	const FNiagaraEmitterHandle* HandlePre = Fix.System->GetEmitterHandles().Num() > 0 ? &Fix.System->GetEmitterHandles()[0] : nullptr;
	const FVersionedNiagaraEmitterData* PtrEmDataPre = HandlePre ? HandlePre->GetEmitterData() : nullptr;
	UNiagaraScript* PtrPartSpawnPre = PtrEmDataPre ? PtrEmDataPre->SpawnScriptProps.Script : nullptr;
	UNiagaraScript* PtrPartUpdatePre = PtrEmDataPre ? PtrEmDataPre->UpdateScriptProps.Script : nullptr;

	AddInfo(FString::Printf(TEXT("[READINESS_CAPTURE_PRE] Pointers: SysSpawn=%p, SysUpdate=%p, EmitterData=%p, PartSpawn=%p, PartUpdate=%p"),
		PtrSysSpawnPre, PtrSysUpdatePre, PtrEmDataPre, PtrPartSpawnPre, PtrPartUpdatePre));

	// First IsReadyToRun call: Assert actual true
	const bool bReady1 = Fix.System->IsReadyToRun();
	TestTrue(TEXT("System IsReadyToRun() returns true after load and flush"), bReady1);

	// Second read-only IsReadyToRun call
	const bool bReady2 = Fix.System->IsReadyToRun();
	TestTrue(TEXT("Second read-only IsReadyToRun() call remains true"), bReady2);

	// Fresh post-readiness pointer capture
	UNiagaraScript* PtrSysSpawnPost = Fix.System->GetSystemSpawnScript();
	UNiagaraScript* PtrSysUpdatePost = Fix.System->GetSystemUpdateScript();
	const FNiagaraEmitterHandle* HandlePost = Fix.System->GetEmitterHandles().Num() > 0 ? &Fix.System->GetEmitterHandles()[0] : nullptr;
	const FVersionedNiagaraEmitterData* PtrEmDataPost = HandlePost ? HandlePost->GetEmitterData() : nullptr;
	UNiagaraScript* PtrPartSpawnPost = PtrEmDataPost ? PtrEmDataPost->SpawnScriptProps.Script : nullptr;
	UNiagaraScript* PtrPartUpdatePost = PtrEmDataPost ? PtrEmDataPost->UpdateScriptProps.Script : nullptr;

	AddInfo(FString::Printf(TEXT("[READINESS_CAPTURE_POST] Pointers: SysSpawn=%p, SysUpdate=%p, EmitterData=%p, PartSpawn=%p, PartUpdate=%p"),
		PtrSysSpawnPost, PtrSysUpdatePost, PtrEmDataPost, PtrPartSpawnPost, PtrPartUpdatePost));

	// Assert stable identities across readiness calls (post-flush pointers must remain stable)
	TestEqual(TEXT("SysSpawn pointer stable across readiness calls"), PtrSysSpawnPost, PtrSysSpawnPre);
	TestEqual(TEXT("SysUpdate pointer stable across readiness calls"), PtrSysUpdatePost, PtrSysUpdatePre);
	TestEqual(TEXT("EmitterData pointer stable across readiness calls"), PtrEmDataPost, PtrEmDataPre);
	TestEqual(TEXT("PartSpawn pointer stable across readiness calls"), PtrPartSpawnPost, PtrPartSpawnPre);
	TestEqual(TEXT("PartUpdate pointer stable across readiness calls"), PtrPartUpdatePost, PtrPartUpdatePre);

	// Assert no newly pending compiles after readiness calls
	TestFalse(TEXT("No outstanding compiles after second readiness call (false)"), Fix.System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false));
	TestFalse(TEXT("No outstanding compiles after second readiness call (true)"), Fix.System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true));
	TestFalse(TEXT("No outstanding compiles after second readiness call (default)"), Fix.System->HasOutstandingCompilationRequests());

	// 5. Reinspect expected authored module paths/order/enabled/input after load flush and readiness
	// Guarantees that a reset-to-empty compile cannot pass and authored edits remain fully intact
	if (!TestTrue(TEXT("Authored semantics fully preserved after load flush and readiness calls"),
			VerifyAuthoredSemantics(TEXT("POST_FLUSH_PRESERVED"))))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("[LOAD_COMPILE_SUCCESS] Post-load sequence verified: 4 CPU scripts status 3 (0 errors/warnings), IsReadyToRun=true, stable pointers (%p, %p, %p), and authored semantics preserved (SpawnRate=50.0)."),
		PtrSysSpawnPost, PtrPartSpawnPost, PtrPartUpdatePost));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBuildScratchPadGraphTest,
	"VFXForge.Niagara.BuildScratchPadGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBuildScratchPadGraphTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraStructureTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.AttachSource(TEXT("GraphEmitter")))
	{
		return false;
	}

	// 1. Create and build a ParticleSpawn Scratch Pad that writes Particles.HomePosition = Particles.Position.
	TSharedRef<FJsonObject> CreateHome = MakeShared<FJsonObject>();
	CreateHome->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	CreateHome->SetStringField(TEXT("emitter_name"), TEXT("GraphEmitter"));
	CreateHome->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	CreateHome->SetStringField(TEXT("module_name"), TEXT("NativeHomeInit"));
	CreateHome->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Blank Spawn Scratch Pad created"), FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(CreateHome, Result)))
	{
		if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
		return false;
	}

	auto MakeParam = [](const TCHAR* Name, const TCHAR* Type, TSharedPtr<FJsonValue> DefaultVal = nullptr)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Name);
		Obj->SetStringField(TEXT("type"), Type);
		if (DefaultVal.IsValid()) Obj->SetField(TEXT("default"), DefaultVal);
		return MakeShared<FJsonValueObject>(Obj);
	};
	auto MakeVec3Arr = [](double X, double Y, double Z)
	{
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{
			MakeShared<FJsonValueNumber>(X), MakeShared<FJsonValueNumber>(Y), MakeShared<FJsonValueNumber>(Z) });
	};
	auto MakeLink = [](const TCHAR* FN, const TCHAR* FP, const TCHAR* TN, const TCHAR* TP)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("from_node"), FN);
		Obj->SetStringField(TEXT("from_pin"), FP);
		Obj->SetStringField(TEXT("to_node"), TN);
		Obj->SetStringField(TEXT("to_pin"), TP);
		return MakeShared<FJsonValueObject>(Obj);
	};

	TSharedRef<FJsonObject> BuildHome = MakeShared<FJsonObject>();
	BuildHome->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BuildHome->SetStringField(TEXT("module_name"), TEXT("NativeHomeInit"));
	BuildHome->SetBoolField(TEXT("save_asset"), false);
	BuildHome->SetArrayField(TEXT("inputs"), { MakeParam(TEXT("Particles.Position"), TEXT("position")) });
	BuildHome->SetArrayField(TEXT("outputs"), { MakeParam(TEXT("Particles.HomePosition"), TEXT("position")) });
	BuildHome->SetArrayField(TEXT("links"), { MakeLink(TEXT("map_get"), TEXT("Particles.Position"), TEXT("map_set"), TEXT("Particles.HomePosition")) });
	Result.Reset();
	if (!TestTrue(TEXT("Spawn HomePosition Scratch Pad builds via BuildScratchPadGraph"),
		FVFXForgeNiagaraStructureOperations::BuildScratchPadGraph(BuildHome, Result)))
	{
		if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
		return false;
	}

	// 2. Create a blank System-local Scratch Pad in ParticleUpdate.
	TSharedRef<FJsonObject> CreatePad = MakeShared<FJsonObject>();
	CreatePad->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	CreatePad->SetStringField(TEXT("emitter_name"), TEXT("GraphEmitter"));
	CreatePad->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	CreatePad->SetStringField(TEXT("module_name"), TEXT("NativeGraphTest"));
	CreatePad->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	if (!TestTrue(TEXT("Blank Update Scratch Pad created"), FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(CreatePad, Result)))
	{
		if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
		return false;
	}

	TSharedRef<FJsonObject> BuildReq = MakeShared<FJsonObject>();
	BuildReq->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	BuildReq->SetStringField(TEXT("module_name"), TEXT("NativeGraphTest"));
	BuildReq->SetBoolField(TEXT("save_asset"), false);

	BuildReq->SetArrayField(TEXT("inputs"), {
		MakeParam(TEXT("Particles.Position"), TEXT("position")),
		MakeParam(TEXT("Particles.HomePosition"), TEXT("position")),
		MakeParam(TEXT("Transient.PhysicsForce"), TEXT("vec3"), MakeVec3Arr(0, 0, 0)),
		MakeParam(TEXT("System.Age"), TEXT("float")),
		MakeParam(TEXT("Module.Stiffness"), TEXT("float"), MakeShared<FJsonValueNumber>(8.0)),
		MakeParam(TEXT("Module.ActiveFlag"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true)),
		MakeParam(TEXT("Module.RegionIndex"), TEXT("int"), MakeShared<FJsonValueNumber>(1)),
	});

	TArray<TSharedPtr<FJsonValue>> Nodes;
	// 1. LWC Position - Position -> Vec3
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("delta"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Subtract"));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 2. Length(Vec3) -> Float
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("dist"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Length"));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 3. PositionToVector native Epic function
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("pos_vec"));
		N->SetStringField(TEXT("kind"), TEXT("position_to_vec3"));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 4. Break Vec3 -> X, Y, Z
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("brk"));
		N->SetStringField(TEXT("kind"), TEXT("break_vec3"));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 5. Make Vec3 from (0, 0, Z)
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("mk"));
		N->SetStringField(TEXT("kind"), TEXT("make_vec3"));
		TSharedRef<FJsonObject> Def = MakeShared<FJsonObject>();
		Def->SetNumberField(TEXT("X"), 0.0);
		Def->SetNumberField(TEXT("Y"), 0.0);
		N->SetObjectField(TEXT("defaults"), Def);
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 6. Cross (alias Numeric::Cross -> Vector3::Cross) with literal B default
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("cross_n"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Cross"));
		TSharedRef<FJsonObject> Def = MakeShared<FJsonObject>();
		Def->SetField(TEXT("B"), MakeVec3Arr(0, 0, 1));
		N->SetObjectField(TEXT("defaults"), Def);
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 7. Mul Vec3 * Float with explicit comment (bubble visible)
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("scale"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Mul"));
		N->SetStringField(TEXT("comment"), TEXT("Scale delta by stiffness"));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 8. Add Vec3 + Vec3 with empty comment (bubble hidden)
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("accum"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Add"));
		N->SetStringField(TEXT("comment"), TEXT(""));
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	// 9. Clamp dist -> [0, 1]
	{
		TSharedRef<FJsonObject> N = MakeShared<FJsonObject>();
		N->SetStringField(TEXT("id"), TEXT("act"));
		N->SetStringField(TEXT("kind"), TEXT("op"));
		N->SetStringField(TEXT("op"), TEXT("Numeric::Clamp"));
		TSharedRef<FJsonObject> Def = MakeShared<FJsonObject>();
		Def->SetNumberField(TEXT("Min"), 0.0);
		Def->SetNumberField(TEXT("Max"), 1.0);
		N->SetObjectField(TEXT("defaults"), Def);
		Nodes.Add(MakeShared<FJsonValueObject>(N));
	}
	BuildReq->SetArrayField(TEXT("nodes"), Nodes);

	BuildReq->SetArrayField(TEXT("links"), {
		MakeLink(TEXT("map_get"), TEXT("Particles.HomePosition"), TEXT("delta"), TEXT("A")),
		MakeLink(TEXT("map_get"), TEXT("Particles.Position"), TEXT("delta"), TEXT("B")),
		MakeLink(TEXT("delta"), TEXT("Result"), TEXT("dist"), TEXT("A")),
		MakeLink(TEXT("map_get"), TEXT("Particles.Position"), TEXT("pos_vec"), TEXT("Position")),
		MakeLink(TEXT("pos_vec"), TEXT("Vector"), TEXT("brk"), TEXT("Vector")),
		MakeLink(TEXT("brk"), TEXT("Z"), TEXT("mk"), TEXT("Z")),
		MakeLink(TEXT("mk"), TEXT("Vector"), TEXT("cross_n"), TEXT("A")),
		MakeLink(TEXT("delta"), TEXT("Result"), TEXT("scale"), TEXT("A")),
		MakeLink(TEXT("map_get"), TEXT("Module.Stiffness"), TEXT("scale"), TEXT("B")),
		MakeLink(TEXT("map_get"), TEXT("Transient.PhysicsForce"), TEXT("accum"), TEXT("A")),
		MakeLink(TEXT("scale"), TEXT("Result"), TEXT("accum"), TEXT("B")),
		MakeLink(TEXT("dist"), TEXT("Result"), TEXT("act"), TEXT("A")),
		MakeLink(TEXT("accum"), TEXT("Result"), TEXT("map_set"), TEXT("Transient.PhysicsForce")),
		MakeLink(TEXT("act"), TEXT("Result"), TEXT("map_set"), TEXT("Particles.RegionalActivity")),
	});

	BuildReq->SetArrayField(TEXT("outputs"), {
		MakeParam(TEXT("Transient.PhysicsForce"), TEXT("vec3")),
		MakeParam(TEXT("Particles.RegionalActivity"), TEXT("float")),
	});

	Result.Reset();
	if (!TestTrue(TEXT("BuildScratchPadGraph compiles pure native Epic nodes"),
		FVFXForgeNiagaraStructureOperations::BuildScratchPadGraph(BuildReq, Result)))
	{
		if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
		return false;
	}
	TestEqual(TEXT("node_count matches"), static_cast<int32>(Result->GetNumberField(TEXT("node_count"))), 9);
	TestEqual(TEXT("output_count matches"), static_cast<int32>(Result->GetNumberField(TEXT("output_count"))), 2);

	UNiagaraScript* Script = Fixture.System->ScratchPadScripts.Last();
	UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Script->GetLatestSource())->NodeGraph;
	TArray<UNiagaraNodeCustomHlsl*> CustomHlslNodes;
	Graph->GetNodesOfClass(CustomHlslNodes);
	TestEqual(TEXT("Zero Custom HLSL nodes created"), CustomHlslNodes.Num(), 0);

	TArray<UNiagaraNodeOp*> OpNodes;
	Graph->GetNodesOfClass(OpNodes);
	bool bFoundCommentBubbleOn = false;
	bool bFoundEmptyCommentBubbleOff = false;
	for (UNiagaraNodeOp* Op : OpNodes)
	{
		if (Op->NodeComment == TEXT("Scale delta by stiffness") && Op->bCommentBubbleVisible) bFoundCommentBubbleOn = true;
		if (Op->OpName == FName(TEXT("Numeric::Add")) && Op->NodeComment.IsEmpty() && !Op->bCommentBubbleVisible) bFoundEmptyCommentBubbleOff = true;
	}
	TestTrue(TEXT("Non-empty comment enables comment bubble"), bFoundCommentBubbleOn);
	TestTrue(TEXT("Empty comment disables comment bubble"), bFoundEmptyCommentBubbleOff);

	// Refuses overwriting an already authored graph.
	Result.Reset();
	TestFalse(TEXT("Refuses overwriting authored Scratch Pad"),
		FVFXForgeNiagaraStructureOperations::BuildScratchPadGraph(BuildReq, Result));
	TestEqual(TEXT("Overwrite refusal code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_PRECONDITION_FAILED")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
