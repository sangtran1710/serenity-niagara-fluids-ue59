#include "VFXForgeVATArtifactConsumer.h"

#include "VFXForgeTextureFidelityVerifier.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#include "TextureCompiler.h"
#endif
#include "UObject/MetaData.h"
#include "UObject/Package.h"

namespace
{
bool DecodeExrRgbaFloatStats(
	const FString& ExrPath,
	int32& OutW,
	int32& OutH,
	double& OutMaxAbsRGB,
	double& OutFracNearUnitQuat,
	FString& OutErr)
{
	OutW = 0; OutH = 0; OutMaxAbsRGB = 0.0; OutFracNearUnitQuat = 0.0;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *ExrPath) || Bytes.IsEmpty())
	{
		OutErr = FString::Printf(TEXT("Could not read EXR: %s"), *ExrPath);
		return false;
	}
	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrap = ImgMod.CreateImageWrapper(EImageFormat::EXR);
	if (!Wrap.IsValid() || !Wrap->SetCompressed(Bytes.GetData(), Bytes.Num()))
	{
		OutErr = FString::Printf(TEXT("Failed to parse EXR header: %s"), *ExrPath);
		return false;
	}
	OutW = Wrap->GetWidth();
	OutH = Wrap->GetHeight();
	TArray64<uint8> Raw;
	if (!Wrap->GetRaw(ERGBFormat::RGBAF, 32, Raw) || Raw.Num() < static_cast<int64>(OutW) * OutH * 16)
	{
		OutErr = FString::Printf(TEXT("Failed to decode RGBAF32 EXR: %s"), *ExrPath);
		return false;
	}
	const float* FData = reinterpret_cast<const float*>(Raw.GetData());
	const int32 NumPx = OutW * OutH;
	int32 NearUnitCnt = 0;
	for (int32 i = 0; i < NumPx; ++i)
	{
		const double R = FData[i * 4 + 0];
		const double G = FData[i * 4 + 1];
		const double B = FData[i * 4 + 2];
		const double A = FData[i * 4 + 3];
		if (!FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A))
		{
			continue;
		}
		OutMaxAbsRGB = FMath::Max(OutMaxAbsRGB, FMath::Max3(FMath::Abs(R), FMath::Abs(G), FMath::Abs(B)));
		// SideFX VAT 3.0 Rigid Rotation EXR encodes quaternion/axis-angle values bounded tightly around [-1..1] / unit-norm!
		const double Len4 = FMath::Sqrt(R * R + G * G + B * B + A * A);
		const double Len3 = FMath::Sqrt(R * R + G * G + B * B);
		const bool bSmallQuat = (FMath::Abs(R) <= 1.25 && FMath::Abs(G) <= 1.25 && FMath::Abs(B) <= 1.25)
			&& (FMath::Abs(Len4 - 1.0) < 0.25 || Len3 <= 1.25);
		if (bSmallQuat)
		{
			NearUnitCnt++;
		}
	}
	OutFracNearUnitQuat = NumPx > 0 ? static_cast<double>(NearUnitCnt) / static_cast<double>(NumPx) : 0.0;
	return NumPx > 0;
}

bool HasScalarParamOnMI(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllScalarParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}

bool HasTextureParamOnMI(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllTextureParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}

bool HasStaticSwitchParamOnMI(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllStaticSwitchParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}
} // namespace

bool FVFXForgeVATArtifactConsumer::VerifyDecoderABI(
	const FVFXVATExtIR& VatIR,
	UMaterialFunction*& OutMaterialFunction,
	FString& OutActualSha256,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutMaterialFunction = nullptr;
	OutActualSha256.Reset();

	if (VatIR.RuntimeFunctionPath.IsEmpty())
	{
		OutErrorCode = TEXT("VAT_DECODER_ABI_MISMATCH");
		OutErrorMessage = TEXT("vat_ext.decoder.runtime_function_path is empty.");
		return false;
	}

	const FString PkgName = FPackageName::ObjectPathToPackageName(VatIR.RuntimeFunctionPath);
	FString DiskUasset;
	if (!FPackageName::TryConvertLongPackageNameToFilename(PkgName, DiskUasset, FPackageName::GetAssetPackageExtension())
		|| !IFileManager::Get().FileExists(*DiskUasset))
	{
		OutErrorCode = TEXT("VAT_DECODER_ABI_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("SideFX_Labs runtime MaterialFunction missing on disk: %s (%s)"), *VatIR.RuntimeFunctionPath, *DiskUasset);
		return false;
	}

	TArray<uint8> UassetBytes;
	if (!FFileHelper::LoadFileToArray(UassetBytes, *DiskUasset) || !FVFXForgeManifestIR::ComputeBytesSha256(UassetBytes, OutActualSha256))
	{
		OutErrorCode = TEXT("VAT_DECODER_ABI_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Failed to hash SideFX_Labs runtime uasset: %s"), *DiskUasset);
		return false;
	}

	if (!VatIR.RuntimeFunctionSha256.IsEmpty()
		&& !OutActualSha256.Equals(VatIR.RuntimeFunctionSha256, ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VAT_DECODER_ABI_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("SideFX_Labs runtime MaterialFunction SHA-256 mismatch! expected=%s actual=%s."),
			*VatIR.RuntimeFunctionSha256, *OutActualSha256);
		return false;
	}

	OutMaterialFunction = LoadObject<UMaterialFunction>(nullptr, *VatIR.RuntimeFunctionPath);
	if (!OutMaterialFunction)
	{
		OutErrorCode = TEXT("VAT_DECODER_ABI_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Failed to load UMaterialFunction: %s"), *VatIR.RuntimeFunctionPath);
		return false;
	}
	return true;
}

UTexture2D* FVFXForgeVATArtifactConsumer::ImportOrReuseVATExrTexture(
	const FVFXCanonicalPassIR& Spec,
	const FString& TargetFolder,
	const FString& SanitizedAssetName,
	bool bAllowReuse,
	FVFXSagaJournal& Journal,
	bool& bOutReused,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutReused = false;
	const FString Suffix = Spec.RoleKey == TEXT("vat_position") ? TEXT("VAT_Pos")
		: (Spec.RoleKey == TEXT("vat_rotation") ? TEXT("VAT_Rot")
		: (Spec.RoleKey == TEXT("vat_lookup") ? TEXT("VAT_Lookup") : FVFXForgeManifestIR::SanitizeAssetToken(Spec.RoleKey)));
	const FString TexName = FString::Printf(TEXT("T_%s_%s"), *SanitizedAssetName, *Suffix);
	const FString PackageName = TargetFolder / TexName;
	const FString ObjectPath = PackageName + TEXT(".") + TexName;

	if (bAllowReuse)
	{
		UTexture2D* Existing = FindObject<UTexture2D>(nullptr, *ObjectPath);
		if (!Existing && FPackageName::DoesPackageExist(PackageName))
		{
			Existing = LoadObject<UTexture2D>(nullptr, *ObjectPath);
		}
		if (Existing)
		{
			FString ExistingSha;
			if (UPackage* Pkg = Existing->GetOutermost())
			{
				ExistingSha = Pkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.SourceSHA256"));
			}
			if (!ExistingSha.IsEmpty() && ExistingSha.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase)
				&& Existing->CompressionSettings == TC_HDR_F32
				&& Existing->SRGB == 0
				&& Existing->MipGenSettings == TMGS_NoMipmaps
				&& Existing->Filter == TF_Nearest
				&& !Existing->CompressionNoAlpha)
			{
				FVFXForgeTextureFidelityVerifier::ForceTextureResident(Existing);
				bOutReused = true;
				Journal.ReusedAssets.Add(Existing->GetPathName());
				return Existing;
			}
		}
	}

	UTextureFactory* Factory = NewObject<UTextureFactory>();
	Factory->CompressionSettings = TC_HDR_F32;
	Factory->MipGenSettings = TMGS_NoMipmaps;
	Factory->LODGroup = TEXTUREGROUP_EffectsNotFiltered;
	Factory->NoAlpha = false;
	Factory->bDeferCompression = false;

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("VAT_TEX_PACKAGE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create VAT texture package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	const FString Ext = FPaths::GetExtension(Spec.DiskPath, false);
	const uint8* Buf = Spec.Bytes.GetData();
	UTexture2D* Tex = Cast<UTexture2D>(Factory->FactoryCreateBinary(
		UTexture2D::StaticClass(),
		Package,
		*TexName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		*Ext,
		Buf,
		Buf + Spec.Bytes.Num(),
		GWarn));
	if (!Tex)
	{
		Package->SetDirtyFlag(false);
		OutErrorCode = TEXT("VAT_EXR_IMPORT_FAILED");
		OutErrorMessage = FString::Printf(TEXT("UTextureFactory failed to import VAT EXR %s."), *Spec.DiskPath);
		return nullptr;
	}

	Tex->Modify();
	Tex->CompressionSettings = TC_HDR_F32;
	Tex->CompressionNoAlpha = false;
	Tex->SRGB = false;
	Tex->MipGenSettings = TMGS_NoMipmaps;
	Tex->Filter = TF_Nearest;
	Tex->LODGroup = TEXTUREGROUP_EffectsNotFiltered;
	Tex->NeverStream = true;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;
	Tex->bFlipGreenChannel = false;

	if (Tex->AssetImportData)
	{
		Tex->AssetImportData->Update(Spec.DiskPath);
	}
	FMetaData& Meta = Package->GetMetaData();
	Meta.SetValue(Tex, TEXT("VFXForge.SourcePath"), *Spec.DiskPath);
	Meta.SetValue(Tex, TEXT("VFXForge.SourceSHA256"), *Spec.ComputedSha256);
	Meta.SetValue(Tex, TEXT("VFXForge.PassRole"), *Spec.RoleKey);
	Meta.SetValue(Tex, TEXT("VFXForge.VectorSemantics"), *Spec.VectorSemantics);

	Tex->PostEditChange();
	Tex->UpdateResource();
	FVFXForgeTextureFidelityVerifier::ForceTextureResident(Tex);
	UE_LOG(LogTemp, Display, TEXT("[VFXForgeVAT] Imported %s (%dx%d) Compression=%d PixelFormat=%s NoAlpha=%d"),
		*TexName, Tex->GetSizeX(), Tex->GetSizeY(), static_cast<int32>(Tex->CompressionSettings),
		GPixelFormats[Tex->GetPixelFormat()].Name, Tex->CompressionNoAlpha ? 1 : 0);
	FAssetRegistryModule::AssetCreated(Tex);
	Package->MarkPackageDirty();
	Journal.TrackCreated(Tex, /*bIsSharedMaster=*/false);
	return Tex;
}

