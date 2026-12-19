/**
 * VFXForge Material Workflow Bug Fix Tests
 *
 * Bug 1 – create_material: Verifies the new Material.create_material MCP tool
 *         creates a clean UMaterial, applies blend_mode/shading_model/two_sided,
 *         and immediately opens an edit session.
 *
 * Bug 2 – MaterialInstance analysis_id: Verifies that create_material_instance
 *         and set_material_instance_parameters accept the analysis_id field
 *         injected by the Knowledge Gate schema layer.
 */

#include "CoreMinimal.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialInstanceOperations.h"
#include "VFXForgeToolRegistry.h"

namespace
{
/**
 * Helper: calls HasOnlyFields through the public Create path by passing
 * a minimal valid-ish input with an extra field.  We only need the field
 * validation to run — the actual UObject operations fail later, which is
 * fine because we are testing the field allowlist, not asset creation.
 */
TSharedPtr<FJsonObject> MakeCreateMIInput(const FString& ExtraField)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("parent_material_path"), TEXT("/Engine/EngineMaterials/DefaultMaterial"));
	Input->SetBoolField(TEXT("save_asset"), false);
	Input->SetStringField(TEXT("asset_path"), TEXT("/Game/_VFXForge_QA_Scratch/MI_FieldTest"));
	if (!ExtraField.IsEmpty())
	{
		Input->SetStringField(ExtraField, TEXT("test-analysis-id-001"));
	}
	return Input;
}

TSharedPtr<FJsonObject> MakeSetMIParamsInput(const FString& ExtraField)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), TEXT("/Game/_VFXForge_QA_Scratch/MI_FieldTest"));
	Input->SetBoolField(TEXT("save_asset"), false);
	// Empty scalar array to trigger EMPTY_PARAMETER_BATCH rather than UObject load
	TArray<TSharedPtr<FJsonValue>> Scalars;
	TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
	Item->SetStringField(TEXT("name"), TEXT("Opacity"));
	Item->SetNumberField(TEXT("value"), 0.5);
	Scalars.Add(MakeShared<FJsonValueObject>(Item));
	Input->SetArrayField(TEXT("scalar_parameters"), Scalars);
	if (!ExtraField.IsEmpty())
	{
		Input->SetStringField(ExtraField, TEXT("test-analysis-id-002"));
	}
	return Input;
}

void DiscardScratchMaterial(UMaterial* Material)
{
	if (!Material)
	{
		return;
	}

	UPackage* Package = Material->GetOutermost();
	FAssetRegistryModule::AssetDeleted(Material);
	Material->ClearFlags(RF_Public | RF_Standalone);
	Material->Rename(nullptr, GetTransientPackage(),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Material->MarkAsGarbage();
	if (Package)
	{
		Package->SetDirtyFlag(false);
	}
}
}

// =============================================================================
// Bug 2 – MaterialInstance analysis_id field acceptance
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMIAnalysisIdFieldTest,
	"VFXForge.MaterialWorkflowBugFix.MaterialInstance_AnalysisId_Not_Rejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMIAnalysisIdFieldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// ---- create_material_instance with analysis_id must NOT fail with INVALID_ARGUMENT ----
	{
		TSharedPtr<FJsonObject> Result;
		// Call with analysis_id present.  The Create call may fail for other
		// reasons (ASSET_ALREADY_EXISTS, ASSET_NOT_FOUND for parent, etc.) but
		// it must NOT fail with "Unknown argument field: analysis_id".
		const bool bSuccess = FVFXForgeMaterialInstanceOperations::Create(
			MakeCreateMIInput(TEXT("analysis_id")), Result);

		FString ErrorCode;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
		}

		TestTrue(
			TEXT("create_material_instance with analysis_id does not reject with INVALID_ARGUMENT"),
			ErrorCode != TEXT("INVALID_ARGUMENT"));
	}

	// ---- create_material_instance with an unknown field must still fail ----
	{
		TSharedPtr<FJsonObject> Result;
		const bool bSuccess = FVFXForgeMaterialInstanceOperations::Create(
			MakeCreateMIInput(TEXT("unknown_bogus_field")), Result);

		FString ErrorCode;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
		}

		TestFalse(
			TEXT("create_material_instance with unknown field still fails"),
			bSuccess);
		TestEqual(
			TEXT("unknown field yields INVALID_ARGUMENT"),
			ErrorCode, FString(TEXT("INVALID_ARGUMENT")));
	}

	// ---- set_material_instance_parameters with analysis_id must NOT fail with INVALID_ARGUMENT ----
	{
		TSharedPtr<FJsonObject> Result;
		const bool bSuccess = FVFXForgeMaterialInstanceOperations::SetParameters(
			MakeSetMIParamsInput(TEXT("analysis_id")), Result);

		FString ErrorCode;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
		}

		TestTrue(
			TEXT("set_material_instance_parameters with analysis_id does not reject with INVALID_ARGUMENT"),
			ErrorCode != TEXT("INVALID_ARGUMENT"));
	}

	// ---- set_material_instance_parameters with unknown field must fail ----
	{
		TSharedPtr<FJsonObject> Result;
		const bool bSuccess = FVFXForgeMaterialInstanceOperations::SetParameters(
			MakeSetMIParamsInput(TEXT("unknown_bogus_field")), Result);

		FString ErrorCode;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
		}

		TestFalse(
			TEXT("set_material_instance_parameters with unknown field still fails"),
			bSuccess);
		TestEqual(
			TEXT("unknown field yields INVALID_ARGUMENT"),
			ErrorCode, FString(TEXT("INVALID_ARGUMENT")));
	}

	return true;
}

