#include "VFXForgeMaterialExtractionCommit.h"
#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "VFXForgeExtractionWriteLease.h"
#include "VFXForgeVisualProbeOperations.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/SecureHash.h"
#include "HAL/FileManager.h"
#include "RHIGlobals.h"
#include "Runtime/Launch/Resources/Version.h"

namespace
{
#if WITH_DEV_AUTOMATION_TESTS
bool bPublicationFailureForTest=false;
bool bStagingFailureForTest=false;
bool bRecoveryFailureForTest=false;
bool bDeferredRecoveryForTest=false;
#endif
bool CommitError(const FString& Code,const FString& Message,TSharedPtr<FJsonObject>& Out)
{
    Out=MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"),false);
    Out->SetBoolField(TEXT("saved"),false); Out->SetStringField(TEXT("error_code"),Code);
    Out->SetStringField(TEXT("error_message"),Message); return false;
}
FString DiskHash(const FString& File)
{ return IFileManager::Get().FileExists(*File) ? LexToString(FMD5Hash::HashFile(*File)) : FString(); }
bool Healthy(UMaterial& M)
{
    M.PostEditChange(); M.EnsureIsComplete();
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    return !M.IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
#else
    return !M.IsCompilingOrHadCompileError(GMaxRHIFeatureLevel);
#endif
}
struct FNodeRestore
{
    UMaterialExpression* Node=nullptr;
    TArray<FExpressionInput> Inputs;
    int32 X=0,Y=0;
    bool Collapsed=false;
};
struct FCommentRestore
{
    UMaterialExpressionComment* Node=nullptr;
    int32 X=0,Y=0,Width=0,Height=0;
};
}

#if WITH_DEV_AUTOMATION_TESTS
void FVFXForgeMaterialExtractionCommit::SetPublicationFailureForTest(bool bEnabled)
{
    check(IsInGameThread()); bPublicationFailureForTest=bEnabled;
}
void FVFXForgeMaterialExtractionCommit::SetStagingFailureForTest(bool bEnabled)
{ check(IsInGameThread());bStagingFailureForTest=bEnabled; }
void FVFXForgeMaterialExtractionCommit::SetRecoveryFailureForTest(bool bEnabled)
{ check(IsInGameThread());bRecoveryFailureForTest=bEnabled; }
void FVFXForgeMaterialExtractionCommit::SetDeferredRecoveryForTest(bool bEnabled)
{ check(IsInGameThread());bDeferredRecoveryForTest=bEnabled; }
#endif

