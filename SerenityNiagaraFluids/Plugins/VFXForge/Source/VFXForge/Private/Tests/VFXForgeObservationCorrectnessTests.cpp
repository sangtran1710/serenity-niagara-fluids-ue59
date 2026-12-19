#include "Misc/AutomationTest.h"
#include "VFXForgeArgumentValidation.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "NiagaraTypes.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeArgumentsTest, "VFXForge.Observation.Arguments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeArgumentsTest::RunTest(const FString& Parameters)
{
    FVFXForgeToolRegistry Registry; FVFXForgeNiagaraToolset Niagara; Niagara.RegisterTools(Registry);
    int32 GateCalls = 0;
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([&](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { ++GateCalls; return false; }));
    auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("label"), TEXT("NeverTouchActor")); Input->SetBoolField(TEXT("active"), false);
    TSharedPtr<FJsonObject> Result;
    TestFalse(TEXT("Wrong active field refuses before world/delegate"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("activate_system"), Input, Result));
    TestEqual(TEXT("Exact wrong path"), Result->GetStringField(TEXT("argument_path")), FString(TEXT("arguments.active")));
    TestEqual(TEXT("No gate or mutation invoked"), GateCalls, 0);
    Input->RemoveField(TEXT("active")); Input->SetBoolField(TEXT("activate"), false);
    TestFalse(TEXT("Valid shape reaches existing authorization"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("activate_system"), Input, Result));
    TestEqual(TEXT("Gate remains present"), GateCalls, 1);
    auto Source = MakeShared<FJsonObject>(); Source->SetStringField(TEXT("kind"), TEXT("dynamic_input")); Source->SetStringField(TEXT("script_path"), TEXT("/Niagara/Unused"));
    auto Child = MakeShared<FJsonObject>(); Child->SetStringField(TEXT("input_name"), TEXT("Curve"));
    auto ChildSource = MakeShared<FJsonObject>(); ChildSource->SetStringField(TEXT("kind"), TEXT("literal")); ChildSource->SetNumberField(TEXT("typo"), 2);
    Child->SetObjectField(TEXT("source"), ChildSource); Source->SetArrayField(TEXT("inputs"), { MakeShared<FJsonValueObject>(Child) });
    Input = MakeShared<FJsonObject>(); Input->SetObjectField(TEXT("source"), Source);
    TestFalse(TEXT("Nested typo refuses before source replacement"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_module_input_source"), Input, Result));
    TestEqual(TEXT("Nested path is explicit"), Result->GetStringField(TEXT("argument_path")), FString(TEXT("arguments.source.inputs[0].source.typo")));
    TestEqual(TEXT("Nested rejection did not reach authorization"), GateCalls, 1);
    auto Vector = MakeShared<FJsonObject>(); Vector->SetNumberField(TEXT("x"), 1); Vector->SetNumberField(TEXT("y"), 2); Vector->SetNumberField(TEXT("z"), 3); Vector->SetNumberField(TEXT("typo"), 4);
    TArray<uint8> Bytes; FString Reason;
    TestFalse(TEXT("Opaque numeric value rejects undeclared components after resolving type"), VFXForgeNiagaraValueCodec::EncodeValue(FNiagaraTypeDefinition::GetVec3Def(), MakeShared<FJsonValueObject>(Vector), Bytes, Reason));
    TestTrue(TEXT("No partial numeric write on rejection"), Bytes.IsEmpty());
    Vector->RemoveField(TEXT("typo"));
    TestTrue(TEXT("Canonical vector remains supported"), VFXForgeNiagaraValueCodec::EncodeValue(FNiagaraTypeDefinition::GetVec3Def(), MakeShared<FJsonValueObject>(Vector), Bytes, Reason));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeKnowledgeCoverageTest, "VFXForge.Observation.KnowledgeCoverage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeKnowledgeCoverageTest::RunTest(const FString& Parameters)
{
    FVFXForgeToolRegistry Registry; FVFXForgeKnowledgeGateway Knowledge;
    Knowledge.ConfigureRoots({ FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXForge/Docs")) }); Knowledge.RegisterTools(Registry);
    auto Search = MakeShared<FJsonObject>(); Search->SetStringField(TEXT("query"), TEXT("Niagara")); Search->SetNumberField(TEXT("max_results"), 8);
    TSharedPtr<FJsonObject> Result;
    if (!TestTrue(TEXT("Known docs search succeeds"), Registry.ExecuteTool(TEXT("Knowledge"), TEXT("search_playbook"), Search, Result))) return false;
    const auto& Matches = Result->GetArrayField(TEXT("results"));
    if (!TestTrue(TEXT("At least two local documents"), Matches.Num() >= 2)) return false;
    TArray<TSharedPtr<FJsonValue>> Ids;
    for (const auto& Match : Matches) Ids.Add(MakeShared<FJsonValueString>(Match->AsObject()->GetStringField(TEXT("source_id"))));
    Ids.Add(MakeShared<FJsonValueString>(TEXT("unknown-observation-source")));
    auto Input = MakeShared<FJsonObject>(); Input->SetArrayField(TEXT("source_ids"), Ids); Input->SetNumberField(TEXT("max_characters"), 1000);
    if (!TestTrue(TEXT("Bounded read succeeds with explicit coverage"), Registry.ExecuteTool(TEXT("Knowledge"), TEXT("read_playbook_context"), Input, Result))) return false;
    const auto& Status = Result->GetArrayField(TEXT("source_results")); TestEqual(TEXT("One receipt per requested source, including skipped"), Status.Num(), Ids.Num());
    int32 Returned = 0, Skipped = 0, Truncated = 0;
    for (const auto& Row : Status)
    {
        const auto Object = Row->AsObject(); const FString State = Object->GetStringField(TEXT("status"));
        if (State == TEXT("skipped")) { ++Skipped; TestFalse(TEXT("Skipped is not counted"), Object->GetBoolField(TEXT("counted_as_read"))); }
        else { ++Returned; TestTrue(TEXT("Returned excerpt is nonempty"), Object->GetNumberField(TEXT("returned_characters")) > 0); }
        if (State == TEXT("truncated")) ++Truncated;
    }
    TestTrue(TEXT("Exhausted/unavailable sources explicitly skipped"), Skipped > 0);
    TestTrue(TEXT("Returned source exists"), Returned > 0); TestTrue(TEXT("Budget truncation explicit"), Truncated > 0);
    TestTrue(TEXT("Returned characters bounded"), Result->GetNumberField(TEXT("characters_used")) <= 1000);
    return true;
}
#endif
