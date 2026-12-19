#pragma once
#include "CoreMinimal.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
class UForgeHoudiniSource;
class FVFXForgeToolRegistry;
class SWindow;
struct FToolMenuSection;
namespace VFXForgeHoudiniSource
{
struct FPlan
{
 FString Token,Scope,Project,Source,Manifest,Package,Template,TemplateHash;
 FGuid Id;
 double Expires=0;
};
bool Plan(const FString& Scope,const FString& Folder,const FString& Name,FPlan& Out,VFXForgeSourceArt::FFailure& Error);
bool Create(const FString& Scope,const FString& Token,FString& AssetPath,FString& Receipt,VFXForgeSourceArt::FFailure& Error);
bool Resolve(const UForgeHoudiniSource* Link,FString& Source,VFXForgeSourceArt::FFailure& Error);
/** Read-only preparation; never launches a process or edits a HIP/profile. */
bool PrepareLaunch(const UForgeHoudiniSource* Link,const FString& ProfileFile,FString& Executable,FString& Arguments,VFXForgeSourceArt::FFailure& Error);
void Discard(const FString& Scope,const FString& Token);
void RegisterActions();
void UnregisterActions();
void AddCreateMenu(FToolMenuSection& Section,const FString& Folder);
void RegisterTools(FVFXForgeToolRegistry& Registry);
#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SWindow> WindowForTests(const FString& Folder);
#endif
}
