#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeManifestIR.h"
#include "VFXForgeNiagaraLookdevCapture.h"
#include "VFXForgeNiagaraPureHlsl.h"
#include "VFXForgeNiagaraSystemAssembler.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataInterfaceSpline.h"
#include "NiagaraDataInterfaceVectorField.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "VectorField/VectorFieldStatic.h"

namespace VFXForgeV13BoostTest
{
bool WriteSyntheticRgbaPng(const FString& FilePath, int32 Width, int32 Height)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid())
	{
		return false;
	}
	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Width * Height * 4);
	for (int32 Y = 0; Y < Height; ++Y)
	{
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 Idx = (Y * Width + X) * 4;
			Pixels[Idx + 0] = 32;
			Pixels[Idx + 1] = 140;
			Pixels[Idx + 2] = 250;
			Pixels[Idx + 3] = 210;
		}
	}
	if (!Wrapper->SetRaw(Pixels.GetData(), Pixels.Num(), Width, Height, ERGBFormat::BGRA, 8))
	{
		return false;
	}
	const TArray64<uint8>& PngBytes = Wrapper->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(PngBytes.GetData(), static_cast<int32>(PngBytes.Num())), *FilePath);
}

bool WriteJsonToDisk(const FString& FilePath, const TSharedRef<FJsonObject>& Obj)
{
	FString Out;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Obj, Writer);
	Writer->Close();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FFileHelper::SaveStringToFile(Out, *FilePath);
}

void CleanupTransientAssetPath(const FString& ObjectOrPkgPath)
{
	if (ObjectOrPkgPath.IsEmpty())
	{
		return;
	}
	if (UObject* Obj = FindObject<UObject>(nullptr, *ObjectOrPkgPath))
	{
		Obj->ClearFlags(RF_Public | RF_Standalone);
		if (UPackage* Pkg = Obj->GetOutermost())
		{
			Pkg->SetDirtyFlag(false);
			Pkg->ClearFlags(RF_Public | RF_Standalone);
		}
	}
}
} // namespace VFXForgeV13BoostTest

