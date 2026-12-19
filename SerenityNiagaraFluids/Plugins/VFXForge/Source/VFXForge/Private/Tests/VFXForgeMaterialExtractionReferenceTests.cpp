#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMaterialFunctionExtraction.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionReferencePreflightTest,
    "VFXForge.Material.Extraction.FunctionReferencePreflight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionReferencePreflightTest::RunTest(const FString&)
{
    TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ExtractionReferenceFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
    TStrongObjectPtr<UMaterial> Source(NewObject<UMaterial>(Package.Get(),TEXT("M_Probe")));
    auto* Color=NewObject<UMaterialExpressionConstant3Vector>(Source.Get());Color->Material=Source.Get();Color->MaterialExpressionGuid=FGuid::NewGuid();
    Source->GetExpressionCollection().AddExpression(Color);Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression=Color;
    TStrongObjectPtr<UMaterialFunction> Function(NewObject<UMaterialFunction>(GetTransientPackage()));
    auto* Value=NewObject<UMaterialExpressionConstant3Vector>(Function.Get());Value->Function=Function.Get();Value->MaterialExpressionGuid=FGuid::NewGuid();
    Function->GetExpressionCollection().AddExpression(Value);
    auto AddCall=[&]() {
        auto* Call=NewObject<UMaterialExpressionMaterialFunctionCall>(Source.Get());Call->Material=Source.Get();
        Call->MaterialExpressionGuid=FGuid::NewGuid();Call->MaterialFunction=Function.Get();
        Source->GetExpressionCollection().AddExpression(Call);return Call;
    };
    AddCall();auto* Second=AddCall();
    const FString Destination=TEXT("/Game/ExtractionReferenceFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT("/MF_Color");
    const TArray<FGuid> Selection={Color->MaterialExpressionGuid};
    FVFXForgeFunctionExtractionPlan Plan;FString Code,Message;
    auto Analyze=[&](){return FVFXForgeMaterialFunctionExtraction::Analyze(*Source.Get(),Selection,FGuid(),Destination,Plan,Code,Message);};
    TestTrue(TEXT("Repeated function references are deduplicated not rejected"),Analyze());
    auto* Self=NewObject<UMaterialExpressionMaterialFunctionCall>(Function.Get());Self->Function=Function.Get();
    Self->MaterialExpressionGuid=FGuid::NewGuid();Self->MaterialFunction=Function.Get();Function->GetExpressionCollection().AddExpression(Self);
    TestFalse(TEXT("Hidden self-reference refuses before native recursion"),Analyze());
    TestEqual(TEXT("Function-reference cycle code"),Code,FString(TEXT("EXTRACTION_FUNCTION_REFERENCE_CYCLE")));
    Function->GetExpressionCollection().RemoveExpression(Self);Self->MaterialFunction=nullptr;
    TestTrue(TEXT("Source is analyzable again after removing fixture cycle"),Analyze());
    Second->MaterialFunction=nullptr;
    TestFalse(TEXT("Unresolved function target refuses even when disconnected"),Analyze());
    TestEqual(TEXT("Unresolved reference reason"),Code,FString(TEXT("EXTRACTION_FUNCTION_REFERENCE_UNSUPPORTED")));
    Second->MaterialFunction=Function.Get();
    auto* Custom=NewObject<UMaterialExpressionCustom>(Function.Get());Custom->Function=Function.Get();Custom->MaterialExpressionGuid=FGuid::NewGuid();
    Function->GetExpressionCollection().AddExpression(Custom);
    TestFalse(TEXT("Custom HLSL in a dependency never reaches compilation"),Analyze());
    TestEqual(TEXT("Custom dependency refusal"),Code,FString(TEXT("EXTRACTION_CUSTOM_HLSL_UNSUPPORTED")));
    Function->GetExpressionCollection().RemoveExpression(Custom);
    auto* LocalCycle=NewObject<UMaterialExpressionMultiply>(Function.Get());LocalCycle->Function=Function.Get();LocalCycle->MaterialExpressionGuid=FGuid::NewGuid();LocalCycle->A.Expression=LocalCycle;
    Function->GetExpressionCollection().AddExpression(LocalCycle);
    TestFalse(TEXT("A disconnected function expression cycle refuses before type queries"),Analyze());
    TestEqual(TEXT("Dependency expression cycle reason"),Code,FString(TEXT("EXTRACTION_FUNCTION_GRAPH_CYCLE")));
    Function->GetExpressionCollection().RemoveExpression(LocalCycle);LocalCycle->A.Expression=nullptr;
    auto* DataProperty=FindFProperty<FObjectPropertyBase>(Function->GetClass(),TEXT("EditorOnlyData"));
    if(!TestNotNull(TEXT("Native editor-data property available"),DataProperty))return false;
    TStrongObjectPtr<UObject> SavedData(DataProperty->GetObjectPropertyValue_InContainer(Function.Get()));
    DataProperty->SetObjectPropertyValue_InContainer(Function.Get(),nullptr);
    const bool InvalidDataAccepted=Analyze();
    DataProperty->SetObjectPropertyValue_InContainer(Function.Get(),SavedData.Get());
    TestFalse(TEXT("Missing editor data refuses without a checked native cast"),InvalidDataAccepted);
    TestEqual(TEXT("Invalid editor-data reason"),Code,FString(TEXT("EXTRACTION_FUNCTION_EDITOR_DATA_INVALID")));
    TStrongObjectPtr<UMaterialFunction> Other(NewObject<UMaterialFunction>(GetTransientPackage()));
    auto* Cross=NewObject<UMaterialExpressionMaterialFunctionCall>(Other.Get());Cross->Function=Other.Get();Cross->MaterialExpressionGuid=FGuid::NewGuid();Cross->MaterialFunction=Function.Get();
    Other->GetExpressionCollection().AddExpression(Cross);
    Self->MaterialFunction=Other.Get();Function->GetExpressionCollection().AddExpression(Self);
    TestFalse(TEXT("Cross-function cycle refuses before native traversal"),Analyze());
    TestEqual(TEXT("Cross-reference cycle code"),Code,FString(TEXT("EXTRACTION_FUNCTION_REFERENCE_CYCLE")));
    Function->GetExpressionCollection().RemoveExpression(Self);Self->MaterialFunction=nullptr;Cross->MaterialFunction=nullptr;
    for(int32 I=0;I<512;++I)
    {
        auto* Extra=NewObject<UMaterialExpressionConstant3Vector>(Function.Get());Extra->Function=Function.Get();Extra->MaterialExpressionGuid=FGuid::NewGuid();
        Function->GetExpressionCollection().AddExpression(Extra);
    }
    TestFalse(TEXT("Source plus dependency budget refuses without increasing cap"),Analyze());
    TestEqual(TEXT("Aggregate function budget code"),Code,FString(TEXT("EXTRACTION_FUNCTION_GRAPH_LIMIT")));
    TestTrue(TEXT("No partial plan emitted"),Plan.InternalNodes.IsEmpty());
    return true;
}
#endif

