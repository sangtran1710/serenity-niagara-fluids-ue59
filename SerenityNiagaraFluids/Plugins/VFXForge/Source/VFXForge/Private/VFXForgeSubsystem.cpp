#include "VFXForgeSubsystem.h"

#include "Editor.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeSceneOperations.h"
#include "VFXForgeVfxBudget.h"

void UVFXForgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ToolRegistry = MakeUnique<FVFXForgeToolRegistry>();
	KnowledgeGateway = MakeUnique<FVFXForgeKnowledgeGateway>();
	KnowledgeGateway->ConfigureRoots(GetDefault<UVFXForgeMcpSettings>()->KnowledgeRootPaths);
	ToolRegistry->SetKnowledgeGateValidator(
		FVFXForgeKnowledgeGateValidator::CreateRaw(
			KnowledgeGateway.Get(),
			&FVFXForgeKnowledgeGateway::ValidateApprovedAnalysis));
	KnowledgeGateway->RegisterTools(*ToolRegistry);
	RegisterBuiltInTools();
	MaterialEditSessionStore = MakeUnique<FVFXForgeMaterialEditSessionStore>();
	MaterialPlanStore = MakeUnique<FVFXForgeMaterialPlanStore>();
	MaterialAnalysisToolset = MakeUnique<FVFXForgeMaterialAnalysisToolset>(*MaterialPlanStore);
	MaterialAnalysisToolset->RegisterTools(*ToolRegistry);
	MaterialToolset = MakeUnique<FVFXForgeMaterialToolset>(*MaterialEditSessionStore, *MaterialPlanStore);
	MaterialToolset->RegisterTools(*ToolRegistry);
	MaterialInstanceToolset = MakeUnique<FVFXForgeMaterialInstanceToolset>();
	MaterialInstanceToolset->RegisterTools(*ToolRegistry);
	LiveMaterialSessionStore = MakeUnique<FVFXForgeLiveMaterialSessionStore>();
	MaterialRuntimeToolset = MakeUnique<FVFXForgeMaterialRuntimeToolset>(*LiveMaterialSessionStore);
	MaterialRuntimeToolset->RegisterTools(*ToolRegistry);
	RegisterLiveMaterialLifecycleDelegates();
	AssetRegistryToolset = MakeUnique<FVFXForgeAssetRegistryToolset>();
	AssetRegistryToolset->RegisterTools(*ToolRegistry);
	BlueprintToolset = MakeUnique<FVFXForgeBlueprintToolset>();
	BlueprintToolset->RegisterTools(*ToolRegistry);
	SceneToolset = MakeUnique<FVFXForgeSceneToolset>();
	SceneToolset->RegisterTools(*ToolRegistry);
	PythonToolset = MakeUnique<FVFXForgePythonToolset>(MaterialPlanStore.Get());
	PythonToolset->RegisterTools(*ToolRegistry);
	NiagaraToolset = MakeUnique<FVFXForgeNiagaraToolset>();
	NiagaraToolset->RegisterTools(*ToolRegistry);
	VFXAssetsToolset = MakeUnique<FVFXForgeVFXAssetsToolset>();
	VFXAssetsToolset->RegisterTools(*ToolRegistry);
	VFXReviewToolset = MakeUnique<FVFXForgeVFXReviewToolset>();
	VFXReviewToolset->RegisterTools(*ToolRegistry);
	VFXForgeVfxBudget::Register(*ToolRegistry);

	const UVFXForgeMcpSettings* Settings = GetDefault<UVFXForgeMcpSettings>();
	if (Settings->bAutoStart)
	{
		StartMcpServer();
	}
}

void UVFXForgeSubsystem::Deinitialize()
{
	FVFXForgeSceneOperations::CancelCaptureSequences();
	StopMcpServer();
	UnregisterLiveMaterialLifecycleDelegates();
	if (VFXReviewToolset.IsValid())
	{
		VFXReviewToolset->CleanupAll();
	}
	VFXReviewToolset.Reset();
	VFXAssetsToolset.Reset();
	NiagaraToolset.Reset();
	PythonToolset.Reset();
	SceneToolset.Reset();
	BlueprintToolset.Reset();
	AssetRegistryToolset.Reset();
	MaterialRuntimeToolset.Reset();
	if (LiveMaterialSessionStore.IsValid())
	{
		LiveMaterialSessionStore->RestoreAndReset();
	}
	LiveMaterialSessionStore.Reset();
	MaterialInstanceToolset.Reset();
	MaterialToolset.Reset();
	MaterialAnalysisToolset.Reset();
	if (MaterialPlanStore.IsValid())
	{
		MaterialPlanStore->Reset();
	}
	MaterialPlanStore.Reset();
	if (MaterialEditSessionStore.IsValid())
	{
		MaterialEditSessionStore->Reset();
	}
	MaterialEditSessionStore.Reset();
	if (KnowledgeGateway.IsValid())
	{
		KnowledgeGateway->Reset();
	}
	KnowledgeGateway.Reset();
	ToolRegistry.Reset();
	Super::Deinitialize();
}

