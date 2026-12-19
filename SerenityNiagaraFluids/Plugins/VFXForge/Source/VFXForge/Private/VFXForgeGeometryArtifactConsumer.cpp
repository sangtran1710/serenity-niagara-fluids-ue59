#include "VFXForgeGeometryArtifactConsumer.h"

#include "VFXForgeMeshIntegrityVerifier.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AutomatedAssetImportData.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Factories/FbxAnimSequenceImportData.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "Factories/FbxSkeletalMeshImportData.h"
#include "Factories/FbxStaticMeshImportData.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

UStaticMesh* FVFXForgeGeometryArtifactConsumer::ImportOrReuseStaticMesh(
	const FVFXGeometryMeshIR& Spec,
	const FString& TargetFolder,
	const FString& SanitizedAssetName,
	bool bAllowReuse,
	FVFXSagaJournal& Journal,
	bool& bOutReused,
	TSharedPtr<FJsonObject>& OutIntegrityReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutReused = false;
	const FString MeshIdToken = FVFXForgeManifestIR::SanitizeAssetToken(Spec.Id.IsEmpty() ? SanitizedAssetName : Spec.Id);
	const FString AssetName = FString::Printf(TEXT("SM_%s"), *MeshIdToken);
	const FString PackageName = TargetFolder / AssetName;
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;

	if (bAllowReuse)
	{
		UStaticMesh* Existing = FindObject<UStaticMesh>(nullptr, *ObjectPath);
		if (!Existing && FPackageName::DoesPackageExist(PackageName))
		{
			Existing = LoadObject<UStaticMesh>(nullptr, *ObjectPath);
		}
		if (Existing)
		{
			FString ExistingSha;
			if (UPackage* Pkg = Existing->GetOutermost())
			{
				ExistingSha = Pkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.SourceSHA256"));
			}
			if (!ExistingSha.IsEmpty() && ExistingSha.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase))
			{
				if (FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(Existing, Spec, OutIntegrityReport))
				{
					bOutReused = true;
					Journal.ReusedAssets.Add(Existing->GetPathName());
					return Existing;
				}
			}
		}
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("MESH_PACKAGE_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create StaticMesh package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	UFbxFactory* Factory = NewObject<UFbxFactory>();
	Factory->SetDetectImportTypeOnImport(false);
	UFbxImportUI* ImportUI = Factory->ImportUI;
	if (!ImportUI)
	{
		ImportUI = NewObject<UFbxImportUI>(Factory);
		Factory->ImportUI = ImportUI;
	}
	ImportUI->bIsObjImport = false;
	ImportUI->bImportAsSkeletal = false;
	ImportUI->bImportMesh = true;
	ImportUI->bImportAnimations = false;
	ImportUI->bImportMaterials = false;
	ImportUI->bImportTextures = false;
	ImportUI->bAutomatedImportShouldDetectType = false;
	ImportUI->MeshTypeToImport = FBXIT_StaticMesh;
	ImportUI->OriginalImportType = FBXIT_StaticMesh;

	if (!ImportUI->StaticMeshImportData)
	{
		ImportUI->StaticMeshImportData = NewObject<UFbxStaticMeshImportData>(ImportUI);
	}
	UFbxStaticMeshImportData* SMData = ImportUI->StaticMeshImportData;
	SMData->bCombineMeshes = true;
	SMData->bAutoGenerateCollision = false;
	SMData->bGenerateLightmapUVs = Spec.bGenerateLightmapUVs;
	SMData->bRemoveDegenerates = Spec.bRemoveDegenerates;
	SMData->bBuildNanite = Spec.bNanite;
	SMData->NormalImportMethod = FBXNIM_ImportNormalsAndTangents;
	SMData->VertexColorImportOption = EVertexColorImportOption::Replace;
	SMData->bConvertScene = true;
	SMData->bForceFrontXAxis = false;
	SMData->bConvertSceneUnit = true;

	// Set automated import data so UFbxFactory runs headless with zero dialogs AND UFactory::ImportObject
	// initializes UFactory::CurrentFilename before dispatching to UFbxFactory::FactoryCreateFile!
	UAutomatedAssetImportData* AutoData = NewObject<UAutomatedAssetImportData>(Factory);
	AutoData->bReplaceExisting = true;
	AutoData->bSkipReadOnly = false;
	AutoData->Filenames.Add(Spec.DiskPath);
	AutoData->DestinationPath = TargetFolder;
	Factory->SetAutomatedAssetImportData(AutoData);

	bool bCanceled = false;
	UObject* ImportedObj = Factory->ImportObject(
		UStaticMesh::StaticClass(),
		Package,
		*AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		Spec.DiskPath,
		TEXT(""),
		bCanceled);

	UStaticMesh* StaticMesh = Cast<UStaticMesh>(ImportedObj);
	if (!StaticMesh || bCanceled)
	{
		Package->SetDirtyFlag(false);
		OutErrorCode = TEXT("FBX_IMPORT_FAILED");
		OutErrorMessage = FString::Printf(TEXT("UFbxFactory failed to import %s into %s."), *Spec.DiskPath, *PackageName);
		return nullptr;
	}

	StaticMesh->Modify();
	{
		FMeshNaniteSettings NaniteCfg = StaticMesh->GetNaniteSettings();
		NaniteCfg.bEnabled = Spec.bNanite;
		StaticMesh->SetNaniteSettings(NaniteCfg);
	}
	if (StaticMesh->GetNumSourceModels() > 0)
	{
		FStaticMeshSourceModel& SM0 = StaticMesh->GetSourceModel(0);
		SM0.BuildSettings.bUseFullPrecisionUVs = Spec.bFullPrecisionUVs;
		SM0.BuildSettings.bUseHighPrecisionTangentBasis = Spec.bHighPrecisionTangents;
		SM0.BuildSettings.bGenerateLightmapUVs = Spec.bGenerateLightmapUVs;
		SM0.BuildSettings.bRemoveDegenerates = Spec.bRemoveDegenerates;
		SM0.BuildSettings.bRecomputeNormals = false;
		SM0.BuildSettings.bRecomputeTangents = false;
	}

	StaticMesh->Build(false);
	StaticMesh->PostEditChange();
	FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(StaticMesh);

	// Record authoritative embedded bounds baseline right after initial build (never mutate bounds afterwards!)
	const FBoxSphereBounds BuiltBounds = StaticMesh->GetBounds();
	FMetaData& Meta = Package->GetMetaData();
	Meta.SetValue(StaticMesh, TEXT("VFXForge.SourcePath"), *Spec.DiskPath);
	Meta.SetValue(StaticMesh, TEXT("VFXForge.SourceSHA256"), *Spec.ComputedSha256);
	Meta.SetValue(StaticMesh, TEXT("VFXForge.MeshRole"), *Spec.Role);
	Meta.SetValue(StaticMesh, TEXT("VFXForge.BoundsEncoding"), *Spec.BoundsEncoding);
	if (Spec.BoundsEncoding.Equals(TEXT("sidefx_embedded"), ESearchCase::IgnoreCase))
	{
		Meta.SetValue(StaticMesh, TEXT("VFXForge.EmbeddedBoundsOrigin"), *BuiltBounds.Origin.ToString());
		Meta.SetValue(StaticMesh, TEXT("VFXForge.EmbeddedBoundsExtent"), *BuiltBounds.BoxExtent.ToString());
	}

	FAssetRegistryModule::AssetCreated(StaticMesh);
	Package->MarkPackageDirty();
	Journal.TrackCreated(StaticMesh, /*bIsSharedMaster=*/false);

	if (!FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(StaticMesh, Spec, OutIntegrityReport))
	{
		OutErrorCode = OutIntegrityReport.IsValid() ? OutIntegrityReport->GetStringField(TEXT("error_code")) : TEXT("MESH_INTEGRITY_FAILED");
		OutErrorMessage = OutIntegrityReport.IsValid() ? OutIntegrityReport->GetStringField(TEXT("error_message")) : TEXT("Post-build mesh integrity check failed.");
		return nullptr;
	}

	return StaticMesh;
}

bool FVFXForgeGeometryArtifactConsumer::VerifySkeletalBindPoseParity(
	USkeletalMesh* SkelMesh,
	int32 ExpectedBoneCount,
	const TMap<FString, FVector>& ExpectedBoneRestPosCm,
	double ToleranceCm,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	if (!SkelMesh)
	{
		OutErrorCode = TEXT("SKELETAL_BIND_POSE_PARITY_FAILED");
		OutErrorMessage = TEXT("USkeletalMesh is null.");
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}

	const FReferenceSkeleton& RefSkel = SkelMesh->GetRefSkeleton();
	const int32 ActualBones = RefSkel.GetNum();
	Rep->SetNumberField(TEXT("actual_bone_count"), ActualBones);
	Rep->SetNumberField(TEXT("expected_bone_count"), ExpectedBoneCount);

	if (ExpectedBoneCount > 0 && ActualBones != ExpectedBoneCount)
	{
		OutErrorCode = TEXT("SKELETAL_BIND_POSE_PARITY_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Bone count mismatch: actual=%d expected=%d."), ActualBones, ExpectedBoneCount);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		Rep->SetStringField(TEXT("error_message"), OutErrorMessage);
		return false;
	}

	// Compute component-space bind transforms for every bone
	TArray<FTransform> CompSpaceTransforms;
	CompSpaceTransforms.SetNum(ActualBones);
	const TArray<FTransform>& LocalPose = RefSkel.GetRefBonePose();
	TArray<TSharedPtr<FJsonValue>> BoneNamesArr;
	for (int32 i = 0; i < ActualBones; ++i)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(i);
		CompSpaceTransforms[i] = (ParentIdx >= 0 && ParentIdx < i)
			? (LocalPose[i] * CompSpaceTransforms[ParentIdx])
			: LocalPose[i];
		BoneNamesArr.Add(MakeShared<FJsonValueString>(RefSkel.GetBoneName(i).ToString()));
	}
	Rep->SetArrayField(TEXT("bones"), BoneNamesArr);

	double MaxErrCm = 0.0;
	int32 MatchedBones = 0;
	for (const TPair<FString, FVector>& Pair : ExpectedBoneRestPosCm)
	{
		const int32 BIdx = RefSkel.FindBoneIndex(FName(*Pair.Key));
		if (BIdx == INDEX_NONE)
		{
			OutErrorCode = TEXT("SKELETAL_BIND_POSE_PARITY_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Expected bone '%s' missing from RefSkeleton."), *Pair.Key);
			Rep->SetBoolField(TEXT("success"), false);
			Rep->SetStringField(TEXT("error_code"), OutErrorCode);
			Rep->SetStringField(TEXT("error_message"), OutErrorMessage);
			return false;
		}
		const FVector ActualPos = CompSpaceTransforms[BIdx].GetLocation();
		const double Err = FVector::Dist(ActualPos, Pair.Value);
		MaxErrCm = FMath::Max(MaxErrCm, Err);
		MatchedBones++;
	}
	Rep->SetNumberField(TEXT("matched_bones"), MatchedBones);
	Rep->SetNumberField(TEXT("max_bind_pose_error_cm"), MaxErrCm);
	Rep->SetNumberField(TEXT("tolerance_cm"), ToleranceCm);

	if (MatchedBones > 0 && MaxErrCm > ToleranceCm)
	{
		OutErrorCode = TEXT("SKELETAL_BIND_POSE_PARITY_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Skeletal bind-pose bone error %.3f cm exceeds tolerance %.3f cm."), MaxErrCm, ToleranceCm);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		Rep->SetStringField(TEXT("error_message"), OutErrorMessage);
		return false;
	}

	Rep->SetBoolField(TEXT("success"), true);
	return true;
}

