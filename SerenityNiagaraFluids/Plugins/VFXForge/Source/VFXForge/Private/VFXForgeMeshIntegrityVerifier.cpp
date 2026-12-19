#include "VFXForgeMeshIntegrityVerifier.h"

#include "Engine/StaticMesh.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif
#include "StaticMeshResources.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"

namespace
{
TSharedRef<FJsonObject> MakeMeshErr(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}
} // namespace

void FVFXForgeMeshIntegrityVerifier::ForceStaticMeshCompiled(UStaticMesh* Mesh)
{
	if (!Mesh) return;
#if WITH_EDITOR
	UStaticMesh* Ptr = Mesh;
	FStaticMeshCompilingManager::Get().FinishCompilation(MakeArrayView(&Ptr, 1));
#endif
}

bool FVFXForgeMeshIntegrityVerifier::VerifyEmbeddedVATBoundsImmutable(
	UStaticMesh* Mesh,
	const FVector& ExpectedOriginCm,
	const FVector& ExpectedExtentCm,
	double TolCm,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Mesh)
	{
		OutResult = MakeMeshErr(TEXT("INVALID_STATIC_MESH"), TEXT("StaticMesh pointer is null."));
		return false;
	}
	ForceStaticMeshCompiled(Mesh);
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	const FVector PosExt = Mesh->GetPositiveBoundsExtension();
	const FVector NegExt = Mesh->GetNegativeBoundsExtension();

	const double OriginErr = (Bounds.Origin - ExpectedOriginCm).Length();
	const double ExtentErr = (Bounds.BoxExtent - ExpectedExtentCm).Length();
	const bool bHasBoundsExtTamper = (!PosExt.IsNearlyZero(1e-3) || !NegExt.IsNearlyZero(1e-3));
	const bool bOk = (OriginErr <= TolCm && ExtentErr <= TolCm && !bHasBoundsExtTamper);

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bOk);
	if (!bOk)
	{
		Res->SetStringField(TEXT("error_code"), TEXT("VAT_EMBEDDED_METADATA_CORRUPTED"));
		Res->SetStringField(TEXT("error_message"), FString::Printf(
			TEXT("SideFX embedded VAT bounds mutated! origin_err=%.4f cm, extent_err=%.4f cm, pos_ext=(%.2f,%.2f,%.2f), neg_ext=(%.2f,%.2f,%.2f)."),
			OriginErr, ExtentErr, PosExt.X, PosExt.Y, PosExt.Z, NegExt.X, NegExt.Y, NegExt.Z));
	}
	Res->SetNumberField(TEXT("origin_error_cm"), OriginErr);
	Res->SetNumberField(TEXT("extent_error_cm"), ExtentErr);
	OutResult = Res;
	return bOk;
}

