/**
 * Layout audit and arrangement: a deliberately messy graph must be reported, arranged into its
 * comment lanes without overlaps or backward wires, and committed through the normal edit path.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialLayout.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialPlanStore.h"

namespace
{
struct FLayoutFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;

	FLayoutFixture()
	{
		Package = CreatePackage(*FString::Printf(TEXT("/Game/VFXForge/Tests/LayoutScratch_%s/M_LayoutProbe"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(Package, TEXT("M_LayoutProbe"), RF_Public | RF_Standalone | RF_Transactional);
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FLayoutFixture()
	{
		Package->SetDirtyFlag(false);
		Package->ClearFlags(RF_Public | RF_Standalone);
		Material->ClearFlags(RF_Public | RF_Standalone);
		CollectGarbage(RF_NoFlags);
	}

	FVFXForgeMaterialEditSession MakeSession() const
	{
		FVFXForgeMaterialEditSession Session;
		Session.TargetAssetPath = ObjectPath;
		Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		return Session;
	}
};

using FOp = FVFXForgeMaterialStagedOperation;

FOp AddAt(const FString& Alias, const FString& Type, const int32 X, const int32 Y, const TSharedPtr<FJsonObject>& Properties = nullptr)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Op.NodeAlias = Alias;
	Op.ExpressionType = Type;
	Op.EditorX = X;
	Op.EditorY = Y;
	Op.Properties = Properties.IsValid() ? Properties : MakeShared<FJsonObject>();
	return Op;
}

FOp Wire(const FString& Source, const FString& Target, const FString& Pin)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Op.SourceRef = TEXT("alias:") + Source;
	Op.TargetRef = TEXT("alias:") + Target;
	Op.TargetInputName = Pin;
	return Op;
}

FOp Lane(const FString& Alias, const int32 X, const int32 Y, const int32 W, const int32 H)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;
	Op.NodeAlias = Alias;
	Op.EditorX = X; Op.EditorY = Y; Op.SizeX = W; Op.SizeY = H;
	Op.Properties = MakeShared<FJsonObject>();
	Op.Properties->SetStringField(TEXT("text"), Alias);
	return Op;
}

int32 Count(const TSharedPtr<FJsonObject>& Audit, const TCHAR* Field) { return static_cast<int32>(Audit->GetNumberField(Field)); }
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutArrangeTest,
	"VFXForge.Material.Layout.AuditAndArrange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutArrangeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutFixture Fixture;
	// Lane A: every node piled on (40,60). Lane B overlaps lane A's box; its nodes are piled on (620,420).
	// Seeded directly onto Fixture.Material to test Audit and ComputeArrangement on a deliberately messy candidate graph before arrangement.
	UMaterialExpressionComment* LaneA = NewObject<UMaterialExpressionComment>(Fixture.Material);
	LaneA->MaterialExpressionEditorX = 0; LaneA->MaterialExpressionEditorY = 0;
	LaneA->SizeX = 500; LaneA->SizeY = 360;
	LaneA->Text = TEXT("LaneA");
	LaneA->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddComment(LaneA);

	UMaterialExpressionComment* LaneB = NewObject<UMaterialExpressionComment>(Fixture.Material);
	LaneB->MaterialExpressionEditorX = 300; LaneB->MaterialExpressionEditorY = 200;
	LaneB->SizeX = 700; LaneB->SizeY = 400;
	LaneB->Text = TEXT("LaneB");
	LaneB->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddComment(LaneB);

	UMaterialExpressionTime* Clock = NewObject<UMaterialExpressionTime>(Fixture.Material);
	Clock->MaterialExpressionEditorX = 40; Clock->MaterialExpressionEditorY = 60;
	Clock->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Clock);

	UMaterialExpressionScalarParameter* Speed = NewObject<UMaterialExpressionScalarParameter>(Fixture.Material);
	Speed->ParameterName = TEXT("Speed");
	Speed->MaterialExpressionEditorX = 40; Speed->MaterialExpressionEditorY = 60;
	Speed->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Speed);

	UMaterialExpressionMultiply* Scaled = NewObject<UMaterialExpressionMultiply>(Fixture.Material);
	Scaled->MaterialExpressionEditorX = 40; Scaled->MaterialExpressionEditorY = 60;
	Scaled->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Scaled);

	UMaterialExpressionSine* Wave = NewObject<UMaterialExpressionSine>(Fixture.Material);
	Wave->MaterialExpressionEditorX = 40; Wave->MaterialExpressionEditorY = 60;
	Wave->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Wave);

	UMaterialExpressionTextureCoordinate* Uv = NewObject<UMaterialExpressionTextureCoordinate>(Fixture.Material);
	Uv->MaterialExpressionEditorX = 620; Uv->MaterialExpressionEditorY = 420;
	Uv->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Uv);

	UMaterialExpressionTextureSample* Sample = NewObject<UMaterialExpressionTextureSample>(Fixture.Material);
	Sample->MaterialExpressionEditorX = 620; Sample->MaterialExpressionEditorY = 420;
	Sample->Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
	Sample->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Sample);

	UMaterialExpressionMultiply* Lit = NewObject<UMaterialExpressionMultiply>(Fixture.Material);
	Lit->MaterialExpressionEditorX = 620; Lit->MaterialExpressionEditorY = 420;
	Lit->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Lit);

	UMaterialExpressionOneMinus* Tint = NewObject<UMaterialExpressionOneMinus>(Fixture.Material);
	Tint->MaterialExpressionEditorX = 350; Tint->MaterialExpressionEditorY = 250;
	Tint->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(Tint);

	Scaled->A.Connect(0, Clock);
	Scaled->B.Connect(0, Speed);
	Wave->Input.Connect(0, Scaled);
	Sample->Coordinates.Connect(0, Uv);
	Lit->A.Connect(0, Sample);
	Lit->B.Connect(0, Wave);
	Tint->Input.Connect(0, Uv);

	Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Lit);
	Fixture.Material->PostEditChange();

	TSharedPtr<FJsonObject> Before;
	TestTrue(TEXT("Audit runs"), FVFXForgeMaterialLayout::Audit(Fixture.ObjectPath, Before));
	TestTrue(TEXT("Audit sees the pile-up"), Count(Before, TEXT("overlapping_node_pairs")) > 0);
	TestTrue(TEXT("Audit sees the overlapping comments"), Count(Before, TEXT("overlapping_comment_pairs")) > 0);
	TestFalse(TEXT("Messy graph is not clean"), Before->GetBoolField(TEXT("clean")));

	// Remember which lane each node started in.
	auto LaneOf = [&Fixture](const UMaterialExpression* Node) -> FString
	{
		const UMaterialExpressionComment* Best = nullptr;
		for (const UMaterialExpressionComment* C : Fixture.Material->GetExpressionCollection().EditorComments)
		{
			const bool bInside = Node->MaterialExpressionEditorX >= C->MaterialExpressionEditorX && Node->MaterialExpressionEditorX <= C->MaterialExpressionEditorX + C->SizeX
				&& Node->MaterialExpressionEditorY >= C->MaterialExpressionEditorY && Node->MaterialExpressionEditorY <= C->MaterialExpressionEditorY + C->SizeY;
			if (bInside && (!Best || C->SizeX * C->SizeY < Best->SizeX * Best->SizeY)) Best = C;
		}
		return Best ? Best->Text : FString();
	};
	TMap<const UMaterialExpression*, FString> LaneBefore;
	for (const UMaterialExpression* Node : Fixture.Material->GetExpressionCollection().Expressions)
	{
		// The overlap-region node's lane is decided by its wiring, not by which box is smaller.
		LaneBefore.Add(Node, Node->IsA<UMaterialExpressionOneMinus>() ? FString(TEXT("LaneB")) : LaneOf(Node));
	}

	FVFXForgeLayoutOptions Options;
	TArray<FVFXForgeLayoutMove> Moves;
	TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*Fixture.Material, Options, Moves, Report);
	TestTrue(TEXT("Predicted layout is clean"), Report->GetObjectField(TEXT("predicted_audit"))->GetBoolField(TEXT("clean")));
	TestTrue(TEXT("Texture preview gets collapsed"), Report->GetNumberField(TEXT("previews_collapsed")) >= 1);

	FVFXForgeMaterialEditSession Arrange = Fixture.MakeSession();
	for (const FVFXForgeLayoutMove& Move : Moves)
	{
		FOp Op;
		Op.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
		Op.TargetRef = Move.Handle;
		Op.EditorX = Move.Position.X;
		Op.EditorY = Move.Position.Y;
		Op.SizeX = Move.Size.X;
		Op.SizeY = Move.Size.Y;
		Op.CollapsePreview = Move.CollapsePreview;
		Arrange.StagedOperations.Add(Op);
	}
	TSharedPtr<FJsonObject> Committed;
	if (!TestTrue(TEXT("Arrangement commits"), FVFXForgeMaterialEditCommitter::Commit(Arrange, false, Committed)))
	{
		AddError(Committed->GetStringField(TEXT("error_message")));
		return false;
	}

	TSharedPtr<FJsonObject> After;
	FVFXForgeMaterialLayout::Audit(Fixture.ObjectPath, After);
	TestEqual(TEXT("No overlapping nodes"), Count(After, TEXT("overlapping_node_pairs")), 0);
	TestEqual(TEXT("No overlapping comments"), Count(After, TEXT("overlapping_comment_pairs")), 0);
	TestEqual(TEXT("Every node inside a comment"), Count(After, TEXT("nodes_outside_comments")) + Count(After, TEXT("nodes_crossing_comment_edges")), 0);
	TestEqual(TEXT("No backward wires inside lanes"), Count(After, TEXT("backward_wires")), 0);
	for (const UMaterialExpression* Node : Fixture.Material->GetExpressionCollection().Expressions)
	{
		TestEqual(TEXT("Node stays in its lane: ") + Node->GetDescription(), LaneOf(Node), LaneBefore.FindRef(Node));
	}
	const UMaterialExpressionTextureSample* ArrangedSample = nullptr;
	for (UMaterialExpression* Node : Fixture.Material->GetExpressionCollection().Expressions) if (!ArrangedSample) ArrangedSample = Cast<UMaterialExpressionTextureSample>(Node);
	if (TestNotNull(TEXT("Sample exists"), ArrangedSample)) TestTrue(TEXT("Sample preview collapsed"), ArrangedSample->bCollapsed != 0);

	// Moves are layout-only and do not count against a small plan budget.
	FVFXForgeMaterialPlanStore Plans;
	TSharedRef<FJsonObject> PlanInput = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& F : TArray<TPair<FString, FString>>{ { TEXT("target_asset_path"), Fixture.ObjectPath }, { TEXT("recipe"), TEXT("GenericMaterial") },
		{ TEXT("visual_class"), TEXT("probe") }, { TEXT("representation"), TEXT("mesh_surface") }, { TEXT("uv_space"), TEXT("standard_uv") },
		{ TEXT("topology"), TEXT("flat") }, { TEXT("motion_model"), TEXT("static") }, { TEXT("blend_mode"), TEXT("additive") } })
	{
		PlanInput->SetStringField(F.Key, F.Value);
	}
	PlanInput->SetNumberField(TEXT("instruction_budget"), 2);
	TSharedPtr<FJsonObject> Created, Approved, Gate;
	Plans.CreatePlan(PlanInput, Created);
	TSharedRef<FJsonObject> Approve = MakeShared<FJsonObject>();
	Approve->SetStringField(TEXT("plan_id"), Created->GetStringField(TEXT("plan_id")));
	Plans.ApprovePlan(Approve, Approved);
	TestTrue(TEXT("A layout pass fits a 2-operation graph budget"), Plans.ValidateCommit(Created->GetStringField(TEXT("plan_id")), Arrange, Gate));
	return true;
}
#endif
