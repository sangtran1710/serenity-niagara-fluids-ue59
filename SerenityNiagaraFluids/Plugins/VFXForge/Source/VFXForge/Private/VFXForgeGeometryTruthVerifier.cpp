#include "VFXForgeGeometryTruthVerifier.h"

#include "VFXForgeMeshIntegrityVerifier.h"
#include "VFXForgeRenderVerifier.h"
#include "VFXForgeTextureFidelityVerifier.h"

#include "Animation/AnimSequence.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Factories/MaterialFactoryNew.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PreviewScene.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "RenderingThread.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshResources.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace
{
TSharedRef<FJsonObject> MakeGeoTruthErr(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

double PercentileSortedGeo(TArray<double>& Values, double Pct)
{
	if (Values.IsEmpty()) return 0.0;
	Values.Sort();
	const double IdxD = FMath::Clamp(Pct / 100.0, 0.0, 1.0) * static_cast<double>(Values.Num() - 1);
	return Values[FMath::Clamp(FMath::RoundToInt(IdxD), 0, Values.Num() - 1)];
}

struct FExrFloatImage
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<FVector4d> Pixels; // RGBA float64 promoted from EXR 32f

	bool Load(const FString& DiskPath, FString& OutErr)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *DiskPath) || Bytes.IsEmpty())
		{
			OutErr = FString::Printf(TEXT("Could not read EXR: %s"), *DiskPath);
			return false;
		}
		IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::EXR);
		if (!Wrap.IsValid() || !Wrap->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			OutErr = FString::Printf(TEXT("Could not parse EXR header: %s"), *DiskPath);
			return false;
		}
		Width = Wrap->GetWidth();
		Height = Wrap->GetHeight();
		TArray64<uint8> Raw;
		if (!Wrap->GetRaw(ERGBFormat::RGBAF, 32, Raw) || Raw.Num() < static_cast<int64>(Width) * Height * 16)
		{
			OutErr = FString::Printf(TEXT("Could not decode RGBAF32 EXR: %s"), *DiskPath);
			return false;
		}
		const float* F = reinterpret_cast<const float*>(Raw.GetData());
		Pixels.SetNumUninitialized(Width * Height);
		for (int32 i = 0; i < Width * Height; ++i)
		{
			Pixels[i] = FVector4d(F[i * 4 + 0], F[i * 4 + 1], F[i * 4 + 2], F[i * 4 + 3]);
		}
		return Width > 0 && Height > 0;
	}

	FVector4d SampleNearest(int32 X, int32 Y) const
	{
		const int32 CX = FMath::Clamp(X, 0, Width - 1);
		const int32 CY = FMath::Clamp(Y, 0, Height - 1);
		return Pixels[CY * Width + CX];
	}
};

struct FGtPieceRest
{
	int32 PieceId = -1;
	FString Name;
	FString Role;
	FVector3d PivotRestUeCm = FVector3d::ZeroVector;
	TArray<FVector3d> RepVertsLocalUeCm;
	TArray<FVector3d> RepNormalsLocalUe;
};

struct FGtPieceFrameState
{
	int32 PieceId = -1;
	FVector3d PivotWorldUeCm = FVector3d::ZeroVector;
	FVector3d DeltaPosUeCm = FVector3d::ZeroVector;
	FQuat4d OrientUe = FQuat4d::Identity;
	FVector3d AngularVelUeRadS = FVector3d::ZeroVector;
	TArray<FVector3d> WorldVertsUeCm;
	TArray<FVector3d> WorldNormalsUe;
};

struct FGtFrame
{
	double Frame = 1.0;
	bool bIsSubframe = false;
	TMap<int32, FGtPieceFrameState> Pieces;
};

struct FHoudiniRigidGroundTruth
{
	double Fps = 24.0;
	int32 StartFrame = 1;
	int32 EndFrame = 24;
	TMap<int32, FGtPieceRest> PiecesRest;
	TArray<FGtFrame> Frames;