// =============================================================================
// 1. PureHlsl 30 Math Intrinsics + Filtered describe_toolset
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeV13PureHlslAndFilteredToolsetTest,
	"VFXForge.V13Boost.PureHlslIntrinsicsAndFilteredToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeV13PureHlslAndFilteredToolsetTest::RunTest(const FString& Parameters)
{
	// A. PureHlsl 30 intrinsics positive check
	const TMap<FString, int32> Inputs = {
		{ TEXT("Pos"), 3 },
		{ TEXT("Vel"), 3 },
		{ TEXT("Normal"), 3 },
		{ TEXT("Age"), 1 },
		{ TEXT("Dt"), 1 }
	};
	const TMap<FString, int32> Outputs = {
		{ TEXT("OutVel"), 3 },
		{ TEXT("OutEnergy"), 1 }
	};
	const FString ValidHlsl =
		TEXT("float phase = atan2(Pos.y, Pos.x) + sin(Age) * cos(Age);\n")
		TEXT("float damp = exp(-2.5f * Dt) * saturate(smoothstep(0.0f, 0.5f, Age));\n")
		TEXT("float3 dir = normalize(cross(Pos, Normal) + float3(0.0f, 0.0f, 0.001f));\n")
		TEXT("float3 refl = reflect(Vel, normalize(Normal));\n")
		TEXT("float spd = clamp(length(Vel), 0.1f, 100.0f) * rsqrt(dot(Pos, Pos) + 1.0f);\n")
		TEXT("float shaped = pow(abs(frac(phase) + 0.1f), 1.5f) + tanh(sign(Age) * step(0.1f, Age));\n")
		TEXT("float grid = floor(shaped) + ceil(fmod(Age, 1.0f)) + min(0.5f, max(0.1f, log2(1.5f)));\n")
		TEXT("OutVel = lerp(refl, dir * spd, damp);\n")
		TEXT("OutEnergy = distance(Pos, OutVel) * grid;\n");

	TestTrue(TEXT("30 pure HLSL math intrinsics accepted"), VFXForgeNiagaraPureHlsl::Check(ValidHlsl, Inputs, Outputs));

	// Negative controls: unknown user function Helper(...) and invalid intrinsic arity must still fail closed!
	TestFalse(
		TEXT("Unknown user function Helper(...) rejected"),
		VFXForgeNiagaraPureHlsl::Check(TEXT("OutVel = Helper(Pos); OutEnergy = 1.0f;"), Inputs, Outputs));
	TestFalse(
		TEXT("Wrong arity dot(Pos) rejected"),
		VFXForgeNiagaraPureHlsl::Check(TEXT("OutVel = Pos; OutEnergy = dot(Pos);"), Inputs, Outputs));
	TestFalse(
		TEXT("3D cross on float2 rejected"),
		VFXForgeNiagaraPureHlsl::Check(TEXT("OutVel = cross(Pos.xy, Vel.xy); OutEnergy = 1.0f;"), Inputs, Outputs));

	// B. Filtered describe_toolset check
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset NiagaraToolset;
	NiagaraToolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Unfiltered = Registry.DescribeToolset(TEXT("Niagara"));
	TestTrue(TEXT("Unfiltered DescribeToolset succeeded"), Unfiltered->GetBoolField(TEXT("success")));
	const int32 TotalTools = static_cast<int32>(Unfiltered->GetNumberField(TEXT("total_tools_in_toolset")));
	TestTrue(TEXT("Niagara toolset has >= 70 tools"), TotalTools >= 70);
	TestEqual(TEXT("Unfiltered matched_tool_count equals total"), static_cast<int32>(Unfiltered->GetNumberField(TEXT("matched_tool_count"))), TotalTools);

	const TSharedRef<FJsonObject> FilteredSimStage = Registry.DescribeToolset(TEXT("Niagara"), TEXT("simulation_stage"));
	TestTrue(TEXT("Filtered DescribeToolset succeeded"), FilteredSimStage->GetBoolField(TEXT("success")));
	const int32 MatchedSimStage = static_cast<int32>(FilteredSimStage->GetNumberField(TEXT("matched_tool_count")));
	TestTrue(TEXT("simulation_stage filter narrows 70+ tools to small focused subset"), MatchedSimStage >= 2 && MatchedSimStage <= 12);

	const TSharedRef<FJsonObject> FilteredAssembler = Registry.DescribeToolset(TEXT("Niagara"), TEXT("assemble_system_from_spec"));
	TestEqual(TEXT("assemble_system_from_spec exact match count == 1"), static_cast<int32>(FilteredAssembler->GetNumberField(TEXT("matched_tool_count"))), 1);

	return true;
}

