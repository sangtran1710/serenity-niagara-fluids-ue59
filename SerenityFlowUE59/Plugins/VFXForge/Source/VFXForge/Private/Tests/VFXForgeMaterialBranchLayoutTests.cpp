#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionSine.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialLayout.h"

namespace
{
struct FBranchFixture
{
	TStrongObjectPtr<UMaterial> Material{ NewObject<UMaterial>() };
	template<typename T> T* Add()
	{
		T* Node = NewObject<T>(Material.Get());
		Node->UpdateMaterialExpressionGuid(true, false);
		Node->bCollapsed = true;
		Material->GetExpressionCollection().AddExpression(Node);
		return Node;
	}
};

FString Handle(const UMaterialExpression& Node)
{
	return TEXT("material-expression:") + Node.MaterialExpressionGuid.ToString();
}

// Preserve every editable expression property except the explicitly permitted presentation fields.
// Input text includes source/output/masks; named reroute object bindings are also exported.
FString Semantics(UMaterial& Material)
{
	FString Result;
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		Result += Node->GetClass()->GetPathName() + Handle(*Node);
		for (int32 Pin = 0; const FExpressionInput* Input = Node->GetInput(Pin); ++Pin)
		{
			Result += FString::Printf(TEXT("pin%d:%s:%d:%d:%d:%d:%d:%d"), Pin,
				Input->Expression ? *Handle(*Input->Expression) : TEXT("none"), Input->OutputIndex,
				Input->Mask, Input->MaskR, Input->MaskG, Input->MaskB, Input->MaskA);
		}
		for (TFieldIterator<FProperty> It(Node->GetClass()); It; ++It)
		{
			FProperty* Property = *It;
			const FName Name = Property->GetFName();
			if (Name == TEXT("MaterialExpressionEditorX") || Name == TEXT("MaterialExpressionEditorY") || Name == TEXT("bCollapsed")) continue;
			if (Property->HasAnyPropertyFlags(CPF_Edit) || Name == TEXT("Declaration") || Name == TEXT("DeclarationGuid"))
			{
				FString Text; Property->ExportTextItem_InContainer(Text, Node, nullptr, nullptr, PPF_None);
				Result += Property->GetName() + TEXT("=") + Text;
			}
		}
	}
	for (int32 P = 0; P < MP_MAX; ++P)
	{
		const FExpressionInput* Input = Material.GetExpressionInputForProperty(static_cast<EMaterialProperty>(P));
		if (!Input) continue;
		Result += FString::Printf(TEXT("root%d:%s:%d:%d:%d:%d:%d:%d"), P,
			Input->Expression ? *Handle(*Input->Expression) : TEXT("none"), Input->OutputIndex,
			Input->Mask, Input->MaskR, Input->MaskG, Input->MaskB, Input->MaskA);
	}
	return Result;
}