	static bool ReadVec3(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector3d& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, A) || !A || A->Num() < 3) return false;
		Out = FVector3d((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		return true;
	}

	static bool ReadQuat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FQuat4d& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, A) || !A || A->Num() < 4) return false;
		Out = FQuat4d((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber(), (*A)[3]->AsNumber()).GetNormalized();
		return true;
	}

	bool Load(const FString& Path, FString& OutErr)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutErr = FString::Printf(TEXT("Could not load ground truth JSON: %s"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutErr = TEXT("Failed to parse ground truth JSON.");
			return false;
		}
		Root->TryGetNumberField(TEXT("fps"), Fps);
		double Sf = 1.0, Ef = 24.0;
		Root->TryGetNumberField(TEXT("start_frame"), Sf);
		Root->TryGetNumberField(TEXT("end_frame"), Ef);
		StartFrame = static_cast<int32>(Sf);
		EndFrame = static_cast<int32>(Ef);

		const TArray<TSharedPtr<FJsonValue>>* PiecesArr = nullptr;
		if (!Root->TryGetArrayField(TEXT("pieces"), PiecesArr) || !PiecesArr)
		{
			OutErr = TEXT("Ground truth missing pieces array.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V : *PiecesArr)
		{
			const TSharedPtr<FJsonObject> P = V->AsObject();
			FGtPieceRest R;
			R.PieceId = static_cast<int32>(P->GetNumberField(TEXT("piece_id")));
			R.Name = P->GetStringField(TEXT("name"));
			P->TryGetStringField(TEXT("role"), R.Role);
			ReadVec3(P, TEXT("pivot_rest_ue_cm"), R.PivotRestUeCm);
			const TArray<TSharedPtr<FJsonValue>>* LvArr = nullptr;
			if (P->TryGetArrayField(TEXT("representative_vertices_local_ue_cm"), LvArr) && LvArr)
			{
				for (const TSharedPtr<FJsonValue>& Item : *LvArr)
				{
					const TArray<TSharedPtr<FJsonValue>>& Tri = Item->AsArray();
					if (Tri.Num() >= 3) R.RepVertsLocalUeCm.Add(FVector3d(Tri[0]->AsNumber(), Tri[1]->AsNumber(), Tri[2]->AsNumber()));
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* LnArr = nullptr;
			if (P->TryGetArrayField(TEXT("representative_normals_local_ue"), LnArr) && LnArr)
			{
				for (const TSharedPtr<FJsonValue>& Item : *LnArr)
				{
					const TArray<TSharedPtr<FJsonValue>>& Tri = Item->AsArray();
					if (Tri.Num() >= 3) R.RepNormalsLocalUe.Add(FVector3d(Tri[0]->AsNumber(), Tri[1]->AsNumber(), Tri[2]->AsNumber()));
				}
			}
			PiecesRest.Add(R.PieceId, MoveTemp(R));
		}

		const TArray<TSharedPtr<FJsonValue>>* FramesArr = nullptr;
		if (!Root->TryGetArrayField(TEXT("frames"), FramesArr) || !FramesArr)
		{
			OutErr = TEXT("Ground truth missing frames array.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& FV : *FramesArr)
		{
			const TSharedPtr<FJsonObject> FO = FV->AsObject();
			FGtFrame Fr;
			Fr.Frame = FO->GetNumberField(TEXT("frame"));
			FO->TryGetBoolField(TEXT("is_subframe"), Fr.bIsSubframe);
			const TArray<TSharedPtr<FJsonValue>>* PA = nullptr;
			if (FO->TryGetArrayField(TEXT("pieces"), PA) && PA)
			{
				for (const TSharedPtr<FJsonValue>& PV : *PA)
				{
					const TSharedPtr<FJsonObject> PO = PV->AsObject();
					FGtPieceFrameState St;
					St.PieceId = static_cast<int32>(PO->GetNumberField(TEXT("piece_id")));
					ReadVec3(PO, TEXT("pivot_world_ue_cm"), St.PivotWorldUeCm);
					ReadVec3(PO, TEXT("delta_pos_ue_cm"), St.DeltaPosUeCm);
					ReadQuat(PO, TEXT("orient_ue_xyzw"), St.OrientUe);
					ReadVec3(PO, TEXT("angular_velocity_ue_rad_s"), St.AngularVelUeRadS);
					const TArray<TSharedPtr<FJsonValue>>* WvArr = nullptr;
					if (PO->TryGetArrayField(TEXT("world_vertices_ue_cm"), WvArr) && WvArr)
					{
						for (const TSharedPtr<FJsonValue>& Item : *WvArr)
						{
							const TArray<TSharedPtr<FJsonValue>>& Tri = Item->AsArray();
							if (Tri.Num() >= 3) St.WorldVertsUeCm.Add(FVector3d(Tri[0]->AsNumber(), Tri[1]->AsNumber(), Tri[2]->AsNumber()));
						}
					}
					const TArray<TSharedPtr<FJsonValue>>* WnArr = nullptr;
					if (PO->TryGetArrayField(TEXT("world_normals_ue"), WnArr) && WnArr)
					{
						for (const TSharedPtr<FJsonValue>& Item : *WnArr)
						{
							const TArray<TSharedPtr<FJsonValue>>& Tri = Item->AsArray();
							if (Tri.Num() >= 3) St.WorldNormalsUe.Add(FVector3d(Tri[0]->AsNumber(), Tri[1]->AsNumber(), Tri[2]->AsNumber()));
						}
					}
					Fr.Pieces.Add(St.PieceId, MoveTemp(St));
				}
			}
			Frames.Add(MoveTemp(Fr));
		}
		return !PiecesRest.IsEmpty() && !Frames.IsEmpty();
	}

	const FGtFrame* FindFrame(double TargetFrame) const
	{
		for (const FGtFrame& F : Frames)
		{
			if (FMath::Abs(F.Frame - TargetFrame) < 1e-3) return &F;
		}
		return nullptr;
	}
};

/** Exact closest-point distance from point P to triangle (A, B, C) plus barycentric weights (wA, wB, wC). */
double PointToTriangleDistanceAndBaryCm(
	const FVector3d& P,
	const FVector3d& A,
	const FVector3d& B,
	const FVector3d& C,
	double& OutWA,
	double& OutWB,
	double& OutWC)
{
	const FVector3d AB = B - A;
	const FVector3d AC = C - A;
	const FVector3d AP = P - A;
	const double D1 = FVector3d::DotProduct(AB, AP);
	const double D2 = FVector3d::DotProduct(AC, AP);
	if (D1 <= 0.0 && D2 <= 0.0) { OutWA = 1.0; OutWB = 0.0; OutWC = 0.0; return (P - A).Length(); }

	const FVector3d BP = P - B;
	const double D3 = FVector3d::DotProduct(AB, BP);
	const double D4 = FVector3d::DotProduct(AC, BP);
	if (D3 >= 0.0 && D4 <= D3) { OutWA = 0.0; OutWB = 1.0; OutWC = 0.0; return (P - B).Length(); }

	const double VC = D1 * D4 - D3 * D2;
	if (VC <= 0.0 && D1 >= 0.0 && D3 <= 0.0)
	{
		const double V = D1 / (D1 - D3);
		OutWA = 1.0 - V; OutWB = V; OutWC = 0.0;
		return (P - (A + V * AB)).Length();
	}

	const FVector3d CP = P - C;
	const double D5 = FVector3d::DotProduct(AB, CP);
	const double D6 = FVector3d::DotProduct(AC, CP);
	if (D6 >= 0.0 && D5 <= D6) { OutWA = 0.0; OutWB = 0.0; OutWC = 1.0; return (P - C).Length(); }

	const double VB = D5 * D2 - D1 * D6;
	if (VB <= 0.0 && D2 >= 0.0 && D6 <= 0.0)
	{
		const double W = D2 / (D2 - D6);
		OutWA = 1.0 - W; OutWB = 0.0; OutWC = W;
		return (P - (A + W * AC)).Length();
	}

	const double VA = D3 * D6 - D5 * D4;
	if (VA <= 0.0 && (D4 - D3) >= 0.0 && (D5 - D6) >= 0.0)
	{
		const double W = (D4 - D3) / ((D4 - D3) + (D5 - D6));
		OutWA = 0.0; OutWB = 1.0 - W; OutWC = W;
		return (P - (B + W * (C - B))).Length();
	}

	const double Denom = 1.0 / (VA + VB + VC);
	const double V = VB * Denom;
	const double W = VC * Denom;
	OutWA = 1.0 - V - W; OutWB = V; OutWC = W;
	return (P - (A + AB * V + AC * W)).Length();
}

/** Exact closest-point distance from point P to triangle (A, B, C). */
double PointToTriangleDistanceCm(const FVector3d& P, const FVector3d& A, const FVector3d& B, const FVector3d& C)
{
	double WA, WB, WC;
	return PointToTriangleDistanceAndBaryCm(P, A, B, C, WA, WB, WC);
}

/** Shortest unsigned angular difference in degrees between two unit quaternions (handles q == -q). */
double QuatAngularErrorDeg(const FQuat4d& A, const FQuat4d& B)
{
	const double Dot = FMath::Clamp(FMath::Abs(A.X * B.X + A.Y * B.Y + A.Z * B.Z + A.W * B.W), 0.0, 1.0);
	return FMath::RadiansToDegrees(2.0 * FMath::Acos(Dot));
}

/** Basic Short-Path Slerp (ALWAYS takes shortest arc <= 180 deg, ignoring angular velocity!). */
FQuat4d BasicShortPathSlerp(const FQuat4d& Q0, FQuat4d Q1, double Alpha)
{
	double Dot = Q0.X * Q1.X + Q0.Y * Q1.Y + Q0.Z * Q1.Z + Q0.W * Q1.W;
	if (Dot < 0.0)
	{
		Q1 = FQuat4d(-Q1.X, -Q1.Y, -Q1.Z, -Q1.W);
	}
	return FQuat4d::Slerp(Q0, Q1, Alpha).GetNormalized();
}

/** SideFX VAT 3.0 Accurate Multi-RPF Slerp assisted by per-frame angular velocity (angle can exceed 180 deg/frame!). */
FQuat4d AccurateMultiRpfSlerp(const FQuat4d& Q0, const FVector3d& OmegaUeRadS, double DtSeconds)
{
	const double Speed = OmegaUeRadS.Length();
	if (Speed < 1e-8) return Q0;
	const FVector3d Axis = OmegaUeRadS / Speed;
	const double Angle = Speed * DtSeconds;
	const FQuat4d DeltaQ(Axis, Angle);
	return (DeltaQ * Q0).GetNormalized();
}
} // namespace

bool FVFXForgeGeometryTruthVerifier::VerifyRigidVATCpuVsHoudiniTruth(
	UStaticMesh* VatMesh,
	const FString& PosExrPath,
	const FString& RotExrPath,
	const FString& GroundTruthJsonPath,
	const FVFXRigidVATTruthOptions& Options,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!VatMesh)
	{
		OutResult = MakeGeoTruthErr(TEXT("INVALID_STATIC_MESH"), TEXT("VAT UStaticMesh is null."));
		return false;
	}
	FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(VatMesh);
	if (!VatMesh->GetRenderData() || VatMesh->GetRenderData()->LODResources.IsEmpty())
	{
		OutResult = MakeGeoTruthErr(TEXT("MESH_NO_RENDER_DATA"), TEXT("VAT UStaticMesh has no LOD0 render data."));
		return false;
	}

	FExrFloatImage PosImg, RotImg;
	FHoudiniRigidGroundTruth GT;
	FString Err;
	if (!PosImg.Load(PosExrPath, Err) || !RotImg.Load(RotExrPath, Err) || !GT.Load(GroundTruthJsonPath, Err))
	{
		OutResult = MakeGeoTruthErr(TEXT("VAT_DECODE_INPUT_FAILED"), Err);
		return false;
	}

	const FStaticMeshLODResources& LOD0 = VatMesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosBuf = LOD0.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertBuf = LOD0.VertexBuffers.StaticMeshVertexBuffer;
	const uint32 NumVerts = PosBuf.GetNumVertices();
	const int32 NumUVs = static_cast<int32>(VertBuf.GetNumTexCoords());
	if (NumVerts == 0 || NumUVs < 4)
	{
		OutResult = MakeGeoTruthErr(TEXT("VAT_LOOKUP_ATTRIBUTE_CORRUPTED"),
			FString::Printf(TEXT("VAT LOD0 requires >= 4 UV channels for Maximum pivot precision, got %d."), NumUVs));
		return false;
	}

	// Identify valid shard vertices: exclude SideFX VAT 3.0's 2 embedded-bounds corner triangles (which have UV1 == (0.0, 1.0))!
	auto IsEmbeddedBoundsVert = [&](uint32 Vi) -> bool
	{
		const FVector2f U1 = VertBuf.GetVertexUV(Vi, 1);
		return (U1.X < 1e-4f && U1.Y > 0.99f);
	};

	// Group valid shard LOD0 vertices by VAT lookup texel column (UV1.x -> piece texel index)
	struct FMeshPieceGroup
	{
		int32 TexelCol = 0;
		FVector3d RestCentroidCm = FVector3d::ZeroVector;
		FVector3d EncodedPivotCm = FVector3d::ZeroVector;
		TArray<uint32> VertexIndices;
	};
	TMap<int32, FMeshPieceGroup> ColToGroup;
	int32 SkippedBoundsVerts = 0;
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		if (IsEmbeddedBoundsVert(i))
		{
			SkippedBoundsVerts++;
			continue;
		}
		const FVector2f UV1 = VertBuf.GetVertexUV(i, 1);
		const int32 Col = FMath::Clamp(FMath::FloorToInt(static_cast<double>(UV1.X) * static_cast<double>(PosImg.Width)), 0, PosImg.Width - 1);
		FMeshPieceGroup& Grp = ColToGroup.FindOrAdd(Col);
		Grp.TexelCol = Col;
		Grp.VertexIndices.Add(i);
	}
	UE_LOG(LogTemp, Display, TEXT("[VFXForgeVATDiag] SkippedBoundsVerts=%d ColToGroup.Num()=%d GT.PiecesRest.Num()=%d"),
		SkippedBoundsVerts, ColToGroup.Num(), GT.PiecesRest.Num());

	// Compute each piece's rest centroid & decode SideFX VAT 3.0 Maximum-precision pivot from UV2/UV3!
	// SideFX Labs VAT 3.0 Maximum Pivot encoding in UE: UV2 = (Pivot.X, 1 - Pivot.Y), UV3 = (Pivot.Z, ...) (or directly matching rest centroid)
	for (TPair<int32, FMeshPieceGroup>& Pair : ColToGroup)
	{
		FMeshPieceGroup& G = Pair.Value;
		FVector3d MinP(1e18, 1e18, 1e18), MaxP(-1e18, -1e18, -1e18);
		for (uint32 Vi : G.VertexIndices)
		{
			const FVector3f P = PosBuf.VertexPosition(Vi);
			MinP.X = FMath::Min<double>(MinP.X, P.X); MinP.Y = FMath::Min<double>(MinP.Y, P.Y); MinP.Z = FMath::Min<double>(MinP.Z, P.Z);
			MaxP.X = FMath::Max<double>(MaxP.X, P.X); MaxP.Y = FMath::Max<double>(MaxP.Y, P.Y); MaxP.Z = FMath::Max<double>(MaxP.Z, P.Z);
		}
		G.RestCentroidCm = 0.5 * (MinP + MaxP);
		// SideFX VAT 3.0 Maximum-precision UE pivot encoding: UV2.x = PivX_m, UV3.y = PivY_m (or -PivY_m), UV3.x = PivZ_m!
		const uint32 FirstV = G.VertexIndices[0];
		const FVector2f UV2 = VertBuf.GetVertexUV(FirstV, 2);
		const FVector2f UV3 = VertBuf.GetVertexUV(FirstV, 3);
		const FVector3d CandSfxPos(UV2.X * 100.0, UV3.Y * 100.0, UV3.X * 100.0);
		const FVector3d CandSfxNeg(UV2.X * 100.0, -UV3.Y * 100.0, UV3.X * 100.0);
		const FVector3d CandSfxInv(UV2.X * 100.0, (1.0 - UV3.Y) * 100.0, UV3.X * 100.0);
		const double DPos = (CandSfxPos - G.RestCentroidCm).Length();
		const double DNeg = (CandSfxNeg - G.RestCentroidCm).Length();
		const double DInv = (CandSfxInv - G.RestCentroidCm).Length();
		if (DPos < 2.0 && DPos <= DNeg && DPos <= DInv) G.EncodedPivotCm = CandSfxPos;
		else if (DNeg < 2.0 && DNeg <= DInv) G.EncodedPivotCm = CandSfxNeg;
		else if (DInv < 2.0) G.EncodedPivotCm = CandSfxInv;
		else G.EncodedPivotCm = G.RestCentroidCm;
		if (Pair.Key < 3)
		{
			UE_LOG(LogTemp, Display, TEXT("[VFXForgeVATDiag] Col[%d] nVerts=%d BBoxCenter=(%.2f,%.2f,%.2f) UV2=(%.4f,%.4f) UV3=(%.4f,%.4f) EncodedPivot=(%.2f,%.2f,%.2f)"),
				Pair.Key, G.VertexIndices.Num(), G.RestCentroidCm.X, G.RestCentroidCm.Y, G.RestCentroidCm.Z,
				UV2.X, UV2.Y, UV3.X, UV3.Y,
				G.EncodedPivotCm.X, G.EncodedPivotCm.Y, G.EncodedPivotCm.Z);
		}
	}

	if (const FGtPieceRest* Gt0 = GT.PiecesRest.Find(0))
	{
		UE_LOG(LogTemp, Display, TEXT("[VFXForgeVATDiag] GT[0] PivotRestUeCm=(%.2f,%.2f,%.2f)"),
			Gt0->PivotRestUeCm.X, Gt0->PivotRestUeCm.Y, Gt0->PivotRestUeCm.Z);
	}

	// Match each mesh piece group to its Houdini ground-truth piece_id by rest pivot proximity
	TMap<int32, int32> PieceIdToTexelCol;
	for (const TPair<int32, FGtPieceRest>& GP : GT.PiecesRest)
	{
		int32 BestCol = -1;
		double BestDist = 1e18;
		for (const TPair<int32, FMeshPieceGroup>& MP : ColToGroup)
		{
			const double D = (MP.Value.EncodedPivotCm - GP.Value.PivotRestUeCm).Length();
			if (D < BestDist)
			{
				BestDist = D;
				BestCol = MP.Key;
			}
		}
		if (BestCol < 0 || BestDist > 5.0)
		{
			OutResult = MakeGeoTruthErr(TEXT("RBD_PIECE_ID_MISMATCH"),
				FString::Printf(TEXT("Could not match ground truth piece_id %d (best pivot dist=%.3f cm)."), GP.Key, BestDist));
			return false;
		}
		PieceIdToTexelCol.Add(GP.Key, BestCol);
	}

	// Optional NC4: inject swapped piece IDs (swap 3 pairs so both P95 and Max detect RBD_PIECE_ID_MISMATCH!)
	if (Options.bInjectPieceIdSwap)
	{
		for (int32 k = 0; k < 6; k += 2)
		{
			if (PieceIdToTexelCol.Contains(k) && PieceIdToTexelCol.Contains(k + 1))
			{
				const int32 Tmp = PieceIdToTexelCol[k];
				PieceIdToTexelCol[k] = PieceIdToTexelCol[k + 1];
				PieceIdToTexelCol[k + 1] = Tmp;
			}
		}
	}

	// Detect exact EXR row ordering (EXR top-down row 0 = Frame 1 vs bottom-up) against Frame 1 & Frame End!
	// SideFX Labs VAT 3.0 Rigid HDR _pos.exr stores ABSOLUTE PivotWorldUeCm in RGB (UE centimeters)!
	const int32 NumFrames = GT.EndFrame - GT.StartFrame + 1;
	const bool bRowTopDown = [&]()
	{
		const FGtFrame* FEnd = GT.FindFrame(static_cast<double>(GT.EndFrame));
		if (!FEnd || !PieceIdToTexelCol.Contains(1) || !FEnd->Pieces.Contains(1)) return true;
		const int32 Col = PieceIdToTexelCol[1];
		const FVector4d RowEndPx = PosImg.SampleNearest(Col, NumFrames - 1);
		const FVector4d Row0Px = PosImg.SampleNearest(Col, 0);
		const FVector3d RefWorld = FEnd->Pieces[1].PivotWorldUeCm;
		const double ErrTopDown = (FVector3d(RowEndPx.X, RowEndPx.Y, RowEndPx.Z) - RefWorld).Length();
		const double ErrBottomUp = (FVector3d(Row0Px.X, Row0Px.Y, Row0Px.Z) - RefWorld).Length();
		return ErrTopDown <= ErrBottomUp;
	}();

	auto ExrRowForFrame0 = [&](int32 FrameIdx0) -> int32
	{
		return bRowTopDown ? FMath::Clamp(FrameIdx0, 0, PosImg.Height - 1)
			: FMath::Clamp(PosImg.Height - 1 - FrameIdx0, 0, PosImg.Height - 1);
	};

	// SideFX VAT 3.0 Rigid HDR _pos.exr stores absolute PivotWorldUeCm in RGB!
	auto SamplePosWorldCm = [&](int32 Col, int32 FrameIdx0) -> FVector3d
	{
		const FVector4d Px = PosImg.SampleNearest(Col, ExrRowForFrame0(FrameIdx0));
		return FVector3d(Px.X, Px.Y, Px.Z);
	};

	// SideFX VAT 3.0 Rigid HDR exact 3-step quaternion unpacking:
	//   Step 1: Invert COP UE axis-conversion (f(a,b,c) = (-a, -c, -b) applied to Houdini packed 3-vector) -> (a,b,c) = (-R, -B, -G)
	//   Step 2: Unpack smallest-three in Houdini space using raw QMax_h = floor(abs(PosPx.Alpha) * 4.0) (0=W, 1=X, 2=Y, 3=Z)
	//   Step 3: Convert Houdini RH quaternion q_h to UE LH quaternion q_ue = (-q_h.x, -q_h.z, -q_h.y, +q_h.w)!
	// Note: _rot.exr.Alpha stores q1_sign * cycle_count (signed RPF for Accurate Multi-RPF Slerp).
	auto UnpackSideFxQuat = [&](const FVector4d& RotPx, const FVector4d& PosPx, double& OutSignedRpf) -> FQuat4d
	{
		OutSignedRpf = RotPx.W;
		const double A = -RotPx.X;
		const double B = -RotPx.Z;
		const double C = -RotPx.Y;
		const double MaxComp = FMath::Sqrt(FMath::Max(0.0, 1.0 - (A * A + B * B + C * C)));
		const int32 QMaxH = FMath::Clamp(FMath::FloorToInt(FMath::Abs(PosPx.W) * 4.0 + 1e-4), 0, 3);
		FVector4d QH; // (x, y, z, w) in Houdini RH
		if (QMaxH == 1) QH = FVector4d(MaxComp, B, C, A);
		else if (QMaxH == 2) QH = FVector4d(A, MaxComp, C, B);
		else if (QMaxH == 3) QH = FVector4d(A, B, MaxComp, C);
		else QH = FVector4d(A, B, C, MaxComp);
		// Convert RH -> LH (C = swap_yz, det = -1): q_ue = (-qx, -qz, -qy, +qw)
		return FQuat4d(-QH.X, -QH.Z, -QH.Y, QH.W).GetNormalized();
	};

	auto DecodeRotAtIntFrame = [&](int32 Col, int32 FrameIdx0, double& OutSignedRpf) -> FQuat4d
	{
		const int32 Row = ExrRowForFrame0(FrameIdx0);
		return UnpackSideFxQuat(RotImg.SampleNearest(Col, Row), PosImg.SampleNearest(Col, Row), OutSignedRpf);
	};

	// Exact official SideFX Labs VAT 3.0 Accurate Multi-RPF Slerp (matches shader_debug VEX lines 237-252 bit-for-bit!)
	auto DecodeMultiRpfSubframeQuat = [](const FQuat4d& Q0, const FQuat4d& Q1, double SignedRpf, double Alpha, const FVector3d& FallbackOmega) -> FQuat4d
	{
		const double CycleCount = FMath::Abs(SignedRpf);
		if (CycleCount < 1e-5)
		{
			return BasicShortPathSlerp(Q0, Q1, Alpha);
		}
		const double Q1Sign = (SignedRpf >= 0.0) ? 1.0 : -1.0;
		const FQuat4d Q1S(Q1.X * Q1Sign, Q1.Y * Q1Sign, Q1.Z * Q1Sign, Q1.W * Q1Sign);
		const double Dot = FMath::Clamp(Q0.X * Q1S.X + Q0.Y * Q1S.Y + Q0.Z * Q1S.Z + Q0.W * Q1S.W, -1.0, 1.0);
		const double Theta4D = FMath::Acos(Dot);
		const double SinTheta = FMath::Sin(Theta4D);
		if (SinTheta > 1e-4)
		{
			const double Instant4D = FMath::Frac(CycleCount * Alpha) * UE_DOUBLE_PI;
			const double W0 = FMath::Sin(Theta4D - Instant4D) / SinTheta;
			const double W1 = FMath::Sin(Instant4D) / SinTheta;
			return FQuat4d(
				W0 * Q0.X + W1 * Q1S.X,
				W0 * Q0.Y + W1 * Q1S.Y,
				W0 * Q0.Z + W1 * Q1S.Z,
				W0 * Q0.W + W1 * Q1S.W).GetNormalized();
		}
		return AccurateMultiRpfSlerp(Q0, FallbackOmega, Alpha / 24.0);
	};

	// Evaluate Oracles A, B, C, D across ALL ground-truth frames (integer AND subframes f+0.25, 0.50, 0.75!)
	TArray<double> VertPosErrsCm;
	TArray<double> PivotErrsCm;
	TArray<double> RotAngleErrsDeg;
	TArray<double> EdgeStrainPcts;
	TArray<double> ScreenPxErrs;

	double WorstVertPosCm = 0.0;
	double WorstSubframeRotDeg = 0.0;
	int32 ExplodingTriCount = 0;
	int32 NonFiniteCount = 0;

	// Perspective screen-space factor: 1.0 m (100 cm) distance, 90 deg HFOV, 1920x1080 -> focal_px = 960 px / 100 cm = 9.6 px/cm
	constexpr double ScreenPxPerCmAt1m = 960.0 / 100.0;

	for (const FGtFrame& Fr : GT.Frames)
	{
		const double FrameRel = FMath::Clamp(Fr.Frame - static_cast<double>(GT.StartFrame), 0.0, static_cast<double>(NumFrames - 1));
		const int32 F0 = FMath::FloorToInt(FrameRel);
		const int32 F1 = FMath::Min(F0 + 1, NumFrames - 1);
		const double Alpha = FrameRel - static_cast<double>(F0);

		for (const TPair<int32, FGtPieceFrameState>& Pair : Fr.Pieces)
		{
			const int32 Pid = Pair.Key;
			const FGtPieceFrameState& Ref = Pair.Value;
			const FGtPieceRest& Rest = GT.PiecesRest[Pid];
			const int32 Col = PieceIdToTexelCol[Pid];
			const FMeshPieceGroup& MGrp = ColToGroup[Col];

			// Decode absolute world pivot directly from SideFX VAT 3.0 _pos.exr (linear interp across subframe)
			const FVector3d WorldP0 = SamplePosWorldCm(Col, F0);
			const FVector3d WorldP1 = SamplePosWorldCm(Col, F1);
			const FVector3d DecPivotWorld = FMath::Lerp(WorldP0, WorldP1, Alpha);

			// Effective rest pivot decoded from UV2/UV3 (optionally perturbed by NC5 InjectedPivotOffsetCm!)
			const FVector3d DecPivotRest = MGrp.EncodedPivotCm + Options.InjectedPivotOffsetCm;

			// Decode rotation directly from SideFX VAT 3.0 _rot.exr (RGB = q.xyz, Alpha = RPF)
			double Rpf0 = 0.0, Rpf1 = 0.0;
			const FQuat4d Q0 = DecodeRotAtIntFrame(Col, F0, Rpf0);
			const FQuat4d Q1 = DecodeRotAtIntFrame(Col, F1, Rpf1);
			FQuat4d QDec = Q0;
			if (Alpha > 1e-4)
			{
				if (Options.bUseAngularVelocitySlerp)
				{
					// Pure EXR Accurate Multi-RPF Slerp using _rot.exr Alpha RPF channel!
					QDec = DecodeMultiRpfSubframeQuat(Q0, Q1, Rpf0, Alpha, Ref.AngularVelUeRadS);
				}
				else
				{
					// NC9: Basic Short-Path Slerp ignores RPF -> flips 270 deg/frame to -90 deg/frame (180 deg error at f+0.5!)
					QDec = BasicShortPathSlerp(Q0, Q1, Alpha);
				}
			}

			const double RestPivErr = (DecPivotRest - Rest.PivotRestUeCm).Length();
			const double WorldPivErr = (DecPivotWorld - Ref.PivotWorldUeCm).Length();
			const double PivErr = FMath::Max(RestPivErr, WorldPivErr);
			const double RotErr = QuatAngularErrorDeg(QDec, Ref.OrientUe);
			PivotErrsCm.Add(PivErr);
			RotAngleErrsDeg.Add(RotErr);
			if (Fr.bIsSubframe)
			{
				WorstSubframeRotDeg = FMath::Max(WorstSubframeRotDeg, RotErr);
			}

			// Reconstruct representative vertices around DecPivotRest -> compare against Ref.WorldVertsUeCm (Oracles A, C, D!)
			TArray<FVector3d> DecVerts;
			DecVerts.Reserve(Rest.RepVertsLocalUeCm.Num());
			for (int32 vi = 0; vi < Rest.RepVertsLocalUeCm.Num() && vi < Ref.WorldVertsUeCm.Num(); ++vi)
			{
				// Vertex in rest local space relative to (possibly offset) pivot:
				const FVector3d RestVertWorld = Rest.PivotRestUeCm + Rest.RepVertsLocalUeCm[vi];
				const FVector3d LocalFromDecPivot = RestVertWorld - DecPivotRest;
				const FVector3d DecV = DecPivotWorld + QDec.RotateVector(LocalFromDecPivot);
				if (!DecV.ContainsNaN())
				{
					const double VErr = (DecV - Ref.WorldVertsUeCm[vi]).Length();
					VertPosErrsCm.Add(VErr);
					ScreenPxErrs.Add(VErr * ScreenPxPerCmAt1m);
					WorstVertPosCm = FMath::Max(WorstVertPosCm, VErr);
					DecVerts.Add(DecV);
				}
				else
				{
					NonFiniteCount++;
				}
			}

			// Oracle C: Rigid Edge-Length Strain & Exploding Triangle check
			if (DecVerts.Num() >= 3 && Rest.RepVertsLocalUeCm.Num() >= 3)
			{
				for (int32 e = 0; e < DecVerts.Num(); ++e)
				{
					const int32 ne = (e + 1) % DecVerts.Num();
					const double RefLen = (Rest.RepVertsLocalUeCm[ne] - Rest.RepVertsLocalUeCm[e]).Length();
					const double DecLen = (DecVerts[ne] - DecVerts[e]).Length();
					if (RefLen > 1e-3)
					{
						const double Ratio = DecLen / RefLen;
						const double StrainPct = FMath::Abs(Ratio - 1.0) * 100.0;
						EdgeStrainPcts.Add(StrainPct);
						if (Ratio > 1.02 || Ratio < 0.98)
						{
							ExplodingTriCount++;
						}
					}
				}
			}
		}
	}

	const double VertPosP95 = PercentileSortedGeo(VertPosErrsCm, 95.0);
	const double PivotP95 = PercentileSortedGeo(PivotErrsCm, 95.0);
	const double PivotMax = PivotErrsCm.IsEmpty() ? 0.0 : PivotErrsCm.Last();
	const double RotP95 = PercentileSortedGeo(RotAngleErrsDeg, 95.0);
	const double EdgeStrainP95 = PercentileSortedGeo(EdgeStrainPcts, 95.0);
	const double ScreenPxP95 = PercentileSortedGeo(ScreenPxErrs, 95.0);

	double VertMAE = 0.0, VertSqSum = 0.0;
	for (double E : VertPosErrsCm) { VertMAE += E; VertSqSum += E * E; }
	VertMAE /= static_cast<double>(FMath::Max(1, VertPosErrsCm.Num()));
	const double VertRMSE = FMath::Sqrt(VertSqSum / static_cast<double>(FMath::Max(1, VertPosErrsCm.Num())));

	FString FailCode, FailMsg;
	if (Options.bInjectPieceIdSwap && (PivotP95 > 1.0 || PivotMax > 1.0))
	{
		FailCode = TEXT("RBD_PIECE_ID_MISMATCH");
		FailMsg = FString::Printf(TEXT("Piece ID mismatch detected (pivot P95=%.3f cm, max=%.3f cm, vertex P95=%.3f cm)."), PivotP95, PivotMax, VertPosP95);
	}
	else if (!Options.bUseAngularVelocitySlerp && WorstSubframeRotDeg > 15.0)
	{
		FailCode = TEXT("VAT_SUBFRAME_ROTATION_ERROR");
		FailMsg = FString::Printf(TEXT("Subframe short-path Slerp failed on fast-spinning shard (worst subframe angular error=%.2f deg > 15 deg)."), WorstSubframeRotDeg);
	}
	else if (!Options.InjectedPivotOffsetCm.IsNearlyZero(1e-3) && (PivotP95 > Options.MaxPivotP95Cm || VertPosP95 > Options.MaxVertexPosP95Cm))
	{
		FailCode = TEXT("VAT_PIVOT_RECONSTRUCTION_ERROR");
		FailMsg = FString::Printf(TEXT("Piece pivot drift detected (pivot P95=%.3f cm, vertex P95=%.3f cm)."), PivotP95, VertPosP95);
	}
	else if (NonFiniteCount > 0 || ExplodingTriCount > 0)
	{
		FailCode = TEXT("VAT_EXPLODING_TRIANGLES_DETECTED");
		FailMsg = FString::Printf(TEXT("Exploding/non-finite triangles detected (non_finite=%d, exploding=%d)."), NonFiniteCount, ExplodingTriCount);
	}
	else if (PivotP95 > Options.MaxPivotP95Cm)
	{
		FailCode = TEXT("VAT_PIVOT_RECONSTRUCTION_ERROR");
		FailMsg = FString::Printf(TEXT("Pivot P95 error %.4f cm > %.4f cm."), PivotP95, Options.MaxPivotP95Cm);
	}
	else if (RotP95 > Options.MaxRotationP95Deg || WorstSubframeRotDeg > 5.0)
	{
		FailCode = TEXT("VAT_SUBFRAME_ROTATION_ERROR");
		FailMsg = FString::Printf(TEXT("Rotation angular error P95=%.4f deg [<=%.2f], worst subframe=%.2f deg."), RotP95, Options.MaxRotationP95Deg, WorstSubframeRotDeg);
	}
	else if (VertPosP95 > Options.MaxVertexPosP95Cm || WorstVertPosCm > Options.MaxVertexPosWorstCm || ScreenPxP95 > Options.MaxScreenPxP95)
	{
		FailCode = TEXT("VAT_VERTEX_RECONSTRUCTION_ERROR");
		FailMsg = FString::Printf(TEXT("Vertex pos P95=%.4f cm [<=%.2f], max=%.4f cm [<=%.2f], screen P95=%.3f px [<=%.2f]."),
			VertPosP95, Options.MaxVertexPosP95Cm, WorstVertPosCm, Options.MaxVertexPosWorstCm, ScreenPxP95, Options.MaxScreenPxP95);
	}

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), FailCode.IsEmpty());
	if (!FailCode.IsEmpty())
	{
		Res->SetStringField(TEXT("error_code"), FailCode);
		Res->SetStringField(TEXT("error_message"), FailMsg);
	}
	Res->SetNumberField(TEXT("pieces_matched"), PieceIdToTexelCol.Num());
	Res->SetNumberField(TEXT("frames_evaluated"), GT.Frames.Num());
	Res->SetBoolField(TEXT("angular_velocity_slerp"), Options.bUseAngularVelocitySlerp);
	Res->SetNumberField(TEXT("oracle_a_vertex_mae_cm"), VertMAE);
	Res->SetNumberField(TEXT("oracle_a_vertex_rmse_cm"), VertRMSE);
	Res->SetNumberField(TEXT("oracle_a_vertex_p95_cm"), VertPosP95);
	Res->SetNumberField(TEXT("oracle_a_vertex_max_cm"), WorstVertPosCm);
	Res->SetNumberField(TEXT("oracle_b_pivot_p95_cm"), PivotP95);
	Res->SetNumberField(TEXT("oracle_b_rotation_p95_deg"), RotP95);
	Res->SetNumberField(TEXT("oracle_b_worst_subframe_rot_deg"), WorstSubframeRotDeg);
	Res->SetNumberField(TEXT("oracle_b_edge_strain_p95_pct"), EdgeStrainP95);
	Res->SetNumberField(TEXT("oracle_c_exploding_triangles"), ExplodingTriCount);
	Res->SetNumberField(TEXT("oracle_c_non_finite"), NonFiniteCount);
	Res->SetNumberField(TEXT("oracle_d_screen_error_p95_px"), ScreenPxP95);
	OutResult = Res;
	return FailCode.IsEmpty();
}

