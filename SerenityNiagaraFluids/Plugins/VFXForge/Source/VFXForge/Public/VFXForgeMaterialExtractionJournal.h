#pragma once
#include "CoreMinimal.h"
class FJsonObject;
class FVFXForgeExtractionWriteLease;

// Two-file disk publication, not a multi-file atomic transaction.
// Native package serialization and in-memory graph restoration belong to the extraction committer.
class VFXFORGE_API FVFXForgeMaterialExtractionJournal
{
public:
    // Rejects reparse points and uninspectable ancestors, including the project root.
    static bool ValidateDiskPath(const FString& Path);
    static bool Prepare(const FString& MaterialPackage, const FString& FunctionPackage,
        const FString& StagedMaterial, const FString& StagedFunction, FString& OutJournalDirectory,
        TSharedPtr<FJsonObject>& OutResult);
    static bool Publish(const FString& JournalDirectory, TSharedPtr<FJsonObject>& OutResult);
    static bool PublishWithLease(const FVFXForgeExtractionWriteLease& Lease,const FString& JournalDirectory,TSharedPtr<FJsonObject>& OutResult);
    // Only when owning committer has restored/unloaded affected in-memory objects.
    static bool Recover(const FString& JournalDirectory, TSharedPtr<FJsonObject>& OutResult);
    static bool RecoverWithLease(const FVFXForgeExtractionWriteLease& Lease,const FString& JournalDirectory,TSharedPtr<FJsonObject>& OutResult);
    static bool Inspect(const FString& JournalDirectory, TSharedPtr<FJsonObject>& OutResult);
    // Restart-safe entry point; never changes disk underneath an existing loaded package.
    static bool RecoverUnloaded(const FString& JournalDirectory, TSharedPtr<FJsonObject>& OutResult);
};
