#include "VFXForgeExtractionWriteLease.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

FVFXForgeExtractionWriteLease::~FVFXForgeExtractionWriteLease()
{
#if PLATFORM_WINDOWS
    if(Handle)CloseHandle(Handle);
#endif
}
bool FVFXForgeExtractionWriteLease::Acquire(FString& Code,FString& Message)
{
    Code.Reset();Message.Reset();
    auto Fail=[&](const TCHAR* C,const TCHAR* M){Code=C;Message=M;return false;};
    if(!IsInGameThread())return Fail(TEXT("GAME_THREAD_REQUIRED"),TEXT("Extraction writes require the editor game thread."));
    if(Handle)return Fail(TEXT("EXTRACTION_WRITE_LEASE_ALREADY_HELD"),TEXT("This lease already owns the write lock."));
#if PLATFORM_WINDOWS
    const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("VFXForge/ExtractionWrite.lock"));
    if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(File))
        return Fail(TEXT("EXTRACTION_DISK_PATH_UNSAFE"),TEXT("Write-lock ancestors contain reparse points or cannot be inspected."));
    if(!IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true) || !FVFXForgeMaterialExtractionJournal::ValidateDiskPath(File))
        return Fail(TEXT("EXTRACTION_WRITE_LOCK_UNAVAILABLE"),TEXT("Write-lock directory cannot be prepared safely."));
    HANDLE Acquired=CreateFileW(*File,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(Acquired==INVALID_HANDLE_VALUE)
    {
        const DWORD ErrorCode=GetLastError();
        return Fail(ErrorCode==ERROR_SHARING_VIOLATION||ErrorCode==ERROR_LOCK_VIOLATION ? TEXT("EXTRACTION_WRITE_BUSY"):TEXT("EXTRACTION_WRITE_LOCK_UNAVAILABLE"),
            TEXT("Another Forge extraction owns this project's write lease, or the OS refused lock access. No write was started."));
    }
    Handle=Acquired;return true;
#else
    return Fail(TEXT("EXTRACTION_WRITE_LOCK_UNSUPPORTED"),TEXT("No verified non-Windows write-lock adapter."));
#endif
}