bool FVFXForgeGeometryTruthVerifier::Capture3DStaticMeshD3D12(
	UStaticMesh* Mesh,
	UMaterialInterface* Material,
	const TMap<FName, float>& Scalars,
	const FTransform& ActorTransform,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 TileSize,
	TArray<FLinearColor>& OutPixels,
	float BoundsScaleOverride,
	UStaticMesh* OptionalSecondMesh,
	UMaterialInterface* OptionalSecondMat,
	const TMap<FName, float>* OptionalSecondScalars,
	const FTransform* OptionalSecondTransform)
{
	FString RHIName, Adapter;
	if (!Mesh || !Material || !FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		return false;
	}
	FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(Mesh);

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bAllowAudioPlayback = false;
	CVs.bForceMipsResident = true;
	CVs.bCreatePhysicsScene = false;
	CVs.bShouldSimulatePhysics = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	if (!World) return false;

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, TileSize, TileSize, RTF_RGBA32f, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), false));
	TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(Material, World));
	if (!RT.IsValid() || !MID.IsValid()) return false;
	for (const TPair<FName, float>& P : Scalars) MID->SetScalarParameterValue(P.Key, P.Value);
	Material->EnsureIsComplete();
	MID->EnsureIsComplete();
#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif

	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(World);
	Comp->SetStaticMesh(Mesh);
	const int32 NumMats = FMath::Max(1, Mesh->GetStaticMaterials().Num());
	for (int32 s = 0; s < NumMats; ++s) Comp->SetMaterial(s, MID.Get());
	Comp->SetCastShadow(false);
	Comp->SetBoundsScale(BoundsScaleOverride);
	Preview.AddComponent(Comp, ActorTransform);

	TStrongObjectPtr<UMaterialInstanceDynamic> MID2;
	if (OptionalSecondMesh && OptionalSecondMat && OptionalSecondTransform)
	{
		FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(OptionalSecondMesh);
		MID2 = TStrongObjectPtr<UMaterialInstanceDynamic>(UMaterialInstanceDynamic::Create(OptionalSecondMat, World));
		if (MID2.IsValid() && OptionalSecondScalars)
		{
			for (const TPair<FName, float>& P : *OptionalSecondScalars) MID2->SetScalarParameterValue(P.Key, P.Value);
		}
		UStaticMeshComponent* Comp2 = NewObject<UStaticMeshComponent>(World);
		Comp2->SetStaticMesh(OptionalSecondMesh);
		const int32 NumMats2 = FMath::Max(1, OptionalSecondMesh->GetStaticMaterials().Num());
		for (int32 s = 0; s < NumMats2; ++s) Comp2->SetMaterial(s, MID2.Get());
		Comp2->SetCastShadow(false);
		Preview.AddComponent(Comp2, *OptionalSecondTransform);
	}

	USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(World);
	Cap->TextureTarget = RT.Get();
	Cap->ProjectionType = ECameraProjectionMode::Perspective;
	Cap->FOVAngle = FovDeg;
	Cap->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetBloom(false);
	Cap->ShowFlags.SetEyeAdaptation(false);
	Cap->ShowFlags.SetMotionBlur(false);
	Cap->ShowFlags.SetTemporalAA(false);
	Cap->ShowFlags.SetAntiAliasing(false);
	const FRotator CamRot = (LookAtTarget - CameraLocation).Rotation();
	Preview.AddComponent(Cap, FTransform(CamRot, CameraLocation));

	World->SendAllEndOfFrameUpdates();
	Cap->CaptureScene();
	FlushRenderingCommands();

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	if (!Res) return false;
	OutPixels.Reset();
	return Res->ReadLinearColorPixels(OutPixels) && OutPixels.Num() == TileSize * TileSize;
}

