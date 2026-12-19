#include "VFXForgeMaterialExtractionJournal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeExtractionWriteLease.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
FString Root() { return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("VFXForge/ExtractionJournals"))); }
bool Under(FString Path, FString Parent)
{
    Path=FPaths::ConvertRelativePathToFull(Path); Parent=FPaths::ConvertRelativePathToFull(Parent);
    FPaths::NormalizeFilename(Path); FPaths::NormalizeDirectoryName(Parent); Parent+=TEXT("/");
    return FPaths::CollapseRelativeDirectories(Path) && Path.StartsWith(Parent,ESearchCase::IgnoreCase)
        && FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Path)
        && FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Parent);
}
FString Hash(const FString& Path)
{
    if (!IFileManager::Get().FileExists(*Path)) return FString();
    const FMD5Hash Digest=FMD5Hash::HashFile(*Path);
    return Digest.IsValid() ? LexToString(Digest) : FString();
}
bool MakeJournalError(const TCHAR* Code,const FString& Message,TSharedPtr<FJsonObject>& Out)
{
    Out=MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"),false);
    Out->SetStringField(TEXT("error_code"),Code); Out->SetStringField(TEXT("error_message"),Message); return false;
}
bool PackageFile(const FString& Package,FString& File)
{
    if(!Package.StartsWith(TEXT("/Game/"),ESearchCase::CaseSensitive) || !FPackageName::IsValidLongPackageName(Package) || Package.Contains(TEXT(".")))return false;
    File=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension()));
    return Under(File,FPaths::ProjectContentDir());
}
bool Write(const FString& Dir,const TSharedPtr<FJsonObject>& State)
{
    FString Json; auto Writer=TJsonWriterFactory<>::Create(&Json);
    if(!FJsonSerializer::Serialize(State.ToSharedRef(),Writer))return false;
    const FString Temp=Dir/TEXT("journal.json.tmp"), Final=Dir/TEXT("journal.json");
    return FFileHelper::SaveStringToFile(Json,*Temp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && IFileManager::Get().Move(*Final,*Temp,true,true);
}
bool Read(const FString& Dir,TSharedPtr<FJsonObject>& State,FString& Material,FString& Function)
{
    if(!Under(Dir,Root()))return false;
    FGuid Id;
    if(!FGuid::ParseExact(FPaths::GetCleanFilename(Dir),EGuidFormats::Digits,Id))return false;
    FString Json;
    if(!FFileHelper::LoadFileToString(Json,*(Dir/TEXT("journal.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),State) || !State.IsValid())return false;
    for (const TCHAR* Field : {TEXT("journal_id"),TEXT("project_dir"),TEXT("material_package"),TEXT("function_package"),TEXT("baseline_hash"),TEXT("material_payload_hash"),TEXT("function_payload_hash"),TEXT("state")})
    {
        FString Value;
        if(!State->TryGetStringField(Field,Value) || Value.IsEmpty())return false;
    }
    FString M,F;
    if(!State->TryGetStringField(TEXT("material_package"),M) || !State->TryGetStringField(TEXT("function_package"),F)
        || !PackageFile(M,Material) || !PackageFile(F,Function) || M.Equals(F,ESearchCase::IgnoreCase))return false;
    return State->GetStringField(TEXT("journal_id"))==Id.ToString(EGuidFormats::Digits)
        && State->GetStringField(TEXT("project_dir"))==FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
}
bool CopyVerified(const FString& Dest,const FString& Source,const FString& Expected,bool Replace)
{
    if(Expected.IsEmpty() || Hash(Source)!=Expected)return false;
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Dest),true);
    return IFileManager::Get().Copy(*Dest,*Source,Replace)==COPY_OK && Hash(Dest)==Expected;
}
bool PublishOne(const FString& Dest,const FString& Source,const FString& Expected,bool Replace,const FString& Id)
{
    const FString Temp=Dest+TEXT(".extraction-")+Id+TEXT(".tmp");
    if(IFileManager::Get().FileExists(*Temp))return false;
    if(!CopyVerified(Temp,Source,Expected,false))return false;
    return IFileManager::Get().Move(*Dest,*Temp,Replace,false) && Hash(Dest)==Expected;
}
}

bool FVFXForgeMaterialExtractionJournal::ValidateDiskPath(const FString& Path)
{
#if PLATFORM_WINDOWS
    if(Path.IsEmpty())return false;
    FString Current=FPaths::ConvertRelativePathToFull(Path);FPaths::NormalizeFilename(Current);
    if(!FPaths::CollapseRelativeDirectories(Current))return false;
    FPaths::NormalizeDirectoryName(Current);
    for(int32 Depth=0;Depth<128;++Depth)
    {
        const FString NativePath=(Current.Len()==2 && Current[1]==TCHAR(':')) ? Current+TEXT("/") : Current;
        const DWORD Attributes=GetFileAttributesW(*NativePath);
        if(Attributes==INVALID_FILE_ATTRIBUTES)
        {
            const DWORD LastError=GetLastError();
            if(LastError!=ERROR_FILE_NOT_FOUND && LastError!=ERROR_PATH_NOT_FOUND)return false;
        }
        else if((Attributes&FILE_ATTRIBUTE_REPARSE_POINT)!=0)return false;
        const FString Parent=FPaths::GetPath(Current);
        if(Parent.IsEmpty() || Parent==Current)return true;
        Current=Parent;
    }
    return false;
#else
    return false; // No verified non-Windows filesystem adapter for disk extraction.
#endif
}

bool FVFXForgeMaterialExtractionJournal::Prepare(const FString& M,const FString& F,
    const FString& StagedM,const FString& StagedF,FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    Dir.Reset(); FString Material,Function;
    if(!PackageFile(M,Material)||!PackageFile(F,Function)||M.Equals(F,ESearchCase::IgnoreCase)
        ||!Under(StagedM,FPaths::ProjectSavedDir())||!Under(StagedF,FPaths::ProjectSavedDir()))
        return MakeJournalError(TEXT("EXTRACTION_JOURNAL_PATH_REFUSED"),TEXT("Use two distinct /Game/ packages and staged payloads in this project's Saved folder."),Out);
    if(Hash(Material).IsEmpty()||IFileManager::Get().IsReadOnly(*Material)||!Hash(Function).IsEmpty())
        return MakeJournalError(TEXT("EXTRACTION_JOURNAL_TARGET_REFUSED"),TEXT("Source must exist and be writable; function must be new."),Out);
    for(const auto& Target:{Material,Function})
        for(const TCHAR* Extension:{TEXT("uexp"),TEXT("ubulk"),TEXT("uptnl")})
            if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(Target,Extension)))
                return MakeJournalError(TEXT("EXTRACTION_MULTIFILE_PACKAGE_UNSUPPORTED"),TEXT("Sidecar package files require a verified multi-file adapter."),Out);
    const FString Id=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    Dir=Root()/Id;
    if(!IFileManager::Get().MakeDirectory(*Dir,true))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Cannot reserve journal directory."),Out);
    auto State=MakeShared<FJsonObject>();
    State->SetStringField(TEXT("journal_id"),Id); State->SetStringField(TEXT("project_dir"),FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
    State->SetStringField(TEXT("material_package"),M); State->SetStringField(TEXT("function_package"),F);
    State->SetStringField(TEXT("baseline_hash"),Hash(Material)); State->SetStringField(TEXT("material_payload_hash"),Hash(StagedM)); State->SetStringField(TEXT("function_payload_hash"),Hash(StagedF));
    State->SetStringField(TEXT("state"),TEXT("preparing"));
    if(!Write(Dir,State)
        || !CopyVerified(Dir/TEXT("material.before"),Material,State->GetStringField(TEXT("baseline_hash")),false)
        || !CopyVerified(Dir/TEXT("material.payload"),StagedM,State->GetStringField(TEXT("material_payload_hash")),false)
        || !CopyVerified(Dir/TEXT("function.payload"),StagedF,State->GetStringField(TEXT("function_payload_hash")),false))
        return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Backup or payload staging failed; targets were not published."),Out);
    State->SetStringField(TEXT("state"),TEXT("prepared"));
    if(!Write(Dir,State))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Prepared checkpoint could not be persisted."),Out);
    Out=State; Out->SetBoolField(TEXT("success"),true); Out->SetStringField(TEXT("journal_directory"),Dir); return true;
}

bool FVFXForgeMaterialExtractionJournal::Publish(const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    FVFXForgeExtractionWriteLease Lease;FString Code,Message;
    if(!Lease.Acquire(Code,Message))return MakeJournalError(*Code,Message,Out);
    return PublishWithLease(Lease,Dir,Out);
}
bool FVFXForgeMaterialExtractionJournal::PublishWithLease(const FVFXForgeExtractionWriteLease& Lease,const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread()||!Lease.IsHeld())return MakeJournalError(TEXT("EXTRACTION_WRITE_LEASE_REQUIRED"),TEXT("Publication requires the active write lease."),Out);
    TSharedPtr<FJsonObject> State; FString M,F;
    if(!Read(Dir,State,M,F))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_INVALID"),TEXT("Journal identity/path is invalid."),Out);
    if(State->GetStringField(TEXT("state"))!=TEXT("prepared") || Hash(M)!=State->GetStringField(TEXT("baseline_hash")) || !Hash(F).IsEmpty())
        return MakeJournalError(TEXT("EXTRACTION_DISK_CHECKPOINT_CHANGED"),TEXT("Source bytes changed, function collided, or journal is not prepared."),Out);
    State->SetStringField(TEXT("state"),TEXT("publishing_function"));
    if(!Write(Dir,State))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Write-ahead checkpoint failed; no publication attempted."),Out);
    const FString Id=State->GetStringField(TEXT("journal_id"));
    if(!PublishOne(F,Dir/TEXT("function.payload"),State->GetStringField(TEXT("function_payload_hash")),false,Id))
        return MakeJournalError(TEXT("EXTRACTION_FUNCTION_PUBLISH_FAILED"),TEXT("Function publication failed. Inspect journal and recover; do not assume no partial bytes."),Out);
    State->SetStringField(TEXT("state"),TEXT("publishing_material"));
    if(!Write(Dir,State)||Hash(M)!=State->GetStringField(TEXT("baseline_hash"))
        || !PublishOne(M,Dir/TEXT("material.payload"),State->GetStringField(TEXT("material_payload_hash")),true,Id))
        return MakeJournalError(TEXT("EXTRACTION_PARTIAL_PUBLICATION"),TEXT("Function may be published but material publication failed. Restore in-memory state and recover this journal."),Out);
    State->SetStringField(TEXT("state"),TEXT("published"));
    if(!Write(Dir,State))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Both payloads published but final receipt failed; recover/inspect journal, not success."),Out);
    Out=State; Out->SetBoolField(TEXT("success"),true); Out->SetBoolField(TEXT("two_file_atomic"),false); return true;
}

