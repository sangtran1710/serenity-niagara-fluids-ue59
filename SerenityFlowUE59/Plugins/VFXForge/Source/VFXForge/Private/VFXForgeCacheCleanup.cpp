#include "VFXForgeCacheCleanup.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeSceneOperations.h"
#include "VFXForgeReviewLabBridge.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
TAtomic<bool> Running(false), Cancel(false);
TFuture<VFXForgeCacheCleanup::FResult> Work;
FTSTicker::FDelegateHandle Poll;
TWeakPtr<SNotificationItem> Notice;

FString Absolute(FString Path)
{
    Path=FPaths::ConvertRelativePathToFull(Path);
    FPaths::NormalizeDirectoryName(Path);FPaths::CollapseRelativeDirectories(Path);return Path;
}
bool NoLinks(FString Path)
{
    Path=Absolute(Path);
    while(!Path.IsEmpty())
    {
#if PLATFORM_WINDOWS
        const DWORD Attributes=GetFileAttributesW(*Path);
        if(Attributes!=INVALID_FILE_ATTRIBUTES&&(Attributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
#else
        if(FPlatformFileManager::Get().GetPlatformFile().IsSymlink(*Path)!=ESymlinkResult::NonSymlink)return false;
#endif
        const FString Parent=FPaths::GetPath(Path);if(Parent==Path)break;Path=Parent;
    }
    return true;
}
bool Inside(const FString& Path,const FString& Root)
{
    const FString Full=Absolute(Path);
    return (Full==Root||FPaths::IsUnderDirectory(Full,Root))&&NoLinks(Full);
}
bool ProtectedDirectory(const FString& Name)
{
    for(const TCHAR* Protected:{TEXT("Backups"),TEXT("Backup"),TEXT("Checkpoints"),TEXT("SourceArt"),TEXT("Source"),TEXT("Bakes")})
        if(Name.Equals(Protected,ESearchCase::IgnoreCase))return true;
    return false;
}
bool CacheFile(const FString& Path)
{
    const FString Extension=FPaths::GetExtension(Path).ToLower();
    static const TSet<FString> Extensions={TEXT("png"),TEXT("jpg"),TEXT("jpeg"),TEXT("exr"),TEXT("bmp"),TEXT("tga"),TEXT("webp"),TEXT("mp4"),TEXT("mov"),TEXT("avi"),TEXT("json"),TEXT("jsonl"),TEXT("log"),TEXT("txt"),TEXT("tmp"),TEXT("pending"),TEXT("py"),TEXT("pyc")};
    return Extensions.Contains(Extension);
}
void Skip(VFXForgeCacheCleanup::FResult& Result,const FString& Path,const TCHAR* Reason)
{
    ++Result.Skipped;if(Result.Issues.Num()<20)Result.Issues.Add(FString(Reason)+TEXT(": ")+Path);
}
// Enumerate one level at a time: recursive OS traversal could follow a junction
// before the containment check. Only delete individual checked files/empty dirs.
void CleanTree(const FString& Directory,const FString& Root,const FString& Index,VFXForgeCacheCleanup::FResult& Result,int32& Visited,int32 Depth=0)
{
    auto& FS=FPlatformFileManager::Get().GetPlatformFile();
    if(Cancel.Load()||Depth>64||Visited>=100000||!Inside(Directory,Root)){Skip(Result,Directory,TEXT("Cancelled, traversal limit or unsafe path"));return;}
    TArray<TPair<FString,bool>> Children;
    FS.IterateDirectory(*Directory,[&](const TCHAR* Path,bool IsDirectory){Children.Emplace(Path,IsDirectory);return Children.Num()<100001;});
    for(const auto& Child:Children)
    {
        if(Cancel.Load()||++Visited>100000){Skip(Result,Directory,TEXT("Cancelled or traversal limit"));return;}
        const FString Path=Absolute(Child.Key);
        if(!Inside(Path,Root)){Skip(Result,Path,TEXT("Linked or unsafe path"));continue;}
        const FString Name=FPaths::GetCleanFilename(Path);
        if(Path==Index||Name==TEXT(".allocation.lock"))continue;
        if(Child.Value)
        {
            if(ProtectedDirectory(Name)){Skip(Result,Path,TEXT("Protected source/backup directory"));continue;}
            CleanTree(Path,Root,Index,Result,Visited,Depth+1);
            if(Inside(Path,Root))FS.DeleteDirectory(*Path); // Empty only; never recursive.
        }
        else
        {
            if(!CacheFile(Path)){Skip(Result,Path,TEXT("Not a generated cache file type"));continue;}
            const int64 Bytes=FS.FileSize(*Path);
            if(Bytes>=0&&Inside(Path,Root)&&FS.DeleteFile(*Path)){++Result.DeletedFiles;Result.DeletedBytes+=Bytes;}
            else Skip(Result,Path,TEXT("Locked, changed or unreadable file"));
        }
    }
}
void CleanRoot(const FString& Directory,const FString& Saved,bool CaptureIndex,VFXForgeCacheCleanup::FResult& Result,int32& Visited)
{
    auto& FS=FPlatformFileManager::Get().GetPlatformFile();const FString Root=Absolute(Directory);
    if(!Inside(Root,Saved)){Skip(Result,Root,TEXT("Linked or unsafe cache root"));return;}
    if(!FS.DirectoryExists(*Root))return;
    const FString LockPath=Root/TEXT(".allocation.lock");
    if(FS.FileExists(*LockPath)){Skip(Result,Root,TEXT("Active or retained writer lock"));return;}
    TUniquePtr<FArchive> Lock(IFileManager::Get().CreateFileWriter(*LockPath,FILEWRITE_NoReplaceExisting));
    if(!Lock){Skip(Result,Root,TEXT("Cache root is busy"));return;}
    const FString Index=CaptureIndex?Root/TEXT("captures.json"):FString();TSharedPtr<FJsonObject> Rows;
    if(CaptureIndex&&FS.FileExists(*Index))
    {
        FString Text;const TArray<TSharedPtr<FJsonValue>>* Captures=nullptr;
        if(!FFileHelper::LoadFileToString(Text,*Index)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Rows)||!Rows||!Rows->TryGetArrayField(TEXT("captures"),Captures))
        {Skip(Result,Index,TEXT("Capture index invalid; cache root retained"));Lock.Reset();FS.DeleteFile(*LockPath);return;}
    }
    CleanTree(Root,Root,Index,Result,Visited);
    if(Rows)
    {
        for(const auto& Value:Rows->GetArrayField(TEXT("captures")))
        {
            auto Row=Value->AsObject();FString Folder;
            if(!Row||!Row->TryGetStringField(TEXT("directory"),Folder)||Folder.Contains(TEXT("/"))||Folder.Contains(TEXT("\\"))||Folder==TEXT(".."))continue;
            if(!FS.DirectoryExists(*(Root/Folder)))
            {Row->SetStringField(TEXT("status"),TEXT("cache_deleted"));Row->SetStringField(TEXT("cache_deleted_at_utc"),FDateTime::UtcNow().ToIso8601());}
        }
        // Keep identity/number high-water marks; deleting media must not cause
        // capture ID reuse or resurrect stale Review Lab references.
        if(!VFXForgeCaptureNaming::SaveJson(Index,Rows.ToSharedRef()))Skip(Result,Index,TEXT("Could not update capture index"));
    }
    Lock.Reset();if(Inside(LockPath,Root))FS.DeleteFile(*LockPath);
}
}