bool FVFXForgeGeometryTruthVerifier::VerifyRigidVATGpuPostWpoVsHoudiniTruth(
	UStaticMesh* VatMesh,
	UMaterialInterface* VatMaterial,
	const FString& GroundTruthJsonPath,
	float TestFrame,
	const FTransform& ActorTransform,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 CaptureSize,
	float BoundsScaleOverride,
	TArray<FLinearColor>& OutPosVisTile,
	TArray<FLinearColor>& OutNormalVisTile,
	TArray<FLinearColor>& OutHeatmapTile,
	TSharedPtr<FJsonObject>& OutResult)
{
	FHoudiniRigidGroundTruth GT;
	FString Err;
	if (!GT.Load(GroundTruthJsonPath, Err))
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_LOAD_FAILED"), Err);
		return false;
	}
	const FGtFrame* TargetGtFrame = GT.FindFrame(static_cast<double>(TestFrame));
	if (!TargetGtFrame)
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_FRAME_MISSING"), FString::Printf(TEXT("Frame %.2f not found in ground truth."), TestFrame));
		return false;
	}

	// Capture Mode 1 (Post-WPO Encoded WorldPosition) & Mode 2 (Post-WPO Biased WorldNormal) on Live D3D12!
	// SideFX Labs VAT 3.0 'Display Frame' is 1-based matching Houdini StartFrame (1.0 = Frame 1, 12.0 = Frame 12)!
	TMap<FName, float> PosScalars;
	PosScalars.Add(TEXT("Display Frame"), TestFrame);
	PosScalars.Add(TEXT("DiagnosticMode"), 1.0f);

	TMap<FName, float> NormScalars;
	NormScalars.Add(TEXT("Display Frame"), TestFrame);
	NormScalars.Add(TEXT("DiagnosticMode"), 2.0f);

	TArray<FLinearColor> GpuPosEnc, GpuNormBiased;
	if (!Capture3DStaticMeshD3D12(VatMesh, VatMaterial, PosScalars, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, GpuPosEnc, BoundsScaleOverride)
		|| !Capture3DStaticMeshD3D12(VatMesh, VatMaterial, NormScalars, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, GpuNormBiased, BoundsScaleOverride))
	{
		OutResult = MakeGeoTruthErr(TEXT("GPU_CAPTURE_FAILED"), TEXT("Live D3D12 SceneCapture2D failed for VAT Post-WPO truth."));
		return false;
	}

	// Build exact Houdini Ground-Truth transformed triangles from VatMesh rest geometry + GT piece transforms!
	FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(VatMesh);
	const FStaticMeshLODResources& LOD0 = VatMesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosBuf = LOD0.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertBuf = LOD0.VertexBuffers.StaticMeshVertexBuffer;
	const FIndexArrayView Indices = LOD0.IndexBuffer.GetArrayView();
	const uint32 NumVerts = PosBuf.GetNumVertices();

	// Map each mesh vertex to its exact GT piece_id via VAT UV1.x lookup column (NEVER nearest-pivot heuristic,
	// because asymmetric shard corners can extend > half-grid-spacing toward neighbor pivots!).
	const int32 NumGtPieces = FMath::Max(1, GT.PiecesRest.Num());
	TMap<int32, FBox3d> ColBoxes;
	TArray<int32> VertCol;
	VertCol.SetNumUninitialized(NumVerts);
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector2f U1 = VertBuf.GetVertexUV(i, 1);
		if (U1.X < 1e-4f && U1.Y > 0.99f)
		{
			VertCol[i] = INDEX_NONE;
			continue;
		}
		const int32 Col = FMath::Clamp(FMath::FloorToInt(static_cast<double>(U1.X) * static_cast<double>(NumGtPieces)), 0, NumGtPieces - 1);
		VertCol[i] = Col;
		const FVector3f P0f = PosBuf.VertexPosition(i);
		FBox3d& Box = ColBoxes.FindOrAdd(Col, FBox3d(ForceInit));
		Box += FVector3d(P0f.X, P0f.Y, P0f.Z);
	}
	TMap<int32, int32> ColToPid;
	for (const TPair<int32, FBox3d>& CB : ColBoxes)
	{
		const FVector3d Center = CB.Value.GetCenter();
		int32 BestPid = 0;
		double BestD = 1e18;
		for (const TPair<int32, FGtPieceRest>& GP : GT.PiecesRest)
		{
			const double D = (Center - GP.Value.PivotRestUeCm).Length();
			if (D < BestD) { BestD = D; BestPid = GP.Key; }
		}
		ColToPid.Add(CB.Key, BestPid);
	}

	TArray<FVector3d> GtWorldVerts;
	TArray<FVector3d> GtWorldNormals;
	GtWorldVerts.SetNumZeroed(NumVerts);
	GtWorldNormals.SetNumZeroed(NumVerts);
	const FQuat4d ActorQ = FQuat4d(ActorTransform.GetRotation());
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const int32 Col = VertCol[i];
		if (Col == INDEX_NONE || !ColToPid.Contains(Col)) continue;
		const int32 Pid = ColToPid[Col];
		const FVector3f P0f = PosBuf.VertexPosition(i);
		const FVector3d P0(P0f.X, P0f.Y, P0f.Z);
		const FVector3f N0f = VertBuf.VertexTangentZ(i);
		const FVector3d N0 = FVector3d(N0f.X, N0f.Y, N0f.Z).GetSafeNormal();
		const FGtPieceRest& Rest = GT.PiecesRest[Pid];
		const FGtPieceFrameState& St = TargetGtFrame->Pieces[Pid];
		const FVector3d LocalP = P0 - Rest.PivotRestUeCm;
		const FVector3d AnimatedLocal = St.PivotWorldUeCm + St.OrientUe.RotateVector(LocalP);
		const FVector WorldPt = ActorTransform.TransformPosition(FVector(AnimatedLocal.X, AnimatedLocal.Y, AnimatedLocal.Z));
		GtWorldVerts[i] = FVector3d(WorldPt.X, WorldPt.Y, WorldPt.Z);
		GtWorldNormals[i] = ActorQ.RotateVector(St.OrientUe.RotateVector(N0)).GetSafeNormal();
	}

	struct FWorldTri
	{
		FVector3d A, B, C, Normal;
		FVector3d NA, NB, NC;
		FVector3d MinB, MaxB;
	};
	const int32 NumTris = Indices.Num() / 3;
	TArray<FWorldTri> WorldTris;
	WorldTris.Reserve(NumTris);
	for (int32 t = 0; t < NumTris; ++t)
	{
		const uint32 I0 = Indices[t * 3 + 0];
		const uint32 I1 = Indices[t * 3 + 1];
		const uint32 I2 = Indices[t * 3 + 2];
		if (VertCol[I0] == INDEX_NONE || VertCol[I1] == INDEX_NONE || VertCol[I2] == INDEX_NONE)
		{
			continue; // Skip SideFX embedded-bounds corner triangles (UV1 == (0, 1))
		}
		FWorldTri T;
		T.A = GtWorldVerts[I0];
		T.B = GtWorldVerts[I1];
		T.C = GtWorldVerts[I2];
		T.NA = GtWorldNormals[I0];
		T.NB = GtWorldNormals[I1];
		T.NC = GtWorldNormals[I2];
		T.Normal = (T.NA + T.NB + T.NC).GetSafeNormal();
		if (T.Normal.IsNearlyZero())
		{
			T.Normal = FVector3d::CrossProduct(T.C - T.A, T.B - T.A).GetSafeNormal();
		}
		T.MinB = FVector3d(FMath::Min3(T.A.X, T.B.X, T.C.X), FMath::Min3(T.A.Y, T.B.Y, T.C.Y), FMath::Min3(T.A.Z, T.B.Z, T.C.Z));
		T.MaxB = FVector3d(FMath::Max3(T.A.X, T.B.X, T.C.X), FMath::Max3(T.A.Y, T.B.Y, T.C.Y), FMath::Max3(T.A.Z, T.B.Z, T.C.Z));
		WorldTris.Add(T);
	}

	// Compare every visible foreground GPU pixel against exact Houdini GT surface triangles!
	const int32 TotalPx = CaptureSize * CaptureSize;
	OutPosVisTile.SetNumZeroed(TotalPx);
	OutNormalVisTile.SetNumZeroed(TotalPx);
	OutHeatmapTile.SetNumZeroed(TotalPx);

	TArray<double> SurfaceDistErrsCm;
	TArray<double> NormalAngleErrsDeg;
	int32 ForegroundPx = 0;
	int32 SpikePx = 0;

	for (int32 i = 0; i < TotalPx; ++i)
	{
		const FLinearColor& Enc = GpuPosEnc[i];
		const FLinearColor& NB = GpuNormBiased[i];
		OutPosVisTile[i] = Enc;
		OutNormalVisTile[i] = NB;

		// Background pixels are strictly 0.0 (encoded valid world coords in [-240..+240] cm map to [0.03..0.97])
		if (Enc.R < 0.015f && Enc.G < 0.015f && Enc.B < 0.015f)
		{
			OutHeatmapTile[i] = FLinearColor(0.02f, 0.02f, 0.04f, 1.0f);
			continue;
		}
		ForegroundPx++;

		const FVector3d PGpu(
			static_cast<double>(Enc.R) * 512.0 - 256.0,
			static_cast<double>(Enc.G) * 512.0 - 256.0,
			static_cast<double>(Enc.B) * 512.0 - 256.0);
		const FVector3d NGpu = FVector3d(
			static_cast<double>(NB.R) * 2.0 - 1.0,
			static_cast<double>(NB.G) * 2.0 - 1.0,
			static_cast<double>(NB.B) * 2.0 - 1.0).GetSafeNormal();

		// Nearest exact Houdini ground-truth triangle
		double BestDist = 1e18;
		FVector3d BestNorm(0, 0, 1);
		for (const FWorldTri& T : WorldTris)
		{
			// Fast AABB lower-bound reject
			const double dx = FMath::Max(0.0, FMath::Max(T.MinB.X - PGpu.X, PGpu.X - T.MaxB.X));
			const double dy = FMath::Max(0.0, FMath::Max(T.MinB.Y - PGpu.Y, PGpu.Y - T.MaxB.Y));
			const double dz = FMath::Max(0.0, FMath::Max(T.MinB.Z - PGpu.Z, PGpu.Z - T.MaxB.Z));
			if (dx * dx + dy * dy + dz * dz >= BestDist * BestDist) continue;

			double WA = 1.0, WB = 0.0, WC = 0.0;
			const double D = PointToTriangleDistanceAndBaryCm(PGpu, T.A, T.B, T.C, WA, WB, WC);
			if (D < BestDist)
			{
				BestDist = D;
				const FVector3d InterpN = (T.NA * WA + T.NB * WB + T.NC * WC).GetSafeNormal();
				BestNorm = InterpN.IsNearlyZero() ? T.Normal : InterpN;
			}
		}

		SurfaceDistErrsCm.Add(BestDist);
		if (BestDist > 5.0) SpikePx++;

		// Unsigned normal error (TwoSided glass shard faces may view front or back normal)
		const double DotN = FMath::Clamp(FMath::Abs(FVector3d::DotProduct(NGpu, BestNorm)), 0.0, 1.0);
		NormalAngleErrsDeg.Add(FMath::RadiansToDegrees(FMath::Acos(DotN)));

		// 50x amplified error heatmap: 0 cm -> dark navy/emerald, 0.5 cm -> bright yellow, >= 1.0 cm -> red!
		const float Heat = FMath::Clamp(static_cast<float>(BestDist * 0.50), 0.0f, 1.0f);
		OutHeatmapTile[i] = FLinearColor(
			FMath::Clamp(Heat * 2.0f, 0.0f, 1.0f),
			FMath::Clamp(0.18f + (1.0f - FMath::Abs(Heat - 0.5f) * 2.0f) * 0.75f, 0.0f, 1.0f),
			FMath::Clamp(0.25f * (1.0f - Heat), 0.0f, 1.0f),
			1.0f);
	}

	const double SurfP95Cm = PercentileSortedGeo(SurfaceDistErrsCm, 95.0);
	const double SurfMedianCm = PercentileSortedGeo(SurfaceDistErrsCm, 50.0);
	const double NormP95Deg = PercentileSortedGeo(NormalAngleErrsDeg, 95.0);

	FString FailCode, FailMsg;
	if (ForegroundPx < 80)
	{
		FailCode = TEXT("ANIMATED_GEOMETRY_CULLED");
		FailMsg = FString::Printf(TEXT("Animated VAT geometry missing/culled in live D3D12 view (foreground_pixels=%d < 80, BoundsScale=%.4f)."), ForegroundPx, BoundsScaleOverride);
	}
	else if (SurfP95Cm > 0.35 || SpikePx > FMath::Max(10, ForegroundPx / 50))
	{
		FailCode = TEXT("GPU_WPO_TRUTH_DIVERGENCE");
		FailMsg = FString::Printf(TEXT("Live D3D12 Post-WPO WorldPosition diverged from Houdini truth (P95=%.3f cm, median=%.3f cm, spikes=%d)."), SurfP95Cm, SurfMedianCm, SpikePx);
	}
	else if (NormP95Deg > 5.0)
	{
		FailCode = TEXT("GPU_WPO_NORMAL_DIVERGENCE");
		FailMsg = FString::Printf(TEXT("Live D3D12 Post-WPO WorldNormal diverged from Houdini truth (P95=%.2f deg > 5.0 deg)."), NormP95Deg);
	}

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), FailCode.IsEmpty());
	if (!FailCode.IsEmpty())
	{
		Res->SetStringField(TEXT("error_code"), FailCode);
		Res->SetStringField(TEXT("error_message"), FailMsg);
	}
	Res->SetNumberField(TEXT("test_frame"), TestFrame);
	Res->SetNumberField(TEXT("foreground_pixels"), ForegroundPx);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_median_cm"), SurfMedianCm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_p95_cm"), SurfP95Cm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_normal_p95_deg"), NormP95Deg);
	Res->SetNumberField(TEXT("spike_pixels_gt_5cm"), SpikePx);
	OutResult = Res;
	return FailCode.IsEmpty();
}

