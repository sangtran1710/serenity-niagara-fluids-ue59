#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeGeometryArtifactConsumer.h"
#include "VFXForgeGeometryTruthVerifier.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeManifestIR.h"
#include "VFXForgeMeshIntegrityVerifier.h"
#include "VFXForgeRenderVerifier.h"
#include "VFXForgeTransformOracle.h"
#include "VFXForgeVATArtifactConsumer.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace VFXForgeGateETest
{
bool ComputeFileSha256(const FString& Path, FString& OutHex)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path)) return false;
	return FVFXForgeManifestIR::ComputeBytesSha256(Bytes, OutHex);
}

/** Captures a 3D debris kit / multi-piece spin composition on live D3D12 (used for Row 4 of Contact Sheet). */
bool CaptureMultiMeshDebrisSceneD3D12(
	const TArray<UStaticMesh*>& Meshes,
	const TArray<FTransform>& Transforms,
	UMaterialInterface* ExteriorMat,
	UMaterialInterface* InteriorMat,
	const FVector& CamLoc,
	const FVector& LookAt,
	float FovDeg,
	int32 TileSize,
	TArray<FLinearColor>& OutPixels)
{
	FString RHIName, Adapter;
	if (Meshes.IsEmpty() || !ExteriorMat || !InteriorMat || !FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		return false;
	}
	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	if (!World) return false;

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, TileSize, TileSize, RTF_RGBA32f, FLinearColor(0.03f, 0.035f, 0.05f, 1.0f), false));
	if (!RT.IsValid()) return false;

	for (int32 i = 0; i < Meshes.Num() && i < Transforms.Num(); ++i)
	{
		if (!Meshes[i]) continue;
		FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(Meshes[i]);
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(World);
		Comp->SetStaticMesh(Meshes[i]);
		const int32 NumSlots = Meshes[i]->GetStaticMaterials().Num();
		for (int32 s = 0; s < NumSlots; ++s)
		{
			const FString SlotName = Meshes[i]->GetStaticMaterials()[s].MaterialSlotName.ToString();
			UMaterialInterface* SlotMat = SlotName.Contains(TEXT("Interior"), ESearchCase::IgnoreCase) ? InteriorMat : ExteriorMat;
			Comp->SetMaterial(s, SlotMat);
		}
		Comp->SetCastShadow(false);
		Preview.AddComponent(Comp, Transforms[i]);
	}

	USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(World);
	Cap->TextureTarget = RT.Get();
	Cap->ProjectionType = ECameraProjectionMode::Perspective;
	Cap->FOVAngle = FovDeg;
	Cap->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetBloom(false);
	Cap->ShowFlags.SetEyeAdaptation(false);
	Cap->ShowFlags.SetTemporalAA(false);
	Cap->ShowFlags.SetAntiAliasing(false);
	Preview.AddComponent(Cap, FTransform((LookAt - CamLoc).Rotation(), CamLoc));

	World->SendAllEndOfFrameUpdates();
	Cap->CaptureScene();
	FlushRenderingCommands();

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	if (!Res) return false;
	OutPixels.Reset();
	return Res->ReadLinearColorPixels(OutPixels) && OutPixels.Num() == TileSize * TileSize;
}
} // namespace VFXForgeGateETest