bool FVFXForgeVATArtifactConsumer::VerifyVATRoleDistributions(
	const FString& PosExrPath,
	const FString& RotExrPath,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	int32 PosW = 0, PosH = 0, RotW = 0, RotH = 0;
	double PosMaxAbs = 0.0, PosUnitFrac = 0.0;
	double RotMaxAbs = 0.0, RotUnitFrac = 0.0;
	FString Err;
	if (!DecodeExrRgbaFloatStats(PosExrPath, PosW, PosH, PosMaxAbs, PosUnitFrac, Err)
		|| !DecodeExrRgbaFloatStats(RotExrPath, RotW, RotH, RotMaxAbs, RotUnitFrac, Err))
	{
		OutErrorCode = TEXT("VAT_EXR_DECODE_FAILED");
		OutErrorMessage = Err;
		return false;
	}

	// In HDR Rigid VAT (UE cm):
	//  - vat_rotation stores unit quaternions / normalized orientation vectors (max_abs_rgb <= 2.5, frac_near_unit >= 0.90)
	//  - vat_position stores cm displacements across the simulation (typically max_abs_rgb > 5.0 cm!)
	// If pos and rot are swapped, RotMaxAbs > 5.0 while PosMaxAbs <= 2.5 -> instant fail-closed VAT_ARTIFACT_ROLE_MISMATCH!
	const bool bRotLooksLikeUnitQuat = (RotMaxAbs <= 2.5 && RotUnitFrac >= 0.85);
	const bool bPosLooksSwappedWithRot = (PosMaxAbs <= 2.5 && RotMaxAbs > 5.0);
	const bool bPassed = bRotLooksLikeUnitQuat && !bPosLooksSwappedWithRot && (PosW == RotW) && (PosH == RotH);

	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	Rep->SetBoolField(TEXT("success"), bPassed);
	Rep->SetNumberField(TEXT("pos_width"), PosW);
	Rep->SetNumberField(TEXT("pos_height"), PosH);
	Rep->SetNumberField(TEXT("rot_width"), RotW);
	Rep->SetNumberField(TEXT("rot_height"), RotH);
	Rep->SetNumberField(TEXT("pos_max_abs_rgb"), PosMaxAbs);
	Rep->SetNumberField(TEXT("rot_max_abs_rgb"), RotMaxAbs);
	Rep->SetNumberField(TEXT("rot_unit_quat_fraction"), RotUnitFrac);
	OutReport = Rep;

	if (!bPassed)
	{
		OutErrorCode = TEXT("VAT_ARTIFACT_ROLE_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("VAT EXR role mismatch detected (pos_max=%.3f, rot_max=%.3f, rot_unit_frac=%.3f, dims=%dx%d vs %dx%d)."),
			PosMaxAbs, RotMaxAbs, RotUnitFrac, PosW, PosH, RotW, RotH);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		Rep->SetStringField(TEXT("error_message"), OutErrorMessage);
		return false;
	}
	return true;
}