bool FVFXForgeMaterialExtractionJournal::Recover(const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    FVFXForgeExtractionWriteLease Lease;FString Code,Message;
    if(!Lease.Acquire(Code,Message))return MakeJournalError(*Code,Message,Out);
    return RecoverWithLease(Lease,Dir,Out);
}
bool FVFXForgeMaterialExtractionJournal::RecoverWithLease(const FVFXForgeExtractionWriteLease& Lease,const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread()||!Lease.IsHeld())return MakeJournalError(TEXT("EXTRACTION_WRITE_LEASE_REQUIRED"),TEXT("Recovery requires the active write lease."),Out);
    TSharedPtr<FJsonObject> State; FString M,F;
    if(!Read(Dir,State,M,F))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_INVALID"),TEXT("Journal identity/path is invalid."),Out);
    const FString Before=State->GetStringField(TEXT("baseline_hash")), NewM=State->GetStringField(TEXT("material_payload_hash")), NewF=State->GetStringField(TEXT("function_payload_hash"));
    const FString CurrentM=Hash(M),CurrentF=Hash(F);
    if((CurrentM!=Before && CurrentM!=NewM) || (!CurrentF.IsEmpty() && CurrentF!=NewF))
        return MakeJournalError(TEXT("EXTRACTION_RECOVERY_EXTERNAL_CHANGE"),TEXT("Target bytes are neither baseline nor owned payload; refuses overwriting external work."),Out);
    if(Hash(Dir/TEXT("material.before"))!=Before)
        return MakeJournalError(TEXT("EXTRACTION_RECOVERY_BACKUP_INVALID"),TEXT("Backup hash failed; no restoration attempted."),Out);
    State->SetStringField(TEXT("state"),TEXT("recovering"));
    if(!Write(Dir,State))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Recovery write-ahead checkpoint failed."),Out);
    if(CurrentM!=Before && !PublishOne(M,Dir/TEXT("material.before"),Before,true,State->GetStringField(TEXT("journal_id"))+TEXT("-restore")))
        return MakeJournalError(TEXT("EXTRACTION_RECOVERY_FAILED"),TEXT("Material restore failed; function retained to avoid dangling reference."),Out);
    if(Hash(M)!=Before)return MakeJournalError(TEXT("EXTRACTION_RECOVERY_FAILED"),TEXT("Material baseline hash did not verify."),Out);
    if(!CurrentF.IsEmpty() && !IFileManager::Get().Delete(*F,false,false))
        return MakeJournalError(TEXT("EXTRACTION_RECOVERY_FAILED"),TEXT("Material restored but owned function could not be removed; journal retained."),Out);
    State->SetStringField(TEXT("state"),TEXT("recovered"));
    if(!Write(Dir,State))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_WRITE_FAILED"),TEXT("Recovery completed but final receipt failed."),Out);
    Out=State;Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("disk_recovered"),Hash(M)==Before && Hash(F).IsEmpty());return true;
}

