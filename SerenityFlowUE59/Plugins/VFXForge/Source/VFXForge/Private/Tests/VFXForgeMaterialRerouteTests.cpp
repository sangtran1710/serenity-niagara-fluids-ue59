#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionReroute.h"
#include "Materials/MaterialExpressionTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"

namespace
{
FVFXForgeMaterialStagedOperation AddNode(const TCHAR* Alias, const TCHAR* Type)
{
	FVFXForgeMaterialStagedOperation Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Op.NodeAlias = Alias; Op.ExpressionType = Type; Op.Properties = MakeShared<FJsonObject>();
	return Op;
}
FVFXForgeMaterialStagedOperation Link(const TCHAR* Source, const TCHAR* Target, const TCHAR* Pin)
{
	FVFXForgeMaterialStagedOperation Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Op.SourceRef = FString(TEXT("alias:")) + Source; Op.TargetRef = FString(TEXT("alias:")) + Target; Op.TargetInputName = Pin;
	return Op;
}
FVFXForgeMaterialStagedOperation Output(const TCHAR* Source)
{
	FVFXForgeMaterialStagedOperation Op;
	Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Op.SourceRef = FString(TEXT("alias:")) + Source; Op.MaterialInput = TEXT("EmissiveColor");
	return Op;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMaterialRerouteModelTest, "VFXForge.Material.Reroute.ModelAndPins", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeMaterialRerouteModelTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("Reroute is allowlisted"), FVFXForgeMaterialOperationModel::IsSupportedExpressionType(TEXT("Reroute")));
	TestEqual(TEXT("Reroute class resolves"), FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("Reroute")), UMaterialExpressionReroute::StaticClass());
	TestEqual(TEXT("Reroute has one output"), FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("Reroute")), 1);
	FString Error;
	TestTrue(TEXT("Reroute has no writable shader properties"), FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Reroute"), MakeShared<FJsonObject>(), Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMaterialRerouteCommitTest, "VFXForge.Material.Reroute.CommitRollbackAndCycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeMaterialRerouteCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UPackage* Package = CreatePackage(TEXT("/Game/VFXForge/Tests/M_RerouteProbe"));
	UMaterial* Material = NewObject<UMaterial>(Package, TEXT("M_RerouteProbe"), RF_Public | RF_Standalone | RF_Transactional);
	Material->SetShadingModel(MSM_Unlit); Material->BlendMode = BLEND_Additive; Material->PostEditChange();
	FVFXForgeMaterialEditSession Session; Session.TargetAssetPath = Material->GetPathName(); Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	Session.StagedOperations = { AddNode(TEXT("Clock"), TEXT("Time")), AddNode(TEXT("Knot"), TEXT("Reroute")), Link(TEXT("Clock"), TEXT("Knot"), TEXT("Input")), Output(TEXT("Knot")) };
	TSharedPtr<FJsonObject> Validation;
	TestTrue(TEXT("Reroute graph validates"), FVFXForgeMaterialEditValidator::Validate(Session, Validation));
	bool bValid = false; Validation->TryGetBoolField(TEXT("valid"), bValid); TestTrue(TEXT("Validation gate passes"), bValid);
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Reroute commits"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result));
	UMaterialExpressionReroute* Written = nullptr;
	for (UMaterialExpression* E : Material->GetExpressionCollection().Expressions) Written = Cast<UMaterialExpressionReroute>(E) ? Cast<UMaterialExpressionReroute>(E) : Written;
	TestNotNull(TEXT("Committed reroute remains in collection"), Written);
	TestTrue(TEXT("Reroute input remains connected"), Written && Written->Input.Expression && Written->Input.Expression->IsA<UMaterialExpressionTime>());

	FVFXForgeMaterialEditSession Bad; Bad.TargetAssetPath = Material->GetPathName(); Bad.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	Bad.StagedOperations = { AddNode(TEXT("Self"), TEXT("Reroute")), Link(TEXT("Self"), TEXT("Self"), TEXT("Input")), Output(TEXT("Self")) };
	TSharedPtr<FJsonObject> BadValidation;
	FVFXForgeMaterialEditValidator::Validate(Bad, BadValidation);
	bool bBadValid = true; BadValidation->TryGetBoolField(TEXT("valid"), bBadValid);
	TestFalse(TEXT("Self cycle is refused"), bBadValid);
	TSharedPtr<FJsonObject> BadResult; TestFalse(TEXT("Invalid graph does not commit"), FVFXForgeMaterialEditCommitter::Commit(Bad, false, BadResult));
	return true;
}
#endif