VFXForgeCacheCleanup::FResult VFXForgeCacheCleanup::CleanProject(const FString& ProjectDirectory)
{
    FResult Result;
    if(FPaths::IsRelative(ProjectDirectory)){Skip(Result,ProjectDirectory,TEXT("Absolute project directory required"));return Result;}
    const FString Project=Absolute(ProjectDirectory),Saved=Project/TEXT("Saved");
    TArray<FString> Projects;IFileManager::Get().FindFiles(Projects,*(Project/TEXT("*.uproject")),true,false);
    if(Projects.IsEmpty()||!NoLinks(Saved)){Skip(Result,Project,TEXT("Expected a real unlinked project root"));return Result;}
    int32 Visited=0;
    const FString Effects=Saved/TEXT("Forge/Effects");
    if(NoLinks(Effects))
    {
        TArray<FString> Names;IFileManager::Get().FindFiles(Names,*(Effects/TEXT("*")),false,true);
        for(const auto& Name:Names)CleanRoot(Effects/Name/TEXT("Captures"),Saved,true,Result,Visited);
    }
    else Skip(Result,Effects,TEXT("Linked effects root"));
    for(const TCHAR* Name:{TEXT("Reviews"),TEXT("Screenshots"),TEXT("NiagaraPreviewCaptures"),TEXT("NiagaraPreviewComparisons"),TEXT("MaterialProbes"),TEXT("PythonTemp")})
        CleanRoot(Saved/TEXT("VFXForge")/Name,Saved,false,Result,Visited);
    return Result;
}
bool VFXForgeCacheCleanup::IsRunning(){return Running.Load();}
namespace
{
void BeginProject(const FString& Project)
{
    check(IsInGameThread());
    if(Running.Exchange(true))return;Cancel.Store(false);
    FNotificationInfo Info(FText::FromString(TEXT("Cleaning Forge cache…")));Info.bFireAndForget=false;
    Notice=FSlateNotificationManager::Get().AddNotification(Info);
    Work=Async(EAsyncExecution::ThreadPool,[Project]{return VFXForgeCacheCleanup::CleanProject(Project);});
    Poll=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
    {
        if(!Work.IsReady())return true;const auto Result=Work.Get();Running.Store(false);
        if(Result.DeletedFiles>0)VFXForgeReviewLabBridge::InvalidateCachedCaptures();
        const FText Text=FText::Format(NSLOCTEXT("ForgeCache", "Done", "Cleaned {0} files — {1} removed. Skipped: {2}."),FText::AsNumber(Result.DeletedFiles),FText::AsMemory(Result.DeletedBytes),FText::AsNumber(Result.Skipped));
        UE_LOG(LogTemp,Display,TEXT("Forge Clean Cache: %s"),*Text.ToString());for(const auto& Issue:Result.Issues)UE_LOG(LogTemp,Warning,TEXT("Forge Clean Cache: %s"),*Issue);
        if(auto Item=Notice.Pin()){Item->SetText(Text);Item->SetCompletionState(Result.Skipped?SNotificationItem::CS_Fail:SNotificationItem::CS_Success);Item->SetExpireDuration(8);Item->ExpireAndFadeout();}Notice.Reset();return false;
    }),0.1f);
}
}
void VFXForgeCacheCleanup::Start()
{
    check(IsInGameThread());
    if(FVFXForgeSceneOperations::HasActiveCacheCapture()||VFXForgeReviewLabBridge::HasActiveJobs()||VFXForgeReviewSweep::IsRunning())
    {FNotificationInfo Busy(FText::FromString(TEXT("Forge is capturing or importing a review. Clean Cache after that job completes.")));Busy.ExpireDuration=6;FSlateNotificationManager::Get().AddNotification(Busy);return;}
    BeginProject(Absolute(FPaths::ProjectDir()));
}
#if WITH_DEV_AUTOMATION_TESTS
void VFXForgeCacheCleanup::StartForTestProject(const FString& ProjectDirectory)
{
    const FString Allowed=Absolute(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/CacheCleanup"));
    if(FPaths::IsRelative(ProjectDirectory)||!FPaths::IsUnderDirectory(Absolute(ProjectDirectory),Allowed)||!NoLinks(ProjectDirectory))return;
    BeginProject(Absolute(ProjectDirectory));
}
#endif
void VFXForgeCacheCleanup::Shutdown()
{
    Cancel.Store(true);FTSTicker::GetCoreTicker().RemoveTicker(Poll);
    if(Work.IsValid())Work.Wait();Running.Store(false);Notice.Reset();
}
