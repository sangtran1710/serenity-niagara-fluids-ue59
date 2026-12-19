/**
 * Mandatory Material layout gate tests:
 * 1. Pile-up on new graph creation is automatically arranged.
 * 2. Graph content edit on existing material triggers mandatory arrangement.
 * 3. Layout-only edit session free of overlaps preserves explicit caller placement.
 * 4. Previews, node positions, and comment bounds roll back cleanly on failure, preserving package dirty flag.
 * 5. Ambiguous duplicate handle in material causes fail-closed pre-save refusal and full rollback.
 * 6. Semantic invariance across layout cleanup (topology, classes, GUIDs, properties, pin connections, root outputs) and idempotency.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNamedReroute.h"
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

namespace
{
struct FLayoutGateFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;

	FLayoutGateFixture()
	{
		Package = CreatePackage(*FString::Printf(TEXT("/Game/VFXForge/Tests/LayoutGateScratch_%s/M_GateProbe"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(Package, TEXT("M_GateProbe"), RF_Public | RF_Standalone | RF_Transactional);
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FLayoutGateFixture()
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

FOp AddExprAt(const FString& Alias, const FString& Type, const int32 X, const int32 Y, const TSharedPtr<FJsonObject>& Properties = nullptr)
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

FOp WireExpr(const FString& Source, const FString& Target, const FString& Pin)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Op.SourceRef = TEXT("alias:") + Source;
	Op.TargetRef = TEXT("alias:") + Target;
	Op.TargetInputName = Pin;
	return Op;
}

FOp AddCommentAt(const FString& Alias, const int32 X, const int32 Y, const int32 W, const int32 H)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;
	Op.NodeAlias = Alias;
	Op.EditorX = X; Op.EditorY = Y; Op.SizeX = W; Op.SizeY = H;
	Op.Properties = MakeShared<FJsonObject>();
	Op.Properties->SetStringField(TEXT("text"), Alias);
	return Op;
}

FOp ConnectOutput(const FString& Source, const FString& OutputName)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Op.SourceRef = TEXT("alias:") + Source;
	Op.MaterialInput = OutputName;
	return Op;
}

int32 AuditInt(const TSharedPtr<FJsonObject>& Audit, const TCHAR* Field)
{
	return Audit.IsValid() ? static_cast<int32>(Audit->GetNumberField(Field)) : 0;
}

template<typename KeyType, typename ValueType>
bool MapsEqual(const TMap<KeyType, ValueType>& A, const TMap<KeyType, ValueType>& B)
{
	if (A.Num() != B.Num())
	{
		return false;
	}
	for (const auto& Pair : A)
	{
		const ValueType* Found = B.Find(Pair.Key);
		if (!Found || *Found != Pair.Value)
		{
			return false;
		}
	}
	return true;
}

struct FSemanticCommentRecord
{
	FGuid Guid;
	FString Text;
	int32 EditorX = 0;
	int32 EditorY = 0;
	int32 SizeX = 0;
	int32 SizeY = 0;

	bool operator==(const FSemanticCommentRecord& Other) const
	{
		return Guid == Other.Guid
			&& Text == Other.Text
			&& EditorX == Other.EditorX
			&& EditorY == Other.EditorY
			&& SizeX == Other.SizeX
			&& SizeY == Other.SizeY;
	}
};

/** Focused semantic and layout snapshot covering node pointer, classes, GUIDs, coordinates, sizes, collapse, constants, parameters, bindings, input connections, and root outputs. */
struct FSemanticNodeRecord
{
	const UMaterialExpression* NodePtr = nullptr;
	FString ClassName;
	FGuid Guid;
	int32 EditorX = 0;
	int32 EditorY = 0;
	uint8 bCollapsed = 0;
	float ScalarDefault = 0.0f;
	float ConstantValue = 0.0f;
	uint32 InputMask = 0;
	FString ParameterName;
	FString NamedBinding;
	FString ExtraInfo;
	TMap<FString, FString> Connections; // PinName -> "SourceGuid:OutputIndex"

	bool operator==(const FSemanticNodeRecord& Other) const
	{
		return NodePtr == Other.NodePtr
			&& ClassName == Other.ClassName
			&& Guid == Other.Guid
			&& EditorX == Other.EditorX
			&& EditorY == Other.EditorY
			&& bCollapsed == Other.bCollapsed
			&& FMath::IsNearlyEqual(ScalarDefault, Other.ScalarDefault)
			&& FMath::IsNearlyEqual(ConstantValue, Other.ConstantValue)
			&& InputMask == Other.InputMask
			&& ParameterName == Other.ParameterName
			&& NamedBinding == Other.NamedBinding
			&& ExtraInfo == Other.ExtraInfo
			&& MapsEqual(Connections, Other.Connections);
	}
};