// =============================================================================
// Bug 1 – create_material tool registration check
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateMaterialRegistrationTest,
	"VFXForge.MaterialWorkflowBugFix.CreateMaterial_Tool_Registration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateMaterialRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Build a registry and register the Material toolset.
	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	Toolset.RegisterTools(Registry);

	// Verify create_material is discoverable.
	const TSharedRef<FJsonObject> Manifest = Registry.GetFullManifest();
	bool bFoundCreateMaterial = false;

	const TArray<TSharedPtr<FJsonValue>>* Toolsets = nullptr;
	if (Manifest->TryGetArrayField(TEXT("toolsets"), Toolsets) && Toolsets)
	{
		for (const TSharedPtr<FJsonValue>& ToolsetValue : *Toolsets)
		{
			const TSharedPtr<FJsonObject>* ToolsetObj = nullptr;
			if (!ToolsetValue.IsValid() || !ToolsetValue->TryGetObject(ToolsetObj) || !ToolsetObj || !ToolsetObj->IsValid())
				continue;
			FString ToolsetName;
			(*ToolsetObj)->TryGetStringField(TEXT("name"), ToolsetName);
			if (ToolsetName != TEXT("Material"))
				continue;

			const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
			if (!(*ToolsetObj)->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
				continue;

			for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
			{
				const TSharedPtr<FJsonObject>* ToolObj = nullptr;
				if (!ToolValue.IsValid() || !ToolValue->TryGetObject(ToolObj) || !ToolObj || !ToolObj->IsValid())
					continue;
				FString ToolName;
				(*ToolObj)->TryGetStringField(TEXT("name"), ToolName);
				if (ToolName == TEXT("create_material"))
				{
					bFoundCreateMaterial = true;

					// Verify schema includes VFX base settings and explicit Niagara usages.
					const TSharedPtr<FJsonObject>* Schema = nullptr;
					if ((*ToolObj)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema && Schema->IsValid())
					{
						const TSharedPtr<FJsonObject>* Props = nullptr;
						if ((*Schema)->TryGetObjectField(TEXT("properties"), Props) && Props && Props->IsValid())
						{
							TestTrue(TEXT("Schema has blend_mode"), (*Props)->HasField(TEXT("blend_mode")));
							TestTrue(TEXT("Schema has shading_model"), (*Props)->HasField(TEXT("shading_model")));
							TestTrue(TEXT("Schema has two_sided"), (*Props)->HasField(TEXT("two_sided")));
							TestTrue(TEXT("Schema has Niagara sprite usage"), (*Props)->HasField(TEXT("used_with_niagara_sprites")));
							TestTrue(TEXT("Schema has Niagara ribbon usage"), (*Props)->HasField(TEXT("used_with_niagara_ribbons")));
							TestTrue(TEXT("Schema has Niagara mesh usage"), (*Props)->HasField(TEXT("used_with_niagara_mesh_particles")));
							TestTrue(TEXT("Schema has asset_path"), (*Props)->HasField(TEXT("asset_path")));
							TestTrue(TEXT("Schema has save_asset"), (*Props)->HasField(TEXT("save_asset")));
						}
					}
					break;
				}
			}
		}
	}

	TestTrue(TEXT("Material toolset contains create_material"), bFoundCreateMaterial);

	// Compare names rather than a bare count, so a failure says which tool appeared or went missing.
	const TSet<FString> ExpectedTools = {
		TEXT("create_material"), TEXT("inspect_material"), TEXT("get_material_editor_context"),
		TEXT("refresh_material_editor_from_asset"), TEXT("inspect_material_region"), TEXT("trace_material_flow"),
		TEXT("begin_material_edit"), TEXT("get_material_edit"), TEXT("cancel_material_edit"),
		TEXT("stage_add_expression"), TEXT("stage_connect_expressions"), TEXT("stage_connect_material_output"),
		TEXT("validate_material_edit"), TEXT("commit_material_edit"),
		TEXT("stage_delete_expression"), TEXT("stage_disconnect_input"), TEXT("stage_set_expression_properties"),
		TEXT("stage_move_expression"), TEXT("get_material_shader_stats"),
		TEXT("stage_add_comment"), TEXT("describe_material_function"),
		TEXT("audit_material_layout"), TEXT("stage_arrange_material_graph"),
		TEXT("stage_set_material_properties"), TEXT("stage_batch_material_graph"),
	};
	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(TEXT("Material"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (TestTrue(TEXT("Material toolset describes its tools"), Description->TryGetArrayField(TEXT("tools"), Tools) && Tools))
	{
		TSet<FString> ActualTools;
		for (const TSharedPtr<FJsonValue>& Tool : *Tools)
		{
			ActualTools.Add(Tool->AsObject()->GetStringField(TEXT("name")));
		}
		for (const FString& Name : ExpectedTools.Difference(ActualTools))
		{
			AddError(FString::Printf(TEXT("Material tool missing: %s"), *Name));
		}
		for (const FString& Name : ActualTools.Difference(ExpectedTools))
		{
			AddError(FString::Printf(TEXT("Unexpected Material tool: %s (add it to ExpectedTools)"), *Name));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCreateMaterialBehaviorTest,
	"VFXForge.MaterialWorkflowBugFix.CreateMaterial_Behavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCreateMaterialBehaviorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	Toolset.RegisterTools(Registry);

	const FString AssetName = FString::Printf(
		TEXT("M_CreateMaterial_%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString PackageName = FString::Printf(
		TEXT("/Game/_VFXForge_QA_Scratch/%s"),
		*AssetName);
	const FString AssetPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);

	auto MakeCreateInput = [&PackageName](const FString& BlendMode)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), PackageName);
		Input->SetBoolField(TEXT("save_asset"), false);
		Input->SetStringField(TEXT("blend_mode"), BlendMode);
		Input->SetStringField(TEXT("shading_model"), TEXT("Unlit"));
		Input->SetBoolField(TEXT("two_sided"), true);
		Input->SetBoolField(TEXT("used_with_niagara_sprites"), true);
		Input->SetBoolField(TEXT("used_with_niagara_ribbons"), true);
		Input->SetBoolField(TEXT("used_with_niagara_mesh_particles"), true);
		Input->SetStringField(TEXT("analysis_id"), TEXT("behavior-test-analysis"));
		return Input;
	};

	TSharedPtr<FJsonObject> Result;
	TestFalse(
		TEXT("Invalid blend mode is rejected"),
		Registry.ExecuteTool(
			TEXT("Material"),
			TEXT("create_material"),
			MakeCreateInput(TEXT("NotABlendMode")),
			Result));
	FString ErrorCode;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	}
	TestEqual(TEXT("Invalid blend mode reports INVALID_ARGUMENT"), ErrorCode, FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> InvalidUsage = MakeCreateInput(TEXT("Additive"));
	InvalidUsage->SetStringField(TEXT("used_with_niagara_sprites"), TEXT("yes"));
	Result.Reset();
	TestFalse(
		TEXT("A non-boolean Niagara usage is rejected"),
		Registry.ExecuteTool(TEXT("Material"), TEXT("create_material"), InvalidUsage, Result));
	ErrorCode.Reset();
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), ErrorCode);
	}
	TestEqual(TEXT("Invalid Niagara usage reports INVALID_ARGUMENT"),
		ErrorCode, FString(TEXT("INVALID_ARGUMENT")));

	Result.Reset();
	const bool bCreated = Registry.ExecuteTool(
		TEXT("Material"),
		TEXT("create_material"),
		MakeCreateInput(TEXT("Additive")),
		Result);
	TestTrue(TEXT("Retry on the same path creates the material"), bCreated);
	TestTrue(TEXT("Create result is valid"), Result.IsValid());

	UMaterial* Material = FindObject<UMaterial>(nullptr, *AssetPath);
	TestNotNull(TEXT("Created UMaterial exists in memory"), Material);
	if (!Material || !Result.IsValid())
	{
		DiscardScratchMaterial(Material);
		return false;
	}

	TestEqual(TEXT("Blend mode is Additive"), Material->BlendMode, BLEND_Additive);
	TestTrue(TEXT("Shading model is Unlit"), Material->GetShadingModels().HasShadingModel(MSM_Unlit));
	TestTrue(TEXT("Material is two-sided"), Material->TwoSided != 0);
	TestTrue(TEXT("Material compiles for Niagara sprites"), Material->GetUsageByFlag(MATUSAGE_NiagaraSprites));
	TestTrue(TEXT("Material compiles for Niagara ribbons"), Material->GetUsageByFlag(MATUSAGE_NiagaraRibbons));
	TestTrue(TEXT("Material compiles for Niagara meshes"), Material->GetUsageByFlag(MATUSAGE_NiagaraMeshParticles));

	TSharedRef<FJsonObject> InspectInput = MakeShared<FJsonObject>();
	InspectInput->SetStringField(TEXT("asset_path"), AssetPath);
	InspectInput->SetNumberField(TEXT("max_nodes"), 32);
	TSharedPtr<FJsonObject> InspectResult;
	TestTrue(
		TEXT("Created material can be inspected"),
		Registry.ExecuteTool(TEXT("Material"), TEXT("inspect_material"), InspectInput, InspectResult));
	double ExpressionCount = -1.0;
	bool bInspectedSpriteUsage = false;
	bool bInspectedRibbonUsage = false;
	bool bInspectedMeshUsage = false;
	if (InspectResult.IsValid())
	{
		InspectResult->TryGetNumberField(TEXT("expression_count"), ExpressionCount);
		InspectResult->TryGetBoolField(TEXT("used_with_niagara_sprites"), bInspectedSpriteUsage);
		InspectResult->TryGetBoolField(TEXT("used_with_niagara_ribbons"), bInspectedRibbonUsage);
		InspectResult->TryGetBoolField(TEXT("used_with_niagara_mesh_particles"), bInspectedMeshUsage);
	}
	TestEqual(TEXT("Created material graph is empty"), ExpressionCount, 0.0);
	TestTrue(TEXT("Inspector reports Niagara sprite usage"), bInspectedSpriteUsage);
	TestTrue(TEXT("Inspector reports Niagara ribbon usage"), bInspectedRibbonUsage);
	TestTrue(TEXT("Inspector reports Niagara mesh usage"), bInspectedMeshUsage);

	FString SessionId;
	Result->TryGetStringField(TEXT("edit_session_id"), SessionId);
	TestFalse(TEXT("Create result contains an edit session"), SessionId.IsEmpty());
	if (!SessionId.IsEmpty())
	{
		TSharedRef<FJsonObject> CancelInput = MakeShared<FJsonObject>();
		CancelInput->SetStringField(TEXT("edit_session_id"), SessionId);
		CancelInput->SetStringField(TEXT("analysis_id"), TEXT("behavior-test-analysis"));
		TSharedPtr<FJsonObject> CancelResult;
		TestTrue(
			TEXT("Created edit session can be cancelled"),
			Registry.ExecuteTool(TEXT("Material"), TEXT("cancel_material_edit"), CancelInput, CancelResult));
	}

	DiscardScratchMaterial(Material);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialCommentInspectionTest,
	"VFXForge.MaterialWorkflowBugFix.InspectMaterial_EditorComments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialCommentInspectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString AssetName = FString::Printf(
		TEXT("M_CommentInspection_%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString PackageName = FString::Printf(TEXT("/Game/_VFXForge_QA_Scratch/%s"), *AssetName);
	const FString AssetPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	UPackage* Package = CreatePackage(*PackageName);
	UMaterial* Material = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone);
	TestNotNull(TEXT("Scratch material was created"), Material);
	if (!Material)
	{
		return false;
	}

	UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(Material);
	Comment->Material = Material;
	Comment->MaterialExpressionGuid = FGuid::NewGuid();
	Comment->Text = TEXT("GPT: preserve this POM reference plane");
	Comment->MaterialExpressionEditorX = -640;
	Comment->MaterialExpressionEditorY = 320;
	Comment->SizeX = 720;
	Comment->SizeY = 240;
	Comment->FontSize = 26;
	Comment->CommentColor = FLinearColor(0.1f, 0.2f, 0.3f, 0.8f);
	Comment->bCommentBubbleVisible_InDetailsPanel = true;
	Comment->bColorCommentBubble = true;
	Comment->bGroupMode = false;
	Material->GetExpressionCollection().AddComment(Comment);

	TSharedPtr<FJsonObject> Result;
	const bool bInspected = FVFXForgeMaterialInspection::Inspect(AssetPath, 32, Result);
	TestTrue(TEXT("Material with an editor comment can be inspected"), bInspected);
	TestTrue(TEXT("Inspection result is valid"), Result.IsValid());
	if (!bInspected || !Result.IsValid())
	{
		DiscardScratchMaterial(Material);
		return false;
	}

	double CommentCount = 0.0;
	double ReturnedCommentCount = 0.0;
	bool bCommentsTruncated = true;
	Result->TryGetNumberField(TEXT("comment_count"), CommentCount);
	Result->TryGetNumberField(TEXT("returned_comment_count"), ReturnedCommentCount);
	Result->TryGetBoolField(TEXT("comments_truncated"), bCommentsTruncated);
	TestEqual(TEXT("Inspector reports one editor comment"), CommentCount, 1.0);
	TestEqual(TEXT("Inspector returns one editor comment"), ReturnedCommentCount, 1.0);
	TestFalse(TEXT("Comment result is not truncated"), bCommentsTruncated);

	const TArray<TSharedPtr<FJsonValue>>* Comments = nullptr;
	TestTrue(TEXT("Inspector returns a comments array"), Result->TryGetArrayField(TEXT("comments"), Comments));
	if (Comments && Comments->Num() == 1)
	{
		const TSharedPtr<FJsonObject>* CommentObject = nullptr;
		TestTrue(TEXT("Comment entry is an object"), (*Comments)[0]->TryGetObject(CommentObject));
		if (CommentObject && CommentObject->IsValid())
		{
			FString Text;
			double EditorX = 0.0;
			double SizeX = 0.0;
			bool bGroupMode = true;
			(*CommentObject)->TryGetStringField(TEXT("text"), Text);
			(*CommentObject)->TryGetNumberField(TEXT("editor_x"), EditorX);
			(*CommentObject)->TryGetNumberField(TEXT("size_x"), SizeX);
			(*CommentObject)->TryGetBoolField(TEXT("group_mode"), bGroupMode);
			TestEqual(TEXT("Comment text is preserved"), Text, Comment->Text);
			TestEqual(TEXT("Comment editor X is preserved"), EditorX, -640.0);
			TestEqual(TEXT("Comment width is preserved"), SizeX, 720.0);
			TestFalse(TEXT("Comment group mode is preserved"), bGroupMode);
			TestTrue(TEXT("Comment has a stable handle"), (*CommentObject)->HasField(TEXT("comment_handle")));
			TestTrue(TEXT("Comment color is returned"), (*CommentObject)->HasField(TEXT("color")));
		}
	}

	DiscardScratchMaterial(Material);
	return true;
}

