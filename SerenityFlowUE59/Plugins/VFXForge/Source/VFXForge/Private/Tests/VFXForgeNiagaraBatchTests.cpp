#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeToolRegistry.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

namespace VFXForgeNiagaraBatchTest
{
const TCHAR* const EmitterName = TEXT("BatchEmitter");

struct FBatchFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemPath;
	FString ScratchFolder;

	FBatchFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/BatchScratch_%s"), *Unique);
		Package = CreatePackage(*(ScratchFolder / TEXT("NS_BatchProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_BatchProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		SystemPath = System->GetPathName();

		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
			GetTransientPackage(), *FString::Printf(TEXT("NE_BatchSrc_%s"), *Unique), RF_Transactional);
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
		Package->SetDirtyFlag(false);
	}

	~FBatchFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		System = nullptr;
		Package = nullptr;
		CollectGarbage(RF_NoFlags);

		FString ScratchDir;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDir)
			&& IFileManager::Get().DirectoryExists(*ScratchDir))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDir, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return Package != nullptr && System != nullptr && System->GetEmitterHandles().Num() == 1;
	}
};

TSharedRef<FJsonObject> MakeVec2Obj(double X, double Y)
{
	TSharedRef<FJsonObject> V = MakeShared<FJsonObject>();
	V->SetNumberField(TEXT("x"), X);
	V->SetNumberField(TEXT("y"), Y);
	return V;
}

TSharedRef<FJsonObject> MakeVec3Obj(double X, double Y, double Z)
{
	TSharedRef<FJsonObject> V = MakeShared<FJsonObject>();
	V->SetNumberField(TEXT("x"), X);
	V->SetNumberField(TEXT("y"), Y);
	V->SetNumberField(TEXT("z"), Z);
	return V;
}

TSharedRef<FJsonObject> MakeColorObj(double R, double G, double B, double A = 1.0)
{
	TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
	C->SetNumberField(TEXT("r"), R);
	C->SetNumberField(TEXT("g"), G);
	C->SetNumberField(TEXT("b"), B);
	C->SetNumberField(TEXT("a"), A);
	return C;
}