struct FSemanticGraphSnapshot
{
	TMap<FGuid, FSemanticNodeRecord> Nodes;
	TMap<FGuid, FSemanticCommentRecord> Comments;
	TMap<FString, FString> RootOutputs; // PropertyName -> "SourceGuid:OutputIndex"
	uint32 RootOutputsMask = 0;

	bool operator==(const FSemanticGraphSnapshot& Other) const
	{
		if (Nodes.Num() != Other.Nodes.Num()
			|| Comments.Num() != Other.Comments.Num()
			|| RootOutputsMask != Other.RootOutputsMask
			|| !MapsEqual(RootOutputs, Other.RootOutputs)
			|| !MapsEqual(Comments, Other.Comments))
		{
			return false;
		}
		for (const auto& Pair : Nodes)
		{
			const FSemanticNodeRecord* OtherNode = Other.Nodes.Find(Pair.Key);
			if (!OtherNode || !(*OtherNode == Pair.Value))
			{
				return false;
			}
		}
		return true;
	}
};

FSemanticGraphSnapshot CaptureSemanticSnapshot(UMaterial& Material)
{
	FSemanticGraphSnapshot Snapshot;
	for (UMaterialExpression* Expr : Material.GetExpressionCollection().Expressions)
	{
		if (!Expr || !Expr->MaterialExpressionGuid.IsValid())
		{
			continue;
		}
		FSemanticNodeRecord Record;
		Record.NodePtr = Expr;
		Record.ClassName = Expr->GetClass()->GetName();
		Record.Guid = Expr->MaterialExpressionGuid;
		Record.EditorX = Expr->MaterialExpressionEditorX;
		Record.EditorY = Expr->MaterialExpressionEditorY;
		Record.bCollapsed = static_cast<uint8>(Expr->bCollapsed);

		if (Expr->HasAParameterName())
		{
			Record.ParameterName = Expr->GetParameterName().ToString();
		}
		if (const UMaterialExpressionScalarParameter* ScalarParam = Cast<UMaterialExpressionScalarParameter>(Expr))
		{
			Record.ScalarDefault = ScalarParam->DefaultValue;
		}
		if (const UMaterialExpressionConstant* Const = Cast<UMaterialExpressionConstant>(Expr))
		{
			Record.ConstantValue = Const->R;
			Record.ExtraInfo = FString::SanitizeFloat(Const->R);
		}
		if (const UMaterialExpressionNamedRerouteDeclaration* Decl = Cast<UMaterialExpressionNamedRerouteDeclaration>(Expr))
		{
			Record.NamedBinding = Decl->Name.ToString();
			Record.ExtraInfo = Decl->Name.ToString();
		}
		else if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expr))
		{
			Record.NamedBinding = IsValid(Usage->Declaration) ? Usage->Declaration->MaterialExpressionGuid.ToString() : FString();
			Record.ExtraInfo = Record.NamedBinding;
		}

		for (int32 Index = 0; Expr->GetInput(Index); ++Index)
		{
			const FExpressionInput* Input = Expr->GetInput(Index);
			FName InputName = Expr->GetInputName(Index);
			if (InputName.IsNone() && Input)
			{
				InputName = Input->InputName;
			}
			if (Input && Input->Expression && Input->Expression->MaterialExpressionGuid.IsValid())
			{
				Record.InputMask |= (1u << FMath::Clamp(Index, 0, 31));
				Record.Connections.Add(InputName.ToString(), FString::Printf(TEXT("%s:%d"), *Input->Expression->MaterialExpressionGuid.ToString(), Input->OutputIndex));
			}
		}
		Snapshot.Nodes.Add(Record.Guid, MoveTemp(Record));
	}

	for (UMaterialExpressionComment* Comment : Material.GetExpressionCollection().EditorComments)
	{
		if (Comment && Comment->MaterialExpressionGuid.IsValid())
		{
			FSemanticCommentRecord Record;
			Record.Guid = Comment->MaterialExpressionGuid;
			Record.Text = Comment->Text;
			Record.EditorX = Comment->MaterialExpressionEditorX;
			Record.EditorY = Comment->MaterialExpressionEditorY;
			Record.SizeX = Comment->SizeX;
			Record.SizeY = Comment->SizeY;
			Snapshot.Comments.Add(Record.Guid, MoveTemp(Record));
		}
	}

	int32 PropIndex = 0;
	for (const TPair<FString, EMaterialProperty>& Pair : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		const FExpressionInput* Input = Material.GetExpressionInputForProperty(Pair.Value);
		if (Input && Input->Expression && Input->Expression->MaterialExpressionGuid.IsValid())
		{
			Snapshot.RootOutputsMask |= (1u << FMath::Clamp(PropIndex, 0, 31));
			Snapshot.RootOutputs.Add(Pair.Key, FString::Printf(TEXT("%s:%d"), *Input->Expression->MaterialExpressionGuid.ToString(), Input->OutputIndex));
		}
		++PropIndex;
	}
	return Snapshot;
}
} // namespace

