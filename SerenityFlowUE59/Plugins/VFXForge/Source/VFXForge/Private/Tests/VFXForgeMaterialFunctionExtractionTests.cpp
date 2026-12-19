#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionCustom.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeMaterialInspection.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionBoundaryTest,
    "VFXForge.Material.Extraction.BoundaryPreflight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeExtractionBoundaryTest::RunTest(const FString&)
{
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/ExtractionFixture_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UMaterial* M = NewObject<UMaterial>(Package, TEXT("M_Probe"), RF_Public | RF_Standalone);
    auto Add = [&](UClass* Class) -> UMaterialExpression*
    {
        UMaterialExpression* E = NewObject<UMaterialExpression>(M, Class);
        E->Material = M; E->MaterialExpressionGuid = FGuid::NewGuid();
        M->GetExpressionCollection().AddExpression(E); return E;
    };
    auto* Parameter = CastChecked<UMaterialExpressionScalarParameter>(Add(UMaterialExpressionScalarParameter::StaticClass()));
    Parameter->ParameterName = TEXT("Intensity"); Parameter->DefaultValue = 2.5f;
    auto* Color = CastChecked<UMaterialExpressionConstant3Vector>(Add(UMaterialExpressionConstant3Vector::StaticClass()));
    Color->Constant = FLinearColor(1.f, .5f, .2f);
    auto* Multiply = CastChecked<UMaterialExpressionMultiply>(Add(UMaterialExpressionMultiply::StaticClass()));
    Multiply->A.Expression = Parameter;
    Multiply->B.Expression = Color; Multiply->B.Mask = 1; Multiply->B.MaskR = 1;
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression = Multiply;
    const FString Destination = FString::Printf(TEXT("/Game/ExtractionFixture_%s/MF_Probe"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
    FVFXForgeFunctionExtractionPlan Plan; FString Code, Message;
    TArray<FGuid> Selection = { Multiply->MaterialExpressionGuid, Parameter->MaterialExpressionGuid };
    const FString Before = FVFXForgeMaterialInspection::BuildGraphFingerprint(*M);
    const bool DirtyBefore = Package->IsDirty();
    TestTrue(TEXT("Boundary analysis succeeds without copying/saving"), FVFXForgeMaterialFunctionExtraction::Analyze(*M, Selection, FGuid(), Destination, Plan, Code, Message));
    TestEqual(TEXT("Two crossing input wires"), Plan.Incoming.Num(), 2);
    TestEqual(TEXT("Material output included"), Plan.Outgoing.Num(), 1);
    TestEqual(TEXT("Parameter excluded from internal selection"), Plan.InternalNodes.Num(), 1);
    TestEqual(TEXT("Parameter ownership recorded"), Plan.SourceOwnedParameters.Num(), 1);
    const auto* Masked = Plan.Incoming.FindByPredicate([&](const FVFXForgeFunctionBoundary& B) { return B.SourceGuid == Color->MaterialExpressionGuid; });
    TestTrue(TEXT("Input mask preserved"), Masked && Masked->Mask == 1 && Masked->MaskR == 1);
    TestEqual(TEXT("Fingerprint unchanged"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*M), Before);
    TestEqual(TEXT("Dirty state unchanged"), Package->IsDirty(), DirtyBefore);
    auto Fail = [&](const TArray<FGuid>& Guids, const FGuid& Comment, const FString& Path, const TCHAR* Expected)
    {
        TestFalse(Expected, FVFXForgeMaterialFunctionExtraction::Analyze(*M, Guids, Comment, Path, Plan, Code, Message));
        TestEqual(TEXT("Specific refusal"), Code, FString(Expected));
        TestEqual(TEXT("No partial output plan"), Plan.InternalNodes.Num(), 0);
    };
    Fail({Multiply->MaterialExpressionGuid, Multiply->MaterialExpressionGuid}, FGuid(), Destination, TEXT("EXTRACTION_DUPLICATE_SELECTION"));
    Fail({FGuid::NewGuid()}, FGuid(), Destination, TEXT("EXTRACTION_NODE_NOT_FOUND"));
    Fail({}, FGuid(), Destination, TEXT("EXTRACTION_SELECTION_REQUIRED"));
    Fail(Selection, FGuid(), TEXT("/Engine/MF_Probe"), TEXT("EXTRACTION_INVALID_DESTINATION"));
    Fail(Selection, FGuid(), Package->GetName(), TEXT("EXTRACTION_DESTINATION_EXISTS"));
    Multiply->A.Expression = Multiply;
    Fail(Selection, FGuid(), Destination, TEXT("EXTRACTION_GRAPH_CYCLE"));
    Multiply->A.Expression = Parameter;
    const FGuid ColorGuid = Color->MaterialExpressionGuid;
    Color->MaterialExpressionGuid = Parameter->MaterialExpressionGuid;
    Fail(Selection, FGuid(), Destination, TEXT("EXTRACTION_AMBIGUOUS_IDENTITY"));
    Color->MaterialExpressionGuid = ColorGuid;
    auto* Custom = Add(UMaterialExpressionCustom::StaticClass());
    Fail({Custom->MaterialExpressionGuid}, FGuid(), Destination, TEXT("EXTRACTION_UNSUPPORTED_NODE"));
    M->GetExpressionCollection().RemoveExpression(Custom);
    auto* C = NewObject<UMaterialExpressionComment>(M);
    C->MaterialExpressionGuid = FGuid::NewGuid(); C->MaterialExpressionEditorX = 0; C->MaterialExpressionEditorY = 0; C->SizeX = 500; C->SizeY = 500;
    M->GetExpressionCollection().EditorComments.Add(C);
    Parameter->MaterialExpressionEditorX = -100;
    Color->MaterialExpressionEditorX = -100;
    Multiply->MaterialExpressionEditorX = 100;
    Multiply->MaterialExpressionEditorY = 100;
    TestTrue(TEXT("Comment selection resolves node GUIDs"), FVFXForgeMaterialFunctionExtraction::Analyze(*M, {}, C->MaterialExpressionGuid, Destination, Plan, Code, Message));
    TestEqual(TEXT("One actual node in comment"), Plan.SelectedNodes.Num(), 1);
    auto* Other = NewObject<UMaterialExpressionComment>(M);
    Other->MaterialExpressionGuid = FGuid::NewGuid(); Other->SizeX = 500; Other->SizeY = 500;
    M->GetExpressionCollection().EditorComments.Add(Other);
    Fail({}, C->MaterialExpressionGuid, Destination, TEXT("EXTRACTION_COMMENT_OVERLAP"));
    TestTrue(TEXT("Explicit GUID resolves comment ambiguity"), FVFXForgeMaterialFunctionExtraction::Analyze(*M, {Multiply->MaterialExpressionGuid}, FGuid(), Destination, Plan, Code, Message));
    Multiply->B.OutputIndex = 99;
    Fail(Selection, FGuid(), Destination, TEXT("EXTRACTION_INVALID_OUTPUT_INDEX"));
    Multiply->B.OutputIndex = 0;
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression = nullptr;
    Fail(Selection, FGuid(), Destination, TEXT("EXTRACTION_NO_BOUNDARY_OUTPUT"));
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression = Multiply;
    for (int32 I = M->GetExpressionCollection().Expressions.Num(); I <= FVFXForgeMaterialFunctionExtraction::MaxGraphNodes; ++I)
        Add(UMaterialExpressionConstant::StaticClass());
    Fail(Selection, FGuid(), Destination, TEXT("EXTRACTION_GRAPH_LIMIT"));
    Package->SetDirtyFlag(false);
    M->ClearFlags(RF_Public | RF_Standalone);
    return true;
}
#endif