bool FVFXForgeMaterialExtractionCommit::Commit(UMaterial& Source,const FVFXForgeFunctionExtractionPlan& Plan,
    FVFXForgeFunctionExtractionPreview& Preview,const FString& PlanId,TSharedPtr<FJsonObject>& Out)
{
    FString Code,Message;
    if(!IsInGameThread())return CommitError(TEXT("GAME_THREAD_REQUIRED"),TEXT("Extraction commit requires the editor game thread."),Out);
    FVFXForgeExtractionWriteLease Lease;
    if(!Lease.Acquire(Code,Message))return CommitError(Code,Message,Out);
    if(!FVFXForgeMaterialFunctionExtraction::ValidateApproval(Source,Plan,Preview,PlanId,Code,Message))
        return CommitError(Code,Message,Out);
    UPackage* SourcePackage=Source.GetOutermost();
    const FString SourceName=SourcePackage->GetName();
    const FString SourceFile=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(SourceName,FPackageName::GetAssetPackageExtension()));
    const FString FunctionFile=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Plan.DestinationPackage,FPackageName::GetAssetPackageExtension()));
    const FString BeforeHash=DiskHash(SourceFile);
    if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(SourceFile)
        || !FVFXForgeMaterialExtractionJournal::ValidateDiskPath(FunctionFile)
        || !FVFXForgeMaterialExtractionJournal::ValidateDiskPath(FPaths::ProjectSavedDir()))
        return CommitError(TEXT("EXTRACTION_DISK_PATH_UNSAFE"),TEXT("Source, destination and staging ancestors must not contain reparse points or uninspectable paths."),Out);
    if(!SourceName.StartsWith(TEXT("/Game/")) || BeforeHash.IsEmpty() || SourcePackage->IsDirty()
        || IFileManager::Get().IsReadOnly(*SourceFile))
        return CommitError(TEXT("EXTRACTION_SOURCE_DISK_NOT_READY"),TEXT("Source must be a saved clean writable project Material before extraction."),Out);
    if(Plan.BaselineDiskHash.IsEmpty() || BeforeHash!=Plan.BaselineDiskHash)
        return CommitError(TEXT("EXTRACTION_DISK_CHECKPOINT_CHANGED"),TEXT("Source disk bytes differ from the staged baseline; reload/reinspect and start a new edit session."),Out);
    if(FindPackage(nullptr,*Plan.DestinationPackage) || !DiskHash(FunctionFile).IsEmpty())
        return CommitError(TEXT("EXTRACTION_DESTINATION_EXISTS"),TEXT("Function destination collided after approval."),Out);
    if(!GEditor)return CommitError(TEXT("EXTRACTION_EDITOR_UNAVAILABLE"),TEXT("Editor ownership checks are unavailable."),Out);
    for(UObject* Edited:GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->GetAllEditedAssets())
        if(Edited && Edited->GetOutermost()==SourcePackage)
            return CommitError(TEXT("EXTRACTION_ASSET_EDITOR_OPEN"),TEXT("Close the target asset editor before committing structural extraction."),Out);
    for(const auto& Target:{SourceFile,FunctionFile})
        for(const TCHAR* Extension:{TEXT("uexp"),TEXT("ubulk"),TEXT("uptnl")})
            if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(Target,Extension)))
                return CommitError(TEXT("EXTRACTION_MULTIFILE_PACKAGE_UNSUPPORTED"),TEXT("Multi-file package commit is not supported."),Out);

    const auto OldCollection=Source.GetExpressionCollection();
    TArray<FCommentRestore> CommentRestores;
    for(UMaterialExpressionComment* C:OldCollection.EditorComments)
        CommentRestores.Add({C,C->MaterialExpressionEditorX,C->MaterialExpressionEditorY,C->SizeX,C->SizeY});
    TArray<FNodeRestore> Restores; TArray<TStrongObjectPtr<UMaterialExpression>> Retained;
    TMap<FGuid,UMaterialExpression*> Originals;
    for(UMaterialExpression* E:OldCollection.Expressions)
    {
        Retained.Emplace(E); Originals.Add(E->MaterialExpressionGuid,E);
        FNodeRestore R; R.Node=E; R.X=E->MaterialExpressionEditorX;R.Y=E->MaterialExpressionEditorY;R.Collapsed=E->bCollapsed;
        for(int32 I=0;FExpressionInput* Input=E->GetInput(I);++I)R.Inputs.Add(*Input);
        Restores.Add(MoveTemp(R));
    }
    TMap<int32,FExpressionInput> RootInputs;
    for(int32 P=0;P<int32(MP_MAX);++P)if(auto* Input=Source.GetExpressionInputForProperty(EMaterialProperty(P)))RootInputs.Add(P,*Input);
    const int32 OldRootX=Source.EditorX,OldRootY=Source.EditorY;
    TStrongObjectPtr<UPackage> FunctionPackage(CreatePackage(*Plan.DestinationPackage));
    FunctionPackage->MarkAsFullyLoaded();
    TStrongObjectPtr<UMaterialFunction> Function(DuplicateObject<UMaterialFunction>(Preview.Function.Get(),FunctionPackage.Get(),
        FName(*FPackageName::GetLongPackageAssetName(Plan.DestinationPackage))));
    Function->ClearFlags(RF_Transient);Function->SetFlags(RF_Public|RF_Standalone|RF_Transactional);
    for(UMaterialExpression* E:Function->GetExpressionCollection().Expressions){E->Material=nullptr;E->Function=Function.Get();E->ClearFlags(RF_Transient);}
    TArray<UMaterialExpression*> Added;
    FString Journal;
    auto RestoreMemory=[&]()
    {
        Source.GetExpressionCollection()=OldCollection;
        for(const auto& R:CommentRestores)
        {R.Node->MaterialExpressionEditorX=R.X;R.Node->MaterialExpressionEditorY=R.Y;R.Node->SizeX=R.Width;R.Node->SizeY=R.Height;}
        for(const auto& R:Restores)
        {
            R.Node->MaterialExpressionEditorX=R.X;R.Node->MaterialExpressionEditorY=R.Y;R.Node->bCollapsed=R.Collapsed;
            for(int32 I=0;I<R.Inputs.Num();++I)if(auto* Input=R.Node->GetInput(I))*Input=R.Inputs[I];
        }
        for(const auto& Pair:RootInputs)if(auto* Input=Source.GetExpressionInputForProperty(EMaterialProperty(Pair.Key)))*Input=Pair.Value;
        Source.EditorX=OldRootX;Source.EditorY=OldRootY;
        Healthy(Source);SourcePackage->SetDirtyFlag(false);
        for(UMaterialExpression* E:Added)E->ClearFlags(RF_Public|RF_Standalone);
        return FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(Source)==Plan.BaselineFingerprint;
    };
    auto Fail=[&](const FString& C,const FString& M)
    {
        Preview.ApprovedCheckpoint.Reset();Preview.ApprovedMaterialPlanId.Reset();
        if(Preview.Report.IsValid())Preview.Report->SetBoolField(TEXT("candidate_approved"),false);
        const bool MemoryRecovered=RestoreMemory();
        TSharedPtr<FJsonObject> Recovery;
        bool DiskRecovered=false;
#if WITH_DEV_AUTOMATION_TESTS
        if(bDeferredRecoveryForTest && !Journal.IsEmpty())
        {
            Recovery=MakeShared<FJsonObject>();Recovery->SetBoolField(TEXT("success"),false);
            Recovery->SetStringField(TEXT("error_code"),TEXT("EXTRACTION_FIXTURE_RECOVERY_DEFERRED"));
        }
        else
#endif
        DiskRecovered=Journal.IsEmpty() ? DiskHash(SourceFile)==BeforeHash && DiskHash(FunctionFile).IsEmpty()
            : FVFXForgeMaterialExtractionJournal::RecoverWithLease(Lease,Journal,Recovery);
        if(DiskRecovered) {Function->ClearFlags(RF_Public|RF_Standalone);FunctionPackage->SetDirtyFlag(false);}
        CommitError(C,M,Out);
        Out->SetBoolField(TEXT("memory_recovered"),MemoryRecovered);Out->SetBoolField(TEXT("disk_recovered"),DiskRecovered);
        Out->SetStringField(TEXT("journal_directory"),Journal);
        if(!Journal.IsEmpty())Out->SetStringField(TEXT("journal_id"),FPaths::GetCleanFilename(Journal));
        if(Recovery.IsValid())Out->SetObjectField(TEXT("recovery"),Recovery);
        return false;
    };

    TMap<FGuid,UMaterialExpression*> Applied;
    // Native PostInitProperties propagates RF_Transient from the preview Function to EditorOnlyData.
    // Clearing only the duplicated root flag leaves that required owned subobject excluded from SavePackage.
    auto* EditorData=Function->GetEditorOnlyData();
    if(!EditorData || EditorData->GetOuter()!=Function.Get())
        return Fail(TEXT("EXTRACTION_EDITOR_DATA_INVALID"),TEXT("Function editor-only data must be owned by the new persistent Function."));
    EditorData->ClearFlags(RF_Transient);
    UMaterialExpressionMaterialFunctionCall* AppliedCall=nullptr;
    UMaterialExpressionMaterialFunctionCall* CandidateCall=nullptr;
    for(UMaterialExpression* Candidate:Preview.Material->GetExpressionCollection().Expressions)
    {
        UMaterialExpression* E=Originals.FindRef(Candidate->MaterialExpressionGuid);
        if(!E)
        {
            CandidateCall=Cast<UMaterialExpressionMaterialFunctionCall>(Candidate);
            if(!CandidateCall || AppliedCall)return Fail(TEXT("EXTRACTION_APPLY_UNSUPPORTED"),TEXT("Candidate contains an unexpected added node."));
            AppliedCall=NewObject<UMaterialExpressionMaterialFunctionCall>(&Source);
            AppliedCall->Material=&Source;AppliedCall->MaterialExpressionGuid=Candidate->MaterialExpressionGuid;
            if(!AppliedCall->SetMaterialFunction(Function.Get()))return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Published Function interface could not be resolved."));
            E=AppliedCall;Added.Add(E);
        }
        Applied.Add(Candidate->MaterialExpressionGuid,E);
        E->MaterialExpressionEditorX=Candidate->MaterialExpressionEditorX;E->MaterialExpressionEditorY=Candidate->MaterialExpressionEditorY;E->bCollapsed=Candidate->bCollapsed;
    }
    if(!AppliedCall || !CandidateCall)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Exactly one replacement call is required."));
    for(UMaterialExpression* Candidate:Preview.Material->GetExpressionCollection().Expressions)
    {
        UMaterialExpression* E=Applied[Candidate->MaterialExpressionGuid];
        if(E==AppliedCall)
        {
            for(auto& Pin:AppliedCall->FunctionInputs)
            {
                const auto* Was=CandidateCall->FunctionInputs.FindByPredicate([&](const FFunctionExpressionInput& X){
                    return X.ExpressionInput && Pin.ExpressionInput && X.ExpressionInput->SortPriority==Pin.ExpressionInput->SortPriority;});
                if(!Was)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Function input sort identity differs from candidate."));
                Pin.Input=Was->Input;
                if(Pin.Input.Expression)Pin.Input.Expression=Applied.FindRef(Pin.Input.Expression->MaterialExpressionGuid);
                if(Was->Input.Expression && !Pin.Input.Expression)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Function argument is not in the applied source graph."));
            }
        }
        else for(int32 I=0;auto* Input=E->GetInput(I);++I)
        {
            const auto* Was=Candidate->GetInput(I);
            if(!Was)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Native consumer input differs from candidate."));
            *Input=*Was;if(Input->Expression)Input->Expression=Applied.FindRef(Input->Expression->MaterialExpressionGuid);
            if(Was->Expression && !Input->Expression)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Native consumer source did not resolve."));
        }
    }
    Source.GetExpressionCollection().Expressions.Reset();
    for(UMaterialExpression* Candidate:Preview.Material->GetExpressionCollection().Expressions)Source.GetExpressionCollection().AddExpression(Applied[Candidate->MaterialExpressionGuid]);
    for(const auto& Pair:RootInputs)
    {
        auto* Input=Source.GetExpressionInputForProperty(EMaterialProperty(Pair.Key));
        const auto* Was=Preview.Material->GetExpressionInputForProperty(EMaterialProperty(Pair.Key));
        *Input=*Was;if(Input->Expression)Input->Expression=Applied.FindRef(Input->Expression->MaterialExpressionGuid);
        if(Was->Expression&&!Input->Expression)return Fail(TEXT("EXTRACTION_FUNCTION_LINK_FAILED"),TEXT("Material root source did not resolve."));
    }
    for(UMaterialExpressionComment* Candidate:Preview.Material->GetExpressionCollection().EditorComments)
    {
        const auto* Original=CommentRestores.FindByPredicate([&](const FCommentRestore& R){return R.Node->MaterialExpressionGuid==Candidate->MaterialExpressionGuid;});
        if(!Original)return Fail(TEXT("EXTRACTION_COMMENT_LINK_FAILED"),TEXT("Candidate comment identity no longer matches the original source."));
        Original->Node->MaterialExpressionEditorX=Candidate->MaterialExpressionEditorX;Original->Node->MaterialExpressionEditorY=Candidate->MaterialExpressionEditorY;
        Original->Node->SizeX=Candidate->SizeX;Original->Node->SizeY=Candidate->SizeY;
    }
    Source.EditorX=Preview.Material->EditorX;Source.EditorY=Preview.Material->EditorY;
    if(!Healthy(Source))return Fail(TEXT("EXTRACTION_APPLIED_COMPILE_FAILED"),TEXT("Real source graph failed native compilation; restored baseline."));
    // The asset application must preserve the preview's shader behavior, not merely compile.
    TStrongObjectPtr<UMaterial> AppliedPreview(DuplicateObject<UMaterial>(&Source,GetTransientPackage()));
    AppliedPreview->ClearFlags(RF_Public|RF_Standalone);AppliedPreview->SetFlags(RF_Transient);Healthy(*AppliedPreview.Get());
    TSharedPtr<FJsonObject> Comparison;
    if(!FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(*Preview.Material.Get(),*AppliedPreview.Get(),Comparison)
        || !Comparison->GetBoolField(TEXT("equivalent")))
        return Fail(TEXT("EXTRACTION_APPLIED_APPEARANCE_DIFFERENT"),TEXT("Real graph application differs from the approved candidate."));

    const FString Stage=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("VFXForge/ExtractionStaging")/FGuid::NewGuid().ToString(EGuidFormats::Digits));
    IFileManager::Get().MakeDirectory(*Stage,true);
    if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Stage))
        return Fail(TEXT("EXTRACTION_DISK_PATH_UNSAFE"),TEXT("Staging path changed or resolves through a reparse point."));
    FString StagedM=Stage/TEXT("material.uasset"); const FString StagedF=Stage/TEXT("function.uasset");
    FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