// 1. Pile-up on new graph is automatically arranged
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGatePileUpTest,
	"VFXForge.Material.LayoutGate.PileUpOnNewGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGatePileUpTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;
	TSharedRef<FJsonObject> Param = MakeShared<FJsonObject>();
	Param->SetStringField(TEXT("parameter_name"), TEXT("Scale"));

	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddExprAt(TEXT("Time"), TEXT("Time"), 50, 50),
		AddExprAt(TEXT("Scale"), TEXT("ScalarParameter"), 50, 50, Param),
		AddExprAt(TEXT("Multiply"), TEXT("Multiply"), 50, 50),
		AddExprAt(TEXT("Sine"), TEXT("Sine"), 50, 50),
		WireExpr(TEXT("Time"), TEXT("Multiply"), TEXT("A")),
		WireExpr(TEXT("Scale"), TEXT("Multiply"), TEXT("B")),
		WireExpr(TEXT("Multiply"), TEXT("Sine"), TEXT("Input")),
		ConnectOutput(TEXT("Sine"), TEXT("EmissiveColor")),
	};

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Piled-up graph commits successfully"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)) || !Result.IsValid())
	{
		AddError(Result.IsValid() ? Result->GetStringField(TEXT("error_message")) : TEXT("Null result"));
		return false;
	}

	TestTrue(TEXT("layout_gate object is attached to commit result"), Result->HasField(TEXT("layout_gate")));
	const TSharedPtr<FJsonObject> Gate = Result->GetObjectField(TEXT("layout_gate"));
	TestTrue(TEXT("Layout was applied"), Gate->GetBoolField(TEXT("applied")));
	TestEqual(TEXT("Policy is mandatory arrangement on graph edit"), Gate->GetStringField(TEXT("policy")), TEXT("mandatory_arrange_on_graph_edit"));

	const TSharedPtr<FJsonObject> BeforeAudit = Gate->GetObjectField(TEXT("before_audit"));
	const TSharedPtr<FJsonObject> AfterAudit = Gate->GetObjectField(TEXT("after_audit"));
	TestTrue(TEXT("Before audit detected node overlap pile-up"), AuditInt(BeforeAudit, TEXT("overlapping_node_pairs")) > 0);
	TestEqual(TEXT("After audit has zero node overlap pairs"), AuditInt(AfterAudit, TEXT("overlapping_node_pairs")), 0);
	TestEqual(TEXT("After audit has zero comment overlap pairs"), AuditInt(AfterAudit, TEXT("overlapping_comment_pairs")), 0);

	// Ensure nodes are not all still sitting at (50, 50)
	TSet<FIntPoint> FinalCoords;
	for (const UMaterialExpression* Expr : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (Expr)
		{
			FinalCoords.Add(FIntPoint(Expr->MaterialExpressionEditorX, Expr->MaterialExpressionEditorY));
		}
	}
	TestTrue(TEXT("Nodes were spread apart deterministically"), FinalCoords.Num() > 1);
	return true;
}

// 2. Content edit on existing graph triggers mandatory arrangement
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateExistingEditTest,
	"VFXForge.Material.LayoutGate.ExistingGraphContentEdit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateExistingEditTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;

	// Initial clean setup
	FVFXForgeMaterialEditSession InitialSession = Fixture.MakeSession();
	InitialSession.StagedOperations = {
		AddExprAt(TEXT("Time"), TEXT("Time"), 0, 0),
		ConnectOutput(TEXT("Time"), TEXT("EmissiveColor")),
	};
	TSharedPtr<FJsonObject> InitialResult;
	if (!TestTrue(TEXT("Initial graph commits"), FVFXForgeMaterialEditCommitter::Commit(InitialSession, false, InitialResult)) || !InitialResult.IsValid())
	{
		return false;
	}

	// Stage a content edit adding a Sine expression wired to existing Time
	const TSharedPtr<FJsonObject>* InitialAliases = nullptr;
	if (!TestTrue(TEXT("Initial alias map is available"), InitialResult->TryGetObjectField(TEXT("alias_to_node_handle"), InitialAliases) && InitialAliases && InitialAliases->IsValid()))
	{
		return false;
	}
	FOp ExistingTimeWire = WireExpr(TEXT("Time"), TEXT("Sine"), TEXT("Input"));
	ExistingTimeWire.SourceRef = (*InitialAliases)->GetStringField(TEXT("alias:Time"));
	FVFXForgeMaterialEditSession EditSession = Fixture.MakeSession();
	EditSession.StagedOperations = {
		AddExprAt(TEXT("Sine"), TEXT("Sine"), 300, 0),
		ExistingTimeWire,
		ConnectOutput(TEXT("Sine"), TEXT("EmissiveColor")),
	};
	TSharedPtr<FJsonObject> EditResult;
	if (!TestTrue(TEXT("Content edit commits"), FVFXForgeMaterialEditCommitter::Commit(EditSession, false, EditResult)) || !EditResult.IsValid())
	{
		AddError(EditResult.IsValid() ? EditResult->GetStringField(TEXT("error_message")) : TEXT("Null result"));
		return false;
	}

	const TSharedPtr<FJsonObject> Gate = EditResult->GetObjectField(TEXT("layout_gate"));
	TestTrue(TEXT("Arrangement applied on content edit"), Gate->GetBoolField(TEXT("applied")));
	TestEqual(TEXT("Policy reflects mandatory arrangement on graph content edit"), Gate->GetStringField(TEXT("policy")), TEXT("mandatory_arrange_on_graph_edit"));
	return true;
}