void Apply(UMaterial& Material, const TArray<FVFXForgeLayoutMove>& Moves)
{
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		const auto* Move = Moves.FindByPredicate([&](const FVFXForgeLayoutMove& M) { return M.Handle == Handle(*Node); });
		if (!Move) continue;
		Node->MaterialExpressionEditorX = Move->Position.X;
		Node->MaterialExpressionEditorY = Move->Position.Y;
		if (Move->CollapsePreview >= 0) Node->bCollapsed = Move->CollapsePreview == 1;
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBranchPackingTest, "VFXForge.Material.BranchLayout.UnequalBranches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeBranchPackingTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	auto* LongSource = F.Add<UMaterialExpressionConstant>(); LongSource->R = 0.37f;
	UMaterialExpression* LongBranch = LongSource;
	for (int32 I = 0; I < 9; ++I)
	{
		auto* Wave = F.Add<UMaterialExpressionSine>(); Wave->Input.Connect(0, LongBranch); LongBranch = Wave;
	}
	auto* ShortSource = F.Add<UMaterialExpressionConstant>(); ShortSource->R = 0.71f;
	auto* ShortBranch = F.Add<UMaterialExpressionSine>(); ShortBranch->Input.Connect(0, ShortSource);
	auto* Join = F.Add<UMaterialExpressionAdd>(); Join->A.Connect(0, LongBranch); Join->B.Connect(0, ShortBranch);
	F.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Join);
	const FString Before = Semantics(*F.Material);
	FVFXForgeLayoutOptions O;
	TArray<FVFXForgeLayoutMove> Moves; TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*F.Material, O, Moves, Report);
	TestEqual(TEXT("Three bounded candidates"), Report->GetNumberField(TEXT("candidate_count")), 3.0);
	TestEqual(TEXT("No comment boxes required"), Report->GetObjectField(TEXT("predicted_audit"))->GetNumberField(TEXT("comment_count")), 0.0);
	TestEqual(TEXT("No mutation during computation"), Semantics(*F.Material), Before);
	Apply(*F.Material, Moves);
	TestEqual(TEXT("Properties, all wires/masks and output preserved"), Semantics(*F.Material), Before);
	const auto Audit = FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr);
	TestEqual(TEXT("Zero overlaps"), Audit->GetNumberField(TEXT("overlapping_node_pairs")), 0.0);
	TestEqual(TEXT("Zero backward wires"), Audit->GetNumberField(TEXT("backward_wires")), 0.0);
	TestTrue(TEXT("Short source local to its consumer"), ShortBranch->MaterialExpressionEditorX - ShortSource->MaterialExpressionEditorX < 700);
	TestTrue(TEXT("Short branch local to join"), Join->MaterialExpressionEditorX - ShortBranch->MaterialExpressionEditorX < 700);
	AddInfo(FString::Printf(TEXT("Selected=%s BranchScore=%.2f LayeredScore=%.2f Crossings=%.0f Obstacles=%.0f Length=%.2f"),
		*Report->GetStringField(TEXT("algorithm")), Report->GetNumberField(TEXT("branch_score")), Report->GetNumberField(TEXT("layered_score")),
		Audit->GetNumberField(TEXT("wire_crossings")), Audit->GetNumberField(TEXT("wire_node_intersections")), Audit->GetNumberField(TEXT("total_wire_length"))));
	TArray<FVFXForgeLayoutMove> Again; TSharedPtr<FJsonObject> AgainReport;
	FVFXForgeMaterialLayout::ComputeArrangement(*F.Material, O, Again, AgainReport);
	TestEqual(TEXT("Repeated move count"), Again.Num(), Moves.Num());
	for (int32 I = 0; I < Moves.Num() && I < Again.Num(); ++I)
	{
		TestEqual(TEXT("Repeat handles"), Again[I].Handle, Moves[I].Handle);
		TestEqual(TEXT("Repeat positions do not drift"), Again[I].Position, Moves[I].Position);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBranchFanoutTest, "VFXForge.Material.BranchLayout.SharedSourcesAndOrphans",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeBranchFanoutTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	auto* Shared = F.Add<UMaterialExpressionConstant>(); Shared->R = 0.13f;
	TArray<UMaterialExpression*> Branches;
	for (int32 I = 0; I < 8; ++I)
	{
		auto* C = F.Add<UMaterialExpressionConstant>(); C->R = I * 0.17f;
		auto* Multiply = F.Add<UMaterialExpressionMultiply>(); Multiply->A.Connect(0, Shared); Multiply->B.Connect(0, C);
		auto* Wave = F.Add<UMaterialExpressionSine>(); Wave->Input.Connect(0, Multiply); Branches.Add(Wave);
	}
	UMaterialExpression* Result = Branches[0];
	for (int32 I = 1; I < Branches.Num(); ++I)
	{
		auto* Join = F.Add<UMaterialExpressionAdd>(); Join->A.Connect(0, Result); Join->B.Connect(0, Branches[I]); Result = Join;
	}
	auto* Orphan = F.Add<UMaterialExpressionConstant>(); Orphan->R = 42.0f;
	auto* Declaration = F.Add<UMaterialExpressionNamedRerouteDeclaration>(); Declaration->Name = TEXT("SharedValue"); Declaration->Input.Connect(0, Shared);
	auto* Usage = F.Add<UMaterialExpressionNamedRerouteUsage>(); Usage->Declaration = Declaration; Usage->DeclarationGuid = Declaration->VariableGuid;
	F.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Result);
	const FString Before = Semantics(*F.Material);
	FVFXForgeLayoutOptions O; TArray<FVFXForgeLayoutMove> Moves; TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*F.Material, O, Moves, Report);
	Apply(*F.Material, Moves);
	TestEqual(TEXT("All nodes retained including experimental orphan"), Moves.Num(), F.Material->GetExpressionCollection().Expressions.Num());
	TestEqual(TEXT("Shader inputs/constants/named binding preserved"), Semantics(*F.Material), Before);
	TestEqual(TEXT("Orphan value preserved"), Orphan->R, 42.0f);
	const auto Audit = FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr);
	TestEqual(TEXT("No overlaps"), Audit->GetNumberField(TEXT("overlapping_node_pairs")), 0.0);
	TestEqual(TEXT("No backwards"), Audit->GetNumberField(TEXT("backward_wires")), 0.0);
	TestTrue(TEXT("Audit complete"), Audit->GetBoolField(TEXT("wire_measurement_complete")));
	return true;
}