#if WITH_DEV_AUTOMATION_TESTS
    if(bStagingFailureForTest)
    {
        // Owned regular file blocks the parent-directory path; native SavePackage still runs.
        const FString BlockedParent=Stage/TEXT("blocked-parent");
        if(!FFileHelper::SaveStringToFile(TEXT("owned-staging-parent-blocker"),*BlockedParent))
            return Fail(TEXT("EXTRACTION_FIXTURE_SETUP_FAILED"),TEXT("Could not create the owned native-save fault obstacle."));
        StagedM=BlockedParent/TEXT("material.uasset");
    }
#endif
    if(!UPackage::SavePackage(FunctionPackage.Get(),Function.Get(),*StagedF,Save)
        || !UPackage::SavePackage(SourcePackage,&Source,*StagedM,Save))
        return Fail(TEXT("EXTRACTION_STAGING_SAVE_FAILED"),TEXT("Native staging save failed; no target publication was requested."));
    for(const auto& Payload:{StagedM,StagedF})
        for(const TCHAR* Extension:{TEXT("uexp"),TEXT("ubulk"),TEXT("uptnl")})
            if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(Payload,Extension)))
                return Fail(TEXT("EXTRACTION_MULTIFILE_PACKAGE_UNSUPPORTED"),TEXT("Native staging produced sidecars; publication refused instead of dropping required files."));
    if(DiskHash(SourceFile)!=BeforeHash)return Fail(TEXT("EXTRACTION_DISK_CHECKPOINT_CHANGED"),TEXT("Source disk bytes changed during staging."));
    TSharedPtr<FJsonObject> Receipt;
    if(!FVFXForgeMaterialExtractionJournal::Prepare(SourceName,Plan.DestinationPackage,StagedM,StagedF,Journal,Receipt))
    {
        Receipt->TryGetStringField(TEXT("error_code"),Code);Receipt->TryGetStringField(TEXT("error_message"),Message);
        return Fail(Code,Message);
    }
    FString TestBlocker;