// =============================================================================
// Bug 3 – Duplicate MaterialExpressionGuid must not be reported as a stable
//         handle, and a mutation targeting an ambiguous handle must be refused
//         before the asset is touched.
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialDuplicateHandleTest,
	"VFXForge.MaterialWorkflowBugFix.DuplicateExpressionGuid_Refused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialDuplicateHandleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString AssetName = FString::Printf(TEXT("M_DupGuid_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString PackageName = FString::Printf(TEXT("/Game/_VFXForge_QA_Scratch/%s"), *AssetName);
	const FString AssetPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	UPackage* Package = CreatePackage(*PackageName);
	UMaterial* Material = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone);
	TestNotNull(TEXT("Scratch material was created"), Material);
	if (!Material) return false;

	// Two distinct expressions deliberately sharing ONE GUID — the exact data
	// condition observed on M_ELEM03_ParticleSubUV.
	const FGuid SharedGuid = FGuid::NewGuid();
	const FString SharedHandle = FString::Printf(TEXT("material-expression:%s"), *SharedGuid.ToString());

	UMaterialExpressionMultiply* NodeA = NewObject<UMaterialExpressionMultiply>(Material);
	NodeA->Material = Material;
	NodeA->MaterialExpressionGuid = SharedGuid;
	NodeA->MaterialExpressionEditorX = -100;
	NodeA->MaterialExpressionEditorY = 0;
	Material->GetExpressionCollection().AddExpression(NodeA);

	UMaterialExpressionMultiply* NodeB = NewObject<UMaterialExpressionMultiply>(Material);
	NodeB->Material = Material;
	NodeB->MaterialExpressionGuid = SharedGuid;
	NodeB->MaterialExpressionEditorX = 200;
	NodeB->MaterialExpressionEditorY = 300;
	Material->GetExpressionCollection().AddExpression(NodeB);

	// --- Inspection recognises the collision ---
	TSharedPtr<FJsonObject> Inspect;
	const bool bInspected = FVFXForgeMaterialInspection::Inspect(AssetPath, 32, Inspect);
	TestTrue(TEXT("Duplicate-GUID material inspects"), bInspected && Inspect.IsValid());
	if (!bInspected || !Inspect.IsValid()) { DiscardScratchMaterial(Material); return false; }

	double AmbiguousCount = 0.0;
	Inspect->TryGetNumberField(TEXT("ambiguous_handle_count"), AmbiguousCount);
	TestEqual(TEXT("Inspector reports one ambiguous handle"), AmbiguousCount, 1.0);

	const TArray<TSharedPtr<FJsonValue>>* Expressions = nullptr;
	TestTrue(TEXT("Inspector returns expressions"), Inspect->TryGetArrayField(TEXT("expressions"), Expressions));
	int32 SharedHandleNodes = 0;
	int32 StableAmongShared = 0;
	if (Expressions)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Expressions)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Value->TryGetObject(Obj) || !Obj) continue;
			FString Handle;
			(*Obj)->TryGetStringField(TEXT("node_handle"), Handle);
			if (Handle == SharedHandle)
			{
				++SharedHandleNodes;
				bool bStable = false;
				(*Obj)->TryGetBoolField(TEXT("handle_is_stable"), bStable);
				if (bStable) ++StableAmongShared;
				TestTrue(TEXT("Ambiguous node exposes object_path"), (*Obj)->HasField(TEXT("object_path")));
			}
		}
	}
	// Both colliding nodes are present in the result...
	TestEqual(TEXT("Both colliding nodes appear in inspection"), SharedHandleNodes, 2);
	// ...and neither is marked stable by the shared GUID.
	TestEqual(TEXT("No colliding node is marked stable"), StableAmongShared, 0);

	// --- Mutation through the ambiguous handle is refused before any change ---
	const int32 ExprCountBefore = Material->GetExpressionCollection().Expressions.Num();

	FVFXForgeMaterialEditSession Session;
	Session.TargetAssetPath = AssetPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	FVFXForgeMaterialStagedOperation Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Op.SourceRef = SharedHandle; // target the ambiguous handle as the source of a connection
	Op.OutputIndex = 0;
	Op.MaterialInput = TEXT("EmissiveColor");
	Session.StagedOperations.Add(Op);

	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Session, Validation);
	TestTrue(TEXT("Validation result is valid object"), Validation.IsValid());
	bool bValid = true;
	if (Validation.IsValid()) Validation->TryGetBoolField(TEXT("valid"), bValid);
	TestFalse(TEXT("Edit against an ambiguous handle is not valid"), bValid);

	bool bFoundAmbiguityError = false;
	const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
	if (Validation.IsValid() && Validation->TryGetArrayField(TEXT("errors"), Errors) && Errors)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Errors)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Value->TryGetObject(Obj) || !Obj) continue;
			FString Code;
			(*Obj)->TryGetStringField(TEXT("code"), Code);
			if (Code == TEXT("AMBIGUOUS_TARGET_HANDLE")) bFoundAmbiguityError = true;
		}
	}
	TestTrue(TEXT("Refusal uses AMBIGUOUS_TARGET_HANDLE"), bFoundAmbiguityError);

	// --- Nothing changed after the refusal ---
	const int32 ExprCountAfter = Material->GetExpressionCollection().Expressions.Num();
	TestEqual(TEXT("Expression count unchanged after refusal"), ExprCountAfter, ExprCountBefore);
	TestTrue(TEXT("Node A still carries the shared GUID"), NodeA->MaterialExpressionGuid == SharedGuid);
	TestTrue(TEXT("Node B still carries the shared GUID"), NodeB->MaterialExpressionGuid == SharedGuid);

	DiscardScratchMaterial(Material);
	return true;
}