// Regression: a Declaration placed right of its Usage, with a node sitting on the straight line between
// them, must not be reported as a backward or obstructed wire (the binding is drawn without a wire).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeLayoutNamedRerouteNoPhantomWireTest, "VFXForge.Material.BranchLayout.NamedRerouteNoPhantomWire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeLayoutNamedRerouteNoPhantomWireTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	auto* Source = F.Add<UMaterialExpressionConstant>(); Source->R = 0.5f;
	Source->MaterialExpressionEditorX = 2000; Source->MaterialExpressionEditorY = 0;
	auto* Declaration = F.Add<UMaterialExpressionNamedRerouteDeclaration>(); Declaration->Name = TEXT("PhantomCheck");
	Declaration->Input.Connect(0, Source);
	Declaration->MaterialExpressionEditorX = 2300; Declaration->MaterialExpressionEditorY = 0;
	auto* Blocker = F.Add<UMaterialExpressionConstant>(); Blocker->R = 0.25f;
	Blocker->MaterialExpressionEditorX = 1000; Blocker->MaterialExpressionEditorY = 0;
	auto* Usage = F.Add<UMaterialExpressionNamedRerouteUsage>(); Usage->Declaration = Declaration; Usage->DeclarationGuid = Declaration->VariableGuid;
	Usage->MaterialExpressionEditorX = 0; Usage->MaterialExpressionEditorY = 0;
	F.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Usage);
	const auto Audit = FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr);
	TestEqual(TEXT("Implicit named reroute binding is not a backward wire"), Audit->GetNumberField(TEXT("backward_wires")), 0.0);
	TestEqual(TEXT("Implicit named reroute binding does not pass through nodes"), Audit->GetNumberField(TEXT("wire_node_intersections")), 0.0);
	TestEqual(TEXT("Only the visible Source -> Declaration wire is measured"), Audit->GetArrayField(TEXT("blocked_wire_edges")).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeLayoutObstacleTest, "VFXForge.Material.BranchLayout.NumericAcceptance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeLayoutObstacleTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	auto* Source = F.Add<UMaterialExpressionConstant>();
	auto* Target = F.Add<UMaterialExpressionSine>(); Target->Input.Connect(0, Source);
	auto* Obstacle = F.Add<UMaterialExpressionConstant>();
	Source->MaterialExpressionEditorX = 0;
	Target->MaterialExpressionEditorX = 1000;
	Obstacle->MaterialExpressionEditorX = 450;
	const auto Audit = FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr);
	TestTrue(TEXT("Legacy clean could previously mislead"), Audit->GetBoolField(TEXT("clean")));
	TestEqual(TEXT("Wire through unrelated node detected"), Audit->GetNumberField(TEXT("wire_node_intersections")), 1.0);
	TestFalse(TEXT("Not accepted on geometry alone"), Audit->GetBoolField(TEXT("layout_checks_passed")));
	Obstacle->MaterialExpressionEditorY = 500;
	TestTrue(TEXT("Clear straight wire passes numeric checks"), FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr)->GetBoolField(TEXT("layout_checks_passed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeLayoutCycleTest, "VFXForge.Material.BranchLayout.CycleRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeLayoutCycleTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	auto* A = F.Add<UMaterialExpressionSine>(); auto* B = F.Add<UMaterialExpressionSine>();
	A->Input.Connect(0, B); B->Input.Connect(0, A);
	FVFXForgeLayoutOptions O; TArray<FVFXForgeLayoutMove> Moves; TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*F.Material, O, Moves, Report);
	TestEqual(TEXT("No unsafe cycle moves"), Moves.Num(), 0);
	TestEqual(TEXT("Cycle counted"), Report->GetNumberField(TEXT("cycle_blocked_nodes")), 2.0);
	TestFalse(TEXT("Cycle does not pass checks"), Report->GetObjectField(TEXT("predicted_audit"))->GetBoolField(TEXT("layout_checks_passed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeLayoutIncompleteTest, "VFXForge.Material.BranchLayout.IncompleteMeasurement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeLayoutIncompleteTest::RunTest(const FString& Parameters)
{
	FBranchFixture F;
	for (int32 I = 0; I < 601; ++I)
	{
		auto* Node = F.Add<UMaterialExpressionConstant>();
		Node->MaterialExpressionEditorX = I * 500;
	}
	const auto Audit = FVFXForgeMaterialLayout::AuditMaterial(*F.Material, nullptr);
	TestEqual(TEXT("No overlap for disjoint nodes"), Audit->GetNumberField(TEXT("overlapping_node_pairs")), 0.0);
	TestFalse(TEXT("Explicitly reports measurement cap"), Audit->GetBoolField(TEXT("wire_measurement_complete")));
	TestFalse(TEXT("Partial measurement never passes acceptance"), Audit->GetBoolField(TEXT("layout_checks_passed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeLayoutRealAssetsTest, "VFXForge.Material.BranchLayout.RealAssetsReadOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeLayoutRealAssetsTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Path : { TEXT("/Game/NiagaraExamples/Materials/MasterMaterials/M_FlamesCard.M_FlamesCard"),
		TEXT("/Game/NiagaraExamples/Materials/MasterMaterials/M_Decal_Glow.M_Decal_Glow"), TEXT("/Game/VFXTest/Materials/M_PP_CRT_Anomaly.M_PP_CRT_Anomaly") })
	{
		TStrongObjectPtr<UMaterial> Material(LoadObject<UMaterial>(nullptr, Path));
		if (!TestNotNull(TEXT("Reference asset exists"), Material.Get())) return false;
		const FString Before = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		const bool bDirty = Material->GetOutermost()->IsDirty();
		FVFXForgeLayoutOptions O; TArray<FVFXForgeLayoutMove> Moves; TSharedPtr<FJsonObject> Report;
		FVFXForgeMaterialLayout::ComputeArrangement(*Material, O, Moves, Report);
		TestEqual(TEXT("Read-only fingerprint unchanged"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material), Before);
		TestEqual(TEXT("Read-only package dirty state unchanged"), Material->GetOutermost()->IsDirty(), bDirty);
		const auto After = Report->GetObjectField(TEXT("predicted_audit"));
		TestEqual(TEXT("No predicted node overlaps"), After->GetNumberField(TEXT("overlapping_node_pairs")), 0.0);
		TestEqual(TEXT("No visible cycle"), Report->GetNumberField(TEXT("cycle_blocked_nodes")), 0.0);
		TestTrue(TEXT("Selected score no worse than layered baseline"), Report->GetNumberField(TEXT("selected_score")) <= Report->GetNumberField(TEXT("layered_score")));
		TestTrue(TEXT("Local search bounded"), Report->GetNumberField(TEXT("refinement_evaluations")) <= Report->GetNumberField(TEXT("refinement_budget")));
		TestTrue(TEXT("Refinement never worsens its seed"), Report->GetNumberField(TEXT("selected_score")) <= Report->GetNumberField(TEXT("refinement_initial_score")) + 0.001);
		TestTrue(TEXT("Fast search score agrees with independent audit"), FMath::IsNearlyEqual(Report->GetNumberField(TEXT("selected_score")), Report->GetNumberField(TEXT("refinement_final_score")), 0.001));
		if (Report->GetBoolField(TEXT("existing_candidate_eligible")))
		{
			TestTrue(TEXT("Does not regress an eligible existing layout"), Report->GetNumberField(TEXT("selected_score")) <= Report->GetNumberField(TEXT("existing_score")));
		}
		AddInfo(FString::Printf(TEXT("READ_ONLY %s Algorithm=%s Nodes=%.0f Crossings=%.0f Obstacles=%.0f Length=%.2f Width=%.0f Height=%.0f Status=%s BranchScore=%.2f LayeredScore=%.2f Evaluations=%.0f Accepted=%.0f Refinement=%s"), Path,
			*Report->GetStringField(TEXT("algorithm")), After->GetNumberField(TEXT("node_count")), After->GetNumberField(TEXT("wire_crossings")),
			After->GetNumberField(TEXT("wire_node_intersections")), After->GetNumberField(TEXT("total_wire_length")), After->GetNumberField(TEXT("bounds_width")),
			After->GetNumberField(TEXT("bounds_height")), *After->GetStringField(TEXT("layout_status")), Report->GetNumberField(TEXT("branch_score")), Report->GetNumberField(TEXT("layered_score")),
			Report->GetNumberField(TEXT("refinement_evaluations")), Report->GetNumberField(TEXT("refinement_accepted_moves")), *Report->GetStringField(TEXT("refinement_status"))));
	}
	return true;
}
#endif
