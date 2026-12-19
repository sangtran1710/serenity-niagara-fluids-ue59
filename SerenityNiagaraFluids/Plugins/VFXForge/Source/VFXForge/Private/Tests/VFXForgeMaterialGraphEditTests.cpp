/**
 * Editing existing Material graphs (delete, disconnect, set properties, move), the scalar math and
 * constant expressions, and the read-only shader statistics query.
 * Assets are created in memory, never saved, and discarded after each test.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionStep.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"

namespace
{
constexpr TCHAR DefaultTexturePath[] = TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture");

struct FGraphEditFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString ScratchFolder;

	FGraphEditFixture()
	{
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/GraphEditScratch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		Package = CreatePackage(*(ScratchFolder / TEXT("M_GraphEditProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(Package, TEXT("M_GraphEditProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			return;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FGraphEditFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Material)
		{
			Material->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	}

	bool IsValid() const { return Package && Material && !ObjectPath.IsEmpty(); }

	FVFXForgeMaterialEditSession MakeSession() const
	{
		FVFXForgeMaterialEditSession Session;
		Session.TargetAssetPath = ObjectPath;
		Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		return Session;
	}
};

using FOp = FVFXForgeMaterialStagedOperation;

FOp AddNode(const FString& Alias, const FString& Type, const TSharedPtr<FJsonObject>& Properties = nullptr)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Op.NodeAlias = Alias;
	Op.ExpressionType = Type;
	Op.Properties = Properties.IsValid() ? Properties : MakeShared<FJsonObject>();
	return Op;
}

FOp Connect(const FString& Source, const FString& Target, const FString& InputName)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Op.SourceRef = Source.Contains(TEXT(":")) ? Source : TEXT("alias:") + Source;
	Op.TargetRef = Target.Contains(TEXT(":")) ? Target : TEXT("alias:") + Target;
	Op.TargetInputName = InputName;
	return Op;
}

FOp ConnectOutput(const FString& Source)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Op.SourceRef = Source.Contains(TEXT(":")) ? Source : TEXT("alias:") + Source;
	Op.MaterialInput = TEXT("EmissiveColor");
	return Op;
}

FOp Delete(const FString& Ref)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::DeleteExpression;
	Op.TargetRef = Ref;
	return Op;
}

FOp Disconnect(const FString& Ref, const FString& InputName)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::DisconnectInput;
	Op.TargetRef = Ref;
	Op.TargetInputName = InputName;
	return Op;
}

FOp DisconnectOutput(const FString& MaterialInput)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::DisconnectInput;
	Op.MaterialInput = MaterialInput;
	return Op;
}

FOp SetProperties(const FString& Ref, const TSharedPtr<FJsonObject>& Properties)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::SetExpressionProperties;
	Op.TargetRef = Ref;
	Op.Properties = Properties;
	return Op;
}

FOp Move(const FString& Ref, const int32 X, const int32 Y, const int32 SizeX = 0, const int32 SizeY = 0)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
	Op.TargetRef = Ref;
	Op.EditorX = X;
	Op.EditorY = Y;
	Op.SizeX = SizeX;
	Op.SizeY = SizeY;
	return Op;
}

TSharedRef<FJsonObject> Props(const TArray<TPair<FString, double>>& Numbers)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	for (const TPair<FString, double>& Number : Numbers)
	{
		Object->SetNumberField(Number.Key, Number.Value);
	}
	return Object;
}

TSet<FString> IssueCodes(const TSharedPtr<FJsonObject>& Validation, const TCHAR* Field)
{
	TSet<FString> Codes;
	const TArray<TSharedPtr<FJsonValue>>* Issues = nullptr;
	if (Validation.IsValid() && Validation->TryGetArrayField(Field, Issues))
	{
		for (const TSharedPtr<FJsonValue>& Issue : *Issues)
		{
			Codes.Add(Issue->AsObject()->GetStringField(TEXT("code")));
		}
	}
	return Codes;
}

// Commits and returns alias -> handle, reporting the failure reason as a test error.
bool CommitSession(FAutomationTestBase& Test, const FVFXForgeMaterialEditSession& Session, TMap<FString, FString>& OutHandles, TSharedPtr<FJsonObject>* OutResult = nullptr)
{
	TSharedPtr<FJsonObject> Result;
	const bool bCommitted = FVFXForgeMaterialEditCommitter::Commit(Session, false, Result);
	if (OutResult)
	{
		*OutResult = Result;
	}
	if (!bCommitted)
	{
		FString Code, Message;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), Code);
			Result->TryGetStringField(TEXT("error_message"), Message);
		}
		Test.AddError(FString::Printf(TEXT("Commit failed: %s: %s"), *Code, *Message));
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Result->GetObjectField(TEXT("alias_to_node_handle"))->Values)
	{
		OutHandles.Add(Pair.Key.RightChop(6), Pair.Value->AsString());
	}
	return true;
}

template <typename TExpression>
TExpression* FindByHandle(UMaterial& Material, const FString& Handle)
{
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (Expression && Handle == FString::Printf(TEXT("material-expression:%s"), *Expression->MaterialExpressionGuid.ToString()))
		{
			return Cast<TExpression>(Expression);
		}
	}
	return nullptr;
}

FString AddTestComment(UMaterial& Material)
{
	UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(&Material);
	Comment->MaterialExpressionGuid = FGuid::NewGuid();
	Comment->Text = TEXT("Probe");
	Comment->SizeX = 200;
	Comment->SizeY = 100;
	Material.GetExpressionCollection().AddComment(Comment);
	return FString::Printf(TEXT("material-expression:%s"), *Comment->MaterialExpressionGuid.ToString());
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNewExpressionTypesTest,
	"VFXForge.Material.GraphEdit.NewExpressionTypesAndShaderStats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialNewExpressionTypesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	for (const FString& Type : { FString(TEXT("Floor")), FString(TEXT("Ceil")), FString(TEXT("Round")), FString(TEXT("Saturate")),
		FString(TEXT("Step")), FString(TEXT("SmoothStep")), FString(TEXT("Min")), FString(TEXT("Max")), FString(TEXT("Dot")),
		FString(TEXT("Cosine")), FString(TEXT("Constant")), FString(TEXT("Constant2Vector")), FString(TEXT("Constant3Vector")), FString(TEXT("Constant4Vector")) })
	{
		TestNotNull(Type + TEXT(" resolves to an engine class"), FVFXForgeMaterialOperationModel::ResolveExpressionClass(Type));
		TestTrue(Type + TEXT(" exposes an output"), FVFXForgeMaterialOperationModel::GetSemanticOutputCount(Type) > 0);
		TestEqual(Type + TEXT(" round-trips through its class"),
			FVFXForgeMaterialOperationModel::ResolveSemanticTypeForClass(FVFXForgeMaterialOperationModel::ResolveExpressionClass(Type)), Type);
	}
	TestTrue(TEXT("MaterialFunctionCall has no editable semantic type"),
		FVFXForgeMaterialOperationModel::ResolveSemanticTypeForClass(FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("RadialGradient"))).IsEmpty());

	FString Error;
	TSharedRef<FJsonObject> BadVector = MakeShared<FJsonObject>();
	BadVector->SetObjectField(TEXT("value"), Props({ { TEXT("r"), 1.0 }, { TEXT("b"), 1.0 } }));
	TestFalse(TEXT("Constant2Vector rejects a b component"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Constant2Vector"), BadVector, Error));
	TestTrue(TEXT("Multiply accepts inline constants"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Multiply"), Props({ { TEXT("const_b"), 5.0 } }), Error));
	TestFalse(TEXT("Cosine rejects a zero period"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Cosine"), Props({ { TEXT("period"), 0.0 } }), Error));
	TestTrue(TEXT("Partial parameter edit may omit parameter_name"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("ScalarParameter"), Props({ { TEXT("default_value"), 2.0 } }), Error, true));
	TestFalse(TEXT("Creating a parameter still needs parameter_name"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("ScalarParameter"), Props({ { TEXT("default_value"), 2.0 } }), Error));

	FGraphEditFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	TSharedRef<FJsonObject> Red = MakeShared<FJsonObject>();
	Red->SetObjectField(TEXT("value"), Props({ { TEXT("r"), 1.0 }, { TEXT("g"), 0.1 }, { TEXT("b"), 0.0 } }));
	TSharedRef<FJsonObject> Pair = MakeShared<FJsonObject>();
	Pair->SetObjectField(TEXT("value"), Props({ { TEXT("r"), 0.25 }, { TEXT("g"), 0.75 } }));
	TSharedRef<FJsonObject> Four = MakeShared<FJsonObject>();
	Four->SetObjectField(TEXT("value"), Props({ { TEXT("r"), 1.0 }, { TEXT("g"), 1.0 }, { TEXT("b"), 1.0 }, { TEXT("a"), 1.0 } }));

	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddNode(TEXT("Clock"), TEXT("Time")),
		AddNode(TEXT("Rate"), TEXT("Multiply"), Props({ { TEXT("const_b"), 5.0 } })),
		AddNode(TEXT("Tick"), TEXT("Floor")),
		AddNode(TEXT("Half"), TEXT("Constant"), Props({ { TEXT("value"), 0.5 } })),
		AddNode(TEXT("Gate"), TEXT("Step"), Props({ { TEXT("const_x"), 0.25 } })),
		AddNode(TEXT("Ease"), TEXT("SmoothStep"), Props({ { TEXT("const_min"), 0.1 }, { TEXT("const_max"), 0.9 } })),
		AddNode(TEXT("Wave"), TEXT("Cosine"), Props({ { TEXT("period"), 2.0 } })),
		AddNode(TEXT("Clamp01"), TEXT("Saturate")),
		AddNode(TEXT("Lower"), TEXT("Min")),
		AddNode(TEXT("Upper"), TEXT("Max"), Props({ { TEXT("const_b"), 0.05 } })),
		AddNode(TEXT("Up"), TEXT("Ceil")),
		AddNode(TEXT("Near"), TEXT("Round")),
		AddNode(TEXT("Tint"), TEXT("Constant3Vector"), Red),
		AddNode(TEXT("Uv"), TEXT("Constant2Vector"), Pair),
		AddNode(TEXT("White"), TEXT("Constant4Vector"), Four),
		AddNode(TEXT("Luma"), TEXT("Dot")),
		AddNode(TEXT("Final"), TEXT("Multiply")),
		Connect(TEXT("Clock"), TEXT("Rate"), TEXT("A")),
		Connect(TEXT("Rate"), TEXT("Tick"), TEXT("Input")),
		Connect(TEXT("Tick"), TEXT("Gate"), TEXT("X")),
		Connect(TEXT("Half"), TEXT("Gate"), TEXT("Y")),
		Connect(TEXT("Gate"), TEXT("Ease"), TEXT("Value")),
		Connect(TEXT("Clock"), TEXT("Wave"), TEXT("Input")),
		Connect(TEXT("Wave"), TEXT("Clamp01"), TEXT("Input")),
		Connect(TEXT("Clamp01"), TEXT("Lower"), TEXT("A")),
		Connect(TEXT("Ease"), TEXT("Lower"), TEXT("B")),
		Connect(TEXT("Lower"), TEXT("Upper"), TEXT("A")),
		Connect(TEXT("Clock"), TEXT("Up"), TEXT("Input")),
		Connect(TEXT("Up"), TEXT("Near"), TEXT("Input")),
		Connect(TEXT("Tint"), TEXT("Luma"), TEXT("A")),
		Connect(TEXT("Tint"), TEXT("Luma"), TEXT("B")),
		Connect(TEXT("Upper"), TEXT("Final"), TEXT("A")),
		Connect(TEXT("Tint"), TEXT("Final"), TEXT("B")),
		ConnectOutput(TEXT("Final")),
	};
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Session, Validation);
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("Graph with the new expression types validates"), bValid))
	{
		return false;
	}
	TMap<FString, FString> Handles;
	if (!CommitSession(*this, Session, Handles))
	{
		return false;
	}
	UMaterialExpressionMultiply* Rate = FindByHandle<UMaterialExpressionMultiply>(*Fixture.Material, Handles.FindRef(TEXT("Rate")));
	UMaterialExpressionStep* Gate = FindByHandle<UMaterialExpressionStep>(*Fixture.Material, Handles.FindRef(TEXT("Gate")));
	if (TestNotNull(TEXT("Multiply exists"), Rate)) TestEqual(TEXT("Multiply const_b persisted"), Rate->ConstB, 5.0f);
	if (TestNotNull(TEXT("Step exists"), Gate)) TestEqual(TEXT("Step const_x persisted"), Gate->ConstX, 0.25f);

	TSharedPtr<FJsonObject> Stats;
	if (TestTrue(TEXT("Shader stats succeed"), FVFXForgeMaterialInspection::GetShaderStats(Fixture.ObjectPath, Stats)))
	{
		TestTrue(TEXT("Pixel shader instructions reported"), Stats->GetNumberField(TEXT("pixel_shader_instructions")) > 0);
		TestEqual(TEXT("No compile errors"), Stats->GetArrayField(TEXT("compile_errors")).Num(), 0);
		TestEqual(TEXT("Blend mode reported"), Stats->GetStringField(TEXT("blend_mode")), FString(TEXT("BLEND_Additive")));
	}
	TSharedPtr<FJsonObject> Missing;
	TestFalse(TEXT("Shader stats refuse a missing asset"), FVFXForgeMaterialInspection::GetShaderStats(TEXT("/Game/VFXForge/DoesNotExist"), Missing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialEditExistingGraphTest,
	"VFXForge.Material.GraphEdit.EditExistingGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialEditExistingGraphTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FGraphEditFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	FVFXForgeMaterialEditSession Base = Fixture.MakeSession();
	Base.StagedOperations = {
		AddNode(TEXT("Clock"), TEXT("Time")),
		AddNode(TEXT("Rate"), TEXT("Multiply"), Props({ { TEXT("const_b"), 2.0 } })),
		AddNode(TEXT("Wave"), TEXT("Sine")),
		AddNode(TEXT("Leftover"), TEXT("Frac")),
		AddNode(TEXT("Three"), TEXT("Constant"), Props({ { TEXT("value"), 3.0 } })),
		Connect(TEXT("Clock"), TEXT("Rate"), TEXT("A")),
		Connect(TEXT("Rate"), TEXT("Wave"), TEXT("Input")),
		ConnectOutput(TEXT("Wave")),
	};
	TMap<FString, FString> H;
	if (!CommitSession(*this, Base, H))
	{
		return false;
	}
	const FString CommentHandle = AddTestComment(*Fixture.Material);

	FVFXForgeMaterialEditSession Edit = Fixture.MakeSession();
	Edit.StagedOperations = {
		SetProperties(H[TEXT("Rate")], Props({ { TEXT("const_b"), 7.0 } })),
		Disconnect(H[TEXT("Rate")], TEXT("A")),
		Move(H[TEXT("Wave")], 500, 250),
		Move(CommentHandle, -40, -60, 640, 320),
		Delete(H[TEXT("Leftover")]),
		Connect(H[TEXT("Three")], H[TEXT("Wave")], TEXT("Input")),
		AddNode(TEXT("Later"), TEXT("Floor")),
		Move(TEXT("alias:Later"), 900, 900),
	};
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Edit, Validation);
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("Edit session validates"), bValid))
	{
		AddError(FString::Join(IssueCodes(Validation, TEXT("errors")).Array(), TEXT(", ")));
		return false;
	}
	TestTrue(TEXT("Replacing a live wire is reported"), IssueCodes(Validation, TEXT("warnings")).Contains(TEXT("REPLACES_EXISTING_CONNECTION")));

	TMap<FString, FString> EditHandles;
	TSharedPtr<FJsonObject> Result;
	if (!CommitSession(*this, Edit, EditHandles, &Result))
	{
		return false;
	}
	TestEqual(TEXT("Exactly one node deleted"), static_cast<int32>(Result->GetNumberField(TEXT("deleted_count"))), 1);
	const TSharedPtr<FJsonObject> ContentGate = Result->GetObjectField(TEXT("layout_gate"));
	TestTrue(TEXT("Content edit applies mandatory layout"), ContentGate->GetBoolField(TEXT("applied")));
	TestEqual(TEXT("Content edit has no estimated node overlaps"),
		static_cast<int32>(ContentGate->GetObjectField(TEXT("after_audit"))->GetNumberField(TEXT("overlapping_node_pairs"))), 0);

	// Exact caller placement belongs to a separate overlap-free layout-only session.
	FVFXForgeMaterialEditSession ExplicitLayout = Fixture.MakeSession();
	ExplicitLayout.StagedOperations = {
		Move(H[TEXT("Wave")], 10000, 5000),
		Move(EditHandles.FindRef(TEXT("Later")), 12000, 5000),
		Move(CommentHandle, -40, -60, 640, 320),
	};
	TMap<FString, FString> LayoutHandles;
	TSharedPtr<FJsonObject> LayoutResult;
	if (!CommitSession(*this, ExplicitLayout, LayoutHandles, &LayoutResult)) return false;
	TestFalse(TEXT("Explicit layout is preserved"), LayoutResult->GetObjectField(TEXT("layout_gate"))->GetBoolField(TEXT("applied")));

	UMaterialExpressionMultiply* Rate = FindByHandle<UMaterialExpressionMultiply>(*Fixture.Material, H[TEXT("Rate")]);
	UMaterialExpressionSine* Wave = FindByHandle<UMaterialExpressionSine>(*Fixture.Material, H[TEXT("Wave")]);
	if (!TestNotNull(TEXT("Multiply kept"), Rate) || !TestNotNull(TEXT("Sine kept"), Wave))
	{
		return false;
	}
	TestEqual(TEXT("Existing constant edited"), Rate->ConstB, 7.0f);
	TestTrue(TEXT("Existing pin disconnected"), Rate->A.Expression == nullptr);
	TestEqual(TEXT("Existing node moved X"), Wave->MaterialExpressionEditorX, 10000);
	TestEqual(TEXT("Existing node moved Y"), Wave->MaterialExpressionEditorY, 5000);
	TestTrue(TEXT("Connect replaced the old wire"),
		Wave->Input.Expression == FindByHandle<UMaterialExpression>(*Fixture.Material, H[TEXT("Three")]));
	TestNull(TEXT("Deleted node is gone"), FindByHandle<UMaterialExpressionFrac>(*Fixture.Material, H[TEXT("Leftover")]));
	UMaterialExpression* Later = FindByHandle<UMaterialExpression>(*Fixture.Material, EditHandles.FindRef(TEXT("Later")));
	if (TestNotNull(TEXT("Staged node created"), Later))
	{
		TestEqual(TEXT("Created node takes its explicit move"), Later->MaterialExpressionEditorX, 12000);
	}
	UMaterialExpressionComment* Comment = Fixture.Material->GetExpressionCollection().EditorComments.Num() > 0
		? Fixture.Material->GetExpressionCollection().EditorComments[0].Get() : nullptr;
	if (TestNotNull(TEXT("Comment kept"), Comment))
	{
		TestEqual(TEXT("Comment moved"), Comment->MaterialExpressionEditorX, -40);
		TestEqual(TEXT("Comment resized"), Comment->SizeX, 640);
	}

	// Deleting the comment in a later session.
	FVFXForgeMaterialEditSession DropComment = Fixture.MakeSession();
	DropComment.StagedOperations = { Delete(CommentHandle) };
	TMap<FString, FString> Unused;
	if (CommitSession(*this, DropComment, Unused))
	{
		TestEqual(TEXT("Comment deleted"), Fixture.Material->GetExpressionCollection().EditorComments.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialGraphEditGuardsTest,
	"VFXForge.Material.GraphEdit.ValidationAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialGraphEditGuardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FGraphEditFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	TSharedRef<FJsonObject> Texture = MakeShared<FJsonObject>();
	Texture->SetStringField(TEXT("texture_path"), DefaultTexturePath);
	TSharedRef<FJsonObject> Declaration = MakeShared<FJsonObject>();
	Declaration->SetStringField(TEXT("name"), TEXT("Tex"));
	TSharedRef<FJsonObject> Usage = MakeShared<FJsonObject>();
	Usage->SetStringField(TEXT("declaration_name"), TEXT("Tex"));
	FVFXForgeMaterialEditSession Base = Fixture.MakeSession();
	Base.StagedOperations = {
		AddNode(TEXT("Sample"), TEXT("TextureSample"), Texture),
		AddNode(TEXT("TexDecl"), TEXT("NamedRerouteDeclaration"), Declaration),
		AddNode(TEXT("TexUse"), TEXT("NamedRerouteUsage"), Usage),
		AddNode(TEXT("Leftover"), TEXT("Frac")),
		Connect(TEXT("Sample"), TEXT("TexDecl"), TEXT("Input")),
		ConnectOutput(TEXT("TexUse")),
	};
	TMap<FString, FString> H;
	if (!CommitSession(*this, Base, H))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Bad = Fixture.MakeSession();
	Bad.StagedOperations = {
		AddNode(TEXT("Fresh"), TEXT("Frac")),
		Delete(TEXT("alias:Fresh")),
		Delete(H[TEXT("TexDecl")]),
		Delete(H[TEXT("Leftover")]),
		Connect(H[TEXT("Leftover")], TEXT("Fresh"), TEXT("Input")),
		SetProperties(H[TEXT("TexUse")], Props({})),
		Move(H[TEXT("Sample")], 0, 0, 100, 100),
		Disconnect(H[TEXT("Sample")], TEXT("NoSuchPin")),
	};
	TSharedPtr<FJsonObject> BadValidation;
	FVFXForgeMaterialEditValidator::Validate(Bad, BadValidation);
	const TSet<FString> Errors = IssueCodes(BadValidation, TEXT("errors"));
	TestTrue(TEXT("Staged alias cannot be deleted"), Errors.Contains(TEXT("INVALID_DELETE_TARGET")));
	TestTrue(TEXT("Declaration with live usages cannot be deleted"), Errors.Contains(TEXT("NAMED_REROUTE_HAS_USAGES")));
	TestTrue(TEXT("Deleted node cannot be wired"), Errors.Contains(TEXT("TARGET_DELETED")));
	TestTrue(TEXT("Usage cannot be edited in place"), Errors.Contains(TEXT("INVALID_EXPRESSION_PROPERTIES")));
	TestTrue(TEXT("Only comments resize"), Errors.Contains(TEXT("INVALID_MOVE_SIZE")));
	TestTrue(TEXT("Unknown pin refused"), Errors.Contains(TEXT("INVALID_TARGET_INPUT")));
	bool bFoundNativePinHint = false;
	for (const auto& Value : BadValidation->GetArrayField(TEXT("errors")))
	{
		const auto Issue = Value->AsObject();
		if (Issue->GetStringField(TEXT("code")) != TEXT("INVALID_TARGET_INPUT")) continue;
		bFoundNativePinHint = true;
		TestEqual(TEXT("Existing pin hints suggest material inspection"), Issue->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("inspect_material")));
		TestEqual(TEXT("Native hint identifies exact target"), Issue->GetObjectField(TEXT("object_context"))->GetStringField(TEXT("reference")), H[TEXT("Sample")]);
		const auto& Candidates = Issue->GetArrayField(TEXT("valid_candidates"));
		TestTrue(TEXT("Native pin hints bounded and nonempty"), Candidates.Num() > 0 && Candidates.Num() <= 10);
		for (const auto& Candidate : Candidates)
			TestEqual(TEXT("Native candidate keeps target handle"), Candidate->AsObject()->GetStringField(TEXT("reference")), H[TEXT("Sample")]);
	}
	TestTrue(TEXT("Native pin hint present"), bFoundNativePinHint);

	// Twelve native function-input records verify the hard ten-candidate limit.
	// This malformed-call fixture is inspected only: no compile, commit or save.
	{
		FGraphEditFixture HintFixture;
		if (!TestTrue(TEXT("Hint fixture created"), HintFixture.IsValid())) return false;
		auto* Call = NewObject<UMaterialExpressionMaterialFunctionCall>(HintFixture.Material);
		Call->Material = HintFixture.Material;
		Call->UpdateMaterialExpressionGuid(true, false);
		HintFixture.Material->GetExpressionCollection().AddExpression(Call);
		for (int32 Index = 11; Index >= 0; --Index)
		{
			FFunctionExpressionInput Input;
			Input.ExpressionInputId = FGuid::NewGuid();
			Input.Input.InputName = FName(*FString::Printf(TEXT("Probe_%02d"), Index));
			Call->FunctionInputs.Add(Input);
		}
		const FString Handle = FString::Printf(TEXT("material-expression:%s"), *Call->MaterialExpressionGuid.ToString());
		auto Session = HintFixture.MakeSession();
		Session.Id = TEXT("bounded-native-pin-hints");
		Session.StagedOperations = { Disconnect(Handle, TEXT("NotAPin")) };
		const FString Before = FVFXForgeMaterialInspection::BuildGraphFingerprint(*HintFixture.Material);
		const bool bDirty = HintFixture.Package->IsDirty();
		TSharedPtr<FJsonObject> Report;
		FVFXForgeMaterialEditValidator::Validate(Session, Report, false);
		const auto Issues = Report->GetArrayField(TEXT("errors"));
		bool bFound = false;
		for (const auto& Value : Issues)
		{
			const auto Issue = Value->AsObject();
			if (Issue->GetStringField(TEXT("code")) != TEXT("INVALID_TARGET_INPUT")) continue;
			bFound = true;
			const auto& Candidates = Issue->GetArrayField(TEXT("valid_candidates"));
			TestEqual(TEXT("Twelve native pins return exactly ten hints"), Candidates.Num(), 10);
			for (int32 Index = 0; Index < Candidates.Num(); ++Index)
			{
				const auto Row = Candidates[Index]->AsObject();
				TestEqual(TEXT("Hints sorted independently of declaration order"), Row->GetStringField(TEXT("input_name")), FString::Printf(TEXT("Probe_%02d"), Index));
				TestEqual(TEXT("Hint retains exact native handle"), Row->GetStringField(TEXT("reference")), Handle);
			}
		}
		TestTrue(TEXT("Bounded native pin issue found"), bFound);
		TSharedPtr<FJsonObject> Again;
		FVFXForgeMaterialEditValidator::Validate(Session, Again, false);
		TestEqual(TEXT("Repeated validation has stable issues"), Report->GetArrayField(TEXT("errors")).Num(), Again->GetArrayField(TEXT("errors")).Num());
		TestEqual(TEXT("Hint validation preserves graph fingerprint"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*HintFixture.Material), Before);
		TestEqual(TEXT("Hint validation preserves dirty state"), HintFixture.Package->IsDirty(), bDirty);
	}


	FVFXForgeMaterialEditSession Orphan = Fixture.MakeSession();
	Orphan.StagedOperations = { DisconnectOutput(TEXT("EmissiveColor")) };
	TSharedPtr<FJsonObject> OrphanValidation;
	FVFXForgeMaterialEditValidator::Validate(Orphan, OrphanValidation);
	TestTrue(TEXT("Unwiring the only output is refused"), IssueCodes(OrphanValidation, TEXT("errors")).Contains(TEXT("NO_MATERIAL_OUTPUT_CONNECTED")));

	// A failure late in the commit must restore deletes, moves and property edits made before it.
	UMaterialExpressionTextureSample* Sample = FindByHandle<UMaterialExpressionTextureSample>(*Fixture.Material, H[TEXT("Sample")]);
	if (!TestNotNull(TEXT("TextureSample exists"), Sample))
	{
		return false;
	}
	const int32 OriginalX = Sample->MaterialExpressionEditorX;
	const EMaterialSamplerType OriginalSampler = Sample->SamplerType;
	const int32 OriginalCount = Fixture.Material->GetExpressionCollection().Expressions.Num();
	const FString Baseline = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	TSharedRef<FJsonObject> WrongSampler = MakeShared<FJsonObject>();
	WrongSampler->SetStringField(TEXT("sampler_type"), TEXT("Normal"));
	FVFXForgeMaterialEditSession Doomed = Fixture.MakeSession();
	Doomed.StagedOperations = {
		Delete(H[TEXT("Leftover")]),
		Move(H[TEXT("Sample")], OriginalX + 777, 0),
		SetProperties(H[TEXT("Sample")], WrongSampler),
	};
	TSharedPtr<FJsonObject> DoomedResult;
	TestFalse(TEXT("Sampler mismatch fails the commit"), FVFXForgeMaterialEditCommitter::Commit(Doomed, false, DoomedResult));
	TestEqual(TEXT("Failure is an apply failure"), DoomedResult->GetStringField(TEXT("error_code")), FString(TEXT("COMMIT_APPLY_FAILED")));
	TestEqual(TEXT("Deleted node restored"), Fixture.Material->GetExpressionCollection().Expressions.Num(), OriginalCount);
	TestNotNull(TEXT("Deleted node is findable again"), FindByHandle<UMaterialExpressionFrac>(*Fixture.Material, H[TEXT("Leftover")]));
	TestEqual(TEXT("Move rolled back"), Sample->MaterialExpressionEditorX, OriginalX);
	TestEqual(TEXT("Sampler type rolled back"), static_cast<int32>(Sample->SamplerType), static_cast<int32>(OriginalSampler));
	TestEqual(TEXT("Graph fingerprint unchanged"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material), Baseline);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialOutputInlineConstantTest,
	"VFXForge.Material.GraphEdit.ConnectClearsOutputInlineConstant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialOutputInlineConstantTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FGraphEditFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	// Opening a Material in the editor can leave an unwired output pin with its inline constant on;
	// the compiler then ignores anything later wired into that pin.
	Fixture.Material->BlendMode = BLEND_Masked;
	Fixture.Material->GetEditorOnlyData()->OpacityMask.UseConstant = 1;
	Fixture.Material->GetEditorOnlyData()->OpacityMask.Constant = 1.0f;
	Fixture.Material->PostEditChange();

	FOp MaskOutput = ConnectOutput(TEXT("Mask"));
	MaskOutput.MaterialInput = TEXT("OpacityMask");
	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = { AddNode(TEXT("Mask"), TEXT("Constant"), Props({ { TEXT("value"), 0.2 } })), MaskOutput };
	TMap<FString, FString> H;
	if (!CommitSession(*this, Session, H))
	{
		return false;
	}
	TestEqual(TEXT("Wiring the pin switches its inline constant off"), Fixture.Material->GetEditorOnlyData()->OpacityMask.UseConstant, 0u);

	TSharedPtr<FJsonObject> Inspection;
	FVFXForgeMaterialInspection::Inspect(Fixture.ObjectPath, 50, Inspection);
	bool bFlagged = false;
	for (const TSharedPtr<FJsonValue>& Value : Inspection->GetArrayField(TEXT("material_output_connections")))
	{
		bFlagged |= Value->AsObject()->HasField(TEXT("ignored_inline_constant_set"));
	}
	TestFalse(TEXT("Inspection no longer reports an ignored wire"), bFlagged);

	Fixture.Material->GetEditorOnlyData()->OpacityMask.UseConstant = 1;
	FVFXForgeMaterialInspection::Inspect(Fixture.ObjectPath, 50, Inspection);
	bFlagged = false;
	for (const TSharedPtr<FJsonValue>& Value : Inspection->GetArrayField(TEXT("material_output_connections")))
	{
		bFlagged |= Value->AsObject()->HasField(TEXT("ignored_inline_constant_set"));
	}
	TestTrue(TEXT("Inspection reports a wire the inline constant overrides"), bFlagged);
	return true;
}

namespace
{
FOp SetMaterialSettings(const TSharedRef<FJsonObject>& Properties)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::SetMaterialProperties;
	Op.Properties = Properties;
	return Op;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialSettingsTest,
	"VFXForge.Material.GraphEdit.SetMaterialProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialSettingsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString ShapeError;
	TestFalse(TEXT("At least one setting is required"), FVFXForgeMaterialOperationModel::ValidateMaterialProperties(MakeShared<FJsonObject>(), ShapeError));
	TSharedRef<FJsonObject> BadBlend = MakeShared<FJsonObject>();
	BadBlend->SetStringField(TEXT("blend_mode"), TEXT("Glowy"));
	TestFalse(TEXT("Unknown blend mode is rejected"), FVFXForgeMaterialOperationModel::ValidateMaterialProperties(BadBlend, ShapeError));
	TestFalse(TEXT("Clip value outside [0, 1] is rejected"), FVFXForgeMaterialOperationModel::ValidateMaterialProperties(Props({ { TEXT("opacity_mask_clip_value"), 2.0 } }), ShapeError));

	FGraphEditFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	// Additive fixture with coverage wired into Opacity.
	FOp CoverageToOpacity = ConnectOutput(TEXT("Coverage"));
	CoverageToOpacity.MaterialInput = TEXT("Opacity");
	FVFXForgeMaterialEditSession Base = Fixture.MakeSession();
	Base.StagedOperations = {
		AddNode(TEXT("Glow"), TEXT("Constant"), Props({ { TEXT("value"), 1.0 } })),
		AddNode(TEXT("Coverage"), TEXT("Constant"), Props({ { TEXT("value"), 0.5 } })),
		ConnectOutput(TEXT("Glow")),
		CoverageToOpacity,
	};
	TMap<FString, FString> H;
	if (!CommitSession(*this, Base, H))
	{
		return false;
	}
	UMaterialExpression* Coverage = FindByHandle<UMaterialExpression>(*Fixture.Material, H[TEXT("Coverage")]);

	// Without the pin move, Masked would read an unwired OpacityMask and ignore the Opacity wire.
	TSharedRef<FJsonObject> MaskedNoMove = MakeShared<FJsonObject>();
	MaskedNoMove->SetStringField(TEXT("blend_mode"), TEXT("Masked"));
	MaskedNoMove->SetBoolField(TEXT("move_opacity_pin"), false);
	FVFXForgeMaterialEditSession NoMove = Fixture.MakeSession();
	NoMove.StagedOperations = { SetMaterialSettings(MaskedNoMove) };
	TSharedPtr<FJsonObject> NoMoveValidation;
	FVFXForgeMaterialEditValidator::Validate(NoMove, NoMoveValidation);
	const TSet<FString> NoMoveWarnings = IssueCodes(NoMoveValidation, TEXT("warnings"));
	TestTrue(TEXT("Masked without OpacityMask is warned"), NoMoveWarnings.Contains(TEXT("MASKED_WITHOUT_OPACITY_MASK")));
	TestTrue(TEXT("The ignored Opacity wire is warned"), NoMoveWarnings.Contains(TEXT("COVERAGE_PIN_IGNORED")));

	// An inline constant the Material Editor left on OpacityMask must not survive the switch.
	Fixture.Material->GetEditorOnlyData()->OpacityMask.UseConstant = 1;
	TSharedRef<FJsonObject> Masked = MakeShared<FJsonObject>();
	Masked->SetStringField(TEXT("blend_mode"), TEXT("Masked"));
	Masked->SetBoolField(TEXT("two_sided"), true);
	Masked->SetNumberField(TEXT("opacity_mask_clip_value"), 0.4);
	FVFXForgeMaterialEditSession ToMasked = Fixture.MakeSession();
	ToMasked.StagedOperations = { SetMaterialSettings(Masked) };
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(ToMasked, Validation);
	TestTrue(TEXT("Switch to Masked validates"), Validation->GetBoolField(TEXT("valid")));
	TestFalse(TEXT("No coverage warning once the pin moves"), IssueCodes(Validation, TEXT("warnings")).Contains(TEXT("MASKED_WITHOUT_OPACITY_MASK")));
	const TSharedPtr<FJsonObject>* Predicted = nullptr;
	if (TestTrue(TEXT("Validation predicts the settings"), Validation->TryGetObjectField(TEXT("material_settings_after"), Predicted) && Predicted))
	{
		TestEqual(TEXT("Predicted pin move"), (*Predicted)->GetStringField(TEXT("coverage_pin_moved")), FString(TEXT("Opacity->OpacityMask")));
	}
	TSharedPtr<FJsonObject> CommitResult;
	TMap<FString, FString> Unused;
	if (!CommitSession(*this, ToMasked, Unused, &CommitResult))
	{
		return false;
	}
	UMaterialEditorOnlyData* Pins = Fixture.Material->GetEditorOnlyData();
	TestEqual(TEXT("Blend mode is Masked"), static_cast<int32>(Fixture.Material->BlendMode), static_cast<int32>(BLEND_Masked));
	TestTrue(TEXT("Two-sided applied"), Fixture.Material->TwoSided != 0);
	TestEqual(TEXT("Clip value applied"), Fixture.Material->OpacityMaskClipValue, 0.4f);
	TestTrue(TEXT("Coverage moved to OpacityMask"), Pins->OpacityMask.Expression == Coverage && Pins->Opacity.Expression == nullptr);
	TestEqual(TEXT("OpacityMask inline constant cleared"), Pins->OpacityMask.UseConstant, 0u);
	TestEqual(TEXT("Commit reports the move"), CommitResult->GetObjectField(TEXT("material_settings"))->GetStringField(TEXT("coverage_pin_moved")), FString(TEXT("Opacity->OpacityMask")));

	// And back to the translucent family.
	TSharedRef<FJsonObject> Translucent = MakeShared<FJsonObject>();
	Translucent->SetStringField(TEXT("blend_mode"), TEXT("Translucent"));
	FVFXForgeMaterialEditSession ToTranslucent = Fixture.MakeSession();
	ToTranslucent.StagedOperations = { SetMaterialSettings(Translucent) };
	if (!CommitSession(*this, ToTranslucent, Unused))
	{
		return false;
	}
	TestTrue(TEXT("Coverage moved back to Opacity"), Pins->Opacity.Expression == Coverage && Pins->OpacityMask.Expression == nullptr);
	return true;
}
#endif