void UVFXForgeSubsystem::RegisterLiveMaterialLifecycleDelegates()
{
	check(LiveMaterialSessionStore.IsValid());
	if (!PrePIEEndedDelegateHandle.IsValid())
	{
		PrePIEEndedDelegateHandle = FEditorDelegates::PrePIEEnded.AddUObject(this, &UVFXForgeSubsystem::HandlePrePIEEnded);
	}
	if (!WorldCleanupDelegateHandle.IsValid())
	{
		WorldCleanupDelegateHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &UVFXForgeSubsystem::HandleWorldCleanup);
	}
}

void UVFXForgeSubsystem::UnregisterLiveMaterialLifecycleDelegates()
{
	if (PrePIEEndedDelegateHandle.IsValid())
	{
		FEditorDelegates::PrePIEEnded.Remove(PrePIEEndedDelegateHandle);
		PrePIEEndedDelegateHandle.Reset();
	}
	if (WorldCleanupDelegateHandle.IsValid())
	{
		FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupDelegateHandle);
		WorldCleanupDelegateHandle.Reset();
	}
}

void UVFXForgeSubsystem::HandlePrePIEEnded(bool bIsSimulating)
{
	(void)bIsSimulating;
	if (!LiveMaterialSessionStore.IsValid() || !GEditor || !GEditor->PlayWorld)
	{
		return;
	}
	LiveMaterialSessionStore->RestoreAndRemoveForWorld(*GEditor->PlayWorld);
}

void UVFXForgeSubsystem::HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
{
	(void)bSessionEnded;
	(void)bCleanupResources;
	if (!LiveMaterialSessionStore.IsValid() || !World)
	{
		return;
	}
	LiveMaterialSessionStore->RestoreAndRemoveForWorld(*World);
}

FVFXForgeToolRegistry& UVFXForgeSubsystem::GetToolRegistry()
{
	check(ToolRegistry.IsValid());
	return *ToolRegistry;
}

const FVFXForgeToolRegistry& UVFXForgeSubsystem::GetToolRegistry() const
{
	check(ToolRegistry.IsValid());
	return *ToolRegistry;
}

bool UVFXForgeSubsystem::StartMcpServer()
{
	if (!McpServer.IsValid())
	{
		McpServer = MakeShared<FVFXForgeMcpServer>(GetToolRegistry());
	}

	const UVFXForgeMcpSettings* Settings = GetDefault<UVFXForgeMcpSettings>();
	return McpServer->Start(Settings->Port, Settings->EndpointPath);
}

void UVFXForgeSubsystem::StopMcpServer()
{
	VFXForgeVfxBudget::ShutdownJobs();
	if (McpServer.IsValid())
	{
		McpServer->Stop();
		McpServer.Reset();
	}
}

bool UVFXForgeSubsystem::IsMcpServerRunning() const
{
	return McpServer.IsValid() && McpServer->IsRunning();
}

void UVFXForgeSubsystem::RegisterBuiltInTools()
{
	FVFXForgeToolDefinition PingTool;
	PingTool.ToolsetName = TEXT("System");
	PingTool.Name = TEXT("ping");
	PingTool.Description = TEXT("Checks that Forge is loaded on the Unreal game thread.");
	PingTool.InputSchema = MakeShared<FJsonObject>();
	PingTool.InputSchema->SetStringField(TEXT("type"), TEXT("object"));
	PingTool.Execute.BindLambda(
		[this](const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
		{
			const UVFXForgeMcpSettings* Settings = GetDefault<UVFXForgeMcpSettings>();
			OutResult = MakeShared<FJsonObject>();
			OutResult->SetBoolField(TEXT("success"), true);
			OutResult->SetStringField(TEXT("product"), TEXT("VFX Forge"));
			OutResult->SetStringField(TEXT("server_instance_id"), FVFXForgeMcpServer::GetServerInstanceId());
			OutResult->SetStringField(TEXT("plugin_version"), TEXT("0.2.1"));
			OutResult->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
			OutResult->SetBoolField(TEXT("game_thread"), IsInGameThread());
			OutResult->SetStringField(TEXT("project_name"), FApp::GetProjectName());
			OutResult->SetStringField(TEXT("project_dir"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
			OutResult->SetNumberField(TEXT("process_id"), FPlatformProcess::GetCurrentProcessId());
			OutResult->SetNumberField(TEXT("mcp_port"), McpServer.IsValid() ? McpServer->GetBoundPort() : 0);
			OutResult->SetStringField(TEXT("mcp_endpoint"), Settings->EndpointPath);
			return true;
		});

	FString Error;
	if (!ToolRegistry->RegisterTool(PingTool, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("Forge failed to register System.ping: %s"), *Error);
	}
}
