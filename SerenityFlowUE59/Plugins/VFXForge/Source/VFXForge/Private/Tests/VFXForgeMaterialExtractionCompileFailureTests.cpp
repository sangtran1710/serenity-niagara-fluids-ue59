#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "Dom/JsonObject.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionCompileFailureTest,
    "VFXForge.Material.Extraction.CompileFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionCompileFailureTest::RunTest(const FString&)
{
    TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ExtractionCompileFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
    TStrongObjectPtr<UMaterial> Source(NewObject<UMaterial>(Package.Get(),TEXT("M_Probe")));
    Source->SetShadingModel(MSM_Unlit);
    auto* UV=NewObject<UMaterialExpressionTextureCoordinate>(Source.Get());
    UV->Material=Source.Get();UV->MaterialExpressionGuid=FGuid::NewGuid();UV->CoordinateIndex=9;
    Source->GetExpressionCollection().AddExpression(UV);
    Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression=UV;
    const FString Checkpoint=FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(*Source.Get());
    const bool Dirty=Package->IsDirty();
    FVFXForgeFunctionExtractionPlan Plan;FVFXForgeFunctionExtractionPreview Preview;FString Code,Message;
    const FString Destination=TEXT("/Game/ExtractionCompileFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT("/MF_InvalidCoordinates");
    const TArray<FGuid> Selection={UV->MaterialExpressionGuid};
    if(!TestTrue(TEXT("Plan structurally valid but shader-invalid native coordinates"),FVFXForgeMaterialFunctionExtraction::Analyze(*Source.Get(),Selection,FGuid(),Destination,Plan,Code,Message)))return false;
    if(!TestTrue(TEXT("Owned invalid shader candidate built"),FVFXForgeMaterialFunctionExtraction::BuildPreview(*Source.Get(),Plan,Preview,Code,Message)))return false;
    AddExpectedError(TEXT("Only 8 texture coordinate sets can be used by this feature level, currently using 10"),EAutomationExpectedErrorFlags::Contains,0);
    TestFalse(TEXT("Real native compiler error refuses candidate"),FVFXForgeMaterialFunctionExtraction::ValidatePreviewCompilation(*Source.Get(),Preview,Code,Message));
    TestEqual(TEXT("Native compile refusal code"),Code,FString(TEXT("EXTRACTION_COMPILE_FAILED")));
    TestTrue(TEXT("Actual native compile diagnostics retained"),!Preview.Report->GetArrayField(TEXT("compile_errors")).IsEmpty());
    TestFalse(TEXT("Failed compile cannot claim certification"),Preview.Report->GetBoolField(TEXT("compile_verified")));
    TestFalse(TEXT("Failed compile cannot approve"),FVFXForgeMaterialFunctionExtraction::ApprovePreview(*Source.Get(),Plan,Preview,Preview.CandidateFingerprint,Selection,TEXT("native-plan-fixture"),Code,Message));
    TestEqual(TEXT("Unverified candidate approval refusal"),Code,FString(TEXT("EXTRACTION_EVIDENCE_UNAVAILABLE")));
    TestEqual(TEXT("Compiler operates on copies not source values"),FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(*Source.Get()),Checkpoint);
    TestEqual(TEXT("Compile failure preserves source dirty state"),Package->IsDirty(),Dirty);
    return true;
}
#endif

