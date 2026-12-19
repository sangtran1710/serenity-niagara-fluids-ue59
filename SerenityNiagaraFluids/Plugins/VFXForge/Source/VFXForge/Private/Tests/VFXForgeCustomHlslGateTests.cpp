#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgePythonToolset.h"

namespace
{
TSharedRef<FJsonObject> MakeGenericPlan()
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("target_asset_path"), TEXT("/Game/VFX_QA/M_HlslGate"));
	Input->SetStringField(TEXT("recipe"), TEXT("GenericMaterial"));
	Input->SetStringField(TEXT("visual_class"), TEXT("generic_surface"));
	Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
	Input->SetStringField(TEXT("uv_space"), TEXT("standard_uv"));
	Input->SetStringField(TEXT("topology"), TEXT("surface"));
	Input->SetStringField(TEXT("motion_model"), TEXT("static"));
	Input->SetStringField(TEXT("blend_mode"), TEXT("opaque"));
	return Input;
}

FString ReadStringField(const TSharedPtr<FJsonObject>& Result, const TCHAR* FieldName)
{
	FString Value;
	if (Result.IsValid())
	{
		Result->TryGetStringField(FieldName, Value);
	}
	return Value;
}

/** Creates and approves a plan, returning the plan id or an empty string on failure. */
FString CreateApprovedPlan(FVFXForgeMaterialPlanStore& Store, const TSharedRef<FJsonObject>& Input)
{
	TSharedPtr<FJsonObject> Result;
	if (!Store.CreatePlan(Input, Result))
	{
		return FString();
	}
	const FString PlanId = ReadStringField(Result, TEXT("plan_id"));
	TSharedRef<FJsonObject> ApproveInput = MakeShared<FJsonObject>();
	ApproveInput->SetStringField(TEXT("plan_id"), PlanId);
	if (!Store.ApprovePlan(ApproveInput, Result))
	{
		return FString();
	}
	return PlanId;
}

/** Restores the in-memory Safety opt-in so tests never leave the editor session opted in. */
struct FScopedCustomHlslOptIn
{
	explicit FScopedCustomHlslOptIn(const bool bAllow)
		: Settings(GetMutableDefault<UVFXForgeMcpSettings>())
		, bPrevious(Settings->bAllowCustomHlslFromMcp)
	{
		Settings->bAllowCustomHlslFromMcp = bAllow;
	}

	~FScopedCustomHlslOptIn()
	{
		Settings->bAllowCustomHlslFromMcp = bPrevious;
	}

	UVFXForgeMcpSettings* Settings = nullptr;
	bool bPrevious = false;
};

