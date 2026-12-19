#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraDataInterfaceParticleRead.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "Misc/PackageName.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraCompileMessages.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraAdvancedStructureOperations.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeMcpServer.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeRevisionFixtureTest, "VFXForge.Observation.RevisionFixture", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeRevisionFixtureTest::RunTest(const FString& Parameters)
{
    if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Marked lab required")); return false; }
    const FString Folder = TEXT("/Game/ObservationFixture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    auto* System = NewObject<UNiagaraSystem>(CreatePackage(*(Folder / TEXT("NS_Probe"))), TEXT("NS_Probe"), RF_Public | RF_Standalone);
    auto* Parent = NewObject<UNiagaraEmitter>(CreatePackage(*(Folder / TEXT("NE_Sparks"))), TEXT("NE_Sparks"), RF_Public | RF_Standalone);
    UNiagaraSystemFactoryNew::InitializeSystem(System, true);
    UNiagaraEmitterFactoryNew::InitializeEmitter(Parent, true);
    auto* ParentData = Parent->GetEmitterData(Parent->GetExposedVersion().VersionGuid);
    UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(ParentData->GraphSource)->NodeGraph;
    auto* Update = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
    auto Add = [&](UNiagaraNodeOutput* Output, const FString& Path) -> UNiagaraNodeFunctionCall*
    {
        auto* Script = LoadObject<UNiagaraScript>(nullptr, *Path);
        if (!Script || !Output) { AddError(TEXT("Required native fixture module missing: ") + Path); return nullptr; }
        return FNiagaraStackGraphUtilities::AddScriptModuleToStack(Script, *Output, INDEX_NONE, FString());
    };
    const FString DeprecatedPath = TEXT("/Niagara/Modules/Update/Size/SpriteSizeScaleByVelocity.SpriteSizeScaleByVelocity");
    auto* Deprecated = Add(Update, DeprecatedPath);
    UNiagaraGraph* SystemGraph = CastChecked<UNiagaraScriptSource>(System->GetSystemUpdateScript()->GetLatestSource())->NodeGraph;
    if (!Add(SystemGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::SystemUpdateScript, FGuid()), TEXT("/Niagara/Modules/System/SystemState.SystemState"))) return false;
    ParentData->bRequiresPersistentIDs = true;
    if (!Deprecated || !Add(Update, TEXT("/Niagara/Modules/Collision/Collision.Collision"))) return false;
    for (const TCHAR* Module : { TEXT("GravityForce"), TEXT("CurlNoiseForce"), TEXT("Drag") })
        if (!Add(Update, FString::Printf(TEXT("/Niagara/Modules/Update/Forces/%s.%s"), Module, Module))) return false;
    TArray<FGuid> Handles;
    for (int32 Index = 0; Index < 5; ++Index)
    {
        const FGuid Id = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Parent, Parent->GetExposedVersion().VersionGuid, true);
        auto* Handle = System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Item) { return Item.GetId() == Id; });
        if (!Handle) return false;
        Handle->SetName(FName(*FString::Printf(TEXT("Emitter%d"), Index)), *System); Handles.Add(Id);
    }
    auto Instance = System->GetEmitterHandles()[1].GetInstance();
    auto* Data = Instance.GetEmitterData();
    UNiagaraGraph* EmitterGraph = CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph;
    auto* SpawnOutput = EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
    auto* ReaderModule = Add(SpawnOutput, TEXT("/Niagara/Modules/AttributeReader/SpawnParticlesFromOtherEmitter.SpawnParticlesFromOtherEmitter"));
    auto* SampleModule = Add(EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript, FGuid()), TEXT("/Niagara/Modules/AttributeReader/SampleParticlesFromOtherEmitter.SampleParticlesFromOtherEmitter"));
    if (!ReaderModule || !SampleModule) return false;
    int32 BoundCount = 0;
    for (auto* CurrentModule : { ReaderModule, SampleModule })
    {
    TArray<FNiagaraVariable> Inputs; TSet<FNiagaraVariable> Hidden;
    const FCompileConstantResolver Resolver(Instance, CurrentModule == ReaderModule ? ENiagaraScriptUsage::EmitterUpdateScript : ENiagaraScriptUsage::ParticleSpawnScript);
    FNiagaraStackGraphUtilities::GetStackFunctionInputs(*CurrentModule, Inputs, Hidden, Resolver,
        FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs, true);
    for (const auto& Variable : Inputs)
    {
        if (!Variable.GetType().IsDataInterface() || Variable.GetType().GetClass() != UNiagaraDataInterfaceParticleRead::StaticClass()) continue;
        const auto Alias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(Variable.GetName(), FName(*CurrentModule->GetFunctionName()));
        auto& Pin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*CurrentModule, Alias, Variable.GetType(), FGuid(), FGuid());
        UNiagaraDataInterface* Interface = nullptr;
        FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(Pin, Variable.GetType().GetClass(), Variable.GetName().ToString(), Interface, FGuid());
        auto* Reader = Cast<UNiagaraDataInterfaceParticleRead>(Interface);
        if (!Reader) return false;
#if ENGINE_MINOR_VERSION >= 8
        Reader->EmitterBinding.BindingMode = ENiagaraDataInterfaceEmitterBindingMode::Other;
        Reader->EmitterBinding.EmitterName = TEXT("Emitter0");
#else
        Reader->EmitterName = TEXT("Emitter0");

#endif
        ++BoundCount;
    }
    }
    const bool Bound = BoundCount == 2;
    if (!TestTrue(TEXT("Fixture PAR points to source emitter using native version adapter"), Bound)) return false;
    auto LightEmitter = System->GetEmitterHandles()[4].GetInstance();
    LightEmitter.Emitter->AddRenderer(NewObject<UNiagaraLightRendererProperties>(LightEmitter.Emitter), LightEmitter.Version);
    const bool Persist = FParse::Param(FCommandLine::Get(), TEXT("VFXForgeObservationFixture"));
    if (Persist)
    {
#if ENGINE_MINOR_VERSION >= 8
        System->RequestCompile(true, nullptr, nullptr);
#else
        System->RequestCompile(true);
#endif
        System->WaitForCompilationComplete(false, false);
        TestFalse(TEXT("Owned fixture compile is complete before MCP save"), System->HasOutstandingCompilationRequests(true));
    }
    FString Revision; TSharedPtr<FJsonObject> Diagnostics;
    const bool Captured = VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision, nullptr, &Diagnostics);
    auto Record = MakeShared<FJsonObject>(); Record->SetStringField(TEXT("asset_path"), System->GetPathName());
    Record->SetStringField(TEXT("system_update_script_path"), System->GetSystemUpdateScript()->GetPathName());
    Record->SetStringField(TEXT("emitter_name"), System->GetEmitterHandles()[0].GetName().ToString());
    Record->SetStringField(TEXT("emitter_handle_id"), System->GetEmitterHandles()[0].GetId().ToString(EGuidFormats::DigitsWithHyphens));
    Record->SetNumberField(TEXT("emitter_count"), 5); Record->SetBoolField(TEXT("native_par_bound"), Bound);
    Record->SetBoolField(TEXT("inherited_parent"), System->GetEmitterHandles()[0].GetInstance().GetEmitterData()->GetParent().Emitter == Parent);
    Record->SetBoolField(TEXT("revision_captured"), Captured); if (Diagnostics.IsValid()) Record->SetObjectField(TEXT("revision_diagnostics"), Diagnostics);
    if (Captured)
    {
        auto Query = MakeShared<FJsonObject>(); Query->SetStringField(TEXT("asset_path"), System->GetPathName());
        TSharedPtr<FJsonObject> Issues;
        const bool Read = VFXForgeNiagaraStackIssues::Read(Query, Issues);
        TestTrue(TEXT("Native stack issue query succeeds on owned copy"), Read);
        Record->SetObjectField(TEXT("stack_issues"), Issues);
        bool FoundDeprecated = false;
        if (Read) for (const auto& Row : Issues->GetArrayField(TEXT("issues")))
        {
            const auto Item = Row->AsObject();
            if (Item->GetStringField(TEXT("module_name")).Contains(TEXT("SpriteSizeScaleByVelocity"))
                && (Item->GetStringField(TEXT("short_text")) + Item->GetStringField(TEXT("long_text"))).Contains(TEXT("deprecated"), ESearchCase::IgnoreCase)) FoundDeprecated = true;
        }
        TestTrue(TEXT("Inherited deprecated SpriteSizeScaleByVelocity is visible as native FStackIssue"), FoundDeprecated);
    }
    FString Text; auto Writer = TJsonWriterFactory<>::Create(&Text); FJsonSerializer::Serialize(Record, Writer);
    AddInfo(Text);
    const FString Receipt = FPaths::ProjectSavedDir() / (TEXT("ObservationFixture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
    FFileHelper::SaveStringToFile(Text, *Receipt);
    TestTrue(TEXT("Five emitter source checkpoint fits"), Captured);
    if (Captured)
    {
        const FString Before = Revision;
        // Mutate only an owned emitter, then restore it before fixture persistence.
        auto Owned = System->GetEmitterHandles()[0].GetInstance().GetEmitterData(); Owned->bLocalSpace = !Owned->bLocalSpace;
        TestTrue(TEXT("Changed emitter checkpoint captures"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision));
        TestTrue(TEXT("Owned emitter change invalidates revision"), Before != Revision);
        Owned->bLocalSpace = !Owned->bLocalSpace;
    }
    if (Persist)
    {
        FAssetRegistryModule::AssetCreated(Parent); FAssetRegistryModule::AssetCreated(System);
        FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
        for (UObject* Asset : { static_cast<UObject*>(Parent), static_cast<UObject*>(System) })
        {
            const FString Filename = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
            TestTrue(TEXT("Owned fixture save"), UPackage::SavePackage(Asset->GetOutermost(), Asset, *Filename, Args));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeEventBlockerProbe, "VFXForge.Observation.EventBlockerProbe", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeEventBlockerProbe::RunTest(const FString& Parameters)
{
    if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Marked lab required")); return false; }
    // Fresh owned systems only. This probe never loads or saves pilot/production assets.
    TArray<TSharedPtr<FJsonValue>> Cases;
    for (const TCHAR* ModuleName : { TEXT("Baseline"), TEXT("GenerateDeathEvent"), TEXT("GenerateLocationEvent") })
    for (bool Persistent : { false, true })
    {
        auto* System = NewObject<UNiagaraSystem>(GetTransientPackage(), NAME_None, RF_Transient);
        auto* Emitter = NewObject<UNiagaraEmitter>(GetTransientPackage(), NAME_None, RF_Transient);
        UNiagaraSystemFactoryNew::InitializeSystem(System, true);
        UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, true);
        const FGuid Id = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid, true);
        auto* Handle = System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Item) { return Item.GetId() == Id; });
        if (!Handle) { AddError(TEXT("Probe emitter missing")); return false; }
        auto* Data = Handle->GetInstance().GetEmitterData();
        Data->bRequiresPersistentIDs = Persistent;
        UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph;
        if (FString(ModuleName) != TEXT("Baseline"))
        {
            const FString Path = FString::Printf(TEXT("/Niagara/Modules/Events/%s.%s"), ModuleName, ModuleName);
            auto* Script = LoadObject<UNiagaraScript>(nullptr, *Path);
            auto* Output = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
            if (!Script || !Output || !FNiagaraStackGraphUtilities::AddScriptModuleToStack(Script, *Output, INDEX_NONE, FString()))
            { AddError(TEXT("Probe event module unavailable: ") + Path); return false; }
        }
#if ENGINE_MINOR_VERSION >= 8
        System->RequestCompile(true, nullptr, nullptr);
#else
        System->RequestCompile(true);
#endif
        System->WaitForCompilationComplete(false, false);
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("module"), ModuleName);
        Row->SetBoolField(TEXT("requires_persistent_ids"), Persistent);
        Row->SetBoolField(TEXT("pending"), System->HasOutstandingCompilationRequests(true));
        TArray<UNiagaraScript*> Scripts { System->GetSystemSpawnScript(), System->GetSystemUpdateScript() };
        Data->GetScripts(Scripts, true, false);
        TArray<TSharedPtr<FJsonValue>> Events;
        bool Error = false;
        for (const auto* Script : Scripts)
        {
            if (!Script) continue;
            Error |= Script->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error;
            for (const auto& Event : Script->GetVMExecutableData().LastCompileEvents)
            {
                auto Detail = MakeShared<FJsonObject>();
                Detail->SetStringField(TEXT("script"), Script->GetPathName());
                Detail->SetStringField(TEXT("usage"), UEnum::GetValueAsString(Script->GetUsage()));
                Detail->SetNumberField(TEXT("severity"), static_cast<int32>(Event.Severity));
                Detail->SetStringField(TEXT("message"), Event.Message);
                Detail->SetStringField(TEXT("node_guid"), Event.NodeGuid.ToString());
                Detail->SetStringField(TEXT("pin_guid"), Event.PinGuid.ToString());
                Events.Add(MakeShared<FJsonValueObject>(Detail));
            }
        }
        Row->SetBoolField(TEXT("compile_error"), Error); Row->SetArrayField(TEXT("events"), Events);
        auto NativeMessages = VFXForgeNiagaraCompileMessages::ReadSystem(*System);
        Row->SetObjectField(TEXT("forge_compile_messages"), NativeMessages);
        const bool EventModule = FString(ModuleName) != TEXT("Baseline");
        TestEqual(TEXT("Only event generation without persistent IDs fails compilation"), Error, EventModule && !Persistent);
        if (Error)
        {
            bool ExplainsPersistentIds = false;
            for (const auto& ScriptRow : NativeMessages->GetArrayField(TEXT("scripts")))
                for (const auto& Message : ScriptRow->AsObject()->GetArrayField(TEXT("messages")))
                    ExplainsPersistentIds |= Message->AsObject()->GetStringField(TEXT("message")).Contains(TEXT("Requires persistent IDs"));
            TestTrue(TEXT("Forge exposes native explanation of missing persistent IDs"), ExplainsPersistentIds);
        }
        Cases.Add(MakeShared<FJsonValueObject>(Row));
        TestFalse(TEXT("Probe compilation completes"), System->HasOutstandingCompilationRequests(true));
        // Expectations were added only after the initial diagnostic-only paired run.
    }
    auto Receipt = MakeShared<FJsonObject>(); Receipt->SetArrayField(TEXT("cases"), Cases);
    FString Text; FJsonSerializer::Serialize(Receipt, TJsonWriterFactory<>::Create(&Text));
    AddInfo(Text);
    TestTrue(TEXT("Save diagnostic receipt"), FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("EventBlockerProbe.json"))));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgePersistentIdWriterProbe, "VFXForge.Observation.PersistentIdWriter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgePersistentIdWriterProbe::RunTest(const FString& Parameters)
{
    if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Marked lab required")); return false; }
    const FString Folder = TEXT("/Game/EventWriterProbe_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    auto* System = NewObject<UNiagaraSystem>(CreatePackage(*(Folder / TEXT("NS_Probe"))), TEXT("NS_Probe"), RF_Public | RF_Standalone | RF_Transactional);
    auto* Parent = NewObject<UNiagaraEmitter>(CreatePackage(*(Folder / TEXT("NE_Probe"))), TEXT("NE_Probe"), RF_Public | RF_Standalone | RF_Transactional);
    UNiagaraSystemFactoryNew::InitializeSystem(System, true); UNiagaraEmitterFactoryNew::InitializeEmitter(Parent, true);
    const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Parent, Parent->GetExposedVersion().VersionGuid, true);
#if ENGINE_MINOR_VERSION >= 8
    System->RequestCompile(true, nullptr, nullptr);
#else
    System->RequestCompile(true);
#endif
    System->WaitForCompilationComplete(false, false);
    const auto& Handle = System->GetEmitterHandles()[0];
    const FString Name = Handle.GetName().ToString(); const FGuid Version = Handle.GetInstance().Version;
    FVFXForgeNiagaraToolset Toolset; FVFXForgeToolRegistry Registry;
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
    Toolset.RegisterTools(Registry);
	FVFXForgeMcpServer Server(Registry); bool Notification = false; FString Session, Unused;
	Server.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})"), {}, Notification, Session);
	TMap<FString, TArray<FString>> Headers; Headers.Add(TEXT("Mcp-Session-Id"), { Session });
	Server.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), Headers, Notification, Unused);
    auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("asset_path"), System->GetPathName());
    Request->SetStringField(TEXT("emitter_name"), Name); Request->SetStringField(TEXT("expected_version_guid"), Version.ToString());
    Request->SetBoolField(TEXT("save_asset"), false);
    auto Set = [&](bool Value, TSharedPtr<FJsonObject>& Result)
    {
        FString Revision; if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision)) return false;
		auto Read = MakeShared<FJsonObject>(); Read->SetStringField(TEXT("asset_path"), System->GetPathName()); Read->SetStringField(TEXT("report_mode"), TEXT("summary"));
		TSharedPtr<FJsonObject> Summary;
		auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("Niagara")); Meta->SetStringField(TEXT("tool_name"), TEXT("validate_niagara_system_dependencies")); Meta->SetObjectField(TEXT("arguments"), Read);
		auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool")); Params->SetObjectField(TEXT("arguments"), Meta);
		auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetNumberField(TEXT("id"), 2); Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetObjectField(TEXT("params"), Params);
		FString Body; FJsonSerializer::Serialize(Rpc, TJsonWriterFactory<>::Create(&Body));
		Summary = Server.HandleJsonRpcRequest(Body, Headers, Notification, Unused)->GetObjectField(TEXT("result"))->GetObjectField(TEXT("structuredContent"));
		if (!Summary->GetBoolField(TEXT("success"))) { AddInfo(Summary->GetStringField(TEXT("error_code"))); return false; }
		if (!TestEqual(TEXT("Public summary supplies writer-compatible checkpoint"), Summary->GetStringField(TEXT("source_checkpoint")), Revision)) return false;
        Request->SetStringField(TEXT("expected_revision"), Revision); Request->SetBoolField(TEXT("requires_persistent_ids"), Value);
        return Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_emitter_persistent_ids"), Request, Result);
    };
    TSharedPtr<FJsonObject> Result;
    if (!TestTrue(TEXT("Enable selected emitter persistent IDs"), Set(true, Result))) { if(Result) AddInfo(Result->GetStringField(TEXT("error_code"))); return false; }
    TestTrue(TEXT("Persistent IDs read back"), System->GetEmitterHandles()[0].GetInstance().GetEmitterData()->bRequiresPersistentIDs);
    auto Add = MakeShared<FJsonObject>(); Add->SetStringField(TEXT("asset_path"), System->GetPathName());
    Add->SetStringField(TEXT("emitter_name"), Name); Add->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
    Add->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Events/GenerateDeathEvent.GenerateDeathEvent")); Add->SetBoolField(TEXT("save_asset"), false);
    if (!TestTrue(TEXT("Add actual native death event after enabling flag"), FVFXForgeNiagaraStructureOperations::AddModule(Add, Result))) { if(Result) AddInfo(Result->GetStringField(TEXT("error_code"))); return false; }
    const bool Dirty = System->GetOutermost()->IsDirty();
    TestFalse(TEXT("Disable while death event requires IDs is rejected"), Set(false, Result));
    if (!Result) return false;
    TestEqual(TEXT("Reverse direction returns compile error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("COMPILE_ERRORS")));
    TestTrue(TEXT("Reverse direction restores healthy compile"), Result->GetBoolField(TEXT("rollback_compile_clean")));
    TestTrue(TEXT("Reverse direction restores previous flag"), Result->GetBoolField(TEXT("rollback_value_restored")));
    TestTrue(TEXT("Reverse direction preserves dirty state"), System->GetOutermost()->IsDirty() == Dirty);
    TestTrue(TEXT("Persistent-ID flag remains enabled"), System->GetEmitterHandles()[0].GetInstance().GetEmitterData()->bRequiresPersistentIDs);
    FString Text; FJsonSerializer::Serialize(Result.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)); AddInfo(Text);
    TestTrue(TEXT("Receipt saved outside Content"), FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir()/TEXT("PersistentIdWriterProbe.json"))));
    // Invalid checkpoint never changes the source.
    Request->SetStringField(TEXT("expected_revision"), TEXT("stale"));
    TestFalse(TEXT("Stale revision rejected before mutation"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_emitter_persistent_ids"), Request, Result));
    TestEqual(TEXT("Stale revision code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CHECKPOINT_STALE")));
    if (FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistentIdFixture")))
    {
        FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
        for (UObject* Asset : { static_cast<UObject*>(Parent), static_cast<UObject*>(System) })
        {
            FAssetRegistryModule::AssetCreated(Asset);
            const FString File = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
            TestTrue(TEXT("Save owned healthy fixture only"), UPackage::SavePackage(Asset->GetOutermost(), Asset, *File, Args));
        }
        auto Fixture = MakeShared<FJsonObject>(); Fixture->SetStringField(TEXT("asset_path"), System->GetPathName());
        Fixture->SetStringField(TEXT("emitter_name"), Name); Fixture->SetStringField(TEXT("emitter_version_guid"), Version.ToString());
        FString Revision; VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision); Fixture->SetStringField(TEXT("source_revision"), Revision);
        FJsonSerializer::Serialize(Fixture, TJsonWriterFactory<>::Create(&Text));
        TestTrue(TEXT("Fixture identity receipt"), FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir()/TEXT("PersistentIdFixture.json"))));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeEventOriginProbe, "VFXForge.Observation.EventOrigins", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeEventOriginProbe::RunTest(const FString& Parameters)
{
	if (!FPaths::FileExists(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))) { AddError(TEXT("Marked lab required")); return false; }
	auto* System = NewObject<UNiagaraSystem>(GetTransientPackage()); UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	auto* Parent = NewObject<UNiagaraEmitter>(GetTransientPackage()); UNiagaraEmitterFactoryNew::InitializeEmitter(Parent, true);
	auto* ParentData = Parent->GetEmitterData(Parent->GetExposedVersion().VersionGuid); ParentData->bRequiresPersistentIDs = true;
	UNiagaraGraph* ParentGraph = CastChecked<UNiagaraScriptSource>(ParentData->GraphSource)->NodeGraph;
	for (UEdGraphNode* Node : ParentGraph->Nodes) if (auto* Assignment = Cast<UNiagaraNodeAssignment>(Node))
		for (int32 Index = 0; Index < Assignment->GetAssignmentTargets().Num(); ++Index)
			if (Assignment->GetAssignmentTargets()[Index].GetName() == TEXT("Particles.Lifetime"))
			{ const FString Life = TEXT("0.1"); Assignment->SetAssignmentTarget(Index, Assignment->GetAssignmentTargets()[Index], &Life); Assignment->RefreshFromExternalChanges(); }
	auto* Death = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Events/GenerateDeathEvent.GenerateDeathEvent"));
	auto* Output = ParentGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
	if (!Death || !Output) return false;
	// Factory uses legacy UpdateAge. Match the actual pilot's ParticleState lifecycle,
	// which kills expired particles before GenerateDeathEvent consumes their state.
	for (auto* Module : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output))
		if (Module->FunctionScript && Module->FunctionScript->GetPathName() == TEXT("/Niagara/Modules/Update/Lifetime/UpdateAge.UpdateAge"))
			FNiagaraStackGraphUtilities::SetModuleIsEnabled(*Module, false);
	auto* State = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState"));
	if (!State) return false;
	FNiagaraStackGraphUtilities::AddScriptModuleToStack(State, *Output, 0, FString());
	FNiagaraStackGraphUtilities::AddScriptModuleToStack(Death, *Output, INDEX_NONE, FString());
	const FGuid SourceId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Parent, Parent->GetExposedVersion().VersionGuid, true);
	auto* ChildParent = NewObject<UNiagaraEmitter>(GetTransientPackage()); UNiagaraEmitterFactoryNew::InitializeEmitter(ChildParent, true);
	const FGuid ChildId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *ChildParent, ChildParent->GetExposedVersion().VersionGuid, true);
	auto* ChildHandle = System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == ChildId; });
	auto* ChildData = ChildHandle->GetInstance().GetEmitterData(); UNiagaraGraph* ChildGraph = CastChecked<UNiagaraScriptSource>(ChildData->GraphSource)->NodeGraph;
	for (auto* Module : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*ChildGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid())))
		if (Module->FunctionScript && Module->FunctionScript->GetPathName() == TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate"))
			FNiagaraStackGraphUtilities::SetModuleIsEnabled(*Module, false);
#if ENGINE_MINOR_VERSION >= 8
	System->RequestCompile(true, nullptr, nullptr);
#else
	System->RequestCompile(true);
#endif
	System->WaitForCompilationComplete(false, false);
	const auto* SourceHandle = System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == SourceId; });
	const auto& Generators = SourceHandle->GetInstance().GetEmitterData()->UpdateScriptProps.EventGenerators;
	if (!TestEqual(TEXT("One real compiled event generator"), Generators.Num(), 1)) return false;
	const auto Generator = Generators[0]; FString PositionField, IdField;
	for (const auto& Variable : Generator.DataSetCompiledData.Variables)
	{
		AddInfo(Variable.GetName().ToString() + TEXT(": ") + Variable.GetType().GetName());
		if ((Variable.GetType() == FNiagaraTypeDefinition::GetPositionDef() || Variable.GetType() == FNiagaraTypeDefinition::GetVec3Def())
			&& Variable.GetName().ToString().StartsWith(TEXT("Vector1Position_"))) PositionField = Variable.GetName().ToString();
		if (Variable.GetType() == FNiagaraTypeDefinition::GetIDDef()) IdField = Variable.GetName().ToString();
	}
	if (PositionField.IsEmpty() || IdField.IsEmpty()) { AddError(TEXT("No unique native position/ID payload")); return false; }
	// Tool targets project assets: move this fresh owned fixture into a GUID lab package, never a production path.
	const FString Folder = TEXT("/Game/EventOriginProbe_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	System->Rename(TEXT("NS_Probe"), CreatePackage(*(Folder / TEXT("NS_Probe"))), REN_DontCreateRedirectors | REN_NonTransactional);
	auto Add = MakeShared<FJsonObject>(); Add->SetStringField(TEXT("asset_path"), System->GetPathName());
	Add->SetStringField(TEXT("emitter_name"), ChildHandle->GetName().ToString()); Add->SetStringField(TEXT("source_emitter"), SourceHandle->GetName().ToString());
	Add->SetStringField(TEXT("source_event"), Generator.ID.ToString()); Add->SetStringField(TEXT("execution_mode"), TEXT("SpawnedParticles"));
	Add->SetNumberField(TEXT("spawn_min"), 1); Add->SetNumberField(TEXT("spawn_max"), 1); Add->SetNumberField(TEXT("max_events_per_frame"), 1000); Add->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Add native event handler"), FVFXForgeNiagaraAdvancedStructureOperations::AddEventHandler(Add, Result))) { if (Result) AddInfo(Result->GetStringField(TEXT("error_code"))); return false; }
	Add->SetStringField(TEXT("stage"), TEXT("ParticleEvent[") + Result->GetStringField(TEXT("usage_id")) + TEXT("]"));
	Add->SetStringField(TEXT("module_script_path"), TEXT("/Niagara/Modules/Events/ReceiveDeathEvent.ReceiveDeathEvent"));
	if (!TestTrue(TEXT("Add receiver through existing structure preflight"), FVFXForgeNiagaraStructureOperations::AddModule(Add, Result))) { if (Result) AddInfo(Result->GetStringField(TEXT("error_code"))); return false; }
	auto Pair = MakeShared<FJsonObject>(); Pair->SetStringField(TEXT("child_emitter_handle_id"), ChildId.ToString());
	Pair->SetStringField(TEXT("event_name"), Generator.ID.ToString()); Pair->SetStringField(TEXT("event_position_attribute"), PositionField);
	Pair->SetStringField(TEXT("event_parent_id_attribute"), IdField); Pair->SetNumberField(TEXT("step_count"), 120);
	if (!TestTrue(TEXT("Same-preview event-origin CPU measurement"), VFXForgeNiagaraSimulationAudit::CpuEventOrigins(*System, SourceId, Pair, Result)))
	{ if (Result) { FString Failure; FJsonSerializer::Serialize(Result.ToSharedRef(), TJsonWriterFactory<>::Create(&Failure)); AddInfo(Failure); } return false; }
	TestTrue(TEXT("Observed actual event children"), Result->GetNumberField(TEXT("matched_birth_count")) > 0);
	TestTrue(TEXT("Every observed child born within 5cm of event origin"), Result->GetNumberField(TEXT("max_error_cm")) < 5);
	FString Text; FJsonSerializer::Serialize(Result.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)); AddInfo(Text);
	TestTrue(TEXT("Save CPU evidence receipt"), FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("EventOriginProbe.json"))));
	Pair->SetStringField(TEXT("event_parent_id_attribute"), PositionField);
	TestFalse(TEXT("Wrong payload type refuses before simulation"), VFXForgeNiagaraSimulationAudit::CpuEventOrigins(*System, SourceId, Pair, Result));
	TestEqual(TEXT("Payload refusal explicit"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EVENT_PAYLOAD_TYPE_UNSUPPORTED")));
	Pair->SetStringField(TEXT("event_parent_id_attribute"), IdField);
	Pair->SetStringField(TEXT("child_emitter_handle_id"), FGuid::NewGuid().ToString());
	TestFalse(TEXT("Foreign child identity refuses"), VFXForgeNiagaraSimulationAudit::CpuEventOrigins(*System, SourceId, Pair, Result));
	Pair->SetStringField(TEXT("child_emitter_handle_id"), ChildId.ToString());
	// Deliberately replace the child position in this disposable fixture. This proves
	// that the measurement detects displacement rather than always returning zero.
	auto* EventOutput = ChildGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleEventScript, ChildData->GetEventHandlers()[0].Script->GetUsageId());
	FNiagaraStackGraphUtilities::AddParameterModuleToStack(
		{ FNiagaraVariable(FNiagaraTypeDefinition::GetPositionDef(), TEXT("Particles.Position")) },
		*EventOutput, INDEX_NONE, { TEXT("(X=100,Y=0,Z=0)") });
#if ENGINE_MINOR_VERSION >= 8
	System->RequestCompile(true, nullptr, nullptr);
#else
	System->RequestCompile(true);
#endif
	System->WaitForCompilationComplete(false, false);
	if (!TestTrue(TEXT("Displaced child still measured"), VFXForgeNiagaraSimulationAudit::CpuEventOrigins(*System, SourceId, Pair, Result))) return false;
	TestTrue(TEXT("Displacement exceeds the acceptance threshold"), Result->GetNumberField(TEXT("max_error_cm")) > 5);
	return true;
}


#endif