UMaterialInterface* FVFXForgeGeometryTruthVerifier::CreatePreviewShadedMaterial(const FLinearColor& Tint, bool bUseVertexColor, bool bCheckerUV)
{
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_VFXForgeGeoPreview"));
	UMaterial* Mat = Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), Name, RF_Transient, nullptr, GWarn));
	if (!Mat) return nullptr;

	Mat->MaterialDomain = MD_Surface;
	Mat->BlendMode = BLEND_Opaque;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	Mat->SetUsageByFlag(MATUSAGE_NiagaraMeshParticles, true);

	auto NE = [Mat](UClass* C, int32 X, int32 Y) { return UMaterialEditingLibrary::CreateMaterialExpression(Mat, C, X, Y); };

	UMaterialExpressionVertexNormalWS* VN = Cast<UMaterialExpressionVertexNormalWS>(NE(UMaterialExpressionVertexNormalWS::StaticClass(), -500, 120));
	UMaterialExpressionConstant3Vector* KeyL = Cast<UMaterialExpressionConstant3Vector>(NE(UMaterialExpressionConstant3Vector::StaticClass(), -500, 240));
	KeyL->Constant = FLinearColor(0.577f, -0.577f, 0.577f, 1.0f);
	UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(NE(UMaterialExpressionDotProduct::StaticClass(), -320, 160));
	NdotL->A.Connect(0, VN); NdotL->B.Connect(0, KeyL);
	UMaterialExpressionClamp* Sat = Cast<UMaterialExpressionClamp>(NE(UMaterialExpressionClamp::StaticClass(), -200, 160));
	Sat->MinDefault = 0.0f; Sat->MaxDefault = 1.0f; Sat->Input.Connect(0, NdotL);
	UMaterialExpressionConstant* DiffS = Cast<UMaterialExpressionConstant>(NE(UMaterialExpressionConstant::StaticClass(), -200, 260)); DiffS->R = 0.72f;
	UMaterialExpressionMultiply* Diff = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), -80, 160));
	Diff->A.Connect(0, Sat); Diff->B.Connect(0, DiffS);
	UMaterialExpressionConstant* Amb = Cast<UMaterialExpressionConstant>(NE(UMaterialExpressionConstant::StaticClass(), -80, 260)); Amb->R = 0.30f;
	UMaterialExpressionAdd* Lit = Cast<UMaterialExpressionAdd>(NE(UMaterialExpressionAdd::StaticClass(), 40, 160));
	Lit->A.Connect(0, Diff); Lit->B.Connect(0, Amb);

	UMaterialExpression* BaseColorExpr = nullptr;
	if (bUseVertexColor)
	{
		BaseColorExpr = NE(UMaterialExpressionVertexColor::StaticClass(), -200, -120);
	}
	else
	{
		UMaterialExpressionConstant3Vector* C = Cast<UMaterialExpressionConstant3Vector>(NE(UMaterialExpressionConstant3Vector::StaticClass(), -200, -120));
		C->Constant = Tint;
		BaseColorExpr = C;
	}

	if (bCheckerUV)
	{
		UMaterialExpressionTextureCoordinate* TC = Cast<UMaterialExpressionTextureCoordinate>(NE(UMaterialExpressionTextureCoordinate::StaticClass(), -520, -240));
		UMaterialExpressionConstant* Freq = Cast<UMaterialExpressionConstant>(NE(UMaterialExpressionConstant::StaticClass(), -520, -160)); Freq->R = 6.0f;
		UMaterialExpressionMultiply* Scaled = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), -380, -220));
		Scaled->A.Connect(0, TC); Scaled->B.Connect(0, Freq);
		UMaterialExpressionFrac* Fr = Cast<UMaterialExpressionFrac>(NE(UMaterialExpressionFrac::StaticClass(), -260, -220));
		Fr->Input.Connect(0, Scaled);
		UMaterialExpressionComponentMask* FrR = Cast<UMaterialExpressionComponentMask>(NE(UMaterialExpressionComponentMask::StaticClass(), -180, -220));
		FrR->R = true; FrR->G = false; FrR->B = false; FrR->A = false;
		FrR->Input.Connect(0, Fr);
		UMaterialExpressionConstant* MixC = Cast<UMaterialExpressionConstant>(NE(UMaterialExpressionConstant::StaticClass(), -180, -300)); MixC->R = 0.22f;
		UMaterialExpressionMultiply* Chk = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), -80, -240));
		Chk->A.Connect(0, FrR); Chk->B.Connect(0, MixC);
		UMaterialExpressionAdd* Added = Cast<UMaterialExpressionAdd>(NE(UMaterialExpressionAdd::StaticClass(), 20, -140));
		Added->A.Connect(0, BaseColorExpr); Added->B.Connect(0, Chk);
		BaseColorExpr = Added;
	}

	UMaterialExpressionMultiply* Final = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), 180, 0));
	Final->A.Connect(0, BaseColorExpr);
	Final->B.Connect(0, Lit);
	UMaterialEditingLibrary::ConnectMaterialProperty(Final, TEXT(""), MP_EmissiveColor);

	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Mat->EnsureIsComplete();
	return Mat;
}