bool FVFXForgeVATArtifactConsumer::CompileRigidVATMaterial(
	const FVFXCanonicalAssetIR& IR,
	UMaterialFunction* LabsRigidFunc,
	UTexture2D* PosTex,
	UTexture2D* RotTex,
	const FString& TargetFolder,
	const FString& MasterFolder,
	FVFXSagaJournal& Journal,
	TArray<UPackage*>& InOutPackagesToSave,
	UMaterial*& OutMasterMaterial,
	UMaterialInstanceConstant*& OutMaterialInstance,
	bool& bOutMasterCreated,
	bool& bOutMICreated,
	TSharedPtr<FJsonObject>& OutFunctionPinReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutMasterMaterial = nullptr;
	OutMaterialInstance = nullptr;
	bOutMasterCreated = false;
	bOutMICreated = false;

	if (!LabsRigidFunc || !PosTex || !RotTex)
	{
		OutErrorCode = TEXT("VAT_MATERIAL_MISSING_INPUTS");
		OutErrorMessage = TEXT("LabsRigidFunc, PosTex, and RotTex are required to compile M_VFX_VAT_Rigid_V1.");
		return false;
	}

	const FString MasterPkgName = MasterFolder / RigidVATMasterName;
	const FString MasterObjPath = MasterPkgName + TEXT(".") + RigidVATMasterName;
	UMaterial* Master = FindObject<UMaterial>(nullptr, *MasterObjPath);
	if (!Master && FPackageName::DoesPackageExist(MasterPkgName))
	{
		Master = LoadObject<UMaterial>(nullptr, *MasterObjPath);
	}

	static const TCHAR* ExpectedMasterSchema = TEXT("v1.6_vat3_rigid_v3");
	bool bNeedRebuildMaster = (Master == nullptr);
	if (Master)
	{
		FString ExistingSchema;
		if (UPackage* ExistingPkg = Master->GetOutermost())
		{
			ExistingSchema = ExistingPkg->GetMetaData().GetValue(Master, TEXT("VFXForge.MasterShaderSchema"));
		}
		if (!ExistingSchema.Equals(ExpectedMasterSchema))
		{
			bNeedRebuildMaster = true;
		}
	}

	TSharedRef<FJsonObject> PinRep = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> InPinNames, OutPinNames, WiredCustomUVs;

	if (bNeedRebuildMaster)
	{
		UPackage* MasterPkg = nullptr;
		if (!Master)
		{
			MasterPkg = CreatePackage(*MasterPkgName);
			if (!MasterPkg)
			{
				OutErrorCode = TEXT("VAT_MASTER_PACKAGE_FAILED");
				OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *MasterPkgName);
				return false;
			}
			MasterPkg->MarkAsFullyLoaded();

			UMaterialFactoryNew* MatFactory = NewObject<UMaterialFactoryNew>();
			Master = Cast<UMaterial>(MatFactory->FactoryCreateNew(
				UMaterial::StaticClass(), MasterPkg, FName(RigidVATMasterName),
				RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
			if (!Master)
			{
				OutErrorCode = TEXT("VAT_MASTER_CREATE_FAILED");
				OutErrorMessage = TEXT("Failed to allocate M_VFX_VAT_Rigid_V1.");
				return false;
			}
		}
		else
		{
			MasterPkg = Master->GetOutermost();
			Master->Modify();
			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Master);
		}

		// MSM_Unlit + explicit WorldNormal analytical shading in DiagnosticMode=0 gives bit-exact RTF_RGBA32f
		// post-WPO WorldPosition (Mode 1) & WorldNormal (Mode 2) readbacks without tonemapper distortion!
		Master->MaterialDomain = MD_Surface;
		Master->BlendMode = BLEND_Opaque;
		Master->SetShadingModel(MSM_Unlit);
		Master->TwoSided = true;
		Master->bTangentSpaceNormal = false;
		Master->SetUsageByFlag(MATUSAGE_NiagaraMeshParticles, true);
		Master->SetUsageByFlag(MATUSAGE_StaticLighting, false);

		auto NewExpr = [Master](UClass* Cls, int32 X, int32 Y)
		{
			return UMaterialEditingLibrary::CreateMaterialExpression(Master, Cls, X, Y);
		};
		auto MakeScalar = [&](const TCHAR* Name, float Val, int32 X, int32 Y)
		{
			UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
			if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
			return N;
		};
		auto MakeConst = [&](float Val, int32 X, int32 Y)
		{
			UMaterialExpressionConstant* C = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), X, Y));
			if (C) { C->R = Val; }
			return C;
		};

		UMaterialExpressionMaterialFunctionCall* VatCall = Cast<UMaterialExpressionMaterialFunctionCall>(
			NewExpr(UMaterialExpressionMaterialFunctionCall::StaticClass(), -600, 0));
		VatCall->SetMaterialFunction(LabsRigidFunc);
		VatCall->UpdateFromFunctionResource();

		// Inspect exact FunctionInputs & FunctionOutputs discovered on SideFX_Labs 21.0.848!
		for (int32 i = 0; i < VatCall->FunctionInputs.Num(); ++i)
		{
			InPinNames.Add(MakeShared<FJsonValueString>(VatCall->FunctionInputs[i].Input.InputName.ToString()));
		}

		int32 OutWpoIdx = INDEX_NONE;
		int32 OutNormalIdx = INDEX_NONE;
		TMap<int32, int32> CustomUVOutputMap; // CustomUVChannel (1..5) -> OutputIndex
		int32 MaxCustomUVChannel = 0;

		for (int32 i = 0; i < VatCall->FunctionOutputs.Num(); ++i)
		{
			const FString Name = VatCall->FunctionOutputs[i].Output.OutputName.ToString();
			OutPinNames.Add(MakeShared<FJsonValueString>(Name));
			if (Name.Contains(TEXT("World Position Offset"), ESearchCase::IgnoreCase))
			{
				OutWpoIdx = i;
			}
			else if (Name.StartsWith(TEXT("Normal"), ESearchCase::IgnoreCase) && OutNormalIdx == INDEX_NONE)
			{
				OutNormalIdx = i;
			}
			else if (Name.StartsWith(TEXT("Customized UV"), ESearchCase::IgnoreCase))
			{
				// Extract digit right after "Customized UV" (e.g. "Customized UV1" -> 1, "Customized UV4" -> 4)
				FString Tail = Name.Mid(13).TrimStart();
				if (Tail.Len() > 0 && FChar::IsDigit(Tail[0]))
				{
					const int32 UVChan = Tail[0] - TEXT('0');
					if (UVChan >= 1 && UVChan <= 7)
					{
						// Skip ISM/HISM-only UV5 unless instancing enabled; wire UV1..UV4 (and UV5 if needed)
						if (!Name.Contains(TEXT("ISM/HISM"), ESearchCase::IgnoreCase))
						{
							CustomUVOutputMap.Add(UVChan, i);
							MaxCustomUVChannel = FMath::Max(MaxCustomUVChannel, UVChan);
						}
					}
				}
			}
		}

		if (OutWpoIdx == INDEX_NONE)
		{
			FVFXForgeManifestIR::DetachAndGarbageAsset(*Master);
			OutErrorCode = TEXT("VAT_FUNCTION_OUTPUT_MISSING");
			OutErrorMessage = TEXT("Houdini_VAT_RigidBodyDynamics did not expose a 'World Position Offset' output pin.");
			return false;
		}

		// Wire all required CustomizedUVs directly via GetEditorOnlyData() (immune to shortened pin name matching!)
		UMaterialEditorOnlyData* EdData = Master->GetEditorOnlyData();
		if (MaxCustomUVChannel > 0 && EdData)
		{
			Master->NumCustomizedUVs = MaxCustomUVChannel + 1;
			UMaterialExpressionTextureCoordinate* TC0 = Cast<UMaterialExpressionTextureCoordinate>(
				NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -100, 480));
			EdData->CustomizedUVs[0].Connect(0, TC0);

			for (const TPair<int32, int32>& Pair : CustomUVOutputMap)
			{
				const int32 UVChan = Pair.Key;
				const int32 OutIdx = Pair.Value;
				const FString PinName = VatCall->FunctionOutputs[OutIdx].Output.OutputName.ToString();
				if (UVChan >= 1 && UVChan < UE_ARRAY_COUNT(EdData->CustomizedUVs))
				{
					EdData->CustomizedUVs[UVChan].Connect(OutIdx, VatCall);
					WiredCustomUVs.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("UV%d<-out[%d]:%s"), UVChan, OutIdx, *PinName)));
				}
			}
		}

		// Wire World Position Offset directly via OutputIndex!
		if (EdData)
		{
			EdData->WorldPositionOffset.Connect(OutWpoIdx, VatCall);
		}
		UE_LOG(LogTemp, Display, TEXT("[VFXForgeVAT] Wired M_VFX_VAT_Rigid_V1: OutWpoIdx=%d OutNormalIdx=%d NumCustomUVs=%d Inputs=%d Outputs=%d"),
			OutWpoIdx, OutNormalIdx, Master->NumCustomizedUVs, VatCall->FunctionInputs.Num(), VatCall->FunctionOutputs.Num());

		// Post-WPO World Normal (from VAT 3.0 output pin, fallback VertexNormalWS)
		UMaterialExpression* WorldNormalExpr = nullptr;
		UMaterialExpressionNormalize* NormUnit = Cast<UMaterialExpressionNormalize>(NewExpr(UMaterialExpressionNormalize::StaticClass(), -120, -40));
		if (OutNormalIdx != INDEX_NONE)
		{
			NormUnit->VectorInput.Connect(OutNormalIdx, VatCall);
		}
		else
		{
			UMaterialExpressionVertexNormalWS* VN = Cast<UMaterialExpressionVertexNormalWS>(NewExpr(UMaterialExpressionVertexNormalWS::StaticClass(), -320, -40));
			NormUnit->VectorInput.Connect(0, VN);
		}
		WorldNormalExpr = NormUnit;

		// DiagnosticMode=0: Faceted Crystalline Glass Beauty (CrystalBlue * VertexColor * (0.28 + 0.72*NdotL + Specular Sheen))
		UMaterialExpressionVertexColor* VCol = Cast<UMaterialExpressionVertexColor>(NewExpr(UMaterialExpressionVertexColor::StaticClass(), -360, -340));
		UMaterialExpressionConstant3Vector* GlassTint = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), -360, -260));
		GlassTint->Constant = FLinearColor(0.45f, 0.82f, 1.0f, 1.0f);
		UMaterialExpressionMultiply* TintedCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -220, -320));
		TintedCol->A.Connect(0, VCol);
		TintedCol->B.Connect(0, GlassTint);
		UMaterialExpressionConstant3Vector* KeyDir = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), -260, -180));
		KeyDir->Constant = FLinearColor(0.577f, -0.577f, 0.577f, 1.0f);
		UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(NewExpr(UMaterialExpressionDotProduct::StaticClass(), 40, -140));
		NdotL->A.Connect(0, WorldNormalExpr);
		NdotL->B.Connect(0, KeyDir);
		UMaterialExpressionClamp* NdotLSat = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 160, -140));
		NdotLSat->MinDefault = 0.0f; NdotLSat->MaxDefault = 1.0f;
		NdotLSat->Input.Connect(0, NdotL);

		UMaterialExpressionConstant* SpecExp = MakeConst(8.0f, 160, -240);
		UMaterialExpressionPower* SpecPow = Cast<UMaterialExpressionPower>(NewExpr(UMaterialExpressionPower::StaticClass(), 280, -200));
		SpecPow->Base.Connect(0, NdotLSat);
		SpecPow->Exponent.Connect(0, SpecExp);

		UMaterialExpressionConstant* DiffScale = MakeConst(0.75f, 160, -60);
		UMaterialExpressionMultiply* DiffMul = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 280, -100));
		DiffMul->A.Connect(0, NdotLSat);
		DiffMul->B.Connect(0, DiffScale);
		UMaterialExpressionConstant* AmbC = MakeConst(0.28f, 280, -20);
		UMaterialExpressionAdd* LitBase = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 400, -80));
		LitBase->A.Connect(0, DiffMul);
		LitBase->B.Connect(0, AmbC);

		UMaterialExpressionMultiply* BodyCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 520, -200));
		BodyCol->A.Connect(0, TintedCol);
		BodyCol->B.Connect(0, LitBase);

		UMaterialExpressionConstant3Vector* SpecTint = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), 400, -300));
		SpecTint->Constant = FLinearColor(0.65f, 0.90f, 1.0f, 1.0f);
		UMaterialExpressionMultiply* SpecCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 520, -280));
		SpecCol->A.Connect(0, SpecPow);
		SpecCol->B.Connect(0, SpecTint);

		UMaterialExpressionAdd* BeautyMode0 = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 660, -220));
		BeautyMode0->A.Connect(0, BodyCol);
		BeautyMode0->B.Connect(0, SpecCol);

		// DiagnosticMode=1: Exact Post-WPO WorldPosition.XYZ biased & normalized to [0..1] via (WP + 256) / 512
		// Avoids BasePass max(0, Emissive) negative clamp AND preserves sub-mm/0.1cm precision in FP16/FP32 SceneColor!
		UMaterialExpressionWorldPosition* WorldPosNode = Cast<UMaterialExpressionWorldPosition>(
			NewExpr(UMaterialExpressionWorldPosition::StaticClass(), 300, 80));
		WorldPosNode->WorldPositionShaderOffset = WPT_Default;
		UMaterialExpressionConstant* Bias256 = MakeConst(256.0f, 300, 150);
		UMaterialExpressionAdd* PosBiased = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 440, 80));
		PosBiased->A.Connect(0, WorldPosNode);
		PosBiased->B.Connect(0, Bias256);
		UMaterialExpressionConstant* Inv512 = MakeConst(1.0f / 512.0f, 440, 150);
		UMaterialExpressionMultiply* PosEncoded = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 580, 80));
		PosEncoded->A.Connect(0, PosBiased);
		PosEncoded->B.Connect(0, Inv512);

		// DiagnosticMode=2: Exact Post-WPO WorldNormal * 0.5 + 0.5!
		UMaterialExpressionConstant* HalfC = MakeConst(0.5f, 300, 220);
		UMaterialExpressionMultiply* NormHalf = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 440, 200));
		NormHalf->A.Connect(0, WorldNormalExpr);
		NormHalf->B.Connect(0, HalfC);
		UMaterialExpressionAdd* NormalMode2 = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 580, 200));
		NormalMode2->A.Connect(0, NormHalf);
		NormalMode2->B.Connect(0, HalfC);

		// DiagnosticMode selector (0 = Beauty, 1 = Post-WPO WorldPosition_Encoded, 2 = Post-WPO WorldNormal_Biased)
		UMaterialExpressionScalarParameter* DiagMode = MakeScalar(TEXT("DiagnosticMode"), 0.0f, 440, 340);
		UMaterialExpressionClamp* Alpha01 = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 620, 320));
		Alpha01->MinDefault = 0.0f; Alpha01->MaxDefault = 1.0f;
		Alpha01->Input.Connect(0, DiagMode);

		UMaterialExpressionConstant* OneC = MakeConst(1.0f, 440, 420);
		UMaterialExpressionSubtract* ModeMinus1 = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), 620, 420));
		ModeMinus1->A.Connect(0, DiagMode);
		ModeMinus1->B.Connect(0, OneC);
		UMaterialExpressionClamp* Alpha12 = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 760, 420));
		Alpha12->MinDefault = 0.0f; Alpha12->MaxDefault = 1.0f;
		Alpha12->Input.Connect(0, ModeMinus1);

		UMaterialExpressionLinearInterpolate* Blend01 = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 840, -40));
		Blend01->A.Connect(0, BeautyMode0);
		Blend01->B.Connect(0, PosEncoded);
		Blend01->Alpha.Connect(0, Alpha01);

		UMaterialExpressionLinearInterpolate* FinalEmissive = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 1000, 60));
		FinalEmissive->A.Connect(0, Blend01);
		FinalEmissive->B.Connect(0, NormalMode2);
		FinalEmissive->Alpha.Connect(0, Alpha12);

		if (EdData)
		{
			EdData->EmissiveColor.Connect(0, FinalEmissive);
		}

		Master->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Master);
		Master->EnsureIsComplete();

		const FMaterialResource* MatRes = Master->GetMaterialResource(GMaxRHIShaderPlatform);
		const TArray<FString> CompileErrs = MatRes ? MatRes->GetCompileErrors() : TArray<FString>();
		if (!CompileErrs.IsEmpty() || (FApp::CanEverRender() && Master->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform)))
		{
			FVFXForgeManifestIR::DetachAndGarbageAsset(*Master);
			OutErrorCode = TEXT("VAT_MASTER_COMPILE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("M_VFX_VAT_Rigid_V1 compile error: %s"), *FString::Join(CompileErrs, TEXT(" | ")));
			return false;
		}

		MasterPkg->GetMetaData().SetValue(Master, TEXT("VFXForge.MasterShaderSchema"), ExpectedMasterSchema);
		FAssetRegistryModule::AssetCreated(Master);
		MasterPkg->MarkPackageDirty();
		Journal.TrackCreated(Master, /*bIsSharedMaster=*/true);
		InOutPackagesToSave.AddUnique(MasterPkg);
		bOutMasterCreated = true;
	}
	else
	{
		Journal.ReusedAssets.Add(Master->GetPathName());
	}

	PinRep->SetArrayField(TEXT("function_inputs"), InPinNames);
	PinRep->SetArrayField(TEXT("function_outputs"), OutPinNames);
	PinRep->SetArrayField(TEXT("wired_customized_uvs"), WiredCustomUVs);
	PinRep->SetNumberField(TEXT("num_customized_uvs"), Master->NumCustomizedUVs);
	OutFunctionPinReport = PinRep;
	OutMasterMaterial = Master;

	// Create/reuse MI_<AssetName> safely (Rule 11: SetMaterialInstanceParent + UpdateMaterialInstance!)
	const FString MIName = FString::Printf(TEXT("MI_%s"), *IR.AssetName);
	const FString MIPkgName = TargetFolder / MIName;
	const FString MIObjPath = MIPkgName + TEXT(".") + MIName;
	UMaterialInstanceConstant* MI = FindObject<UMaterialInstanceConstant>(nullptr, *MIObjPath);
	if (!MI && FPackageName::DoesPackageExist(MIPkgName))
	{
		MI = LoadObject<UMaterialInstanceConstant>(nullptr, *MIObjPath);
	}
	bOutMICreated = (MI == nullptr);
	if (!MI)
	{
		UPackage* MIPkg = CreatePackage(*MIPkgName);
		if (!MIPkg)
		{
			OutErrorCode = TEXT("VAT_MI_PACKAGE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *MIPkgName);
			return false;
		}
		MIPkg->MarkAsFullyLoaded();
		MI = NewObject<UMaterialInstanceConstant>(MIPkg, *MIName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(MI);
		Journal.TrackCreated(MI, /*bIsSharedMaster=*/false);
	}
	else
	{
		Journal.ReusedAssets.Add(MI->GetPathName());
	}

	MI->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceParent(MI, Master);

	// Dump all discovered MI parameters into PinRep for full diagnostics!
	{
		TArray<FMaterialParameterInfo> SInfos, TInfos, SwInfos;
		TArray<FGuid> Ids;
		MI->GetAllScalarParameterInfo(SInfos, Ids);
		MI->GetAllTextureParameterInfo(TInfos, Ids);
		MI->GetAllStaticSwitchParameterInfo(SwInfos, Ids);
		TArray<TSharedPtr<FJsonValue>> SArr, TArr, SwArr;
		for (const FMaterialParameterInfo& I : SInfos) SArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		for (const FMaterialParameterInfo& I : TInfos) TArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		for (const FMaterialParameterInfo& I : SwInfos) SwArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		PinRep->SetArrayField(TEXT("mi_scalar_params"), SArr);
		PinRep->SetArrayField(TEXT("mi_texture_params"), TArr);
		PinRep->SetArrayField(TEXT("mi_static_switch_params"), SwArr);
	}

	// Bind exact SideFX Labs VAT 3.0 internal parameters discovered from Houdini_VAT_RigidBodyDynamics!
	// Note: StaticSwitch parameters MUST be set BEFORE UpdateMaterialInstance() so conditional scalar/texture params become visible!
	if (HasStaticSwitchParamOnMI(MI, TEXT("Auto Playback")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Auto Playback"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Interframe Interpolation")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Interframe Interpolation"), true);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Support Legacy Parameters and Instancing")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Support Legacy Parameters and Instancing"), IR.VatExt.bSupportInstancing);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Load Textures From Material Instance")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Load Textures From Material Instance"), true);
	}
	UMaterialEditingLibrary::UpdateMaterialInstance(MI);

	if (HasTextureParamOnMI(MI, TEXT("Position Texture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("Position Texture"), PosTex);
	}
	if (HasTextureParamOnMI(MI, TEXT("Rotation Texture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("Rotation Texture"), RotTex);
	}
	if (HasScalarParamOnMI(MI, TEXT("Display Frame")))
	{
		// SideFX Labs VAT 3.0 'Display Frame' is 1-based matching Houdini StartFrame (1.0 = Frame 1)
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("Display Frame"), static_cast<float>(IR.VatExt.SourceStartFrame));
	}
	if (HasScalarParamOnMI(MI, TEXT("Houdini FPS")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("Houdini FPS"), IR.VatExt.SampleFps);
	}
	if (HasScalarParamOnMI(MI, TEXT("DiagnosticMode")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("DiagnosticMode"), 0.0f);
	}
	if (IR.VatExt.bHasRealtimeBounds)
	{
		auto SetBnd = [&](const TCHAR* Name, double Val)
		{
			if (HasScalarParamOnMI(MI, FName(Name)))
			{
				UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, FName(Name), static_cast<float>(Val));
			}
		};
		SetBnd(TEXT("Bound Min X"), IR.VatExt.BoundMinCm.X);
		SetBnd(TEXT("Bound Min Y"), IR.VatExt.BoundMinCm.Y);
		SetBnd(TEXT("Bound Min Z"), IR.VatExt.BoundMinCm.Z);
		SetBnd(TEXT("Bound Max X"), IR.VatExt.BoundMaxCm.X);
		SetBnd(TEXT("Bound Max Y"), IR.VatExt.BoundMaxCm.Y);
		SetBnd(TEXT("Bound Max Z"), IR.VatExt.BoundMaxCm.Z);
	}

	UMaterialEditingLibrary::UpdateMaterialInstance(MI);
	MI->PostEditChange();
	MI->EnsureIsComplete();
#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif
	MI->GetOutermost()->MarkPackageDirty();
	InOutPackagesToSave.AddUnique(MI->GetOutermost());
	OutMaterialInstance = MI;
	return true;
}

bool FVFXForgeVATArtifactConsumer::VerifyVATTimelineBoundary(
	const FVFXVATExtIR& VatIR,
	const FString& PosExrPath,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	const int32 ExpectedCount = VatIR.SourceEndFrame - VatIR.SourceStartFrame + 1;
	if (VatIR.SampleCount <= 0 || VatIR.SourceEndFrame < VatIR.SourceStartFrame || VatIR.SampleCount != ExpectedCount)
	{
		OutErrorCode = TEXT("VAT_TIMELINE_BOUNDARY_ERROR");
		OutErrorMessage = FString::Printf(
			TEXT("VAT timeline mismatch: sample_count=%d != (end=%d - start=%d + 1 = %d)."),
			VatIR.SampleCount, VatIR.SourceEndFrame, VatIR.SourceStartFrame, ExpectedCount);
		return false;
	}
	if (VatIR.SampleFps <= 0.0f || !FMath::IsFinite(VatIR.SampleFps))
	{
		OutErrorCode = TEXT("VAT_TIMELINE_BOUNDARY_ERROR");
		OutErrorMessage = FString::Printf(TEXT("Invalid VAT sample_fps=%.3f."), VatIR.SampleFps);
		return false;
	}
	if (!VatIR.PlaybackMode.Equals(TEXT("oneshot_clamp"), ESearchCase::IgnoreCase)
		&& !VatIR.PlaybackMode.Equals(TEXT("loop_periodic"), ESearchCase::IgnoreCase)
		&& !VatIR.PlaybackMode.Equals(TEXT("hold_end"), ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VAT_TIMELINE_BOUNDARY_ERROR");
		OutErrorMessage = FString::Printf(TEXT("Unsupported VAT playback_mode='%s'."), *VatIR.PlaybackMode);
		return false;
	}
	if (!PosExrPath.IsEmpty() && IFileManager::Get().FileExists(*PosExrPath))
	{
		int32 PosW = 0, PosH = 0;
		double MaxAbs = 0.0, UnitFrac = 0.0;
		FString Err;
		if (!DecodeExrRgbaFloatStats(PosExrPath, PosW, PosH, MaxAbs, UnitFrac, Err))
		{
			OutErrorCode = TEXT("VAT_TIMELINE_BOUNDARY_ERROR");
			OutErrorMessage = FString::Printf(TEXT("Failed to inspect VAT EXR height for timeline audit: %s"), *Err);
			return false;
		}
		const bool bIsRemesh = VatIR.Mode.Equals(TEXT("dynamic_remesh"), ESearchCase::IgnoreCase);
		if (bIsRemesh ? (PosW * PosH < VatIR.SampleCount || PosH < 1) : (PosH < VatIR.SampleCount))
		{
			OutErrorCode = TEXT("VAT_TIMELINE_BOUNDARY_ERROR");
			OutErrorMessage = FString::Printf(
				TEXT("VAT position EXR dims (%dx%d) incompatible with declared sample_count (%d) for mode '%s'."),
				PosW, PosH, VatIR.SampleCount, *VatIR.Mode);
			return false;
		}
	}
	return true;
}

bool FVFXForgeVATArtifactConsumer::VerifyTwoPassTransaction(
	const FVFXVATExtIR& VatIR,
	const FString& ActualLookupSha,
	const FString& ActualPosSha,
	const FString& ActualRotSha,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (!VatIR.bHasTwoPassTransaction)
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = TEXT("Dynamic remeshing VAT requires two_pass_transaction metadata block.");
		return false;
	}
	if (VatIR.Pass1GenerationId.IsEmpty() || VatIR.Pass2GenerationId.IsEmpty()
		|| !VatIR.Pass1GenerationId.Equals(VatIR.Pass2GenerationId, ESearchCase::CaseSensitive))
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Dynamic remeshing Pass 1 vs Pass 2 generation_id mismatch: '%s' vs '%s'."),
			*VatIR.Pass1GenerationId, *VatIR.Pass2GenerationId);
		return false;
	}
	if (VatIR.SimCacheSha256.IsEmpty() || VatIR.SettingsSha256.IsEmpty())
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = TEXT("Dynamic remeshing two_pass_transaction missing sim_cache_sha256 or settings_sha256.");
		return false;
	}
	if (!VatIR.LookupSha256.IsEmpty() && !ActualLookupSha.Equals(VatIR.LookupSha256, ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Lookup EXR SHA-256 differs from two_pass_transaction.lookup_sha256 (%s vs %s)."), *ActualLookupSha, *VatIR.LookupSha256);
		return false;
	}
	if (!VatIR.PosSha256.IsEmpty() && !ActualPosSha.Equals(VatIR.PosSha256, ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Position EXR SHA-256 differs from two_pass_transaction.pos_sha256 (%s vs %s)."), *ActualPosSha, *VatIR.PosSha256);
		return false;
	}
	if (!VatIR.RotSha256.IsEmpty() && !ActualRotSha.Equals(VatIR.RotSha256, ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VAT_EXPORT_GENERATION_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Rotation/Normal EXR SHA-256 differs from two_pass_transaction.rot_sha256 (%s vs %s)."), *ActualRotSha, *VatIR.RotSha256);
		return false;
	}
	return true;
}

bool FVFXForgeVATArtifactConsumer::VerifyLookupTextureIntegrity(
	UTexture2D* LookupTex,
	const FString& LookupExrPath,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	if (!LookupTex)
	{
		OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
		OutErrorMessage = TEXT("Lookup table UTexture2D is null.");
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}

	const EPixelFormat PF = LookupTex->GetPixelFormat();
	const bool bIsLosslessFloat = (LookupTex->CompressionSettings == TC_HDR_F32)
		&& (PF == PF_A32B32G32R32F || PF == PF_FloatRGBA)
		&& !LookupTex->CompressionNoAlpha;
	const bool bNearest = (LookupTex->Filter == TF_Nearest);
	const bool bNoMips = (LookupTex->MipGenSettings == TMGS_NoMipmaps);
	const bool bLinear = (LookupTex->SRGB == 0);
	const bool bNeverStream = (LookupTex->NeverStream != 0);

	Rep->SetStringField(TEXT("asset_path"), LookupTex->GetPathName());
	Rep->SetStringField(TEXT("compression"), FVFXForgeManifestIR::DescribeCompression(LookupTex->CompressionSettings));
	Rep->SetStringField(TEXT("pixel_format"), GPixelFormats[PF].Name);
	Rep->SetBoolField(TEXT("filter_nearest"), bNearest);
	Rep->SetBoolField(TEXT("no_mipmaps"), bNoMips);
	Rep->SetBoolField(TEXT("linear"), bLinear);
	Rep->SetBoolField(TEXT("never_stream"), bNeverStream);
	Rep->SetBoolField(TEXT("lossless_float"), bIsLosslessFloat);

	if (!bIsLosslessFloat || !bNearest || !bNoMips || !bLinear || !bNeverStream)
	{
		OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
		OutErrorMessage = FString::Printf(
			TEXT("Lookup table texture violates lossless integer-address contract (lossless=%d nearest=%d no_mips=%d linear=%d never_stream=%d pf=%s)."),
			bIsLosslessFloat ? 1 : 0, bNearest ? 1 : 0, bNoMips ? 1 : 0, bLinear ? 1 : 0, bNeverStream ? 1 : 0, GPixelFormats[PF].Name);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		Rep->SetStringField(TEXT("error_message"), OutErrorMessage);
		return false;
	}

	if (!LookupExrPath.IsEmpty() && IFileManager::Get().FileExists(*LookupExrPath))
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *LookupExrPath) || Bytes.IsEmpty())
		{
			OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not read lookup EXR: %s"), *LookupExrPath);
			Rep->SetBoolField(TEXT("success"), false);
			return false;
		}
		IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrap = ImgMod.CreateImageWrapper(EImageFormat::EXR);
		TArray64<uint8> Raw;
		if (!Wrap.IsValid() || !Wrap->SetCompressed(Bytes.GetData(), Bytes.Num())
			|| !Wrap->GetRaw(ERGBFormat::RGBAF, 32, Raw))
		{
			OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Failed to decode lookup EXR: %s"), *LookupExrPath);
			Rep->SetBoolField(TEXT("success"), false);
			return false;
		}
		const int32 W = Wrap->GetWidth();
		const int32 H = Wrap->GetHeight();
		const float* FData = reinterpret_cast<const float*>(Raw.GetData());
		const int32 NumPx = W * H;
		int32 NonFinite = 0;
		int32 NonZero = 0;
		for (int32 i = 0; i < NumPx; ++i)
		{
			const float R = FData[i * 4 + 0];
			const float G = FData[i * 4 + 1];
			const float B = FData[i * 4 + 2];
			const float A = FData[i * 4 + 3];
			if (!FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A))
			{
				NonFinite++;
			}
			else if (FMath::Abs(R) > 1e-6f || FMath::Abs(G) > 1e-6f || FMath::Abs(B) > 1e-6f)
			{
				NonZero++;
			}
		}
		Rep->SetNumberField(TEXT("width"), W);
		Rep->SetNumberField(TEXT("height"), H);
		Rep->SetNumberField(TEXT("non_finite_pixels"), NonFinite);
		Rep->SetNumberField(TEXT("non_zero_pixels"), NonZero);
		if (NonFinite > 0 || NonZero == 0)
		{
			OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Lookup EXR failed numerical integrity (non_finite=%d non_zero=%d)."), NonFinite, NonZero);
			Rep->SetBoolField(TEXT("success"), false);
			Rep->SetStringField(TEXT("error_code"), OutErrorCode);
			return false;
		}
	}

	Rep->SetBoolField(TEXT("success"), true);
	return true;
}

