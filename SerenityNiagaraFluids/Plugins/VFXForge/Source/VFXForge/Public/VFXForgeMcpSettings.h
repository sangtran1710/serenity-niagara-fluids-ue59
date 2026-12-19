#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "VFXForgeMcpSettings.generated.h"

// DefaultConfig intentionally omitted (OPSEC Rule 9): workstation KnowledgeRootPaths / VFXSourceRootPaths
// must persist only in Saved/Config/.../EditorPerProjectUserSettings.ini, never Config/DefaultEditorPerProjectUserSettings.ini.
UCLASS(Config = EditorPerProjectUserSettings, meta = (DisplayName = "Forge MCP"))
class VFXFORGE_API UVFXForgeMcpSettings final : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Server", meta = (ClampMin = "1", ClampMax = "65535"))
	int32 Port = 19090;

	UPROPERTY(Config, EditAnywhere, Category = "Server")
	FString EndpointPath = TEXT("/mcp");

	UPROPERTY(Config, EditAnywhere, Category = "Server")
	bool bAutoStart = true;

	/** Review Lab uses a separate port and explicit project workspace. Never auto-select 4319. */
	UPROPERTY(Config, EditAnywhere, Category = "Review Lab", meta = (ClampMin = "1024", ClampMax = "65535"))
	int32 ReviewLabPort = 4318;

	/** Default source placement; generated outputs always remain outside Content. */
	UPROPERTY(Config, EditAnywhere, Category = "Source Art", meta=(GetOptions="GetSourceArtPlacementOptions"))
	FString SourceArtPlacement = TEXT("next_to_assets");

	UFUNCTION()
	TArray<FString> GetSourceArtPlacementOptions() const { return {TEXT("next_to_assets"),TEXT("separate_root")}; }

	/** Used only in separate_root mode; relative to the current project. */
	UPROPERTY(Config, EditAnywhere, Category = "Source Art")
	FString SourceArtRoot = TEXT("SourceArt");

	/** Local JSON profile; executable/library paths never belong in job manifests. */
	UPROPERTY(Config, EditAnywhere, Category = "Source Art")
	FString SourceArtToolchainProfile = TEXT("Config/ForgeSourceArtToolchain.local.json");

	/** Relative paths resolve from the project directory; no setting is written automatically. */
	UPROPERTY(Config, EditAnywhere, Category = "Review Lab")
	FString ReviewLabDataDirectory = TEXT("Saved/ReviewLab");

	UPROPERTY(Config, EditAnywhere, Category = "Knowledge")
	TArray<FString> KnowledgeRootPaths;

	/** Additional directories from which direct VDB or image source files may be imported. */
	UPROPERTY(Config, EditAnywhere, Category = "VFX Assets")
	TArray<FString> VFXSourceRootPaths;

	/**
	 * Allows MCP-driven material automation to author Custom HLSL (MaterialExpressionCustom) nodes.
	 * Off by default. This is a human-only opt-in: no MCP tool may change it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Safety", meta = (DisplayName = "Allow Custom HLSL From MCP"))
	bool bAllowCustomHlslFromMcp = false;

	virtual FName GetCategoryName() const override;

	/** True when a human has manually opted this project in to MCP-authored Custom HLSL. */
	static bool IsCustomHlslFromMcpAllowed();

	/** Stable human-readable location of the manual opt-in, used in gate error messages. */
	static const TCHAR* GetCustomHlslOptInLocation();
};
