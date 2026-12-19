#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeNiagara59Features.h"
#include "VFXForgeNiagaraAdvancedStructureOperations.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraLookdevCapture.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "RHI.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "TextureResource.h"
#include "UObject/Package.h"

namespace VFXForgeUE59BoostTest
{
struct FTransientNiagaraTestSystem
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemPath;

	explicit FTransientNiagaraTestSystem(const TCHAR* Tag, bool bAddStandardEmitter = true)
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
		const FString PkgName = FString::Printf(TEXT("/Game/VFXForge/Tests/%s_%s/NS_Test"), Tag, *Unique);
		Package = CreatePackage(*PkgName);
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(Package, TEXT("NS_Test"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		SystemPath = System->GetPathName();

		if (bAddStandardEmitter)
		{
			UNiagaraEmitter* Src = NewObject<UNiagaraEmitter>(
				GetTransientPackage(),
				*FString::Printf(TEXT("NE_%s_%s"), Tag, *Unique),
				RF_Transactional);
			UNiagaraEmitterFactoryNew::InitializeEmitter(Src, /*bAddDefaultModulesAndRenderers=*/true);
			const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Src, Src->GetExposedVersion().VersionGuid, true);
			if (FNiagaraEmitterHandle* H = System->GetEmitterHandles().FindByPredicate(
				[&HandleId](const FNiagaraEmitterHandle& Item) { return Item.GetId() == HandleId; }))
			{
				H->SetName(FName(TEXT("StandardEmitter")), *System);
			}
		}

		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(true, false);
		Package->SetDirtyFlag(false);
	}

	~FTransientNiagaraTestSystem()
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

struct FTransientCutoutTexture
{
	UPackage* Package = nullptr;
	UTexture2D* Texture = nullptr;
	FString TexturePath;

	FTransientCutoutTexture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
		const FString PkgName = FString::Printf(TEXT("/Game/VFXForge/Tests/CutoutTex_%s/T_CircleCutout"), *Unique);
		Package = CreatePackage(*PkgName);
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		constexpr int32 Size = 32;
		TArray<uint8> Pixels;
		Pixels.SetNumZeroed(Size * Size * 4);
		const float Center = 0.5f * static_cast<float>(Size - 1);
		const float Radius = 0.40f * static_cast<float>(Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float Dx = static_cast<float>(X) - Center;
				const float Dy = static_cast<float>(Y) - Center;
				const uint8 Alpha = (Dx * Dx + Dy * Dy <= Radius * Radius) ? 255 : 0;
				const int32 Base = (Y * Size + X) * 4;
				Pixels[Base + 0] = Alpha;
				Pixels[Base + 1] = Alpha;
				Pixels[Base + 2] = Alpha;
				Pixels[Base + 3] = Alpha;
			}
		}