namespace
{
bool CompileVATMaterialUnified(
	const TCHAR* MasterName,
	const TCHAR* ExpectedMasterSchema,
	const FLinearColor& BeautyTint,
	const FLinearColor& BeautySpecTint,
	bool bEnableInterframeInterp,
	const FVFXCanonicalAssetIR& IR,
	UMaterialFunction* LabsFunc,
	UTexture2D* PosTex,
	UTexture2D* RotTex,
	UTexture2D* LookupTex,
	const FString& TargetFolder,
	const FString& MasterFolder,
	FVFXSagaJournal& Journal,
	TArray<UPackage*>& InOutPackagesToSave,
	UMaterial*& OutMasterMaterial,
	UMaterialInstanceConstant*& OutMaterialInstance,
	bool& bOutMasterCreated,
	bool& bOutMICreated,
	TSharedPtr<FJsonObject>& OutFunctionPinReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutMasterMaterial = nullptr;
	OutMaterialInstance = nullptr;
	bOutMasterCreated = false;
	bOutMICreated = false;

	if (!LabsFunc || !PosTex || !RotTex)
	{
		OutErrorCode = TEXT("VAT_MATERIAL_MISSING_INPUTS");
		OutErrorMessage = FString::Printf(TEXT("LabsFunc, PosTex, and RotTex are required to compile %s."), MasterName);
		return false;
	}

	const FString MasterPkgName = MasterFolder / MasterName;
	const FString MasterObjPath = MasterPkgName + TEXT(".") + MasterName;
	UMaterial* Master = FindObject<UMaterial>(nullptr, *MasterObjPath);
	if (!Master && FPackageName::DoesPackageExist(MasterPkgName))
	{
		Master = LoadObject<UMaterial>(nullptr, *MasterObjPath);
	}

	bool bNeedRebuildMaster = (Master == nullptr);
	if (Master)
	{
		FString ExistingSchema;
		if (UPackage* ExistingPkg = Master->GetOutermost())
		{
			ExistingSchema = ExistingPkg->GetMetaData().GetValue(Master, TEXT("VFXForge.MasterShaderSchema"));
		}
		if (!ExistingSchema.Equals(ExpectedMasterSchema))
		{
			bNeedRebuildMaster = true;
		}
	}

	TSharedRef<FJsonObject> PinRep = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> InPinNames, OutPinNames, WiredCustomUVs;

	if (bNeedRebuildMaster)
	{
		UPackage* MasterPkg = nullptr;
		if (!Master)
		{
			MasterPkg = CreatePackage(*MasterPkgName);
			if (!MasterPkg)
			{
				OutErrorCode = TEXT("VAT_MASTER_PACKAGE_FAILED");
				OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *MasterPkgName);
				return false;
			}
			MasterPkg->MarkAsFullyLoaded();

			UMaterialFactoryNew* MatFactory = NewObject<UMaterialFactoryNew>();
			Master = Cast<UMaterial>(MatFactory->FactoryCreateNew(
				UMaterial::StaticClass(), MasterPkg, FName(MasterName),
				RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
			if (!Master)
			{
				OutErrorCode = TEXT("VAT_MASTER_CREATE_FAILED");
				OutErrorMessage = FString::Printf(TEXT("Failed to allocate %s."), MasterName);
				return false;
			}
		}
		else
		{
			MasterPkg = Master->GetOutermost();
			Master->Modify();
			UMaterialEditingLibrary::DeleteAllMaterialExpressions(Master);
		}

		Master->MaterialDomain = MD_Surface;
		Master->BlendMode = BLEND_Opaque;
		Master->SetShadingModel(MSM_Unlit);
		Master->TwoSided = true;
		Master->bTangentSpaceNormal = false;
		Master->SetUsageByFlag(MATUSAGE_NiagaraMeshParticles, true);
		Master->SetUsageByFlag(MATUSAGE_StaticLighting, false);

		auto NewExpr = [Master](UClass* Cls, int32 X, int32 Y)
		{
			return UMaterialEditingLibrary::CreateMaterialExpression(Master, Cls, X, Y);
		};
		auto MakeScalar = [&](const TCHAR* Name, float Val, int32 X, int32 Y)
		{
			UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
			if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
			return N;
		};
		auto MakeConst = [&](float Val, int32 X, int32 Y)
		{
			UMaterialExpressionConstant* C = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), X, Y));
			if (C) { C->R = Val; }
			return C;
		};

