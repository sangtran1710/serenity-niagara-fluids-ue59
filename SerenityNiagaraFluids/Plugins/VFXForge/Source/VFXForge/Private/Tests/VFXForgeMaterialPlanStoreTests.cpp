#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialEditSessionStore.h"

namespace
{
TSharedRef<FJsonObject> MakeRingPlan(const FString& TargetPath)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("target_asset_path"), TargetPath);
	Input->SetStringField(TEXT("recipe"), TEXT("ElectricRadialRing2D"));
	Input->SetStringField(TEXT("visual_class"), TEXT("electric_radial_ring_2d"));
	Input->SetStringField(TEXT("representation"), TEXT("camera_facing_plane"));
	Input->SetStringField(TEXT("uv_space"), TEXT("centered_polar"));
	Input->SetStringField(TEXT("topology"), TEXT("hollow_radial_band"));
	Input->SetStringField(TEXT("motion_model"), TEXT("polar_uv_flow"));
	Input->SetStringField(TEXT("blend_mode"), TEXT("additive"));
	Input->SetNumberField(TEXT("instruction_budget"), 120);
	Input->SetNumberField(TEXT("texture_sample_budget"), 3);
	TArray<TSharedPtr<FJsonValue>> ForbiddenOutputs;
	ForbiddenOutputs.Add(MakeShared<FJsonValueString>(TEXT("WorldPositionOffset")));
	Input->SetArrayField(TEXT("forbidden_material_inputs"), ForbiddenOutputs);
	return Input;
}

FString GetPlanId(const TSharedPtr<FJsonObject>& Result)
{
	FString PlanId;
	Result->TryGetStringField(TEXT("plan_id"), PlanId);
	return PlanId;
}

TSharedRef<FJsonObject> MakeParticlePlan(const FString& TargetPath)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("target_asset_path"), TargetPath);
	Input->SetStringField(TEXT("recipe"), TEXT("GenericMaterial"));
	Input->SetStringField(TEXT("visual_class"), TEXT("particle_driven_test"));
	Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
	Input->SetStringField(TEXT("uv_space"), TEXT("standard_uv"));
	Input->SetStringField(TEXT("topology"), TEXT("test_surface"));
	Input->SetStringField(TEXT("motion_model"), TEXT("particle"));
	Input->SetStringField(TEXT("blend_mode"), TEXT("additive"));
	return Input;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPlanAnimationOverrideTest,
	"VFXForge.MaterialAnalysis.PlanAnimationOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPlanAnimationOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> ExplicitFalse = MakeParticlePlan(TEXT("/Game/VFX_QA/M_ExplicitFalse"));
	ExplicitFalse->SetBoolField(TEXT("requires_animation"), false);
	TestTrue(TEXT("Creates explicit-false plan"), Store.CreatePlan(ExplicitFalse, Result));
	TestFalse(TEXT("Explicit false round-trips as false"), Result->GetBoolField(TEXT("requires_animation")));

	TSharedRef<FJsonObject> ExplicitTrue = MakeParticlePlan(TEXT("/Game/VFX_QA/M_ExplicitTrue"));
	ExplicitTrue->SetBoolField(TEXT("requires_animation"), true);
	TestTrue(TEXT("Creates explicit-true plan"), Store.CreatePlan(ExplicitTrue, Result));
	TestTrue(TEXT("Explicit true round-trips as true"), Result->GetBoolField(TEXT("requires_animation")));

	TSharedRef<FJsonObject> Omitted = MakeParticlePlan(TEXT("/Game/VFX_QA/M_Omitted"));
	TestTrue(TEXT("Creates omitted-field plan"), Store.CreatePlan(Omitted, Result));
	TestTrue(TEXT("Omitted field preserves particle-motion default"), Result->GetBoolField(TEXT("requires_animation")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPlanStoreTest,
	"VFXForge.MaterialAnalysis.PlanGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPlanStoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	const FString TargetPath = TEXT("/Game/VFX_QA/M_ElectricRing");

	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Creates a valid draft plan"), Store.CreatePlan(MakeRingPlan(TargetPath), Result));
	const FString PlanId = GetPlanId(Result);
	TestFalse(TEXT("Plan id is not empty"), PlanId.IsEmpty());

	TSharedRef<FJsonObject> ApproveInput = MakeShared<FJsonObject>();
	ApproveInput->SetStringField(TEXT("plan_id"), PlanId);
	TestTrue(TEXT("Approves draft plan"), Store.ApprovePlan(ApproveInput, Result));

	FVFXForgeMaterialEditSession Session;
	Session.TargetAssetPath = TargetPath;
	FVFXForgeMaterialStagedOperation WpoOutput;
	WpoOutput.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	WpoOutput.MaterialInput = TEXT("WorldPositionOffset");
	Session.StagedOperations.Add(WpoOutput);
	TestFalse(TEXT("Rejects forbidden WPO output"), Store.ValidateCommit(PlanId, Session, Result));
	FString ErrorCode;
	Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	TestEqual(TEXT("Forbidden output error code"), ErrorCode, FString(TEXT("MATERIAL_PLAN_REJECTED")));

	Session.StagedOperations.Reset();
	FVFXForgeMaterialStagedOperation ProceduralNoise;
	ProceduralNoise.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	ProceduralNoise.ExpressionType = TEXT("Noise");
	Session.StagedOperations.Add(ProceduralNoise);
	TestFalse(TEXT("Rejects procedural Noise for 2D radial recipe"), Store.ValidateCommit(PlanId, Session, Result));
	Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	TestEqual(TEXT("Forbidden expression error code"), ErrorCode, FString(TEXT("MATERIAL_PLAN_REJECTED")));

	Session.StagedOperations.Reset();
	FVFXForgeMaterialStagedOperation TimeNode;
	TimeNode.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	TimeNode.ExpressionType = TEXT("Time");
	Session.StagedOperations.Add(TimeNode);
	TestTrue(TEXT("Accepts animated plane plan without WPO"), Store.ValidateCommit(PlanId, Session, Result));

	Session.StagedOperations.Reset();
	FVFXForgeMaterialStagedOperation ParticleSubUV;
	ParticleSubUV.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	ParticleSubUV.ExpressionType = TEXT("ParticleSubUV");
	Session.StagedOperations.Add(ParticleSubUV);
	TestTrue(TEXT("Accepts ParticleSubUV as a native animation source"),
		Store.ValidateCommit(PlanId, Session, Result));

	Session.TargetAssetPath = TEXT("/Game/VFX_QA/OtherMaterial");
	TestFalse(TEXT("Rejects plan target mismatch"), Store.ValidateCommit(PlanId, Session, Result));
	Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	TestEqual(TEXT("Target mismatch error code"), ErrorCode, FString(TEXT("MATERIAL_PLAN_TARGET_MISMATCH")));

	TSharedRef<FJsonObject> InvalidPlane = MakeRingPlan(TargetPath);
	InvalidPlane->SetBoolField(TEXT("world_position_offset_allowed"), true);
	TestFalse(TEXT("Rejects plane plan that enables WPO"), Store.CreatePlan(InvalidPlane, Result));
	Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	TestEqual(TEXT("Invalid plane plan error code"), ErrorCode, FString(TEXT("MATERIAL_PLAN_INVALID")));

	return true;
}