		Texture = NewObject<UTexture2D>(Package, TEXT("T_CircleCutout"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Texture)
		{
			return;
		}
		Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, Pixels.GetData());
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Masks;
		Texture->UpdateResource();
		TexturePath = Texture->GetPathName();
		Package->SetDirtyFlag(false);
	}

	~FTransientCutoutTexture()
	{
		if (Texture)
		{
			Texture->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
	}
};
} // namespace VFXForgeUE59BoostTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeUE59StatelessAndRegistrationTest,
	"VFXForge.UE59Boost.ToolRegistrationAndStatelessEmitter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeUE59StatelessAndRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeUE59BoostTest;

	// 1. Verify all 4 v1.2 tools register cleanly with accurate knowledge-gate classification
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Toolset;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Desc = Registry.DescribeToolset(TEXT("Niagara"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	TMap<FString, bool> GateByTool;
	if (Desc->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& V : *Tools)
		{
			if (V.IsValid() && V->AsObject().IsValid())
			{
				GateByTool.Add(
					V->AsObject()->GetStringField(TEXT("name")),
					V->AsObject()->GetBoolField(TEXT("requires_knowledge_gate")));
			}
		}
	}

	TestTrue(TEXT("add_stateless_emitter registered"), GateByTool.Contains(TEXT("add_stateless_emitter")));
	TestTrue(TEXT("inspect_simulation_stage_stack registered"), GateByTool.Contains(TEXT("inspect_simulation_stage_stack")));
	TestTrue(TEXT("edit_simulation_stage_stack registered"), GateByTool.Contains(TEXT("edit_simulation_stage_stack")));
	TestTrue(TEXT("apply_stack_issue_fix registered"), GateByTool.Contains(TEXT("apply_stack_issue_fix")));
	if (GateByTool.Contains(TEXT("inspect_simulation_stage_stack")))
	{
		TestFalse(TEXT("inspect_simulation_stage_stack is read-only (no knowledge gate required)"),
			GateByTool[TEXT("inspect_simulation_stage_stack")]);
	}

	// 2. Standalone AddStatelessEmitter + reserved namespace guard + Batch Phase 1 + Batch Rollback
	FTransientNiagaraTestSystem Fixture(TEXT("Stateless"), /*bAddStandardEmitter=*/true);
	if (!TestNotNull(TEXT("Transient Niagara System created"), Fixture.System))
	{
		return false;
	}

	// 2a. Reserved namespace rejection ("Particles")
	{
		TSharedRef<FJsonObject> BadReq = MakeShared<FJsonObject>();
		BadReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		BadReq->SetStringField(TEXT("emitter_name"), TEXT("Particles"));
		BadReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> BadRes;
		TestFalse(TEXT("Reserved Niagara namespace 'Particles' rejected"), FVFXForgeNiagara59Features::AddStatelessEmitter(BadReq, BadRes));
		if (TestTrue(TEXT("Error response populated"), BadRes.IsValid()))
		{
			TestEqual(TEXT("Error code is INVALID_EMITTER_NAME"), BadRes->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_EMITTER_NAME")));
		}
	}

	// 2b. Standalone Stateless emitter creation
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		Req->SetStringField(TEXT("emitter_name"), TEXT("AmbientDust"));
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		TestTrue(TEXT("Standalone AddStatelessEmitter succeeded"), FVFXForgeNiagara59Features::AddStatelessEmitter(Req, Res) && Res.IsValid());
		if (Res.IsValid())
		{
			TestEqual(TEXT("Emitter mode is Stateless"), Res->GetStringField(TEXT("emitter_mode")), FString(TEXT("Stateless")));
			TestEqual(TEXT("Emitter name is AmbientDust"), Res->GetStringField(TEXT("emitter_name")), FString(TEXT("AmbientDust")));
			TestTrue(TEXT("Default SpriteRenderer attached"), Res->GetNumberField(TEXT("renderer_count")) >= 1.0);
		}
		const FNiagaraEmitterHandle* Found = Fixture.System->GetEmitterHandles().FindByPredicate(
			[](const FNiagaraEmitterHandle& H) { return H.GetName() == FName(TEXT("AmbientDust")); });
		TestTrue(TEXT("AmbientDust handle exists in Stateless mode"),
			Found != nullptr && Found->GetEmitterMode() == ENiagaraEmitterMode::Stateless && Found->GetStatelessEmitter() != nullptr);
	}

	// 2c. Batch Phase 1 add_stateless_emitter
	{
		TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
		Op->SetStringField(TEXT("op"), TEXT("add_stateless_emitter"));
		Op->SetStringField(TEXT("emitter_name"), TEXT("BatchSparks"));

		TSharedRef<FJsonObject> BatchReq = MakeShared<FJsonObject>();
		BatchReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		BatchReq->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		BatchReq->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Op) });
		BatchReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> BatchRes;
		TestTrue(TEXT("Batch Phase 1 add_stateless_emitter succeeded"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(BatchReq, BatchRes) && BatchRes.IsValid());

		const FNiagaraEmitterHandle* Found = Fixture.System->GetEmitterHandles().FindByPredicate(
			[](const FNiagaraEmitterHandle& H) { return H.GetName() == FName(TEXT("BatchSparks")); });
		TestTrue(TEXT("BatchSparks handle persisted after batch compile"),
			Found != nullptr && Found->GetEmitterMode() == ENiagaraEmitterMode::Stateless && Found->GetStatelessEmitter() != nullptr);
	}

	// 2d. Batch rollback removes uncommitted Stateless emitter when subsequent op fails
	{
		const int32 HandlesBefore = Fixture.System->GetEmitterHandles().Num();
		TSharedRef<FJsonObject> Op0 = MakeShared<FJsonObject>();
		Op0->SetStringField(TEXT("op"), TEXT("add_stateless_emitter"));
		Op0->SetStringField(TEXT("emitter_name"), TEXT("RollbackGhost"));

		TSharedRef<FJsonObject> Op1Bad = MakeShared<FJsonObject>();
		Op1Bad->SetStringField(TEXT("op"), TEXT("add_module"));
		Op1Bad->SetStringField(TEXT("emitter_name"), TEXT("NonExistentEmitter"));
		Op1Bad->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		Op1Bad->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"));

		TSharedRef<FJsonObject> FailBatch = MakeShared<FJsonObject>();
		FailBatch->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		FailBatch->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		FailBatch->SetArrayField(TEXT("operations"), {
			MakeShared<FJsonValueObject>(Op0),
			MakeShared<FJsonValueObject>(Op1Bad)
		});
		FailBatch->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> FailRes;
		TestFalse(TEXT("Invalid op 1 fails batch"), FVFXForgeNiagaraBatchOperations::ApplyBatch(FailBatch, FailRes));
		TestEqual(TEXT("Rollback restored exact emitter handle count"), Fixture.System->GetEmitterHandles().Num(), HandlesBefore);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeUE59CutoutModeSyncAndCustomOctagonTest,
	"VFXForge.UE59Boost.SpriteCutoutModeSyncAndCustomOctagon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeUE59CutoutModeSyncAndCustomOctagonTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeUE59BoostTest;

	FTransientNiagaraTestSystem Fixture(TEXT("CutoutSync"), /*bAddStandardEmitter=*/true);
	FTransientCutoutTexture CutoutTex;
	if (!TestNotNull(TEXT("System created"), Fixture.System) || !TestNotNull(TEXT("Cutout texture created"), CutoutTex.Texture))
	{
		return false;
	}

	auto FindSpriteRenderer = [&Fixture]() -> UNiagaraSpriteRendererProperties*
	{
		for (const FNiagaraEmitterHandle& H : Fixture.System->GetEmitterHandles())
		{
			if (H.GetName() == FName(TEXT("StandardEmitter")) && H.GetEmitterData())
			{
				for (UNiagaraRendererProperties* R : H.GetEmitterData()->GetRenderers())
				{
					if (UNiagaraSpriteRendererProperties* S = Cast<UNiagaraSpriteRendererProperties>(R))
					{
						return S;
					}
				}
			}
		}
		return nullptr;
	};

	UNiagaraSpriteRendererProperties* Sprite = FindSpriteRenderer();
	if (!TestNotNull(TEXT("Default SpriteRenderer found"), Sprite))
	{
		return false;
	}

	// 1. Bind CutoutTexture -> must set CutoutTexture and (on UE 5.9+) auto-sync CutoutMode == Texture
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		Req->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		Req->SetNumberField(TEXT("renderer_index"), 0);
		Req->SetStringField(TEXT("property_name"), TEXT("CutoutTexture"));
		Req->SetStringField(TEXT("value"), CutoutTex.TexturePath);
		Req->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res;
		TestTrue(TEXT("SetRendererProperty CutoutTexture bind succeeded"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(Req, Res) && Res.IsValid());

		Sprite = FindSpriteRenderer();
		if (TestNotNull(TEXT("SpriteRenderer valid after bind"), Sprite))
		{
			TestEqual(TEXT("CutoutTexture bound"), static_cast<UTexture2D*>(Sprite->CutoutTexture), CutoutTex.Texture);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
			TestTrue(TEXT("UE 5.9 auto-synced CutoutMode == Texture"), Sprite->CutoutMode == ENiagaraSpriteCutoutMode::Texture);
			TestEqual(TEXT("Receipt reports auto_synced_cutout_mode == Texture"),
				Res->GetStringField(TEXT("auto_synced_cutout_mode")), FString(TEXT("Texture")));
			TestTrue(TEXT("Derived cutout data populated"), Sprite->GetCutoutData().Num() >= 4);
#endif
		}
	}

	// 2. Clear CutoutTexture ("") -> must clear CutoutTexture and (on UE 5.9+) auto-reset CutoutMode == None
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		Req->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		Req->SetNumberField(TEXT("renderer_index"), 0);
		Req->SetStringField(TEXT("property_name"), TEXT("CutoutTexture"));
		Req->SetStringField(TEXT("value"), TEXT(""));
		Req->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res;
		TestTrue(TEXT("SetRendererProperty CutoutTexture clear succeeded"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(Req, Res) && Res.IsValid());

		Sprite = FindSpriteRenderer();
		if (TestNotNull(TEXT("SpriteRenderer valid after clear"), Sprite))
		{
			TestNull(TEXT("CutoutTexture cleared"), static_cast<UTexture2D*>(Sprite->CutoutTexture));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
			TestTrue(TEXT("UE 5.9 auto-reset CutoutMode == None"), Sprite->CutoutMode == ENiagaraSpriteCutoutMode::None);
			TestEqual(TEXT("Receipt reports auto_synced_cutout_mode == None"),
				Res->GetStringField(TEXT("auto_synced_cutout_mode")), FString(TEXT("None")));
#endif
		}
	}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
	// 3. UE 5.9 Zero-Texture 8-Vertex Custom Octagon via apply_niagara_batch Phase 2
	{
		TSharedRef<FJsonObject> OpBound = MakeShared<FJsonObject>();
		OpBound->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
		OpBound->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		OpBound->SetNumberField(TEXT("renderer_index"), 0);
		OpBound->SetStringField(TEXT("property_name"), TEXT("BoundingMode"));
		OpBound->SetStringField(TEXT("value"), TEXT("BVC_EightVertices"));

		TSharedRef<FJsonObject> OpCustom = MakeShared<FJsonObject>();
		OpCustom->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
		OpCustom->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		OpCustom->SetNumberField(TEXT("renderer_index"), 0);
		OpCustom->SetStringField(TEXT("property_name"), TEXT("CutoutMode"));
		OpCustom->SetStringField(TEXT("value"), TEXT("Custom"));

		TSharedRef<FJsonObject> BatchReq = MakeShared<FJsonObject>();
		BatchReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		BatchReq->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		BatchReq->SetArrayField(TEXT("operations"), {
			MakeShared<FJsonValueObject>(OpBound),
			MakeShared<FJsonValueObject>(OpCustom)
		});
		BatchReq->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> BatchRes;
		TestTrue(TEXT("Batch Custom 8-vertex octagon configuration succeeded"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(BatchReq, BatchRes) && BatchRes.IsValid());

		Sprite = FindSpriteRenderer();
		if (TestNotNull(TEXT("SpriteRenderer valid after Custom octagon"), Sprite))
		{
			TestTrue(TEXT("CutoutMode == Custom"), Sprite->CutoutMode == ENiagaraSpriteCutoutMode::Custom);
			TestEqual(TEXT("CutoutCustomVertices initialized to 8 octagon vertices"), Sprite->CutoutCustomVertices.Num(), 8);
			TestEqual(TEXT("GetCutoutData() exposes 8 GPU cutout vertices"), Sprite->GetCutoutData().Num(), 8);
		}
	}
#endif

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeUE59SimStageStackFixAndResidencyTest,
	"VFXForge.UE59Boost.SimulationStageExternalStackFixAndResidency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeUE59SimStageStackFixAndResidencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeUE59BoostTest;

	FTransientNiagaraTestSystem Fixture(TEXT("SimStage59"), /*bAddStandardEmitter=*/true);
	if (!TestNotNull(TEXT("System created"), Fixture.System))
	{
		return false;
	}

	// 1. Switch emitter to GPUComputeSim with fixed bounds and add a Particle Simulation Stage
	{
		TSharedRef<FJsonObject> MinB = MakeShared<FJsonObject>();
		MinB->SetNumberField(TEXT("x"), -250.0);
		MinB->SetNumberField(TEXT("y"), -250.0);
		MinB->SetNumberField(TEXT("z"), -250.0);
		TSharedRef<FJsonObject> MaxB = MakeShared<FJsonObject>();
		MaxB->SetNumberField(TEXT("x"), 250.0);
		MaxB->SetNumberField(TEXT("y"), 250.0);
		MaxB->SetNumberField(TEXT("z"), 250.0);

		TSharedRef<FJsonObject> OpGpu = MakeShared<FJsonObject>();
		OpGpu->SetStringField(TEXT("op"), TEXT("set_emitter_simulation"));
		OpGpu->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		OpGpu->SetStringField(TEXT("sim_target"), TEXT("GPUComputeSim"));
		OpGpu->SetObjectField(TEXT("min"), MinB);
		OpGpu->SetObjectField(TEXT("max"), MaxB);
		OpGpu->SetBoolField(TEXT("apply_system_fixed_bounds"), true);

		TSharedRef<FJsonObject> BatchGpu = MakeShared<FJsonObject>();
		BatchGpu->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		BatchGpu->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		BatchGpu->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(OpGpu) });
		BatchGpu->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> GpuRes;
		if (!TestTrue(TEXT("Switched emitter to GPUComputeSim"), FVFXForgeNiagaraBatchOperations::ApplyBatch(BatchGpu, GpuRes)))
		{
			return false;
		}

		TSharedRef<FJsonObject> StageReq = MakeShared<FJsonObject>();
		StageReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		StageReq->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		StageReq->SetStringField(TEXT("stage_name"), TEXT("PBDRelaxStage"));
		StageReq->SetStringField(TEXT("iteration_source"), TEXT("Particles"));
		StageReq->SetNumberField(TEXT("num_iterations"), 2);
		StageReq->SetStringField(TEXT("execute_behavior"), TEXT("Always"));
		StageReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> StageRes;
		if (!TestTrue(TEXT("Added GPU SimulationStage PBDRelaxStage"),
			FVFXForgeNiagaraAdvancedStructureOperations::AddSimulationStage(StageReq, StageRes)))
		{
			return false;
		}
		Fixture.Package->SetDirtyFlag(false);
	}

	// 2. Inspect & Edit SimulationStage via External Stack API (UE 5.9+) or verify clean ENGINE_59_REQUIRED guard on UE 5.8
	{
		TSharedRef<FJsonObject> InspReq = MakeShared<FJsonObject>();
		InspReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		InspReq->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		InspReq->SetStringField(TEXT("stage_name"), TEXT("PBDRelaxStage"));
		TSharedPtr<FJsonObject> InspRes;
		const bool bInspOk = FVFXForgeNiagara59Features::InspectSimulationStageStack(InspReq, InspRes);

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
		TestTrue(TEXT("UE 5.9 InspectSimulationStageStack succeeded"), bInspOk && InspRes.IsValid());
		TestFalse(TEXT("Read-only InspectSimulationStageStack did not dirty package"), Fixture.Package->IsDirty());
		if (InspRes.IsValid())
		{
			TestEqual(TEXT("1 simulation stage reported"), static_cast<int32>(InspRes->GetNumberField(TEXT("total_simulation_stages"))), 1);
		}

		// Add Drag module directly into PBDRelaxStage via External Edit API
		TSharedRef<FJsonObject> AddModReq = MakeShared<FJsonObject>();
		AddModReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		AddModReq->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
		AddModReq->SetStringField(TEXT("stage_name"), TEXT("PBDRelaxStage"));
		AddModReq->SetStringField(TEXT("action"), TEXT("add_module"));
		AddModReq->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"));
		AddModReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddModRes;
		if (TestTrue(TEXT("UE 5.9 EditSimulationStageStack add_module succeeded"),
			FVFXForgeNiagara59Features::EditSimulationStageStack(AddModReq, AddModRes) && AddModRes.IsValid()))
		{
			const FString AddedModName = AddModRes->GetStringField(TEXT("added_module_name"));
			TestFalse(TEXT("Added module name is non-empty"), AddedModName.IsEmpty());

			// Inspect stage to discover editable float input on Drag and set it
			TSharedPtr<FJsonObject> PostAddInsp;
			if (TestTrue(TEXT("Post-add InspectSimulationStageStack succeeded"),
				FVFXForgeNiagara59Features::InspectSimulationStageStack(InspReq, PostAddInsp) && PostAddInsp.IsValid()))
			{
				FString TargetFloatInput;
				const TArray<TSharedPtr<FJsonValue>>& StagesArr = PostAddInsp->GetArrayField(TEXT("simulation_stages"));
				if (!StagesArr.IsEmpty() && StagesArr[0]->AsObject().IsValid())
				{
					const TArray<TSharedPtr<FJsonValue>>& ModsArr = StagesArr[0]->AsObject()->GetArrayField(TEXT("modules"));
					for (const TSharedPtr<FJsonValue>& MV : ModsArr)
					{
						const TSharedPtr<FJsonObject> MO = MV.IsValid() ? MV->AsObject() : nullptr;
						if (MO.IsValid() && MO->GetStringField(TEXT("module_name")) == AddedModName)
						{
							for (const TSharedPtr<FJsonValue>& IV : MO->GetArrayField(TEXT("inputs")))
							{
								const TSharedPtr<FJsonObject> IO = IV.IsValid() ? IV->AsObject() : nullptr;
								if (IO.IsValid() && IO->GetBoolField(TEXT("editable")) && !IO->GetBoolField(TEXT("is_static_switch"))
									&& IO->GetStringField(TEXT("niagara_type")).Contains(TEXT("float"), ESearchCase::IgnoreCase))
								{
									TargetFloatInput = IO->GetStringField(TEXT("input_name"));
									break;
								}
							}
						}
					}
				}

				if (TestFalse(TEXT("Found editable float input on Drag in SimulationStage"), TargetFloatInput.IsEmpty()))
				{
					TSharedRef<FJsonObject> SetInReq = MakeShared<FJsonObject>();
					SetInReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
					SetInReq->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
					SetInReq->SetStringField(TEXT("stage_name"), TEXT("PBDRelaxStage"));
					SetInReq->SetStringField(TEXT("action"), TEXT("set_input"));
					SetInReq->SetStringField(TEXT("module_name"), AddedModName);
					SetInReq->SetStringField(TEXT("input_name"), TargetFloatInput);
					SetInReq->SetNumberField(TEXT("value"), 3.25);
					SetInReq->SetBoolField(TEXT("save_asset"), false);
					TSharedPtr<FJsonObject> SetInRes;
					TestTrue(TEXT("UE 5.9 EditSimulationStageStack set_input succeeded"),
						FVFXForgeNiagara59Features::EditSimulationStageStack(SetInReq, SetInRes) && SetInRes.IsValid());
					if (SetInRes.IsValid())
					{
						TestTrue(TEXT("Readback applied_value ~= 3.25"),
							FMath::IsNearlyEqual(SetInRes->GetNumberField(TEXT("applied_value")), 3.25, 1e-3));
					}
				}

				// Toggle module enabled = false
				TSharedRef<FJsonObject> DisReq = MakeShared<FJsonObject>();
				DisReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
				DisReq->SetStringField(TEXT("emitter_name"), TEXT("StandardEmitter"));
				DisReq->SetStringField(TEXT("stage_name"), TEXT("PBDRelaxStage"));
				DisReq->SetStringField(TEXT("action"), TEXT("set_module_enabled"));
				DisReq->SetStringField(TEXT("module_name"), AddedModName);
				DisReq->SetBoolField(TEXT("enabled"), false);
				DisReq->SetBoolField(TEXT("save_asset"), false);
				TSharedPtr<FJsonObject> DisRes;
				TestTrue(TEXT("UE 5.9 EditSimulationStageStack set_module_enabled succeeded"),
					FVFXForgeNiagara59Features::EditSimulationStageStack(DisReq, DisRes) && DisRes.IsValid());
			}
		}
#else
		TestFalse(TEXT("UE 5.8 returns explicit guard for UE 5.9 SimulationStage External Stack API"), bInspOk);
		if (TestTrue(TEXT("UE 5.8 error JSON returned"), InspRes.IsValid()))
		{
			TestEqual(TEXT("Error code is ENGINE_59_REQUIRED"), InspRes->GetStringField(TEXT("error_code")), FString(TEXT("ENGINE_59_REQUIRED")));
		}
#endif
	}

	// 3. ApplyStackIssueFix list_only works cleanly on BOTH UE 5.8 and UE 5.9 without dirtying package
	{
		Fixture.Package->SetDirtyFlag(false);
		TSharedRef<FJsonObject> FixListReq = MakeShared<FJsonObject>();
		FixListReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		FixListReq->SetBoolField(TEXT("list_only"), true);
		TSharedPtr<FJsonObject> FixListRes;
		TestTrue(TEXT("ApplyStackIssueFix list_only succeeded"),
			FVFXForgeNiagara59Features::ApplyStackIssueFix(FixListReq, FixListRes) && FixListRes.IsValid());
		TestFalse(TEXT("ApplyStackIssueFix list_only did not dirty package"), Fixture.Package->IsDirty());
		if (FixListRes.IsValid())
		{
			TestTrue(TEXT("list_only == true"), FixListRes->GetBoolField(TEXT("list_only")));
			const TSharedPtr<FJsonObject> IssuesObj = FixListRes->GetObjectField(TEXT("stack_issues"));
			TestTrue(TEXT("stack_issues object present"), IssuesObj.IsValid() && IssuesObj->HasTypedField<EJson::Array>(TEXT("issues")));
		}
	}

	// 4. AssetResidency 100% Mip/LOD Gate in niagara_deterministic_capture (when hardware RHI is active)
	const bool bHasHardwareRHI = FApp::CanEverRender() && GDynamicRHI && !FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase);
	if (bHasHardwareRHI)
	{
		Fixture.Package->SetDirtyFlag(false);
		TSharedRef<FJsonObject> CapReq = MakeShared<FJsonObject>();
		CapReq->SetStringField(TEXT("asset_path"), Fixture.SystemPath);
		CapReq->SetBoolField(TEXT("isolated_preview"), true);
		CapReq->SetNumberField(TEXT("resolution_x"), 320);
		CapReq->SetNumberField(TEXT("resolution_y"), 180);
		CapReq->SetNumberField(TEXT("warmup_ticks"), 10);
		CapReq->SetNumberField(TEXT("frame_count"), 2);
		CapReq->SetBoolField(TEXT("save_frames"), false);

		TSharedPtr<FJsonObject> CapRes;
		TestTrue(TEXT("DeterministicCapture succeeded with AssetResidency gate"),
			FVFXForgeNiagaraLookdevCapture::DeterministicCapture(CapReq, CapRes) && CapRes.IsValid());
		if (CapRes.IsValid())
		{
			TestTrue(TEXT("all_assets_fully_resident field present and true"),
				CapRes->HasTypedField<EJson::Boolean>(TEXT("all_assets_fully_resident"))
				&& CapRes->GetBoolField(TEXT("all_assets_fully_resident")));
			TestTrue(TEXT("asset_residency array present"),
				CapRes->HasTypedField<EJson::Array>(TEXT("asset_residency")));
			TestTrue(TEXT("package_dirty_preserved == true"), CapRes->GetBoolField(TEXT("package_dirty_preserved")));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
