#include "VFXForgeTransformOracle.h"

#include "VFXForgeMeshIntegrityVerifier.h"

#include "Engine/StaticMesh.h"
#include "Misc/FileHelper.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshResources.h"

namespace
{
TSharedRef<FJsonObject> MakeTransformError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

FMatrix MakeBasisC(bool bNegateZToY)
{
	// Row-vector / column-vector consistent symmetric orthogonal basis (det = -1 when !bNegateZToY, +1 when bNegateZToY? Wait:
	// det([[1,0,0],[0,0,1],[0,1,0]]) = -1; det([[1,0,0],[0,0,-1],[0,1,0]]) = +1!)
	FMatrix C = FMatrix::Identity;
	C.M[0][0] = 1.0; C.M[0][1] = 0.0; C.M[0][2] = 0.0;
	C.M[1][0] = 0.0; C.M[1][1] = 0.0; C.M[1][2] = bNegateZToY ? -1.0 : 1.0;
	C.M[2][0] = 0.0; C.M[2][1] = 1.0; C.M[2][2] = 0.0;
	return C;
}

FVector3d MulMat3Vec(const double M[3][3], const FVector3d& V)
{
	return FVector3d(
		M[0][0] * V.X + M[0][1] * V.Y + M[0][2] * V.Z,
		M[1][0] * V.X + M[1][1] * V.Y + M[1][2] * V.Z,
		M[2][0] * V.X + M[2][1] * V.Y + M[2][2] * V.Z);
}

void QuatToMat3(const FQuat4d& QIn, double OutM[3][3])
{
	const FQuat4d Q = QIn.GetNormalized();
	const double X = Q.X, Y = Q.Y, Z = Q.Z, W = Q.W;
	const double XX = X * X, YY = Y * Y, ZZ = Z * Z;
	const double XY = X * Y, XZ = X * Z, YZ = Y * Z;
	const double WX = W * X, WY = W * Y, WZ = W * Z;
	OutM[0][0] = 1.0 - 2.0 * (YY + ZZ); OutM[0][1] = 2.0 * (XY - WZ);       OutM[0][2] = 2.0 * (XZ + WY);
	OutM[1][0] = 2.0 * (XY + WZ);       OutM[1][1] = 1.0 - 2.0 * (XX + ZZ); OutM[1][2] = 2.0 * (YZ - WX);
	OutM[2][0] = 2.0 * (XZ - WY);       OutM[2][1] = 2.0 * (YZ + WX);       OutM[2][2] = 1.0 - 2.0 * (XX + YY);
}

FQuat4d Mat3ToQuat(const double M[3][3])
{
	const double Tr = M[0][0] + M[1][1] + M[2][2];
	double X = 0, Y = 0, Z = 0, W = 1;
	if (Tr > 0.0)
	{
		const double S = FMath::Sqrt(Tr + 1.0) * 2.0;
		W = 0.25 * S;
		X = (M[2][1] - M[1][2]) / S;
		Y = (M[0][2] - M[2][0]) / S;
		Z = (M[1][0] - M[0][1]) / S;
	}
	else if (M[0][0] > M[1][1] && M[0][0] > M[2][2])
	{
		const double S = FMath::Sqrt(1.0 + M[0][0] - M[1][1] - M[2][2]) * 2.0;
		W = (M[2][1] - M[1][2]) / S;
		X = 0.25 * S;
		Y = (M[0][1] + M[1][0]) / S;
		Z = (M[0][2] + M[2][0]) / S;
	}
	else if (M[1][1] > M[2][2])
	{
		const double S = FMath::Sqrt(1.0 + M[1][1] - M[0][0] - M[2][2]) * 2.0;
		W = (M[0][2] - M[2][0]) / S;
		X = (M[0][1] + M[1][0]) / S;
		Y = 0.25 * S;
		Z = (M[1][2] + M[2][1]) / S;
	}
	else
	{
		const double S = FMath::Sqrt(1.0 + M[2][2] - M[0][0] - M[1][1]) * 2.0;
		W = (M[1][0] - M[0][1]) / S;
		X = (M[0][2] + M[2][0]) / S;
		Y = (M[1][2] + M[2][1]) / S;
		Z = 0.25 * S;
	}
	return FQuat4d(X, Y, Z, W).GetNormalized();
}

void GetBasisArray(bool bNegateZToY, double C[3][3], double& OutDet)
{
	C[0][0] = 1.0; C[0][1] = 0.0; C[0][2] = 0.0;
	C[1][0] = 0.0; C[1][1] = 0.0; C[1][2] = bNegateZToY ? -1.0 : 1.0;
	C[2][0] = 0.0; C[2][1] = 1.0; C[2][2] = 0.0;
	OutDet = bNegateZToY ? 1.0 : -1.0;
}
} // namespace

