#pragma once
#include "CoreMinimal.h"

// Cooperative project-wide lease for Forge extraction writes. Not an OS lock on user asset files.
class VFXFORGE_API FVFXForgeExtractionWriteLease
{
public:
    FVFXForgeExtractionWriteLease() = default;
    ~FVFXForgeExtractionWriteLease();
    FVFXForgeExtractionWriteLease(const FVFXForgeExtractionWriteLease&) = delete;
    FVFXForgeExtractionWriteLease& operator=(const FVFXForgeExtractionWriteLease&) = delete;
    bool Acquire(FString& OutCode, FString& OutMessage);
    bool IsHeld() const { return Handle != nullptr; }
private:
    void* Handle = nullptr;
};
