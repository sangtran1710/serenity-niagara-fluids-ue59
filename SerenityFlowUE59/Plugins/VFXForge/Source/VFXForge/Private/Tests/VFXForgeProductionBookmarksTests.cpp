#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraHlslPhysicsLinter.h"
#include "VFXForgeNiagaraLookdevCapture.h"
#include "VFXForgeNiagaraRuntimeContracts.h"
#include "VFXForgeNiagaraSimCacheProbe.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "RHI.h"
#include "UObject/Package.h"

namespace VFXForgeProductionBookmarksTest
{
struct FBookmarkNiagaraFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemPath;
	bool bBatch1Ok = false;
	bool bBatch2Ok = false;
	FString BatchError;

	FBookmarkNiagaraFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
		const FString PkgName = FString::Printf(TEXT("/Game/VFXForge/Tests/Bookmarks_%s/NS_BookmarkProbe"), *Unique);
		Package = CreatePackage(*PkgName);
		if (!Package) return;
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(Package, TEXT("NS_BookmarkProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System) return;
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		SystemPath = System->GetPathName();

		UNiagaraEmitter* SrcA = NewObject<UNiagaraEmitter>(GetTransientPackage(), *FString::Printf(TEXT("NE_Base_%s"), *Unique), RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(SrcA, /*bAddDefaultModulesAndRenderers=*/true);
		const FGuid IdA = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *SrcA, SrcA->GetExposedVersion().VersionGuid, true);
		if (FNiagaraEmitterHandle* HA = System->GetEmitterHandles().FindByPredicate([&IdA](const FNiagaraEmitterHandle& H) { return H.GetId() == IdA; }))
		{
			HA->SetName(FName(TEXT("GroundBase")), *System);
		}

		// Add User.TintColor and User.SpawnGain via Two-Phase Batch (default emitter stack already has SpawnRate & Color)
		TArray<TSharedPtr<FJsonValue>> Ops1;
		{
			TSharedRef<FJsonObject> OpColor = MakeShared<FJsonObject>();
			OpColor->SetStringField(TEXT("op"), TEXT("add_user_parameter"));
			OpColor->SetStringField(TEXT("param_name"), TEXT("User.TintColor"));
			OpColor->SetStringField(TEXT("param_type"), TEXT("color"));
			TSharedRef<FJsonObject> DefCol = MakeShared<FJsonObject>();
			DefCol->SetNumberField(TEXT("r"), 0.8);
			DefCol->SetNumberField(TEXT("g"), 0.4);
			DefCol->SetNumberField(TEXT("b"), 0.1);
			DefCol->SetNumberField(TEXT("a"), 1.0);
			OpColor->SetObjectField(TEXT("value"), DefCol);
			Ops1.Add(MakeShared<FJsonValueObject>(OpColor));

			TSharedRef<FJsonObject> OpGain = MakeShared<FJsonObject>();
			OpGain->SetStringField(TEXT("op"), TEXT("add_user_parameter"));
			OpGain->SetStringField(TEXT("param_name"), TEXT("User.SpawnGain"));
			OpGain->SetStringField(TEXT("param_type"), TEXT("float"));
			OpGain->SetNumberField(TEXT("value"), 120.0);
			Ops1.Add(MakeShared<FJsonValueObject>(OpGain));
		}

		TSharedRef<FJsonObject> Batch1 = MakeShared<FJsonObject>();
		Batch1->SetStringField(TEXT("asset_path"), SystemPath);
		Batch1->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		Batch1->SetArrayField(TEXT("operations"), Ops1);
		Batch1->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res1;
		bBatch1Ok = FVFXForgeNiagaraBatchOperations::ApplyBatch(Batch1, Res1);
		if (!bBatch1Ok && Res1.IsValid())
		{
			Res1->TryGetStringField(TEXT("error_message"), BatchError);
		}

		// Link SpawnRate -> User.SpawnGain and ParticleUpdate Color -> User.TintColor + deterministic seed
		TArray<TSharedPtr<FJsonValue>> Ops2;
		{
			TSharedRef<FJsonObject> LinkSpawn = MakeShared<FJsonObject>();
			LinkSpawn->SetStringField(TEXT("op"), TEXT("set_module_input_source"));
			LinkSpawn->SetStringField(TEXT("emitter_name"), TEXT("GroundBase"));
			LinkSpawn->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
			LinkSpawn->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
			LinkSpawn->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
			TSharedRef<FJsonObject> Src = MakeShared<FJsonObject>();
			Src->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
			Src->SetStringField(TEXT("parameter_name"), TEXT("User.SpawnGain"));
			LinkSpawn->SetObjectField(TEXT("source"), Src);
			Ops2.Add(MakeShared<FJsonValueObject>(LinkSpawn));

			TSharedRef<FJsonObject> LinkColor = MakeShared<FJsonObject>();
			LinkColor->SetStringField(TEXT("op"), TEXT("set_module_input_source"));
			LinkColor->SetStringField(TEXT("emitter_name"), TEXT("GroundBase"));
			LinkColor->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			LinkColor->SetStringField(TEXT("module_name"), TEXT("Color"));
			LinkColor->SetStringField(TEXT("input_name"), TEXT("Module.Color"));
			TSharedRef<FJsonObject> ColSrc = MakeShared<FJsonObject>();
			ColSrc->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
			ColSrc->SetStringField(TEXT("parameter_name"), TEXT("User.TintColor"));
			LinkColor->SetObjectField(TEXT("source"), ColSrc);
			Ops2.Add(MakeShared<FJsonValueObject>(LinkColor));

			TSharedRef<FJsonObject> OpDet = MakeShared<FJsonObject>();
			OpDet->SetStringField(TEXT("op"), TEXT("set_emitter_randomness"));
			OpDet->SetStringField(TEXT("emitter_name"), TEXT("GroundBase"));
			OpDet->SetBoolField(TEXT("determinism"), true);
			OpDet->SetNumberField(TEXT("random_seed"), 77);
			Ops2.Add(MakeShared<FJsonValueObject>(OpDet));
		}

		TSharedRef<FJsonObject> Batch2 = MakeShared<FJsonObject>();
		Batch2->SetStringField(TEXT("asset_path"), SystemPath);
		Batch2->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		Batch2->SetArrayField(TEXT("operations"), Ops2);
		Batch2->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res2;
		bBatch2Ok = FVFXForgeNiagaraBatchOperations::ApplyBatch(Batch2, Res2);
		if (!bBatch2Ok && Res2.IsValid() && BatchError.IsEmpty())
		{
			Res2->TryGetStringField(TEXT("error_message"), BatchError);
		}

		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(true, false);
		Package->SetDirtyFlag(false);
	}

	~FBookmarkNiagaraFixture()
	{
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
	}
};
} // namespace VFXForgeProductionBookmarksTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBookmark2HlslPhysicsLinterTest,
	"VFXForge.ProductionBookmarks.HlslPhysicsLinter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBookmark2HlslPhysicsLinterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Register toolset and confirm all 5 new Bookmark MCP tools are registered in Niagara toolset
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Toolset;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> ToolsetDesc = Registry.DescribeToolset(TEXT("Niagara"));
	FString SerializedTools;
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (ToolsetDesc->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& V : *Tools)
		{
			if (V.IsValid() && V->AsObject().IsValid())
			{
				const FString TName = V->AsObject()->GetStringField(TEXT("name"));
				SerializedTools += TName + TEXT(",");
				if (TName == TEXT("niagara_deterministic_capture")
					|| TName == TEXT("niagara_parameter_sweep")
					|| TName == TEXT("lint_niagara_hlsl_physics")
					|| TName == TEXT("probe_niagara_simcache")
					|| TName == TEXT("verify_niagara_runtime_contracts"))
				{
					TestFalse(*FString::Printf(TEXT("%s does not require knowledge mutation gate"), *TName),
						V->AsObject()->GetBoolField(TEXT("requires_knowledge_gate")));
				}
			}
		}
	}
	TestTrue(TEXT("niagara_deterministic_capture registered"), SerializedTools.Contains(TEXT("niagara_deterministic_capture")));
	TestTrue(TEXT("niagara_parameter_sweep registered"), SerializedTools.Contains(TEXT("niagara_parameter_sweep")));
	TestTrue(TEXT("lint_niagara_hlsl_physics registered"), SerializedTools.Contains(TEXT("lint_niagara_hlsl_physics")));
	TestTrue(TEXT("probe_niagara_simcache registered"), SerializedTools.Contains(TEXT("probe_niagara_simcache")));
	TestTrue(TEXT("verify_niagara_runtime_contracts registered"), SerializedTools.Contains(TEXT("verify_niagara_runtime_contracts")));

	// 2. Broken HLSL + inline sign()/step() + doc drift + Folding Warp + Sub-Voxel Sigma + Unbalanced Flux MUST FAIL in < 3s
	{
		TSharedRef<FJsonObject> BadReq = MakeShared<FJsonObject>();
		BadReq->SetStringField(TEXT("hlsl_code"), TEXT(
			"// swirl_gain = 120.0\n"
			"float swirl_gain = 210.0;\n"
			"float h = frac(sin(dot(pos.xy, float2(12.9898, 78.233))) * 43758.5453);\n"
			"vel *= (1.0 - 0.15 * mask);\n"
			"vel.x += sign(pos.x) * 20.0 * DeltaTime;\n"
			"if (pos.x * vel.x > 0.0) { vel.x = 0.0; }\n"
			"vel += curl_vel * swirl_gain;\n"
			"vel.z += 25.0;\n"));
		BadReq->SetStringField(TEXT("simplex_kernel"), TEXT("ashima_0p6_mod289"));
		BadReq->SetNumberField(TEXT("voxel_size"), 4.0);
		BadReq->SetNumberField(TEXT("force_sigma"), 1.2); // < 0.5 * 4.0 = 2.0 -> sub-voxel spike!
		BadReq->SetNumberField(TEXT("domain_warp_amplitude"), 0.85);
		BadReq->SetNumberField(TEXT("domain_warp_frequency"), 1.5);
		BadReq->SetArrayField(TEXT("vertical_flux_samples"), {
			MakeShared<FJsonValueNumber>(-1.0),
			MakeShared<FJsonValueNumber>(-0.5),
			MakeShared<FJsonValueNumber>(0.0),
			MakeShared<FJsonValueNumber>(0.5),
			MakeShared<FJsonValueNumber>(1.0) // z0 = 0.50 > 0.45 -> triggers HLSL_PHYS_006b PBD Depth-Shear!
		});

		TSharedPtr<FJsonObject> BadRes;
		TestTrue(TEXT("LintPhysics executed on buggy HLSL"), FVFXForgeNiagaraHlslPhysicsLinter::LintPhysics(BadReq, BadRes) && BadRes.IsValid());
		TestFalse(TEXT("Buggy HLSL fails physics_lint_pass"), BadRes->GetBoolField(TEXT("physics_lint_pass")));
		TestTrue(TEXT("Lint executes in < 3 seconds"), BadRes->GetNumberField(TEXT("elapsed_seconds")) < 3.0);
		TestTrue(TEXT("Detected >= 6 hard physics errors (including 002b & 006b)"), BadRes->GetNumberField(TEXT("error_count")) >= 6.0);
		TestTrue(TEXT("Detected >= 2 warnings (including 005b & DOC_001)"), BadRes->GetNumberField(TEXT("warning_count")) >= 2.0);
	}

	// 3. Analytical dt-invariant + SystemAge startup ramp + tanh soft-clipped + injective warp + compact return flow (z0 ~ 0.37 <= 0.45) MUST PASS (0 errors, 0 warnings)
	{
		TSharedRef<FJsonObject> GoodReq = MakeShared<FJsonObject>();
		GoodReq->SetStringField(TEXT("hlsl_code"), TEXT(
			"// swirl_gain = 120.0\n"
			"float swirl_gain = 120.0;\n"
			"float startup_ramp = smoothstep(0.0, 0.75, SystemAge);\n"
			"float3 v_rot = curl_vel * (swirl_gain * startup_ramp);\n"
			"float spd = length(v_rot);\n"
			"float3 clipped = (spd > 1e-5) ? (v_rot * (120.0 * tanh(spd / 120.0) / spd)) : float3(0,0,0);\n"
			"vel = lerp(vel, clipped, 1.0 - exp(-4.0 * DeltaTime));\n"
			"float return_flow = 1.0 - 4.0 * pow(1.0 - norm_z, 3.0);\n"
			"vel.z += 15.0 * return_flow * DeltaTime;\n"));
		GoodReq->SetNumberField(TEXT("voxel_size"), 4.0);
		GoodReq->SetNumberField(TEXT("force_sigma"), 2.5);
		GoodReq->SetNumberField(TEXT("domain_warp_amplitude"), 0.04);
		GoodReq->SetNumberField(TEXT("domain_warp_frequency"), 1.0);
		GoodReq->SetNumberField(TEXT("curl_frequency"), 1.0);
		GoodReq->SetNumberField(TEXT("soft_clip_vmax"), 1.5);
		// 9 samples of w(u) = 1.0 - 3.0 * (1.0 - u)^2 over [0, 1] -> integral ~ 0.01 (< 0.08) and z0 ~ 0.4226 <= 0.45!
		TArray<TSharedPtr<FJsonValue>> CompactFlux;
		for (int32 i = 0; i <= 8; ++i)
		{
			const double u = static_cast<double>(i) / 8.0;
			CompactFlux.Add(MakeShared<FJsonValueNumber>(1.0 - 3.0 * FMath::Square(1.0 - u)));
		}
		GoodReq->SetArrayField(TEXT("vertical_flux_samples"), CompactFlux);

		TSharedPtr<FJsonObject> GoodRes;
		TestTrue(TEXT("LintPhysics executed on clean HLSL"), FVFXForgeNiagaraHlslPhysicsLinter::LintPhysics(GoodReq, GoodRes) && GoodRes.IsValid());
		TestTrue(TEXT("Clean dt-invariant HLSL passes physics_lint_pass"), GoodRes->GetBoolField(TEXT("physics_lint_pass")));
		TestEqual(TEXT("Clean HLSL has 0 errors"), static_cast<int32>(GoodRes->GetNumberField(TEXT("error_count"))), 0);
		TestEqual(TEXT("Clean HLSL has 0 warnings"), static_cast<int32>(GoodRes->GetNumberField(TEXT("warning_count"))), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBookmarks134LiveD3D12SmokeTest,
	"VFXForge.ProductionBookmarks.LiveLookdevSimCacheAndRuntimeContracts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBookmarks134LiveD3D12SmokeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeProductionBookmarksTest;

	FBookmarkNiagaraFixture Fixture;
	if (!TestNotNull(TEXT("Created transient Niagara System fixture"), Fixture.System))
	{
		return false;
	}
	if (!TestTrue(*FString::Printf(TEXT("Fixture Two-Phase Batch1+Batch2 succeeded (%s)"), *Fixture.BatchError), Fixture.bBatch1Ok && Fixture.bBatch2Ok))
	{
		return false;
	}

	// Bookmark 3: probe_niagara_simcache + Aperture Trap cross-check
	{
		TSharedRef<FJsonObject> ProbeReq = MakeShared<FJsonObject>();
		ProbeReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		ProbeReq->SetNumberField(TEXT("warmup_ticks"), 30);
		ProbeReq->SetNumberField(TEXT("dt"), 1.0 / 60.0);
		ProbeReq->SetArrayField(TEXT("autocorrelation_lags_seconds"), {
			MakeShared<FJsonValueNumber>(0.25),
			MakeShared<FJsonValueNumber>(0.50)
		});
		// Simulate cross-iteration Aperture Trap: physical speed rose vs previous 10 cm/s while optical flow stayed flat at 2 px/s
		ProbeReq->SetNumberField(TEXT("external_optical_flow_px_per_sec"), 2.0);
		ProbeReq->SetNumberField(TEXT("previous_simcache_speed_p50_cms"), 1.0);
		ProbeReq->SetNumberField(TEXT("previous_optical_flow_px_per_sec"), 2.0);

		TSharedPtr<FJsonObject> ProbeRes;
		TestTrue(TEXT("ProbeSimCache succeeded"), FVFXForgeNiagaraSimCacheProbe::ProbeSimCache(ProbeReq, ProbeRes) && ProbeRes.IsValid());
		if (ProbeRes.IsValid())
		{
			TestTrue(TEXT("SimCache captured > 0 alive particles"), ProbeRes->GetNumberField(TEXT("total_alive_particles")) > 0.0);
			TestTrue(TEXT("Package dirty state preserved"), ProbeRes->GetBoolField(TEXT("package_dirty_preserved")));
			const TSharedPtr<FJsonObject> ApObj = ProbeRes->GetObjectField(TEXT("aperture_trap_audit"));
			if (TestTrue(TEXT("aperture_trap_audit present"), ApObj.IsValid()))
			{
				TestTrue(TEXT("Aperture Trap warning triggered when physical speed exceeds optical flow"), ApObj->GetBoolField(TEXT("aperture_trap_warning")));
			}
			const TSharedPtr<FJsonObject> SeamContract = ProbeRes->GetObjectField(TEXT("seam_color_contract"));
			if (TestTrue(TEXT("seam_color_contract present"), SeamContract.IsValid()))
			{
				TestEqual(TEXT("Continuous single-medium threshold == 4.5"), SeamContract->GetNumberField(TEXT("continuous_single_medium_threshold")), 4.5);
				TestEqual(TEXT("Secondary splash/foam threshold == 10.0"), SeamContract->GetNumberField(TEXT("secondary_splash_foam_threshold")), 10.0);
				TestTrue(TEXT("Spawn UV lag compensation formula present"), SeamContract->GetStringField(TEXT("analytical_spawn_uv_lag_formula")).Contains(TEXT("tau_lag")));
			}
			const TSharedPtr<FJsonObject> HalfRoi = ProbeRes->GetObjectField(TEXT("directional_half_space_roi"));
			if (TestTrue(TEXT("directional_half_space_roi present"), HalfRoi.IsValid()))
			{
				TestTrue(TEXT("front_positive_half_space present"), HalfRoi->GetObjectField(TEXT("front_positive_half_space")).IsValid());
				TestTrue(TEXT("rear_negative_half_space present"), HalfRoi->GetObjectField(TEXT("rear_negative_half_space")).IsValid());
			}
			const TSharedPtr<FJsonObject> CamHier = ProbeRes->GetObjectField(TEXT("camera_hierarchy_and_overhang_audit"));
			if (TestTrue(TEXT("camera_hierarchy_and_overhang_audit present"), CamHier.IsValid()))
			{
				TestTrue(TEXT("top_down_projection present"), CamHier->GetObjectField(TEXT("top_down_projection")).IsValid());
				TestTrue(TEXT("primary_camera_projection present"), CamHier->GetObjectField(TEXT("primary_camera_projection")).IsValid());
				TestTrue(TEXT("multi_layer_overhang_ratio >= 0"), CamHier->GetNumberField(TEXT("multi_layer_overhang_ratio")) >= 0.0);
			}
		}
	}

	// Bookmark 4.1: verify_niagara_runtime_contracts (LiveSwap 0-Reset continuity + Pure-Black (0,0,0) zero-lift)
	{
		TSharedRef<FJsonObject> ContractReq = MakeShared<FJsonObject>();
		ContractReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		ContractReq->SetNumberField(TEXT("warmup_ticks"), 30);
		ContractReq->SetNumberField(TEXT("black_settle_ticks"), 30);
		ContractReq->SetStringField(TEXT("color_or_texture_parameter"), TEXT("User.TintColor"));
		TSharedRef<FJsonObject> LiveSwapMap = MakeShared<FJsonObject>();
		LiveSwapMap->SetNumberField(TEXT("User.SpawnGain"), 180.0);
		ContractReq->SetObjectField(TEXT("live_swap_parameters"), LiveSwapMap);

		TSharedPtr<FJsonObject> ContractRes;
		TestTrue(TEXT("VerifyRuntimeContracts succeeded"), FVFXForgeNiagaraRuntimeContracts::VerifyRuntimeContracts(ContractReq, ContractRes) && ContractRes.IsValid());
		if (ContractRes.IsValid())
		{
			TestTrue(TEXT("All runtime contracts PASS"), ContractRes->GetBoolField(TEXT("runtime_contracts_pass")));
			const TSharedPtr<FJsonObject> LiveObj = ContractRes->GetObjectField(TEXT("live_swap_zero_reset_contract"));
			if (TestTrue(TEXT("live_swap_zero_reset_contract present"), LiveObj.IsValid()))
			{
				TestTrue(TEXT("SystemAge remained monotonic across live User.* mutation (0 reset)"), LiveObj->GetBoolField(TEXT("system_age_monotonic_zero_reset")));
				TestTrue(TEXT("LiveSwap continuity ratio >= 0.92"), LiveObj->GetNumberField(TEXT("continuity_ratio")) >= 0.92);
				TestTrue(TEXT("LiveSwap contract PASS"), LiveObj->GetBoolField(TEXT("pass")));
			}
			const TSharedPtr<FJsonObject> BlackObj = ContractRes->GetObjectField(TEXT("pure_black_zero_lift_contract"));
			if (TestTrue(TEXT("pure_black_zero_lift_contract present"), BlackObj.IsValid()))
			{
				TestTrue(TEXT("Pure-black (0,0,0) zero-lift verified"), BlackObj->GetBoolField(TEXT("black_zero_lift_verified")));
				TestTrue(TEXT("White (1,1,1) active contrast verified"), BlackObj->GetBoolField(TEXT("white_contrast_verified")));
				TestTrue(TEXT("Pure-black contract PASS"), BlackObj->GetBoolField(TEXT("pass")));
			}
		}
	}

	// Bookmark 1: niagara_deterministic_capture & niagara_parameter_sweep (when hardware RHI is active)
	const bool bHasHardwareRHI = FApp::CanEverRender() && GDynamicRHI && !FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase);
	if (bHasHardwareRHI)
	{
		TSharedRef<FJsonObject> CapReq = MakeShared<FJsonObject>();
		CapReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		CapReq->SetBoolField(TEXT("isolated_preview"), true);
		CapReq->SetNumberField(TEXT("resolution_x"), 640);
		CapReq->SetNumberField(TEXT("resolution_y"), 360);
		CapReq->SetNumberField(TEXT("warmup_ticks"), 20);
		CapReq->SetNumberField(TEXT("frame_count"), 4);
		CapReq->SetBoolField(TEXT("save_frames"), false);

		TSharedPtr<FJsonObject> CapRes;
		TestTrue(TEXT("DeterministicCapture succeeded in-editor with 0s restart"), FVFXForgeNiagaraLookdevCapture::DeterministicCapture(CapReq, CapRes) && CapRes.IsValid());
		if (CapRes.IsValid())
		{
			TestEqual(TEXT("4 frame metrics returned"), CapRes->GetArrayField(TEXT("frames")).Num(), 4);
			TestTrue(TEXT("Temp files auto-cleaned"), CapRes->GetBoolField(TEXT("temp_files_cleaned")));
			TestTrue(TEXT("Package dirty preserved"), CapRes->GetBoolField(TEXT("package_dirty_preserved")));
		}

		// Parameter Sweep across 3 variants in 1 call -> Contact Sheet written
		TArray<TSharedPtr<FJsonValue>> Variants;
		for (int32 k = 0; k < 3; ++k)
		{
			TSharedRef<FJsonObject> V = MakeShared<FJsonObject>();
			V->SetStringField(TEXT("label"), FString::Printf(TEXT("VAR_%d"), k));
			TSharedRef<FJsonObject> UP = MakeShared<FJsonObject>();
			UP->SetNumberField(TEXT("User.SpawnGain"), 60.0 + k * 60.0);
			V->SetObjectField(TEXT("user_parameters"), UP);
			Variants.Add(MakeShared<FJsonValueObject>(V));
		}

		TSharedRef<FJsonObject> SweepReq = MakeShared<FJsonObject>();
		SweepReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		SweepReq->SetBoolField(TEXT("isolated_preview"), true);
		SweepReq->SetNumberField(TEXT("resolution_x"), 384);
		SweepReq->SetNumberField(TEXT("resolution_y"), 216);
		SweepReq->SetNumberField(TEXT("warmup_ticks"), 15);
		SweepReq->SetNumberField(TEXT("sample_frames"), 2);
		SweepReq->SetArrayField(TEXT("variants"), Variants);

		TSharedPtr<FJsonObject> SweepRes;
		TestTrue(TEXT("ParameterSweep succeeded in 1 MCP call (0 HLSL recompiles)"), FVFXForgeNiagaraLookdevCapture::ParameterSweep(SweepReq, SweepRes) && SweepRes.IsValid());
		if (SweepRes.IsValid())
		{
			TestEqual(TEXT("0 HLSL recompiles"), static_cast<int32>(SweepRes->GetNumberField(TEXT("hlsl_recompiles"))), 0);
			TestEqual(TEXT("3 matrix rows returned"), SweepRes->GetArrayField(TEXT("matrix")).Num(), 3);
			const FString SheetPath = SweepRes->GetStringField(TEXT("contact_sheet_path"));
			TestTrue(TEXT("ContactSheet PNG written to disk"), IFileManager::Get().FileExists(*SheetPath));
			IFileManager::Get().Delete(*SheetPath, false, true);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