// 3. Layout-only edit session free of overlaps preserves explicit caller placement
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGatePreserveExplicitTest,
	"VFXForge.Material.LayoutGate.LayoutOnlyPositionPreservation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGatePreserveExplicitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;

	FVFXForgeMaterialEditSession InitialSession = Fixture.MakeSession();
	InitialSession.StagedOperations = {
		AddExprAt(TEXT("NodeA"), TEXT("Time"), 100, 100),
		AddExprAt(TEXT("NodeB"), TEXT("Sine"), 500, 100),
		WireExpr(TEXT("NodeA"), TEXT("NodeB"), TEXT("Input")),
		ConnectOutput(TEXT("NodeB"), TEXT("EmissiveColor")),
	};
	TSharedPtr<FJsonObject> InitialResult;
	if (!TestTrue(TEXT("Initial graph commits"), FVFXForgeMaterialEditCommitter::Commit(InitialSession, false, InitialResult)) || !InitialResult.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* AliasMapPtr = nullptr;
	if (!TestTrue(TEXT("alias_to_node_handle present"), InitialResult->TryGetObjectField(TEXT("alias_to_node_handle"), AliasMapPtr) && AliasMapPtr && AliasMapPtr->IsValid()))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> AliasMap = *AliasMapPtr;
	const FString NodeAHandle = AliasMap->GetStringField(TEXT("alias:NodeA"));
	const FString NodeBHandle = AliasMap->GetStringField(TEXT("alias:NodeB"));

	// Stage ONLY layout moves to distinct, well-separated coordinates
	const FIntPoint ExplicitCoordA(200, 300);
	const FIntPoint ExplicitCoordB(800, 300);

	FVFXForgeMaterialEditSession LayoutSession = Fixture.MakeSession();
	FOp MoveA;
	MoveA.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
	MoveA.TargetRef = NodeAHandle;
	MoveA.EditorX = ExplicitCoordA.X;
	MoveA.EditorY = ExplicitCoordA.Y;
	LayoutSession.StagedOperations.Add(MoveA);

	FOp MoveB;
	MoveB.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
	MoveB.TargetRef = NodeBHandle;
	MoveB.EditorX = ExplicitCoordB.X;
	MoveB.EditorY = ExplicitCoordB.Y;
	LayoutSession.StagedOperations.Add(MoveB);

	TSharedPtr<FJsonObject> LayoutResult;
	if (!TestTrue(TEXT("Layout-only session commits"), FVFXForgeMaterialEditCommitter::Commit(LayoutSession, false, LayoutResult)) || !LayoutResult.IsValid())
	{
		AddError(LayoutResult.IsValid() ? LayoutResult->GetStringField(TEXT("error_message")) : TEXT("Null result"));
		return false;
	}

	const TSharedPtr<FJsonObject> Gate = LayoutResult->GetObjectField(TEXT("layout_gate"));
	TestFalse(TEXT("Automatic arrangement NOT applied (explicit preserved)"), Gate->GetBoolField(TEXT("applied")));
	TestEqual(TEXT("Policy is preserve_explicit_layout"), Gate->GetStringField(TEXT("policy")), TEXT("preserve_explicit_layout"));

	// Verify exact coordinates match caller's explicit values
	UMaterialExpression* ExprA = nullptr;
	UMaterialExpression* ExprB = nullptr;
	for (UMaterialExpression* Expr : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (Expr && FString::Printf(TEXT("material-expression:%s"), *Expr->MaterialExpressionGuid.ToString()) == NodeAHandle)
		{
			ExprA = Expr;
		}
		if (Expr && FString::Printf(TEXT("material-expression:%s"), *Expr->MaterialExpressionGuid.ToString()) == NodeBHandle)
		{
			ExprB = Expr;
		}
	}
	if (TestNotNull(TEXT("ExprA found"), ExprA))
	{
		TestEqual(TEXT("ExprA kept explicit X"), ExprA->MaterialExpressionEditorX, ExplicitCoordA.X);
		TestEqual(TEXT("ExprA kept explicit Y"), ExprA->MaterialExpressionEditorY, ExplicitCoordA.Y);
	}
	if (TestNotNull(TEXT("ExprB found"), ExprB))
	{
		TestEqual(TEXT("ExprB kept explicit X"), ExprB->MaterialExpressionEditorX, ExplicitCoordB.X);
		TestEqual(TEXT("ExprB kept explicit Y"), ExprB->MaterialExpressionEditorY, ExplicitCoordB.Y);
	}
	return true;
}