		UMaterialExpressionMaterialFunctionCall* VatCall = Cast<UMaterialExpressionMaterialFunctionCall>(
			NewExpr(UMaterialExpressionMaterialFunctionCall::StaticClass(), -600, 0));
		VatCall->SetMaterialFunction(LabsFunc);
		VatCall->UpdateFromFunctionResource();

		for (int32 i = 0; i < VatCall->FunctionInputs.Num(); ++i)
		{
			InPinNames.Add(MakeShared<FJsonValueString>(VatCall->FunctionInputs[i].Input.InputName.ToString()));
		}

		int32 OutWpoIdx = INDEX_NONE;
		int32 OutNormalIdx = INDEX_NONE;
		TMap<int32, int32> CustomUVOutputMap;
		int32 MaxCustomUVChannel = 0;

		for (int32 i = 0; i < VatCall->FunctionOutputs.Num(); ++i)
		{
			const FString Name = VatCall->FunctionOutputs[i].Output.OutputName.ToString();
			OutPinNames.Add(MakeShared<FJsonValueString>(Name));
			if (Name.Contains(TEXT("World Position Offset"), ESearchCase::IgnoreCase))
			{
				OutWpoIdx = i;
			}
			else if (Name.StartsWith(TEXT("Normal"), ESearchCase::IgnoreCase) && OutNormalIdx == INDEX_NONE)
			{
				OutNormalIdx = i;
			}
			else if (Name.StartsWith(TEXT("Customized UV"), ESearchCase::IgnoreCase))
			{
				FString Tail = Name.Mid(13).TrimStart();
				if (Tail.Len() > 0 && FChar::IsDigit(Tail[0]))
				{
					const int32 UVChan = Tail[0] - TEXT('0');
					if (UVChan >= 0 && UVChan <= 7 && !Name.Contains(TEXT("ISM/HISM"), ESearchCase::IgnoreCase))
					{
						CustomUVOutputMap.Add(UVChan, i);
						MaxCustomUVChannel = FMath::Max(MaxCustomUVChannel, UVChan);
					}
				}
			}
		}