FVector3d FVFXForgeTransformOracle::PositionHoudiniToUECm(const FVector3d& PosH_Meters, bool bNegateZToY)
{
	double C[3][3];
	double Det = -1.0;
	GetBasisArray(bNegateZToY, C, Det);
	return MulMat3Vec(C, PosH_Meters) * 100.0;
}

FVector3d FVFXForgeTransformOracle::NormalHoudiniToUE(const FVector3d& NormH, bool bNegateZToY)
{
	double C[3][3];
	double Det = -1.0;
	GetBasisArray(bNegateZToY, C, Det);
	return MulMat3Vec(C, NormH).GetSafeNormal();
}

FQuat4d FVFXForgeTransformOracle::QuatHoudiniToUE(const FQuat4d& QuatH, bool bNegateZToY)
{
	double C[3][3], R[3][3], T[3][3], RUE[3][3];
	double Det = -1.0;
	GetBasisArray(bNegateZToY, C, Det);
	QuatToMat3(QuatH, R);
	for (int32 r = 0; r < 3; ++r)
	{
		for (int32 c = 0; c < 3; ++c)
		{
			T[r][c] = C[r][0] * R[0][c] + C[r][1] * R[1][c] + C[r][2] * R[2][c];
		}
	}
	for (int32 r = 0; r < 3; ++r)
	{
		for (int32 c = 0; c < 3; ++c)
		{
			// Multiply by C^T
			RUE[r][c] = T[r][0] * C[c][0] + T[r][1] * C[c][1] + T[r][2] * C[c][2];
		}
	}
	return Mat3ToQuat(RUE);
}

FVector3d FVFXForgeTransformOracle::AngularVelocityHoudiniToUERadS(const FVector3d& OmegaH, bool bNegateZToY)
{
	double C[3][3];
	double Det = -1.0;
	GetBasisArray(bNegateZToY, C, Det);
	return MulMat3Vec(C, OmegaH) * Det;
}

bool FVFXForgeTransformOracle::VerifyBasisConversionMath(
	double UnitScale,
	bool bSwapYZ,
	TSharedPtr<FJsonObject>& OutResult)
{
	// Reject wrong scale (e.g. double-converted 10000x or unscaled 1x) or missing Y/Z up-axis swap
	if (FMath::Abs(UnitScale - 100.0) > 1e-3 || !bSwapYZ)
	{
		OutResult = MakeTransformError(
			TEXT("COORDINATE_CONVERSION_MISMATCH"),
			FString::Printf(TEXT("Invalid Houdini->UE basis config (unit_scale=%.3f expected 100.0, swap_yz=%s expected true)."),
				UnitScale, bSwapYZ ? TEXT("true") : TEXT("false")));
		return false;
	}

	// Verify R_UE * (C * v) == C * (R_H * v) AND w_UE magnitude == ||w_H|| (zero 100x unit distortion!)
	const FQuat4d QH(FVector3d(0.0, 1.0, 0.0), FMath::DegreesToRadians(90.0));
	const FQuat4d QUE = QuatHoudiniToUE(QH, false);
	const FVector3d VH(1.0, 0.25, 0.5);
	const FVector3d LHS = PositionHoudiniToUECm(QH.RotateVector(VH), false);
	const FVector3d RHS = QUE.RotateVector(PositionHoudiniToUECm(VH, false));
	const double EquivErr = (LHS - RHS).Length();

	const FVector3d WH(0.0, 2.0 * UE_PI, 0.0);
	const FVector3d WUE = AngularVelocityHoudiniToUERadS(WH, false);
	const double WMagErr = FMath::Abs(WUE.Length() - WH.Length());

	const bool bOk = (EquivErr < 1e-4 && WMagErr < 1e-5);
	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bOk);
	if (!bOk)
	{
		Res->SetStringField(TEXT("error_code"), TEXT("COORDINATE_CONVERSION_MISMATCH"));
		Res->SetStringField(TEXT("error_message"), FString::Printf(TEXT("Basis equivariance err=%.6f, omega mag err=%.6f."), EquivErr, WMagErr));
	}
	Res->SetNumberField(TEXT("equivariance_error_cm"), EquivErr);
	Res->SetNumberField(TEXT("angular_velocity_mag_error"), WMagErr);
	OutResult = Res;
	return bOk;
}