// 4. Previews, node positions, and comment bounds roll back cleanly on failure, preserving package dirty flag
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateRollbackTest,
	"VFXForge.Material.LayoutGate.PreviewsAndCommentRollbackOnFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;

	// Establish baseline with existing comment and uncollapsed node
	UMaterialExpressionComment* InitialComment = NewObject<UMaterialExpressionComment>(Fixture.Material);
	InitialComment->MaterialExpressionEditorX = 20;
	InitialComment->MaterialExpressionEditorY = 30;
	InitialComment->SizeX = 350;
	InitialComment->SizeY = 250;
	InitialComment->Text = TEXT("BaseLane");
	InitialComment->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddComment(InitialComment);

	UMaterialExpressionTime* InitialNode = NewObject<UMaterialExpressionTime>(Fixture.Material);
	InitialNode->MaterialExpressionEditorX = 40;
	InitialNode->MaterialExpressionEditorY = 50;
	InitialNode->bCollapsed = 0;
	InitialNode->UpdateMaterialExpressionGuid(true, true);
	Fixture.Material->GetExpressionCollection().AddExpression(InitialNode);
	Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, InitialNode);
	Fixture.Material->PostEditChange();
	Fixture.Package->SetDirtyFlag(false);

	const bool bInitialDirty = Fixture.Package->IsDirty();
	TestFalse(TEXT("Fixture package starts clean"), bInitialDirty);

	// Stage an edit adding a new Sine expression with no input connected, wired to EmissiveColor.
	// This passes preflight validation (outputs are connected and valid), reaches and applies the layout gate,
	// and subsequently fails shader compilation with COMMIT_COMPILE_ERRORS, triggering full rollback.
	FVFXForgeMaterialEditSession FailingSession = Fixture.MakeSession();
	FailingSession.StagedOperations = {
		AddExprAt(TEXT("Dangling"), TEXT("Sine"), 100, 100),
		ConnectOutput(TEXT("Dangling"), TEXT("EmissiveColor")),
	};

	TSharedPtr<FJsonObject> Result;
	const bool bCommitSucceeded = FVFXForgeMaterialEditCommitter::Commit(FailingSession, false, Result);
	TestFalse(TEXT("Commit fails due to shader compile error"), bCommitSucceeded);
	if (!TestTrue(TEXT("Failure returns structured result"), Result.IsValid()))
	{
		return false;
	}

	TestEqual(TEXT("Error is COMMIT_COMPILE_ERRORS"), Result->GetStringField(TEXT("error_code")), TEXT("COMMIT_COMPILE_ERRORS"));
	const TSharedPtr<FJsonObject>* GatePtr = nullptr;
	if (TestTrue(TEXT("layout_gate is attached to failure result"), Result->TryGetObjectField(TEXT("layout_gate"), GatePtr) && GatePtr && GatePtr->IsValid()))
	{
		TestTrue(TEXT("Layout gate applied was true prior to compile failure"), (*GatePtr)->GetBoolField(TEXT("applied")));
	}

	// Assert root output restored
	const FExpressionInput* EmissiveInput = Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	if (TestNotNull(TEXT("EmissiveColor input exists"), EmissiveInput))
	{
		TestEqual(TEXT("EmissiveColor restored to InitialNode"), EmissiveInput->Expression, static_cast<UMaterialExpression*>(InitialNode));
	}

	// Assert node and comment counts restored (newly added Dangling Sine removed)
	TestEqual(TEXT("Expression count restored to 1"), Fixture.Material->GetExpressionCollection().Expressions.Num(), 1);
	TestEqual(TEXT("Comment count restored to 1"), Fixture.Material->GetExpressionCollection().EditorComments.Num(), 1);

	// Verify rollback restored original comment position and size
	TestEqual(TEXT("Comment X restored"), InitialComment->MaterialExpressionEditorX, 20);
	TestEqual(TEXT("Comment Y restored"), InitialComment->MaterialExpressionEditorY, 30);
	TestEqual(TEXT("Comment SizeX restored"), InitialComment->SizeX, 350);
	TestEqual(TEXT("Comment SizeY restored"), InitialComment->SizeY, 250);

	// Verify rollback restored original node position and collapsed state
	TestEqual(TEXT("Node X restored"), InitialNode->MaterialExpressionEditorX, 40);
	TestEqual(TEXT("Node Y restored"), InitialNode->MaterialExpressionEditorY, 50);
	TestEqual(TEXT("Node bCollapsed restored to uncollapsed"), static_cast<int32>(InitialNode->bCollapsed), 0);

	// Verify package dirty flag remained clean
	TestEqual(TEXT("Package dirty flag restored to initial state"), Fixture.Package->IsDirty(), bInitialDirty);
	return true;
}