// ============================================================================
// Gate E Phase 1 Test 1: All 11 Mandatory Negative Controls (Exact Error Codes!)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeGateENegativeControlsTest,
	"VFXForge.HoudiniPillar3.Phase1All11NegativeControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeGateENegativeControlsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping Gate E Phase 1 Negative Controls under RHI='%s'."), *RHIName));
		return true;
	}

	const FString H01Dir = TEXT("D:/03_TechArt/houdini_h22_mcp/projects/golden_pillar3_phase1/H01_RigidVAT_AsymmetricGlass");
	const FString H01Manifest = H01Dir / TEXT("vfx_asset.manifest.json");
	const FString H01PosExr = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_pos.exr");
	const FString H01RotExr = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_rot.exr");
	const FString H01GtJson = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_houdini_ground_truth.json");

	// Consume H01 cleanly first so we have live UStaticMesh + MI_H01_RigidVAT_AsymmetricGlass to test negative controls against!
	TSharedRef<FJsonObject> ConsumeIn = MakeShared<FJsonObject>();
	ConsumeIn->SetStringField(TEXT("manifest_path"), H01Manifest);
	ConsumeIn->SetStringField(TEXT("target_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/H01_RigidVAT_AsymmetricGlass"));
	ConsumeIn->SetStringField(TEXT("master_material_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/MasterMaterials"));
	ConsumeIn->SetBoolField(TEXT("save_assets"), true);
	ConsumeIn->SetBoolField(TEXT("reuse_existing"), true);
	TSharedPtr<FJsonObject> ConsumeOut;
	if (!TestTrue(TEXT("Consume H01 manifest baseline succeeds"), FVFXForgeManifestConsumer::ConsumeManifest(ConsumeIn, ConsumeOut)))
	{
		return false;
	}

	const FString H01MeshPath = ConsumeOut->GetObjectField(TEXT("imported_meshes"))->GetObjectField(TEXT("h01_glass_vat_mesh"))->GetStringField(TEXT("asset_path"));
	const FString H01MIPath = ConsumeOut->GetStringField(TEXT("material_instance_path"));
	UStaticMesh* H01Mesh = LoadObject<UStaticMesh>(nullptr, *H01MeshPath);
	UMaterialInstanceConstant* H01MI = LoadObject<UMaterialInstanceConstant>(nullptr, *H01MIPath);
	if (!TestNotNull(TEXT("H01 UStaticMesh loaded"), H01Mesh) || !TestNotNull(TEXT("H01 MI loaded"), H01MI))
	{
		return false;
	}

	// ---- NC1: Double 100x unit scale / missing Y-Z swap -> COORDINATE_CONVERSION_MISMATCH ----
	{
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC1] Double 10000x unit scale fails closed"),
			FVFXForgeTransformOracle::VerifyBasisConversionMath(10000.0, true, Res));
		TestEqual(TEXT("[NC1] error_code == COORDINATE_CONVERSION_MISMATCH"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("COORDINATE_CONVERSION_MISMATCH")));
	}

	// ---- NC2: bUseFullPrecisionUVs = false on VAT mesh -> VAT_UV_ADDRESS_PRECISION_LOSS ----
	{
		UStaticMesh* CloneMesh = DuplicateObject<UStaticMesh>(H01Mesh, GetTransientPackage(), TEXT("SM_NC2_LowPrecUV"));
		TStrongObjectPtr<UStaticMesh> Guard(CloneMesh);
		CloneMesh->GetSourceModel(0).BuildSettings.bUseFullPrecisionUVs = false;
		CloneMesh->Build(false);
		FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(CloneMesh);
		FVFXGeometryMeshIR Spec;
		Spec.Id = TEXT("nc2"); Spec.Role = TEXT("vat_carrier_mesh"); Spec.bFullPrecisionUVs = true; Spec.MinUVChannels = 4; Spec.bNanite = false;
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC2] Low-precision FP16 UVs fail closed"),
			FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(CloneMesh, Spec, Res));
		TestEqual(TEXT("[NC2] error_code == VAT_UV_ADDRESS_PRECISION_LOSS"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_UV_ADDRESS_PRECISION_LOSS")));
	}

	// ---- NC3: bGenerateLightmapUVs = true overwriting VAT lookup channel -> VAT_LOOKUP_ATTRIBUTE_CORRUPTED ----
	{
		UStaticMesh* CloneMesh = DuplicateObject<UStaticMesh>(H01Mesh, GetTransientPackage(), TEXT("SM_NC3_LightmapOverwrite"));
		TStrongObjectPtr<UStaticMesh> Guard(CloneMesh);
		CloneMesh->GetSourceModel(0).BuildSettings.bGenerateLightmapUVs = true;
		FVFXGeometryMeshIR Spec;
		Spec.Id = TEXT("nc3"); Spec.Role = TEXT("vat_carrier_mesh"); Spec.bFullPrecisionUVs = true; Spec.bGenerateLightmapUVs = false; Spec.bNanite = false;
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC3] bGenerateLightmapUVs=true fails closed"),
			FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(CloneMesh, Spec, Res));
		TestEqual(TEXT("[NC3] error_code == VAT_LOOKUP_ATTRIBUTE_CORRUPTED"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_LOOKUP_ATTRIBUTE_CORRUPTED")));
	}

	// ---- NC4: Swapped piece IDs between Houdini truth and decoded piece set -> RBD_PIECE_ID_MISMATCH ----
	{
		FVFXRigidVATTruthOptions Opts;
		Opts.bInjectPieceIdSwap = true;
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC4] Swapped piece IDs fail closed"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATCpuVsHoudiniTruth(H01Mesh, H01PosExr, H01RotExr, H01GtJson, Opts, Res));
		TestEqual(TEXT("[NC4] error_code == RBD_PIECE_ID_MISMATCH"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("RBD_PIECE_ID_MISMATCH")));
	}

	// ---- NC5: Shifted piece pivot (+5 cm) -> VAT_PIVOT_RECONSTRUCTION_ERROR ----
	{
		FVFXRigidVATTruthOptions Opts;
		Opts.InjectedPivotOffsetCm = FVector3d(5.0, 0.0, 0.0);
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC5] Shifted +5cm piece pivot fails closed"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATCpuVsHoudiniTruth(H01Mesh, H01PosExr, H01RotExr, H01GtJson, Opts, Res));
		TestEqual(TEXT("[NC5] error_code == VAT_PIVOT_RECONSTRUCTION_ERROR"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_PIVOT_RECONSTRUCTION_ERROR")));
	}

	// ---- NC6: Tampered runtime_function_sha256 -> VAT_DECODER_ABI_MISMATCH ----
	{
		FVFXVATExtIR BadVatIR;
		BadVatIR.RuntimeFunctionPath = TEXT("/SideFX_Labs/Materials/MaterialFunctions/Houdini_VAT_RigidBodyDynamics.Houdini_VAT_RigidBodyDynamics");
		BadVatIR.RuntimeFunctionSha256 = TEXT("000000000000000000000000000000000000000000000000000000000000dead");
		UMaterialFunction* DummyFn = nullptr;
		FString ActSha, ErrCode, ErrMsg;
		TestFalse(TEXT("[NC6] Tampered SideFX_Labs runtime SHA-256 fails closed"),
			FVFXForgeVATArtifactConsumer::VerifyDecoderABI(BadVatIR, DummyFn, ActSha, ErrCode, ErrMsg));
		TestEqual(TEXT("[NC6] error_code == VAT_DECODER_ABI_MISMATCH"), ErrCode, FString(TEXT("VAT_DECODER_ABI_MISMATCH")));
	}

	// ---- NC7: Mutated sidefx_embedded StaticMesh bounds -> VAT_EMBEDDED_METADATA_CORRUPTED ----
	{
		UStaticMesh* CloneMesh = DuplicateObject<UStaticMesh>(H01Mesh, GetTransientPackage(), TEXT("SM_NC7_MutatedBounds"));
		TStrongObjectPtr<UStaticMesh> Guard(CloneMesh);
		const FBoxSphereBounds OrigB = CloneMesh->GetBounds();
		CloneMesh->SetPositiveBoundsExtension(FVector(50.0, 50.0, 50.0));
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC7] Mutated embedded VAT bounds fail closed"),
			FVFXForgeMeshIntegrityVerifier::VerifyEmbeddedVATBoundsImmutable(CloneMesh, OrigB.Origin, OrigB.BoxExtent, 1e-2, Res));
		TestEqual(TEXT("[NC7] error_code == VAT_EMBEDDED_METADATA_CORRUPTED"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_EMBEDDED_METADATA_CORRUPTED")));
	}

	// ---- NC8: NaniteSettings.bEnabled = true on Rigid VAT mesh -> VAT_UNSUPPORTED_RENDER_PATH ----
	{
		UStaticMesh* CloneMesh = DuplicateObject<UStaticMesh>(H01Mesh, GetTransientPackage(), TEXT("SM_NC8_NaniteOn"));
		TStrongObjectPtr<UStaticMesh> Guard(CloneMesh);
		{
			FMeshNaniteSettings NaniteCfg = CloneMesh->GetNaniteSettings();
			NaniteCfg.bEnabled = true;
			CloneMesh->SetNaniteSettings(NaniteCfg);
		}
		FVFXGeometryMeshIR Spec;
		Spec.Id = TEXT("nc8"); Spec.Role = TEXT("vat_carrier_mesh"); Spec.bNanite = false;
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC8] Nanite=ON on Rigid VAT fails closed"),
			FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(CloneMesh, Spec, Res));
		TestEqual(TEXT("[NC8] error_code == VAT_UNSUPPORTED_RENDER_PATH"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_UNSUPPORTED_RENDER_PATH")));
	}

	// ---- NC9: Basic Short-Path Slerp on 270 deg/frame shard at subframe f+0.5 -> VAT_SUBFRAME_ROTATION_ERROR ----
	{
		FVFXRigidVATTruthOptions Opts;
		Opts.bUseAngularVelocitySlerp = false; // Basic Short-Path Slerp -> 180 deg flip on 270 deg/frame shard!
		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("[NC9] Basic Short-Path Slerp fails closed on 270 deg/frame fast spinner"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATCpuVsHoudiniTruth(H01Mesh, H01PosExr, H01RotExr, H01GtJson, Opts, Res));
		TestEqual(TEXT("[NC9] error_code == VAT_SUBFRAME_ROTATION_ERROR"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("VAT_SUBFRAME_ROTATION_ERROR")));
		AddInfo(FString::Printf(TEXT("[NC9_PROOF] Basic Short-Path Slerp worst_subframe_rot_deg=%.2f deg"),
			Res->GetNumberField(TEXT("oracle_b_worst_subframe_rot_deg"))));
	}

	// ---- NC10: Swapped vat_position and vat_rotation EXR textures -> VAT_ARTIFACT_ROLE_MISMATCH ----
	{
		TSharedPtr<FJsonObject> RoleRep;
		FString ErrCode, ErrMsg;
		TestFalse(TEXT("[NC10] Swapped _pos and _rot EXRs fail closed"),
			FVFXForgeVATArtifactConsumer::VerifyVATRoleDistributions(H01RotExr, H01PosExr, RoleRep, ErrCode, ErrMsg));
		TestEqual(TEXT("[NC10] error_code == VAT_ARTIFACT_ROLE_MISMATCH"), ErrCode, FString(TEXT("VAT_ARTIFACT_ROLE_MISMATCH")));
	}

	// ---- NC11: Artificially shrunken component bounds causing animated outer shards to vanish -> ANIMATED_GEOMETRY_CULLED ----
	{
		// At Frame 24, outer shard piece_id=4 is at (147.3, 91.8, 95.5) cm while rest origin (0, 0, 65) is behind & 148 cm left of camera!
		// With BoundsScale=0.001, the shrunken origin box is completely outside the frustum -> Unreal culls the entire component!
		TArray<FLinearColor> PosVis, NormVis, HeatVis;
		TSharedPtr<FJsonObject> Res;
		const FVector OuterCam(148.0, 15.0, 96.0);
		const FVector OuterTarget(148.0, 92.0, 96.0);
		TestFalse(TEXT("[NC11] Shrunken component bounds (0.001) cull animated outer shards"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
				H01Mesh, H01MI, H01GtJson, 24.0f, FTransform::Identity, OuterCam, OuterTarget, 40.0f, 128, 0.001f,
				PosVis, NormVis, HeatVis, Res));
		TestEqual(TEXT("[NC11] error_code == ANIMATED_GEOMETRY_CULLED"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("ANIMATED_GEOMETRY_CULLED")));
	}

	return true;
}