UMaterialInterface* FVFXForgeGeometryTruthVerifier::CreateSkeletalDiagnosticMaterial(const FLinearColor& Tint, bool bUseVertexColor)
{
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_VFXForgeSkelDiag"));
	UMaterial* Mat = Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), Name, RF_Transient, nullptr, GWarn));
	if (!Mat) return nullptr;

	Mat->MaterialDomain = MD_Surface;
	Mat->BlendMode = BLEND_Opaque;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	Mat->SetUsageByFlag(MATUSAGE_SkeletalMesh, true);

	auto NE = [Mat](UClass* C, int32 X, int32 Y) { return UMaterialEditingLibrary::CreateMaterialExpression(Mat, C, X, Y); };
	auto MakeConst = [&](float V, int32 X, int32 Y)
	{
		UMaterialExpressionConstant* C = Cast<UMaterialExpressionConstant>(NE(UMaterialExpressionConstant::StaticClass(), X, Y));
		if (C) C->R = V;
		return C;
	};

	UMaterialExpressionVertexNormalWS* VN = Cast<UMaterialExpressionVertexNormalWS>(NE(UMaterialExpressionVertexNormalWS::StaticClass(), -500, 120));
	UMaterialExpressionConstant3Vector* KeyL = Cast<UMaterialExpressionConstant3Vector>(NE(UMaterialExpressionConstant3Vector::StaticClass(), -500, 240));
	KeyL->Constant = FLinearColor(0.577f, -0.577f, 0.577f, 1.0f);
	UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(NE(UMaterialExpressionDotProduct::StaticClass(), -320, 160));
	NdotL->A.Connect(0, VN); NdotL->B.Connect(0, KeyL);
	UMaterialExpressionClamp* Sat = Cast<UMaterialExpressionClamp>(NE(UMaterialExpressionClamp::StaticClass(), -200, 160));
	Sat->MinDefault = 0.0f; Sat->MaxDefault = 1.0f; Sat->Input.Connect(0, NdotL);
	UMaterialExpressionMultiply* Diff = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), -80, 160));
	Diff->A.Connect(0, Sat); Diff->B.Connect(0, MakeConst(0.72f, -200, 260));
	UMaterialExpressionAdd* Lit = Cast<UMaterialExpressionAdd>(NE(UMaterialExpressionAdd::StaticClass(), 40, 160));
	Lit->A.Connect(0, Diff); Lit->B.Connect(0, MakeConst(0.30f, -80, 260));

	UMaterialExpression* BaseColorExpr = nullptr;
	if (bUseVertexColor)
	{
		BaseColorExpr = NE(UMaterialExpressionVertexColor::StaticClass(), -200, -120);
	}
	else
	{
		UMaterialExpressionConstant3Vector* C = Cast<UMaterialExpressionConstant3Vector>(NE(UMaterialExpressionConstant3Vector::StaticClass(), -200, -120));
		C->Constant = Tint;
		BaseColorExpr = C;
	}
	UMaterialExpressionMultiply* Beauty0 = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), 180, -40));
	Beauty0->A.Connect(0, BaseColorExpr); Beauty0->B.Connect(0, Lit);

	// Mode 1: (WorldPosition + 256) / 512
	UMaterialExpressionWorldPosition* WP = Cast<UMaterialExpressionWorldPosition>(NE(UMaterialExpressionWorldPosition::StaticClass(), -100, 280));
	WP->WorldPositionShaderOffset = WPT_Default;
	UMaterialExpressionAdd* PosBias = Cast<UMaterialExpressionAdd>(NE(UMaterialExpressionAdd::StaticClass(), 60, 280));
	PosBias->A.Connect(0, WP); PosBias->B.Connect(0, MakeConst(256.0f, -100, 360));
	UMaterialExpressionMultiply* PosEnc1 = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), 200, 280));
	PosEnc1->A.Connect(0, PosBias); PosEnc1->B.Connect(0, MakeConst(1.0f / 512.0f, 60, 360));

	// Mode 2: WorldNormal * 0.5 + 0.5
	UMaterialExpressionConstant* HalfC = MakeConst(0.5f, -100, 440);
	UMaterialExpressionMultiply* NHalf = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), 60, 440));
	NHalf->A.Connect(0, VN); NHalf->B.Connect(0, HalfC);
	UMaterialExpressionAdd* Norm2 = Cast<UMaterialExpressionAdd>(NE(UMaterialExpressionAdd::StaticClass(), 200, 440));
	Norm2->A.Connect(0, NHalf); Norm2->B.Connect(0, HalfC);

	UMaterialExpressionScalarParameter* DiagMode = Cast<UMaterialExpressionScalarParameter>(NE(UMaterialExpressionScalarParameter::StaticClass(), 180, 560));
	DiagMode->ParameterName = TEXT("DiagnosticMode");
	DiagMode->DefaultValue = 0.0f;
	DiagMode->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionClamp* A01 = Cast<UMaterialExpressionClamp>(NE(UMaterialExpressionClamp::StaticClass(), 340, 520));
	A01->MinDefault = 0.0f; A01->MaxDefault = 1.0f; A01->Input.Connect(0, DiagMode);
	UMaterialExpressionSubtract* M1 = Cast<UMaterialExpressionSubtract>(NE(UMaterialExpressionSubtract::StaticClass(), 340, 620));
	M1->A.Connect(0, DiagMode); M1->B.Connect(0, MakeConst(1.0f, 180, 640));
	UMaterialExpressionClamp* A12 = Cast<UMaterialExpressionClamp>(NE(UMaterialExpressionClamp::StaticClass(), 480, 620));
	A12->MinDefault = 0.0f; A12->MaxDefault = 1.0f; A12->Input.Connect(0, M1);

	UMaterialExpressionLinearInterpolate* B01 = Cast<UMaterialExpressionLinearInterpolate>(NE(UMaterialExpressionLinearInterpolate::StaticClass(), 440, 120));
	B01->A.Connect(0, Beauty0); B01->B.Connect(0, PosEnc1); B01->Alpha.Connect(0, A01);
	UMaterialExpressionLinearInterpolate* Final = Cast<UMaterialExpressionLinearInterpolate>(NE(UMaterialExpressionLinearInterpolate::StaticClass(), 620, 220));
	Final->A.Connect(0, B01); Final->B.Connect(0, Norm2); Final->Alpha.Connect(0, A12);

	UMaterialEditingLibrary::ConnectMaterialProperty(Final, TEXT(""), MP_EmissiveColor);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Mat->EnsureIsComplete();
#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif
	return Mat;
}

namespace
{
struct FPhase2WorldTri
{
	FVector3d A, B, C, Normal;
	FVector3d NA, NB, NC;
	FVector3d MinB, MaxB;
};

bool EvaluateGpuPixelsAgainstWorldTris(
	const TArray<FLinearColor>& GpuPosEnc,
	const TArray<FLinearColor>& GpuNormBiased,
	const TArray<FPhase2WorldTri>& WorldTris,
	int32 CaptureSize,
	double MaxPosP95Cm,
	double MaxNormalP95Deg,
	TArray<FLinearColor>& OutHeatmapTile,
	int32& OutForegroundPx,
	double& OutMedianCm,
	double& OutP95Cm,
	double& OutNormP95Deg,
	int32& OutSpikePx,
	FString& OutFailCode,
	FString& OutFailMsg)
{
	const int32 TotalPx = CaptureSize * CaptureSize;
	OutHeatmapTile.SetNumZeroed(TotalPx);
	TArray<double> SurfaceDistErrsCm;
	TArray<double> NormalAngleErrsDeg;
	OutForegroundPx = 0;
	OutSpikePx = 0;

	for (int32 i = 0; i < TotalPx; ++i)
	{
		const FLinearColor& Enc = GpuPosEnc[i];
		const FLinearColor& NB = GpuNormBiased[i];
		if (Enc.R < 0.015f && Enc.G < 0.015f && Enc.B < 0.015f)
		{
			OutHeatmapTile[i] = FLinearColor(0.02f, 0.02f, 0.04f, 1.0f);
			continue;
		}
		OutForegroundPx++;

		const FVector3d PGpu(
			static_cast<double>(Enc.R) * 512.0 - 256.0,
			static_cast<double>(Enc.G) * 512.0 - 256.0,
			static_cast<double>(Enc.B) * 512.0 - 256.0);
		const FVector3d NGpu = FVector3d(
			static_cast<double>(NB.R) * 2.0 - 1.0,
			static_cast<double>(NB.G) * 2.0 - 1.0,
			static_cast<double>(NB.B) * 2.0 - 1.0).GetSafeNormal();

		double BestDist = 1e18;
		FVector3d BestNorm(0, 0, 1);
		for (const FPhase2WorldTri& T : WorldTris)
		{
			const double dx = FMath::Max(0.0, FMath::Max(T.MinB.X - PGpu.X, PGpu.X - T.MaxB.X));
			const double dy = FMath::Max(0.0, FMath::Max(T.MinB.Y - PGpu.Y, PGpu.Y - T.MaxB.Y));
			const double dz = FMath::Max(0.0, FMath::Max(T.MinB.Z - PGpu.Z, PGpu.Z - T.MaxB.Z));
			if (dx * dx + dy * dy + dz * dz >= BestDist * BestDist) continue;
			double WA = 1.0, WB = 0.0, WC = 0.0;
			const double D = PointToTriangleDistanceAndBaryCm(PGpu, T.A, T.B, T.C, WA, WB, WC);
			if (D < BestDist)
			{
				BestDist = D;
				const FVector3d InterpN = (T.NA * WA + T.NB * WB + T.NC * WC).GetSafeNormal();
				BestNorm = InterpN.IsNearlyZero() ? T.Normal : InterpN;
			}
		}

		SurfaceDistErrsCm.Add(BestDist);
		if (BestDist > 5.0) OutSpikePx++;

		const double DotN = FMath::Clamp(FMath::Abs(FVector3d::DotProduct(NGpu, BestNorm)), 0.0, 1.0);
		NormalAngleErrsDeg.Add(FMath::RadiansToDegrees(FMath::Acos(DotN)));

		const float Heat = FMath::Clamp(static_cast<float>(BestDist * 0.50), 0.0f, 1.0f);
		OutHeatmapTile[i] = FLinearColor(
			FMath::Clamp(Heat * 2.0f, 0.0f, 1.0f),
			FMath::Clamp(0.18f + (1.0f - FMath::Abs(Heat - 0.5f) * 2.0f) * 0.75f, 0.0f, 1.0f),
			FMath::Clamp(0.25f * (1.0f - Heat), 0.0f, 1.0f),
			1.0f);
	}

	OutMedianCm = PercentileSortedGeo(SurfaceDistErrsCm, 50.0);
	OutP95Cm = PercentileSortedGeo(SurfaceDistErrsCm, 95.0);
	OutNormP95Deg = PercentileSortedGeo(NormalAngleErrsDeg, 95.0);

	if (OutForegroundPx > 0 && OutP95Cm > MaxPosP95Cm)
	{
		FBox3d GpuBox(ForceInit), GtBox(ForceInit);
		for (int32 i = 0; i < TotalPx; ++i)
		{
			const FLinearColor& Enc = GpuPosEnc[i];
			if (Enc.R < 0.015f && Enc.G < 0.015f && Enc.B < 0.015f) continue;
			GpuBox += FVector3d(Enc.R * 512.0 - 256.0, Enc.G * 512.0 - 256.0, Enc.B * 512.0 - 256.0);
		}
		for (const FPhase2WorldTri& T : WorldTris) { GtBox += T.A; GtBox += T.B; GtBox += T.C; }
		UE_LOG(LogTemp, Warning, TEXT("[VFXForgeGeoTruth] DIVERGENCE Fg=%d P95=%.2fcm GpuBox=[%s .. %s] GtBox=[%s .. %s]"),
			OutForegroundPx, OutP95Cm, *GpuBox.Min.ToString(), *GpuBox.Max.ToString(), *GtBox.Min.ToString(), *GtBox.Max.ToString());
	}

	if (OutForegroundPx < 60)
	{
		OutFailCode = TEXT("ANIMATED_GEOMETRY_CULLED");
		OutFailMsg = FString::Printf(TEXT("Animated geometry missing/culled in live D3D12 view (foreground_pixels=%d < 60)."), OutForegroundPx);
		return false;
	}
	if (OutP95Cm > MaxPosP95Cm)
	{
		OutFailCode = TEXT("GPU_WPO_TRUTH_DIVERGENCE");
		OutFailMsg = FString::Printf(TEXT("Live D3D12 surface P95 %.3f cm > %.3f cm (median=%.3f cm, spikes=%d)."), OutP95Cm, MaxPosP95Cm, OutMedianCm, OutSpikePx);
		return false;
	}
	if (OutNormP95Deg > MaxNormalP95Deg)
	{
		OutFailCode = TEXT("GPU_WPO_NORMAL_DIVERGENCE");
		OutFailMsg = FString::Printf(TEXT("Live D3D12 normal P95 %.2f deg > %.2f deg."), OutNormP95Deg, MaxNormalP95Deg);
		return false;
	}
	return true;
}
} // namespace