		if (OutWpoIdx == INDEX_NONE)
		{
			FVFXForgeManifestIR::DetachAndGarbageAsset(*Master);
			OutErrorCode = TEXT("VAT_FUNCTION_OUTPUT_MISSING");
			OutErrorMessage = FString::Printf(TEXT("%s did not expose a 'World Position Offset' output pin."), *LabsFunc->GetName());
			return false;
		}

		UMaterialEditorOnlyData* EdData = Master->GetEditorOnlyData();
		if (!CustomUVOutputMap.IsEmpty() && EdData)
		{
			Master->NumCustomizedUVs = MaxCustomUVChannel + 1;
			if (!CustomUVOutputMap.Contains(0))
			{
				UMaterialExpressionTextureCoordinate* TC0 = Cast<UMaterialExpressionTextureCoordinate>(
					NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -100, 480));
				EdData->CustomizedUVs[0].Connect(0, TC0);
			}
			for (const TPair<int32, int32>& Pair : CustomUVOutputMap)
			{
				const int32 UVChan = Pair.Key;
				const int32 OutIdx = Pair.Value;
				if (UVChan >= 0 && UVChan < UE_ARRAY_COUNT(EdData->CustomizedUVs))
				{
					EdData->CustomizedUVs[UVChan].Connect(OutIdx, VatCall);
					WiredCustomUVs.Add(MakeShared<FJsonValueString>(FString::Printf(
						TEXT("UV%d<-out[%d]:%s"), UVChan, OutIdx, *VatCall->FunctionOutputs[OutIdx].Output.OutputName.ToString())));
				}
			}
		}
		if (EdData)
		{
			EdData->WorldPositionOffset.Connect(OutWpoIdx, VatCall);
		}

		UMaterialExpressionNormalize* NormUnit = Cast<UMaterialExpressionNormalize>(NewExpr(UMaterialExpressionNormalize::StaticClass(), -120, -40));
		if (OutNormalIdx != INDEX_NONE)
		{
			NormUnit->VectorInput.Connect(OutNormalIdx, VatCall);
		}
		else
		{
			UMaterialExpressionVertexNormalWS* VN = Cast<UMaterialExpressionVertexNormalWS>(NewExpr(UMaterialExpressionVertexNormalWS::StaticClass(), -320, -40));
			NormUnit->VectorInput.Connect(0, VN);
		}

		UMaterialExpressionVertexColor* VCol = Cast<UMaterialExpressionVertexColor>(NewExpr(UMaterialExpressionVertexColor::StaticClass(), -360, -340));
		UMaterialExpressionConstant3Vector* TintC = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), -360, -260));
		TintC->Constant = BeautyTint;
		UMaterialExpressionMultiply* TintedCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -220, -320));
		TintedCol->A.Connect(0, VCol);
		TintedCol->B.Connect(0, TintC);

		UMaterialExpressionConstant3Vector* KeyDir = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), -260, -180));
		KeyDir->Constant = FLinearColor(0.577f, -0.577f, 0.577f, 1.0f);
		UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(NewExpr(UMaterialExpressionDotProduct::StaticClass(), 40, -140));
		NdotL->A.Connect(0, NormUnit);
		NdotL->B.Connect(0, KeyDir);
		UMaterialExpressionClamp* NdotLSat = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 160, -140));
		NdotLSat->MinDefault = 0.0f; NdotLSat->MaxDefault = 1.0f;
		NdotLSat->Input.Connect(0, NdotL);

		UMaterialExpressionConstant* SpecExp = MakeConst(8.0f, 160, -240);
		UMaterialExpressionPower* SpecPow = Cast<UMaterialExpressionPower>(NewExpr(UMaterialExpressionPower::StaticClass(), 280, -200));
		SpecPow->Base.Connect(0, NdotLSat);
		SpecPow->Exponent.Connect(0, SpecExp);

		UMaterialExpressionConstant* DiffScale = MakeConst(0.75f, 160, -60);
		UMaterialExpressionMultiply* DiffMul = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 280, -100));
		DiffMul->A.Connect(0, NdotLSat);
		DiffMul->B.Connect(0, DiffScale);
		UMaterialExpressionConstant* AmbC = MakeConst(0.28f, 280, -20);
		UMaterialExpressionAdd* LitBase = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 400, -80));
		LitBase->A.Connect(0, DiffMul);
		LitBase->B.Connect(0, AmbC);

		UMaterialExpressionMultiply* BodyCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 520, -200));
		BodyCol->A.Connect(0, TintedCol);
		BodyCol->B.Connect(0, LitBase);

		UMaterialExpressionConstant3Vector* SpecTint = Cast<UMaterialExpressionConstant3Vector>(NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), 400, -300));
		SpecTint->Constant = BeautySpecTint;
		UMaterialExpressionMultiply* SpecCol = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 520, -280));
		SpecCol->A.Connect(0, SpecPow);
		SpecCol->B.Connect(0, SpecTint);

		UMaterialExpressionAdd* BeautyMode0 = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 660, -220));
		BeautyMode0->A.Connect(0, BodyCol);
		BeautyMode0->B.Connect(0, SpecCol);

		// DiagnosticMode=1: Post-WPO WorldPosition encoded as (WP + 256) / 512
		UMaterialExpressionWorldPosition* WorldPosNode = Cast<UMaterialExpressionWorldPosition>(
			NewExpr(UMaterialExpressionWorldPosition::StaticClass(), 300, 80));
		WorldPosNode->WorldPositionShaderOffset = WPT_Default;
		UMaterialExpressionConstant* Bias256 = MakeConst(256.0f, 300, 150);
		UMaterialExpressionAdd* PosBiased = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 440, 80));
		PosBiased->A.Connect(0, WorldPosNode);
		PosBiased->B.Connect(0, Bias256);
		UMaterialExpressionConstant* Inv512 = MakeConst(1.0f / 512.0f, 440, 150);
		UMaterialExpressionMultiply* PosEncoded = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 580, 80));
		PosEncoded->A.Connect(0, PosBiased);
		PosEncoded->B.Connect(0, Inv512);

		// DiagnosticMode=2: Post-WPO WorldNormal * 0.5 + 0.5
		UMaterialExpressionConstant* HalfC = MakeConst(0.5f, 300, 220);
		UMaterialExpressionMultiply* NormHalf = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 440, 200));
		NormHalf->A.Connect(0, NormUnit);
		NormHalf->B.Connect(0, HalfC);
		UMaterialExpressionAdd* NormalMode2 = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 580, 200));
		NormalMode2->A.Connect(0, NormHalf);
		NormalMode2->B.Connect(0, HalfC);

		UMaterialExpressionScalarParameter* DiagMode = MakeScalar(TEXT("DiagnosticMode"), 0.0f, 440, 340);
		UMaterialExpressionClamp* Alpha01 = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 620, 320));
		Alpha01->MinDefault = 0.0f; Alpha01->MaxDefault = 1.0f;
		Alpha01->Input.Connect(0, DiagMode);

		UMaterialExpressionConstant* OneC = MakeConst(1.0f, 440, 420);
		UMaterialExpressionSubtract* ModeMinus1 = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), 620, 420));
		ModeMinus1->A.Connect(0, DiagMode);
		ModeMinus1->B.Connect(0, OneC);
		UMaterialExpressionClamp* Alpha12 = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 760, 420));
		Alpha12->MinDefault = 0.0f; Alpha12->MaxDefault = 1.0f;
		Alpha12->Input.Connect(0, ModeMinus1);

		UMaterialExpressionLinearInterpolate* Blend01 = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 840, -40));
		Blend01->A.Connect(0, BeautyMode0);
		Blend01->B.Connect(0, PosEncoded);
		Blend01->Alpha.Connect(0, Alpha01);

		UMaterialExpressionLinearInterpolate* FinalEmissive = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 1000, 60));
		FinalEmissive->A.Connect(0, Blend01);
		FinalEmissive->B.Connect(0, NormalMode2);
		FinalEmissive->Alpha.Connect(0, Alpha12);

		if (EdData)
		{
			EdData->EmissiveColor.Connect(0, FinalEmissive);
		}

		Master->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Master);
		Master->EnsureIsComplete();

		const FMaterialResource* MatRes = Master->GetMaterialResource(GMaxRHIShaderPlatform);
		const TArray<FString> CompileErrs = MatRes ? MatRes->GetCompileErrors() : TArray<FString>();
		if (!CompileErrs.IsEmpty() || (FApp::CanEverRender() && Master->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform)))
		{
			FVFXForgeManifestIR::DetachAndGarbageAsset(*Master);
			OutErrorCode = TEXT("VAT_MASTER_COMPILE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("%s compile error: %s"), MasterName, *FString::Join(CompileErrs, TEXT(" | ")));
			return false;
		}

		MasterPkg->GetMetaData().SetValue(Master, TEXT("VFXForge.MasterShaderSchema"), ExpectedMasterSchema);
		FAssetRegistryModule::AssetCreated(Master);
		MasterPkg->MarkPackageDirty();
		Journal.TrackCreated(Master, /*bIsSharedMaster=*/true);
		InOutPackagesToSave.AddUnique(MasterPkg);
		bOutMasterCreated = true;
	}
	else
	{
		Journal.ReusedAssets.Add(Master->GetPathName());
	}

	PinRep->SetArrayField(TEXT("function_inputs"), InPinNames);
	PinRep->SetArrayField(TEXT("function_outputs"), OutPinNames);
	PinRep->SetArrayField(TEXT("wired_customized_uvs"), WiredCustomUVs);
	PinRep->SetNumberField(TEXT("num_customized_uvs"), Master->NumCustomizedUVs);
	OutFunctionPinReport = PinRep;
	OutMasterMaterial = Master;

	// Create/reuse MI_<AssetName> safely (Rule 11)
	const FString MIName = FString::Printf(TEXT("MI_%s"), *IR.AssetName);
	const FString MIPkgName = TargetFolder / MIName;
	const FString MIObjPath = MIPkgName + TEXT(".") + MIName;
	UMaterialInstanceConstant* MI = FindObject<UMaterialInstanceConstant>(nullptr, *MIObjPath);
	if (!MI && FPackageName::DoesPackageExist(MIPkgName))
	{
		MI = LoadObject<UMaterialInstanceConstant>(nullptr, *MIObjPath);
	}
	bOutMICreated = (MI == nullptr);
	if (!MI)
	{
		UPackage* MIPkg = CreatePackage(*MIPkgName);
		if (!MIPkg)
		{
			OutErrorCode = TEXT("VAT_MI_PACKAGE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *MIPkgName);
			return false;
		}
		MIPkg->MarkAsFullyLoaded();
		MI = NewObject<UMaterialInstanceConstant>(MIPkg, *MIName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(MI);
		Journal.TrackCreated(MI, /*bIsSharedMaster=*/false);
	}
	else
	{
		Journal.ReusedAssets.Add(MI->GetPathName());
	}

	MI->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceParent(MI, Master);

	// Set StaticSwitch params BEFORE UpdateMaterialInstance() so conditional params appear!
	if (HasStaticSwitchParamOnMI(MI, TEXT("Auto Playback")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Auto Playback"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Interframe Interpolation")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Interframe Interpolation"), bEnableInterframeInterp);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Support Legacy Parameters and Instancing")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Support Legacy Parameters and Instancing"), IR.VatExt.bSupportInstancing);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Load Textures From Material Instance")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Load Textures From Material Instance"), true);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Use Two Position Textures")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Use Two Position Textures"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Two Position Textures")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Two Position Textures"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Positions Require Two Textures")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Positions Require Two Textures"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Use Compressed Normals")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Use Compressed Normals"), false);
	}
	if (HasStaticSwitchParamOnMI(MI, TEXT("Compressed Normals Are in Position Alpha")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(MI, TEXT("Compressed Normals Are in Position Alpha"), false);
	}
	UMaterialEditingLibrary::UpdateMaterialInstance(MI);

	// Discover all active MI parameters AFTER switch update and bind textures/scalars accurately
	TArray<FMaterialParameterInfo> SInfos, TInfos, SwInfos;
	TArray<FGuid> Ids;
	MI->GetAllScalarParameterInfo(SInfos, Ids);
	MI->GetAllTextureParameterInfo(TInfos, Ids);
	MI->GetAllStaticSwitchParameterInfo(SwInfos, Ids);
	{
		TArray<TSharedPtr<FJsonValue>> SArr, TArr, SwArr;
		for (const FMaterialParameterInfo& I : SInfos) SArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		for (const FMaterialParameterInfo& I : TInfos) TArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		for (const FMaterialParameterInfo& I : SwInfos) SwArr.Add(MakeShared<FJsonValueString>(I.Name.ToString()));
		PinRep->SetArrayField(TEXT("mi_scalar_params"), SArr);
		PinRep->SetArrayField(TEXT("mi_texture_params"), TArr);
		PinRep->SetArrayField(TEXT("mi_static_switch_params"), SwArr);
	}

	// Bind Position / Rotation(or Normal) / Lookup textures across Rigid, Soft, and DynamicRemeshing naming conventions!
	for (const FMaterialParameterInfo& TI : TInfos)
	{
		const FString Name = TI.Name.ToString();
		if (Name.Contains(TEXT("Lookup"), ESearchCase::IgnoreCase))
		{
			if (LookupTex)
			{
				UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TI.Name, LookupTex);
			}
		}
		else if (Name.Contains(TEXT("Position"), ESearchCase::IgnoreCase) && !Name.Contains(TEXT("2"), ESearchCase::IgnoreCase))
		{
			UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TI.Name, PosTex);
		}
		else if (Name.Contains(TEXT("Rotation"), ESearchCase::IgnoreCase) || Name.Contains(TEXT("Normal"), ESearchCase::IgnoreCase))
		{
			UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TI.Name, RotTex);
		}
	}

	if (HasScalarParamOnMI(MI, TEXT("Display Frame")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("Display Frame"), static_cast<float>(IR.VatExt.SourceStartFrame));
	}
	if (HasScalarParamOnMI(MI, TEXT("Houdini FPS")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("Houdini FPS"), IR.VatExt.SampleFps);
	}
	if (HasScalarParamOnMI(MI, TEXT("DiagnosticMode")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("DiagnosticMode"), 0.0f);
	}
	if (IR.VatExt.bHasRealtimeBounds)
	{
		auto SetBnd = [&](const TCHAR* Name, double Val)
		{
			if (HasScalarParamOnMI(MI, FName(Name)))
			{
				UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, FName(Name), static_cast<float>(Val));
			}
		};
		SetBnd(TEXT("Bound Min X"), IR.VatExt.BoundMinCm.X);
		SetBnd(TEXT("Bound Min Y"), IR.VatExt.BoundMinCm.Y);
		SetBnd(TEXT("Bound Min Z"), IR.VatExt.BoundMinCm.Z);
		SetBnd(TEXT("Bound Max X"), IR.VatExt.BoundMaxCm.X);
		SetBnd(TEXT("Bound Max Y"), IR.VatExt.BoundMaxCm.Y);
		SetBnd(TEXT("Bound Max Z"), IR.VatExt.BoundMaxCm.Z);
	}

	UMaterialEditingLibrary::UpdateMaterialInstance(MI);
	MI->PostEditChange();
	MI->EnsureIsComplete();