bool FVFXForgeMaterialExtractionJournal::Inspect(const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    FString M,F;TSharedPtr<FJsonObject> State;
    if(!Read(Dir,State,M,F))return MakeJournalError(TEXT("EXTRACTION_JOURNAL_INVALID"),TEXT("Journal identity/path is invalid."),Out);
    Out=State;Out->SetBoolField(TEXT("success"),true);
    Out->SetStringField(TEXT("current_material_hash"),Hash(M));Out->SetStringField(TEXT("current_function_hash"),Hash(F));
    Out->SetBoolField(TEXT("baseline_backup_valid"),Hash(Dir/TEXT("material.before"))==State->GetStringField(TEXT("baseline_hash")));
    Out->SetBoolField(TEXT("material_package_loaded"),FindPackage(nullptr,*State->GetStringField(TEXT("material_package")))!=nullptr);
    Out->SetBoolField(TEXT("function_package_loaded"),FindPackage(nullptr,*State->GetStringField(TEXT("function_package")))!=nullptr);
    return true;
}

bool FVFXForgeMaterialExtractionJournal::RecoverUnloaded(const FString& Dir,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread())return MakeJournalError(TEXT("GAME_THREAD_REQUIRED"),TEXT("Recovery requires the editor game thread."),Out);
    if(!Inspect(Dir,Out))return false;
    if(Out->GetBoolField(TEXT("material_package_loaded"))||Out->GetBoolField(TEXT("function_package_loaded")))
        return MakeJournalError(TEXT("EXTRACTION_RECOVERY_PACKAGE_LOADED"),TEXT("Recovery will not replace files underneath loaded packages. Restart the owning test Editor and recover before opening these assets."),Out);
    return Recover(Dir,Out);
}