// =============================================================================
// 2. Single-Compile Declarative Multi-Emitter Niagara System Assembler (CPU + GPU + Stateless)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeV13SingleCompileSystemAssemblerTest,
	"VFXForge.V13Boost.SingleCompileNiagaraSystemAssembler",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeV13SingleCompileSystemAssemblerTest::RunTest(const FString& Parameters)
{
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString SysPkgPath = FString::Printf(TEXT("/Game/VFXForge/Tests/V13Asm_%s/NS_DeclarativeTriad"), *Unique);

	TSharedRef<FJsonObject> Spec = MakeShared<FJsonObject>();
	Spec->SetStringField(TEXT("asset_path"), SysPkgPath);
	Spec->SetBoolField(TEXT("save_asset"), false);

	// System-level fixed bounds
	{
		TSharedRef<FJsonObject> SysBounds = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> MinArr = { MakeShared<FJsonValueNumber>(-500.0), MakeShared<FJsonValueNumber>(-500.0), MakeShared<FJsonValueNumber>(-500.0) };
		TArray<TSharedPtr<FJsonValue>> MaxArr = { MakeShared<FJsonValueNumber>(500.0), MakeShared<FJsonValueNumber>(500.0), MakeShared<FJsonValueNumber>(500.0) };
		SysBounds->SetArrayField(TEXT("min"), MinArr);
		SysBounds->SetArrayField(TEXT("max"), MaxArr);
		Spec->SetObjectField(TEXT("fixed_bounds"), SysBounds);
	}

	// User parameters (Float + Color + Spline DI)
	{
		TArray<TSharedPtr<FJsonValue>> UserParams;
		{
			TSharedRef<FJsonObject> P1 = MakeShared<FJsonObject>();
			P1->SetStringField(TEXT("param_name"), TEXT("BurstGain"));
			P1->SetStringField(TEXT("param_type"), TEXT("float"));
			P1->SetNumberField(TEXT("default_value"), 2.5);
			UserParams.Add(MakeShared<FJsonValueObject>(P1));
		}
		{
			TSharedRef<FJsonObject> P2 = MakeShared<FJsonObject>();
			P2->SetStringField(TEXT("param_name"), TEXT("User.GuideSpline"));
			P2->SetStringField(TEXT("param_type"), TEXT("Spline"));
			UserParams.Add(MakeShared<FJsonValueObject>(P2));
		}
		Spec->SetArrayField(TEXT("user_parameters"), UserParams);
	}

	// 3 Emitters: Standard CPU + Standard GPU Compute + Lightweight Stateless
	{
		TArray<TSharedPtr<FJsonValue>> Emitters;

		// 1) Standard CPU emitter with curve input on ScaleColor
		{
			TSharedRef<FJsonObject> EmCpu = MakeShared<FJsonObject>();
			EmCpu->SetStringField(TEXT("emitter_name"), TEXT("CoreCpuFlame"));
			EmCpu->SetStringField(TEXT("kind"), TEXT("standard"));
			EmCpu->SetStringField(TEXT("sim_target"), TEXT("CPUSim"));
			EmCpu->SetBoolField(TEXT("local_space"), false);
			EmCpu->SetBoolField(TEXT("determinism"), true);
			EmCpu->SetNumberField(TEXT("random_seed"), 101);
			Emitters.Add(MakeShared<FJsonValueObject>(EmCpu));
		}

		// 2) Standard GPU Compute emitter inheriting system fixed_bounds
		{
			TSharedRef<FJsonObject> EmGpu = MakeShared<FJsonObject>();
			EmGpu->SetStringField(TEXT("emitter_name"), TEXT("GpuEmberPlume"));
			EmGpu->SetStringField(TEXT("kind"), TEXT("standard"));
			EmGpu->SetStringField(TEXT("sim_target"), TEXT("GPUComputeSim"));
			EmGpu->SetBoolField(TEXT("local_space"), false);
			EmGpu->SetBoolField(TEXT("determinism"), true);
			EmGpu->SetNumberField(TEXT("random_seed"), 202);
			Emitters.Add(MakeShared<FJsonValueObject>(EmGpu));
		}

		// 3) Stateless emitter
		{
			TSharedRef<FJsonObject> EmLite = MakeShared<FJsonObject>();
			EmLite->SetStringField(TEXT("emitter_name"), TEXT("AmbientDustLite"));
			EmLite->SetStringField(TEXT("kind"), TEXT("stateless"));
			Emitters.Add(MakeShared<FJsonValueObject>(EmLite));
		}

		Spec->SetArrayField(TEXT("emitters"), Emitters);
	}

	TSharedPtr<FJsonObject> OutRes;
	const bool bOk = FVFXForgeNiagaraSystemAssembler::AssembleSystemFromSpec(Spec, OutRes);
	if (!TestTrue(TEXT("AssembleSystemFromSpec 3-emitter triad succeeded"), bOk) || !OutRes.IsValid())
	{
		if (OutRes.IsValid())
		{
			AddError(FString::Printf(TEXT("Assembler error: %s — %s"),
				*OutRes->GetStringField(TEXT("error_code")),
				*OutRes->GetStringField(TEXT("error_message"))));
		}
		VFXForgeV13BoostTest::CleanupTransientAssetPath(SysPkgPath + TEXT(".NS_DeclarativeTriad"));
		return false;
	}

	const FString CreatedAssetPath = OutRes->GetStringField(TEXT("asset_path"));
	TestEqual(TEXT("Assembled emitter_count == 3"), static_cast<int32>(OutRes->GetNumberField(TEXT("emitter_count"))), 3);
	TestEqual(TEXT("Single-compile invariant (compile_request_count == 1)"), static_cast<int32>(OutRes->GetNumberField(TEXT("compile_request_count"))), 1);
	TestTrue(TEXT("Elapsed assembly time < 6000 ms"), OutRes->GetNumberField(TEXT("elapsed_ms")) < 6000.0);

	UNiagaraSystem* AssembledSys = LoadObject<UNiagaraSystem>(nullptr, *CreatedAssetPath);
	TestNotNull(TEXT("Loaded assembled UNiagaraSystem"), AssembledSys);

	if (AssembledSys && FApp::CanEverRender())
	{
		TSharedRef<FJsonObject> CapReq = MakeShared<FJsonObject>();
		CapReq->SetStringField(TEXT("asset_path"), CreatedAssetPath);
		CapReq->SetNumberField(TEXT("warmup_ticks"), 8);
		CapReq->SetNumberField(TEXT("capture_frames"), 2);
		CapReq->SetNumberField(TEXT("resolution_x"), 256);
		CapReq->SetNumberField(TEXT("resolution_y"), 256);
		CapReq->SetBoolField(TEXT("export_pngs"), false);

		TSharedPtr<FJsonObject> CapRes;
		const bool bCapOk = FVFXForgeNiagaraLookdevCapture::DeterministicCapture(CapReq, CapRes);
		TestTrue(TEXT("Live D3D12 DeterministicCapture on assembled 3-emitter system succeeded"), bCapOk);
		if (CapRes.IsValid())
		{
			TestTrue(TEXT("All render assets resident on assembled system"), CapRes->GetBoolField(TEXT("all_assets_fully_resident")));
		}
	}

	VFXForgeV13BoostTest::CleanupTransientAssetPath(CreatedAssetPath);
	return true;
}

