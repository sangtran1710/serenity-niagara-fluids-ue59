#include "VFXForgeMaterialToolset.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "VFXForgeExtractionWriteLease.h"
#include "Dom/JsonObject.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"

namespace
{
bool RecoveryError(const TCHAR* Code,const FString& Message,TSharedPtr<FJsonObject>& Out)
{
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);
    Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("error_message"),Message);return false;
}
bool JournalDirectory(const TSharedPtr<FJsonObject>& Input,FString& Directory,TSharedPtr<FJsonObject>& Out)
{
    FString Text;FGuid Guid;
    if(!Input.IsValid() || !Input->TryGetStringField(TEXT("journal_id"),Text)
        || !FGuid::ParseExact(Text,EGuidFormats::Digits,Guid) || !Guid.IsValid())
        return RecoveryError(TEXT("EXTRACTION_JOURNAL_ID_INVALID"),TEXT("journal_id must be the exact 32-digit GUID returned by this project's journal inspection."),Out);
    Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("VFXForge/ExtractionJournals")/Text);
    return true;
}
}
bool FVFXForgeMaterialToolset::InspectMaterialFunctionExtraction(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out) const
{
    if(!IsInGameThread())return RecoveryError(TEXT("GAME_THREAD_REQUIRED"),TEXT("Journal inspection requires the editor game thread."),Out);
    FString Directory;if(!JournalDirectory(Input,Directory,Out))return false;
    return FVFXForgeMaterialExtractionJournal::Inspect(Directory,Out);
}
bool FVFXForgeMaterialToolset::RecoverMaterialFunctionExtraction(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out) const
{
    if(!IsInGameThread())return RecoveryError(TEXT("GAME_THREAD_REQUIRED"),TEXT("Journal recovery requires the editor game thread."),Out);
    if(!RegisteredRegistry || !RegisteredRegistry->HasKnowledgeGateValidator())
        return RecoveryError(TEXT("EDIT_GATE_UNAVAILABLE"),TEXT("Recovery requires a bound Knowledge authoring validator."),Out);
    FString Directory;if(!JournalDirectory(Input,Directory,Out))return false;
    bool Confirm=false;
    if(!Input->TryGetBoolField(TEXT("confirm_restore_baseline"),Confirm) || !Confirm)
        return RecoveryError(TEXT("EXTRACTION_RECOVERY_CONFIRMATION_REQUIRED"),TEXT("Inspect the pending journal and explicitly confirm restoration of its baseline."),Out);
    FString Code,Message;FVFXForgeExtractionWriteLease Lease;
    if(!Lease.Acquire(Code,Message))return RecoveryError(*Code,Message,Out);
    TSharedPtr<FJsonObject> Inspection;
    if(!FVFXForgeMaterialExtractionJournal::Inspect(Directory,Inspection)){Out=Inspection;return false;}
    // Freeze identities and bytes from inspection, under the same lease as recovery.
    for(const TCHAR* Field:{TEXT("material_package"),TEXT("function_package"),TEXT("state"),TEXT("current_material_hash"),TEXT("current_function_hash")})
    {
        FString Expected;
        if(!Input->TryGetStringField(FString(TEXT("expected_"))+Field,Expected)
            || Expected!=Inspection->GetStringField(Field))
            return RecoveryError(TEXT("EXTRACTION_RECOVERY_CHECKPOINT_CHANGED"),FString(TEXT("Inspection checkpoint missing or changed: "))+Field,Out);
    }
    const FString State=Inspection->GetStringField(TEXT("state"));
    if(State!=TEXT("prepared") && State!=TEXT("publishing_function") && State!=TEXT("publishing_material") && State!=TEXT("recovering"))
        return RecoveryError(TEXT("EXTRACTION_RECOVERY_NOT_PENDING"),TEXT("Public recovery accepts only pending publication/recovery journals, not a completed extraction."),Out);
    FString PlanId;FVFXForgeMaterialPlan Plan;
    if(!Input->TryGetStringField(TEXT("material_plan_id"),PlanId) || !PlanStore.GetPlanById(PlanId,Plan) || Plan.Status!=TEXT("approved"))
        return RecoveryError(TEXT("MATERIAL_PLAN_REQUIRED"),TEXT("Create and approve a recovery MaterialAnalysis plan for the exact journal source; no asset loading is required."),Out);
    if(FPackageName::ObjectPathToPackageName(Plan.TargetAssetPath)!=Inspection->GetStringField(TEXT("material_package")))
        return RecoveryError(TEXT("MATERIAL_PLAN_TARGET_MISMATCH"),TEXT("The approved plan does not target this journal's source Material."),Out);
    if(Inspection->GetBoolField(TEXT("material_package_loaded")) || Inspection->GetBoolField(TEXT("function_package_loaded")))
        return RecoveryError(TEXT("EXTRACTION_RECOVERY_PACKAGE_LOADED"),TEXT("Restart the owning Editor and recover before opening affected assets. Loaded packages are never replaced underneath memory."),Out);
    return FVFXForgeMaterialExtractionJournal::RecoverWithLease(Lease,Directory,Out);
}