USkeletalMesh* FVFXForgeGeometryArtifactConsumer::ImportOrReuseSkeletalMesh(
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
	FString& OutErrorMessage)
{
	OutSkeleton = nullptr;
	OutAnimSequence = nullptr;
	bOutReused = false;

	const FString MeshIdToken = FVFXForgeManifestIR::SanitizeAssetToken(Spec.Id.IsEmpty() ? SanitizedAssetName : Spec.Id);
	const FString AssetName = FString::Printf(TEXT("SK_%s"), *MeshIdToken);
	const FString PackageName = TargetFolder / AssetName;
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;

	auto FindPairedAnimSequence = [&](USkeleton* InSkel) -> UAnimSequence*
	{
		// 1. Check standard UFbxFactory naming in TargetFolder
		const TArray<FString> Candidates = {
			TargetFolder / (AssetName + TEXT("_Anim")) + TEXT(".") + (AssetName + TEXT("_Anim")),
			TargetFolder / (AssetName + TEXT("_Anim_0")) + TEXT(".") + (AssetName + TEXT("_Anim_0")),
		};
		for (const FString& CPath : Candidates)
		{
			if (UAnimSequence* A = FindObject<UAnimSequence>(nullptr, *CPath)) return A;
			const FString Pkg = FPackageName::ObjectPathToPackageName(CPath);
			if (FPackageName::DoesPackageExist(Pkg))
			{
				if (UAnimSequence* A = LoadObject<UAnimSequence>(nullptr, *CPath)) return A;
			}
		}
		// 2. Scan live UAnimSequence objects inside TargetFolder matching our skeleton
		for (TObjectIterator<UAnimSequence> It; It; ++It)
		{
			UAnimSequence* A = *It;
			if (!A || !IsValid(A) || !A->GetOutermost()) continue;
			const FString PkgName = A->GetOutermost()->GetName();
			if (PkgName.StartsWith(TargetFolder + TEXT("/"), ESearchCase::IgnoreCase)
				&& (!InSkel || A->GetSkeleton() == InSkel))
			{
				return A;
			}
		}
		return nullptr;
	};

	if (bAllowReuse)
	{
		USkeletalMesh* Existing = FindObject<USkeletalMesh>(nullptr, *ObjectPath);
		if (!Existing && FPackageName::DoesPackageExist(PackageName))
		{
			Existing = LoadObject<USkeletalMesh>(nullptr, *ObjectPath);
		}
		if (Existing)
		{
			FString ExistingSha;
			if (UPackage* Pkg = Existing->GetOutermost())
			{
				ExistingSha = Pkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.SourceSHA256"));
			}
			if (!ExistingSha.IsEmpty() && ExistingSha.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase))
			{
				USkeleton* Skel = Existing->GetSkeleton();
				UAnimSequence* Anim = FindPairedAnimSequence(Skel);
				TMap<FString, FVector> EmptyPos;
				if (Skel && Anim && VerifySkeletalBindPoseParity(Existing, Spec.ExpectedBoneCount, EmptyPos, 1.0, OutIntegrityReport, OutErrorCode, OutErrorMessage))
				{
					OutSkeleton = Skel;
					OutAnimSequence = Anim;
					bOutReused = true;
					Journal.ReusedAssets.Add(Existing->GetPathName());
					return Existing;
				}
			}
		}
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("SKELETAL_PACKAGE_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create SkeletalMesh package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	UFbxFactory* Factory = NewObject<UFbxFactory>();
	Factory->SetDetectImportTypeOnImport(false);
	UFbxImportUI* ImportUI = Factory->ImportUI;
	if (!ImportUI)
	{
		ImportUI = NewObject<UFbxImportUI>(Factory);
		Factory->ImportUI = ImportUI;
	}
	ImportUI->bIsObjImport = false;
	ImportUI->bImportAsSkeletal = true;
	ImportUI->bImportMesh = true;
	ImportUI->bImportAnimations = true;
	ImportUI->bCreatePhysicsAsset = false;
	ImportUI->bImportMaterials = false;
	ImportUI->bImportTextures = false;
	ImportUI->bAutomatedImportShouldDetectType = false;
	ImportUI->MeshTypeToImport = FBXIT_SkeletalMesh;
	ImportUI->OriginalImportType = FBXIT_SkeletalMesh;

	if (!ImportUI->SkeletalMeshImportData)
	{
		ImportUI->SkeletalMeshImportData = NewObject<UFbxSkeletalMeshImportData>(ImportUI);
	}
	UFbxSkeletalMeshImportData* SkData = ImportUI->SkeletalMeshImportData;
	SkData->ImportContentType = FBXICT_All;
	SkData->bUseT0AsRefPose = true;
	SkData->bPreserveSmoothingGroups = true;
	SkData->bConvertScene = true;
	SkData->bConvertSceneUnit = false;
	SkData->bForceFrontXAxis = false;
	SkData->NormalImportMethod = FBXNIM_ImportNormalsAndTangents;
	SkData->VertexColorImportOption = EVertexColorImportOption::Replace;

	if (!ImportUI->AnimSequenceImportData)
	{
		ImportUI->AnimSequenceImportData = NewObject<UFbxAnimSequenceImportData>(ImportUI);
	}
	UFbxAnimSequenceImportData* AnimData = ImportUI->AnimSequenceImportData;
	AnimData->AnimationLength = FBXALIT_ExportedTime;
	AnimData->bUseDefaultSampleRate = false;
	AnimData->bSnapToClosestFrameBoundary = true;
	AnimData->bImportBoneTracks = true;
	AnimData->bConvertScene = true;
	AnimData->bConvertSceneUnit = false;

	UAutomatedAssetImportData* AutoData = NewObject<UAutomatedAssetImportData>(Factory);
	AutoData->bReplaceExisting = true;
	AutoData->bSkipReadOnly = false;
	AutoData->Filenames.Add(Spec.DiskPath);
	AutoData->DestinationPath = TargetFolder;
	Factory->SetAutomatedAssetImportData(AutoData);

	bool bCanceled = false;
	UObject* ImportedObj = Factory->ImportObject(
		USkeletalMesh::StaticClass(),
		Package,
		*AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		Spec.DiskPath,
		TEXT(""),
		bCanceled);

	USkeletalMesh* SkelMesh = Cast<USkeletalMesh>(ImportedObj);
	if (!SkelMesh || bCanceled)
	{
		Package->SetDirtyFlag(false);
		OutErrorCode = TEXT("SKELETAL_FBX_IMPORT_FAILED");
		OutErrorMessage = FString::Printf(TEXT("UFbxFactory failed to import SkeletalMesh %s."), *Spec.DiskPath);
		return nullptr;
	}

	SkelMesh->WaitForPendingInitOrStreaming();
	SkelMesh->PostEditChange();

	USkeleton* Skel = SkelMesh->GetSkeleton();
	UAnimSequence* Anim = FindPairedAnimSequence(Skel);

	// Note: UFbxFactory atomic reimport of an existing USkeletalMesh does NOT re-import its paired UAnimSequence!
	// If Anim is missing or carries a stale SourceSHA256 from an earlier FBX, explicitly re-import the animation track.
	if (Skel)
	{
		FString AnimSha;
		if (Anim && Anim->GetOutermost())
		{
			AnimSha = Anim->GetOutermost()->GetMetaData().GetValue(Anim, TEXT("VFXForge.SourceSHA256"));
		}
		if (!Anim || (!AnimSha.IsEmpty() && !AnimSha.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase)))
		{
			const FString AnimName = AssetName + TEXT("_Anim");
			const FString AnimPkgName = TargetFolder / AnimName;
			UPackage* AnimPkg = CreatePackage(*AnimPkgName);
			if (AnimPkg)
			{
				AnimPkg->MarkAsFullyLoaded();
				UFbxFactory* AnimFactory = NewObject<UFbxFactory>();
				AnimFactory->SetDetectImportTypeOnImport(false);
				UFbxImportUI* AUI = AnimFactory->ImportUI.Get();
				if (!AUI)
				{
					AUI = NewObject<UFbxImportUI>(AnimFactory);
					AnimFactory->ImportUI = AUI;
				}
				AUI->bIsObjImport = false;
				AUI->bImportAsSkeletal = true;
				AUI->bImportMesh = false;
				AUI->bImportAnimations = true;
				AUI->bImportMaterials = false;
				AUI->bImportTextures = false;
				AUI->bAutomatedImportShouldDetectType = false;
				AUI->MeshTypeToImport = FBXIT_Animation;
				AUI->OriginalImportType = FBXIT_Animation;
				AUI->Skeleton = Skel;
				if (!AUI->AnimSequenceImportData)
				{
					AUI->AnimSequenceImportData = NewObject<UFbxAnimSequenceImportData>(AUI);
				}
				AUI->AnimSequenceImportData->AnimationLength = FBXALIT_ExportedTime;
				AUI->AnimSequenceImportData->bUseDefaultSampleRate = false;
				AUI->AnimSequenceImportData->bSnapToClosestFrameBoundary = true;
				AUI->AnimSequenceImportData->bImportBoneTracks = true;
				AUI->AnimSequenceImportData->bConvertScene = true;
				AUI->AnimSequenceImportData->bConvertSceneUnit = false;
				UAutomatedAssetImportData* AnimAuto = NewObject<UAutomatedAssetImportData>(AnimFactory);
				AnimAuto->bReplaceExisting = true;
				AnimAuto->bSkipReadOnly = false;
				AnimAuto->Filenames.Add(Spec.DiskPath);
				AnimAuto->DestinationPath = TargetFolder;
				AnimFactory->SetAutomatedAssetImportData(AnimAuto);
				bool bAnimCanceled = false;
				if (UAnimSequence* ReimpAnim = Cast<UAnimSequence>(AnimFactory->ImportObject(
					UAnimSequence::StaticClass(), AnimPkg, *AnimName,
					RF_Public | RF_Standalone | RF_Transactional, Spec.DiskPath, TEXT(""), bAnimCanceled)))
				{
					if (!bAnimCanceled)
					{
						Anim = ReimpAnim;
					}
				}
			}
		}
	}

	FMetaData& Meta = Package->GetMetaData();
	Meta.SetValue(SkelMesh, TEXT("VFXForge.SourcePath"), *Spec.DiskPath);
	Meta.SetValue(SkelMesh, TEXT("VFXForge.SourceSHA256"), *Spec.ComputedSha256);
	Meta.SetValue(SkelMesh, TEXT("VFXForge.MeshRole"), *Spec.Role);

	FAssetRegistryModule::AssetCreated(SkelMesh);
	Package->MarkPackageDirty();
	Journal.TrackCreated(SkelMesh, /*bIsSharedMaster=*/false);
	InOutPackagesToSave.AddUnique(Package);

	if (Skel && Skel->GetOutermost())
	{
		Skel->GetOutermost()->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Skel);
		Journal.TrackCreated(Skel, /*bIsSharedMaster=*/false);
		InOutPackagesToSave.AddUnique(Skel->GetOutermost());
	}
	if (Anim && Anim->GetOutermost())
	{
		Anim->GetOutermost()->GetMetaData().SetValue(Anim, TEXT("VFXForge.SourcePath"), *Spec.DiskPath);
		Anim->GetOutermost()->GetMetaData().SetValue(Anim, TEXT("VFXForge.SourceSHA256"), *Spec.ComputedSha256);
		Anim->GetOutermost()->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Anim);
		Journal.TrackCreated(Anim, /*bIsSharedMaster=*/false);
		InOutPackagesToSave.AddUnique(Anim->GetOutermost());
	}

	TMap<FString, FVector> EmptyPos;
	if (!VerifySkeletalBindPoseParity(SkelMesh, Spec.ExpectedBoneCount, EmptyPos, 1.0, OutIntegrityReport, OutErrorCode, OutErrorMessage))
	{
		return nullptr;
	}
	if (!Anim || Anim->GetNumberOfSampledKeys() < 2)
	{
		OutErrorCode = TEXT("SKELETAL_ANIM_MISSING");
		OutErrorMessage = FString::Printf(TEXT("Skeletal FBX %s did not import a valid multi-frame UAnimSequence."), *Spec.DiskPath);
		return nullptr;
	}

	if (OutIntegrityReport.IsValid())
	{
		OutIntegrityReport->SetStringField(TEXT("skeleton_path"), Skel ? Skel->GetPathName() : FString());
		OutIntegrityReport->SetStringField(TEXT("anim_sequence_path"), Anim->GetPathName());
		OutIntegrityReport->SetNumberField(TEXT("anim_sampled_keys"), Anim->GetNumberOfSampledKeys());
		OutIntegrityReport->SetNumberField(TEXT("anim_play_length_s"), Anim->GetPlayLength());
	}

	OutSkeleton = Skel;
	OutAnimSequence = Anim;
	return SkelMesh;
}