bool FVFXForgeTransformOracle::VerifyAxisProbeMesh(
	UStaticMesh* Mesh,
	const FString& GroundTruthJsonPath,
	double PositionTolCm,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Mesh)
	{
		OutResult = MakeTransformError(TEXT("INVALID_STATIC_MESH"), TEXT("Axis probe UStaticMesh is null."));
		return false;
	}
	FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(Mesh);
	if (!Mesh->GetRenderData() || Mesh->GetRenderData()->LODResources.IsEmpty())
	{
		OutResult = MakeTransformError(TEXT("MESH_NO_RENDER_DATA"), TEXT("Axis probe UStaticMesh has no compiled LOD0 render data."));
		return false;
	}

	FString GtText;
	TSharedPtr<FJsonObject> GtObj;
	if (!FFileHelper::LoadFileToString(GtText, *GroundTruthJsonPath))
	{
		OutResult = MakeTransformError(TEXT("GROUND_TRUTH_NOT_FOUND"), FString::Printf(TEXT("Could not read ground truth JSON: %s"), *GroundTruthJsonPath));
		return false;
	}
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(GtText);
	if (!FJsonSerializer::Deserialize(Reader, GtObj) || !GtObj.IsValid())
	{
		OutResult = MakeTransformError(TEXT("GROUND_TRUTH_PARSE_FAILED"), TEXT("Failed to parse H00 ground truth JSON."));
		return false;
	}

	const TSharedPtr<FJsonObject>* LandmarksPtr = nullptr;
	if (!GtObj->TryGetObjectField(TEXT("landmarks_h_m"), LandmarksPtr) || !LandmarksPtr || !LandmarksPtr->IsValid())
	{
		OutResult = MakeTransformError(TEXT("GROUND_TRUTH_MISSING_LANDMARKS"), TEXT("landmarks_h_m missing in H00 ground truth."));
		return false;
	}
	auto ReadV3 = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector3d& Out) -> bool
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!Obj->TryGetArrayField(Key, A) || !A || A->Num() < 3) return false;
		Out = FVector3d((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		return true;
	};

	FVector3d BbMinH, BbMaxH, MarkerH;
	if (!ReadV3(*LandmarksPtr, TEXT("bbox_min_h_m"), BbMinH)
		|| !ReadV3(*LandmarksPtr, TEXT("bbox_max_h_m"), BbMaxH)
		|| !ReadV3(*LandmarksPtr, TEXT("offcenter_marker_h_m"), MarkerH))
	{
		OutResult = MakeTransformError(TEXT("GROUND_TRUTH_INVALID"), TEXT("Missing bbox/marker landmarks in H00 ground truth."));
		return false;
	}

	const FStaticMeshLODResources& LOD0 = Mesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosBuf = LOD0.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertBuf = LOD0.VertexBuffers.StaticMeshVertexBuffer;
	const uint32 NumVerts = PosBuf.GetNumVertices();
	if (NumVerts == 0)
	{
		OutResult = MakeTransformError(TEXT("EMPTY_MESH"), TEXT("Axis probe LOD0 has 0 vertices."));
		return false;
	}

	FVector3d ActMin(1e18, 1e18, 1e18);
	FVector3d ActMax(-1e18, -1e18, -1e18);
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector3f P = PosBuf.VertexPosition(i);
		ActMin.X = FMath::Min(ActMin.X, static_cast<double>(P.X));
		ActMin.Y = FMath::Min(ActMin.Y, static_cast<double>(P.Y));
		ActMin.Z = FMath::Min(ActMin.Z, static_cast<double>(P.Z));
		ActMax.X = FMath::Max(ActMax.X, static_cast<double>(P.X));
		ActMax.Y = FMath::Max(ActMax.Y, static_cast<double>(P.Y));
		ActMax.Z = FMath::Max(ActMax.Z, static_cast<double>(P.Z));
	}

	// Check BOTH standard Houdini->UE FBX Y-sign conventions (+Z_h->+Y_ue vs +Z_h->-Y_ue) explicitly and report which exact sign matched!
	auto EvalConvention = [&](bool bNegateZToY, double& OutExtentErr, double& OutMarkerErr)
	{
		const FVector3d ExpA = PositionHoudiniToUECm(BbMinH, bNegateZToY);
		const FVector3d ExpB = PositionHoudiniToUECm(BbMaxH, bNegateZToY);
		const FVector3d ExpMin(FMath::Min(ExpA.X, ExpB.X), FMath::Min(ExpA.Y, ExpB.Y), FMath::Min(ExpA.Z, ExpB.Z));
		const FVector3d ExpMax(FMath::Max(ExpA.X, ExpB.X), FMath::Max(ExpA.Y, ExpB.Y), FMath::Max(ExpA.Z, ExpB.Z));
		OutExtentErr = FMath::Max((ActMin - ExpMin).GetAbsMax(), (ActMax - ExpMax).GetAbsMax());

		// Locate vertices belonging to the off-center yellow marker cube (center = MarkerUE, half-size = 7 cm)
		const FVector3d MarkerUE = PositionHoudiniToUECm(MarkerH, bNegateZToY);
		FVector3d MarkerSum(0.0, 0.0, 0.0);
		int32 MarkerCnt = 0;
		for (uint32 i = 0; i < NumVerts; ++i)
		{
			const FVector3f Pf = PosBuf.VertexPosition(i);
			const FVector3d P(Pf.X, Pf.Y, Pf.Z);
			if (FMath::Abs(P.X - MarkerUE.X) <= 8.5 && FMath::Abs(P.Y - MarkerUE.Y) <= 8.5 && FMath::Abs(P.Z - MarkerUE.Z) <= 8.5)
			{
				MarkerSum += P;
				MarkerCnt++;
			}
		}
		OutMarkerErr = (MarkerCnt >= 8) ? ((MarkerSum / static_cast<double>(MarkerCnt)) - MarkerUE).Length() : 9999.0;
	};

	double ExtErrPos = 9999.0, MarkErrPos = 9999.0;
	double ExtErrNeg = 9999.0, MarkErrNeg = 9999.0;
	EvalConvention(false, ExtErrPos, MarkErrPos);
	EvalConvention(true, ExtErrNeg, MarkErrNeg);

	const bool bMatchedNegZ = (ExtErrNeg + MarkErrNeg < ExtErrPos + MarkErrPos);
	const double BestExtErr = bMatchedNegZ ? ExtErrNeg : ExtErrPos;
	const double BestMarkerErr = bMatchedNegZ ? MarkErrNeg : MarkErrPos;

	// Verify outward triangle normal winding parity on LOD0
	const FIndexArrayView Indices = LOD0.IndexBuffer.GetArrayView();
	int32 ConsistentTris = 0;
	int32 TotalTris = Indices.Num() / 3;
	for (int32 t = 0; t < TotalTris; ++t)
	{
		const uint32 I0 = Indices[t * 3 + 0];
		const uint32 I1 = Indices[t * 3 + 1];
		const uint32 I2 = Indices[t * 3 + 2];
		const FVector3d P0(PosBuf.VertexPosition(I0));
		const FVector3d P1(PosBuf.VertexPosition(I1));
		const FVector3d P2(PosBuf.VertexPosition(I2));
		// In UE LH coords, (P2-P0) x (P1-P0) or (P1-P0) x (P2-P0) aligns with imported TangentZ
		const FVector3d GeoN = FVector3d::CrossProduct(P2 - P0, P1 - P0).GetSafeNormal();
		const FVector3f VtxNf = VertBuf.VertexTangentZ(I0);
		const FVector3d VtxN(VtxNf.X, VtxNf.Y, VtxNf.Z);
		if (FVector3d::DotProduct(GeoN, VtxN) > 0.5)
		{
			ConsistentTris++;
		}
	}
	const double WindingConsistency = TotalTris > 0 ? static_cast<double>(ConsistentTris) / static_cast<double>(TotalTris) : 0.0;

	const bool bPassed = (BestExtErr <= PositionTolCm) && (BestMarkerErr <= PositionTolCm) && (WindingConsistency >= 0.95);

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bPassed);
	if (!bPassed)
	{
		Res->SetStringField(TEXT("error_code"), TEXT("COORDINATE_CONVERSION_MISMATCH"));
		Res->SetStringField(TEXT("error_message"), FString::Printf(
			TEXT("H00 AxisProbe mismatch: bbox_err=%.3f cm, marker_err=%.3f cm (tol=%.2f cm), winding=%.3f."),
			BestExtErr, BestMarkerErr, PositionTolCm, WindingConsistency));
	}
	Res->SetStringField(TEXT("matched_fbx_convention"), bMatchedNegZ ? TEXT("ue_fbx_negz_to_y") : TEXT("ue_swap_yz_direct"));
	Res->SetNumberField(TEXT("bbox_max_error_cm"), BestExtErr);
	Res->SetNumberField(TEXT("offcenter_marker_error_cm"), BestMarkerErr);
	Res->SetNumberField(TEXT("winding_consistency"), WindingConsistency);
	Res->SetNumberField(TEXT("actual_extent_x_cm"), ActMax.X - ActMin.X);
	Res->SetNumberField(TEXT("actual_extent_y_cm"), ActMax.Y - ActMin.Y);
	Res->SetNumberField(TEXT("actual_extent_z_cm"), ActMax.Z - ActMin.Z);
	OutResult = Res;
	return bPassed;
}
