using UnrealBuildTool;
using System.IO;

public class VFXForge : ModuleRules
{
	public VFXForge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		// Niagara's graph node types used by the optional Scratch Pad sample are editor-private in 5.8.
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Plugins/FX/Niagara/Source/NiagaraEditor/Private"));
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Plugins/FX/Niagara/Source/Niagara/Internal"));
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Plugins/FX/Niagara/Source/NiagaraShader/Internal"));

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"AssetRegistry",
			"AssetTools",
			"BlueprintGraph",
			"CoreUObject",
			"ContentBrowser",
			"ContentBrowserData",
			"DeveloperSettings",
			"DesktopPlatform",
			"DataHierarchyEditor",
			"Engine",
			"GraphEditor",
			"EditorSubsystem",
			"HTTPServer",
			"HTTP", // Non-blocking Review Lab readiness probes.
			"ImageCore",
			"ImageWrapper",
			"InputCore",
			"Json",
			"JsonUtilities",
			"XmlParser",
			"KismetCompiler",
			"MaterialEditor",
			// Mesh normals for the capture-sequence front/back-face check.
			"MeshDescription",
			"StaticMeshDescription",
			"Niagara",
			"NiagaraCore",
			"NiagaraEditor",
			"NiagaraShader",
			"PlatformCrypto",
			"PlatformCryptoContext",
			"PythonScriptPlugin",
			"Projects",
			"RenderCore",
			"RHI",
			// NiagaraEditor's stack headers (NiagaraStackGraphUtilities.h -> NiagaraStackEntry.h)
			// include Slate widget headers, so both Slate modules are needed to compile them.
			"Slate",
			"SlateCore",
			"SparseVolumeTexture",
			"ToolMenus",
			"UnrealEd",
			"WorkspaceMenuStructure",
		});
	}
}
