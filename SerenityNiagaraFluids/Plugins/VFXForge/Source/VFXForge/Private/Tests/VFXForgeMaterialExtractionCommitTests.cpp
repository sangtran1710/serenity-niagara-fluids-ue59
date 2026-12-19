#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/SecureHash.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionComment.h"
#include "VFXForgeMaterialLayout.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialInstanceConstant.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeMaterialExtractionCommit.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeToolRegistry.h"
#include "RHIGlobals.h"
#include "Runtime/Launch/Resources/Version.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionNativeCommitTest,
    "VFXForge.Material.Extraction.NativeCommit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionNativeCommitTest::RunTest(const FString&)
{
    if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))
    {AddError(TEXT("Native persisted fixtures require isolated marker."));return false;}
    const FString Folder=TEXT("/Game/ExtractionNativeFixture_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
    TStrongObjectPtr<UPackage> Package(CreatePackage(*(Folder/TEXT("M_Probe"))));
    Package->MarkAsFullyLoaded();
    TStrongObjectPtr<UMaterial> Source(NewObject<UMaterial>(Package.Get(),TEXT("M_Probe"),RF_Public|RF_Standalone|RF_Transactional));
    Source->SetShadingModel(MSM_Unlit);
    auto* P=NewObject<UMaterialExpressionScalarParameter>(Source.Get());P->Material=Source.Get();P->MaterialExpressionGuid=FGuid::NewGuid();P->ParameterName=TEXT("Intensity");P->DefaultValue=.1f;
    auto* C=NewObject<UMaterialExpressionConstant3Vector>(Source.Get());C->Material=Source.Get();C->MaterialExpressionGuid=FGuid::NewGuid();C->Constant=FLinearColor(.3f,.6f,.2f);
    auto* Product=NewObject<UMaterialExpressionMultiply>(Source.Get());Product->Material=Source.Get();Product->MaterialExpressionGuid=FGuid::NewGuid();Product->A.Expression=P;Product->B.Expression=C;
    for(UMaterialExpression* E:{static_cast<UMaterialExpression*>(P),static_cast<UMaterialExpression*>(C),static_cast<UMaterialExpression*>(Product)})Source->GetExpressionCollection().AddExpression(E);
    Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression=Product;
    auto* Comment=NewObject<UMaterialExpressionComment>(Source.Get());Comment->Material=Source.Get();Comment->MaterialExpressionGuid=FGuid::NewGuid();Comment->Text=TEXT("Source controls");
    Comment->MaterialExpressionEditorX=-100;Comment->MaterialExpressionEditorY=-100;Comment->SizeX=1000;Comment->SizeY=1000;
    Source->GetExpressionCollection().AddComment(Comment);
    Source->PostEditChange();Source->EnsureIsComplete();
    const FString File=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
    FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
    if(!TestTrue(TEXT("Native baseline fixture saved"),UPackage::SavePackage(Package.Get(),Source.Get(),*File,Save)))return false;
    Package->SetDirtyFlag(false);
    const FString Before=LexToString(FMD5Hash::HashFile(*File));
    const FString Destination=Folder/TEXT("MF_Response");
    FVFXForgeFunctionExtractionPlan Plan;FVFXForgeFunctionExtractionPreview Preview;FString Code,Message;
    const TArray<FGuid> Selection={Product->MaterialExpressionGuid};
    if(!TestTrue(TEXT("Analyze native saved source"),FVFXForgeMaterialFunctionExtraction::Analyze(*Source.Get(),Selection,FGuid(),Destination,Plan,Code,Message)))return false;
    if(!TestTrue(TEXT("Build native preview"),FVFXForgeMaterialFunctionExtraction::BuildPreview(*Source.Get(),Plan,Preview,Code,Message)))return false;
    if(!TestTrue(TEXT("Measure native preview"),FVFXForgeMaterialFunctionExtraction::ValidatePreviewAppearance(*Source.Get(),Preview,Code,Message)))return false;
    if(!TestTrue(TEXT("Native candidate approval"),FVFXForgeMaterialFunctionExtraction::ApprovePreview(*Source.Get(),Plan,Preview,Preview.CandidateFingerprint,Selection,TEXT("native-plan-fixture"),Code,Message)))return false;
    TStrongObjectPtr<UMaterialInstanceConstant> Instance(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    Instance->SetParentEditorOnly(Source.Get());
    Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Intensity")),.8f);
    Instance->PostEditChange();
    TSharedPtr<FJsonObject> Receipt;
    const FIntPoint ExpectedRoot(Preview.Material->EditorX,Preview.Material->EditorY);
    const auto* ExpectedComment=Preview.Material->GetExpressionCollection().EditorComments[0].Get();
    const FIntPoint ExpectedCommentPosition(ExpectedComment->MaterialExpressionEditorX,ExpectedComment->MaterialExpressionEditorY);
    const FIntPoint ExpectedCommentSize(ExpectedComment->SizeX,ExpectedComment->SizeY);
    TArray<uint8> OriginalDiskBytes;
    if(!TestTrue(TEXT("Read exact native baseline bytes for disk-checkpoint discriminator"),FFileHelper::LoadFileToArray(OriginalDiskBytes,*File)))return false;
    TArray<uint8> ExternalDiskBytes=OriginalDiskBytes;ExternalDiskBytes.Add(0x5a);
    if(!TestTrue(TEXT("Fixture-only external disk edit"),FFileHelper::SaveArrayToFile(ExternalDiskBytes,*File)))return false;
    TSharedPtr<FJsonObject> ConflictReceipt;
    const bool Conflict=FVFXForgeMaterialExtractionCommit::Commit(*Source.Get(),Plan,Preview,TEXT("native-plan-fixture"),ConflictReceipt);
    const bool BaselineRestored=FFileHelper::SaveArrayToFile(OriginalDiskBytes,*File);
    TestFalse(TEXT("Source cached in memory cannot overwrite changed disk checkpoint"),Conflict);
    TestEqual(TEXT("Disk conflict refusal"),ConflictReceipt->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_DISK_CHECKPOINT_CHANGED")));
    if(!TestTrue(TEXT("Discriminator returns exact original native bytes"),BaselineRestored && Before==LexToString(FMD5Hash::HashFile(*File))))return false;
    TestTrue(TEXT("Refused disk conflict preserves original root"),Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression==Product);
    const bool Fault=FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionPartialFixture"));
    const bool StageFault=FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionStagingFailureFixture"));
    const bool RecoveryFault=FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionRecoveryFailureFixture"));
    const bool Deferred=FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionDeferredRecoveryFixture"));
    FVFXForgeMaterialExtractionCommit::SetPublicationFailureForTest(Fault);
    FVFXForgeMaterialExtractionCommit::SetStagingFailureForTest(StageFault);
    FVFXForgeMaterialExtractionCommit::SetRecoveryFailureForTest(RecoveryFault);
    FVFXForgeMaterialExtractionCommit::SetDeferredRecoveryForTest(Deferred);
    if(StageFault)AddExpectedError(TEXT("Error moving file '.*ExtractionStaging/.*/blocked-parent/material.uasset'"),EAutomationExpectedErrorFlags::Contains,1);
    bool Committed=false;
    if(FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionPublicCommitFixture")))
    {
        FVFXForgeMaterialEditSessionStore Sessions;FVFXForgeMaterialPlanStore Plans;
        FVFXForgeMaterialToolset Toolset(Sessions,Plans);FVFXForgeToolRegistry Registry;Toolset.RegisterTools(Registry);
        auto Draft=MakeShared<FJsonObject>();
        Draft->SetStringField(TEXT("target_asset_path"),Source->GetPathName());Draft->SetStringField(TEXT("recipe"),TEXT("GenericMaterial"));
        Draft->SetStringField(TEXT("visual_class"),TEXT("preserved_surface"));Draft->SetStringField(TEXT("representation"),TEXT("mesh_surface"));
        Draft->SetStringField(TEXT("uv_space"),TEXT("standard_uv"));Draft->SetStringField(TEXT("topology"),TEXT("surface"));
        Draft->SetStringField(TEXT("motion_model"),TEXT("static"));Draft->SetStringField(TEXT("blend_mode"),TEXT("opaque"));Draft->SetBoolField(TEXT("requires_animation"),false);
        TSharedPtr<FJsonObject> Result;
        if(!TestTrue(TEXT("Actual MaterialAnalysis plan created"),Plans.CreatePlan(Draft,Result)))return false;
        const FString PlanId=Result->GetStringField(TEXT("plan_id"));
        auto Approval=MakeShared<FJsonObject>();Approval->SetStringField(TEXT("plan_id"),PlanId);
        if(!TestTrue(TEXT("Actual plan approved"),Plans.ApprovePlan(Approval,Result)))return false;
        FString SessionId;
        if(!TestTrue(TEXT("Actual source edit session"),Sessions.Create(Source->GetPathName(),FVFXForgeMaterialInspection::BuildGraphFingerprint(*Source.Get()),SessionId)))return false;
        auto OwnedPreview=MakeShared<FVFXForgeFunctionExtractionPreview>(MoveTemp(Preview));
        if(!TestTrue(TEXT("Candidate binds actual plan"),FVFXForgeMaterialFunctionExtraction::ApprovePreview(*Source.Get(),Plan,*OwnedPreview,OwnedPreview->CandidateFingerprint,Selection,PlanId,Code,Message)))return false;
        if(!TestTrue(TEXT("Candidate staged in public session"),Sessions.SetExtractionPlan(SessionId,Plan,OwnedPreview,Code)))return false;
        auto Args=MakeShared<FJsonObject>();Args->SetStringField(TEXT("edit_session_id"),SessionId);Args->SetStringField(TEXT("material_plan_id"),PlanId);Args->SetBoolField(TEXT("save_asset"),true);
        TestFalse(TEXT("Public commit refuses unbound Knowledge validator"),Registry.ExecuteTool(TEXT("Material"),TEXT("commit_material_edit"),Args,Result));
        TestEqual(TEXT("Unbound extraction commit code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
        Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString& Id,const FString&,const FString&,TSharedPtr<FJsonObject>& Out){
            if(Id==TEXT("native-extraction-test"))return true;
            Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),TEXT("KNOWLEDGE_TEST_REFUSED"));return false;
        }));
        TestFalse(TEXT("Bound validator rejects missing analysis"),Registry.ExecuteTool(TEXT("Material"),TEXT("commit_material_edit"),Args,Result));
        Args->SetStringField(TEXT("analysis_id"),TEXT("native-extraction-test"));Args->SetBoolField(TEXT("save_asset"),false);
        TestFalse(TEXT("Extraction cannot use an unsaved commit"),Registry.ExecuteTool(TEXT("Material"),TEXT("commit_material_edit"),Args,Result));
        TestEqual(TEXT("Two-asset save required"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_SAVE_REQUIRED")));
        Args->SetBoolField(TEXT("save_asset"),true);
        Committed=Registry.ExecuteTool(TEXT("Material"),TEXT("commit_material_edit"),Args,Receipt);
        if(Committed)
        {
            FVFXForgeMaterialEditSession Removed;
            TestFalse(TEXT("Public success closes exact session"),Sessions.Get(SessionId,Removed));
            TestTrue(TEXT("Public receipt reports closure"),Receipt->GetBoolField(TEXT("edit_session_closed")));
        }
        else { FVFXForgeMaterialEditSession RetainedSession;TestTrue(TEXT("Failure retains reviewable session"),Sessions.Get(SessionId,RetainedSession)); }
    }
    else Committed=FVFXForgeMaterialExtractionCommit::Commit(*Source.Get(),Plan,Preview,TEXT("native-plan-fixture"),Receipt);
    FVFXForgeMaterialExtractionCommit::SetPublicationFailureForTest(false);
    FVFXForgeMaterialExtractionCommit::SetStagingFailureForTest(false);
    FVFXForgeMaterialExtractionCommit::SetRecoveryFailureForTest(false);
    FVFXForgeMaterialExtractionCommit::SetDeferredRecoveryForTest(false);
    if(Fault || StageFault || RecoveryFault || Deferred)
    {
        TestFalse(TEXT("Partial publication cannot report success"),Committed);
        TestEqual(TEXT("Native committer reports actual failure"),Receipt->GetStringField(TEXT("error_code")),FString(StageFault ? TEXT("EXTRACTION_STAGING_SAVE_FAILED") : TEXT("EXTRACTION_PARTIAL_PUBLICATION")));
        TestTrue(TEXT("Original UObjects/input graph recovered"),Receipt->GetBoolField(TEXT("memory_recovered")));
        TestEqual(TEXT("Disk recovery status is truthful"),Receipt->GetBoolField(TEXT("disk_recovered")),!RecoveryFault && !Deferred);
        TestEqual(TEXT("Exact source disk bytes restored"),LexToString(FMD5Hash::HashFile(*File)),Before);
        TestEqual(TEXT("Owned function file existence matches recovery outcome"),IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(Destination,FPackageName::GetAssetPackageExtension())),RecoveryFault || Deferred);
        TestFalse(TEXT("No failure reports saved success"),Receipt->GetBoolField(TEXT("saved")));
        if(RecoveryFault)
            TestEqual(TEXT("Corrupt backup failure preserved"),Receipt->GetObjectField(TEXT("recovery"))->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_BACKUP_INVALID")));
        TestTrue(TEXT("Root restores original node"),Source->GetExpressionInputForProperty(MP_EmissiveColor)->Expression==Product);
        TestEqual(TEXT("Failed commit restores original Material root"),Source->EditorX,0);
        TestEqual(TEXT("Failed commit restores original comment position"),Comment->MaterialExpressionEditorX,-100);
        TestEqual(TEXT("Failed commit restores original comment size"),Comment->SizeX,1000);
        TestEqual(TEXT("Failed commit preserves authored comment text"),Comment->Text,FString(TEXT("Source controls")));
        TestTrue(TEXT("Source parameter identity retained on failure"),Source->GetExpressionCollection().Expressions.Contains(P));
        float V=0;TestTrue(TEXT("Instance override resolves after rollback"),Instance->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Intensity")),V));TestEqual(TEXT("Rollback override"),V,.8f);
        TestFalse(TEXT("Source dirty flag restored"),Package->IsDirty());
        TestTrue(TEXT("Failed commit consumes prior approval"),Preview.ApprovedCheckpoint.IsEmpty());
        if(!StageFault)
        {
            TSharedPtr<FJsonObject> RecoveryEntry;
            TestFalse(TEXT("Standalone recovery refuses loaded source/function packages"),FVFXForgeMaterialExtractionJournal::RecoverUnloaded(Receipt->GetStringField(TEXT("journal_directory")),RecoveryEntry));
            TestEqual(TEXT("Loaded-package recovery refusal"),RecoveryEntry->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_PACKAGE_LOADED")));
            TestEqual(TEXT("Refused recovery preserves source bytes"),LexToString(FMD5Hash::HashFile(*File)),Before);
        }
        AddInfo(TEXT("Native partial publication recovered with journal: ")+Receipt->GetStringField(TEXT("journal_directory")));
        if(Deferred)
        {
            auto Discovery=MakeShared<FJsonObject>();
            Discovery->SetStringField(TEXT("journal_directory"),Receipt->GetStringField(TEXT("journal_directory")));
            Discovery->SetStringField(TEXT("material_path"),Source->GetPathName());
            Discovery->SetStringField(TEXT("function_package"),Destination);
            Discovery->SetStringField(TEXT("baseline_md5"),Before);
            Discovery->SetNumberField(TEXT("producer_pid"),FPlatformProcess::GetCurrentProcessId());
            FString Json;FJsonSerializer::Serialize(Discovery,TJsonWriterFactory<>::Create(&Json));
            TestTrue(TEXT("Pending native recovery discovery persisted"),FFileHelper::SaveStringToFile(Json,*(FPaths::ProjectSavedDir()/TEXT("ExtractionNativeRecoveryFixture.json"))));
        }
        if(StageFault)AddInfo(TEXT("Native SavePackage was called with an owned regular file blocking the staged material parent directory; no public target publication."));
        return true;
    }
    if(!Committed && Receipt.IsValid())AddInfo(TEXT("Native commit diagnostic: ")+Receipt->GetStringField(TEXT("error_code"))+TEXT(" ")+Receipt->GetStringField(TEXT("error_message")));
    if(!TestTrue(TEXT("Native two-asset commit"),Committed))return false;
    TestTrue(TEXT("Native material bytes changed"),Before!=LexToString(FMD5Hash::HashFile(*File)));
    TestTrue(TEXT("Function native file exists"),IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(Destination,FPackageName::GetAssetPackageExtension())));
    TestTrue(TEXT("Same material object remains instance parent"),Instance->Parent==Source.Get());
    TestTrue(TEXT("Original parameter UObject retained"),Source->GetExpressionCollection().Expressions.Contains(P));
    TestTrue(TEXT("Original comment UObject retained"),Source->GetExpressionCollection().EditorComments.Contains(Comment));
    TestEqual(TEXT("Committed Material root matches approved layout"),FIntPoint(Source->EditorX,Source->EditorY),ExpectedRoot);
    TestEqual(TEXT("Committed comment position matches approved layout"),FIntPoint(Comment->MaterialExpressionEditorX,Comment->MaterialExpressionEditorY),ExpectedCommentPosition);
    TestEqual(TEXT("Committed comment size matches approved layout"),FIntPoint(Comment->SizeX,Comment->SizeY),ExpectedCommentSize);
    float Value=0;TestTrue(TEXT("Instance override still resolves"),Instance->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Intensity")),Value));TestEqual(TEXT("Override unchanged"),Value,.8f);
    UMaterialExpressionMaterialFunctionCall* Call=nullptr;
    for(UMaterialExpression* E:Source->GetExpressionCollection().Expressions)if(auto* Found=Cast<UMaterialExpressionMaterialFunctionCall>(E))Call=Found;
    TestTrue(TEXT("Committed call references new native function"),Call && Call->MaterialFunction->GetPathName()==Destination+TEXT(".MF_Response"));
    TestFalse(TEXT("Do not claim process reopen from same process"),Receipt->GetBoolField(TEXT("reopen_verified")));
    AddInfo(TEXT("Persisted fixture for independent reopen: ")+Source->GetPathName()+TEXT(" ; ")+Destination+TEXT(".MF_Response")+TEXT(" ; journal: ")+Receipt->GetStringField(TEXT("journal_directory")));
    auto Discovery=MakeShared<FJsonObject>();
    Discovery->SetStringField(TEXT("material_path"),Source->GetPathName());
    Discovery->SetStringField(TEXT("function_path"),Destination+TEXT(".MF_Response"));
    Discovery->SetStringField(TEXT("material_file_md5"),LexToString(FMD5Hash::HashFile(*File)));
    Discovery->SetStringField(TEXT("function_file_md5"),LexToString(FMD5Hash::HashFile(*FPackageName::LongPackageNameToFilename(Destination,FPackageName::GetAssetPackageExtension()))));
    Discovery->SetNumberField(TEXT("producer_pid"),FPlatformProcess::GetCurrentProcessId());
    FString Json;FJsonSerializer::Serialize(Discovery,TJsonWriterFactory<>::Create(&Json));
    TestTrue(TEXT("Independent reopen discovery persisted"),FFileHelper::SaveStringToFile(Json,*(FPaths::ProjectSavedDir()/TEXT("ExtractionNativeCommitFixture.json"))));
    // Retained under GUID-owned trial Content for a later process-reopen check.
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionNativeReopenTest,
    "VFXForge.Material.Extraction.NativeReopen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionNativeReopenTest::RunTest(const FString&)
{
    if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))
    {AddError(TEXT("Reopen fixture requires isolated trial marker."));return false;}
    FString Json;
    TSharedPtr<FJsonObject> Discovery;
    if(!FFileHelper::LoadFileToString(Json,*(FPaths::ProjectSavedDir()/TEXT("ExtractionNativeCommitFixture.json")))
        || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Discovery))
    {AddError(TEXT("Run NativeCommit in a separate process first."));return false;}
    FString MaterialPath,FunctionPath,MaterialHash,FunctionHash; double Producer=0;
    if(!Discovery->TryGetStringField(TEXT("material_path"),MaterialPath)
        || !Discovery->TryGetStringField(TEXT("function_path"),FunctionPath)
        || !Discovery->TryGetStringField(TEXT("material_file_md5"),MaterialHash)
        || !Discovery->TryGetStringField(TEXT("function_file_md5"),FunctionHash)
        || !Discovery->TryGetNumberField(TEXT("producer_pid"),Producer)
        || Producer==FPlatformProcess::GetCurrentProcessId())
    {AddError(TEXT("Missing fixture identity or same-process reopen is not allowed."));return false;}
    const FString Folder=FPackageName::GetLongPackagePath(FPackageName::ObjectPathToPackageName(MaterialPath));
    const FString Prefix=TEXT("/Game/ExtractionNativeFixture_"); FGuid FixtureId;
    if(!Folder.StartsWith(Prefix) || !FGuid::ParseExact(Folder.Mid(Prefix.Len()),EGuidFormats::Digits,FixtureId)
        || FunctionPath!=Folder+TEXT("/MF_Response.MF_Response") || MaterialPath!=Folder+TEXT("/M_Probe.M_Probe"))
    {AddError(TEXT("Discovery paths are not the exact GUID-owned fixture."));return false;}
    const FString MFile=FPackageName::LongPackageNameToFilename(FPackageName::ObjectPathToPackageName(MaterialPath),FPackageName::GetAssetPackageExtension());
    const FString FFile=FPackageName::LongPackageNameToFilename(FPackageName::ObjectPathToPackageName(FunctionPath),FPackageName::GetAssetPackageExtension());
    if(!TestEqual(TEXT("Material bytes equal producer receipt"),LexToString(FMD5Hash::HashFile(*MFile)),MaterialHash)
        || !TestEqual(TEXT("Function bytes equal producer receipt"),LexToString(FMD5Hash::HashFile(*FFile)),FunctionHash))return false;
    UMaterial* M=LoadObject<UMaterial>(nullptr,*MaterialPath);
    UMaterialFunction* Function=LoadObject<UMaterialFunction>(nullptr,*FunctionPath);
    if(!TestNotNull(TEXT("Native Material reopened"),M) || !TestNotNull(TEXT("Native Function reopened"),Function))return false;
    UMaterialExpressionMaterialFunctionCall* Call=nullptr;
    UMaterialExpressionScalarParameter* Parameter=nullptr;
    for(UMaterialExpression* E:M->GetExpressionCollection().Expressions)
    {
        if(auto* C=Cast<UMaterialExpressionMaterialFunctionCall>(E))Call=C;
        if(auto* P=Cast<UMaterialExpressionScalarParameter>(E))Parameter=P;
    }
    TestTrue(TEXT("Saved source call resolves saved function"),Call && Call->MaterialFunction==Function);
    TestTrue(TEXT("Saved source parameter remains outside function"),Parameter && Parameter->ParameterName==TEXT("Intensity") && Parameter->DefaultValue==.1f);
    if(!Call || !Parameter)return false;
    for(UMaterialExpression* E:M->GetExpressionCollection().Expressions)
        TestTrue(TEXT("Reloaded Material root remains beyond estimated nodes"),int64(M->EditorX)>int64(E->MaterialExpressionEditorX)+FVFXForgeMaterialLayout::EstimateNodeSize(*E,E->bCollapsed).X);
    TestTrue(TEXT("Reloaded authored comment survives"),M->GetExpressionCollection().EditorComments.Num()==1 && M->GetExpressionCollection().EditorComments[0]->Text==TEXT("Source controls"));
    TestTrue(TEXT("Native reloaded function input bindings exist"),Call->FunctionInputs.Num()==2);
    for(const auto& Input:Call->FunctionInputs)TestNotNull(TEXT("Reloaded call has source-owned argument"),Input.Input.Expression);
    TStrongObjectPtr<UMaterialInstanceConstant> Instance(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    Instance->SetParentEditorOnly(M);Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Intensity")),.8f);Instance->PostEditChange();
    float Value=0;TestTrue(TEXT("Reopened instance parameter resolves"),Instance->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Intensity")),Value));TestEqual(TEXT("Reopened override"),Value,.8f);
    M->PostEditChange();M->EnsureIsComplete();
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    TestFalse(TEXT("Reloaded graph compiles on actual engine"),M->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform));
#else
    TestFalse(TEXT("Reloaded graph compiles on actual engine"),M->IsCompilingOrHadCompileError(GMaxRHIFeatureLevel));


#endif
    TestEqual(TEXT("Reopen/compile does not save material"),LexToString(FMD5Hash::HashFile(*MFile)),MaterialHash);
    TestEqual(TEXT("Reopen/compile does not save function"),LexToString(FMD5Hash::HashFile(*FFile)),FunctionHash);
    M->GetOutermost()->SetDirtyFlag(false);
    AddInfo(TEXT("Independent-process native extraction reopen verified: ")+MaterialPath);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionRestartRecoveryTest,
    "VFXForge.Material.Extraction.NativeRestartRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionRestartRecoveryTest::RunTest(const FString&)
{
    if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))
    {AddError(TEXT("Restart recovery requires the isolated trial marker."));return false;}
    FString Json;TSharedPtr<FJsonObject> Discovery;
    if(!FFileHelper::LoadFileToString(Json,*(FPaths::ProjectSavedDir()/TEXT("ExtractionNativeRecoveryFixture.json")))
        || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Discovery))
    {AddError(TEXT("Run deferred native commit fixture in a separate process first."));return false;}
    FString Journal,MaterialPath,FunctionPackage,Before;double Producer=0;
    if(!Discovery->TryGetStringField(TEXT("journal_directory"),Journal)
        ||!Discovery->TryGetStringField(TEXT("material_path"),MaterialPath)
        ||!Discovery->TryGetStringField(TEXT("function_package"),FunctionPackage)
        ||!Discovery->TryGetStringField(TEXT("baseline_md5"),Before)
        ||!Discovery->TryGetNumberField(TEXT("producer_pid"),Producer)
        ||Producer==FPlatformProcess::GetCurrentProcessId())
    {AddError(TEXT("Missing identity or same-process recovery is refused."));return false;}
    const FString Folder=FPackageName::GetLongPackagePath(FPackageName::ObjectPathToPackageName(MaterialPath));
    const FString Prefix=TEXT("/Game/ExtractionNativeFixture_");FGuid FixtureId;
    if(!Folder.StartsWith(Prefix)||!FGuid::ParseExact(Folder.Mid(Prefix.Len()),EGuidFormats::Digits,FixtureId)
        ||MaterialPath!=Folder+TEXT("/M_Probe.M_Probe")||FunctionPackage!=Folder+TEXT("/MF_Response"))
    {AddError(TEXT("Discovery must reference exact GUID-owned native fixture paths."));return false;}
    const FString MFile=FPackageName::LongPackageNameToFilename(FPackageName::ObjectPathToPackageName(MaterialPath),FPackageName::GetAssetPackageExtension());
    const FString FFile=FPackageName::LongPackageNameToFilename(FunctionPackage,FPackageName::GetAssetPackageExtension());
    TestTrue(TEXT("Partial native function remains before restarted recovery"),IFileManager::Get().FileExists(*FFile));
    TSharedPtr<FJsonObject> Inspection,Receipt;
    if(!TestTrue(TEXT("Read durable journal after restart"),FVFXForgeMaterialExtractionJournal::Inspect(Journal,Inspection)))return false;
    TestEqual(TEXT("Write-ahead partial checkpoint survived restart"),Inspection->GetStringField(TEXT("state")),FString(TEXT("publishing_material")));
    TestFalse(TEXT("Source not loaded before restarted recovery"),Inspection->GetBoolField(TEXT("material_package_loaded")));
    TestFalse(TEXT("Function not loaded before restarted recovery"),Inspection->GetBoolField(TEXT("function_package_loaded")));
    if(FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionPublicRecoveryFixture")))
    {
        FVFXForgeMaterialEditSessionStore Sessions;FVFXForgeMaterialPlanStore Plans;
        FVFXForgeMaterialToolset Toolset(Sessions,Plans);FVFXForgeToolRegistry Registry;Toolset.RegisterTools(Registry);
        auto Args=MakeShared<FJsonObject>();Args->SetStringField(TEXT("journal_id"),FPaths::GetCleanFilename(Journal));
        TSharedPtr<FJsonObject> Result;
        if(!TestTrue(TEXT("Registered inspection is read-only without Knowledge gate"),Registry.ExecuteTool(TEXT("Material"),TEXT("inspect_material_function_extraction"),Args,Result)))return false;
        TestEqual(TEXT("Registered inspection exact journal identity"),Result->GetStringField(TEXT("journal_id")),Inspection->GetStringField(TEXT("journal_id")));
        for(const TCHAR* Field:{TEXT("material_package"),TEXT("function_package"),TEXT("state"),TEXT("current_material_hash"),TEXT("current_function_hash")})
            Args->SetStringField(FString(TEXT("expected_"))+Field,Inspection->GetStringField(Field));
        Args->SetBoolField(TEXT("confirm_restore_baseline"),true);
        TestFalse(TEXT("Registered recovery fails closed without Knowledge validator"),Registry.ExecuteTool(TEXT("Material"),TEXT("recover_material_function_extraction"),Args,Result));
        TestEqual(TEXT("Unbound recovery code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
        Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString& Id,const FString&,const FString&,TSharedPtr<FJsonObject>& Out){
            if(Id==TEXT("native-extraction-test"))return true;
            Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),TEXT("KNOWLEDGE_TEST_REFUSED"));return false;
        }));
        Args->SetStringField(TEXT("analysis_id"),TEXT("native-extraction-test"));
        Args->SetBoolField(TEXT("confirm_restore_baseline"),false);
        TestFalse(TEXT("Recovery requires explicit restoration confirmation"),Registry.ExecuteTool(TEXT("Material"),TEXT("recover_material_function_extraction"),Args,Result));
        TestEqual(TEXT("Confirmation refusal code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_CONFIRMATION_REQUIRED")));
        Args->SetBoolField(TEXT("confirm_restore_baseline"),true);Args->SetStringField(TEXT("expected_current_function_hash"),TEXT("stale"));
        TestFalse(TEXT("Recovery rejects stale inspection bytes"),Registry.ExecuteTool(TEXT("Material"),TEXT("recover_material_function_extraction"),Args,Result));
        TestEqual(TEXT("Recovery checkpoint code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_CHECKPOINT_CHANGED")));
        Args->SetStringField(TEXT("expected_current_function_hash"),Inspection->GetStringField(TEXT("current_function_hash")));
        TestFalse(TEXT("Recovery requires actual approved source plan"),Registry.ExecuteTool(TEXT("Material"),TEXT("recover_material_function_extraction"),Args,Result));
        TestEqual(TEXT("Recovery plan refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("MATERIAL_PLAN_REQUIRED")));
        TestEqual(TEXT("All registered refusals preserve source bytes"),LexToString(FMD5Hash::HashFile(*MFile)),Before);
        TestTrue(TEXT("All registered refusals preserve pending function"),IFileManager::Get().FileExists(*FFile));
        auto Draft=MakeShared<FJsonObject>();
        Draft->SetStringField(TEXT("target_asset_path"),MaterialPath);Draft->SetStringField(TEXT("recipe"),TEXT("GenericMaterial"));
        Draft->SetStringField(TEXT("visual_class"),TEXT("preserved_surface"));Draft->SetStringField(TEXT("representation"),TEXT("mesh_surface"));
        Draft->SetStringField(TEXT("uv_space"),TEXT("standard_uv"));Draft->SetStringField(TEXT("topology"),TEXT("surface"));
        Draft->SetStringField(TEXT("motion_model"),TEXT("static"));Draft->SetStringField(TEXT("blend_mode"),TEXT("opaque"));Draft->SetBoolField(TEXT("requires_animation"),false);
        if(!TestTrue(TEXT("Recovery plan created without loading source"),Plans.CreatePlan(Draft,Result)))return false;
        const FString PlanId=Result->GetStringField(TEXT("plan_id"));
        auto Approval=MakeShared<FJsonObject>();Approval->SetStringField(TEXT("plan_id"),PlanId);
        if(!TestTrue(TEXT("Recovery plan approved"),Plans.ApprovePlan(Approval,Result)))return false;
        Args->SetStringField(TEXT("material_plan_id"),PlanId);
        if(!TestTrue(TEXT("Registered recovery succeeds on exact unloaded pending checkpoint"),Registry.ExecuteTool(TEXT("Material"),TEXT("recover_material_function_extraction"),Args,Receipt)))return false;
    }
    else if(!TestTrue(TEXT("Restarted native recovery entry"),FVFXForgeMaterialExtractionJournal::RecoverUnloaded(Journal,Receipt)))return false;
    TestTrue(TEXT("Disk baseline restored"),Receipt->GetBoolField(TEXT("disk_recovered")));
    TestEqual(TEXT("Exact original material bytes after restart"),LexToString(FMD5Hash::HashFile(*MFile)),Before);
    TestFalse(TEXT("Owned function removed only after baseline verified"),IFileManager::Get().FileExists(*FFile));
    UMaterial* M=LoadObject<UMaterial>(nullptr,*MaterialPath);
    if(!TestNotNull(TEXT("Recovered native source loads"),M))return false;
    TestTrue(TEXT("Recovered root drives original Multiply"),M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression
        && M->GetExpressionInputForProperty(MP_EmissiveColor)->Expression->IsA<UMaterialExpressionMultiply>());
    int32 Calls=0;UMaterialExpressionScalarParameter* P=nullptr;
    for(UMaterialExpression* E:M->GetExpressionCollection().Expressions)
    {
        Calls+=E->IsA<UMaterialExpressionMaterialFunctionCall>()?1:0;
        if(auto* Parameter=Cast<UMaterialExpressionScalarParameter>(E))P=Parameter;
    }
    TestEqual(TEXT("No source call to removed function"),Calls,0);
    TestTrue(TEXT("Recovered authored comment layout is original"),M->GetExpressionCollection().EditorComments.Num()==1 && M->GetExpressionCollection().EditorComments[0]->MaterialExpressionEditorX==-100 && M->GetExpressionCollection().EditorComments[0]->SizeX==1000);
    TestTrue(TEXT("Recovered source parameter/default"),P&&P->ParameterName==TEXT("Intensity")&&P->DefaultValue==.1f);
    TStrongObjectPtr<UMaterialInstanceConstant> Instance(NewObject<UMaterialInstanceConstant>(GetTransientPackage()));
    Instance->SetParentEditorOnly(M);Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Intensity")),.8f);Instance->PostEditChange();
    float Value=0;TestTrue(TEXT("Recovered instance resolves parameter"),Instance->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Intensity")),Value));TestEqual(TEXT("Recovered instance override"),Value,.8f);
    M->PostEditChange();M->EnsureIsComplete();
#if ENGINE_MAJOR_VERSION==5 && ENGINE_MINOR_VERSION>=8
    TestFalse(TEXT("Recovered graph native compile"),M->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform));
#else
    TestFalse(TEXT("Recovered graph native compile"),M->IsCompilingOrHadCompileError(GMaxRHIFeatureLevel));
#endif
    TestEqual(TEXT("Recovered compile does not save source"),LexToString(FMD5Hash::HashFile(*MFile)),Before);
    M->GetOutermost()->SetDirtyFlag(false);
    AddInfo(TEXT("Independent-process native partial-publication recovery verified: ")+MaterialPath);
    return true;
}
#endif
