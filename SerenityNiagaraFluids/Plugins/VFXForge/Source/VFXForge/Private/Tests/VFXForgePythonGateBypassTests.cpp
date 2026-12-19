#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgePythonToolset.h"

// Regression coverage for execute_python static gates:
//  - reflection-probe stripping must not hide real calls (getattr, nested hasattr/dir);
//  - an approved material plan authorizes only scripts that name its own target asset;
//  - the plan marker is read from one comment line only.

namespace
{
const TCHAR* const GateTarget = TEXT("/Game/VFX_QA/M_PyGate");

TSharedRef<FJsonObject> MakeGatePlanInput(const FString& TargetPath)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("target_asset_path"), TargetPath);
	Input->SetStringField(TEXT("recipe"), TEXT("GenericMaterial"));
	Input->SetStringField(TEXT("visual_class"), TEXT("generic_surface"));
	Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
	Input->SetStringField(TEXT("uv_space"), TEXT("standard_uv"));
	Input->SetStringField(TEXT("topology"), TEXT("surface"));
	Input->SetStringField(TEXT("motion_model"), TEXT("static"));
	Input->SetStringField(TEXT("blend_mode"), TEXT("opaque"));
	return Input;
}

FString GateErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

FString ApproveGatePlan(FVFXForgeMaterialPlanStore& Store, const FString& TargetPath)
{
	TSharedPtr<FJsonObject> Result;
	if (!Store.CreatePlan(MakeGatePlanInput(TargetPath), Result) || !Result.IsValid())
	{
		return FString();
	}
	FString PlanId;
	Result->TryGetStringField(TEXT("plan_id"), PlanId);
	TSharedRef<FJsonObject> Approve = MakeShared<FJsonObject>();
	Approve->SetStringField(TEXT("plan_id"), PlanId);
	return Store.ApprovePlan(Approve, Result) ? PlanId : FString();
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonProbeStripBypassTest,
	"VFXForge.Python.GateBypass.ProbeStripping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonProbeStripBypassTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	const FVFXForgePythonToolset Toolset(&Store);
	TSharedPtr<FJsonObject> Result;

	// Read-only probes keep passing (the original false-positive fix).
	TestTrue(TEXT("Plain hasattr probe is read-only"),
		Toolset.ValidateMaterialMutationScope(TEXT("print(hasattr(unreal, 'MaterialEditingLibrary'))"), Result));
	TestTrue(TEXT("Plain dir probe is read-only"),
		Toolset.ValidateMaterialMutationScope(TEXT("print([n for n in dir(unreal.MaterialEditingLibrary)])"), Result));

	// getattr returns the attribute, so it is never stripped.
	TestFalse(TEXT("Nested getattr call reaches the material gate"),
		Toolset.ValidateMaterialMutationScope(
			TEXT("f = getattr(getattr(unreal, \"MaterialEditingLibrary\"), \"create_material_expression\")\nf(mat, unreal.MaterialExpressionConstant, 0, 0)"),
			Result));
	TestEqual(TEXT("getattr bypass error code"), GateErrorCode(Result), FString(TEXT("MATERIAL_PLAN_REQUIRED")));

	// Arguments of hasattr/dir are evaluated; a nested call must stay visible.
	TestFalse(TEXT("Call nested in hasattr is not stripped"),
		Toolset.ValidateMaterialMutationScope(
			TEXT("hasattr(unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant), 'x')"),
			Result));
	TestFalse(TEXT("Call nested in dir is not stripped"),
		Toolset.ValidateMaterialMutationScope(
			TEXT("dir(unreal.MaterialEditingLibrary.recompile_material(mat))"),
			Result));

	// Rebinding the probe name disables stripping entirely.
	TestFalse(TEXT("Rebound hasattr is not trusted"),
		Toolset.ValidateMaterialMutationScope(
			TEXT("hasattr = getattr\nlib = hasattr(unreal, 'MaterialEditingLibrary')\nlib.do_edit(mat)"),
			Result));

	// Word boundary: os.listdir(...) is not the dir builtin.
	TestFalse(TEXT("listdir is not treated as a dir probe"),
		Toolset.ValidateMaterialMutationScope(
			TEXT("os.listdir(unreal.MaterialEditingLibrary.get_path(mat))"),
			Result));

	// The lifecycle guard shares the stripper and must see getattr too.
	TestFalse(TEXT("reload_packages through getattr is rejected"),
		Toolset.ValidateEditorLifecycleSafety(
			TEXT("getattr(unreal.EditorLoadingAndSavingUtils, \"reload_packages\")([pkg])"),
			Result));
	TestEqual(TEXT("Lifecycle error code"), GateErrorCode(Result), FString(TEXT("UNSAFE_EDITOR_LIFECYCLE_OPERATION")));
	TestTrue(TEXT("hasattr probe for reload_packages stays allowed"),
		Toolset.ValidateEditorLifecycleSafety(
			TEXT("print(hasattr(unreal.EditorLoadingAndSavingUtils, 'reload_packages'))"),
			Result));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonPlanTargetBindingTest,
	"VFXForge.Python.GateBypass.PlanTargetBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonPlanTargetBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	const FVFXForgePythonToolset Toolset(&Store);
	TSharedPtr<FJsonObject> Result;

	const FString PlanId = ApproveGatePlan(Store, GateTarget);
	const FString OtherPlanId = ApproveGatePlan(Store, TEXT("/Game/VFX_QA/M_PyGateOther"));
	if (!TestFalse(TEXT("Plan approved"), PlanId.IsEmpty()) || !TestFalse(TEXT("Second plan approved"), OtherPlanId.IsEmpty()))
	{
		return false;
	}
	const FString Edit = TEXT("unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant)");
	auto Script = [&](const FString& Id, const FString& Path)
	{
		return FString::Printf(TEXT("# VFXForgeMaterialPlanId: %s\nmat = unreal.load_asset('%s')\n%s\n"), *Id, *Path, *Edit);
	};

	TestTrue(TEXT("Script naming the plan target passes"),
		Toolset.ValidateMaterialMutationScope(Script(PlanId, GateTarget), Result));
	TestTrue(TEXT("Object path form of the target passes"),
		Toolset.ValidateMaterialMutationScope(Script(PlanId, TEXT("/Game/VFX_QA/M_PyGate.M_PyGate")), Result));

	TestFalse(TEXT("Plan does not authorize a different material"),
		Toolset.ValidateMaterialMutationScope(Script(PlanId, TEXT("/Game/VFX_QA/M_Unplanned")), Result));
	TestEqual(TEXT("Target mismatch code"), GateErrorCode(Result), FString(TEXT("MATERIAL_PLAN_TARGET_NOT_REFERENCED")));

	TestFalse(TEXT("Prefix of the target path does not count"),
		Toolset.ValidateMaterialMutationScope(Script(PlanId, TEXT("/Game/VFX_QA/M_PyGate_B")), Result));

	TestFalse(TEXT("Target named only in a comment does not count"),
		Toolset.ValidateMaterialMutationScope(
			FString::Printf(TEXT("# VFXForgeMaterialPlanId: %s\n# edits /Game/VFX_QA/M_PyGate\nmat = unreal.load_asset(path)\n%s\n"), *PlanId, *Edit),
			Result));

	TestFalse(TEXT("Two plan markers are ambiguous"),
		Toolset.ValidateMaterialMutationScope(
			FString::Printf(TEXT("# VFXForgeMaterialPlanId: %s\n# VFXForgeMaterialPlanId: %s\nmat = unreal.load_asset('%s')\n%s\n"), *OtherPlanId, *PlanId, GateTarget, *Edit),
			Result));
	TestEqual(TEXT("Ambiguous plan code"), GateErrorCode(Result), FString(TEXT("MATERIAL_PLAN_AMBIGUOUS")));

	TestFalse(TEXT("Marker inside a string literal is ignored"),
		Toolset.ValidateMaterialMutationScope(
			FString::Printf(TEXT("note = 'VFXForgeMaterialPlanId: %s'\nmat = unreal.load_asset('%s')\n%s\n"), *PlanId, GateTarget, *Edit),
			Result));
	TestEqual(TEXT("String marker is not a plan"), GateErrorCode(Result), FString(TEXT("MATERIAL_PLAN_REQUIRED")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