// =============================================================================
// 3. Rectangular 8x4 Flipbook 2D MipSafeUVInset + Playable Spline & VectorField NS_ Auto-Assembly
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeV13RectangularFlipbookAndPlayableCarriersTest,
	"VFXForge.V13Boost.RectangularFlipbookInsetAndPlayableManifests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeV13RectangularFlipbookAndPlayableCarriersTest::RunTest(const FString& Parameters)
{
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString ScratchDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgeTests") / (TEXT("V13Manifest_") + Unique));
	IFileManager::Get().MakeDirectory(*ScratchDir, true);

	// ---- Part A: Rectangular 8x4 Flipbook with 2D cell_uv_inset_xy = [0.015625, 0.0078125] ----
	const FString BeautyPng = ScratchDir / TEXT("rect_8x4_beauty.png");
	TestTrue(TEXT("Wrote synthetic 256x256 PNG for 8x4 rectangular cell test"), VFXForgeV13BoostTest::WriteSyntheticRgbaPng(BeautyPng, 256, 256));

	TSharedRef<FJsonObject> GatesObj = MakeShared<FJsonObject>();
	GatesObj->SetBoolField(TEXT("all_gates_passed"), true);

	{
		TSharedRef<FJsonObject> FbManifest = MakeShared<FJsonObject>();
		FbManifest->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.6"));
		FbManifest->SetObjectField(TEXT("quality_gates"), GatesObj);

		TSharedRef<FJsonObject> Core = MakeShared<FJsonObject>();
		Core->SetStringField(TEXT("asset_name"), TEXT("RectColumn8x4"));
		Core->SetStringField(TEXT("carrier"), TEXT("flipbook"));
		Core->SetStringField(TEXT("source_tool"), TEXT("illugen"));
		FbManifest->SetObjectField(TEXT("core"), Core);

		TSharedRef<FJsonObject> FbExt = MakeShared<FJsonObject>();
		FbExt->SetStringField(TEXT("version"), TEXT("1.0"));
		FbExt->SetBoolField(TEXT("required"), true);
		FbExt->SetNumberField(TEXT("cols"), 8);
		FbExt->SetNumberField(TEXT("rows"), 4);
		FbExt->SetNumberField(TEXT("valid_frames"), 32);
		FbExt->SetStringField(TEXT("material_family"), TEXT("MF_Fire_EmissiveOnly"));
		TSharedRef<FJsonObject> InsetObj = MakeShared<FJsonObject>();
		InsetObj->SetNumberField(TEXT("cell_uv_inset"), 0.015625);
		TArray<TSharedPtr<FJsonValue>> InsetXY = { MakeShared<FJsonValueNumber>(0.015625), MakeShared<FJsonValueNumber>(0.0078125) };
		InsetObj->SetArrayField(TEXT("cell_uv_inset_xy"), InsetXY);
		FbExt->SetObjectField(TEXT("mip_safe_inset"), InsetObj);

		TSharedRef<FJsonObject> ExtMap = MakeShared<FJsonObject>();
		ExtMap->SetObjectField(TEXT("flipbook_ext"), FbExt);
		FbManifest->SetObjectField(TEXT("extensions"), ExtMap);

		TSharedRef<FJsonObject> Pass0 = MakeShared<FJsonObject>();
		Pass0->SetStringField(TEXT("role"), TEXT("beauty"));
		Pass0->SetStringField(TEXT("pass_name"), TEXT("Beauty"));
		Pass0->SetStringField(TEXT("path"), BeautyPng);
		Pass0->SetStringField(TEXT("unreal_compression"), TEXT("TC_BC7"));
		Pass0->SetBoolField(TEXT("srgb"), true);
		Pass0->SetBoolField(TEXT("import_to_unreal"), true);
		TArray<TSharedPtr<FJsonValue>> Passes = { MakeShared<FJsonValueObject>(Pass0) };
		FbManifest->SetArrayField(TEXT("passes"), Passes);

		const FString FbManifestPath = ScratchDir / TEXT("rect_8x4_manifest.json");
		TestTrue(TEXT("Wrote rectangular 8x4 manifest"), VFXForgeV13BoostTest::WriteJsonToDisk(FbManifestPath, FbManifest));

		const FString TargetFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/V13Rect_%s"), *Unique);
		const FString MasterFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/V13Masters_%s"), *Unique);
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), FbManifestPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder);
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		const bool bFbOk = FVFXForgeManifestConsumer::ConsumeManifest(Req, Res);
		TestTrue(TEXT("ConsumeManifest 8x4 rectangular flipbook succeeded"), bFbOk);
		if (bFbOk && Res.IsValid())
		{
			TestEqual(TEXT("subuv_cols == 8"), static_cast<int32>(Res->GetNumberField(TEXT("subuv_cols"))), 8);
			TestEqual(TEXT("subuv_rows == 4"), static_cast<int32>(Res->GetNumberField(TEXT("subuv_rows"))), 4);
			TestEqual(TEXT("valid_frames == 32"), static_cast<int32>(Res->GetNumberField(TEXT("valid_frames"))), 32);

			const FString MIPath = Res->GetStringField(TEXT("material_instance_path"));
			UMaterialInstanceConstant* MI = LoadObject<UMaterialInstanceConstant>(nullptr, *MIPath);
			TestNotNull(TEXT("Loaded rectangular flipbook UMaterialInstanceConstant"), MI);
			if (MI)
			{
				const float ActualInsetU = UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(MI, TEXT("MipSafeUVInset"));
				const float ActualAspectV = UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(MI, TEXT("MipSafeUVInsetAspectV"));
				TestTrue(TEXT("MipSafeUVInset == 0.015625"), FMath::IsNearlyEqual(ActualInsetU, 0.015625f, 1e-5f));
				TestTrue(TEXT("MipSafeUVInsetAspectV == 0.5 (0.0078125 / 0.015625)"), FMath::IsNearlyEqual(ActualAspectV, 0.5f, 1e-4f));
			}

			VFXForgeV13BoostTest::CleanupTransientAssetPath(MIPath);
			VFXForgeV13BoostTest::CleanupTransientAssetPath(Res->GetStringField(TEXT("niagara_system_path")));
			VFXForgeV13BoostTest::CleanupTransientAssetPath(Res->GetStringField(TEXT("master_material_path")));
		}
	}

	// ---- Part B: spline_ext -> Playable NS_<AssetName> with User.GuideSpline ----
	{
		TSharedRef<FJsonObject> SpManifest = MakeShared<FJsonObject>();
		SpManifest->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.6"));
		SpManifest->SetObjectField(TEXT("quality_gates"), GatesObj);

		TSharedRef<FJsonObject> Core = MakeShared<FJsonObject>();
		Core->SetStringField(TEXT("asset_name"), TEXT("ArcSpiralV13"));
		Core->SetStringField(TEXT("carrier"), TEXT("spline"));
		Core->SetStringField(TEXT("source_tool"), TEXT("houdini"));
		SpManifest->SetObjectField(TEXT("core"), Core);

		TSharedRef<FJsonObject> Curve0 = MakeShared<FJsonObject>();
		Curve0->SetStringField(TEXT("name"), TEXT("spiral_0"));
		Curve0->SetBoolField(TEXT("closed"), false);
		Curve0->SetNumberField(TEXT("control_point_count"), 3);
		Curve0->SetNumberField(TEXT("total_arc_length_cm"), 240.0);
		TArray<TSharedPtr<FJsonValue>> Pts;
		for (int32 i = 0; i < 3; ++i)
		{
			TArray<TSharedPtr<FJsonValue>> Pt = {
				MakeShared<FJsonValueNumber>(i * 50.0),
				MakeShared<FJsonValueNumber>(0.0),
				MakeShared<FJsonValueNumber>(i * 40.0)
			};
			Pts.Add(MakeShared<FJsonValueArray>(Pt));
		}
		Curve0->SetArrayField(TEXT("control_points_ue_cm"), Pts);

		TSharedRef<FJsonObject> SpExt = MakeShared<FJsonObject>();
		SpExt->SetStringField(TEXT("version"), TEXT("1.0"));
		SpExt->SetBoolField(TEXT("required"), true);
		SpExt->SetStringField(TEXT("parameterization"), TEXT("arc_length"));
		SpExt->SetStringField(TEXT("orientation_frame"), TEXT("parallel_transport"));
		TArray<TSharedPtr<FJsonValue>> Curves = { MakeShared<FJsonValueObject>(Curve0) };
		SpExt->SetArrayField(TEXT("curves"), Curves);

		TSharedRef<FJsonObject> ExtMap = MakeShared<FJsonObject>();
		ExtMap->SetObjectField(TEXT("spline_ext"), SpExt);
		SpManifest->SetObjectField(TEXT("extensions"), ExtMap);

		const FString SpManifestPath = ScratchDir / TEXT("spline_v13_manifest.json");
		TestTrue(TEXT("Wrote spline_ext v1.6 manifest"), VFXForgeV13BoostTest::WriteJsonToDisk(SpManifestPath, SpManifest));

		const FString SpFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/V13Spline_%s"), *Unique);
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), SpManifestPath);
		Req->SetStringField(TEXT("target_folder"), SpFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		const bool bSpOk = FVFXForgeManifestConsumer::ConsumeManifest(Req, Res);
		TestTrue(TEXT("ConsumeManifest spline_ext auto-assembled NS_"), bSpOk);
		if (bSpOk && Res.IsValid())
		{
			TestTrue(TEXT("spline_ext niagara_assembled == true"), Res->GetBoolField(TEXT("niagara_assembled")));
			const FString NSPath = Res->GetStringField(TEXT("niagara_system_path"));
			UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *NSPath);
			TestNotNull(TEXT("Loaded spline UNiagaraSystem"), NS);
			VFXForgeV13BoostTest::CleanupTransientAssetPath(NSPath);
		}
	}

	// ---- Part C: vector_field_ext (.fga) -> Playable NS_<AssetName> with User.VelocityField bound to UVectorFieldStatic ----
	{
		const FString FgaPath = ScratchDir / TEXT("vel_2x2x2.fga");
		const FString FgaText =
			TEXT("2, 2, 2,\n")
			TEXT("-100.0, -100.0, -100.0,\n")
			TEXT("100.0, 100.0, 100.0,\n")
			TEXT("15.0, -20.0, 35.0,\n")
			TEXT("-15.0, 20.0, 35.0,\n")
			TEXT("25.0, 10.0, 40.0,\n")
			TEXT("-25.0, -10.0, 40.0,\n")
			TEXT("12.0, -18.0, 50.0,\n")
			TEXT("-12.0, 18.0, 50.0,\n")
			TEXT("22.0, 8.0, 55.0,\n")
			TEXT("-22.0, -8.0, 55.0,\n");
		TestTrue(TEXT("Wrote synthetic 2x2x2 .fga file"), FFileHelper::SaveStringToFile(FgaText, *FgaPath));

		TSharedRef<FJsonObject> VfManifest = MakeShared<FJsonObject>();
		VfManifest->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.6"));
		VfManifest->SetObjectField(TEXT("quality_gates"), GatesObj);

		TSharedRef<FJsonObject> Core = MakeShared<FJsonObject>();
		Core->SetStringField(TEXT("asset_name"), TEXT("SignedSwirlVF"));
		Core->SetStringField(TEXT("carrier"), TEXT("vector_field"));
		Core->SetStringField(TEXT("source_tool"), TEXT("houdini"));
		VfManifest->SetObjectField(TEXT("core"), Core);

		TSharedRef<FJsonObject> VfExt = MakeShared<FJsonObject>();
		VfExt->SetStringField(TEXT("version"), TEXT("1.0"));
		VfExt->SetBoolField(TEXT("required"), true);
		VfExt->SetStringField(TEXT("format"), TEXT("fga"));
		VfExt->SetStringField(TEXT("path"), FgaPath);
		VfExt->SetStringField(TEXT("field_semantics"), TEXT("velocity_cm_s"));
		TArray<TSharedPtr<FJsonValue>> Dims = { MakeShared<FJsonValueNumber>(2), MakeShared<FJsonValueNumber>(2), MakeShared<FJsonValueNumber>(2) };
		TArray<TSharedPtr<FJsonValue>> BMin = { MakeShared<FJsonValueNumber>(-100.0), MakeShared<FJsonValueNumber>(-100.0), MakeShared<FJsonValueNumber>(-100.0) };
		TArray<TSharedPtr<FJsonValue>> BMax = { MakeShared<FJsonValueNumber>(100.0), MakeShared<FJsonValueNumber>(100.0), MakeShared<FJsonValueNumber>(100.0) };
		VfExt->SetArrayField(TEXT("dimensions_xyz"), Dims);
		VfExt->SetArrayField(TEXT("bounds_min_ue_cm"), BMin);
		VfExt->SetArrayField(TEXT("bounds_max_ue_cm"), BMax);

		TSharedRef<FJsonObject> ExtMap = MakeShared<FJsonObject>();
		ExtMap->SetObjectField(TEXT("vector_field_ext"), VfExt);
		VfManifest->SetObjectField(TEXT("extensions"), ExtMap);

		const FString VfManifestPath = ScratchDir / TEXT("vf_v13_manifest.json");
		TestTrue(TEXT("Wrote vector_field_ext v1.6 manifest"), VFXForgeV13BoostTest::WriteJsonToDisk(VfManifestPath, VfManifest));

		const FString VfFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/V13VF_%s"), *Unique);
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), VfManifestPath);
		Req->SetStringField(TEXT("target_folder"), VfFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		const bool bVfOk = FVFXForgeManifestConsumer::ConsumeManifest(Req, Res);
		TestTrue(TEXT("ConsumeManifest vector_field_ext auto-assembled NS_"), bVfOk);
		if (bVfOk && Res.IsValid())
		{
			TestTrue(TEXT("vector_field_ext niagara_assembled == true"), Res->GetBoolField(TEXT("niagara_assembled")));
			const FString VfPath = Res->GetStringField(TEXT("vector_field_path"));
			const FString NSPath = Res->GetStringField(TEXT("niagara_system_path"));
			UVectorFieldStatic* VF = LoadObject<UVectorFieldStatic>(nullptr, *VfPath);
			UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *NSPath);
			TestNotNull(TEXT("Loaded UVectorFieldStatic"), VF);
			TestNotNull(TEXT("Loaded vector-field UNiagaraSystem"), NS);
			if (NS && VF)
			{
				FNiagaraVariable VfVar(FNiagaraTypeDefinition(UNiagaraDataInterfaceVectorField::StaticClass()), TEXT("User.VelocityField"));
				UNiagaraDataInterfaceVectorField* VfDI = Cast<UNiagaraDataInterfaceVectorField>(NS->GetExposedParameters().GetDataInterface(VfVar));
				TestNotNull(TEXT("User.VelocityField DataInterface exists on NS"), VfDI);
				if (VfDI)
				{
					TestTrue(TEXT("User.VelocityField->Field points to imported UVectorFieldStatic"), VfDI->Field == VF);
				}
			}
			VFXForgeV13BoostTest::CleanupTransientAssetPath(NSPath);
			VFXForgeV13BoostTest::CleanupTransientAssetPath(VfPath);
		}
	}

	IFileManager::Get().DeleteDirectory(*ScratchDir, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