// ============================================================================
// Gate E Phase 1 Test 2: Live Houdini 22 -> UE 5.8.3 D3D12 Three-Way Truth (H00, H01, H04A) + 4x4 Sheet!
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeGateEGoldenPillar3D3D12Test,
	"VFXForge.HoudiniPillar3.Phase1GoldenFixturesH00H01H04ALiveD3D12",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeGateEGoldenPillar3D3D12Test::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping Gate E Pillar #3 Live D3D12 Suite under RHI='%s'."), *RHIName));
		return true;
	}

	const FString RootDir = TEXT("D:/03_TechArt/houdini_h22_mcp/projects/golden_pillar3_phase1");
	const FString ReportDir = TEXT("D:/03_TechArt/houdini_h22_mcp/reports/golden_pillar3_phase1");
	IFileManager::Get().MakeDirectory(*ReportDir, true);

	constexpr int32 TileSize = 256;
	TArray<TArray<FLinearColor>> SheetTiles; // 4 rows x 4 cols = 16 tiles (1024x1024)
	SheetTiles.SetNum(16);
	TArray<bool> RowPassed = { false, false, false, false };

	TSharedRef<FJsonObject> Receipt = MakeShared<FJsonObject>();
	Receipt->SetStringField(TEXT("rhi_name"), RHIName);
	Receipt->SetStringField(TEXT("adapter_name"), Adapter);
	Receipt->SetStringField(TEXT("generated_at_utc"), FDateTime::UtcNow().ToIso8601());

	// =========================================================================
	// ROW 1: H00_GoldenAxisProbe (Transform Oracle + Front/Oblique/Top/Yaw+90)
	// =========================================================================
	bool bH00Ok = true;
	{
		const FString H00Manifest = RootDir / TEXT("H00_GoldenAxisProbe/vfx_asset.manifest.json");
		const FString H00GtJson = RootDir / TEXT("H00_GoldenAxisProbe/H00_GoldenAxisProbe_ground_truth.json");
		FString PreSha, PostSha;
		VFXForgeGateETest::ComputeFileSha256(H00Manifest, PreSha);

		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("manifest_path"), H00Manifest);
		In->SetStringField(TEXT("target_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/H00_GoldenAxisProbe"));
		In->SetStringField(TEXT("master_material_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/MasterMaterials"));
		In->SetBoolField(TEXT("save_assets"), true);
		In->SetBoolField(TEXT("reuse_existing"), true);
		TSharedPtr<FJsonObject> Out;
		bH00Ok &= TestTrue(TEXT("[H00] ConsumeManifest succeeds"), FVFXForgeManifestConsumer::ConsumeManifest(In, Out));
		VFXForgeGateETest::ComputeFileSha256(H00Manifest, PostSha);
		bH00Ok &= TestEqual(TEXT("[H00] Producer manifest immutable"), PreSha, PostSha);

		UStaticMesh* H00Mesh = nullptr;
		if (Out.IsValid() && Out->HasTypedField<EJson::Object>(TEXT("imported_meshes")))
		{
			const FString MPath = Out->GetObjectField(TEXT("imported_meshes"))->GetObjectField(TEXT("h00_axis_probe_mesh"))->GetStringField(TEXT("asset_path"));
			H00Mesh = LoadObject<UStaticMesh>(nullptr, *MPath);
		}
		TSharedPtr<FJsonObject> MathRes, ProbeRes;
		bH00Ok &= TestTrue(TEXT("[H00] TransformOracle basis math passes"),
			FVFXForgeTransformOracle::VerifyBasisConversionMath(100.0, true, MathRes));
		bH00Ok &= TestTrue(TEXT("[H00] TransformOracle H00_GoldenAxisProbe mesh passes (<= 0.5 cm)"),
			FVFXForgeTransformOracle::VerifyAxisProbeMesh(H00Mesh, H00GtJson, 0.5, ProbeRes));

		TStrongObjectPtr<UMaterialInterface> ProbeMat(FVFXForgeGeometryTruthVerifier::CreatePreviewShadedMaterial(FLinearColor::White, true, false));
		TMap<FName, float> EmptyScalars;
		if (H00Mesh && ProbeMat.IsValid())
		{
			const FVector Center(0.0, 0.0, 30.0);
			// Col 0: Front, Col 1: Oblique, Col 2: Top, Col 3: Rotated Actor +90 deg Yaw!
			FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H00Mesh, ProbeMat.Get(), EmptyScalars, FTransform::Identity, FVector(0.0, -240.0, 40.0), Center, 48.0f, TileSize, SheetTiles[0]);
			FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H00Mesh, ProbeMat.Get(), EmptyScalars, FTransform::Identity, FVector(165.0, -185.0, 125.0), Center, 48.0f, TileSize, SheetTiles[1]);
			FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H00Mesh, ProbeMat.Get(), EmptyScalars, FTransform::Identity, FVector(0.0, -5.0, 260.0), Center, 48.0f, TileSize, SheetTiles[2]);
			FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H00Mesh, ProbeMat.Get(), EmptyScalars, FTransform(FRotator(0.0f, 90.0f, 0.0f)), FVector(165.0, -185.0, 125.0), Center, 48.0f, TileSize, SheetTiles[3]);
		}

		RowPassed[0] = bH00Ok;
		TSharedRef<FJsonObject> H00Rec = MakeShared<FJsonObject>();
		H00Rec->SetBoolField(TEXT("passed"), bH00Ok);
		H00Rec->SetBoolField(TEXT("producer_manifest_immutable"), PreSha == PostSha);
		if (ProbeRes.IsValid()) H00Rec->SetObjectField(TEXT("transform_oracle"), ProbeRes.ToSharedRef());
		if (Out.IsValid()) H00Rec->SetObjectField(TEXT("consume_receipt"), Out.ToSharedRef());
		Receipt->SetObjectField(TEXT("H00_GoldenAxisProbe"), H00Rec);
	}

	// =========================================================================
	// ROW 2 & ROW 3: H01_RigidVAT_AsymmetricGlass (Three-Way Truth + Multi-Instance + Frustum Edge!)
	// =========================================================================
	bool bH01ShadedOk = true;
	bool bH01TruthOk = true;
	{
		const FString H01Dir = RootDir / TEXT("H01_RigidVAT_AsymmetricGlass");
		const FString H01Manifest = H01Dir / TEXT("vfx_asset.manifest.json");
		const FString H01PosExr = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_pos.exr");
		const FString H01RotExr = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_rot.exr");
		const FString H01GtJson = H01Dir / TEXT("H01_RigidVAT_AsymmetricGlass_houdini_ground_truth.json");
		FString PreSha, PostSha;
		VFXForgeGateETest::ComputeFileSha256(H01Manifest, PreSha);

		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("manifest_path"), H01Manifest);
		In->SetStringField(TEXT("target_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/H01_RigidVAT_AsymmetricGlass"));
		In->SetStringField(TEXT("master_material_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/MasterMaterials"));
		In->SetBoolField(TEXT("save_assets"), true);
		In->SetBoolField(TEXT("reuse_existing"), true);
		TSharedPtr<FJsonObject> Out;
		bH01ShadedOk &= TestTrue(TEXT("[H01] ConsumeManifest succeeds"), FVFXForgeManifestConsumer::ConsumeManifest(In, Out));
		VFXForgeGateETest::ComputeFileSha256(H01Manifest, PostSha);
		bH01ShadedOk &= TestEqual(TEXT("[H01] Producer manifest immutable"), PreSha, PostSha);

		UStaticMesh* H01Mesh = LoadObject<UStaticMesh>(nullptr, *Out->GetObjectField(TEXT("imported_meshes"))->GetObjectField(TEXT("h01_glass_vat_mesh"))->GetStringField(TEXT("asset_path")));
		UMaterialInstanceConstant* H01MI = LoadObject<UMaterialInstanceConstant>(nullptr, *Out->GetStringField(TEXT("material_instance_path")));
		bH01ShadedOk &= TestNotNull(TEXT("[H01] StaticMesh loaded"), H01Mesh);
		bH01ShadedOk &= TestNotNull(TEXT("[H01] MaterialInstance loaded"), H01MI);

		// 1. CPU Independent VAT 3.0 Decoder vs Houdini Ground Truth (Integer 1..24 + Subframes 5.25/5.50/5.75 incl. 270 deg/frame shard!)
		FVFXRigidVATTruthOptions CpuOpts;
		CpuOpts.bUseAngularVelocitySlerp = true;
		TSharedPtr<FJsonObject> CpuRes;
		bH01TruthOk &= TestTrue(TEXT("[H01] CPU Independent VAT 3.0 Decoder matches Houdini Truth (Oracles A/B/C/D)"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATCpuVsHoudiniTruth(H01Mesh, H01PosExr, H01RotExr, H01GtJson, CpuOpts, CpuRes));
		if (CpuRes.IsValid())
		{
			AddInfo(FString::Printf(TEXT("[H01_CPU_TRUTH] P95_vert=%.4f cm, P95_piv=%.4f cm, P95_rot=%.4f deg, worst_subframe=%.4f deg, screen_P95=%.4f px"),
				CpuRes->GetNumberField(TEXT("oracle_a_vertex_p95_cm")),
				CpuRes->GetNumberField(TEXT("oracle_b_pivot_p95_cm")),
				CpuRes->GetNumberField(TEXT("oracle_b_rotation_p95_deg")),
				CpuRes->GetNumberField(TEXT("oracle_b_worst_subframe_rot_deg")),
				CpuRes->GetNumberField(TEXT("oracle_d_screen_error_p95_px"))));
		}

		// 2. Live D3D12 Shaded Playback Captures (Row 2: Frame 1, Subframe 5.50, Frame 14, Multi-Instance Phase A+B & Yaw=90!)
		const FVector VatCam(0.0, -250.0, 95.0);
		const FVector VatTarget(10.0, 35.0, 85.0);
		TMap<FName, float> S_F1 = { { TEXT("Display Frame"), 1.0f }, { TEXT("DiagnosticMode"), 0.0f } };
		TMap<FName, float> S_F55 = { { TEXT("Display Frame"), 5.5f }, { TEXT("DiagnosticMode"), 0.0f } };
		TMap<FName, float> S_F14 = { { TEXT("Display Frame"), 14.0f }, { TEXT("DiagnosticMode"), 0.0f } };
		TMap<FName, float> S_F24 = { { TEXT("Display Frame"), 24.0f }, { TEXT("DiagnosticMode"), 0.0f } };
		TMap<FName, float> S_MultiA = { { TEXT("Display Frame"), 4.0f }, { TEXT("DiagnosticMode"), 0.0f } };
		TMap<FName, float> S_MultiB = { { TEXT("Display Frame"), 14.5f }, { TEXT("DiagnosticMode"), 0.0f } };

		FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H01Mesh, H01MI, S_F1, FTransform::Identity, VatCam, VatTarget, 50.0f, TileSize, SheetTiles[4]);
		FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H01Mesh, H01MI, S_F55, FTransform::Identity, VatCam, VatTarget, 50.0f, TileSize, SheetTiles[5]);
		FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H01Mesh, H01MI, S_F14, FTransform::Identity, VatCam, VatTarget, 50.0f, TileSize, SheetTiles[6]);
		// Multi-Instance: Instance A at X=-85 (Frame 4.0, Yaw=0) & Instance B at X=+85 (Frame 14.5, Yaw=90 deg)!
		const FTransform InstA(FRotator::ZeroRotator, FVector(-85.0, 0.0, 0.0));
		const FTransform InstB(FRotator(0.0f, 90.0f, 0.0f), FVector(85.0, 0.0, 0.0));
		FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(
			H01Mesh, H01MI, S_MultiA, InstA, FVector(0.0, -340.0, 105.0), FVector(0.0, 20.0, 80.0), 54.0f, TileSize, SheetTiles[7],
			1.0f, H01Mesh, H01MI, &S_MultiB, &InstB);

		// 3. Live D3D12 GPU Post-WPO WorldPosition & WorldNormal Truth vs Houdini Ground Truth!
		//    Verify on BOTH Frame 12 (integer), Subframe 5.50 (270 deg/frame fast spinner!), AND Yaw=90 deg rotated actor!
		TSharedPtr<FJsonObject> GpuF12Res, GpuF55Res, GpuYaw90Res, GpuFrustumRes;
		TArray<FLinearColor> TmpPos, TmpNorm, TmpHeat;
		bH01TruthOk &= TestTrue(TEXT("[H01] Live D3D12 Post-WPO WorldPos & Normal match Houdini Truth at Frame 12"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
				H01Mesh, H01MI, H01GtJson, 12.0f, FTransform::Identity, VatCam, VatTarget, 50.0f, TileSize, 1.0f,
				SheetTiles[8], SheetTiles[9], SheetTiles[10], GpuF12Res));
		bH01TruthOk &= TestTrue(TEXT("[H01] Live D3D12 Post-WPO matches Houdini Truth at Subframe 5.50 (270 deg/frame spinner!)"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
				H01Mesh, H01MI, H01GtJson, 5.5f, FTransform::Identity, VatCam, VatTarget, 50.0f, 128, 1.0f,
				TmpPos, TmpNorm, TmpHeat, GpuF55Res));
		bH01TruthOk &= TestTrue(TEXT("[H01] Live D3D12 Post-WPO matches Houdini Truth under Actor Yaw=90 deg"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
				H01Mesh, H01MI, H01GtJson, 12.0f, FTransform(FRotator(0.0f, 90.0f, 0.0f)), FVector(250.0, 0.0, 95.0), FVector(-35.0, 10.0, 85.0), 50.0f, 128, 1.0f,
				TmpPos, TmpNorm, TmpHeat, GpuYaw90Res));

		// Frustum-Edge Outer Shard View (Row 3 Col 3): Frame 24 outer shard piece_id=4 at (147.3, 91.8, 95.5) remains visible & unculled at BoundsScale=1.0!
		const FVector OuterCam(148.0, 15.0, 96.0);
		const FVector OuterTarget(148.0, 92.0, 96.0);
		bH01TruthOk &= TestTrue(TEXT("[H01] Frustum-edge outer shards unculled with embedded VAT bounds"),
			FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
				H01Mesh, H01MI, H01GtJson, 24.0f, FTransform::Identity, OuterCam, OuterTarget, 40.0f, 128, 1.0f,
				TmpPos, TmpNorm, TmpHeat, GpuFrustumRes));
		FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(H01Mesh, H01MI, S_F24, FTransform::Identity, OuterCam, OuterTarget, 40.0f, TileSize, SheetTiles[11]);

		if (GpuF12Res.IsValid())
		{
			AddInfo(FString::Printf(TEXT("[H01_GPU_F12] fg_px=%d surf_P95=%.4f cm norm_P95=%.2f deg"),
				static_cast<int32>(GpuF12Res->GetNumberField(TEXT("foreground_pixels"))),
				GpuF12Res->GetNumberField(TEXT("gpu_vs_houdini_surface_p95_cm")),
				GpuF12Res->GetNumberField(TEXT("gpu_vs_houdini_normal_p95_deg"))));
		}

		RowPassed[1] = bH01ShadedOk && bH01TruthOk;
		RowPassed[2] = bH01TruthOk;

		TSharedRef<FJsonObject> H01Rec = MakeShared<FJsonObject>();
		H01Rec->SetBoolField(TEXT("passed"), bH01ShadedOk && bH01TruthOk);
		H01Rec->SetBoolField(TEXT("producer_manifest_immutable"), PreSha == PostSha);
		if (Out.IsValid()) H01Rec->SetObjectField(TEXT("consume_receipt"), Out.ToSharedRef());
		if (CpuRes.IsValid()) H01Rec->SetObjectField(TEXT("cpu_decoder_truth"), CpuRes.ToSharedRef());
		if (GpuF12Res.IsValid()) H01Rec->SetObjectField(TEXT("gpu_post_wpo_f12"), GpuF12Res.ToSharedRef());
		if (GpuF55Res.IsValid()) H01Rec->SetObjectField(TEXT("gpu_post_wpo_subframe_5_50"), GpuF55Res.ToSharedRef());
		if (GpuYaw90Res.IsValid()) H01Rec->SetObjectField(TEXT("gpu_post_wpo_yaw90"), GpuYaw90Res.ToSharedRef());
		if (GpuFrustumRes.IsValid()) H01Rec->SetObjectField(TEXT("gpu_frustum_edge_f14"), GpuFrustumRes.ToSharedRef());
		Receipt->SetObjectField(TEXT("H01_RigidVAT_AsymmetricGlass"), H01Rec);
	}

	// =========================================================================
	// ROW 4: H04A_StaticFracturedDebris (4 Centered-Pivot Variants + Exterior/Interior + Niagara MeshRenderer!)
	// =========================================================================
	bool bH04AOk = true;
	{
		const FString H04AManifest = RootDir / TEXT("H04A_StaticFracturedDebris/vfx_asset.manifest.json");
		FString PreSha, PostSha;
		VFXForgeGateETest::ComputeFileSha256(H04AManifest, PreSha);

		TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
		In->SetStringField(TEXT("manifest_path"), H04AManifest);
		In->SetStringField(TEXT("target_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/H04A_StaticFracturedDebris"));
		In->SetStringField(TEXT("master_material_folder"), TEXT("/Game/VFXForge/HoudiniPillar3/MasterMaterials"));
		In->SetBoolField(TEXT("save_assets"), true);
		In->SetBoolField(TEXT("reuse_existing"), true);
		TSharedPtr<FJsonObject> Out;
		bH04AOk &= TestTrue(TEXT("[H04A] ConsumeManifest succeeds for 4 debris variants"), FVFXForgeManifestConsumer::ConsumeManifest(In, Out));
		VFXForgeGateETest::ComputeFileSha256(H04AManifest, PostSha);
		bH04AOk &= TestEqual(TEXT("[H04A] Producer manifest immutable"), PreSha, PostSha);

		TArray<UStaticMesh*> DebrisMeshes;
		const TSharedPtr<FJsonObject> ImportedMeshes = Out->GetObjectField(TEXT("imported_meshes"));
		for (int32 i = 1; i <= 4; ++i)
		{
			const FString Key = FString::Printf(TEXT("debris_shard_0%d"), i);
			UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *ImportedMeshes->GetObjectField(Key)->GetStringField(TEXT("asset_path")));
			bH04AOk &= TestNotNull(FString::Printf(TEXT("[H04A] Loaded %s"), *Key), M);
			if (M)
			{
				bH04AOk &= TestTrue(FString::Printf(TEXT("[H04A] %s has >= 2 material slots (Exterior+Interior)"), *Key), M->GetStaticMaterials().Num() >= 2);
				DebrisMeshes.Add(M);
			}
		}

		// Programmatically configure a real UNiagaraMeshRendererProperties binding all 4 imported debris variants!
		TStrongObjectPtr<UNiagaraMeshRendererProperties> MeshRenderer(NewObject<UNiagaraMeshRendererProperties>(GetTransientPackage()));
		if (MeshRenderer.IsValid() && DebrisMeshes.Num() == 4)
		{
			MeshRenderer->Meshes.Reset();
			for (UStaticMesh* M : DebrisMeshes)
			{
				FNiagaraMeshRendererMeshProperties Entry;
				Entry.Mesh = M;
				MeshRenderer->Meshes.Add(Entry);
			}
			bH04AOk &= TestEqual(TEXT("[H04A] UNiagaraMeshRendererProperties binds all 4 debris variants"), MeshRenderer->Meshes.Num(), 4);
		}

		// Live D3D12 Row 4 Captures: Col 0 = Variants 01&02 (Exterior obsidian + Interior glowing chiseled fracture + UV0 checker),
		// Col 1 = Variants 03&04, Col 2 = Multi-Piece Random Orientation Burst t=0.2s, Col 3 = Multi-Piece Local-Pivot Spin t=0.5s!
		TStrongObjectPtr<UMaterialInterface> ExtMat(FVFXForgeGeometryTruthVerifier::CreatePreviewShadedMaterial(FLinearColor(0.14f, 0.17f, 0.24f, 1.0f), false, true));
		TStrongObjectPtr<UMaterialInterface> IntMat(FVFXForgeGeometryTruthVerifier::CreatePreviewShadedMaterial(FLinearColor(1.15f, 0.52f, 0.14f, 1.0f), false, false));
		if (DebrisMeshes.Num() == 4 && ExtMat.IsValid() && IntMat.IsValid())
		{
			VFXForgeGateETest::CaptureMultiMeshDebrisSceneD3D12(
				{ DebrisMeshes[0], DebrisMeshes[1] },
				{ FTransform(FRotator(15, 25, 0), FVector(-24, 0, 0)), FTransform(FRotator(25, -35, 10), FVector(24, 0, 0)) },
				ExtMat.Get(), IntMat.Get(), FVector(0, -92, 42), FVector(0, 0, 0), 45.0f, TileSize, SheetTiles[12]);

			VFXForgeGateETest::CaptureMultiMeshDebrisSceneD3D12(
				{ DebrisMeshes[2], DebrisMeshes[3] },
				{ FTransform(FRotator(20, 40, -10), FVector(-25, 0, 0)), FTransform(FRotator(18, -25, 12), FVector(25, 0, 0)) },
				ExtMat.Get(), IntMat.Get(), FVector(0, -96, 44), FVector(0, 0, 0), 45.0f, TileSize, SheetTiles[13]);

			// Multi-piece burst t=0.2s vs t=0.5s spinning strictly around local centroids (zero world-origin orbit!)
			TArray<UStaticMesh*> BurstMeshes = { DebrisMeshes[0], DebrisMeshes[1], DebrisMeshes[2], DebrisMeshes[3], DebrisMeshes[0], DebrisMeshes[2] };
			TArray<FTransform> T02 = {
				FTransform(FRotator(20, 30, 15), FVector(-35, 0, 18)),
				FTransform(FRotator(-15, 75, 25), FVector(32, -8, 22)),
				FTransform(FRotator(40, -50, 10), FVector(-14, 12, -20)),
				FTransform(FRotator(-25, 110, -20), FVector(22, 10, -18)),
				FTransform(FRotator(10, 160, 35), FVector(0, -14, 34)),
				FTransform(FRotator(-35, -120, 18), FVector(-2, 16, -2)),
			};
			TArray<FTransform> T05 = {
				FTransform(FRotator(110, 165, 85), FVector(-48, 4, 24)),
				FTransform(FRotator(75, 210, 115), FVector(44, -12, 28)),
				FTransform(FRotator(160, 45, 95), FVector(-22, 18, -28)),
				FTransform(FRotator(65, 250, 70), FVector(34, 15, -26)),
				FTransform(FRotator(135, 290, 140), FVector(2, -20, 44)),
				FTransform(FRotator(80, 15, 120), FVector(-4, 22, -6)),
			};
			VFXForgeGateETest::CaptureMultiMeshDebrisSceneD3D12(
				BurstMeshes, T02, ExtMat.Get(), IntMat.Get(), FVector(0, -155, 38), FVector(0, 0, 4), 48.0f, TileSize, SheetTiles[14]);
			VFXForgeGateETest::CaptureMultiMeshDebrisSceneD3D12(
				BurstMeshes, T05, ExtMat.Get(), IntMat.Get(), FVector(0, -185, 42), FVector(0, 0, 4), 48.0f, TileSize, SheetTiles[15]);
		}

		RowPassed[3] = bH04AOk;
		TSharedRef<FJsonObject> H04ARec = MakeShared<FJsonObject>();
		H04ARec->SetBoolField(TEXT("passed"), bH04AOk);
		H04ARec->SetBoolField(TEXT("producer_manifest_immutable"), PreSha == PostSha);
		H04ARec->SetNumberField(TEXT("niagara_mesh_renderer_variants_bound"), DebrisMeshes.Num());
		if (Out.IsValid()) H04ARec->SetObjectField(TEXT("consume_receipt"), Out.ToSharedRef());
		Receipt->SetObjectField(TEXT("H04A_StaticFracturedDebris"), H04ARec);
	}

	const bool bAllPassed = RowPassed[0] && RowPassed[1] && RowPassed[2] && RowPassed[3];
	const FString SheetPath = ReportDir / TEXT("UE58_D3D12_Houdini_Pillar3_Phase1_Sheet.png");
	const bool bSheetSaved = FVFXForgeRenderVerifier::SaveContactSheetFromLinearTiles(SheetPath, SheetTiles, RowPassed, 4, 4, TileSize);

	Receipt->SetBoolField(TEXT("success"), bAllPassed && bSheetSaved);
	Receipt->SetStringField(TEXT("evidence_level"), (bAllPassed && bSheetSaved) ? TEXT("L4_LIVE_D3D12_PILLAR3_PHASE1_VERIFIED") : TEXT("L4_PILLAR3_PHASE1_FAILED"));
	Receipt->SetStringField(TEXT("render_truth_sheet_path"), SheetPath);
	Receipt->SetBoolField(TEXT("sheet_saved"), bSheetSaved);

	FString JsonText;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
	FJsonSerializer::Serialize(Receipt, Writer);
	Writer->Close();
	const FString ReceiptPath = ReportDir / TEXT("houdini_d3d12_pillar3_phase1_receipt.json");
	FFileHelper::SaveStringToFile(JsonText, *ReceiptPath);

	TestTrue(TEXT("Gate E Phase 1 Live D3D12 Contact Sheet saved"), bSheetSaved);
	TestTrue(TEXT("All Gate E Phase 1 Golden Fixtures (H00, H01 Three-Way Truth, H04A) PASSED"), bAllPassed);
	return bAllPassed && bSheetSaved;
}

#endif // WITH_DEV_AUTOMATION_TESTS