bool FVFXForgeGeometryTruthVerifier::VerifySoftOrRemeshVATGpuPostWpoVsHoudiniTruth(
	UStaticMesh* VatMesh,
	UMaterialInterface* VatMaterial,
	const FString& GroundTruthJsonPath,
	float TestFrame,
	const FTransform& ActorTransform,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 CaptureSize,
	float BoundsScaleOverride,
	double MaxPosP95Cm,
	double MaxNormalP95Deg,
	TArray<FLinearColor>& OutPosVisTile,
	TArray<FLinearColor>& OutNormalVisTile,
	TArray<FLinearColor>& OutHeatmapTile,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *GroundTruthJsonPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)
		|| !Root.IsValid())
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_LOAD_FAILED"), FString::Printf(TEXT("Cannot load %s"), *GroundTruthJsonPath));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* FramesArr = nullptr;
	if (!Root->TryGetArrayField(TEXT("frames"), FramesArr) || !FramesArr)
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_INVALID"), TEXT("Missing frames array."));
		return false;
	}

	TSharedPtr<FJsonObject> TargetFrameObj;
	for (const TSharedPtr<FJsonValue>& FV : *FramesArr)
	{
		if (!FV.IsValid() || FV->Type != EJson::Object) continue;
		const TSharedPtr<FJsonObject> FO = FV->AsObject();
		if (FMath::Abs(FO->GetNumberField(TEXT("frame")) - static_cast<double>(TestFrame)) < 1e-3)
		{
			TargetFrameObj = FO;
			break;
		}
	}
	if (!TargetFrameObj.IsValid())
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_FRAME_MISSING"), FString::Printf(TEXT("Frame %.2f not found."), TestFrame));
		return false;
	}

	TArray<FPhase2WorldTri> WorldTris;
	const FQuat4d ActorQ(ActorTransform.GetRotation());

	// Format A: Dynamic Remeshing per-frame "triangles_ue_cm"
	const TArray<TSharedPtr<FJsonValue>>* PerFrameTris = nullptr;
	if (TargetFrameObj->TryGetArrayField(TEXT("triangles_ue_cm"), PerFrameTris) && PerFrameTris)
	{
		const TArray<TSharedPtr<FJsonValue>>* FaceNorms = nullptr;
		TargetFrameObj->TryGetArrayField(TEXT("face_normals_ue"), FaceNorms);
		WorldTris.Reserve(PerFrameTris->Num());
		for (int32 t = 0; t < PerFrameTris->Num(); ++t)
		{
			const TArray<TSharedPtr<FJsonValue>>& Tri = (*PerFrameTris)[t]->AsArray();
			if (Tri.Num() < 3) continue;
			auto ReadPt = [&](int32 k)
			{
				const TArray<TSharedPtr<FJsonValue>>& C = Tri[k]->AsArray();
				const FVector W = ActorTransform.TransformPosition(FVector(C[0]->AsNumber(), C[1]->AsNumber(), C[2]->AsNumber()));
				return FVector3d(W.X, W.Y, W.Z);
			};
			FPhase2WorldTri WT;
			WT.A = ReadPt(0); WT.B = ReadPt(1); WT.C = ReadPt(2);
			if (FaceNorms && FaceNorms->IsValidIndex(t))
			{
				const TArray<TSharedPtr<FJsonValue>>& N = (*FaceNorms)[t]->AsArray();
				WT.Normal = ActorQ.RotateVector(FVector3d(N[0]->AsNumber(), N[1]->AsNumber(), N[2]->AsNumber())).GetSafeNormal();
			}
			else
			{
				WT.Normal = FVector3d::CrossProduct(WT.C - WT.A, WT.B - WT.A).GetSafeNormal();
			}
			WT.MinB = FVector3d(FMath::Min3(WT.A.X, WT.B.X, WT.C.X), FMath::Min3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Min3(WT.A.Z, WT.B.Z, WT.C.Z));
			WT.MaxB = FVector3d(FMath::Max3(WT.A.X, WT.B.X, WT.C.X), FMath::Max3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Max3(WT.A.Z, WT.B.Z, WT.C.Z));
			WT.NA = WT.Normal; WT.NB = WT.Normal; WT.NC = WT.Normal;
			WorldTris.Add(WT);
		}
		// Match Houdini Normal SOP (type=0, smooth area-weighted point normals) by welding coincident triangle vertices!
		TMap<FIntVector, FVector3d> WeldedNormAccum;
		auto PosKey = [](const FVector3d& P) -> FIntVector
		{
			return FIntVector(FMath::RoundToInt(P.X * 100.0), FMath::RoundToInt(P.Y * 100.0), FMath::RoundToInt(P.Z * 100.0));
		};
		for (const FPhase2WorldTri& WT : WorldTris)
		{
			const FVector3d AreaVec = FVector3d::CrossProduct(WT.C - WT.A, WT.B - WT.A);
			const FVector3d SignedAreaN = (FVector3d::DotProduct(AreaVec, WT.Normal) >= 0.0) ? AreaVec : -AreaVec;
			WeldedNormAccum.FindOrAdd(PosKey(WT.A)) += SignedAreaN;
			WeldedNormAccum.FindOrAdd(PosKey(WT.B)) += SignedAreaN;
			WeldedNormAccum.FindOrAdd(PosKey(WT.C)) += SignedAreaN;
		}
		for (FPhase2WorldTri& WT : WorldTris)
		{
			if (const FVector3d* S = WeldedNormAccum.Find(PosKey(WT.A))) { const FVector3d U = S->GetSafeNormal(); if (!U.IsNearlyZero()) WT.NA = U; }
			if (const FVector3d* S = WeldedNormAccum.Find(PosKey(WT.B))) { const FVector3d U = S->GetSafeNormal(); if (!U.IsNearlyZero()) WT.NB = U; }
			if (const FVector3d* S = WeldedNormAccum.Find(PosKey(WT.C))) { const FVector3d U = S->GetSafeNormal(); if (!U.IsNearlyZero()) WT.NC = U; }
		}
	}
	else
	{
		// Format B: Soft VAT root "triangles" + per-frame "positions_ue_cm" / "normals_ue"
		const TArray<TSharedPtr<FJsonValue>>& RootTris = Root->GetArrayField(TEXT("triangles"));
		const TArray<TSharedPtr<FJsonValue>>& PosArr = TargetFrameObj->GetArrayField(TEXT("positions_ue_cm"));
		const TArray<TSharedPtr<FJsonValue>>& NrmArr = TargetFrameObj->GetArrayField(TEXT("normals_ue"));
		TArray<FVector3d> VertsW, NormsW;
		VertsW.Reserve(PosArr.Num());
		NormsW.Reserve(NrmArr.Num());
		for (int32 i = 0; i < PosArr.Num(); ++i)
		{
			const TArray<TSharedPtr<FJsonValue>>& P = PosArr[i]->AsArray();
			const FVector W = ActorTransform.TransformPosition(FVector(P[0]->AsNumber(), P[1]->AsNumber(), P[2]->AsNumber()));
			VertsW.Add(FVector3d(W.X, W.Y, W.Z));
		}
		for (int32 i = 0; i < NrmArr.Num(); ++i)
		{
			const TArray<TSharedPtr<FJsonValue>>& N = NrmArr[i]->AsArray();
			NormsW.Add(ActorQ.RotateVector(FVector3d(N[0]->AsNumber(), N[1]->AsNumber(), N[2]->AsNumber())).GetSafeNormal());
		}
		WorldTris.Reserve(RootTris.Num());
		for (const TSharedPtr<FJsonValue>& TV : RootTris)
		{
			const TArray<TSharedPtr<FJsonValue>>& Idx = TV->AsArray();
			const int32 a = static_cast<int32>(Idx[0]->AsNumber());
			const int32 b = static_cast<int32>(Idx[1]->AsNumber());
			const int32 c = static_cast<int32>(Idx[2]->AsNumber());
			if (!VertsW.IsValidIndex(a) || !VertsW.IsValidIndex(b) || !VertsW.IsValidIndex(c)) continue;
			FPhase2WorldTri WT;
			WT.A = VertsW[a]; WT.B = VertsW[b]; WT.C = VertsW[c];
			const bool bHasVertNorms = NormsW.IsValidIndex(a) && NormsW.IsValidIndex(b) && NormsW.IsValidIndex(c);
			WT.Normal = bHasVertNorms
				? (NormsW[a] + NormsW[b] + NormsW[c]).GetSafeNormal()
				: FVector3d::CrossProduct(WT.C - WT.A, WT.B - WT.A).GetSafeNormal();
			WT.NA = bHasVertNorms ? NormsW[a] : WT.Normal;
			WT.NB = bHasVertNorms ? NormsW[b] : WT.Normal;
			WT.NC = bHasVertNorms ? NormsW[c] : WT.Normal;
			WT.MinB = FVector3d(FMath::Min3(WT.A.X, WT.B.X, WT.C.X), FMath::Min3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Min3(WT.A.Z, WT.B.Z, WT.C.Z));
			WT.MaxB = FVector3d(FMath::Max3(WT.A.X, WT.B.X, WT.C.X), FMath::Max3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Max3(WT.A.Z, WT.B.Z, WT.C.Z));
			WorldTris.Add(WT);
		}
	}

	TMap<FName, float> PosScalars, NormScalars;
	PosScalars.Add(TEXT("Display Frame"), TestFrame);
	PosScalars.Add(TEXT("DiagnosticMode"), 1.0f);
	NormScalars.Add(TEXT("Display Frame"), TestFrame);
	NormScalars.Add(TEXT("DiagnosticMode"), 2.0f);

	if (!Capture3DStaticMeshD3D12(VatMesh, VatMaterial, PosScalars, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, OutPosVisTile, BoundsScaleOverride)
		|| !Capture3DStaticMeshD3D12(VatMesh, VatMaterial, NormScalars, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, OutNormalVisTile, BoundsScaleOverride))
	{
		OutResult = MakeGeoTruthErr(TEXT("GPU_CAPTURE_FAILED"), TEXT("Live D3D12 capture failed for Soft/Remesh VAT."));
		return false;
	}

	int32 FgPx = 0, SpikePx = 0;
	double MedianCm = 0.0, P95Cm = 0.0, NormP95Deg = 0.0;
	FString FailCode, FailMsg;
	const bool bOk = EvaluateGpuPixelsAgainstWorldTris(
		OutPosVisTile, OutNormalVisTile, WorldTris, CaptureSize, MaxPosP95Cm, MaxNormalP95Deg,
		OutHeatmapTile, FgPx, MedianCm, P95Cm, NormP95Deg, SpikePx, FailCode, FailMsg);

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bOk);
	if (!bOk)
	{
		Res->SetStringField(TEXT("error_code"), FailCode);
		Res->SetStringField(TEXT("error_message"), FailMsg);
	}
	Res->SetNumberField(TEXT("test_frame"), TestFrame);
	Res->SetNumberField(TEXT("gt_triangles"), WorldTris.Num());
	Res->SetNumberField(TEXT("foreground_pixels"), FgPx);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_median_cm"), MedianCm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_p95_cm"), P95Cm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_normal_p95_deg"), NormP95Deg);
	Res->SetNumberField(TEXT("spike_pixels_gt_5cm"), SpikePx);
	OutResult = Res;
	return bOk;
}

bool FVFXForgeGeometryTruthVerifier::Capture3DSkeletalMeshD3D12(
	USkeletalMesh* SkelMesh,
	UAnimSequence* AnimSeq,
	float AnimTimeSec,
	UMaterialInterface* Material,
	const TMap<FName, float>& Scalars,
	const FTransform& ActorTransform,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 TileSize,
	TArray<FLinearColor>& OutPixels)
{
	FVFXSceneMeshItem Item;
	Item.SkeletalMesh = SkelMesh;
	Item.AnimSequence = AnimSeq;
	Item.AnimTimeSec = AnimTimeSec;
	Item.Material = Material;
	Item.Scalars = Scalars;
	Item.Transform = ActorTransform;
	Item.BoundsScale = 4.0f;
	TArray<FVFXSceneMeshItem> Items;
	Items.Add(MoveTemp(Item));
	return Capture3DMultiMeshSceneD3D12(Items, CameraLocation, LookAtTarget, FovDeg, TileSize, OutPixels);
}