#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif
	MI->GetOutermost()->MarkPackageDirty();
	InOutPackagesToSave.AddUnique(MI->GetOutermost());
	OutMaterialInstance = MI;
	return true;
}
} // namespace

bool FVFXForgeVATArtifactConsumer::CompileSoftVATMaterial(
	const FVFXCanonicalAssetIR& IR,
	UMaterialFunction* LabsSoftFunc,
	UTexture2D* PosTex,
	UTexture2D* RotTex,
	const FString& TargetFolder,
	const FString& MasterFolder,
	FVFXSagaJournal& Journal,
	TArray<UPackage*>& InOutPackagesToSave,
	UMaterial*& OutMasterMaterial,
	UMaterialInstanceConstant*& OutMaterialInstance,
	bool& bOutMasterCreated,
	bool& bOutMICreated,
	TSharedPtr<FJsonObject>& OutFunctionPinReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	return CompileVATMaterialUnified(
		SoftVATMasterName,
		TEXT("v1.6_vat3_soft_v2"),
		FLinearColor(0.95f, 0.72f, 0.28f, 1.0f),
		FLinearColor(1.0f, 0.92f, 0.70f, 1.0f),
		/*bEnableInterframeInterp=*/true,
		IR, LabsSoftFunc, PosTex, RotTex, /*LookupTex=*/nullptr,
		TargetFolder, MasterFolder, Journal, InOutPackagesToSave,
		OutMasterMaterial, OutMaterialInstance, bOutMasterCreated, bOutMICreated,
		OutFunctionPinReport, OutErrorCode, OutErrorMessage);
}

