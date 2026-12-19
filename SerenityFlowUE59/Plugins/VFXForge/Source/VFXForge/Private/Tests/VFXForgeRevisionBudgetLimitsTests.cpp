#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "Dom/JsonObject.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraGraph.h"
#include "Curves/CurveFloat.h"
#include "Materials/MaterialExpressionComment.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeRevisionLimitsTest, "VFXForge.Observation.RevisionLimits", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeRevisionLimitsTest::RunTest(const FString& Parameters)
{
    FString Revision; TSharedPtr<FJsonObject> Diagnostics;
    {
        TStrongObjectPtr<UCurveFloat> Root(NewObject<UCurveFloat>(GetTransientPackage()));
        for (int32 Index = 0; Index < 131073; ++Index) NewObject<UCurveFloat>(Root.Get());
        TestFalse(TEXT("Upgraded owned-object cap remains enforced"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Root.Get(), Revision, nullptr, &Diagnostics));
        TestEqual(TEXT("Named object limit"), Diagnostics->GetStringField(TEXT("limit_name")), FString(TEXT("pending_objects")));
        TestEqual(TEXT("Object cap matches upgraded 131072 ceiling"), Diagnostics->GetNumberField(TEXT("limit")), 131072.0);
        TestTrue(TEXT("Actual observed count supplied"), Diagnostics->GetNumberField(TEXT("observed")) > 131072);
    }
    {
        TStrongObjectPtr<UNiagaraGraph> Root(NewObject<UNiagaraGraph>(GetTransientPackage()));
        for (int32 Index = 0; Index < 16385; ++Index) NewObject<UNiagaraNodeFunctionCall>(Root.Get());
        TestFalse(TEXT("Upgraded unique-call cap remains enforced"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Root.Get(), Revision, nullptr, &Diagnostics));
        TestEqual(TEXT("Named call limit"), Diagnostics->GetStringField(TEXT("limit_name")), FString(TEXT("function_calls")));
        TestEqual(TEXT("Call cap matches upgraded 16384 ceiling"), Diagnostics->GetNumberField(TEXT("limit")), 16384.0);
    }
    {
        TStrongObjectPtr<UCurveFloat> Root(NewObject<UCurveFloat>(GetTransientPackage()));
        const FString Chunk = FString::ChrN(17 * 1024 * 1024, TCHAR('x'));
        UMaterialExpressionComment* LastComment = nullptr;
        for (int32 Index = 0; Index < 16; ++Index)
        {
            LastComment = NewObject<UMaterialExpressionComment>(Root.Get());
            LastComment->Text = Chunk;
        }
        TestFalse(TEXT("Upgraded byte cap remains enforced"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Root.Get(), Revision, nullptr, &Diagnostics));
        TestEqual(TEXT("Named byte limit"), Diagnostics->GetStringField(TEXT("limit_name")), FString(TEXT("serialized_bytes")));
        TestEqual(TEXT("Byte cap matches upgraded 256 MB ceiling"), Diagnostics->GetNumberField(TEXT("limit")), static_cast<double>(256LL * 1024 * 1024));
        TestFalse(TEXT("Last large object identified"), Diagnostics->GetStringField(TEXT("last_object_path")).IsEmpty());
    }
    return true;
}
#endif
