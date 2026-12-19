#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeManifestIR.h"

class UAnimSequence;
class USkeletalMesh;
class USkeleton;
class UStaticMesh;

/**
 * Track E1 + Phase 2: Synchronous GameThread FBX StaticMesh & SkeletalMesh Consumer (UFbxFactory::ImportObject).
 * Never invokes Interchange / UAssetTools::ImportAssetTasks inside TaskGraph (Rule 11 safe).
 */
class VFXFORGE_API FVFXForgeGeometryArtifactConsumer
{
public:
	static UStaticMesh* ImportOrReuseStaticMesh(
		const FVFXGeometryMeshIR& Spec,
		const FString& TargetFolder,
		const FString& SanitizedAssetName,
		bool bAllowReuse,
		FVFXSagaJournal& Journal,
		bool& bOutReused,
		TSharedPtr<FJsonObject>& OutIntegrityReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Imports or reuses a KineFX FBX SkeletalMesh + paired USkeleton + UAnimSequence synchronously on GameThread. */
	static USkeletalMesh* ImportOrReuseSkeletalMesh(
		const FVFXGeometryMeshIR& Spec,
		const FString& TargetFolder,
		const FString& SanitizedAssetName,
		bool bAllowReuse,
		FVFXSagaJournal& Journal,
		TArray<UPackage*>& InOutPackagesToSave,
		USkeleton*& OutSkeleton,
		UAnimSequence*& OutAnimSequence,
		bool& bOutReused,
		TSharedPtr<FJsonObject>& OutIntegrityReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Verifies RefSkeleton bone count & world-space bind-pose bone positions against ground truth (NC15). */
	static bool VerifySkeletalBindPoseParity(
		USkeletalMesh* SkelMesh,
		int32 ExpectedBoneCount,
		const TMap<FString, FVector>& ExpectedBoneRestPosCm,
		double ToleranceCm,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