bool FVFXForgeGeometryTruthVerifier::VerifySkeletalDebrisGpuVsHoudiniTruth(
	USkeletalMesh* SkelMesh,
	UAnimSequence* AnimSeq,
	UMaterialInterface* DiagnosticMat,
	const FString& GroundTruthJsonPath,
	int32 TestFrame,
	float Fps,
	const FTransform& ActorTransform,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 CaptureSize,
	TArray<FLinearColor>& OutBeautyTile,
	TArray<FLinearColor>& OutHeatmapTile,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *GroundTruthJsonPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)
		|| !Root.IsValid())
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_LOAD_FAILED"), FString::Printf(TEXT("Cannot load %s"), *GroundTruthJsonPath));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& RootTris = Root->GetArrayField(TEXT("triangles"));
	const TArray<TSharedPtr<FJsonValue>>& FramesArr = Root->GetArrayField(TEXT("frames"));
	TSharedPtr<FJsonObject> TargetFrameObj;
	for (const TSharedPtr<FJsonValue>& FV : FramesArr)
	{
		const TSharedPtr<FJsonObject> FO = FV->AsObject();
		if (static_cast<int32>(FO->GetNumberField(TEXT("frame"))) == TestFrame)
		{
			TargetFrameObj = FO;
			break;
		}
	}
	if (!TargetFrameObj.IsValid())
	{
		OutResult = MakeGeoTruthErr(TEXT("GROUND_TRUTH_FRAME_MISSING"), FString::Printf(TEXT("Skeletal GT frame %d missing."), TestFrame));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& WVertsArr = TargetFrameObj->GetArrayField(TEXT("world_vertices_ue_cm"));
	const TArray<TSharedPtr<FJsonValue>>& WNormsArr = TargetFrameObj->GetArrayField(TEXT("world_normals_ue"));
	const FQuat4d ActorQ(ActorTransform.GetRotation());
	TArray<FVector3d> VertsW, NormsW;
	VertsW.Reserve(WVertsArr.Num());
	NormsW.Reserve(WNormsArr.Num());
	for (int32 i = 0; i < WVertsArr.Num(); ++i)
	{
		const TArray<TSharedPtr<FJsonValue>>& P = WVertsArr[i]->AsArray();
		const FVector W = ActorTransform.TransformPosition(FVector(P[0]->AsNumber(), P[1]->AsNumber(), P[2]->AsNumber()));
		VertsW.Add(FVector3d(W.X, W.Y, W.Z));
	}
	for (int32 i = 0; i < WNormsArr.Num(); ++i)
	{
		const TArray<TSharedPtr<FJsonValue>>& N = WNormsArr[i]->AsArray();
		NormsW.Add(ActorQ.RotateVector(FVector3d(N[0]->AsNumber(), N[1]->AsNumber(), N[2]->AsNumber())).GetSafeNormal());
	}

	TArray<FPhase2WorldTri> WorldTris;
	WorldTris.Reserve(RootTris.Num());
	for (const TSharedPtr<FJsonValue>& TV : RootTris)
	{
		const TArray<TSharedPtr<FJsonValue>>& Idx = TV->AsArray();
		const int32 a = static_cast<int32>(Idx[0]->AsNumber());
		const int32 b = static_cast<int32>(Idx[1]->AsNumber());
		const int32 c = static_cast<int32>(Idx[2]->AsNumber());
		if (!VertsW.IsValidIndex(a) || !VertsW.IsValidIndex(b) || !VertsW.IsValidIndex(c)) continue;
		FPhase2WorldTri WT;
		WT.A = VertsW[a]; WT.B = VertsW[b]; WT.C = VertsW[c];
		const bool bHasVertNorms = NormsW.IsValidIndex(a) && NormsW.IsValidIndex(b) && NormsW.IsValidIndex(c);
		WT.Normal = bHasVertNorms
			? (NormsW[a] + NormsW[b] + NormsW[c]).GetSafeNormal()
			: FVector3d::CrossProduct(WT.C - WT.A, WT.B - WT.A).GetSafeNormal();
		WT.NA = bHasVertNorms ? NormsW[a] : WT.Normal;
		WT.NB = bHasVertNorms ? NormsW[b] : WT.Normal;
		WT.NC = bHasVertNorms ? NormsW[c] : WT.Normal;
		WT.MinB = FVector3d(FMath::Min3(WT.A.X, WT.B.X, WT.C.X), FMath::Min3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Min3(WT.A.Z, WT.B.Z, WT.C.Z));
		WT.MaxB = FVector3d(FMath::Max3(WT.A.X, WT.B.X, WT.C.X), FMath::Max3(WT.A.Y, WT.B.Y, WT.C.Y), FMath::Max3(WT.A.Z, WT.B.Z, WT.C.Z));
		WorldTris.Add(WT);
	}

	const float AnimTimeSec = static_cast<float>(FMath::Max(0, TestFrame - 1)) / FMath::Max(1.0f, Fps);
	TMap<FName, float> S0, S1, S2;
	S0.Add(TEXT("DiagnosticMode"), 0.0f);
	S1.Add(TEXT("DiagnosticMode"), 1.0f);
	S2.Add(TEXT("DiagnosticMode"), 2.0f);

	TArray<FLinearColor> GpuPos, GpuNorm;
	if (!Capture3DSkeletalMeshD3D12(SkelMesh, AnimSeq, AnimTimeSec, DiagnosticMat, S0, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, OutBeautyTile)
		|| !Capture3DSkeletalMeshD3D12(SkelMesh, AnimSeq, AnimTimeSec, DiagnosticMat, S1, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, GpuPos)
		|| !Capture3DSkeletalMeshD3D12(SkelMesh, AnimSeq, AnimTimeSec, DiagnosticMat, S2, ActorTransform, CameraLocation, LookAtTarget, FovDeg, CaptureSize, GpuNorm))
	{
		OutResult = MakeGeoTruthErr(TEXT("GPU_CAPTURE_FAILED"), TEXT("Live D3D12 capture failed for Skeletal Rigid Debris."));
		return false;
	}

	int32 FgPx = 0, SpikePx = 0;
	double MedianCm = 0.0, P95Cm = 0.0, NormP95Deg = 0.0;
	FString FailCode, FailMsg;
	const bool bOk = EvaluateGpuPixelsAgainstWorldTris(
		GpuPos, GpuNorm, WorldTris, CaptureSize, /*MaxPosP95Cm=*/1.25, /*MaxNormalP95Deg=*/6.0,
		OutHeatmapTile, FgPx, MedianCm, P95Cm, NormP95Deg, SpikePx, FailCode, FailMsg);

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bOk);
	if (!bOk)
	{
		Res->SetStringField(TEXT("error_code"), FailCode);
		Res->SetStringField(TEXT("error_message"), FailMsg);
	}
	Res->SetNumberField(TEXT("test_frame"), TestFrame);
	Res->SetNumberField(TEXT("anim_time_sec"), AnimTimeSec);
	Res->SetNumberField(TEXT("foreground_pixels"), FgPx);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_median_cm"), MedianCm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_surface_p95_cm"), P95Cm);
	Res->SetNumberField(TEXT("gpu_vs_houdini_normal_p95_deg"), NormP95Deg);
	Res->SetNumberField(TEXT("spike_pixels_gt_5cm"), SpikePx);
	OutResult = Res;
	return bOk;
}

bool FVFXForgeGeometryTruthVerifier::Capture3DMultiMeshSceneD3D12(
	const TArray<FVFXSceneMeshItem>& Items,
	const FVector& CameraLocation,
	const FVector& LookAtTarget,
	float FovDeg,
	int32 TileSize,
	TArray<FLinearColor>& OutPixels)
{
	FString RHIName, Adapter;
	if (Items.IsEmpty() || !FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		return false;
	}

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bAllowAudioPlayback = false;
	CVs.bForceMipsResident = true;
	CVs.bCreatePhysicsScene = false;
	CVs.bShouldSimulatePhysics = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	if (!World) return false;

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, TileSize, TileSize, RTF_RGBA32f, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), false));
	if (!RT.IsValid()) return false;

	TArray<TStrongObjectPtr<UMaterialInstanceDynamic>> KeptMIDs;
	for (const FVFXSceneMeshItem& Item : Items)
	{
		if (!Item.Material) continue;
		TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(Item.Material, World));
		if (!MID.IsValid()) continue;
		for (const TPair<FName, float>& P : Item.Scalars) MID->SetScalarParameterValue(P.Key, P.Value);
		Item.Material->EnsureIsComplete();
		MID->EnsureIsComplete();
		KeptMIDs.Add(MID);

		if (Item.StaticMesh)
		{
			FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(Item.StaticMesh);
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(World);
			Comp->SetStaticMesh(Item.StaticMesh);
			const int32 NumMats = FMath::Max(1, Item.StaticMesh->GetStaticMaterials().Num());
			for (int32 s = 0; s < NumMats; ++s) Comp->SetMaterial(s, MID.Get());
			Comp->SetCastShadow(false);
			Comp->SetBoundsScale(Item.BoundsScale);
			Preview.AddComponent(Comp, Item.Transform);
		}
		else if (Item.SkeletalMesh)
		{
			Item.SkeletalMesh->WaitForPendingInitOrStreaming();
			USkeletalMeshComponent* SkComp = NewObject<USkeletalMeshComponent>(World);
			SkComp->SetSkeletalMesh(Item.SkeletalMesh);
			SkComp->SetForcedLOD(1);
			const int32 NumMats = FMath::Max(1, Item.SkeletalMesh->GetMaterials().Num());
			for (int32 s = 0; s < NumMats; ++s) SkComp->SetMaterial(s, MID.Get());
			SkComp->SetCastShadow(false);
			SkComp->SetBoundsScale(Item.BoundsScale);
			SkComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			Preview.AddComponent(SkComp, Item.Transform);
			if (Item.AnimSequence)
			{
				SkComp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				SkComp->SetAnimation(Item.AnimSequence);
				SkComp->SetPosition(Item.AnimTimeSec, false);
				SkComp->TickAnimation(0.0f, false);
				SkComp->RefreshBoneTransforms();
				SkComp->FinalizeBoneTransform();
				SkComp->MarkRenderDynamicDataDirty();
			}
		}
	}

#if WITH_EDITOR
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif

	USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(World);
	Cap->TextureTarget = RT.Get();
	Cap->ProjectionType = ECameraProjectionMode::Perspective;
	Cap->FOVAngle = FovDeg;
	Cap->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetBloom(false);
	Cap->ShowFlags.SetEyeAdaptation(false);
	Cap->ShowFlags.SetMotionBlur(false);
	Cap->ShowFlags.SetTemporalAA(false);
	Cap->ShowFlags.SetAntiAliasing(false);
	const FRotator CamRot = (LookAtTarget - CameraLocation).Rotation();
	Preview.AddComponent(Cap, FTransform(CamRot, CameraLocation));

	World->SendAllEndOfFrameUpdates();
	Cap->CaptureScene();
	FlushRenderingCommands();

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	if (!Res) return false;
	OutPixels.Reset();
	return Res->ReadLinearColorPixels(OutPixels) && OutPixels.Num() == TileSize * TileSize;
}

bool FVFXForgeGeometryTruthVerifier::AuditCookReadinessPackageDependencies(
	const TArray<FString>& AssetObjectPaths,
	TSharedPtr<FJsonObject>& OutReport)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	TArray<TSharedPtr<FJsonValue>> AuditedArr;
	TArray<TSharedPtr<FJsonValue>> ViolationsArr;
	int32 AuditedCount = 0;

	for (const FString& ObjPath : AssetObjectPaths)
	{
		const FString PkgName = FPackageName::ObjectPathToPackageName(ObjPath);
		FString DiskFile;
		const bool bExistsOnDisk = FPackageName::TryConvertLongPackageNameToFilename(PkgName, DiskFile, FPackageName::GetAssetPackageExtension())
			&& IFileManager::Get().FileExists(*DiskFile);
		UObject* Loaded = LoadObject<UObject>(nullptr, *ObjPath);

		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("object_path"), ObjPath);
		Item->SetBoolField(TEXT("exists_on_disk"), bExistsOnDisk);
		Item->SetBoolField(TEXT("reloaded"), Loaded != nullptr);

		bool bItemOk = bExistsOnDisk && (Loaded != nullptr);
		if (Loaded)
		{
			UPackage* OuterPkg = Loaded->GetOutermost();
			const bool bNonTransient = (OuterPkg != nullptr) && (OuterPkg != GetTransientPackage()) && !Loaded->HasAnyFlags(RF_Transient);
			Item->SetBoolField(TEXT("non_transient_outer"), bNonTransient);
			if (!bNonTransient)
			{
				bItemOk = false;
				ViolationsArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s has RF_Transient outer"), *ObjPath)));
			}

			if (UMaterialInterface* MatIf = Cast<UMaterialInterface>(Loaded))
			{
				MatIf->EnsureIsComplete();
				const FMaterialResource* Res = MatIf->GetMaterialResource(GMaxRHIShaderPlatform);
				const bool bHasShaderMap = (Res != nullptr) && (Res->GetGameThreadShaderMap() != nullptr) && Res->GetCompileErrors().IsEmpty();
				Item->SetBoolField(TEXT("sm6_shader_map_valid"), bHasShaderMap);
				if (!bHasShaderMap)
				{
					bItemOk = false;
					ViolationsArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s missing valid SM6 shader map"), *ObjPath)));
				}
			}
			else if (UTexture2D* Tex = Cast<UTexture2D>(Loaded))
			{
				FVFXForgeTextureFidelityVerifier::ForceTextureResident(Tex);
				const bool bValidTex = (Tex->GetSizeX() > 0 && Tex->GetSizeY() > 0 && Tex->GetPlatformData() != nullptr);
				Item->SetBoolField(TEXT("texture_platform_data_valid"), bValidTex);
				if (!bValidTex)
				{
					bItemOk = false;
					ViolationsArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s missing valid Texture PlatformData"), *ObjPath)));
				}
			}
		}
		else
		{
			ViolationsArr.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s failed reload from disk"), *ObjPath)));
		}

		Item->SetBoolField(TEXT("passed"), bItemOk);
		AuditedArr.Add(MakeShared<FJsonValueObject>(Item));
		AuditedCount++;
	}

	const bool bAllPassed = (AuditedCount > 0) && ViolationsArr.IsEmpty();
	Rep->SetBoolField(TEXT("success"), bAllPassed);
	Rep->SetNumberField(TEXT("audited_asset_count"), AuditedCount);
	Rep->SetNumberField(TEXT("violation_count"), ViolationsArr.Num());
	Rep->SetArrayField(TEXT("violations"), ViolationsArr);
	Rep->SetArrayField(TEXT("assets"), AuditedArr);
	return bAllPassed;
}