bool FVFXForgeMeshIntegrityVerifier::VerifyStaticMeshIntegrity(
	UStaticMesh* Mesh,
	const FVFXGeometryMeshIR& Spec,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Mesh)
	{
		OutResult = MakeMeshErr(TEXT("INVALID_STATIC_MESH"), TEXT("StaticMesh pointer is null."));
		return false;
	}
	ForceStaticMeshCompiled(Mesh);

	// 1. Nanite render path guard (VAT WPO requires Nanite OFF)
	if (!Spec.bNanite && Mesh->IsNaniteEnabled())
	{
		OutResult = MakeMeshErr(
			TEXT("VAT_UNSUPPORTED_RENDER_PATH"),
			FString::Printf(TEXT("Mesh '%s' has NaniteSettings.bEnabled=true, which is unsupported for '%s'."), *Mesh->GetName(), *Spec.Role));
		return false;
	}

	// 2. Lightmap UV generation guard (must never overwrite VAT lookup channels!)
	if (Mesh->GetNumSourceModels() > 0)
	{
		const FStaticMeshSourceModel& SM0 = Mesh->GetSourceModel(0);
		if (!Spec.bGenerateLightmapUVs && SM0.BuildSettings.bGenerateLightmapUVs)
		{
			OutResult = MakeMeshErr(
				TEXT("VAT_LOOKUP_ATTRIBUTE_CORRUPTED"),
				FString::Printf(TEXT("Mesh '%s' has BuildSettings.bGenerateLightmapUVs=true, corrupting VAT lookup UV channels."), *Mesh->GetName()));
			return false;
		}
	}

	if (!Mesh->GetRenderData() || Mesh->GetRenderData()->LODResources.IsEmpty())
	{
		OutResult = MakeMeshErr(TEXT("MESH_NO_RENDER_DATA"), TEXT("StaticMesh has no compiled LOD0 render resources."));
		return false;
	}

	const FStaticMeshLODResources& LOD0 = Mesh->GetRenderData()->LODResources[0];
	const FPositionVertexBuffer& PosBuf = LOD0.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertBuf = LOD0.VertexBuffers.StaticMeshVertexBuffer;
	const uint32 NumVerts = PosBuf.GetNumVertices();
	const int32 NumTris = LOD0.GetNumTriangles();
	const int32 NumUVs = static_cast<int32>(VertBuf.GetNumTexCoords());
	const int32 NumMaterials = Mesh->GetStaticMaterials().Num();
	const bool bActualFullPrecUVs = VertBuf.GetUseFullPrecisionUVs();

	// 3. Full precision UV check (16-bit half-float UVs corrupt >2048-texel VAT lookup & Maximum pivot UV2/UV3!)
	if (Spec.bFullPrecisionUVs && !bActualFullPrecUVs)
	{
		OutResult = MakeMeshErr(
			TEXT("VAT_UV_ADDRESS_PRECISION_LOSS"),
			FString::Printf(TEXT("Mesh '%s' requires bUseFullPrecisionUVs=true for exact VAT UV addressing, got false (FP16)."), *Mesh->GetName()));
		return false;
	}

	if (NumUVs < Spec.MinUVChannels)
	{
		OutResult = MakeMeshErr(
			TEXT("VAT_LOOKUP_ATTRIBUTE_CORRUPTED"),
			FString::Printf(TEXT("Mesh '%s' has %d UV channels < required %d."), *Mesh->GetName(), NumUVs, Spec.MinUVChannels));
		return false;
	}

	if (Spec.ExpectedTriangles > 0 && NumTris < Spec.ExpectedTriangles)
	{
		OutResult = MakeMeshErr(
			TEXT("MESH_TRIANGLE_COUNT_MISMATCH"),
			FString::Printf(TEXT("Mesh '%s' has %d triangles < expected %d."), *Mesh->GetName(), NumTris, Spec.ExpectedTriangles));
		return false;
	}

	if (Spec.ExpectedMaterialSlots > 0 && NumMaterials < Spec.ExpectedMaterialSlots)
	{
		OutResult = MakeMeshErr(
			TEXT("MESH_MATERIAL_SLOT_MISMATCH"),
			FString::Printf(TEXT("Mesh '%s' has %d material slots < expected %d."), *Mesh->GetName(), NumMaterials, Spec.ExpectedMaterialSlots));
		return false;
	}

	// 4. Finite vertex & tangent audit + local centroid check
	int32 NonFiniteCount = 0;
	int32 DegenerateNormalCount = 0;
	FVector3d CentroidSum(0.0, 0.0, 0.0);
	FVector3d BbMin(1e18, 1e18, 1e18), BbMax(-1e18, -1e18, -1e18);
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector3f P = PosBuf.VertexPosition(i);
		const FVector3f N = VertBuf.VertexTangentZ(i);
		if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y) || !FMath::IsFinite(P.Z)
			|| !FMath::IsFinite(N.X) || !FMath::IsFinite(N.Y) || !FMath::IsFinite(N.Z))
		{
			NonFiniteCount++;
			continue;
		}
		if (N.SizeSquared() < 0.25f)
		{
			DegenerateNormalCount++;
		}
		CentroidSum += FVector3d(P.X, P.Y, P.Z);
		BbMin.X = FMath::Min(BbMin.X, static_cast<double>(P.X));
		BbMin.Y = FMath::Min(BbMin.Y, static_cast<double>(P.Y));
		BbMin.Z = FMath::Min(BbMin.Z, static_cast<double>(P.Z));
		BbMax.X = FMath::Max(BbMax.X, static_cast<double>(P.X));
		BbMax.Y = FMath::Max(BbMax.Y, static_cast<double>(P.Y));
		BbMax.Z = FMath::Max(BbMax.Z, static_cast<double>(P.Z));
	}

	if (NonFiniteCount > 0 || NumVerts == 0)
	{
		OutResult = MakeMeshErr(TEXT("MESH_NON_FINITE_VERTICES"), FString::Printf(TEXT("Mesh '%s' has %d non-finite vertices."), *Mesh->GetName(), NonFiniteCount));
		return false;
	}

	const FVector3d MeanCentroid = CentroidSum / static_cast<double>(NumVerts);
	const FVector3d BBoxCenter = 0.5 * (BbMin + BbMax);
	const double LocalPivotOffsetCm = FMath::Min(MeanCentroid.Length(), BBoxCenter.Length());
	if (Spec.bPivotCenteredLocal && LocalPivotOffsetCm > 2.5)
	{
		OutResult = MakeMeshErr(
			TEXT("DEBRIS_PIVOT_NOT_CENTERED"),
			FString::Printf(TEXT("Mesh '%s' local centroid offset %.3f cm > 2.5 cm (unbaked world-origin pivot!)."), *Mesh->GetName(), LocalPivotOffsetCm));
		return false;
	}

	// 5. Embedded VAT bounds immutability check (when sidefx_embedded baseline was recorded in package metadata)
	if (Spec.BoundsEncoding.Equals(TEXT("sidefx_embedded"), ESearchCase::IgnoreCase))
	{
		if (UPackage* Pkg = Mesh->GetOutermost())
		{
			const FString OriginStr = Pkg->GetMetaData().GetValue(Mesh, TEXT("VFXForge.EmbeddedBoundsOrigin"));
			const FString ExtentStr = Pkg->GetMetaData().GetValue(Mesh, TEXT("VFXForge.EmbeddedBoundsExtent"));
			FVector RecordedOrigin, RecordedExtent;
			if (!OriginStr.IsEmpty() && !ExtentStr.IsEmpty()
				&& RecordedOrigin.InitFromString(OriginStr) && RecordedExtent.InitFromString(ExtentStr))
			{
				TSharedPtr<FJsonObject> BndRes;
				if (!VerifyEmbeddedVATBoundsImmutable(Mesh, RecordedOrigin, RecordedExtent, 1e-2, BndRes))
				{
					OutResult = BndRes;
					return false;
				}
			}
		}
	}

	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), true);
	Res->SetStringField(TEXT("mesh_path"), Mesh->GetPathName());
	Res->SetNumberField(TEXT("vertex_count"), static_cast<double>(NumVerts));
	Res->SetNumberField(TEXT("triangle_count"), static_cast<double>(NumTris));
	Res->SetNumberField(TEXT("uv_channels"), static_cast<double>(NumUVs));
	Res->SetNumberField(TEXT("material_slots"), static_cast<double>(NumMaterials));
	Res->SetBoolField(TEXT("full_precision_uvs"), bActualFullPrecUVs);
	Res->SetBoolField(TEXT("nanite_enabled"), Mesh->IsNaniteEnabled());
	Res->SetNumberField(TEXT("local_pivot_offset_cm"), LocalPivotOffsetCm);
	Res->SetNumberField(TEXT("degenerate_normals"), static_cast<double>(DegenerateNormalCount));
	Res->SetStringField(TEXT("bounds_origin_cm"), Bounds.Origin.ToString());
	Res->SetStringField(TEXT("bounds_extent_cm"), Bounds.BoxExtent.ToString());
	OutResult = Res;
	return true;
}
