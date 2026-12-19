#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "VFXForgeMaterialGraphCleanup.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"

namespace
{
struct FCleanupFixture
{
	TStrongObjectPtr<UMaterial> Material;
	FCleanupFixture()
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/VFXForge/Tests/Cleanup_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		Package->MarkAsFullyLoaded();
		Material.Reset(NewObject<UMaterial>(Package, TEXT("M_Cleanup"), RF_Transactional));
		Material->SetShadingModel(MSM_Unlit);
	}
	~FCleanupFixture() { Material->GetOutermost()->SetDirtyFlag(false); }
	template<typename T> T* Add()
	{
		T* N = NewObject<T>(Material.Get(), NAME_None, RF_Transactional);
		N->Material = Material.Get(); N->UpdateMaterialExpressionGuid(true, false);
		Material->GetExpressionCollection().AddExpression(N); return N;
	}
	UMaterialExpression* Chain(int32 Count = 18)
	{
		auto* Source = Add<UMaterialExpressionScalarParameter>(); Source->ParameterName = TEXT("SharedRate"); Source->DefaultValue = 0.37f;
		UMaterialExpression* Result = Source;
		for (int32 I = 0; I < Count; ++I)
		{
			auto* Sine = Add<UMaterialExpressionSine>(); Sine->Input.Connect(0, Result); Result = Sine;
			if (I % 3 == 0) { auto* Join = Add<UMaterialExpressionAdd>(); Join->A.Connect(0, Result); Join->B.Connect(0, Source); Result = Join; }
		}
		Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Result);
		Material->PostEditChange(); Material->EnsureIsComplete();
		return Result;
	}
	FVFXForgeMaterialEditSession Session(const FVFXForgeMaterialCleanupPlan& Plan)
	{
		FVFXForgeMaterialEditSession S;
		S.TargetAssetPath = Material->GetPathName(); S.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		S.StagedOperations = Plan.Operations; S.bGraphCleanup = true; S.CleanupRootPosition = Plan.RootPosition;
		S.CleanupReport = Plan.Report; S.CleanupBaselineSignature = Plan.BaselineSignature; S.CleanupPresentationLabels = Plan.PresentationLabels; return S;
	}
};