#if WITH_DEV_AUTOMATION_TESTS
    if(bPublicationFailureForTest || bRecoveryFailureForTest || bDeferredRecoveryForTest)
    {
        TestBlocker=SourceFile+TEXT(".extraction-")+FPaths::GetCleanFilename(Journal)+TEXT(".tmp");
        FFileHelper::SaveStringToFile(TEXT("owned-test-publication-blocker"),*TestBlocker);
        if(bRecoveryFailureForTest)FFileHelper::SaveStringToFile(TEXT("owned-test-corrupted-backup"),*(Journal/TEXT("material.before")));
    }
#endif
    if(!FVFXForgeMaterialExtractionJournal::PublishWithLease(Lease,Journal,Receipt))
    {
        Receipt->TryGetStringField(TEXT("error_code"),Code);Receipt->TryGetStringField(TEXT("error_message"),Message);
        if(!TestBlocker.IsEmpty())IFileManager::Get().Delete(*TestBlocker);
        return Fail(Code,Message);
    }
    SourcePackage->SetDirtyFlag(false);FunctionPackage->SetDirtyFlag(false);
    Preview.ApprovedCheckpoint.Reset();Preview.ApprovedMaterialPlanId.Reset();
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("saved"),true);
    Out->SetStringField(TEXT("material_path"),Source.GetPathName());Out->SetStringField(TEXT("function_path"),Function->GetPathName());
    Out->SetStringField(TEXT("journal_directory"),Journal);Out->SetBoolField(TEXT("two_file_atomic"),false);
    Out->SetStringField(TEXT("journal_id"),FPaths::GetCleanFilename(Journal));
    Out->SetBoolField(TEXT("reopen_verified"),false);Out->SetObjectField(TEXT("applied_appearance"),Comparison);
    Out->SetObjectField(TEXT("disk_publication"),Receipt);
    return true;
}