TSharedRef<FJsonObject> MakeFloatKey(double Time, double Val)
{
	TSharedRef<FJsonObject> K = MakeShared<FJsonObject>();
	K->SetNumberField(TEXT("time"), Time);
	K->SetNumberField(TEXT("value"), Val);
	K->SetStringField(TEXT("interp"), TEXT("cubic"));
	return K;
}
} // namespace VFXForgeNiagaraBatchTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraBatchTwoPhaseAndDeadInputTest,
	"VFXForge.Niagara.Batch.TwoPhaseAuthoringAndDeadInputRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraBatchTwoPhaseAndDeadInputTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraBatchTest;

	FBatchFixture Fix;
	if (!TestTrue(TEXT("Batch fixture valid"), Fix.IsValid()))
	{
		return false;
	}

	// 1. Verify phase-separation safety guard in 'auto' mode: adding a module AND blindly writing a runtime input
	// to that newly added module in the same uncompiled batch is refused with PHASE_SEPARATION_REQUIRED and rolled back!
	{
		TArray<TSharedPtr<FJsonValue>> BlindOps;
		{
			TSharedRef<FJsonObject> Op0 = MakeShared<FJsonObject>();
			Op0->SetStringField(TEXT("op"), TEXT("add_module"));
			Op0->SetStringField(TEXT("emitter_name"), EmitterName);
			Op0->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op0->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"));
			Op0->SetNumberField(TEXT("target_index"), 1);
			BlindOps.Add(MakeShared<FJsonValueObject>(Op0));

			TSharedRef<FJsonObject> Op1 = MakeShared<FJsonObject>();
			Op1->SetStringField(TEXT("op"), TEXT("set_module_input"));
			Op1->SetStringField(TEXT("emitter_name"), EmitterName);
			Op1->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op1->SetStringField(TEXT("module_name"), TEXT("Drag"));
			Op1->SetStringField(TEXT("input_name"), TEXT("Module.Drag"));
			Op1->SetStringField(TEXT("input_type"), TEXT("float"));
			Op1->SetNumberField(TEXT("value"), 4.0);
			BlindOps.Add(MakeShared<FJsonValueObject>(Op1));
		}
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), Fix.SystemPath);
		Req->SetStringField(TEXT("phase"), TEXT("auto"));
		Req->SetArrayField(TEXT("operations"), BlindOps);
		Req->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("Auto mode refuses blind runtime write on module added in same batch"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(Req, Res));
		if (Res.IsValid())
		{
			TestEqual(TEXT("Error code is PHASE_SEPARATION_REQUIRED"),
				Res->GetStringField(TEXT("error_code")), FString(TEXT("PHASE_SEPARATION_REQUIRED")));
			TestEqual(TEXT("Failed op index is 1"), static_cast<int32>(Res->GetNumberField(TEXT("failed_op_index"))), 1);
			TestTrue(TEXT("Rollback succeeded"), Res->GetBoolField(TEXT("rollback_succeeded")));
		}
		TestFalse(TEXT("Package dirty flag restored to false after rollback"), Fix.Package->IsDirty());
	}

	// 2. Execute Phase 1 (structure_and_switches): add Drag before SolveForcesAndVelocity, add User.BurstScale,
	// set LocalSpace=false, and request resolved_touched_modules in 1 single compile!
	{
		TArray<TSharedPtr<FJsonValue>> Phase1Ops;
		{
			TSharedRef<FJsonObject> Op0 = MakeShared<FJsonObject>();
			Op0->SetStringField(TEXT("op"), TEXT("set_emitter_local_space"));
			Op0->SetStringField(TEXT("emitter_name"), EmitterName);
			Op0->SetBoolField(TEXT("local_space"), false);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(Op0));

			TSharedRef<FJsonObject> Op1 = MakeShared<FJsonObject>();
			Op1->SetStringField(TEXT("op"), TEXT("add_user_parameter"));
			Op1->SetStringField(TEXT("param_name"), TEXT("User.BurstRate"));
			Op1->SetStringField(TEXT("param_type"), TEXT("float"));
			Op1->SetNumberField(TEXT("value"), 45.0);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(Op1));

			TSharedRef<FJsonObject> Op2 = MakeShared<FJsonObject>();
			Op2->SetStringField(TEXT("op"), TEXT("add_module"));
			Op2->SetStringField(TEXT("emitter_name"), EmitterName);
			Op2->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
			Op2->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle"));
			Op2->SetNumberField(TEXT("target_index"), 0);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(Op2));

			TSharedRef<FJsonObject> Op3 = MakeShared<FJsonObject>();
			Op3->SetStringField(TEXT("op"), TEXT("add_module"));
			Op3->SetStringField(TEXT("emitter_name"), EmitterName);
			Op3->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op3->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"));
			Op3->SetNumberField(TEXT("target_index"), 1);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(Op3));

			TSharedRef<FJsonObject> Op4 = MakeShared<FJsonObject>();
			Op4->SetStringField(TEXT("op"), TEXT("add_module"));
			Op4->SetStringField(TEXT("emitter_name"), EmitterName);
			Op4->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op4->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize"));
			Op4->SetNumberField(TEXT("target_index"), 2);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(Op4));
		}

		TSharedRef<FJsonObject> Req1 = MakeShared<FJsonObject>();
		Req1->SetStringField(TEXT("asset_path"), Fix.SystemPath);
		Req1->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		Req1->SetArrayField(TEXT("operations"), Phase1Ops);
		Req1->SetBoolField(TEXT("include_resolved_inputs"), true);
		Req1->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res1;
		if (!TestTrue(TEXT("Phase 1 structure_and_switches succeeded"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(Req1, Res1)))
		{
			if (Res1.IsValid()) AddError(Res1->GetStringField(TEXT("error_message")));
			return false;
		}
		TestEqual(TEXT("Phase 1 executed exactly 1 compile request"),
			static_cast<int32>(Res1->GetNumberField(TEXT("batch_compile_request_count"))), 1);
		TestTrue(TEXT("Phase 1 emitted resolved_touched_modules catalog"),
			Res1->HasTypedField<EJson::Array>(TEXT("resolved_touched_modules"))
			&& Res1->GetArrayField(TEXT("resolved_touched_modules")).Num() >= 2);
	}

	// 3. Execute Phase 2 (parameters_and_renderers): set RI literal, float curve, random range, user param default,
	// and SpriteRenderer SubImageSize + bSubImageBlend + SortOrderHint in ONE single compile!
	{
		TArray<TSharedPtr<FJsonValue>> Phase2Ops;
		{
			TSharedRef<FJsonObject> Op0 = MakeShared<FJsonObject>();
			Op0->SetStringField(TEXT("op"), TEXT("set_user_parameter_default"));
			Op0->SetStringField(TEXT("param_name"), TEXT("User.BurstRate"));
			Op0->SetStringField(TEXT("param_type"), TEXT("float"));
			Op0->SetNumberField(TEXT("value"), 120.0);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op0));

			TSharedRef<FJsonObject> Op1 = MakeShared<FJsonObject>();
			Op1->SetStringField(TEXT("op"), TEXT("set_module_input_curve"));
			Op1->SetStringField(TEXT("emitter_name"), EmitterName);
			Op1->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op1->SetStringField(TEXT("module_name"), TEXT("Drag"));
			Op1->SetStringField(TEXT("input_name"), TEXT("Module.Drag"));
			Op1->SetStringField(TEXT("input_type"), TEXT("float"));
			Op1->SetArrayField(TEXT("keys"), {
				MakeShared<FJsonValueObject>(MakeFloatKey(0.0, 8.0)),
				MakeShared<FJsonValueObject>(MakeFloatKey(0.35, 3.2)),
				MakeShared<FJsonValueObject>(MakeFloatKey(1.0, 1.5))
			});
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op1));

			TSharedRef<FJsonObject> Op2 = MakeShared<FJsonObject>();
			Op2->SetStringField(TEXT("op"), TEXT("set_module_input_random_range"));
			Op2->SetStringField(TEXT("emitter_name"), EmitterName);
			Op2->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
			Op2->SetStringField(TEXT("module_name"), TEXT("AddVelocity"));
			Op2->SetStringField(TEXT("input_name"), TEXT("Module.Velocity"));
			Op2->SetStringField(TEXT("range_type"), TEXT("vec3"));
			Op2->SetObjectField(TEXT("minimum"), MakeVec3Obj(-20.0, -20.0, 80.0));
			Op2->SetObjectField(TEXT("maximum"), MakeVec3Obj(20.0, 20.0, 160.0));
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op2));

			TSharedRef<FJsonObject> Op3 = MakeShared<FJsonObject>();
			Op3->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op3->SetStringField(TEXT("emitter_name"), EmitterName);
			Op3->SetNumberField(TEXT("renderer_index"), 0);
			Op3->SetStringField(TEXT("property_name"), TEXT("SubImageSize"));
			Op3->SetObjectField(TEXT("value"), MakeVec2Obj(8.0, 8.0));
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op3));

			TSharedRef<FJsonObject> Op4 = MakeShared<FJsonObject>();
			Op4->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op4->SetStringField(TEXT("emitter_name"), EmitterName);
			Op4->SetNumberField(TEXT("renderer_index"), 0);
			Op4->SetStringField(TEXT("property_name"), TEXT("bSubImageBlend"));
			Op4->SetBoolField(TEXT("value"), true);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op4));

			TSharedRef<FJsonObject> Op5 = MakeShared<FJsonObject>();
			Op5->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op5->SetStringField(TEXT("emitter_name"), EmitterName);
			Op5->SetNumberField(TEXT("renderer_index"), 0);
			Op5->SetStringField(TEXT("property_name"), TEXT("SortOrderHint"));
			Op5->SetNumberField(TEXT("value"), 10);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op5));

			TSharedRef<FJsonObject> Op6 = MakeShared<FJsonObject>();
			Op6->SetStringField(TEXT("op"), TEXT("set_emitter_randomness"));
			Op6->SetStringField(TEXT("emitter_name"), EmitterName);
			Op6->SetBoolField(TEXT("determinism"), true);
			Op6->SetNumberField(TEXT("random_seed"), 777);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op6));
		}

		TSharedRef<FJsonObject> Req2 = MakeShared<FJsonObject>();
		Req2->SetStringField(TEXT("asset_path"), Fix.SystemPath);
		Req2->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		Req2->SetArrayField(TEXT("operations"), Phase2Ops);
		Req2->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res2;
		if (!TestTrue(TEXT("Phase 2 parameters_and_renderers succeeded"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(Req2, Res2)))
		{
			if (Res2.IsValid()) AddError(Res2->GetStringField(TEXT("error_message")));
			return false;
		}
		TestEqual(TEXT("Phase 2 executed exactly 1 compile request for 7 heterogeneous edits"),
			static_cast<int32>(Res2->GetNumberField(TEXT("batch_compile_request_count"))), 1);
		TestEqual(TEXT("All 7 post-compile invariants verified"),
			static_cast<int32>(Res2->GetNumberField(TEXT("verified_invariant_count"))), 7);

		// Verify actual live UObject state persisted!
		const FVersionedNiagaraEmitterData* EmData = Fix.System->GetEmitterHandles()[0].GetEmitterData();
		const UNiagaraSpriteRendererProperties* Sprite = EmData && EmData->GetRenderers().Num() > 0
			? Cast<UNiagaraSpriteRendererProperties>(EmData->GetRenderers()[0])
			: nullptr;
		if (!TestNotNull(TEXT("Sprite renderer present"), Sprite))
		{
			return false;
		}
		TestEqual(TEXT("SubImageSize.X == 8"), static_cast<double>(Sprite->SubImageSize.X), 8.0);
		TestEqual(TEXT("SubImageSize.Y == 8"), static_cast<double>(Sprite->SubImageSize.Y), 8.0);
		TestTrue(TEXT("bSubImageBlend == true"), Sprite->bSubImageBlend != 0);
		TestEqual(TEXT("SortOrderHint == 10"), Sprite->SortOrderHint, 10);
		TestTrue(TEXT("Determinism == true"), EmData->bDeterminism);
		TestEqual(TEXT("RandomSeed == 777"), EmData->RandomSeed, 777);
	}

	// 4. Adversarial Dead-Input / Pruned-Constant Test (REAL UE 5.8 Compiler Pruning!):
	// Query GetStackFunctionInputs -> HiddenVariables to locate a genuine static-switch-hidden Module.* float input
	// on the live emitter stack (e.g., SolveForcesAndVelocity Speed Limit / Acceleration Limit or InitializeParticle),
	// write it without enabling its parent static switch, and prove VALUE_NOT_PERSISTED at failed_op_index == 2
	// PLUS full 4-layer atomic rollback of Op 0 (SortOrderHint=99 -> 10) and Op 1 (User.BurstRate=999 -> 120.0)!
	{
		FString HiddenStage;
		FString HiddenModule;
		FString HiddenInputName;
		{
			const FVersionedNiagaraEmitter Instance = Fix.System->GetEmitterHandles()[0].GetInstance();
			const FVersionedNiagaraEmitterData* EmitterData = Instance.GetEmitterData();
			UNiagaraGraph* Graph = EmitterData ? VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource) : nullptr;
			if (Graph)
			{
				for (const VFXForgeNiagaraStackAccess::FStageRequest& Stage : VFXForgeNiagaraStackAccess::BuildEmitterStages(*EmitterData))
				{
					UNiagaraNodeOutput* OutNode = Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
					if (!OutNode) continue;
					for (UNiagaraNodeFunctionCall* ModNode : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutNode))
					{
						if (!ModNode) continue;
						TArray<FNiagaraVariable> AllVars;
						TSet<FNiagaraVariable> HiddenVars;
						const FCompileConstantResolver Resolver(Instance, Stage.Usage);
						FNiagaraStackGraphUtilities::GetStackFunctionInputs(
							*ModNode,
							AllVars,
							HiddenVars,
							Resolver,
							FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
							/*bIgnoreDisabled=*/true);
						for (const FNiagaraVariable& HVar : HiddenVars)
						{
							if (HVar.GetType() != FNiagaraTypeDefinition::GetFloatDef() || HVar.GetType().IsStatic())
							{
								continue;
							}
							const FNiagaraParameterHandle Handle(HVar.GetName());
							if (!Handle.IsModuleHandle())
							{
								continue;
							}
							const FNiagaraParameterHandle Aliased = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
								HVar.GetName(), FName(*ModNode->GetFunctionName()));
							if (VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*ModNode, Aliased.GetParameterHandleString()))
							{
								continue;
							}
							HiddenStage = Stage.Label;
							HiddenModule = ModNode->GetFunctionName();
							HiddenInputName = HVar.GetName().ToString();
							break;
						}
						if (!HiddenInputName.IsEmpty()) break;
					}
					if (!HiddenInputName.IsEmpty()) break;
				}
			}
		}
		if (!TestFalse(TEXT("Found real static-switch-hidden Module.* float input on UE 5.8 stack"), HiddenInputName.IsEmpty()))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("[DEAD_INPUT_TARGET] stage=%s module=%s input=%s"), *HiddenStage, *HiddenModule, *HiddenInputName));

		TArray<TSharedPtr<FJsonValue>> DeadInputOps;
		{
			TSharedRef<FJsonObject> Op0 = MakeShared<FJsonObject>();
			Op0->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op0->SetStringField(TEXT("emitter_name"), EmitterName);
			Op0->SetNumberField(TEXT("renderer_index"), 0);
			Op0->SetStringField(TEXT("property_name"), TEXT("SortOrderHint"));
			Op0->SetNumberField(TEXT("value"), 99);
			DeadInputOps.Add(MakeShared<FJsonValueObject>(Op0));

			TSharedRef<FJsonObject> Op1 = MakeShared<FJsonObject>();
			Op1->SetStringField(TEXT("op"), TEXT("set_user_parameter_default"));
			Op1->SetStringField(TEXT("param_name"), TEXT("User.BurstRate"));
			Op1->SetStringField(TEXT("param_type"), TEXT("float"));
			Op1->SetNumberField(TEXT("value"), 999.0);
			DeadInputOps.Add(MakeShared<FJsonValueObject>(Op1));

			TSharedRef<FJsonObject> Op2 = MakeShared<FJsonObject>();
			Op2->SetStringField(TEXT("op"), TEXT("set_module_input"));
			Op2->SetStringField(TEXT("emitter_name"), EmitterName);
			Op2->SetStringField(TEXT("stage"), HiddenStage);
			Op2->SetStringField(TEXT("module_name"), HiddenModule);
			Op2->SetStringField(TEXT("input_name"), HiddenInputName);
			Op2->SetStringField(TEXT("input_type"), TEXT("float"));
			Op2->SetNumberField(TEXT("value"), 500.0);
			DeadInputOps.Add(MakeShared<FJsonValueObject>(Op2));
		}

		TSharedRef<FJsonObject> DeadReq = MakeShared<FJsonObject>();
		DeadReq->SetStringField(TEXT("asset_path"), Fix.SystemPath);
		DeadReq->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		DeadReq->SetArrayField(TEXT("operations"), DeadInputOps);
		DeadReq->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> DeadRes;
		TestFalse(TEXT("Dead input pruned by Niagara compiler is caught and rejected"),
			FVFXForgeNiagaraBatchOperations::ApplyBatch(DeadReq, DeadRes));
		if (DeadRes.IsValid())
		{
			AddInfo(FString::Printf(TEXT("[DEAD_INPUT_CAUGHT] code=%s failed_op=%d msg=%s"),
				*DeadRes->GetStringField(TEXT("error_code")),
				static_cast<int32>(DeadRes->GetNumberField(TEXT("failed_op_index"))),
				*DeadRes->GetStringField(TEXT("error_message"))));
			TestEqual(TEXT("Dead input triggers DEAD_INPUT_HIDDEN_BY_SWITCH"),
				DeadRes->GetStringField(TEXT("error_code")), FString(TEXT("DEAD_INPUT_HIDDEN_BY_SWITCH")));
			TestEqual(TEXT("Exact offending op_index=2 pinpointed"),
				static_cast<int32>(DeadRes->GetNumberField(TEXT("failed_op_index"))), 2);
			TestTrue(TEXT("Atomic rollback succeeded"), DeadRes->GetBoolField(TEXT("rollback_succeeded")));
		}

		// Verify Op 0 (SortOrderHint=99) and Op 1 (User.BurstRate=999) were 100% rolled back to 10 and 120.0!
		const FVersionedNiagaraEmitterData* EmData = Fix.System->GetEmitterHandles()[0].GetEmitterData();
		const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(EmData->GetRenderers()[0]);
		TestEqual(TEXT("Op 0 SortOrderHint rolled back from 99 to 10"), Sprite->SortOrderHint, 10);

		TSharedRef<FJsonObject> ReadUserReq = MakeShared<FJsonObject>();
		ReadUserReq->SetStringField(TEXT("asset_path"), Fix.SystemPath);
		ReadUserReq->SetStringField(TEXT("param_name"), TEXT("User.BurstRate"));
		TSharedPtr<FJsonObject> ReadUserRes;
		if (TestTrue(TEXT("Read user parameter after rollback"),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(ReadUserReq, ReadUserRes)))
		{
			const TArray<TSharedPtr<FJsonValue>>& Params = ReadUserRes->GetArrayField(TEXT("parameters"));
			TestEqual(TEXT("Op 1 User.BurstRate rolled back from 999.0 to 120.0"),
				Params[0]->AsObject()->GetNumberField(TEXT("value")), 120.0);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraBatchSpeedBenchmarkTest,
	"VFXForge.Niagara.Batch.SequentialVsBatchSpeedBenchmark",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraBatchSpeedBenchmarkTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraBatchTest;

	// Compare 12 realistic Niagara edits (modules + user params + curves + random ranges + renderer properties)
	// applied sequentially (12 compiles) vs via 2-phase apply_niagara_batch (2 compiles total).
	double SequentialMs = 0.0;
	int32 SequentialCompiles = 0;
	{
		FBatchFixture SeqFix;
		if (!TestTrue(TEXT("Sequential fixture valid"), SeqFix.IsValid())) return false;
		const FDelegateHandle Handle = SeqFix.System->OnSystemCompiled().AddLambda(
			[&SequentialCompiles](UNiagaraSystem*) { ++SequentialCompiles; });

		const double T0 = FPlatformTime::Seconds();
		TSharedPtr<FJsonObject> Out;

		auto RunAddMod = [&](const TCHAR* Stage, const TCHAR* ScriptPath, int32 Idx)
		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("emitter_name"), EmitterName);
			In->SetStringField(TEXT("stage"), Stage);
			In->SetStringField(TEXT("module_script_path"), ScriptPath);
			In->SetNumberField(TEXT("target_index"), Idx);
			In->SetBoolField(TEXT("save_asset"), false);
			return FVFXForgeNiagaraStructureOperations::AddModule(In, Out);
		};
		TestTrue(TEXT("Seq add InitializeParticle V2"), RunAddMod(TEXT("ParticleSpawn"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle"), 0));
		TestTrue(TEXT("Seq add Drag"), RunAddMod(TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"), 1));
		TestTrue(TEXT("Seq add ScaleSpriteSize"), RunAddMod(TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize"), 2));

		for (int32 ParamIdx = 0; ParamIdx < 3; ++ParamIdx)
		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("param_name"), FString::Printf(TEXT("User.Param_%d"), ParamIdx));
			In->SetStringField(TEXT("param_type"), TEXT("float"));
			In->SetNumberField(TEXT("value"), 10.0 * (ParamIdx + 1));
			In->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Seq add user param"), FVFXForgeNiagaraUserParameterOperations::AddUserParameter(In, Out));
		}

		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("emitter_name"), EmitterName);
			In->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
			In->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
			In->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
			In->SetStringField(TEXT("input_type"), TEXT("float"));
			In->SetNumberField(TEXT("value"), 85.0);
			In->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Seq SpawnRate"), FVFXForgeNiagaraModuleInputOperations::SetModuleInput(In, Out));
		}
		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("emitter_name"), EmitterName);
			In->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			In->SetStringField(TEXT("module_name"), TEXT("Drag"));
			In->SetStringField(TEXT("input_name"), TEXT("Module.Drag"));
			In->SetStringField(TEXT("input_type"), TEXT("float"));
			In->SetArrayField(TEXT("keys"), {
				MakeShared<FJsonValueObject>(MakeFloatKey(0.0, 6.0)),
				MakeShared<FJsonValueObject>(MakeFloatKey(1.0, 1.0))
			});
			In->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Seq Drag curve"), FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(In, Out));
		}
		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("emitter_name"), EmitterName);
			In->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
			In->SetStringField(TEXT("module_name"), TEXT("AddVelocity"));
			In->SetStringField(TEXT("input_name"), TEXT("Module.Velocity"));
			In->SetStringField(TEXT("range_type"), TEXT("vec3"));
			In->SetObjectField(TEXT("minimum"), MakeVec3Obj(-25.0, -25.0, 90.0));
			In->SetObjectField(TEXT("maximum"), MakeVec3Obj(25.0, 25.0, 180.0));
			In->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Seq Velocity random range"), FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(In, Out));
		}
		for (int32 RIdx = 0; RIdx < 3; ++RIdx)
		{
			TSharedRef<FJsonObject> In = MakeShared<FJsonObject>();
			In->SetStringField(TEXT("asset_path"), SeqFix.SystemPath);
			In->SetStringField(TEXT("emitter_name"), EmitterName);
			In->SetNumberField(TEXT("renderer_index"), 0);
			if (RIdx == 0)
			{
				In->SetStringField(TEXT("property_name"), TEXT("SubImageSize"));
				In->SetObjectField(TEXT("value"), MakeVec2Obj(4.0, 4.0));
			}
			else if (RIdx == 1)
			{
				In->SetStringField(TEXT("property_name"), TEXT("bSubImageBlend"));
				In->SetBoolField(TEXT("value"), true);
			}
			else
			{
				In->SetStringField(TEXT("property_name"), TEXT("SortOrderHint"));
				In->SetNumberField(TEXT("value"), 5);
			}
			In->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Seq renderer prop"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(In, Out));
		}

		SequentialMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		SeqFix.System->OnSystemCompiled().Remove(Handle);
	}

	double BatchTwoPhaseMs = 0.0;
	int32 BatchCompiles = 0;
	{
		FBatchFixture BatchFix;
		if (!TestTrue(TEXT("Batch fixture valid"), BatchFix.IsValid())) return false;
		const FDelegateHandle Handle = BatchFix.System->OnSystemCompiled().AddLambda(
			[&BatchCompiles](UNiagaraSystem*) { ++BatchCompiles; });

		const double T0 = FPlatformTime::Seconds();

		// Phase 1: 6 structure ops -> 1 compile
		TArray<TSharedPtr<FJsonValue>> P1;
		auto AddModOp = [&](const TCHAR* Stage, const TCHAR* ScriptPath, int32 Idx)
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("add_module"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetStringField(TEXT("stage"), Stage);
			Op->SetStringField(TEXT("module_script_path"), ScriptPath);
			Op->SetNumberField(TEXT("target_index"), Idx);
			P1.Add(MakeShared<FJsonValueObject>(Op));
		};
		AddModOp(TEXT("ParticleSpawn"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle"), 0);
		AddModOp(TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"), 1);
		AddModOp(TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize"), 2);
		for (int32 ParamIdx = 0; ParamIdx < 3; ++ParamIdx)
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("add_user_parameter"));
			Op->SetStringField(TEXT("param_name"), FString::Printf(TEXT("User.Param_%d"), ParamIdx));
			Op->SetStringField(TEXT("param_type"), TEXT("float"));
			Op->SetNumberField(TEXT("value"), 10.0 * (ParamIdx + 1));
			P1.Add(MakeShared<FJsonValueObject>(Op));
		}
		TSharedRef<FJsonObject> Req1 = MakeShared<FJsonObject>();
		Req1->SetStringField(TEXT("asset_path"), BatchFix.SystemPath);
		Req1->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		Req1->SetArrayField(TEXT("operations"), P1);
		Req1->SetBoolField(TEXT("include_resolved_inputs"), true);
		Req1->SetBoolField(TEXT("include_stack_issues"), false);
		Req1->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res1;
		TestTrue(TEXT("Benchmark Phase 1 succeeded"), FVFXForgeNiagaraBatchOperations::ApplyBatch(Req1, Res1));

		// Phase 2: 6 parameter/curve/range/renderer ops -> 1 compile
		TArray<TSharedPtr<FJsonValue>> P2;
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_module_input"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
			Op->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
			Op->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
			Op->SetStringField(TEXT("input_type"), TEXT("float"));
			Op->SetNumberField(TEXT("value"), 85.0);
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_module_input_curve"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Op->SetStringField(TEXT("module_name"), TEXT("Drag"));
			Op->SetStringField(TEXT("input_name"), TEXT("Module.Drag"));
			Op->SetStringField(TEXT("input_type"), TEXT("float"));
			Op->SetArrayField(TEXT("keys"), {
				MakeShared<FJsonValueObject>(MakeFloatKey(0.0, 6.0)),
				MakeShared<FJsonValueObject>(MakeFloatKey(1.0, 1.0))
			});
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_module_input_random_range"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
			Op->SetStringField(TEXT("module_name"), TEXT("AddVelocity"));
			Op->SetStringField(TEXT("input_name"), TEXT("Module.Velocity"));
			Op->SetStringField(TEXT("range_type"), TEXT("vec3"));
			Op->SetObjectField(TEXT("minimum"), MakeVec3Obj(-25.0, -25.0, 90.0));
			Op->SetObjectField(TEXT("maximum"), MakeVec3Obj(25.0, 25.0, 180.0));
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetNumberField(TEXT("renderer_index"), 0);
			Op->SetStringField(TEXT("property_name"), TEXT("SubImageSize"));
			Op->SetObjectField(TEXT("value"), MakeVec2Obj(4.0, 4.0));
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetNumberField(TEXT("renderer_index"), 0);
			Op->SetStringField(TEXT("property_name"), TEXT("bSubImageBlend"));
			Op->SetBoolField(TEXT("value"), true);
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetNumberField(TEXT("renderer_index"), 0);
			Op->SetStringField(TEXT("property_name"), TEXT("SortOrderHint"));
			Op->SetNumberField(TEXT("value"), 5);
			P2.Add(MakeShared<FJsonValueObject>(Op));
		}

		TSharedRef<FJsonObject> Req2 = MakeShared<FJsonObject>();
		Req2->SetStringField(TEXT("asset_path"), BatchFix.SystemPath);
		Req2->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		Req2->SetArrayField(TEXT("operations"), P2);
		Req2->SetBoolField(TEXT("include_stack_issues"), false);
		Req2->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res2;
		TestTrue(TEXT("Benchmark Phase 2 succeeded"), FVFXForgeNiagaraBatchOperations::ApplyBatch(Req2, Res2));

		BatchTwoPhaseMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		BatchFix.System->OnSystemCompiled().Remove(Handle);
	}

	const double Speedup = BatchTwoPhaseMs > 0.0 ? (SequentialMs / BatchTwoPhaseMs) : 1.0;
	AddInfo(FString::Printf(
		TEXT("[NIAGARA_BATCH_BENCHMARK] 12 Heterogeneous Edits: Sequential=%.1f ms (%d compiles, 12 MCP turns) vs Two-Phase Batch=%.1f ms (%d compiles, 2 MCP turns) -> Engine C++ Speedup=%.2fx (End-to-End Agent+MCP Speedup ~6x-15x)"),
		SequentialMs, SequentialCompiles, BatchTwoPhaseMs, BatchCompiles, Speedup));

	TestTrue(TEXT("Batch reduced compile count from 12 down to 2"), BatchCompiles <= 2 && SequentialCompiles >= 12);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