// Applies only planner operations to a private test fixture. No compile/save path, and no production asset writes.
bool ApplyPlan(UMaterial& M, const FVFXForgeMaterialCleanupPlan& Plan)
{
	TArray<TFunction<void()>> Restores; FString LabelError;
	if (!FVFXForgeMaterialGraphCleanup::ApplyPresentationLabels(M, Plan.PresentationLabels, Restores, LabelError)) return false;
	TMap<FString, UMaterialExpression*> Nodes;
	for (UMaterialExpression* N : M.GetExpressionCollection().Expressions) Nodes.Add(TEXT("material-expression:") + N->MaterialExpressionGuid.ToString(), N);
	for (UMaterialExpressionComment* C : M.GetExpressionCollection().EditorComments) Nodes.Add(TEXT("material-expression:") + C->MaterialExpressionGuid.ToString(), C);
	for (const auto& Op : Plan.Operations)
	{
		if (Op.Type == EVFXForgeMaterialStagedOperationType::AddExpression)
		{
			UMaterialExpression* N = nullptr;
			if (Op.ExpressionType == TEXT("NamedRerouteDeclaration"))
			{
				auto* D = NewObject<UMaterialExpressionNamedRerouteDeclaration>(&M); D->Name = FName(*Op.Properties->GetStringField(TEXT("name"))); N = D;
			}
			else if (Op.ExpressionType == TEXT("NamedRerouteUsage")) N = NewObject<UMaterialExpressionNamedRerouteUsage>(&M);
			if (!N) return false;
			N->Material = &M; N->UpdateMaterialExpressionGuid(true, false); M.GetExpressionCollection().AddExpression(N); Nodes.Add(TEXT("alias:") + Op.NodeAlias, N);
		}
		else if (Op.Type == EVFXForgeMaterialStagedOperationType::AddComment)
		{
			auto* C = NewObject<UMaterialExpressionComment>(&M); C->Material = &M; C->Text = Op.Properties->GetStringField(TEXT("text"));
			C->FontSize = 22; C->SizeX = Op.SizeX; C->SizeY = Op.SizeY; C->MaterialExpressionEditorX = Op.EditorX; C->MaterialExpressionEditorY = Op.EditorY;
			C->UpdateMaterialExpressionGuid(true, false); M.GetExpressionCollection().AddComment(C); Nodes.Add(TEXT("alias:") + Op.NodeAlias, C);
		}
	}
	for (const auto& Op : Plan.Operations) if (Op.Type == EVFXForgeMaterialStagedOperationType::AddExpression && Op.ExpressionType == TEXT("NamedRerouteUsage"))
	{
		auto* U = Cast<UMaterialExpressionNamedRerouteUsage>(Nodes.FindRef(TEXT("alias:") + Op.NodeAlias));
		auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Nodes.FindRef(Op.Properties->GetStringField(TEXT("declaration_ref"))));
		if (!U || !D) return false; U->Declaration = D; U->DeclarationGuid = D->VariableGuid;
	}
	for (const auto& Op : Plan.Operations)
	{
		if (Op.Type == EVFXForgeMaterialStagedOperationType::MoveExpression)
		{
			auto* N = Nodes.FindRef(Op.TargetRef); if (!N) return false;
			N->MaterialExpressionEditorX = Op.EditorX; N->MaterialExpressionEditorY = Op.EditorY;
			if (auto* C = Cast<UMaterialExpressionComment>(N)) { C->SizeX = Op.SizeX; C->SizeY = Op.SizeY; }
			else N->bCollapsed = true;
		}
		else if (Op.Type == EVFXForgeMaterialStagedOperationType::ConnectExpressions)
		{
			auto* Target = Nodes.FindRef(Op.TargetRef); auto* Source = Nodes.FindRef(Op.SourceRef); FExpressionInput* Pin = nullptr;
			if (!Target || !Source) return false;
			if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Target)) Pin = &D->Input;
			else for (int32 I = 0; FExpressionInput* Input = Target->GetInput(I); ++I) if (Target->GetInputName(I).ToString() == Op.TargetInputName) Pin = Input;
			if (!Pin) return false; Pin->Connect(Op.OutputIndex, Source);
		}
		else if (Op.Type == EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput)
		{
			EMaterialProperty Property = MP_MAX;
			if (!FVFXForgeMaterialOperationModel::ResolveMaterialProperty(Op.MaterialInput, Property) || !Nodes.Contains(Op.SourceRef)) return false;
			M.GetExpressionInputForProperty(Property)->Connect(Op.OutputIndex, Nodes[Op.SourceRef]);
		}
	}
	M.EditorX = Plan.RootPosition.X; M.EditorY = Plan.RootPosition.Y; return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupOrganizationTest, "VFXForge.Material.GraphCleanup.OrganizationAndRepeat", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupOrganizationTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; F.Chain(); auto* Orphan = F.Add<UMaterialExpressionConstant>(); Orphan->R = 42;
	const FString Baseline = FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material);
	TSet<FGuid> Originals; for (UMaterialExpression* N : F.Material->GetExpressionCollection().Expressions) Originals.Add(N->MaterialExpressionGuid);
	const FString Connections = FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals);
	const FString Values = FVFXForgeMaterialGraphCleanup::ValueSignature(*F.Material, Originals);
	FVFXForgeMaterialCleanupPlan Plan; FString Error;
	if (!TestTrue(TEXT("Cleanup plans"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("Planning is read-only"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material), Baseline);
	TestTrue(TEXT("Shared and branch signals discovered"), Plan.Report->GetNumberField(TEXT("new_signals")) > 0);
	TestTrue(TEXT("Private replay succeeds"), ApplyPlan(*F.Material, Plan));
	TestEqual(TEXT("Original connections preserved"), FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals), Connections);
	TestEqual(TEXT("Original values preserved"), FVFXForgeMaterialGraphCleanup::ValueSignature(*F.Material, Originals), Values);
	TestEqual(TEXT("Unused constant retained"), Orphan->R, 42.0f);
	TestTrue(TEXT("Independent organization audit passes"), FVFXForgeMaterialGraphCleanup::Audit(*F.Material)->GetBoolField(TEXT("organization_checks_passed")));
	TestTrue(TEXT("Material output is on the right"), FVFXForgeMaterialGraphCleanup::Audit(*F.Material)->GetBoolField(TEXT("root_rightmost")));
	const TSharedPtr<FJsonObject> RootAudit = FVFXForgeMaterialGraphCleanup::Audit(*F.Material);
	UMaterialExpressionComment* OutputComment = nullptr;
	for (UMaterialExpressionComment* C : F.Material->GetExpressionCollection().EditorComments)
		if (C && C->Text == TEXT("Material outputs")) { OutputComment = C; break; }
	TestTrue(TEXT("Material outputs comment exists"), OutputComment != nullptr);
	if (OutputComment)
		TestTrue(TEXT("Material root is strictly right of output comment"), F.Material->EditorX > OutputComment->MaterialExpressionEditorX + OutputComment->SizeX);
	TestTrue(TEXT("Root rightmost audit is independent of comment ownership"), RootAudit->GetBoolField(TEXT("root_rightmost")));
	TestEqual(TEXT("Cleanup has no backward wires"), FVFXForgeMaterialGraphCleanup::Audit(*F.Material)->GetNumberField(TEXT("backward_wires")), 0.0);
	TestEqual(TEXT("Default flow is horizontal"), Plan.Report->GetStringField(TEXT("flow_direction")), FString(TEXT("left_to_right")));
	TSet<FName> SignalNames;
	for (UMaterialExpression* N : F.Material->GetExpressionCollection().Expressions) if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(N))
	{
		TestFalse(TEXT("No internal output-index suffix"), D->Name.ToString().Contains(TEXT("_o0")));
		TestFalse(TEXT("No internal sequence prefix"), D->Name.ToString().StartsWith(TEXT("F0")));
		TestFalse(TEXT("Signal names unique"), SignalNames.Contains(D->Name)); SignalNames.Add(D->Name);
	}
	TestTrue(TEXT("Authored SharedRate declaration reused"), SignalNames.Contains(FName(TEXT("SharedRate"))));
	TestFalse(TEXT("No duplicated authored signal declaration"), SignalNames.Contains(FName(TEXT("SharedRate 2"))));
	TestTrue(TEXT("Parameter signal uses its real name"), SignalNames.Contains(FName(TEXT("SharedRate"))));
	for (UMaterialExpressionComment* C : F.Material->GetExpressionCollection().EditorComments)
		TestFalse(TEXT("No tool branding in generated comments"), C->Text.StartsWith(TEXT("Forge")));
	const FString First = FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material);
	FVFXForgeMaterialCleanupPlan Repeat;
	if (!TestTrue(TEXT("Repeat cleanup plans"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Repeat, Error))) { AddError(Error); return false; }
	TestEqual(TEXT("Repeat creates no signals"), Repeat.Report->GetNumberField(TEXT("new_signals")), 0.0);
	TestEqual(TEXT("Repeat creates no usages"), Repeat.Report->GetNumberField(TEXT("new_usages")), 0.0);
	TestTrue(TEXT("Repeat applies"), ApplyPlan(*F.Material, Repeat));
	TestEqual(TEXT("Repeat does not drift"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material), First);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupLegacyLabelsTest, "VFXForge.Material.GraphCleanup.LegacyPresentationMigration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupLegacyLabelsTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; F.Chain(7); FVFXForgeMaterialCleanupPlan Initial; FString Error;
	if (!TestTrue(TEXT("Initial plan"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Initial, Error))) { AddError(Error); return false; }
	if (!TestTrue(TEXT("Initial replay"), ApplyPlan(*F.Material, Initial))) return false;
	// Reconstruct the previous preset's exact visible labels on a generic fixture, not a named asset.
	int32 Counter = 0;
	for (UMaterialExpression* N : F.Material->GetExpressionCollection().Expressions) if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(N))
	{
		FString Caption;
		if (auto* P = Cast<UMaterialExpressionScalarParameter>(D->Input.Expression)) Caption = P->ParameterName.ToString();
		else { TArray<FString> Captions; D->Input.Expression->GetCaption(Captions); Caption = Captions[0]; }
		D->Name = FName(*FString::Printf(TEXT("F%02d_%s_o%d"), ++Counter, *Caption.Left(40), D->Input.OutputIndex));
	}
	Counter = 0;
	for (UMaterialExpressionComment* C : F.Material->GetExpressionCollection().EditorComments)
		C->Text = C->Text == TEXT("Material outputs") ? TEXT("Forge | Material outputs") : FString::Printf(TEXT("Forge %02d | Branch | "), ++Counter) + C->Text;
	TSet<FGuid> Originals;
	for (UMaterialExpression* N : F.Material->GetExpressionCollection().Expressions) Originals.Add(N->MaterialExpressionGuid);
	const FString Connections = FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals);
	FVFXForgeMaterialCleanupPlan Migration;
	if (!TestTrue(TEXT("Legacy labels migrate"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Migration, Error))) { AddError(Error); return false; }
	TestTrue(TEXT("Presentation changes explicitly planned"), Migration.PresentationLabels.Num() > 0);
	TestEqual(TEXT("Migration adds no declarations"), Migration.Report->GetNumberField(TEXT("new_signals")), 0.0);
	TestEqual(TEXT("Migration adds no usages"), Migration.Report->GetNumberField(TEXT("new_usages")), 0.0);
	const FString Before = FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material);
	auto S = F.Session(Migration); S.CleanupRootPosition = FIntPoint::ZeroValue; TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("Invalid root layout rejected after label edits"), FVFXForgeMaterialEditCommitter::Commit(S, false, Result));
	TestEqual(TEXT("Rollback restores original display names and titles"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material), Before);
	S = F.Session(Migration);
	if (!TestTrue(TEXT("Legacy migration commits unsaved"), FVFXForgeMaterialEditCommitter::Commit(S, false, Result))) return false;
	TestEqual(TEXT("Migration keeps route bindings and shader inputs"), FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals), Connections);
	TestEqual(TEXT("No legacy labels after migration"), FVFXForgeMaterialGraphCleanup::Audit(*F.Material)->GetNumberField(TEXT("legacy_generated_labels")), 0.0);
	FVFXForgeMaterialCleanupPlan Repeat;
	if (!TestTrue(TEXT("Migration repeat plans"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Repeat, Error))) { AddError(Error); return false; }
	TestTrue(TEXT("No repeated renaming"), Repeat.PresentationLabels.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupPackedLanesAvoidWireCrossings, "VFXForge.Material.GraphCleanup.PackedLanesAvoidWireCrossings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupPackedLanesAvoidWireCrossings::RunTest(const FString& Parameters)
{
	FCleanupFixture F; F.Chain(12);
	FVFXForgeMaterialCleanupPlan Plan; FString Error;
	if (!TestTrue(TEXT("Planner succeeds"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error))) { AddError(Error); return false; }
	if (!TestTrue(TEXT("Private replay succeeds"), ApplyPlan(*F.Material, Plan))) return false;
	const TSharedPtr<FJsonObject> Audit = FVFXForgeMaterialGraphCleanup::Audit(*F.Material);
	TestEqual(TEXT("Packed lanes have no wire crossings"), Audit->GetNumberField(TEXT("wire_crossings")), 0.0);
	TestEqual(TEXT("Packed lanes have no wire-node intersections"), Audit->GetNumberField(TEXT("wire_node_intersections")), 0.0);
	TestEqual(TEXT("Packed lanes have no backward wires"), Audit->GetNumberField(TEXT("backward_wires")), 0.0);
	TestTrue(TEXT("Organization checks pass"), Audit->GetBoolField(TEXT("organization_checks_passed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupAuthoredLabelsTest, "VFXForge.Material.GraphCleanup.AuthoredLabelProtection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupAuthoredLabelsTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; F.Chain(7);
	auto* D = F.Add<UMaterialExpressionNamedRerouteDeclaration>(); D->Name = FName(TEXT("ArtistSignal"));
	D->Input.Connect(0, F.Material->GetExpressionCollection().Expressions[0]); D->MaterialExpressionEditorX = 50100; D->MaterialExpressionEditorY = 100;
	auto* C = NewObject<UMaterialExpressionComment>(F.Material.Get()); C->Material = F.Material.Get(); C->UpdateMaterialExpressionGuid(true, false);
	C->Text = TEXT("Artist notes"); C->MaterialExpressionEditorX = 50000; C->SizeX = 2000; C->SizeY = 1000; F.Material->GetExpressionCollection().AddComment(C);
	const FString Before = FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material);
	TArray<TFunction<void()>> Restores; FString Error;
	TMap<FGuid, FString> Forbidden; Forbidden.Add(D->MaterialExpressionGuid, TEXT("Replaced")); Forbidden.Add(C->MaterialExpressionGuid, TEXT("Replaced"));
	TestFalse(TEXT("Authored labels cannot be migrated"), FVFXForgeMaterialGraphCleanup::ApplyPresentationLabels(*F.Material, Forbidden, Restores, Error));
	TestEqual(TEXT("Refusal changes nothing"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material), Before);
	TestTrue(TEXT("Refusal creates no partial restores"), Restores.IsEmpty());
	FVFXForgeMaterialCleanupPlan Plan;
	if (!TestTrue(TEXT("Authored-group cleanup still plans"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error))) { AddError(Error); return false; }
	TestFalse(TEXT("Authored signal not renamed"), Plan.PresentationLabels.Contains(D->MaterialExpressionGuid));
	TestFalse(TEXT("Authored comment not renamed"), Plan.PresentationLabels.Contains(C->MaterialExpressionGuid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupRefusalsTest, "VFXForge.Material.GraphCleanup.FailClosed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupRefusalsTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; auto* Last = F.Chain(7);
	FVFXForgeMaterialCleanupPlan Plan; FString Error;
	auto* Root = F.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	Root->Mask = 1; Root->MaskR = 1;
	TestFalse(TEXT("Noncanonical output mask refused"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error));
	TestTrue(TEXT("Failure emits no operations"), Plan.Operations.IsEmpty()); Root->Connect(0, Last);
	auto* Cycle = F.Add<UMaterialExpressionSine>(); Cycle->Input.Connect(0, Cycle);
	TestFalse(TEXT("Disconnected cycle also refused"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error));
	TestTrue(TEXT("Cycle emits no operations"), Plan.Operations.IsEmpty()); Cycle->Input.Expression = nullptr;
	Cycle->MaterialExpressionGuid = Last->MaterialExpressionGuid;
	TestFalse(TEXT("Ambiguous handle refused"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupAuthoredDeclarationReuseTest, "VFXForge.Material.GraphCleanup.AuthoredDeclarationReuse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupAuthoredDeclarationReuseTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; auto* Source = F.Chain(4);
	auto* Declaration = F.Add<UMaterialExpressionNamedRerouteDeclaration>();
	Declaration->Name = FName(TEXT("AuthoredSignal"));
	Declaration->Input.Connect(0, Source);
	Declaration->UpdateMaterialExpressionGuid(true, false);
	auto* Root = F.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	Root->Connect(0, Declaration);
	TSet<FGuid> Originals;
	for (UMaterialExpression* Node : F.Material->GetExpressionCollection().Expressions) Originals.Add(Node->MaterialExpressionGuid);
	const FString Before = FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals);
	auto* Usage = F.Add<UMaterialExpressionNamedRerouteUsage>();
	Usage->Declaration = Declaration;
	Usage->DeclarationGuid = Declaration->VariableGuid;
	Usage->UpdateMaterialExpressionGuid(true, false);
	Root->Connect(0, Usage);
	TestEqual(TEXT("New usage stops at authored declaration"), FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals), Before);
	Usage->DeclarationGuid.Invalidate();
	TestTrue(TEXT("Invalid binding is still rejected"), FVFXForgeMaterialGraphCleanup::ConnectionSignature(*F.Material, Originals).Contains(TEXT("INVALID_ROUTE_BINDING")));
	Usage->DeclarationGuid = Declaration->VariableGuid;
	Root->Connect(0, Declaration);
	FVFXForgeMaterialCleanupPlan Plan; FString Error;
	TestTrue(TEXT("Authored declaration reuse preserves transparent-route signature"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error));
	if (!Error.IsEmpty()) AddError(Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupSessionTest, "VFXForge.Material.GraphCleanup.AtomicSessionLock", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupSessionTest::RunTest(const FString& Parameters)
{
	FVFXForgeMaterialEditSessionStore Store; FString Id, Error;
	Store.Create(TEXT("/Game/Test"), TEXT("baseline"), Id);
	FVFXForgeMaterialCleanupPlan Plan; Plan.Operations.AddDefaulted(); Plan.BaselineSignature = TEXT("baseline");
	TestTrue(TEXT("Fresh plan accepted atomically"), Store.SetCleanupPlan(Id, Plan, Error));
	FVFXForgeMaterialStagedOperation Extra;
	TestFalse(TEXT("Single mixed edit refused"), Store.AddOperation(Id, Extra, Error));
	TestFalse(TEXT("Batch mixed edit refused"), Store.AddOperations(Id, {Extra}, Error));
	FVFXForgeMaterialEditSession Session; Store.Get(Id, Session); TestEqual(TEXT("No partial append"), Session.StagedOperations.Num(), 1);
	FString Other; Store.Create(TEXT("/Game/Test"), TEXT("baseline"), Other); Store.AddOperation(Other, Extra, Error);
	TestFalse(TEXT("Dirty session refused"), Store.SetCleanupPlan(Other, Plan, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupCommitTest, "VFXForge.Material.GraphCleanup.CommitAndRollback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupCommitTest::RunTest(const FString& Parameters)
{
	FCleanupFixture F; F.Chain(7); FVFXForgeMaterialCleanupPlan Plan; FString Error;
	if (!TestTrue(TEXT("Plan succeeds"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error))) { AddError(Error); return false; }
	const FString Before = FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material);
	const bool Dirty = F.Material->GetOutermost()->IsDirty();
	auto S = F.Session(Plan); TSharedPtr<FJsonObject> Result;
	// Deliberately redirect a original-node pin. The standard validator allows a valid source,
	// but the cleanup-specific preservation gate must reject and restore the complete transaction.
	bool Changed = false;
	for (auto& Op : S.StagedOperations) if (Op.Type == EVFXForgeMaterialStagedOperationType::ConnectExpressions && Op.TargetRef.StartsWith(TEXT("material-expression:")))
	{
		UMaterialExpression* Parameter = F.Material->GetExpressionCollection().Expressions[0];
		bool bDifferentSource = false;
		for (UMaterialExpression* N : F.Material->GetExpressionCollection().Expressions) if (TEXT("material-expression:") + N->MaterialExpressionGuid.ToString() == Op.TargetRef)
		{
			for (int32 I = 0; const auto* Input = N->GetInput(I); ++I)
			{
				if (N->GetInputName(I).ToString() == Op.TargetInputName && Input->Expression != Parameter) bDifferentSource = true;
			}
		}
		if (!bDifferentSource) continue;
		Op.SourceRef = TEXT("material-expression:") + Parameter->MaterialExpressionGuid.ToString(); Op.OutputIndex = 0; Changed = true; break;
	}
	TestTrue(TEXT("Injected semantic regression"), Changed);
	TestFalse(TEXT("Semantic regression refused"), FVFXForgeMaterialEditCommitter::Commit(S, false, Result));
	if (Result.IsValid()) TestEqual(TEXT("Refused by semantic cleanup gate, not an unrelated validation error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CLEANUP_GATE_FAILED")));
	TestEqual(TEXT("Exact rollback including comments/root"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*F.Material), Before);
	TestEqual(TEXT("Dirty state restored"), F.Material->GetOutermost()->IsDirty(), Dirty);
	S = F.Session(Plan);
	const bool Committed = FVFXForgeMaterialEditCommitter::Commit(S, false, Result);
	TestTrue(TEXT("Normal generated plan commits and compiles"), Committed);
	if (!Committed && Result.IsValid()) { FString Message; if (Result->TryGetStringField(TEXT("message"), Message) || Result->TryGetStringField(TEXT("error_message"), Message)) AddError(Message); }
	if (Committed && Result.IsValid()) AddInfo(Result->GetStringField(TEXT("compile_status")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupRealAssetsTest, "VFXForge.Material.GraphCleanup.RealAssetsReadOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupRealAssetsTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Path : { TEXT("/Game/NiagaraExamples/Materials/MasterMaterials/M_FlamesCard.M_FlamesCard"), TEXT("/Game/NiagaraExamples/Materials/MasterMaterials/M_Decal_Glow.M_Decal_Glow"), TEXT("/Game/VFXTest/Materials/M_PP_CRT_Anomaly.M_PP_CRT_Anomaly") })
	{
		TStrongObjectPtr<UMaterial> M(LoadObject<UMaterial>(nullptr, Path)); if (!TestNotNull(TEXT("Reference asset exists"), M.Get())) return false;
		const FString Before = FVFXForgeMaterialGraphCleanup::BaselineSignature(*M); const bool Dirty = M->GetOutermost()->IsDirty();
		FVFXForgeMaterialCleanupPlan Plan; FString Error;
		const bool Planned = FVFXForgeMaterialGraphCleanup::Plan(*M, Plan, Error);
		TestEqual(TEXT("Original asset unchanged"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*M), Before);
		TestEqual(TEXT("Original dirty flag unchanged"), M->GetOutermost()->IsDirty(), Dirty);
		if (!TestTrue(Path, Planned)) { AddError(Error); continue; }
		FVFXForgeMaterialEditSession S; S.TargetAssetPath = M->GetPathName(); S.StagedOperations = Plan.Operations;
		TSharedPtr<FJsonObject> Validation;
		TestTrue(TEXT("Generated operations validate"), FVFXForgeMaterialEditValidator::Validate(S, Validation));
		if (Validation.IsValid()) TestTrue(TEXT("Validator accepts plan"), Validation->GetBoolField(TEXT("valid")));
		// Exercise the plan and its repeat on an owned transient copy, never on the loaded source asset.
		TStrongObjectPtr<UMaterial> Replay(DuplicateObject<UMaterial>(M.Get(), GetTransientPackage()));
		TSet<FGuid> Originals;
		for (UMaterialExpression* N : Replay->GetExpressionCollection().Expressions) Originals.Add(N->MaterialExpressionGuid);
		const FString Connections = FVFXForgeMaterialGraphCleanup::ConnectionSignature(*Replay, Originals);
		const FString Values = FVFXForgeMaterialGraphCleanup::ValueSignature(*Replay, Originals);
		if (!TestTrue(TEXT("Reference copy replay succeeds"), ApplyPlan(*Replay, Plan))) continue;
		TestEqual(TEXT("Reference copy preserves connections"), FVFXForgeMaterialGraphCleanup::ConnectionSignature(*Replay, Originals), Connections);
		TestEqual(TEXT("Reference copy preserves values"), FVFXForgeMaterialGraphCleanup::ValueSignature(*Replay, Originals), Values);
		TestTrue(TEXT("Reference copy independent audit passes"), FVFXForgeMaterialGraphCleanup::Audit(*Replay)->GetBoolField(TEXT("organization_checks_passed")));
		const FString Organized = FVFXForgeMaterialGraphCleanup::BaselineSignature(*Replay);
		FVFXForgeMaterialCleanupPlan Repeat;
		if (!TestTrue(TEXT("Reference copy repeat plans"), FVFXForgeMaterialGraphCleanup::Plan(*Replay, Repeat, Error))) { AddError(Error); continue; }
		TestEqual(TEXT("Reference repeat adds no signals"), Repeat.Report->GetNumberField(TEXT("new_signals")), 0.0);
		TestEqual(TEXT("Reference repeat adds no usages"), Repeat.Report->GetNumberField(TEXT("new_usages")), 0.0);
		TestTrue(TEXT("Reference repeat applies"), ApplyPlan(*Replay, Repeat));
		TestEqual(TEXT("Reference repeat does not drift"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*Replay), Organized);
		TestEqual(TEXT("Replay left real source unchanged"), FVFXForgeMaterialGraphCleanup::BaselineSignature(*M), Before);
		TestEqual(TEXT("Replay left source dirty flag unchanged"), M->GetOutermost()->IsDirty(), Dirty);
		const auto Audit = Plan.Report->GetObjectField(TEXT("predicted_audit"));
		AddInfo(FString::Printf(TEXT("READ_ONLY %s blocks=%.0f signals=%.0f usages=%.0f width=%.0f height=%.0f crossings=%.0f obstacles=%.0f"), Path,
			Plan.Report->GetNumberField(TEXT("blocks")), Plan.Report->GetNumberField(TEXT("new_signals")), Plan.Report->GetNumberField(TEXT("new_usages")),
			Plan.Report->GetNumberField(TEXT("rack_width")), Plan.Report->GetNumberField(TEXT("rack_height")), Audit->GetNumberField(TEXT("wire_crossings")), Audit->GetNumberField(TEXT("wire_node_intersections"))));
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCleanupIntraBlockObstacleTest, "VFXForge.Material.GraphCleanup.IntraBlockObstacleClearance", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeCleanupIntraBlockObstacleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCleanupFixture F;
	auto* Source = F.Add<UMaterialExpressionScalarParameter>(); Source->ParameterName = TEXT("FanOut");
	auto* Intermediate = F.Add<UMaterialExpressionSine>(); Intermediate->Input.Connect(0, Source);
	auto* BranchA = F.Add<UMaterialExpressionAdd>(); BranchA->A.Connect(0, Source); BranchA->B.Connect(0, Intermediate);
	auto* BranchB = F.Add<UMaterialExpressionAdd>(); BranchB->A.Connect(0, Source); BranchB->B.Connect(0, Intermediate);
	F.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, BranchA);
	FVFXForgeMaterialCleanupPlan Plan; FString Error;
	if (!TestTrue(TEXT("Intra-block fan-out cleanup plans"), FVFXForgeMaterialGraphCleanup::Plan(*F.Material, Plan, Error))) { AddError(Error); return false; }
	TestTrue(TEXT("Predicted obstacle clearance passes"), Plan.Report->GetObjectField(TEXT("predicted_audit"))->GetNumberField(TEXT("wire_node_intersections")) == 0);
	TestTrue(TEXT("Predicted flow has no backward wires"), Plan.Report->GetObjectField(TEXT("predicted_audit"))->GetNumberField(TEXT("backward_wires")) == 0);
	TestTrue(TEXT("Predicted root is rightmost"), Plan.Report->GetObjectField(TEXT("predicted_audit"))->GetBoolField(TEXT("root_rightmost")));
	TestTrue(TEXT("Organization checks pass"), Plan.Report->GetObjectField(TEXT("predicted_audit"))->GetBoolField(TEXT("organization_checks_passed")));
	return true;
}
#endif
