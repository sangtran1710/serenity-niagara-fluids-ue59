#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraDataInterfaceSpriteRendererInfo.h"
#include "NiagaraDataInterfaceGrid3DCollection.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeVFXReviewToolset.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeDIFeedbackTest, "VFXForge.Niagara.Validation.RendererFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeDIFeedbackTest::RunTest(const FString&)
{
    TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>());
    TStrongObjectPtr<UNiagaraEmitter> Emitter(NewObject<UNiagaraEmitter>());
    auto* Renderer = NewObject<UNiagaraSpriteRendererProperties>(Emitter.Get());
    Emitter->AddRenderer(Renderer, Emitter->GetExposedVersion().VersionGuid);
    auto* Info = NewObject<UNiagaraDataInterfaceSpriteRendererInfo>(Emitter.Get());
    const auto Missing = VFXForgeNiagaraStackIssues::ReadDataInterfaceFeedback(*Info, System.Get());
    TestTrue(TEXT("Missing renderer exports native warning"), Missing.Num() > 0);
    if (!Missing.IsEmpty())
    {
        TestTrue(TEXT("Specific renderer detail, not only Object has warnings"), Missing[0]->AsObject()->GetStringField(TEXT("short_text")).Contains(TEXT("Sprite Renderer")));
        TestEqual(TEXT("Native warning preserved"), Missing[0]->AsObject()->GetStringField(TEXT("severity")), FString(TEXT("warning")));
        TestFalse(TEXT("Feedback is not compile error"), Missing[0]->AsObject()->GetBoolField(TEXT("is_compile_diagnostic")));
    }
    // The native notification registers change listeners; it does not assign the UPROPERTY.
    auto* RendererProperty = FindFProperty<FObjectPropertyBase>(Info->GetClass(), TEXT("SpriteRenderer"));
    if (!TestNotNull(TEXT("Renderer source property"), RendererProperty)) return false;
    RendererProperty->SetObjectPropertyValue_InContainer(Info, Renderer);
    Info->OnSpriteRendererChanged(Renderer);
    TestEqual(TEXT("Valid renderer clears warning"), VFXForgeNiagaraStackIssues::ReadDataInterfaceFeedback(*Info, System.Get()).Num(), 0);
    Renderer->SetIsEnabled(false);
    TestTrue(TEXT("Disabled renderer also diagnosed"), VFXForgeNiagaraStackIssues::ReadDataInterfaceFeedback(*Info, System.Get()).Num() > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeValidationSummaryTest, "VFXForge.Niagara.Validation.CompileIsNotValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeValidationSummaryTest::RunTest(const FString&)
{
    auto Report = MakeShared<FJsonObject>(); Report->SetBoolField(TEXT("compile_healthy"), true); Report->SetNumberField(TEXT("warning_script_count"), 0);
    auto Stack = MakeShared<FJsonObject>(); Stack->SetBoolField(TEXT("complete"), true);
    auto Warning = MakeShared<FJsonObject>(); Warning->SetStringField(TEXT("severity"), TEXT("warning"));
    Stack->SetArrayField(TEXT("issues"), {MakeShared<FJsonValueObject>(Warning)});
    VFXForgeNiagaraStackIssues::AppendValidationSummary(*Report, Stack, true);
    TestTrue(TEXT("Legacy compile report unchanged"), Report->GetBoolField(TEXT("compile_healthy")));
    TestFalse(TEXT("Compile pass cannot hide stack warning"), Report->GetBoolField(TEXT("technical_validation_passed")));
    TestFalse(TEXT("overall_healthy false on warning"), Report->GetBoolField(TEXT("overall_healthy")));
    TestTrue(TEXT("blocking_reasons non-empty on warning"), Report->GetArrayField(TEXT("blocking_reasons")).Num() > 0);
    TestEqual(TEXT("Warning status"), Report->GetStringField(TEXT("validation_status")), FString(TEXT("issues_found")));
    Warning->SetStringField(TEXT("severity"), TEXT("info"));
    VFXForgeNiagaraStackIssues::AppendValidationSummary(*Report, Stack, true);
    TestTrue(TEXT("Informational note alone does not fail validation"), Report->GetBoolField(TEXT("technical_validation_passed")));
    TestTrue(TEXT("overall_healthy true on benign info"), Report->GetBoolField(TEXT("overall_healthy")));
    TestEqual(TEXT("blocking_reasons empty on pass"), Report->GetArrayField(TEXT("blocking_reasons")).Num(), 0);
    // Deprecated module even if severity were info must fail overall_healthy.
    Warning->SetBoolField(TEXT("is_deprecated"), true);
    VFXForgeNiagaraStackIssues::AppendValidationSummary(*Report, Stack, true);
    TestFalse(TEXT("Deprecated module fails overall_healthy"), Report->GetBoolField(TEXT("overall_healthy")));
    TestEqual(TEXT("deprecated_module_count tracked"), static_cast<int32>(Report->GetNumberField(TEXT("deprecated_module_count"))), 1);
    Warning->SetBoolField(TEXT("is_deprecated"), false);
    Stack->SetBoolField(TEXT("complete"), false);
    VFXForgeNiagaraStackIssues::AppendValidationSummary(*Report, Stack, true);
    TestFalse(TEXT("Truncated stack cannot pass"), Report->GetBoolField(TEXT("technical_validation_passed")));
    TestFalse(TEXT("Truncated stack fails overall_healthy"), Report->GetBoolField(TEXT("overall_healthy")));
    auto FailedStack = MakeShared<FJsonObject>();
    FailedStack->SetStringField(TEXT("error_code"), TEXT("AUDIT_REVISION_BUDGET_EXCEEDED"));
    FailedStack->SetStringField(TEXT("error_message"), TEXT("Simulated failure"));
    VFXForgeNiagaraStackIssues::AppendValidationSummary(*Report, FailedStack, false);
    TestEqual(TEXT("Failed read explicit incomplete"), Report->GetStringField(TEXT("validation_status")), FString(TEXT("incomplete")));
    TestFalse(TEXT("Failed stack read sets overall_healthy=false"), Report->GetBoolField(TEXT("overall_healthy")));
    TestEqual(TEXT("Failed read hoists error code"), Report->GetStringField(TEXT("stack_validation_error_code")), FString(TEXT("AUDIT_REVISION_BUDGET_EXCEEDED")));
    TestTrue(TEXT("Failed read populates blocking_reasons"), Report->GetArrayField(TEXT("blocking_reasons")).Num() > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeValidationAssetTest, "VFXForge.Niagara.Validation.StagedAsset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeValidationAssetTest::RunTest(const FString&)
{
    FString Path;
    if (!FParse::Value(FCommandLine::Get(), TEXT("ForgeStackValidationAsset="), Path))
    { AddInfo(TEXT("No staged fixture requested; native feedback and summary fixtures cover default suite.")); return true; }
    auto* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
    if (!TestNotNull(TEXT("Explicit staged fixture loaded"), System)) return false;
    const bool DirtyBefore = System->GetOutermost()->IsDirty();
    FVFXForgeToolRegistry Registry; FVFXForgeVFXReviewToolset Review; Review.RegisterTools(Registry);
    auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Path);
    TSharedPtr<FJsonObject> Result;
    if (!TestTrue(TEXT("Combined diagnostics read"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("get_niagara_compile_diagnostics"), Input, Result))) return false;
    TestFalse(TEXT("Bad renderer binding fails combined validation"), Result->GetBoolField(TEXT("technical_validation_passed")));
    AddInfo(FString::Printf(TEXT("Staged asset: compile_healthy=%s, technical_validation_passed=%s, status=%s"),
        Result->GetBoolField(TEXT("compile_healthy")) ? TEXT("true") : TEXT("false"),
        Result->GetBoolField(TEXT("technical_validation_passed")) ? TEXT("true") : TEXT("false"), *Result->GetStringField(TEXT("validation_status"))));
    auto Stack = Result->GetObjectField(TEXT("stack_validation"));
    TestTrue(TEXT("Source revision preserved"), Stack->GetBoolField(TEXT("source_unchanged")));
    bool Detailed = false;
    for (const auto& Value : Stack->GetArrayField(TEXT("issues")))
    {
        const auto Row = Value->AsObject(); FString Source;
        if (Row->TryGetStringField(TEXT("diagnostic_source"), Source) && Source == TEXT("native_data_interface_feedback"))
        {
            AddInfo(Row->GetStringField(TEXT("module_name")) + TEXT(" / ") + Row->GetStringField(TEXT("input_name")) + TEXT(": ") + Row->GetStringField(TEXT("short_text")));
            Detailed |= Row->GetStringField(TEXT("short_text")).Contains(TEXT("Sprite Renderer"))
                && Row->GetStringField(TEXT("module_name")) == TEXT("SubUVAnimation") && !Row->GetStringField(TEXT("input_name")).IsEmpty();
        }
    }
    TestTrue(TEXT("Nested renderer warning exported with module and input"), Detailed);
    TestEqual(TEXT("Dirty state preserved"), System->GetOutermost()->IsDirty(), DirtyBefore);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeGrid3DAndStackIssuesTest, "VFXForge.Niagara.Validation.Grid3DAndFourIssueGroups",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeGrid3DAndStackIssuesTest::RunTest(const FString&)
{
    FVFXForgeToolRegistry Registry;
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
    FVFXForgeNiagaraToolset NiagaraTools;
    NiagaraTools.RegisterTools(Registry);
    FVFXForgeVFXReviewToolset ReviewTools;
    ReviewTools.RegisterTools(Registry);

    const FString UniqueSuffix = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
    const FString SystemPath = FString::Printf(TEXT("/Game/VFXForgeTests/NS_Grid3DStackVerify_%s.NS_Grid3DStackVerify_%s"), *UniqueSuffix, *UniqueSuffix);
    const FString PackagePath = FString::Printf(TEXT("/Game/VFXForgeTests/NS_Grid3DStackVerify_%s"), *UniqueSuffix);

    // 1. Create a clean Niagara System (in-memory only, save_asset=false)
    {
        auto CreateArgs = MakeShared<FJsonObject>();
        CreateArgs->SetStringField(TEXT("asset_path"), PackagePath);
        CreateArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Create test Niagara System"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_system"), CreateArgs, Out)))
        {
            return false;
        }
    }

    // 2. Add Grid3D_Gas_Master_Emitter (> 1000 function calls!)
    const FString Grid3DEmitterPath = TEXT("/NiagaraFluids/Templates/Gas/3D/Emitters/Grid3D_Gas_Master_Emitter.Grid3D_Gas_Master_Emitter");
    if (LoadObject<UNiagaraEmitter>(nullptr, *Grid3DEmitterPath))
    {
        auto AddGridArgs = MakeShared<FJsonObject>();
        AddGridArgs->SetStringField(TEXT("asset_path"), SystemPath);
        AddGridArgs->SetStringField(TEXT("source_emitter_path"), Grid3DEmitterPath);
        AddGridArgs->SetStringField(TEXT("emitter_name"), TEXT("Grid3D_Gas"));
        AddGridArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Add Grid3D_Gas_Master_Emitter"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("add_niagara_emitter"), AddGridArgs, Out)))
        {
            if (Out.IsValid()) AddError(Out->GetStringField(TEXT("error_message")));
            return false;
        }
    }
    else
    {
        AddWarning(TEXT("NiagaraFluids Grid3D_Gas_Master_Emitter not available in this project; skipping Fluid emitter addition."));
    }

    // 3. Add a lightweight Minimal emitter named FaultyEmitter
    const FString EmptyEmitterPath = TEXT("/Niagara/DefaultAssets/Templates/Emitters/Minimal.Minimal");
    {
        auto AddEmptyArgs = MakeShared<FJsonObject>();
        AddEmptyArgs->SetStringField(TEXT("asset_path"), SystemPath);
        AddEmptyArgs->SetStringField(TEXT("source_emitter_path"), EmptyEmitterPath);
        AddEmptyArgs->SetStringField(TEXT("emitter_name"), TEXT("FaultyEmitter"));
        AddEmptyArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Add FaultyEmitter"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("add_niagara_emitter"), AddEmptyArgs, Out)))
        {
            if (Out.IsValid()) AddError(Out->GetStringField(TEXT("error_message")));
            return false;
        }
    }

    // 4. Verify add_niagara_module BLOCKS deprecated module by default with DEPRECATED_NIAGARA_MODULE
    const FString DeprecatedModulePath = TEXT("/Niagara/Modules/Spawn/Location/CurlNoiseLocation.CurlNoiseLocation");
    UNiagaraScript* DeprecatedScript = LoadObject<UNiagaraScript>(nullptr, *DeprecatedModulePath);
    if (TestNotNull(TEXT("Deprecated CurlNoiseLocation exists"), DeprecatedScript))
    {
        auto BlockedArgs = MakeShared<FJsonObject>();
        BlockedArgs->SetStringField(TEXT("asset_path"), SystemPath);
        BlockedArgs->SetStringField(TEXT("emitter_name"), TEXT("FaultyEmitter"));
        BlockedArgs->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
        BlockedArgs->SetStringField(TEXT("module_script_path"), DeprecatedModulePath);
        BlockedArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        TestFalse(TEXT("add_niagara_module rejects deprecated module by default"),
            Registry.ExecuteTool(TEXT("Niagara"), TEXT("add_niagara_module"), BlockedArgs, Out));
        if (Out.IsValid())
        {
            TestEqual(TEXT("Error code is DEPRECATED_NIAGARA_MODULE"), Out->GetStringField(TEXT("error_code")), FString(TEXT("DEPRECATED_NIAGARA_MODULE")));
            AddInfo(TEXT("Deprecated block message: ") + Out->GetStringField(TEXT("error_message")));
        }
    }

    // 5. Directly inject 3 intentional faults on FaultyEmitter to test stack issue detection:
    //    (a) Deprecated CurlNoiseLocation in ParticleSpawn
    //    (b) V2 CurlNoiseForce in ParticleUpdate WITHOUT SolveForcesAndVelocity
    //    (c) User Parameter UNiagaraDataInterfaceGrid3DCollection with 0 attributes
    UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
    if (!TestNotNull(TEXT("Loaded test System"), System)) return false;

    for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
    {
        if (Handle.GetName().ToString() != TEXT("FaultyEmitter")) continue;
        if (FVersionedNiagaraEmitterData* Data = Handle.GetInstance().GetEmitterData())
        {
            if (auto* Source = Cast<UNiagaraScriptSource>(Data->GraphSource))
            {
                if (UNiagaraGraph* Graph = Source->NodeGraph)
                {
                    if (UNiagaraNodeOutput* SpawnOut = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript))
                    {
                        if (DeprecatedScript)
                        {
                            FNiagaraStackGraphUtilities::AddScriptModuleToStack(DeprecatedScript, *SpawnOut, INDEX_NONE);
                        }
                    }
                    if (UNiagaraNodeOutput* UpdateOut = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript))
                    {
                        if (UNiagaraScript* CurlForceV2 = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce")))
                        {
                            FNiagaraStackGraphUtilities::AddScriptModuleToStack(CurlForceV2, *UpdateOut, INDEX_NONE);
                        }
                    }
                }
            }
        }
    }
    // Add a 0-attribute Grid3DCollection User Parameter DI
    {
        FNiagaraVariable GridVar(FNiagaraTypeDefinition(UNiagaraDataInterfaceGrid3DCollection::StaticClass()), FName(TEXT("User.TestEmptyGrid3D")));
        System->GetExposedParameters().AddParameter(GridVar, /*bInitialize=*/true);
    }

    // 6. Verify revision budget check passes even with Grid3D_Gas_Master_Emitter (> 1024 function calls!)
    {
        FString Rev;
        TSharedPtr<FJsonObject> RevDiag;
        TestTrue(TEXT("CaptureSourceRevision succeeds on Grid3D + FaultyEmitter"),
            VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Rev, nullptr, &RevDiag));
        if (RevDiag.IsValid())
        {
            const int32 ObservedCalls = static_cast<int32>(RevDiag->GetNumberField(TEXT("function_call_count")));
            const int32 ObservedObjects = static_cast<int32>(RevDiag->GetNumberField(TEXT("unique_object_count")));
            const int64 ObservedBytes = static_cast<int64>(RevDiag->GetNumberField(TEXT("serialized_bytes")));
            AddInfo(FString::Printf(TEXT("Full-system revision diagnostics: calls=%d, objects=%d, bytes=%lld"),
                ObservedCalls, ObservedObjects, ObservedBytes));
            TestTrue(TEXT("Function calls exceeded legacy 1024 ceiling"), ObservedCalls > 1024);
        }
    }

    // 7. Verify emitter-scoped get_niagara_stack_issues works cleanly and fast
    {
        auto ScopedArgs = MakeShared<FJsonObject>();
        ScopedArgs->SetStringField(TEXT("asset_path"), SystemPath);
        ScopedArgs->SetStringField(TEXT("emitter_name"), TEXT("FaultyEmitter"));
        TSharedPtr<FJsonObject> ScopedOut;
        if (!TestTrue(TEXT("Scoped get_niagara_stack_issues succeeds"),
            Registry.ExecuteTool(TEXT("Niagara"), TEXT("get_niagara_stack_issues"), ScopedArgs, ScopedOut)))
        {
            if (ScopedOut.IsValid()) AddError(ScopedOut->GetStringField(TEXT("error_message")));
            return false;
        }
        TestTrue(TEXT("Scoped inspection complete"), ScopedOut->GetBoolField(TEXT("complete")));
        TestTrue(TEXT("Scoped source unchanged"), ScopedOut->GetBoolField(TEXT("source_unchanged")));
        TestTrue(TEXT("Scoped catches missing solver dependency error"), ScopedOut->GetNumberField(TEXT("dependency_error_count")) >= 1);
        TestTrue(TEXT("Scoped catches deprecated module"), ScopedOut->GetNumberField(TEXT("deprecated_module_count")) >= 1);
        AddInfo(FString::Printf(TEXT("Scoped FaultyEmitter issues: total=%d, errors=%d, warnings=%d, dep_err=%d, deprecated=%d, edit_cond=%d"),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("issue_count"))),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("error_count"))),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("warning_count"))),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("dependency_error_count"))),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("deprecated_module_count"))),
            static_cast<int32>(ScopedOut->GetNumberField(TEXT("edit_condition_error_count")))));
    }

    // 8. Verify full-system VFXReview.get_niagara_compile_diagnostics catches ALL faults and reports overall_healthy=false
    {
        auto DiagArgs = MakeShared<FJsonObject>();
        DiagArgs->SetStringField(TEXT("asset_path"), SystemPath);
        TSharedPtr<FJsonObject> DiagOut;
        if (!TestTrue(TEXT("Full-system get_niagara_compile_diagnostics succeeds"),
            Registry.ExecuteTool(TEXT("VFXReview"), TEXT("get_niagara_compile_diagnostics"), DiagArgs, DiagOut)))
        {
            if (DiagOut.IsValid()) AddError(DiagOut->GetStringField(TEXT("error_message")));
            return false;
        }
        TestTrue(TEXT("stack_validation_performed == true"), DiagOut->GetBoolField(TEXT("stack_validation_performed")));
        TestTrue(TEXT("stack_validation_complete == true"), DiagOut->GetBoolField(TEXT("stack_validation_complete")));
        TestFalse(TEXT("overall_healthy == false (no False-Green!)"), DiagOut->GetBoolField(TEXT("overall_healthy")));
        TestTrue(TEXT("blocking_reasons non-empty"), DiagOut->GetArrayField(TEXT("blocking_reasons")).Num() > 0);
        TestTrue(TEXT("stack_error_count >= 1"), DiagOut->GetNumberField(TEXT("stack_error_count")) >= 1);
        TestTrue(TEXT("deprecated_module_count >= 1"), DiagOut->GetNumberField(TEXT("deprecated_module_count")) >= 1);
        TestTrue(TEXT("dependency_error_count >= 1"), DiagOut->GetNumberField(TEXT("dependency_error_count")) >= 1);
        TestTrue(TEXT("data_interface_issue_count >= 1 (Grid3D Zero attributes)"), DiagOut->GetNumberField(TEXT("data_interface_issue_count")) >= 1);
        AddInfo(FString::Printf(TEXT("Full-system diagnostics: overall_healthy=%s, stack_err=%d, stack_warn=%d, deprecated=%d, dep_err=%d, di_issues=%d, edit_cond=%d"),
            DiagOut->GetBoolField(TEXT("overall_healthy")) ? TEXT("true") : TEXT("false"),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("stack_error_count"))),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("stack_warning_count"))),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("deprecated_module_count"))),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("dependency_error_count"))),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("data_interface_issue_count"))),
            static_cast<int32>(DiagOut->GetNumberField(TEXT("edit_condition_error_count")))));
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeScratchPadCustomHlslTest, "VFXForge.Niagara.Validation.ScratchPadCustomHlsl",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeScratchPadCustomHlslTest::RunTest(const FString&)
{
    FVFXForgeToolRegistry Registry;
    Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
    FVFXForgeNiagaraToolset NiagaraTools;
    NiagaraTools.RegisterTools(Registry);

    const FString UniqueSuffix = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
    const FString PackagePath = FString::Printf(TEXT("/Game/VFXForgeTests/NS_CustomHlslVerify_%s"), *UniqueSuffix);
    const FString SystemPath = FString::Printf(TEXT("%s.NS_CustomHlslVerify_%s"), *PackagePath, *UniqueSuffix);

    {
        auto CreateArgs = MakeShared<FJsonObject>();
        CreateArgs->SetStringField(TEXT("asset_path"), PackagePath);
        CreateArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Create ScratchPad test System"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_system"), CreateArgs, Out))) return false;
    }
    {
        auto AddEmArgs = MakeShared<FJsonObject>();
        AddEmArgs->SetStringField(TEXT("asset_path"), SystemPath);
        AddEmArgs->SetStringField(TEXT("source_emitter_path"), TEXT("/Niagara/DefaultAssets/Templates/Emitters/Minimal.Minimal"));
        AddEmArgs->SetStringField(TEXT("emitter_name"), TEXT("HlslEmitter"));
        AddEmArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Add HlslEmitter"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("add_niagara_emitter"), AddEmArgs, Out))) return false;
    }
    {
        auto CreateSpArgs = MakeShared<FJsonObject>();
        CreateSpArgs->SetStringField(TEXT("asset_path"), SystemPath);
        CreateSpArgs->SetStringField(TEXT("emitter_name"), TEXT("HlslEmitter"));
        CreateSpArgs->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
        CreateSpArgs->SetStringField(TEXT("module_name"), TEXT("TestCustomHlslMod"));
        CreateSpArgs->SetBoolField(TEXT("save_asset"), false);
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Create ScratchPad module"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_scratch_pad_module"), CreateSpArgs, Out))) return false;
    }

    UVFXForgeMcpSettings* Settings = GetMutableDefault<UVFXForgeMcpSettings>();
    const bool bPrevAllow = Settings->bAllowCustomHlslFromMcp;
    ON_SCOPE_EXIT { Settings->bAllowCustomHlslFromMcp = bPrevAllow; };

    auto BuildHlslArgs = [&]()
    {
        auto Args = MakeShared<FJsonObject>();
        Args->SetStringField(TEXT("asset_path"), SystemPath);
        Args->SetStringField(TEXT("module_name"), TEXT("TestCustomHlslMod"));
        Args->SetStringField(TEXT("node_name"), TEXT("ScaleDouble"));
        Args->SetStringField(TEXT("hlsl_code"), TEXT("OutVal = InVal * 2.0f + 1.0f;"));
        auto InPin = MakeShared<FJsonObject>();
        InPin->SetStringField(TEXT("name"), TEXT("InVal"));
        InPin->SetStringField(TEXT("type"), TEXT("float"));
        InPin->SetStringField(TEXT("source_parameter"), TEXT("Particles.NormalizedAge"));
        auto OutPin = MakeShared<FJsonObject>();
        OutPin->SetStringField(TEXT("name"), TEXT("OutVal"));
        OutPin->SetStringField(TEXT("type"), TEXT("float"));
        OutPin->SetStringField(TEXT("target_parameter"), TEXT("Particles.VFXForgeHlslResult"));
        Args->SetArrayField(TEXT("inputs"), { MakeShared<FJsonValueObject>(InPin) });
        Args->SetArrayField(TEXT("outputs"), { MakeShared<FJsonValueObject>(OutPin) });
        Args->SetBoolField(TEXT("save_asset"), false);
        return Args;
    };

    // 1. Blocked when bAllowCustomHlslFromMcp == false
    Settings->bAllowCustomHlslFromMcp = false;
    {
        TSharedPtr<FJsonObject> Out;
        TestFalse(TEXT("Blocked when bAllowCustomHlslFromMcp=false"),
            Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_scratch_pad_custom_hlsl"), BuildHlslArgs(), Out));
        if (Out.IsValid())
        {
            TestEqual(TEXT("Error code CUSTOM_HLSL_DISABLED"), Out->GetStringField(TEXT("error_code")), FString(TEXT("CUSTOM_HLSL_DISABLED")));
        }
    }

    // 2. Allowed when bAllowCustomHlslFromMcp == true
    Settings->bAllowCustomHlslFromMcp = true;
    {
        TSharedPtr<FJsonObject> Out;
        if (!TestTrue(TEXT("Succeeds when bAllowCustomHlslFromMcp=true"),
            Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_scratch_pad_custom_hlsl"), BuildHlslArgs(), Out)))
        {
            if (Out.IsValid()) AddError(Out->GetStringField(TEXT("error_message")));
            return false;
        }
        TestEqual(TEXT("Input pin count"), static_cast<int32>(Out->GetNumberField(TEXT("input_pin_count"))), 1);
        TestEqual(TEXT("Output pin count"), static_cast<int32>(Out->GetNumberField(TEXT("output_pin_count"))), 1);
        TestTrue(TEXT("created_new == true"), Out->GetBoolField(TEXT("created_new")));
    }

    return true;
}
#endif
