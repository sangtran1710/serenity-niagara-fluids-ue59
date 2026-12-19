#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionDivide.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeVisualProbeOperations.h"
#include "Dom/JsonObject.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionAdapterMatrixTest,
    "VFXForge.Material.Extraction.AdapterMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionAdapterMatrixTest::RunTest(const FString&)
{
    TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ExtractionAdapterSource_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
    TStrongObjectPtr<UMaterial> Source(NewObject<UMaterial>(Package.Get(),TEXT("M_Probe")));
    Source->SetShadingModel(MSM_Unlit);
    TArray<FGuid> Selection;
    auto Node=[&](UClass* Class,bool Selected=true) {
        auto* E=NewObject<UMaterialExpression>(Source.Get(),Class);
        E->Material=Source.Get();E->MaterialExpressionGuid=FGuid::NewGuid();
        Source->GetExpressionCollection().AddExpression(E);
        if(Selected)Selection.Add(E->MaterialExpressionGuid);
        return E;
    };
    auto* Parameter=CastChecked<UMaterialExpressionVectorParameter>(Node(UMaterialExpressionVectorParameter::StaticClass(),false));
    Parameter->ParameterName=TEXT("Tint");Parameter->DefaultValue=FLinearColor(.2f,.3f,.4f,.7f);
    auto* Scalar=CastChecked<UMaterialExpressionConstant>(Node(UMaterialExpressionConstant::StaticClass()));Scalar->R=.125f;
    auto* Pair=CastChecked<UMaterialExpressionConstant2Vector>(Node(UMaterialExpressionConstant2Vector::StaticClass()));Pair->R=.5f;Pair->G=.25f;
    auto* Triple=CastChecked<UMaterialExpressionConstant3Vector>(Node(UMaterialExpressionConstant3Vector::StaticClass()));Triple->Constant=FLinearColor(.01f,.02f,.03f);
    auto* Quad=CastChecked<UMaterialExpressionConstant4Vector>(Node(UMaterialExpressionConstant4Vector::StaticClass()));Quad->Constant=FLinearColor(.1f,.2f,.3f,.4f);
    auto* UV=CastChecked<UMaterialExpressionTextureCoordinate>(Node(UMaterialExpressionTextureCoordinate::StaticClass()));UV->CoordinateIndex=0;UV->UTiling=.3f;UV->VTiling=.4f;
    auto Mask=[&](UMaterialExpression* Input,bool RGB) {
        auto* M=CastChecked<UMaterialExpressionComponentMask>(Node(UMaterialExpressionComponentMask::StaticClass()));
        M->Input.Expression=Input;M->R=true;M->G=RGB;M->B=RGB;M->A=false;return M;
    };
    auto* TintRGB=Mask(Parameter,true);
    auto* QuadRGB=Mask(Quad,true);
    auto* ColorSum=CastChecked<UMaterialExpressionAdd>(Node(UMaterialExpressionAdd::StaticClass()));ColorSum->A.Expression=TintRGB;ColorSum->B.Expression=QuadRGB;
    auto* Difference=CastChecked<UMaterialExpressionSubtract>(Node(UMaterialExpressionSubtract::StaticClass()));Difference->A.Expression=ColorSum;Difference->B.Expression=Triple;
    auto* Product=CastChecked<UMaterialExpressionMultiply>(Node(UMaterialExpressionMultiply::StaticClass()));Product->A.Expression=Difference;Product->B.Expression=Scalar;
    auto* UVSum=CastChecked<UMaterialExpressionAdd>(Node(UMaterialExpressionAdd::StaticClass()));UVSum->A.Expression=UV;UVSum->B.Expression=Pair;
    auto* Denominator=Mask(UVSum,false);
    auto* Ratio=CastChecked<UMaterialExpressionDivide>(Node(UMaterialExpressionDivide::StaticClass()));Ratio->A.Expression=Product;Ratio->B.Expression=Denominator;
    auto* Green=CastChecked<UMaterialExpressionMultiply>(Node(UMaterialExpressionMultiply::StaticClass()));
    Green->A.Expression=Parameter;Green->A.OutputIndex=2;Green->A.Mask=1;Green->A.MaskG=1;
    Green->B.Expression=nullptr;Green->ConstB=.1f;
    auto* Result=CastChecked<UMaterialExpressionAdd>(Node(UMaterialExpressionAdd::StaticClass()));Result->A.Expression=Ratio;Result->B.Expression=Green;
    Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression=Result;
    FVFXForgeFunctionExtractionPlan Plan;FVFXForgeFunctionExtractionPreview Preview;FString Code,Message;
    const FString Destination=TEXT("/Game/ExtractionAdapterFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT("/MF_ColorResponse");
    if(!TestTrue(TEXT("Analyze every initial copy adapter"),FVFXForgeMaterialFunctionExtraction::Analyze(*Source.Get(),Selection,FGuid(),Destination,Plan,Code,Message)))return false;
    if(!TestTrue(TEXT("Build adapter matrix: ")+Code+TEXT(" ")+Message,FVFXForgeMaterialFunctionExtraction::BuildPreview(*Source.Get(),Plan,Preview,Code,Message)))return false;
    TestTrue(TEXT("Matrix compile and pixel equivalence"),FVFXForgeMaterialFunctionExtraction::ValidatePreviewAppearance(*Source.Get(),Preview,Code,Message));
    UMaterialExpressionVectorParameter* Retained=nullptr;
    for(UMaterialExpression* E:Preview.Material->GetExpressionCollection().Expressions)if(auto* P=Cast<UMaterialExpressionVectorParameter>(E))Retained=P;
    if(!TestNotNull(TEXT("Vector parameter stays in source"),Retained))return false;
    TestEqual(TEXT("Vector parameter name retained"),Retained->ParameterName,Parameter->ParameterName);
    TestTrue(TEXT("Vector parameter default retained"),Retained->DefaultValue==Parameter->DefaultValue);
    UMaterialExpressionMultiply* GreenCopy=nullptr;
    for(UMaterialExpression* E:Preview.Function->GetExpressionCollection().Expressions)if(E->MaterialExpressionGuid==Green->MaterialExpressionGuid)GreenCopy=Cast<UMaterialExpressionMultiply>(E);
    if(!TestNotNull(TEXT("Nonzero-output consumer copied"),GreenCopy))return false;
    TestEqual(TEXT("Consumer mask preserved"),GreenCopy->A.MaskG,1);
    TestEqual(TEXT("Disconnected multiply default preserved"),GreenCopy->ConstB,.1f);
    TStrongObjectPtr<UMaterialInstanceConstant> Before(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    TStrongObjectPtr<UMaterialInstanceConstant> After(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    Before->SetParentEditorOnly(Preview.BaselineMaterial.Get());After->SetParentEditorOnly(Preview.Material.Get());
    const FLinearColor Override(.6f,.2f,.1f,.9f);
    Before->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Tint")),Override);
    After->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Tint")),Override);
    Before->PostEditChange();After->PostEditChange();
    TSharedPtr<FJsonObject> Comparison;
    if(!TestTrue(TEXT("Vector override images measured"),FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(*Before.Get(),*After.Get(),Comparison)))return false;
    TestTrue(TEXT("Vector override and nonzero channel pixels match"),Comparison->GetBoolField(TEXT("equivalent")));
    return true;
}
#endif