bool FVFXForgeVATArtifactConsumer::CompileDynamicRemeshVATMaterial(
	const FVFXCanonicalAssetIR& IR,
	UMaterialFunction* LabsRemeshFunc,
	UTexture2D* PosTex,
	UTexture2D* RotTex,
	UTexture2D* LookupTex,
	const FString& TargetFolder,
	const FString& MasterFolder,
	FVFXSagaJournal& Journal,
	TArray<UPackage*>& InOutPackagesToSave,
	UMaterial*& OutMasterMaterial,
	UMaterialInstanceConstant*& OutMaterialInstance,
	bool& bOutMasterCreated,
	bool& bOutMICreated,
	TSharedPtr<FJsonObject>& OutFunctionPinReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (!LookupTex)
	{
		OutErrorCode = TEXT("VAT_LOOKUP_INTEGRITY_FAILED");
		OutErrorMessage = TEXT("Dynamic remeshing VAT requires a valid Lookup Table texture.");
		return false;
	}
	return CompileVATMaterialUnified(
		DynamicRemeshVATMasterName,
		TEXT("v1.6_vat3_remesh_v2"),
		FLinearColor(0.18f, 0.78f, 0.98f, 1.0f),
		FLinearColor(0.80f, 0.96f, 1.0f, 1.0f),
		/*bEnableInterframeInterp=*/false,
		IR, LabsRemeshFunc, PosTex, RotTex, LookupTex,
		TargetFolder, MasterFolder, Journal, InOutPackagesToSave,
		OutMasterMaterial, OutMaterialInstance, bOutMasterCreated, bOutMICreated,
		OutFunctionPinReport, OutErrorCode, OutErrorMessage);
}
