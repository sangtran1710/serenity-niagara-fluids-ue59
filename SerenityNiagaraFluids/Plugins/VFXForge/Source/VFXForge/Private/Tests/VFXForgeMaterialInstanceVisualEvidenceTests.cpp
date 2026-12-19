#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialEditingLibrary.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialInstanceToolset.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVisualProbeOperations.h"

namespace
{
void DiscardScratchAsset(UObject* Asset)
{
	if (!Asset) return;
	UPackage* Package = Asset->GetOutermost();
	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset->MarkAsGarbage();
	if (Package) Package->SetDirtyFlag(false);
}

struct FResetFixtureScope
{
	TArray<TWeakObjectPtr<UObject>> OwnedAssets;

	~FResetFixtureScope()
	{
		for (int32 Index = OwnedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Asset = OwnedAssets[Index].Get())
			{
				DiscardScratchAsset(Asset);
			}
		}
	}

	void Track(UObject* Asset)
	{
		if (Asset)
		{
			OwnedAssets.Add(Asset);
		}
	}
};

struct FRoiColorSummary
{
	double MeanR = 0.0;
	double MeanG = 0.0;
	double MeanB = 0.0;
	int32 PixelCount = 0;
};

bool DecodeAndComputeCentralRoi(
	const FString& PngPath,
	FRoiColorSummary& OutStats,
	FString& OutError)
{
	TArray<uint8> CompressedBytes;
	if (!FFileHelper::LoadFileToArray(CompressedBytes, *PngPath))
	{
		OutError = FString::Printf(TEXT("Failed to read PNG file from %s"), *PngPath);
		return false;
	}

	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid())
	{
		OutError = TEXT("Failed to create PNG ImageWrapper");
		return false;
	}

	if (!Wrapper->SetCompressed(CompressedBytes.GetData(), CompressedBytes.Num()))
	{
		OutError = TEXT("ImageWrapper::SetCompressed failed");
		return false;
	}

	TArray64<uint8> Decoded;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Decoded))
	{
		OutError = TEXT("ImageWrapper::GetRaw failed");
		return false;
	}

	const int32 Width = Wrapper->GetWidth();
	const int32 Height = Wrapper->GetHeight();
	if (Width <= 0 || Height <= 0 || Decoded.Num() < static_cast<int64>(Width * Height * 4))
	{
		OutError = FString::Printf(TEXT("Invalid decoded image dimensions: %dx%d (bytes=%lld)"), Width, Height, Decoded.Num());
		return false;
	}

	// 25% box around center of preview image (guaranteed on preview sphere)
	const int32 BoxW = FMath::Max(8, Width / 4);
	const int32 BoxH = FMath::Max(8, Height / 4);
	const int32 StartX = (Width - BoxW) / 2;
	const int32 StartY = (Height - BoxH) / 2;

	const FColor* Pixels = reinterpret_cast<const FColor*>(Decoded.GetData());
	if (!Pixels)
	{
		OutError = TEXT("Decoded pixel buffer pointer is null");
		return false;
	}

	double SumR = 0.0;
	double SumG = 0.0;
	double SumB = 0.0;
	int32 Count = 0;

	for (int32 Y = StartY; Y < StartY + BoxH; ++Y)
	{
		for (int32 X = StartX; X < StartX + BoxW; ++X)
		{
			const int32 PixelIndex = Y * Width + X;
			const FColor& Pixel = Pixels[PixelIndex];
			SumR += Pixel.R;
			SumG += Pixel.G;
			SumB += Pixel.B;
			++Count;
		}
	}

	if (Count == 0)
	{
		OutError = TEXT("No pixels inside central ROI");
		return false;
	}

	OutStats.MeanR = SumR / Count;
	OutStats.MeanG = SumG / Count;
	OutStats.MeanB = SumB / Count;
	OutStats.PixelCount = Count;
	return true;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceVisualEvidenceTest,
	"VFXForge.MaterialInstance.VisualEvidenceAndShaderStats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceVisualEvidenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Fail closed if running under NullRHI
	if (!TestTrue(TEXT("Rendering is available for probe test"), FApp::CanEverRender() && !GUsingNullRHI))
	{
		return false;
	}

	FResetFixtureScope CleanupScope;

	FVFXForgeToolRegistry Registry;
	FVFXForgeMaterialInstanceToolset MIToolset;
	MIToolset.RegisterTools(Registry);

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset MaterialToolset(SessionStore, PlanStore);
	MaterialToolset.RegisterTools(Registry);

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RootMatName = TEXT("M_VisEvidence_Root_") + Suffix;
	const FString RootPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + RootMatName;
	const FString RootPath = FString::Printf(TEXT("%s.%s"), *RootPackageName, *RootMatName);

	const FString ChildInstanceName = TEXT("MI_VisEvidence_Child_") + Suffix;
	const FString ChildPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ChildInstanceName;
	const FString ChildPath = FString::Printf(TEXT("%s.%s"), *ChildPackageName, *ChildInstanceName);

	// 1. Build unlit emissive root material (Intensity * Tint)
	UPackage* RootPackage = CreatePackage(*RootPackageName);
	if (!TestNotNull(TEXT("Root package created"), RootPackage)) return false;
	UMaterial* RootMaterial = NewObject<UMaterial>(RootPackage, *RootMatName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Root material created"), RootMaterial)) return false;
	CleanupScope.Track(RootMaterial);

	RootMaterial->SetShadingModel(MSM_Unlit);

	UMaterialExpressionScalarParameter* IntensityExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("Intensity expression created"), IntensityExpr)) return false;
	IntensityExpr->ParameterName = TEXT("Intensity");
	IntensityExpr->DefaultValue = 1.0f;

	UMaterialExpressionVectorParameter* TintExpr = Cast<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionVectorParameter::StaticClass()));
	if (!TestNotNull(TEXT("Tint expression created"), TintExpr)) return false;
	TintExpr->ParameterName = TEXT("Tint");
	TintExpr->DefaultValue = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f); // Bright Red baseline

	UMaterialExpressionMultiply* MultiplyExpr = Cast<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionMultiply::StaticClass()));
	if (!TestNotNull(TEXT("Multiply expression created"), MultiplyExpr)) return false;
	MultiplyExpr->A.Connect(0, TintExpr);
	MultiplyExpr->B.Connect(0, IntensityExpr);

	if (!TestTrue(TEXT("Multiply connected to EmissiveColor"),
		UMaterialEditingLibrary::ConnectMaterialProperty(MultiplyExpr, TEXT(""), MP_EmissiveColor)))
	{
		return false;
	}

	RootMaterial->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(RootMaterial);

	// Synchronous shader compilation flush via native manager
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}

	// Fail closed on root material resource readiness
	FMaterialResource* RootResource = RootMaterial->GetMaterialResource(GMaxRHIShaderPlatform);
	if (!TestNotNull(TEXT("Root material resource exists"), RootResource) ||
		!TestTrue(TEXT("Root shader map is complete"), RootResource->IsGameThreadShaderMapComplete()) ||
		!TestEqual(TEXT("Root material has no compile errors"), RootResource->GetCompileErrors().Num(), 0))
	{
		return false;
	}

	FAssetRegistryModule::AssetCreated(RootMaterial);

	// 2. Build child MIC inheriting from RootMaterial
	UPackage* ChildPackage = CreatePackage(*ChildPackageName);
	if (!TestNotNull(TEXT("Child package created"), ChildPackage)) return false;
	UMaterialInstanceConstant* ChildInstance = NewObject<UMaterialInstanceConstant>(
		ChildPackage, *ChildInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Child instance created"), ChildInstance)) return false;
	CleanupScope.Track(ChildInstance);

	ChildInstance->SetParentEditorOnly(RootMaterial);
	ChildInstance->PostEditChange();
	FAssetRegistryModule::AssetCreated(ChildInstance);

	// Initial dirty check: un-dirtied fixtures
	RootPackage->SetDirtyFlag(false);
	ChildPackage->SetDirtyFlag(false);
	TestFalse(TEXT("Root package initially clean"), RootPackage->IsDirty());
	TestFalse(TEXT("Child package initially clean"), ChildPackage->IsDirty());

	// Helper lambda to execute probe and assert per-probe dirty invariance
	auto ExecuteProbeAndAssertInvariance = [&](const FString& Stem, FString& OutArtifactPath) -> bool
	{
		const bool bChildDirtyBefore = ChildPackage->IsDirty();
		const bool bRootDirtyBefore = RootPackage->IsDirty();

		TSharedRef<FJsonObject> ProbeInput = MakeShared<FJsonObject>();
		ProbeInput->SetStringField(TEXT("asset_path"), ChildPath);
		ProbeInput->SetStringField(TEXT("filename_stem"), Stem);
		TSharedPtr<FJsonObject> ProbeResult;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), ProbeInput, ProbeResult);
		if (!TestTrue(TEXT("Probe tool executes"), bOk) ||
			!TestTrue(TEXT("Probe result valid"), ProbeResult.IsValid()) ||
			!TestTrue(TEXT("Probe success true"), ProbeResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		// Assert per-probe dirty invariants
		TestEqual(TEXT("material_package_dirty invariant"),
			ProbeResult->GetBoolField(TEXT("material_package_dirty_before")),
			ProbeResult->GetBoolField(TEXT("material_package_dirty_after")));
		TestEqual(TEXT("mesh_package_dirty invariant"),
			ProbeResult->GetBoolField(TEXT("mesh_package_dirty_before")),
			ProbeResult->GetBoolField(TEXT("mesh_package_dirty_after")));
		TestEqual(TEXT("package_dirty invariant"),
			ProbeResult->GetBoolField(TEXT("package_dirty_before")),
			ProbeResult->GetBoolField(TEXT("package_dirty_after")));

		// Assert direct package state unchanged across probe
		TestEqual(TEXT("Child package dirty unchanged by probe"), ChildPackage->IsDirty(), bChildDirtyBefore);
		TestEqual(TEXT("Root package dirty unchanged by probe"), RootPackage->IsDirty(), bRootDirtyBefore);

		OutArtifactPath = ProbeResult->GetStringField(TEXT("artifact_path"));
		return TestTrue(TEXT("Artifact file exists on disk"), FPaths::FileExists(OutArtifactPath));
	};

	// 3. Baseline A capture
	FString ArtifactPathA;
	if (!ExecuteProbeAndAssertInvariance(FString::Printf(TEXT("Test_Probe_BaselineA_%s"), *Suffix), ArtifactPathA))
	{
		return false;
	}

	// 4. Baseline B capture (stability control)
	FString ArtifactPathB;
	if (!ExecuteProbeAndAssertInvariance(FString::Printf(TEXT("Test_Probe_BaselineB_%s"), *Suffix), ArtifactPathB))
	{
		return false;
	}

	// Decode both baselines and test stability control + red dominance
	FRoiColorSummary RoiA, RoiB;
	FString DecodeErrA, DecodeErrB;
	if (!TestTrue(TEXT("Baseline A decodes"), DecodeAndComputeCentralRoi(ArtifactPathA, RoiA, DecodeErrA)) ||
		!TestTrue(TEXT("Baseline B decodes"), DecodeAndComputeCentralRoi(ArtifactPathB, RoiB, DecodeErrB)))
	{
		AddError(FString::Printf(TEXT("Decode error: A=%s, B=%s"), *DecodeErrA, *DecodeErrB));
		return false;
	}

	AddInfo(FString::Printf(TEXT("Baseline A ROI: R=%.2f, G=%.2f, B=%.2f, path=%s"), RoiA.MeanR, RoiA.MeanG, RoiA.MeanB, *ArtifactPathA));
	AddInfo(FString::Printf(TEXT("Baseline B ROI: R=%.2f, G=%.2f, B=%.2f, path=%s"), RoiB.MeanR, RoiB.MeanG, RoiB.MeanB, *ArtifactPathB));

	TestTrue(TEXT("Baseline stability control: R diff < 3.0"), FMath::Abs(RoiA.MeanR - RoiB.MeanR) < 3.0);
	TestTrue(TEXT("Baseline stability control: G diff < 3.0"), FMath::Abs(RoiA.MeanG - RoiB.MeanG) < 3.0);
	TestTrue(TEXT("Baseline stability control: B diff < 3.0"), FMath::Abs(RoiA.MeanB - RoiB.MeanB) < 3.0);

	TestTrue(TEXT("Baseline A is Red dominant"), RoiA.MeanR > RoiA.MeanG + 40.0 && RoiA.MeanR > RoiA.MeanB + 40.0);

	// 5. Query existing Material.get_material_shader_stats
	{
		TSharedRef<FJsonObject> StatsInput = MakeShared<FJsonObject>();
		StatsInput->SetStringField(TEXT("asset_path"), ChildPath);
		TSharedPtr<FJsonObject> StatsResult;
		const bool bStatsRan = Registry.ExecuteTool(TEXT("Material"), TEXT("get_material_shader_stats"), StatsInput, StatsResult);
		if (bStatsRan && StatsResult.IsValid() && StatsResult->GetBoolField(TEXT("success")))
		{
			FString Platform;
			StatsResult->TryGetStringField(TEXT("shader_platform"), Platform);
			const int32 PixelInstructions = static_cast<int32>(StatsResult->GetNumberField(TEXT("pixel_shader_instructions")));
			const int32 VertexInstructions = static_cast<int32>(StatsResult->GetNumberField(TEXT("vertex_shader_instructions")));
			const TArray<TSharedPtr<FJsonValue>>* CompileErrorsArray = nullptr;
			if (!TestTrue(TEXT("compile_errors is an array"), StatsResult->TryGetArrayField(TEXT("compile_errors"), CompileErrorsArray) && CompileErrorsArray != nullptr))
			{
				return false;
			}

			TestEqual(TEXT("No compile errors on unlit fixture"), CompileErrorsArray->Num(), 0);
			TestTrue(TEXT("Shader stats returned valid shader_platform"), !Platform.IsEmpty());

			if (PixelInstructions <= 0)
			{
				AddInfo(FString::Printf(TEXT("Shader stats reported non-positive instructions (pixel=%d, vertex=%d) on platform %s; recorded as unresolved compile stats proxy, NOT passing instruction count evidence"),
					PixelInstructions, VertexInstructions, *Platform));
			}
			else
			{
				AddInfo(FString::Printf(TEXT("Shader stats query: platform=%s, pixel_instructions=%d, vertex_instructions=%d"),
					*Platform, PixelInstructions, VertexInstructions));
			}
		}
		else
		{
			AddInfo(TEXT("Material.get_material_shader_stats tool execution unresolved or unavailable in this environment"));
		}
	}

	// 6. Mutate via set_material_instance_parameters (Tint = Green, Intensity = 2.0, save_asset: false)
	{
		TSharedRef<FJsonObject> GreenColor = MakeShared<FJsonObject>();
		GreenColor->SetNumberField(TEXT("r"), 0.0);
		GreenColor->SetNumberField(TEXT("g"), 1.0);
		GreenColor->SetNumberField(TEXT("b"), 0.0);
		GreenColor->SetNumberField(TEXT("a"), 1.0);

		TSharedRef<FJsonObject> VectorItem = MakeShared<FJsonObject>();
		VectorItem->SetStringField(TEXT("name"), TEXT("Tint"));
		VectorItem->SetObjectField(TEXT("value"), GreenColor);

		TSharedRef<FJsonObject> ScalarItem = MakeShared<FJsonObject>();
		ScalarItem->SetStringField(TEXT("name"), TEXT("Intensity"));
		ScalarItem->SetNumberField(TEXT("value"), 2.0);

		TSharedRef<FJsonObject> SetInput = MakeShared<FJsonObject>();
		SetInput->SetStringField(TEXT("asset_path"), ChildPath);
		SetInput->SetArrayField(TEXT("vector_parameters"), { MakeShared<FJsonValueObject>(VectorItem) });
		SetInput->SetArrayField(TEXT("scalar_parameters"), { MakeShared<FJsonValueObject>(ScalarItem) });
		SetInput->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> SetResult;
		const bool bSetOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), SetInput, SetResult);
		if (!TestTrue(TEXT("Mutate parameters executes"), bSetOk) ||
			!TestTrue(TEXT("Mutate result valid"), SetResult.IsValid()) ||
			!TestTrue(TEXT("Mutate success true"), SetResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		// Child package is legitimately dirty in memory after parameter modification
		TestTrue(TEXT("Child package legitimately dirty after parameter mutation"), ChildPackage->IsDirty());
		TestFalse(TEXT("Root package unchanged clean"), RootPackage->IsDirty());
	}

	// 7. Capture C: Mutated state probe
	FString ArtifactPathC;
	if (!ExecuteProbeAndAssertInvariance(FString::Printf(TEXT("Test_Probe_Mutated_%s"), *Suffix), ArtifactPathC))
	{
		return false;
	}

	FRoiColorSummary RoiC;
	FString DecodeErrC;
	if (!TestTrue(TEXT("Mutated image decodes"), DecodeAndComputeCentralRoi(ArtifactPathC, RoiC, DecodeErrC)))
	{
		AddError(FString::Printf(TEXT("Mutated decode error: %s"), *DecodeErrC));
		return false;
	}

	AddInfo(FString::Printf(TEXT("Mutated C ROI: R=%.2f, G=%.2f, B=%.2f, path=%s"), RoiC.MeanR, RoiC.MeanG, RoiC.MeanB, *ArtifactPathC));
	TestTrue(TEXT("Mutated G responded and is dominant"), RoiC.MeanG > RoiA.MeanG + 40.0 && RoiC.MeanG > RoiC.MeanR + 40.0);
	TestTrue(TEXT("Mutated R dropped"), RoiC.MeanR < RoiA.MeanR - 40.0);

	// 8. Reset parameters via set_material_instance_parameters (save_asset: false)
	{
		TSharedRef<FJsonObject> ResetTint = MakeShared<FJsonObject>();
		ResetTint->SetStringField(TEXT("name"), TEXT("Tint"));
		ResetTint->SetStringField(TEXT("type"), TEXT("vector"));

		TSharedRef<FJsonObject> ResetIntensity = MakeShared<FJsonObject>();
		ResetIntensity->SetStringField(TEXT("name"), TEXT("Intensity"));
		ResetIntensity->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> ResetInput = MakeShared<FJsonObject>();
		ResetInput->SetStringField(TEXT("asset_path"), ChildPath);
		ResetInput->SetArrayField(TEXT("reset_parameters"), {
			MakeShared<FJsonValueObject>(ResetTint),
			MakeShared<FJsonValueObject>(ResetIntensity)
		});
		ResetInput->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> ResetResult;
		const bool bResetOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), ResetInput, ResetResult);
		if (!TestTrue(TEXT("Reset parameters executes"), bResetOk) ||
			!TestTrue(TEXT("Reset result valid"), ResetResult.IsValid()) ||
			!TestTrue(TEXT("Reset success true"), ResetResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		TestEqual(TEXT("Reset changed count is 2"), ResetResult->GetNumberField(TEXT("reset_changed_count")), 2.0);

		// Child package remains legitimately dirty in memory after reset
		TestTrue(TEXT("Child package legitimately dirty after reset"), ChildPackage->IsDirty());
		TestFalse(TEXT("Root package unchanged clean"), RootPackage->IsDirty());
	}

	// 9. Capture D: Recaptured baseline after reset
	FString ArtifactPathD;
	if (!ExecuteProbeAndAssertInvariance(FString::Printf(TEXT("Test_Probe_ResetRecaptured_%s"), *Suffix), ArtifactPathD))
	{
		return false;
	}

	FRoiColorSummary RoiD;
	FString DecodeErrD;
	if (!TestTrue(TEXT("Recaptured image decodes"), DecodeAndComputeCentralRoi(ArtifactPathD, RoiD, DecodeErrD)))
	{
		AddError(FString::Printf(TEXT("Recaptured decode error: %s"), *DecodeErrD));
		return false;
	}

	AddInfo(FString::Printf(TEXT("Reset D ROI: R=%.2f, G=%.2f, B=%.2f, path=%s"), RoiD.MeanR, RoiD.MeanG, RoiD.MeanB, *ArtifactPathD));

	TestTrue(TEXT("Reset central ROI reverted: R dominant"), RoiD.MeanR > RoiD.MeanG + 40.0 && RoiD.MeanR > RoiD.MeanB + 40.0);
	TestTrue(TEXT("Reset central ROI matches Baseline A R within 10 tolerance"), FMath::Abs(RoiD.MeanR - RoiA.MeanR) < 10.0);
	TestTrue(TEXT("Reset central ROI matches Baseline A G within 10 tolerance"), FMath::Abs(RoiD.MeanG - RoiA.MeanG) < 10.0);
	TestTrue(TEXT("Reset central ROI matches Baseline A B within 10 tolerance"), FMath::Abs(RoiD.MeanB - RoiA.MeanB) < 10.0);

	// Root package remained clean throughout
	TestFalse(TEXT("Root package not dirty at end"), RootPackage->IsDirty());

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceVisualProbeValidationRefusalsTest,
	"VFXForge.MaterialInstance.VisualProbeValidationRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceVisualProbeValidationRefusalsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FResetFixtureScope CleanupScope;

	FVFXForgeToolRegistry Registry;
	FVFXForgeMaterialInstanceToolset MIToolset;
	MIToolset.RegisterTools(Registry);

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);

	// 1. Missing asset_path
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		TSharedPtr<FJsonObject> Result;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), Input, Result);
		TestFalse(TEXT("Missing asset_path returns false"), bOk);
		FString Code;
		if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Missing asset_path code"), Code, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 2. Empty asset_path
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), TEXT(""));
		TSharedPtr<FJsonObject> Result;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), Input, Result);
		TestFalse(TEXT("Empty asset_path returns false"), bOk);
		FString Code;
		if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Empty asset_path code"), Code, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 3. image_size out of bounds (127 and 1025) - validated pure JSON before asset loading
	{
		TSharedRef<FJsonObject> Input127 = MakeShared<FJsonObject>();
		Input127->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		Input127->SetNumberField(TEXT("image_size"), 127);
		TSharedPtr<FJsonObject> Result127;
		TestFalse(TEXT("image_size=127 returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), Input127, Result127));
		FString Code127;
		if (Result127.IsValid()) Result127->TryGetStringField(TEXT("error_code"), Code127);
		TestEqual(TEXT("image_size=127 code"), Code127, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

		TSharedRef<FJsonObject> Input1025 = MakeShared<FJsonObject>();
		Input1025->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		Input1025->SetNumberField(TEXT("image_size"), 1025);
		TSharedPtr<FJsonObject> Result1025;
		TestFalse(TEXT("image_size=1025 returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), Input1025, Result1025));
		FString Code1025;
		if (Result1025.IsValid()) Result1025->TryGetStringField(TEXT("error_code"), Code1025);
		TestEqual(TEXT("image_size=1025 code"), Code1025, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 4. Invalid filename_stem (path traversal and spaces) - validated pure JSON before asset loading
	{
		TSharedRef<FJsonObject> InputTraversal = MakeShared<FJsonObject>();
		InputTraversal->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		InputTraversal->SetStringField(TEXT("filename_stem"), TEXT("../escape"));
		TSharedPtr<FJsonObject> ResultTraversal;
		TestFalse(TEXT("filename_stem traversal returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), InputTraversal, ResultTraversal));
		FString CodeTraversal;
		if (ResultTraversal.IsValid()) ResultTraversal->TryGetStringField(TEXT("error_code"), CodeTraversal);
		TestEqual(TEXT("filename_stem traversal code"), CodeTraversal, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

		TSharedRef<FJsonObject> InputSpace = MakeShared<FJsonObject>();
		InputSpace->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		InputSpace->SetStringField(TEXT("filename_stem"), TEXT("has space"));
		TSharedPtr<FJsonObject> ResultSpace;
		TestFalse(TEXT("filename_stem space returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), InputSpace, ResultSpace));
		FString CodeSpace;
		if (ResultSpace.IsValid()) ResultSpace->TryGetStringField(TEXT("error_code"), CodeSpace);
		TestEqual(TEXT("filename_stem space code"), CodeSpace, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 5. Unknown extra field
	{
		TSharedRef<FJsonObject> InputExtra = MakeShared<FJsonObject>();
		InputExtra->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		InputExtra->SetStringField(TEXT("unexpected_extra_field"), TEXT("forbidden"));
		TSharedPtr<FJsonObject> ResultExtra;
		TestFalse(TEXT("Unexpected extra field returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), InputExtra, ResultExtra));
		FString CodeExtra;
		if (ResultExtra.IsValid()) ResultExtra->TryGetStringField(TEXT("error_code"), CodeExtra);
		TestEqual(TEXT("Extra field code"), CodeExtra, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 6. Nonexistent asset
	{
		TSharedRef<FJsonObject> InputMissing = MakeShared<FJsonObject>();
		InputMissing->SetStringField(TEXT("asset_path"), TEXT("/Game/_VFXForge_QA_Scratch/DefinitivelyMissingAsset_9999.DefinitivelyMissingAsset_9999"));
		TSharedPtr<FJsonObject> ResultMissing;
		TestFalse(TEXT("Nonexistent asset returns false"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), InputMissing, ResultMissing));
		FString CodeMissing;
		if (ResultMissing.IsValid()) ResultMissing->TryGetStringField(TEXT("error_code"), CodeMissing);
		TestEqual(TEXT("Nonexistent asset code"), CodeMissing, TEXT("MATERIAL_NOT_FOUND"));
	}

	// 7. Non-surface material domain refusal
	{
		const FString PostProcessMatName = TEXT("M_Probe_PostProcess_") + Suffix;
		const FString PostProcessPkgName = TEXT("/Game/_VFXForge_QA_Scratch/") + PostProcessMatName;
		const FString PostProcessPath = FString::Printf(TEXT("%s.%s"), *PostProcessPkgName, *PostProcessMatName);

		UPackage* PostProcessPkg = CreatePackage(*PostProcessPkgName);
		if (TestNotNull(TEXT("PostProcess package created"), PostProcessPkg))
		{
			UMaterial* PostProcessMat = NewObject<UMaterial>(
				PostProcessPkg, *PostProcessMatName, RF_Public | RF_Standalone | RF_Transactional);
			if (TestNotNull(TEXT("PostProcess material created"), PostProcessMat))
			{
				CleanupScope.Track(PostProcessMat);
				PostProcessMat->MaterialDomain = MD_PostProcess;
				PostProcessMat->PostEditChange();
				FAssetRegistryModule::AssetCreated(PostProcessMat);

				TSharedRef<FJsonObject> DomainInput = MakeShared<FJsonObject>();
				DomainInput->SetStringField(TEXT("asset_path"), PostProcessPath);
				TSharedPtr<FJsonObject> DomainResult;
				const bool bDomainOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), DomainInput, DomainResult);
				TestFalse(TEXT("Non-surface domain rejected"), bDomainOk);
				FString DomainCode;
				if (DomainResult.IsValid()) DomainResult->TryGetStringField(TEXT("error_code"), DomainCode);
				TestEqual(TEXT("Non-surface domain code is UNSUPPORTED_MATERIAL_DOMAIN"), DomainCode, TEXT("UNSUPPORTED_MATERIAL_DOMAIN"));
			}
		}
	}

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceKnowledgeGateRegistryTest,
	"VFXForge.MaterialInstance.KnowledgeGateRegistryValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceKnowledgeGateRegistryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FVFXForgeToolRegistry Registry;
	FVFXForgeMaterialInstanceToolset MIToolset;
	MIToolset.RegisterTools(Registry);

	struct FGateCallState
	{
		int32 CallCount = 0;
		FString LastAnalysisId;
		FString LastToolsetName;
		FString LastToolName;
	} CallState;

	const FString ValidToken = TEXT("analysis-token-approved-777");

	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[&CallState, ValidToken](const FString& AnalysisId, const FString& ToolsetName, const FString& ToolName, TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			CallState.CallCount++;
			CallState.LastAnalysisId = AnalysisId;
			CallState.LastToolsetName = ToolsetName;
			CallState.LastToolName = ToolName;

			if (AnalysisId.IsEmpty())
			{
				OutResult = MakeShared<FJsonObject>();
				OutResult->SetBoolField(TEXT("success"), false);
				OutResult->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_TOKEN_MISSING"));
				OutResult->SetStringField(TEXT("error_message"), TEXT("A valid analysis_id is required."));
				return false;
			}
			if (AnalysisId != ValidToken)
			{
				OutResult = MakeShared<FJsonObject>();
				OutResult->SetBoolField(TEXT("success"), false);
				OutResult->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_TOKEN_INVALID"));
				OutResult->SetStringField(TEXT("error_message"), TEXT("The provided analysis_id is invalid."));
				return false;
			}
			return true;
		}));

	// 1. Missing analysis_id token -> denied before handler
	{
		CallState = FGateCallState();
		TSharedRef<FJsonObject> MissingInput = MakeShared<FJsonObject>();
		MissingInput->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		TSharedPtr<FJsonObject> MissingResult;
		const bool bMissingOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), MissingInput, MissingResult);
		TestFalse(TEXT("Missing token is denied by gate"), bMissingOk);
		TestEqual(TEXT("Gate validator called once for missing token"), CallState.CallCount, 1);
		TestEqual(TEXT("Gate validator received empty analysis_id"), CallState.LastAnalysisId, FString());
		TestEqual(TEXT("Gate validator received MaterialInstance toolset"), CallState.LastToolsetName, TEXT("MaterialInstance"));
		TestEqual(TEXT("Gate validator received capture_material_probe tool"), CallState.LastToolName, TEXT("capture_material_probe"));
		FString MissingCode;
		if (MissingResult.IsValid()) MissingResult->TryGetStringField(TEXT("error_code"), MissingCode);
		TestEqual(TEXT("Missing token error code is KNOWLEDGE_GATE_TOKEN_MISSING"), MissingCode, TEXT("KNOWLEDGE_GATE_TOKEN_MISSING"));
	}

	// 2. Invalid analysis_id token -> denied before handler
	{
		CallState = FGateCallState();
		TSharedRef<FJsonObject> InvalidInput = MakeShared<FJsonObject>();
		InvalidInput->SetStringField(TEXT("analysis_id"), TEXT("invalid-token-999"));
		InvalidInput->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		TSharedPtr<FJsonObject> InvalidResult;
		const bool bInvalidOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), InvalidInput, InvalidResult);
		TestFalse(TEXT("Invalid token is denied by gate"), bInvalidOk);
		TestEqual(TEXT("Gate validator called once for invalid token"), CallState.CallCount, 1);
		TestEqual(TEXT("Gate validator received invalid analysis_id"), CallState.LastAnalysisId, TEXT("invalid-token-999"));
		TestEqual(TEXT("Gate validator received MaterialInstance toolset"), CallState.LastToolsetName, TEXT("MaterialInstance"));
		TestEqual(TEXT("Gate validator received capture_material_probe tool"), CallState.LastToolName, TEXT("capture_material_probe"));
		FString InvalidCode;
		if (InvalidResult.IsValid()) InvalidResult->TryGetStringField(TEXT("error_code"), InvalidCode);
		TestEqual(TEXT("Invalid token error code is KNOWLEDGE_GATE_TOKEN_INVALID"), InvalidCode, TEXT("KNOWLEDGE_GATE_TOKEN_INVALID"));
	}

	// 3. Valid analysis_id token + arbitrary unknown field -> gate passes, handler denies unknown field
	{
		CallState = FGateCallState();
		TSharedRef<FJsonObject> UnknownFieldInput = MakeShared<FJsonObject>();
		UnknownFieldInput->SetStringField(TEXT("analysis_id"), ValidToken);
		UnknownFieldInput->SetStringField(TEXT("asset_path"), TEXT("/Game/NonExistent.NonExistent"));
		UnknownFieldInput->SetStringField(TEXT("unauthorized_custom_arg"), TEXT("forbidden"));
		TSharedPtr<FJsonObject> UnknownFieldResult;
		const bool bUnknownFieldOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), UnknownFieldInput, UnknownFieldResult);
		TestFalse(TEXT("Unknown field is denied after passing gate"), bUnknownFieldOk);
		TestEqual(TEXT("Gate validator called once for valid token"), CallState.CallCount, 1);
		TestEqual(TEXT("Gate validator received valid analysis_id"), CallState.LastAnalysisId, ValidToken);
		FString UnknownCode;
		if (UnknownFieldResult.IsValid()) UnknownFieldResult->TryGetStringField(TEXT("error_code"), UnknownCode);
		TestEqual(TEXT("Handler rejects arbitrary unknown field with VISUAL_PROBE_INVALID_ARGUMENT"), UnknownCode, TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));
	}

	// 4. Valid analysis_id token on existing render fixture -> gate passes, handler executes probe successfully
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		FResetFixtureScope CleanupScope;
		const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString MatName = TEXT("M_GateProbe_") + Suffix;
		const FString PkgName = TEXT("/Game/_VFXForge_QA_Scratch/") + MatName;
		const FString AssetPath = FString::Printf(TEXT("%s.%s"), *PkgName, *MatName);

		UPackage* Pkg = CreatePackage(*PkgName);
		if (TestNotNull(TEXT("Fixture package created"), Pkg))
		{
			UMaterial* Mat = NewObject<UMaterial>(Pkg, *MatName, RF_Public | RF_Standalone | RF_Transactional);
			if (TestNotNull(TEXT("Fixture material created"), Mat))
			{
				CleanupScope.Track(Mat);
				Mat->SetShadingModel(MSM_Unlit);
				Mat->PostEditChange();
				FAssetRegistryModule::AssetCreated(Mat);

				CallState = FGateCallState();
				TSharedRef<FJsonObject> ValidInput = MakeShared<FJsonObject>();
				ValidInput->SetStringField(TEXT("analysis_id"), ValidToken);
				ValidInput->SetStringField(TEXT("asset_path"), AssetPath);
				ValidInput->SetNumberField(TEXT("image_size"), 128);
				ValidInput->SetStringField(TEXT("filename_stem"), TEXT("GateProbe_Success_") + Suffix);

				TSharedPtr<FJsonObject> ValidResult;
				const bool bValidOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("capture_material_probe"), ValidInput, ValidResult);
				TestTrue(TEXT("capture_material_probe succeeds with valid gate token and render fixture"), bValidOk);
				TestEqual(TEXT("Gate validator was called once"), CallState.CallCount, 1);
				TestEqual(TEXT("Gate validator received valid analysis_id"), CallState.LastAnalysisId, ValidToken);
				if (TestTrue(TEXT("Result is valid"), ValidResult.IsValid()))
				{
					TestTrue(TEXT("Probe success is true"), ValidResult->GetBoolField(TEXT("success")));
					FString ArtifactPath;
					if (ValidResult->TryGetStringField(TEXT("artifact_path"), ArtifactPath) && !ArtifactPath.IsEmpty())
					{
						IFileManager::Get().Delete(*ArtifactPath, false, true);
					}
				}
			}
		}
	}

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
