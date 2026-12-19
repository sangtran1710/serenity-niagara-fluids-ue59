#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionComment.h"
#include "VFXForgeMaterialLayout.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "VFXForgeVisualProbeOperations.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Dom/JsonObject.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionPreviewTest,
    "VFXForge.Material.Extraction.TransientPreview",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionPreviewTest::RunTest(const FString&)
{
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/ExtractionPreview_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UMaterial* M = NewObject<UMaterial>(Package, TEXT("M_Probe"), RF_Public | RF_Standalone);
    auto AddNode = [&](UClass* Class)
    {
        UMaterialExpression* E = NewObject<UMaterialExpression>(M, Class);
        E->Material = M; E->MaterialExpressionGuid = FGuid::NewGuid();
        M->GetExpressionCollection().AddExpression(E); return E;
    };
    auto* Parameter = CastChecked<UMaterialExpressionScalarParameter>(AddNode(UMaterialExpressionScalarParameter::StaticClass()));
    Parameter->ParameterName = TEXT("Intensity"); Parameter->DefaultValue = 2.5f;
    auto* Color = CastChecked<UMaterialExpressionConstant3Vector>(AddNode(UMaterialExpressionConstant3Vector::StaticClass()));
    Color->Constant = FLinearColor(1.f, .5f, .2f);
    auto* Product = CastChecked<UMaterialExpressionMultiply>(AddNode(UMaterialExpressionMultiply::StaticClass()));
    Product->A.Expression = Parameter; Product->B.Expression = Color;
    auto* Sum = CastChecked<UMaterialExpressionAdd>(AddNode(UMaterialExpressionAdd::StaticClass()));
    Sum->A.Expression = Product; Sum->B.Expression = nullptr; Sum->ConstB = 0.37f;
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression = Sum;
    M->GetExpressionInputForProperty(MP_Opacity)->Expression = Product;
    M->GetExpressionInputForProperty(MP_Opacity)->Mask = 1;
    M->GetExpressionInputForProperty(MP_Opacity)->MaskR = 1;
    M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Translucent;
    auto* Comment=NewObject<UMaterialExpressionComment>(M);
    Comment->Material=M;Comment->MaterialExpressionGuid=FGuid::NewGuid();Comment->Text=TEXT("Source controls");
    Comment->MaterialExpressionEditorX=-100;Comment->MaterialExpressionEditorY=-100;Comment->SizeX=1000;Comment->SizeY=1000;
    M->GetExpressionCollection().AddComment(Comment);
    const FString Before = FVFXForgeMaterialInspection::BuildGraphFingerprint(*M);
    const bool Dirty = Package->IsDirty();
    FVFXForgeFunctionExtractionPlan Plan; FVFXForgeFunctionExtractionPreview Preview;
    FString Code, Message;
    const FString Destination = FString::Printf(TEXT("/Game/ExtractionPreview_%s/MF_LightResponse"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
    const TArray<FGuid> Selection = {Parameter->MaterialExpressionGuid, Product->MaterialExpressionGuid, Sum->MaterialExpressionGuid};
    TestTrue(TEXT("Plan multiple-output region"), FVFXForgeMaterialFunctionExtraction::Analyze(*M, Selection, FGuid(), Destination, Plan, Code, Message));
    if (!TestTrue(TEXT("Build owned transient copies: ") + Code + TEXT(" ") + Message,
        FVFXForgeMaterialFunctionExtraction::BuildPreview(*M, Plan, Preview, Code, Message))) return false;
    TestEqual(TEXT("Source fingerprint preserved"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*M), Before);
    TestEqual(TEXT("Source dirty state preserved"), Package->IsDirty(), Dirty);
    TestTrue(TEXT("No saved package"), Preview.Material->GetOutermost() == GetTransientPackage()
        && Preview.Function->GetOutermost() == GetTransientPackage());
    TestFalse(TEXT("No compile certification from graph copy"), Preview.Report->GetBoolField(TEXT("compile_verified")));
    TestFalse(TEXT("No visual certification from graph copy"), Preview.Report->GetBoolField(TEXT("visual_equivalence_verified")));
    UMaterialExpressionMaterialFunctionCall* Call = nullptr;
    UMaterialExpressionScalarParameter* Retained = nullptr;
    for (UMaterialExpression* E : Preview.Material->GetExpressionCollection().Expressions)
    {
        if (auto* C = Cast<UMaterialExpressionMaterialFunctionCall>(E)) Call = C;
        if (auto* P = Cast<UMaterialExpressionScalarParameter>(E)) Retained = P;
    }
    TestNotNull(TEXT("Replacement function call"), Call);
    TestNotNull(TEXT("Parameter remains in source candidate"), Retained);
    if (!Call || !Retained) return false;
    TestEqual(TEXT("Parameter name preserved"), Retained->ParameterName, Parameter->ParameterName);
    TestEqual(TEXT("Parameter default preserved"), Retained->DefaultValue, Parameter->DefaultValue);
    TestEqual(TEXT("Parameter identity preserved"), Retained->MaterialExpressionGuid, Parameter->MaterialExpressionGuid);
    TestEqual(TEXT("Two native function inputs"), Call->FunctionInputs.Num(), 2);
    TestEqual(TEXT("Two native function outputs"), Call->FunctionOutputs.Num(), 2);
    TestTrue(TEXT("Material root rewired to function"), Preview.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Expression == Call);
    TestEqual(TEXT("Opacity consumer mask preserved"), Preview.Material->GetExpressionInputForProperty(MP_Opacity)->MaskR, 1);
    int32 ParametersInside = 0;
    UMaterialExpressionAdd* CopiedSum = nullptr;
    for (UMaterialExpression* E : Preview.Function->GetExpressionCollection().Expressions)
    {
        ParametersInside += E->IsA<UMaterialExpressionScalarParameter>() ? 1 : 0;
        if (auto* S = Cast<UMaterialExpressionAdd>(E)) CopiedSum = S;
    }
    TestEqual(TEXT("No extracted adjustable parameter"), ParametersInside, 0);
    TestNotNull(TEXT("Copied arithmetic node"), CopiedSum);
    if (CopiedSum)
    {
        TestEqual(TEXT("Disconnected arithmetic default preserved"), CopiedSum->ConstB, Sum->ConstB);
        TestNull(TEXT("Disconnected input remains disconnected"), CopiedSum->B.Expression);
    }
    for (auto& Pin : Call->FunctionInputs)
        TestTrue(TEXT("Native input points at candidate not original graph"), Pin.Input.Expression && Pin.Input.Expression->GetOuter() == Preview.Material.Get());
    TestTrue(TEXT("Function layout passed existing numeric gate"), Preview.Report->GetObjectField(TEXT("function_layout"))->GetBoolField(TEXT("layout_checks_passed")));
    TestTrue(TEXT("Material layout passed existing numeric gate"), Preview.Report->GetObjectField(TEXT("material_layout"))->GetBoolField(TEXT("layout_checks_passed")));
    TestTrue(TEXT("Material root reserves the rightmost output"),Preview.Report->GetObjectField(TEXT("material_layout"))->GetBoolField(TEXT("root_output_checks_passed")));
    for(UMaterialExpression* E:Preview.Material->GetExpressionCollection().Expressions)
        TestTrue(TEXT("Root is beyond every estimated expression rectangle"),int64(Preview.Material->EditorX)>int64(E->MaterialExpressionEditorX)+FVFXForgeMaterialLayout::EstimateNodeSize(*E,E->bCollapsed).X);
    TestEqual(TEXT("Original authored comment text preserved"),Comment->Text,FString(TEXT("Source controls")));
    TestEqual(TEXT("Original comment position not modified by preview"),Comment->MaterialExpressionEditorX,-100);
    const FString FirstSignature = Preview.CandidateFingerprint;
    FVFXForgeFunctionExtractionPreview Second;
    TestTrue(TEXT("Same plan can build a second owned preview"), FVFXForgeMaterialFunctionExtraction::BuildPreview(*M, Plan, Second, Code, Message));
    TestTrue(TEXT("Native candidate compilation: ") + Code + TEXT(" ") + Message,
        FVFXForgeMaterialFunctionExtraction::ValidatePreviewCompilation(*M, Preview, Code, Message));
    TestTrue(TEXT("Compile evidence recorded"), Preview.Report->GetBoolField(TEXT("compile_verified")));
    TestFalse(TEXT("Compile does not certify visual equivalence"), Preview.Report->GetBoolField(TEXT("visual_equivalence_verified")));
    TestTrue(TEXT("Rendered baseline/candidate comparison: ") + Code + TEXT(" ") + Message,
        FVFXForgeMaterialFunctionExtraction::ValidatePreviewAppearance(*M, Preview, Code, Message));
    TestTrue(TEXT("Scoped appearance evidence recorded"), Preview.Report->GetBoolField(TEXT("visual_equivalence_verified")));
    if (Preview.Report->HasField(TEXT("appearance_comparison")))
        AddInfo(TEXT("Extraction appearance evidence: ") + Preview.Report->GetObjectField(TEXT("appearance_comparison"))->GetStringField(TEXT("before_path"))
            + TEXT(" -> ") + Preview.Report->GetObjectField(TEXT("appearance_comparison"))->GetStringField(TEXT("after_path")));
    TStrongObjectPtr<UMaterialInstanceConstant> BeforeInstance(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    TStrongObjectPtr<UMaterialInstanceConstant> AfterInstance(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    BeforeInstance->SetParentEditorOnly(Preview.BaselineMaterial.Get());
    AfterInstance->SetParentEditorOnly(Preview.Material.Get());
    const FMaterialParameterInfo Intensity(TEXT("Intensity"));
    BeforeInstance->SetScalarParameterValueEditorOnly(Intensity, 0.08f);
    AfterInstance->SetScalarParameterValueEditorOnly(Intensity, 0.08f);
    BeforeInstance->PostEditChange(); AfterInstance->PostEditChange();
    float BeforeValue = 0.f, AfterValue = 0.f;
    TestTrue(TEXT("Baseline instance resolves override"), BeforeInstance->GetScalarParameterValue(Intensity, BeforeValue));
    TestTrue(TEXT("Candidate instance resolves override"), AfterInstance->GetScalarParameterValue(Intensity, AfterValue));
    TestEqual(TEXT("Inherited override preserved"), BeforeValue, AfterValue);
    TSharedPtr<FJsonObject> InstanceComparison;
    TestTrue(TEXT("Instances rendered with same overrides"), FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(*BeforeInstance.Get(), *AfterInstance.Get(), InstanceComparison));
    TestTrue(TEXT("Instance pixels match"), InstanceComparison.IsValid() && InstanceComparison->GetBoolField(TEXT("equivalent")));
    AfterInstance->SetScalarParameterValueEditorOnly(Intensity, 0.9f);
    AfterInstance->PostEditChange();
    TSharedPtr<FJsonObject> DifferentComparison;
    TestTrue(TEXT("Discriminator render completed"), FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(*BeforeInstance.Get(), *AfterInstance.Get(), DifferentComparison));
    TestFalse(TEXT("Renderer detects intentionally different override, not default fallback equality"), DifferentComparison.IsValid() && DifferentComparison->GetBoolField(TEXT("equivalent")));
    FVFXForgeMaterialEditSessionStore Store;
    FString SessionId;
    TestTrue(TEXT("Fresh edit session created"), Store.Create(M->GetPathName(), FVFXForgeMaterialInspection::BuildGraphFingerprint(*M), SessionId));
    TSharedPtr<FVFXForgeFunctionExtractionPreview> StoredPreview = MakeShared<FVFXForgeFunctionExtractionPreview>(MoveTemp(Second));
    TestTrue(TEXT("Extraction staged in existing session store"), Store.SetExtractionPlan(SessionId, Plan, StoredPreview, Code));
    FString CompetingSession;
    TestTrue(TEXT("Second bounded session created"),Store.Create(M->GetPathName(),FVFXForgeMaterialInspection::BuildGraphFingerprint(*M),CompetingSession));
    TestFalse(TEXT("Same Function destination reserved across active sessions"),Store.SetExtractionPlan(CompetingSession,Plan,StoredPreview,Code));
    TestEqual(TEXT("Destination reservation refusal"),Code,FString(TEXT("EXTRACTION_DESTINATION_RESERVED")));
    FVFXForgeMaterialStagedOperation MixedEdit;
    TestFalse(TEXT("Mixed edit refused after extraction"), Store.AddOperation(SessionId, MixedEdit, Code));
    TestEqual(TEXT("Extraction session lock code"), Code, FString(TEXT("EXTRACTION_SESSION_LOCKED")));
    FVFXForgeMaterialEditSession StoredSession;
    TestTrue(TEXT("Stored session readable"), Store.Get(SessionId, StoredSession));
    TSharedPtr<FJsonObject> CommitResult;
    TestFalse(TEXT("Single-asset committer cannot apply extraction"), FVFXForgeMaterialEditCommitter::Commit(StoredSession, true, CommitResult));
    TestEqual(TEXT("Unverified commit refused explicitly"), CommitResult->GetStringField(TEXT("error_code")), FString(TEXT("EXTRACTION_COMMIT_NOT_VERIFIED")));
    TestTrue(TEXT("Cancellation releases Function destination reservation"),Store.Cancel(SessionId,StoredSession));
    TestTrue(TEXT("Second session can reserve destination only after cancellation"),Store.SetExtractionPlan(CompetingSession,Plan,StoredPreview,Code));
    Store.Reset(); StoredSession = FVFXForgeMaterialEditSession(); StoredPreview.Reset();
    FVFXForgeMaterialEditSessionStore PublicStore;
    FVFXForgeMaterialPlanStore Plans;
    FVFXForgeMaterialToolset Toolset(PublicStore, Plans);
    FVFXForgeToolRegistry Registry;
    Toolset.RegisterTools(Registry);
    FString PublicSession;
    TestTrue(TEXT("Public session fixture created"), PublicStore.Create(M->GetPathName(), FVFXForgeMaterialInspection::BuildGraphFingerprint(*M), PublicSession));
    auto StageArgs = MakeShared<FJsonObject>();
    StageArgs->SetStringField(TEXT("edit_session_id"), PublicSession);
    StageArgs->SetStringField(TEXT("destination_package"), Destination);
    TArray<TSharedPtr<FJsonValue>> SelectionJson;
    for (const FGuid& Guid : Selection) SelectionJson.Add(MakeShared<FJsonValueString>(Guid.ToString()));
    StageArgs->SetArrayField(TEXT("node_guids"), SelectionJson);
    TSharedPtr<FJsonObject> PublicResult;
    TestFalse(TEXT("Registered stage requires Knowledge gate"), Registry.ExecuteTool(TEXT("Material"), TEXT("stage_extract_material_function"), StageArgs, PublicResult));
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString& Id, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return Id == TEXT("native-extraction-test"); }));
    StageArgs->SetStringField(TEXT("analysis_id"), TEXT("native-extraction-test"));
    TestTrue(TEXT("Registered stage executes bounded fixture"), Registry.ExecuteTool(TEXT("Material"), TEXT("stage_extract_material_function"), StageArgs, PublicResult));
    TestTrue(TEXT("Public response includes actual selected nodes"), PublicResult.IsValid() && PublicResult->GetObjectField(TEXT("extraction_preview"))->GetArrayField(TEXT("selected_node_guids")).Num() == Selection.Num());
    TestFalse(TEXT("Repeated staging refused"), Registry.ExecuteTool(TEXT("Material"), TEXT("stage_extract_material_function"), StageArgs, PublicResult));
    TestEqual(TEXT("Repeated stage code"), PublicResult->GetStringField(TEXT("error_code")), FString(TEXT("EXTRACTION_REQUIRES_FRESH_SESSION")));
    auto PreviewArgs = MakeShared<FJsonObject>();
    PreviewArgs->SetStringField(TEXT("edit_session_id"), PublicSession);
    PreviewArgs->SetStringField(TEXT("analysis_id"), TEXT("native-extraction-test"));
    TestTrue(TEXT("Registered preview renders own copies"), Registry.ExecuteTool(TEXT("Material"), TEXT("preview_extract_material_function"), PreviewArgs, PublicResult));
    TestTrue(TEXT("Public scoped appearance result true"), PublicResult->GetObjectField(TEXT("extraction_preview"))->GetBoolField(TEXT("visual_equivalence_verified")));
    TestFalse(TEXT("Public preview does not authorize commit"), PublicResult->GetObjectField(TEXT("extraction_preview"))->GetBoolField(TEXT("commit_ready")));
    auto ApproveArgs = MakeShared<FJsonObject>();
    ApproveArgs->SetStringField(TEXT("edit_session_id"),PublicSession);
    ApproveArgs->SetStringField(TEXT("analysis_id"),TEXT("native-extraction-test"));
    ApproveArgs->SetStringField(TEXT("expected_candidate_fingerprint"),PublicResult->GetObjectField(TEXT("extraction_preview"))->GetStringField(TEXT("candidate_fingerprint")));
    ApproveArgs->SetArrayField(TEXT("confirmed_node_guids"),SelectionJson);
    ApproveArgs->SetStringField(TEXT("material_plan_id"),TEXT("missing-plan"));
    TestFalse(TEXT("Approval requires actual MaterialAnalysis plan"),Registry.ExecuteTool(TEXT("Material"),TEXT("approve_extract_material_function"),ApproveArgs,PublicResult));
    auto MaterialPlan = MakeShared<FJsonObject>();
    MaterialPlan->SetStringField(TEXT("target_asset_path"),M->GetPathName());
    MaterialPlan->SetStringField(TEXT("recipe"),TEXT("GenericMaterial"));
    MaterialPlan->SetStringField(TEXT("visual_class"),TEXT("preserved_surface"));
    MaterialPlan->SetStringField(TEXT("representation"),TEXT("mesh_surface"));
    MaterialPlan->SetStringField(TEXT("uv_space"),TEXT("standard_uv"));
    MaterialPlan->SetStringField(TEXT("topology"),TEXT("surface"));
    MaterialPlan->SetStringField(TEXT("motion_model"),TEXT("static"));
    MaterialPlan->SetStringField(TEXT("blend_mode"),TEXT("translucent"));
    MaterialPlan->SetBoolField(TEXT("requires_animation"),false);
    TestTrue(TEXT("Matching draft MaterialAnalysis plan"),Plans.CreatePlan(MaterialPlan,PublicResult));
    const FString ActualPlanId=PublicResult->GetStringField(TEXT("plan_id"));
    ApproveArgs->SetStringField(TEXT("material_plan_id"),ActualPlanId);
    TestFalse(TEXT("Draft plan cannot approve extraction"),Registry.ExecuteTool(TEXT("Material"),TEXT("approve_extract_material_function"),ApproveArgs,PublicResult));
    auto PlanApproval=MakeShared<FJsonObject>(); PlanApproval->SetStringField(TEXT("plan_id"),ActualPlanId);
    TestTrue(TEXT("Existing MaterialAnalysis approval gate"),Plans.ApprovePlan(PlanApproval,PublicResult));
    TestTrue(TEXT("Registered exact-candidate approval"),Registry.ExecuteTool(TEXT("Material"),TEXT("approve_extract_material_function"),ApproveArgs,PublicResult));
    TestTrue(TEXT("Technical candidate approval reported"),PublicResult->GetObjectField(TEXT("extraction_preview"))->GetBoolField(TEXT("candidate_approved")));
    PublicStore.Reset();
    TestFalse(TEXT("Incomplete selection cannot approve candidate"), FVFXForgeMaterialFunctionExtraction::ApprovePreview(*M, Plan, Preview, Preview.CandidateFingerprint, {Product->MaterialExpressionGuid}, TEXT("native-plan-fixture"), Code, Message));
    TestEqual(TEXT("Exact selection required"), Code, FString(TEXT("EXTRACTION_SELECTION_NOT_CONFIRMED")));
    TestFalse(TEXT("Stale candidate token cannot approve"), FVFXForgeMaterialFunctionExtraction::ApprovePreview(*M, Plan, Preview, TEXT("stale"), Selection, TEXT("native-plan-fixture"), Code, Message));
    TestTrue(TEXT("Measured exact candidate approved"), FVFXForgeMaterialFunctionExtraction::ApprovePreview(*M, Plan, Preview, Preview.CandidateFingerprint, Selection, TEXT("native-plan-fixture"), Code, Message));
    TestTrue(TEXT("Approval revalidation"), FVFXForgeMaterialFunctionExtraction::ValidateApproval(*M, Plan, Preview, TEXT("native-plan-fixture"), Code, Message));
    FVFXForgeFunctionExtractionPlan WrongDestination = Plan;
    WrongDestination.DestinationPackage += TEXT("Changed");
    TestFalse(TEXT("Destination changes invalidate approval"), FVFXForgeMaterialFunctionExtraction::ValidateApproval(*M, WrongDestination, Preview, TEXT("native-plan-fixture"), Code, Message));
    TestEqual(TEXT("Approval signature catches destination"), Code, FString(TEXT("EXTRACTION_APPROVAL_CHANGED")));
    TestTrue(TEXT("Original measured candidate can be reapproved"), FVFXForgeMaterialFunctionExtraction::ApprovePreview(*M, Plan, Preview, Preview.CandidateFingerprint, Selection, TEXT("native-plan-fixture"), Code, Message));
    const FString EvidenceHash = Preview.AfterEvidenceHash;
    Preview.AfterEvidenceHash = TEXT("changed-evidence");
    TestFalse(TEXT("Changed evidence invalidates approval"), FVFXForgeMaterialFunctionExtraction::ValidateApproval(*M, Plan, Preview, TEXT("native-plan-fixture"), Code, Message));
    TestEqual(TEXT("Evidence invalidation code"), Code, FString(TEXT("EXTRACTION_EVIDENCE_CHANGED")));
    Preview.AfterEvidenceHash = EvidenceHash;
    CopiedSum->ConstB = 0.5f;
    TestFalse(TEXT("Modified candidate cannot reuse prior compile gate"),
        FVFXForgeMaterialFunctionExtraction::ValidatePreviewCompilation(*M, Preview, Code, Message));
    TestEqual(TEXT("Modified preview refusal"), Code, FString(TEXT("EXTRACTION_PREVIEW_CHANGED")));
    TestFalse(TEXT("Prior compile approval revoked"), Preview.Report->GetBoolField(TEXT("compile_verified")));
    Parameter->DefaultValue = 7.f;
    FVFXForgeFunctionExtractionPreview Stale;
    TestFalse(TEXT("Stale source refused"), FVFXForgeMaterialFunctionExtraction::BuildPreview(*M, Plan, Stale, Code, Message));
    TestEqual(TEXT("Stale refusal code"), Code, FString(TEXT("EXTRACTION_SOURCE_CHANGED")));
    TestFalse(TEXT("Refused preview owns no material"), Stale.Material.IsValid());
    Preview.Reset(); Second.Reset();
    Package->SetDirtyFlag(false); M->ClearFlags(RF_Public | RF_Standalone);
    return true;
}
#endif