FString MutationScript(const FString& PlanId, const FString& Body)
{
	// Approved plans only authorize scripts that name their target asset (MakeGenericPlan).
	return FString::Printf(TEXT("# VFXForgeMaterialPlanId: %s\nmat = unreal.load_asset('/Game/VFX_QA/M_HlslGate')\n%s\n"), *PlanId, *Body);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCustomHlslPlanGateTest,
	"VFXForge.MaterialAnalysis.CustomHlslPlanGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCustomHlslPlanGateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	TSharedPtr<FJsonObject> Result;

	{
		// Default off: implementation_mode is optional and falls back to native_graph.
		const FScopedCustomHlslOptIn OptIn(false);

		TestTrue(TEXT("Creates plan without implementation_mode"), Store.CreatePlan(MakeGenericPlan(), Result));
		TestEqual(
			TEXT("Missing implementation_mode defaults to native_graph"),
			ReadStringField(Result, TEXT("implementation_mode")),
			FString(TEXT("native_graph")));

		TSharedRef<FJsonObject> TextureAssisted = MakeGenericPlan();
		TextureAssisted->SetStringField(TEXT("implementation_mode"), TEXT("texture_assisted"));
		TestTrue(TEXT("Accepts texture_assisted mode"), Store.CreatePlan(TextureAssisted, Result));
		TestEqual(
			TEXT("Serializes texture_assisted mode"),
			ReadStringField(Result, TEXT("implementation_mode")),
			FString(TEXT("texture_assisted")));

		TSharedRef<FJsonObject> UnknownMode = MakeGenericPlan();
		UnknownMode->SetStringField(TEXT("implementation_mode"), TEXT("raymarch_magic"));
		TestFalse(TEXT("Rejects unknown implementation_mode"), Store.CreatePlan(UnknownMode, Result));
		TestEqual(
			TEXT("Unknown mode error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("MATERIAL_PLAN_INVALID")));

		TSharedRef<FJsonObject> Hlsl = MakeGenericPlan();
		Hlsl->SetStringField(TEXT("implementation_mode"), TEXT("custom_hlsl"));
		TestFalse(TEXT("Rejects custom_hlsl while setting is off"), Store.CreatePlan(Hlsl, Result));
		TestEqual(
			TEXT("Custom HLSL gate error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("CUSTOM_HLSL_NOT_ALLOWED")));
		TestTrue(
			TEXT("Custom HLSL gate message names the manual opt-in"),
			ReadStringField(Result, TEXT("error_message")).Contains(TEXT("bAllowCustomHlslFromMcp")));
	}

	{
		// Opted in: custom_hlsl plans become creatable and round-trip through get_material_plan.
		const FScopedCustomHlslOptIn OptIn(true);

		TSharedRef<FJsonObject> Hlsl = MakeGenericPlan();
		Hlsl->SetStringField(TEXT("implementation_mode"), TEXT("custom_hlsl"));
		TestTrue(TEXT("Accepts custom_hlsl while setting is on"), Store.CreatePlan(Hlsl, Result));
		const FString PlanId = ReadStringField(Result, TEXT("plan_id"));

		TSharedRef<FJsonObject> GetInput = MakeShared<FJsonObject>();
		GetInput->SetStringField(TEXT("plan_id"), PlanId);
		TestTrue(TEXT("Reads back custom_hlsl plan"), Store.GetPlan(GetInput, Result));
		TestEqual(
			TEXT("Serializes custom_hlsl mode"),
			ReadStringField(Result, TEXT("implementation_mode")),
			FString(TEXT("custom_hlsl")));

		FVFXForgeMaterialPlan Plan;
		TestTrue(TEXT("Plan is retrievable by id"), Store.GetPlanById(PlanId, Plan));
		TestEqual(TEXT("Stored implementation mode"), Plan.ImplementationMode, FString(TEXT("custom_hlsl")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonCustomHlslPreflightTest,
	"VFXForge.Python.CustomHlslPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonCustomHlslPreflightTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore Store;
	const FVFXForgePythonToolset Toolset(&Store);
	TSharedPtr<FJsonObject> Result;

	const FString HlslBody = TEXT("node = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionCustom)");
	const FString NativeBody = TEXT("node = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionPanner)");

	FString NativePlanId;
	FString HlslPlanId;
	{
		const FScopedCustomHlslOptIn OptIn(true);
		NativePlanId = CreateApprovedPlan(Store, MakeGenericPlan());
		TSharedRef<FJsonObject> HlslInput = MakeGenericPlan();
		HlslInput->SetStringField(TEXT("implementation_mode"), TEXT("custom_hlsl"));
		HlslPlanId = CreateApprovedPlan(Store, HlslInput);
	}
	TestFalse(TEXT("Approved native plan id is not empty"), NativePlanId.IsEmpty());
	TestFalse(TEXT("Approved custom_hlsl plan id is not empty"), HlslPlanId.IsEmpty());

	{
		const FScopedCustomHlslOptIn OptIn(false);

		// Read-only Python stays unaffected.
		TestTrue(
			TEXT("Read-only script passes preflight"),
			Toolset.ValidateMaterialMutationScope(TEXT("print(unreal.EditorAssetLibrary.does_asset_exist('/Game/VFX_QA/M_HlslGate'))"), Result));

		// Existing non-HLSL mutation behavior is unchanged.
		TestTrue(
			TEXT("Approved native mutation still passes"),
			Toolset.ValidateMaterialMutationScope(MutationScript(NativePlanId, NativeBody), Result));
		TestFalse(
			TEXT("Native mutation without plan marker still rejected"),
			Toolset.ValidateMaterialMutationScope(NativeBody, Result));
		TestEqual(
			TEXT("Missing plan marker error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("MATERIAL_PLAN_REQUIRED")));
		const FString RecoveryMessage = ReadStringField(Result, TEXT("error_message"));
		TestTrue(TEXT("Missing plan explains create and approve workflow"),
			RecoveryMessage.Contains(TEXT("create_material_plan")) && RecoveryMessage.Contains(TEXT("approve_material_plan")));
		TestTrue(TEXT("Missing plan distinguishes Knowledge analysis from material plan"),
			RecoveryMessage.Contains(TEXT("Knowledge analysis_id")));

		// Custom HLSL fails closed even with an approved custom_hlsl plan.
		TestFalse(
			TEXT("Custom HLSL rejected while setting is off"),
			Toolset.ValidateMaterialMutationScope(MutationScript(HlslPlanId, HlslBody), Result));
		TestEqual(
			TEXT("Custom HLSL preflight error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("CUSTOM_HLSL_NOT_ALLOWED")));
		TestTrue(
			TEXT("Custom HLSL preflight message names the manual opt-in"),
			ReadStringField(Result, TEXT("error_message")).Contains(TEXT("bAllowCustomHlslFromMcp")));

		// MaterialExpressionCustomOutput is a different node type and must not trip the gate.
		TestTrue(
			TEXT("CustomOutput node is not treated as Custom HLSL"),
			Toolset.ValidateMaterialMutationScope(
				MutationScript(
					NativePlanId,
					TEXT("node = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionCustomOutput)")),
				Result));

		// Custom HLSL is gated by the setting before any plan lookup.
		TestFalse(
			TEXT("Custom HLSL without plan marker rejected by setting gate"),
			Toolset.ValidateMaterialMutationScope(HlslBody, Result));
		TestEqual(
			TEXT("Setting gate wins over plan marker check"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("CUSTOM_HLSL_NOT_ALLOWED")));
	}

	{
		const FScopedCustomHlslOptIn OptIn(true);

		TestTrue(
			TEXT("Custom HLSL allowed with approved custom_hlsl plan"),
			Toolset.ValidateMaterialMutationScope(MutationScript(HlslPlanId, HlslBody), Result));

		TestFalse(
			TEXT("Custom HLSL rejected under a native_graph plan"),
			Toolset.ValidateMaterialMutationScope(MutationScript(NativePlanId, HlslBody), Result));
		TestEqual(
			TEXT("Plan mode mismatch error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("CUSTOM_HLSL_PLAN_MODE_MISMATCH")));

		TestFalse(
			TEXT("Custom HLSL still requires an approved plan"),
			Toolset.ValidateMaterialMutationScope(MutationScript(TEXT("material-plan:unknown"), HlslBody), Result));
		TestEqual(
			TEXT("Unapproved plan error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("MATERIAL_PLAN_NOT_APPROVED")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