// 5. Ambiguity late-fail pre-save: duplicate GUID in material causes fail-closed pre-save refusal and rollback
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateAmbiguityFailTest,
	"VFXForge.Material.LayoutGate.AmbiguityLateFailPreSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateAmbiguityFailTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;

	// Directly create two comments sharing the exact same GUID (representing real corrupted/duplicated assets)
	const FGuid SharedGuid = FGuid::NewGuid();
	UMaterialExpressionComment* Comment1 = NewObject<UMaterialExpressionComment>(Fixture.Material);
	Comment1->MaterialExpressionGuid = SharedGuid;
	Comment1->Text = TEXT("Dupe1");
	Comment1->MaterialExpressionEditorX = 0;
	Comment1->MaterialExpressionEditorY = 0;
	Comment1->SizeX = 300;
	Comment1->SizeY = 200;
	Fixture.Material->GetExpressionCollection().AddComment(Comment1);

	UMaterialExpressionComment* Comment2 = NewObject<UMaterialExpressionComment>(Fixture.Material);
	Comment2->MaterialExpressionGuid = SharedGuid;
	Comment2->Text = TEXT("Dupe2");
	Comment2->MaterialExpressionEditorX = 400;
	Comment2->MaterialExpressionEditorY = 0;
	Comment2->SizeX = 300;
	Comment2->SizeY = 200;
	Fixture.Material->GetExpressionCollection().AddComment(Comment2);

	Fixture.Material->PostEditChange();
	Fixture.Package->SetDirtyFlag(false);
	const bool bInitialDirty = Fixture.Package->IsDirty();

	// Stage a valid edit on OTHER nodes (staged operations do not target the comments, so early check passes)
	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddExprAt(TEXT("Time"), TEXT("Time"), 100, 100),
		ConnectOutput(TEXT("Time"), TEXT("EmissiveColor")),
	};

	TSharedPtr<FJsonObject> Result;
	const bool bCommitSucceeded = FVFXForgeMaterialEditCommitter::Commit(Session, false, Result);
	TestFalse(TEXT("Commit fails closed due to ambiguous handle"), bCommitSucceeded);
	if (!TestTrue(TEXT("Ambiguity failure returns structured result"), Result.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Error code is LAYOUT_AMBIGUOUS_HANDLE"), Result->GetStringField(TEXT("error_code")), TEXT("LAYOUT_AMBIGUOUS_HANDLE"));

	const TSharedPtr<FJsonObject>* GatePtr = nullptr;
	if (TestTrue(TEXT("layout_gate is present in failure result"), Result->TryGetObjectField(TEXT("layout_gate"), GatePtr) && GatePtr && GatePtr->IsValid()))
	{
		TestFalse(TEXT("Layout was not applied"), (*GatePtr)->GetBoolField(TEXT("applied")));
		TestTrue(TEXT("Manual review required on ambiguity error"), (*GatePtr)->GetBoolField(TEXT("manual_review_required")));
	}

	// Verify rollback deleted the staged Time expression
	bool bTimeExpressionFound = false;
	for (const UMaterialExpression* Expr : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (Expr && Expr->IsA<UMaterialExpressionTime>())
		{
			bTimeExpressionFound = true;
			break;
		}
	}
	TestFalse(TEXT("Staged expression was rolled back and deleted"), bTimeExpressionFound);
	TestEqual(TEXT("Package dirty state preserved on failure"), Fixture.Package->IsDirty(), bInitialDirty);
	return true;
}

// 6. Semantic invariance across layout cleanup and idempotency
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateInvarianceTest,
	"VFXForge.Material.LayoutGate.SemanticInvarianceAndIdempotency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateInvarianceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;

	// Build a non-trivial graph with non-zero scalar default and a constant
	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	TSharedRef<FJsonObject> Param = MakeShared<FJsonObject>();
	Param->SetStringField(TEXT("parameter_name"), TEXT("Intensity"));
	Param->SetNumberField(TEXT("default_value"), 2.5);

	TSharedRef<FJsonObject> ConstProps = MakeShared<FJsonObject>();
	ConstProps->SetNumberField(TEXT("value"), 0.75);

	TSharedRef<FJsonObject> TextureProps = MakeShared<FJsonObject>();
	TextureProps->SetStringField(TEXT("texture_path"), TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));

	Session.StagedOperations = {
		AddCommentAt(TEXT("MathLane"), 0, 0, 600, 400),
		AddExprAt(TEXT("Time"), TEXT("Time"), 50, 50),
		AddExprAt(TEXT("Param"), TEXT("ScalarParameter"), 50, 50, Param),
		AddExprAt(TEXT("ConstVal"), TEXT("Constant"), 50, 50, ConstProps),
		AddExprAt(TEXT("Mult"), TEXT("Multiply"), 50, 50),
		AddExprAt(TEXT("Sine"), TEXT("Sine"), 50, 50),
		AddExprAt(TEXT("AddNode"), TEXT("Add"), 50, 50),
		AddExprAt(TEXT("UV"), TEXT("TextureCoordinate"), 50, 50),
		AddExprAt(TEXT("Tex"), TEXT("TextureSample"), 50, 50, TextureProps),
		WireExpr(TEXT("Time"), TEXT("Mult"), TEXT("A")),
		WireExpr(TEXT("Param"), TEXT("Mult"), TEXT("B")),
		WireExpr(TEXT("Mult"), TEXT("Sine"), TEXT("Input")),
		WireExpr(TEXT("Sine"), TEXT("AddNode"), TEXT("A")),
		WireExpr(TEXT("ConstVal"), TEXT("AddNode"), TEXT("B")),
		WireExpr(TEXT("UV"), TEXT("Tex"), TEXT("Coordinates")),
		ConnectOutput(TEXT("AddNode"), TEXT("EmissiveColor")),
	};

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Initial graph commits and rearranges"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)) || !Result.IsValid())
	{
		return false;
	}

	// Capture semantic snapshot after first clean layout
	const FSemanticGraphSnapshot Snapshot1 = CaptureSemanticSnapshot(*Fixture.Material);

	// Perform a layout-only second pass (idempotency check)
	FVFXForgeLayoutOptions Options;
	TArray<FVFXForgeLayoutMove> SecondMoves;
	TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*Fixture.Material, Options, SecondMoves, Report);

	FVFXForgeMaterialEditSession SecondSession = Fixture.MakeSession();
	for (const FVFXForgeLayoutMove& Move : SecondMoves)
	{
		FOp MoveOp;
		MoveOp.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
		MoveOp.TargetRef = Move.Handle;
		MoveOp.EditorX = Move.Position.X;
		MoveOp.EditorY = Move.Position.Y;
		MoveOp.SizeX = Move.Size.X;
		MoveOp.SizeY = Move.Size.Y;
		MoveOp.CollapsePreview = Move.CollapsePreview;
		SecondSession.StagedOperations.Add(MoveOp);
	}

	TSharedPtr<FJsonObject> SecondResult;
	if (!TestTrue(TEXT("Second layout pass commits"), FVFXForgeMaterialEditCommitter::Commit(SecondSession, false, SecondResult)) || !SecondResult.IsValid())
	{
		return false;
	}

	const FSemanticGraphSnapshot Snapshot2 = CaptureSemanticSnapshot(*Fixture.Material);
	TestTrue(TEXT("Full graph snapshot (semantics, topology, coords, sizes, collapse) is idempotent"), Snapshot1 == Snapshot2);

	// Explicitly assert per-node coordinate, size, collapse, and pointer idempotency
	for (const auto& Pair : Snapshot1.Nodes)
	{
		const FSemanticNodeRecord* AfterNode = Snapshot2.Nodes.Find(Pair.Key);
		if (TestNotNull(TEXT("Node present in second snapshot"), AfterNode))
		{
			TestEqual(TEXT("Node pointer identical"), AfterNode->NodePtr, Pair.Value.NodePtr);
			TestEqual(TEXT("Coordinate X idempotent"), AfterNode->EditorX, Pair.Value.EditorX);
			TestEqual(TEXT("Coordinate Y idempotent"), AfterNode->EditorY, Pair.Value.EditorY);
			TestEqual(TEXT("Collapse state idempotent"), AfterNode->bCollapsed, Pair.Value.bCollapsed);
			TestTrue(TEXT("Scalar default preserved"), FMath::IsNearlyEqual(AfterNode->ScalarDefault, Pair.Value.ScalarDefault));
			TestTrue(TEXT("Constant value preserved"), FMath::IsNearlyEqual(AfterNode->ConstantValue, Pair.Value.ConstantValue));
		}
	}
	for (const auto& Pair : Snapshot1.Comments)
	{
		const FSemanticCommentRecord* AfterComment = Snapshot2.Comments.Find(Pair.Key);
		if (TestNotNull(TEXT("Comment present in second snapshot"), AfterComment))
		{
			TestEqual(TEXT("Comment X idempotent"), AfterComment->EditorX, Pair.Value.EditorX);
			TestEqual(TEXT("Comment Y idempotent"), AfterComment->EditorY, Pair.Value.EditorY);
			TestEqual(TEXT("Comment SizeX idempotent"), AfterComment->SizeX, Pair.Value.SizeX);
			TestEqual(TEXT("Comment SizeY idempotent"), AfterComment->SizeY, Pair.Value.SizeY);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateRootPlacementTest,
	"VFXForge.Material.LayoutGate.NonCleanupRootPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateRootPlacementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;
	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddExprAt(TEXT("Time"), TEXT("Time"), 2400, 100),
		ConnectOutput(TEXT("Time"), TEXT("EmissiveColor")),
	};
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Positive-X non-cleanup commit succeeds"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result))) return false;
	int32 MaxRight = 0;
	for (UMaterialExpression* Expr : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (Expr) MaxRight = FMath::Max(MaxRight, Expr->MaterialExpressionEditorX + FVFXForgeMaterialLayout::EstimateNodeSize(*Expr, true).X);
	}
	TestTrue(TEXT("Material root is right of all expressions with reserve"), Fixture.Material->EditorX >= MaxRight + 240);
	const TSharedPtr<FJsonObject> Gate = Result->GetObjectField(TEXT("layout_gate"));
	TestEqual(TEXT("Root placement receipt is accurate"), Gate->GetStringField(TEXT("root_output_placement")), TEXT("non-cleanup connected-output commits place Material root at >= MaxRight + 240"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLayoutGateBackwardWireRollbackTest,
	"VFXForge.Material.LayoutGate.NonCleanupBackwardWireRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLayoutGateBackwardWireRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLayoutGateFixture Fixture;
	FVFXForgeMaterialEditSession Initial = Fixture.MakeSession();
	Initial.StagedOperations = {
		AddExprAt(TEXT("Time"), TEXT("Time"), -800, 0),
		AddExprAt(TEXT("Sine"), TEXT("Sine"), -200, 0),
		WireExpr(TEXT("Time"), TEXT("Sine"), TEXT("Input")),
		ConnectOutput(TEXT("Sine"), TEXT("EmissiveColor")),
	};
	TSharedPtr<FJsonObject> InitialResult;
	if (!TestTrue(TEXT("Initial graph commits"), FVFXForgeMaterialEditCommitter::Commit(Initial, false, InitialResult))) return false;
	const TSharedPtr<FJsonObject>* AliasMap = nullptr;
	if (!TestTrue(TEXT("Initial aliases returned"), InitialResult->TryGetObjectField(TEXT("alias_to_node_handle"), AliasMap) && AliasMap && AliasMap->IsValid())) return false;
	FVFXForgeMaterialEditSession Layout = Fixture.MakeSession();
	FOp MoveTime; MoveTime.Type = EVFXForgeMaterialStagedOperationType::MoveExpression; MoveTime.TargetRef = (*AliasMap)->GetStringField(TEXT("alias:Time")); MoveTime.EditorX = 600; MoveTime.EditorY = 0;
	FOp MoveSine; MoveSine.Type = EVFXForgeMaterialStagedOperationType::MoveExpression; MoveSine.TargetRef = (*AliasMap)->GetStringField(TEXT("alias:Sine")); MoveSine.EditorX = -200; MoveSine.EditorY = 0;
	Layout.StagedOperations = { MoveTime, MoveSine };
	const FSemanticGraphSnapshot Before = CaptureSemanticSnapshot(*Fixture.Material);
	const bool bInitiallyDirty = Fixture.Package->IsDirty();
	TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("Backward-wire layout commit is blocked"), FVFXForgeMaterialEditCommitter::Commit(Layout, false, Result));
	TestTrue(TEXT("Failure result returned"), Result.IsValid());
	if (Result.IsValid()) TestEqual(TEXT("Error is LAYOUT_GATE_FAILED"), Result->GetStringField(TEXT("error_code")), TEXT("LAYOUT_GATE_FAILED"));
	TestTrue(TEXT("Graph rolled back exactly"), Before == CaptureSemanticSnapshot(*Fixture.Material));
	TestEqual(TEXT("Dirty flag rolled back"), Fixture.Package->IsDirty(), bInitiallyDirty);
	return true;
}

#endif
