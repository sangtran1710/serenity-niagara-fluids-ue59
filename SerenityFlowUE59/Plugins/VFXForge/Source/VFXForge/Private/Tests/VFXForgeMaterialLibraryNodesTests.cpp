/**
 * Material Function calls, library expressions (VectorNoise, Fmod...), comment boxes, parameter groups,
 * and the material plan gate (path normalisation, animation already in the graph).
 * Assets are created in memory, never saved, and discarded after each test.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorNoise.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialPlanStore.h"

namespace
{
constexpr TCHAR SineRemappedPath[] = TEXT("/Engine/Functions/Engine_MaterialFunctions02/Utility/Sine_Remapped.Sine_Remapped");

struct FLibraryFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString PackagePath;

	FLibraryFixture()
	{
		PackagePath = FString::Printf(TEXT("/Game/VFXForge/Tests/LibraryScratch_%s/M_LibraryProbe"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(Package, TEXT("M_LibraryProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			return;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FLibraryFixture()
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

FOp Connect(const FString& Source, const FString& Target, const FString& InputName, const int32 OutputIndex = 0)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Op.SourceRef = TEXT("alias:") + Source;
	Op.TargetRef = TEXT("alias:") + Target;
	Op.TargetInputName = InputName;
	Op.OutputIndex = OutputIndex;
	return Op;
}

FOp ConnectOutput(const FString& Source)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Op.SourceRef = TEXT("alias:") + Source;
	Op.MaterialInput = TEXT("EmissiveColor");
	return Op;
}

FOp AddComment(const FString& Alias, const FString& Text)
{
	FOp Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;
	Op.NodeAlias = Alias;
	Op.EditorX = -400;
	Op.EditorY = -200;
	Op.SizeX = 800;
	Op.SizeY = 400;
	Op.Properties = MakeShared<FJsonObject>();
	Op.Properties->SetStringField(TEXT("text"), Text);
	TSharedRef<FJsonObject> Color = MakeShared<FJsonObject>();
	Color->SetNumberField(TEXT("r"), 0.8); Color->SetNumberField(TEXT("g"), 0.1); Color->SetNumberField(TEXT("b"), 0.1);
	Op.Properties->SetObjectField(TEXT("color"), Color);
	return Op;
}

TSharedRef<FJsonObject> Props(const TArray<TPair<FString, FString>>& Strings, const TArray<TPair<FString, double>>& Numbers = {})
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& S : Strings) Object->SetStringField(S.Key, S.Value);
	for (const TPair<FString, double>& N : Numbers) Object->SetNumberField(N.Key, N.Value);
	return Object;
}

TSet<FString> IssueCodes(const TSharedPtr<FJsonObject>& Validation)
{
	TSet<FString> Codes;
	const TArray<TSharedPtr<FJsonValue>>* Issues = nullptr;
	if (Validation.IsValid() && Validation->TryGetArrayField(TEXT("errors"), Issues))
	{
		for (const TSharedPtr<FJsonValue>& Issue : *Issues) Codes.Add(Issue->AsObject()->GetStringField(TEXT("code")));
	}
	return Codes;
}

template <typename T>
T* FindFirst(UMaterial& Material)
{
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (T* Match = Cast<T>(Expression)) return Match;
	}
	return nullptr;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLibraryCommitTest,
	"VFXForge.Material.LibraryNodes.FunctionCallsCommentsAndGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLibraryCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMaterialFunctionInterface* SineRemapped = nullptr;
	FString Error;
	if (!TestTrue(TEXT("Engine library function resolves"), FVFXForgeMaterialOperationModel::ResolveMaterialFunction(SineRemappedPath, SineRemapped, Error)))
	{
		AddError(Error);
		return false;
	}
	TArray<FString> Inputs, Outputs;
	TestTrue(TEXT("Function pins read"), FVFXForgeMaterialOperationModel::GetFunctionPins(*SineRemapped, Inputs, Outputs));
	if (!TestTrue(TEXT("Sine_Remapped has an input"), Inputs.Num() > 0 && !Inputs[0].IsEmpty()))
	{
		return false;
	}
	TestFalse(TEXT("Paths outside the libraries are refused"), FVFXForgeMaterialOperationModel::IsAllowedFunctionPath(TEXT("/Script/Engine.Foo")));
	TestFalse(TEXT("Time period must be positive"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Time"), Props({}, { { TEXT("period"), 0.0 } }), Error));
	TestFalse(TEXT("Unknown noise function refused"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("VectorNoise"), Props({ { TEXT("noise_function"), TEXT("Wobbly") } }), Error));

	FLibraryFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddNode(TEXT("Clock"), TEXT("Time"), Props({}, { { TEXT("period"), 600.0 } })),
		AddNode(TEXT("Wave"), TEXT("MaterialFunctionCall"), Props({ { TEXT("function_path"), SineRemappedPath } })),
		AddNode(TEXT("Cell"), TEXT("VectorNoise"), Props({ { TEXT("noise_function"), TEXT("Cellnoise") } })),
		AddNode(TEXT("Wrap"), TEXT("Fmod")),
		AddNode(TEXT("Three"), TEXT("Constant"), Props({}, { { TEXT("value"), 3.0 } })),
		AddNode(TEXT("Gain"), TEXT("ScalarParameter"), Props({ { TEXT("parameter_name"), TEXT("Gain") }, { TEXT("group"), TEXT("01 Look") } }, { { TEXT("sort_priority"), 5.0 } })),
		AddNode(TEXT("Mix"), TEXT("Multiply")),
		AddNode(TEXT("Out"), TEXT("Multiply")),
		Connect(TEXT("Clock"), TEXT("Wave"), Inputs[0]),
		Connect(TEXT("Clock"), TEXT("Wrap"), TEXT("A")),
		Connect(TEXT("Three"), TEXT("Wrap"), TEXT("B")),
		Connect(TEXT("Wrap"), TEXT("Cell"), TEXT("Position")),
		Connect(TEXT("Wave"), TEXT("Mix"), TEXT("A"), Outputs.Num() - 1),
		Connect(TEXT("Cell"), TEXT("Mix"), TEXT("B")),
		Connect(TEXT("Mix"), TEXT("Out"), TEXT("A")),
		Connect(TEXT("Gain"), TEXT("Out"), TEXT("B")),
		ConnectOutput(TEXT("Out")),
		AddComment(TEXT("Section"), TEXT("[1] Library probe")),
	};
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Session, Validation);
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("Library graph validates"), bValid))
	{
		AddError(FString::Join(IssueCodes(Validation).Array(), TEXT(", ")));
		return false;
	}
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Library graph commits and compiles"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)))
	{
		FString Code, Message;
		Result->TryGetStringField(TEXT("error_code"), Code);
		Result->TryGetStringField(TEXT("error_message"), Message);
		AddError(Code + TEXT(": ") + Message);
		return false;
	}
	UMaterialExpressionMaterialFunctionCall* Call = FindFirst<UMaterialExpressionMaterialFunctionCall>(*Fixture.Material);
	if (TestNotNull(TEXT("Function call created"), Call)) TestTrue(TEXT("Function bound"), Call->MaterialFunction == SineRemapped);
	UMaterialExpressionVectorNoise* Cell = FindFirst<UMaterialExpressionVectorNoise>(*Fixture.Material);
	if (TestNotNull(TEXT("VectorNoise created"), Cell)) TestEqual(TEXT("Cellnoise selected"), static_cast<int32>(Cell->NoiseFunction), static_cast<int32>(VNF_CellnoiseALU));
	UMaterialExpressionTime* Clock = FindFirst<UMaterialExpressionTime>(*Fixture.Material);
	if (TestNotNull(TEXT("Time created"), Clock))
	{
		TestTrue(TEXT("Time period enabled"), Clock->bOverride_Period != 0);
		TestEqual(TEXT("Time period value"), Clock->Period, 600.0f);
	}
	UMaterialExpressionScalarParameter* Gain = FindFirst<UMaterialExpressionScalarParameter>(*Fixture.Material);
	if (TestNotNull(TEXT("Parameter created"), Gain))
	{
		TestEqual(TEXT("Parameter group"), Gain->Group, FName(TEXT("01 Look")));
		TestEqual(TEXT("Parameter sort priority"), Gain->SortPriority, 5);
	}
	const TArray<TObjectPtr<UMaterialExpressionComment>>& Comments = Fixture.Material->GetExpressionCollection().EditorComments;
	if (TestEqual(TEXT("One comment created"), Comments.Num(), 1))
	{
		TestEqual(TEXT("Comment text"), Comments[0]->Text, FString(TEXT("[1] Library probe")));
		TestTrue(TEXT("Automatic layout gives the semantic comment positive bounds"), Comments[0]->SizeX > 0 && Comments[0]->SizeY > 0);
		const TSharedPtr<FJsonObject> Gate = Result->GetObjectField(TEXT("layout_gate"));
		TestTrue(TEXT("Content edit arranges semantic groups"), Gate->GetBoolField(TEXT("applied")));
		TestEqual(TEXT("Arranged graph has no estimated comment overlap"),
			static_cast<int32>(Gate->GetObjectField(TEXT("after_audit"))->GetNumberField(TEXT("overlapping_comment_pairs"))), 0);
	}
	TestTrue(TEXT("Comment alias reported"), Result->GetObjectField(TEXT("alias_to_node_handle"))->HasField(TEXT("alias:Section")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialLibraryGuardsTest,
	"VFXForge.Material.LibraryNodes.ValidationAndPlanGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialLibraryGuardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FLibraryFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}
	FVFXForgeMaterialEditSession Bad = Fixture.MakeSession();
	Bad.StagedOperations = {
		AddNode(TEXT("Clock"), TEXT("Time")),
		AddNode(TEXT("Missing"), TEXT("MaterialFunctionCall"), Props({ { TEXT("function_path"), TEXT("/Game/VFXForge/NoSuchFunction.NoSuchFunction") } })),
		AddNode(TEXT("Wave"), TEXT("MaterialFunctionCall"), Props({ { TEXT("function_path"), SineRemappedPath } })),
		Connect(TEXT("Clock"), TEXT("Wave"), TEXT("NoSuchPin")),
		Connect(TEXT("Wave"), TEXT("Clock"), TEXT("Input"), 99),
		ConnectOutput(TEXT("Clock")),
	};
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Bad, Validation);
	const TSet<FString> Errors = IssueCodes(Validation);
	TestTrue(TEXT("Missing function reported"), Errors.Contains(TEXT("FUNCTION_NOT_FOUND")));
	TestTrue(TEXT("Unknown function pin reported"), Errors.Contains(TEXT("INVALID_TARGET_INPUT")));
	TestTrue(TEXT("Out-of-range function output reported"), Errors.Contains(TEXT("INVALID_OUTPUT_INDEX")));

	// Commit a Time source, then a follow-up session with no Time of its own under an animated plan
	// whose target is the package path (not the object path).
	FVFXForgeMaterialEditSession Base = Fixture.MakeSession();
	Base.StagedOperations = { AddNode(TEXT("Clock"), TEXT("Time")), ConnectOutput(TEXT("Clock")) };
	TSharedPtr<FJsonObject> BaseResult;
	if (!TestTrue(TEXT("Base graph commits"), FVFXForgeMaterialEditCommitter::Commit(Base, false, BaseResult)))
	{
		return false;
	}
	FVFXForgeMaterialPlanStore Plans;
	TSharedRef<FJsonObject> PlanInput = MakeShared<FJsonObject>();
	PlanInput->SetStringField(TEXT("target_asset_path"), Fixture.PackagePath);
	PlanInput->SetStringField(TEXT("recipe"), TEXT("GenericMaterial"));
	PlanInput->SetStringField(TEXT("visual_class"), TEXT("probe"));
	PlanInput->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
	PlanInput->SetStringField(TEXT("uv_space"), TEXT("standard_uv"));
	PlanInput->SetStringField(TEXT("topology"), TEXT("flat"));
	PlanInput->SetStringField(TEXT("motion_model"), TEXT("static"));
	PlanInput->SetStringField(TEXT("blend_mode"), TEXT("additive"));
	PlanInput->SetBoolField(TEXT("requires_animation"), true);
	PlanInput->SetNumberField(TEXT("instruction_budget"), 32);
	TSharedPtr<FJsonObject> Created;
	if (!TestTrue(TEXT("Plan created"), Plans.CreatePlan(PlanInput, Created)))
	{
		return false;
	}
	const FString PlanId = Created->GetStringField(TEXT("plan_id"));
	TSharedRef<FJsonObject> Approve = MakeShared<FJsonObject>();
	Approve->SetStringField(TEXT("plan_id"), PlanId);
	TSharedPtr<FJsonObject> Approved;
	TestTrue(TEXT("Plan approved"), Plans.ApprovePlan(Approve, Approved));

	FVFXForgeMaterialEditSession FollowUp = Fixture.MakeSession();
	FollowUp.StagedOperations = { AddNode(TEXT("Half"), TEXT("Constant"), Props({}, { { TEXT("value"), 0.5 } })) };
	TSharedPtr<FJsonObject> Gate;
	const bool bAccepted = Plans.ValidateCommit(PlanId, FollowUp, Gate);
	FString GateCode;
	if (Gate.IsValid()) Gate->TryGetStringField(TEXT("error_code"), GateCode);
	TestTrue(TEXT("Package-path plan accepts the object-path session and the committed Time source (") + GateCode + TEXT(")"), bAccepted);
	return true;
}
#endif
