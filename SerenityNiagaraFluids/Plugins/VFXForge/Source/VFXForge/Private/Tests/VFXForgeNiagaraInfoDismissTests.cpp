#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeToolRegistry.h"

namespace
{
const TCHAR* ProbePath = TEXT("/Game/ForgeTests/ReviewedInfoDismiss/NS_Probe.NS_Probe");
bool SaveProbe(UNiagaraSystem* System)
{
    FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
    return UPackage::SavePackage(System->GetOutermost(), System,
        *FPackageName::LongPackageNameToFilename(System->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
TSharedPtr<FJsonObject> ReviewIdentity(const TSharedPtr<FJsonObject>& Row)
{
    auto Copy = MakeShared<FJsonObject>();
    for (const TCHAR* Key : {TEXT("emitter_handle_id"), TEXT("module_guid"), TEXT("issue_id"), TEXT("short_text"), TEXT("long_text")})
        Copy->SetStringField(Key, Row->GetStringField(Key));
    return Copy;
}
bool ReadProbe(TSharedPtr<FJsonObject>& Out)
{
    auto Query = MakeShared<FJsonObject>(); Query->SetStringField(TEXT("asset_path"), ProbePath);
    return VFXForgeNiagaraStackIssues::Read(Query, Out);
}
TSharedPtr<FJsonObject> Request(const TSharedPtr<FJsonObject>& Report, const TArray<TSharedPtr<FJsonObject>>& Rows, bool Save)
{
    auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), ProbePath);
    Input->SetStringField(TEXT("expected_source_revision"), Report->GetStringField(TEXT("source_revision")));
    Input->SetBoolField(TEXT("save_asset"), Save);
    TArray<TSharedPtr<FJsonValue>> Reviews;
    for (const auto& Row : Rows) Reviews.Add(MakeShared<FJsonValueObject>(ReviewIdentity(Row)));
    Input->SetArrayField(TEXT("reviewed_issues"), Reviews); return Input;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeInfoDismissTest, "VFXForge.Niagara.ReviewedInfoDismiss.Native", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeInfoDismissTest::RunTest(const FString& Parameters)
{
    if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Isolated marked lab required")); return false; }
    // This fixture is intentionally persisted for the separate Reload test.
    // A later Native run must start from a fresh package rather than attempt to
    // save a newly constructed object over an existing, only partly loaded file.
    const FString ProbeFile = FPaths::ProjectContentDir() / TEXT("ForgeTests/ReviewedInfoDismiss/NS_Probe.uasset");
    if (IFileManager::Get().FileExists(*ProbeFile) && !IFileManager::Get().Delete(*ProbeFile))
    { AddError(TEXT("Could not reset the isolated persisted probe.")); return false; }
    auto* System = NewObject<UNiagaraSystem>(CreatePackage(TEXT("/Game/ForgeTests/ReviewedInfoDismiss/NS_Probe")), TEXT("NS_Probe"), RF_Public | RF_Standalone);
    auto* Parent = NewObject<UNiagaraEmitter>(GetTransientPackage(), NAME_None, RF_NoFlags);
    UNiagaraSystemFactoryNew::InitializeSystem(System, true); UNiagaraEmitterFactoryNew::InitializeEmitter(Parent, true);
    Parent->bIsInheritable = false; // Embedded copies must not save references to a transient parent.
    auto* Data = Parent->GetEmitterData(Parent->GetExposedVersion().VersionGuid);
    UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph;
    auto* Script = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Forces/Drag.Drag"));
    if (!TestNotNull(TEXT("Native Drag module"), Script)) return false;
    auto* Node = FNiagaraStackGraphUtilities::AddScriptModuleToStack(Script,
        *Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid()), INDEX_NONE, FString());
    if (!TestNotNull(TEXT("Native module node"), Node)) return false;
    const auto Versions = Script->GetAllAvailableVersions();
    if (!TestTrue(TEXT("Native version history available"), Versions.Num() >= 2)) return false;
    Node->PreviousScriptVersion = Versions[0].VersionGuid;
    Node->SelectedScriptVersion = Versions.Last().VersionGuid;
    Node->PythonUpgradeScriptWarnings = TEXT("Owned fixture warning must remain visible");
    FVFXForgeToolRegistry Registry; VFXForgeNiagaraStackIssues::Register(Registry);
    auto NoGate = MakeShared<FJsonObject>(); TSharedPtr<FJsonObject> GateReceipt;
    TestFalse(TEXT("Registered mutation refuses missing Knowledge analysis"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("dismiss_reviewed_niagara_info"), NoGate, GateReceipt));
    TestTrue(TEXT("New tool appears in registry manifest"), Registry.DescribeToolset(TEXT("Niagara"))->GetArrayField(TEXT("tools")).Num() == 2);
    for (int32 Index = 0; Index < 2; ++Index)
    {
        const FGuid Id = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Parent, Parent->GetExposedVersion().VersionGuid, false);
        auto* Handle = System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Item) { return Item.GetId() == Id; });
        if (!Handle) return false;
        Handle->SetName(FName(*FString::Printf(TEXT("Probe%d"), Index)), *System);
    }
    // Establish a genuine missing required module, not a transient-copy identity error.
    auto* SystemGraph = CastChecked<UNiagaraScriptSource>(System->GetSystemUpdateScript()->GetLatestSource())->NodeGraph.Get();
    for (UEdGraphNode* Item : SystemGraph->Nodes) if (auto* Call = Cast<UNiagaraNodeFunctionCall>(Item))
    { Call->FunctionScript = nullptr; Call->FunctionScriptAssetObjectPath = NAME_None; }
    if (!TestTrue(TEXT("Save clean baseline"), SaveProbe(System))) return false;
    TSharedPtr<FJsonObject> Report, Receipt;
    if (!TestTrue(TEXT("Read native stack"), ReadProbe(Report))) return false;
    bool RequiredModuleFound = false;
    for (const auto& Value : Report->GetArrayField(TEXT("issues")))
    {
        const auto Row = Value->AsObject();
        if (Row->GetStringField(TEXT("category")) == TEXT("template_validation"))
        {
            RequiredModuleFound = true;
            TestEqual(TEXT("Missing required module stage is SystemUpdate"), Row->GetStringField(TEXT("stage")), FString(TEXT("SystemUpdate")));
            TestEqual(TEXT("Required template is lint warning"), Row->GetStringField(TEXT("severity")), FString(TEXT("warning")));
            TestEqual(TEXT("Native template severity is preserved"), Row->GetStringField(TEXT("native_severity")), FString(TEXT("error")));
            TestFalse(TEXT("Template is not compiler diagnostic"), Row->GetBoolField(TEXT("is_compile_diagnostic")));
        }
    }
    TestTrue(TEXT("A genuine missing template remains reported"), RequiredModuleFound);
    TArray<TSharedPtr<FJsonObject>> Notes;
    TSharedPtr<FJsonObject> Warning, Error;
    for (const auto& Value : Report->GetArrayField(TEXT("issues")))
    {
        const auto Row = Value->AsObject(); const auto Severity = Row->GetStringField(TEXT("severity"));
        if (Row->GetStringField(TEXT("short_text")) == TEXT("Version upgrade note")) Notes.Add(Row);
        if (Severity == TEXT("warning")) Warning = Row;
        if (Severity == TEXT("error")) Error = Row;
    }
    if (!TestEqual(TEXT("One real version note per cloned emitter"), Notes.Num(), 2)
        || !TestTrue(TEXT("Real Warning and Error remain available for refusal tests"), Warning.IsValid() && Error.IsValid())) return false;
    TestEqual(TEXT("Cloned emitters share native issue ID"), Notes[0]->GetStringField(TEXT("issue_id")), Notes[1]->GetStringField(TEXT("issue_id")));
    auto Refuse = [&](const TSharedPtr<FJsonObject>& Input, const FString& Code)
    {
        TestFalse(Code + TEXT(" refused"), VFXForgeNiagaraStackIssues::DismissReviewedInfo(Input, Receipt));
        TestEqual(Code + TEXT(" exact refusal"), Receipt->GetStringField(TEXT("error_code")), Code);
        TSharedPtr<FJsonObject> After;
        if (TestTrue(TEXT("Refusal remains readable"), ReadProbe(After)))
            TestEqual(TEXT("Refusal changes no source or metadata"), After->GetStringField(TEXT("source_revision")), Report->GetStringField(TEXT("source_revision")));
    };
    auto Stale = Request(Report, {Notes[0]}, false); Stale->SetStringField(TEXT("expected_source_revision"), TEXT("stale")); Refuse(Stale, TEXT("STALE_REVIEW"));
    Refuse(Request(Report, {Notes[0], Warning}, false), TEXT("INFO_ONLY"));
    Refuse(Request(Report, {Error}, false), TEXT("INFO_ONLY"));
    Refuse(Request(Report, {Notes[0], Notes[0]}, false), TEXT("DUPLICATE_ISSUE"));
    auto Wrong = ReviewIdentity(Notes[0]); Wrong->SetStringField(TEXT("long_text"), TEXT("not reviewed text"));
    Refuse(Request(Report, {Wrong}, false), TEXT("REVIEWED_ISSUE_NOT_FOUND"));
    Wrong = ReviewIdentity(Notes[0]); Wrong->SetStringField(TEXT("emitter_handle_id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
    Refuse(Request(Report, {Wrong}, false), TEXT("REVIEWED_ISSUE_NOT_FOUND"));
    if (!TestTrue(TEXT("Dismiss one reviewed Info without save"), VFXForgeNiagaraStackIssues::DismissReviewedInfo(Request(Report, {Notes[0]}, false), Receipt))) return false;
    TestFalse(TEXT("Explicit no-save honored"), Receipt->GetBoolField(TEXT("saved")));
    TestTrue(TEXT("Only dismissal metadata changed"), Receipt->GetBoolField(TEXT("non_dismissal_source_unchanged")));
    TestTrue(TEXT("No-save leaves asset dirty"), System->GetOutermost()->IsDirty());
    if (!TestTrue(TEXT("Read after native dismiss"), ReadProbe(Report))) return false;
    int32 Remaining = 0; TSharedPtr<FJsonObject> LastNote;
    for (const auto& Value : Report->GetArrayField(TEXT("issues")))
        if (Value->AsObject()->GetStringField(TEXT("short_text")) == TEXT("Version upgrade note")) { ++Remaining; LastNote = Value->AsObject(); }
    if (!TestEqual(TEXT("Sibling emitter's identical ID stays visible"), Remaining, 1)) return false;
    TestEqual(TEXT("Correct sibling scope preserved"), LastNote->GetStringField(TEXT("emitter_handle_id")), Notes[1]->GetStringField(TEXT("emitter_handle_id")));
    Refuse(Request(Report, {LastNote}, true), TEXT("CLEAN_PACKAGE_REQUIRED"));
    if (!TestTrue(TEXT("Save deliberate no-save change separately"), SaveProbe(System))) return false;
    if (!TestTrue(TEXT("Reread after baseline save"), ReadProbe(Report))) return false;
    if (!TestTrue(TEXT("Dismiss and save second reviewed Info"), VFXForgeNiagaraStackIssues::DismissReviewedInfo(Request(Report, {LastNote}, true), Receipt))) return false;
    TestTrue(TEXT("Save confirmed"), Receipt->GetBoolField(TEXT("saved")));
    TestFalse(TEXT("Saved package clean"), System->GetOutermost()->IsDirty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeInfoDismissReloadTest, "VFXForge.Niagara.ReviewedInfoDismiss.Reload", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeInfoDismissReloadTest::RunTest(const FString& Parameters)
{
    if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Isolated marked lab required")); return false; }
    TSharedPtr<FJsonObject> Report;
    if (!TestTrue(TEXT("Reload persisted fixture in fresh process"), ReadProbe(Report))) return false;
    int32 VersionNotes = 0, Warnings = 0, Errors = 0;
    for (const auto& Value : Report->GetArrayField(TEXT("issues")))
    {
        const auto Row = Value->AsObject();
        VersionNotes += Row->GetStringField(TEXT("short_text")) == TEXT("Version upgrade note");
        Warnings += Row->GetStringField(TEXT("severity")) == TEXT("warning");
        Errors += Row->GetStringField(TEXT("severity")) == TEXT("error");
    }
    TestEqual(TEXT("Dismissed version notes persist across process restart"), VersionNotes, 0);
    TestTrue(TEXT("Warnings remain visible after restart"), Warnings >= 2);
    TestTrue(TEXT("Errors remain visible after restart"), Errors >= 1);
    return true;
}
#endif
