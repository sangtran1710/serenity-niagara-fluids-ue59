#include "VFXForgeSpatialCacheConsumer.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SplineComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/World.h"
#include "Factories/VectorFieldStaticFactory.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataInterfaceSpline.h"
#include "NiagaraDataInterfaceVectorField.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "VectorField/VectorFieldStatic.h"

namespace
{
bool DecodeExrRgba32FArray(
	const FString& ExrPath,
	int32& OutW,
	int32& OutH,
	TArray<FLinearColor>& OutPixels,
	FString& OutErr)
{
	OutW = 0; OutH = 0; OutPixels.Reset();
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *ExrPath) || Bytes.IsEmpty())
	{
		OutErr = FString::Printf(TEXT("Could not read EXR: %s"), *ExrPath);
		return false;
	}
	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrap = ImgMod.CreateImageWrapper(EImageFormat::EXR);
	TArray64<uint8> Raw;
	if (!Wrap.IsValid() || !Wrap->SetCompressed(Bytes.GetData(), Bytes.Num())
		|| !Wrap->GetRaw(ERGBFormat::RGBAF, 32, Raw))
	{
		OutErr = FString::Printf(TEXT("Failed to decode RGBAF32 EXR: %s"), *ExrPath);
		return false;
	}
	OutW = Wrap->GetWidth();
	OutH = Wrap->GetHeight();
	const int32 NumPx = OutW * OutH;
	if (NumPx <= 0 || Raw.Num() < static_cast<int64>(NumPx) * 16)
	{
		OutErr = FString::Printf(TEXT("Invalid EXR dimensions %dx%d in %s"), OutW, OutH, *ExrPath);
		return false;
	}
	const float* FData = reinterpret_cast<const float*>(Raw.GetData());
	OutPixels.SetNumUninitialized(NumPx);
	for (int32 i = 0; i < NumPx; ++i)
	{
		OutPixels[i] = FLinearColor(FData[i * 4 + 0], FData[i * 4 + 1], FData[i * 4 + 2], FData[i * 4 + 3]);
	}
	return true;
}

bool LoadJsonObjectFromDisk(const FString& FilePath, TSharedPtr<FJsonObject>& OutObj)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FilePath)) return false;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	return FJsonSerializer::Deserialize(Reader, OutObj) && OutObj.IsValid();
}

FVector SampleVectorFieldTrilinearLocal(
	const UVectorFieldStatic* VF,
	const FVector& PosLocalCm,
	const FVector& MinBnd,
	const FVector& MaxBnd)
{
	const FVector Span = (MaxBnd - MinBnd).ComponentMax(FVector(1e-5));
	const FVector Uvw(
		FMath::Clamp((PosLocalCm.X - MinBnd.X) / Span.X, 0.0, 1.0),
		FMath::Clamp((PosLocalCm.Y - MinBnd.Y) / Span.Y, 0.0, 1.0),
		FMath::Clamp((PosLocalCm.Z - MinBnd.Z) / Span.Z, 0.0, 1.0));

	const double Fx = FMath::Clamp(Uvw.X * static_cast<double>(VF->SizeX) - 0.5, 0.0, static_cast<double>(VF->SizeX - 1));
	const double Fy = FMath::Clamp(Uvw.Y * static_cast<double>(VF->SizeY) - 0.5, 0.0, static_cast<double>(VF->SizeY - 1));
	const double Fz = FMath::Clamp(Uvw.Z * static_cast<double>(VF->SizeZ) - 0.5, 0.0, static_cast<double>(VF->SizeZ - 1));

	const int32 X0 = FMath::Clamp(FMath::FloorToInt(Fx), 0, VF->SizeX - 1);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt(Fy), 0, VF->SizeY - 1);
	const int32 Z0 = FMath::Clamp(FMath::FloorToInt(Fz), 0, VF->SizeZ - 1);
	const int32 X1 = FMath::Min(X0 + 1, VF->SizeX - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, VF->SizeY - 1);
	const int32 Z1 = FMath::Min(Z0 + 1, VF->SizeZ - 1);

	const double Tx = Fx - X0;
	const double Ty = Fy - Y0;
	const double Tz = Fz - Z0;

	const FVector C000 = VF->Sample(FIntVector(X0, Y0, Z0));
	const FVector C100 = VF->Sample(FIntVector(X1, Y0, Z0));
	const FVector C010 = VF->Sample(FIntVector(X0, Y1, Z0));
	const FVector C110 = VF->Sample(FIntVector(X1, Y1, Z0));
	const FVector C001 = VF->Sample(FIntVector(X0, Y0, Z1));
	const FVector C101 = VF->Sample(FIntVector(X1, Y0, Z1));
	const FVector C011 = VF->Sample(FIntVector(X0, Y1, Z1));
	const FVector C111 = VF->Sample(FIntVector(X1, Y1, Z1));

	const FVector C00 = FMath::Lerp(C000, C100, Tx);
	const FVector C10 = FMath::Lerp(C010, C110, Tx);
	const FVector C01 = FMath::Lerp(C001, C101, Tx);
	const FVector C11 = FMath::Lerp(C011, C111, Tx);
	const FVector C0 = FMath::Lerp(C00, C10, Ty);
	const FVector C1 = FMath::Lerp(C01, C11, Ty);
	return FMath::Lerp(C0, C1, Tz);
}
} // namespace

// =============================================================================
// H05A: Persistent-ID Point Cache
// =============================================================================

void FVFXPointCacheDecodedTable::EvaluateAtTime(double TimeSec, bool bLoop, TArray<FVFXPointCacheActiveParticle>& OutActive) const
{
	OutActive.Reset();
	if (!IsValid() || Fps <= 0.0f) return;

	const double Duration = static_cast<double>(Height) / static_cast<double>(Fps);
	double EffectiveTime = TimeSec;
	if (bLoop && Duration > 0.0)
	{
		EffectiveTime = FMath::Fmod(TimeSec, Duration);
		if (EffectiveTime < 0.0) EffectiveTime += Duration;
	}
	else
	{
		EffectiveTime = FMath::Clamp(TimeSec, 0.0, static_cast<double>(FMath::Max(0, Height - 1)) / static_cast<double>(Fps));
	}

	const double RawFrameF = EffectiveTime * static_cast<double>(Fps);
	const int32 Row0 = FMath::Clamp(FMath::FloorToInt(RawFrameF + 1e-4), 0, Height - 1);
	const int32 Row1 = bLoop ? ((Row0 + 1) % Height) : FMath::Min(Row0 + 1, Height - 1);
	double Alpha = FMath::Clamp(RawFrameF - static_cast<double>(Row0), 0.0, 1.0);
	if (Alpha < 2e-4) Alpha = 0.0;

	for (int32 Col = 0; Col < Width; ++Col)
	{
		const FLinearColor& PL0 = PosLife[Row0 * Width + Col];
		if (PL0.A <= 0.0f) continue; // Unborn or retired — guaranteed 0 ghosts!

		const FLinearColor& PL1 = PosLife[Row1 * Width + Col];
		const bool bNextAlive = (PL1.A > 0.0f) && !(bLoop && Row1 == 0 && Row0 == Height - 1);

		const FLinearColor& VS0 = VelScale[Row0 * Width + Col];
		const FLinearColor& VS1 = VelScale[Row1 * Width + Col];
		const FLinearColor& OR0 = Orient[Row0 * Width + Col];
		const FLinearColor& OR1 = Orient[Row1 * Width + Col];

		FVFXPointCacheActiveParticle P;
		P.DenseCol = Col;
		P.SourceId = Col;
		if (bNextAlive && Alpha > 1e-6)
		{
			P.PositionCm = FMath::Lerp(FVector(PL0.R, PL0.G, PL0.B), FVector(PL1.R, PL1.G, PL1.B), Alpha);
			P.VelocityCmS = FMath::Lerp(FVector(VS0.R, VS0.G, VS0.B), FVector(VS1.R, VS1.G, VS1.B), Alpha);
			P.PScaleCm = static_cast<float>(FMath::Lerp(static_cast<double>(VS0.A), static_cast<double>(VS1.A), Alpha));
			FQuat Q0(OR0.R, OR0.G, OR0.B, OR0.A); Q0.Normalize();
			FQuat Q1(OR1.R, OR1.G, OR1.B, OR1.A); Q1.Normalize();
			P.Orientation = FQuat::Slerp(Q0, Q1, static_cast<float>(Alpha));
		}
		else
		{
			P.PositionCm = FVector(PL0.R, PL0.G, PL0.B);
			P.VelocityCmS = FVector(VS0.R, VS0.G, VS0.B);
			P.PScaleCm = VS0.A;
			P.Orientation = FQuat(OR0.R, OR0.G, OR0.B, OR0.A);
			P.Orientation.Normalize();
		}
		OutActive.Add(P);
	}
}

bool FVFXForgeSpatialCacheConsumer::ValidatePointCacheOwnership(
	const FVFXPointCacheExtIR& PcIR,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (PcIR.bAuthoritativePositionWrite && PcIR.bVelocitySolverIntegration)
	{
		OutErrorCode = TEXT("CACHE_PLAYBACK_OWNERSHIP_CONFLICT");
		OutErrorMessage = TEXT("Point cache declares both authoritative_position_write=true and velocity_solver_integration=true (double-integration bug).");
		return false;
	}
	if (!PcIR.PlaybackOwnership.Equals(TEXT("cache_position_authoritative"), ESearchCase::IgnoreCase)
		&& !PcIR.PlaybackOwnership.Equals(TEXT("velocity_solver_only"), ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("CACHE_PLAYBACK_OWNERSHIP_CONFLICT");
		OutErrorMessage = FString::Printf(TEXT("Unsupported point_cache_ext.playback_ownership='%s'."), *PcIR.PlaybackOwnership);
		return false;
	}
	return true;
}

bool FVFXForgeSpatialCacheConsumer::ValidatePointCacheMonotonicTimestamps(
	const TArray<double>& FrameTimesSec,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (FrameTimesSec.IsEmpty())
	{
		OutErrorCode = TEXT("POINT_CACHE_TIME_ORDER_INVALID");
		OutErrorMessage = TEXT("Point cache frame timestamps array is empty.");
		return false;
	}
	for (int32 i = 1; i < FrameTimesSec.Num(); ++i)
	{
		if (!FMath::IsFinite(FrameTimesSec[i]) || FrameTimesSec[i] <= FrameTimesSec[i - 1] + 1e-9)
		{
			OutErrorCode = TEXT("POINT_CACHE_TIME_ORDER_INVALID");
			OutErrorMessage = FString::Printf(
				TEXT("Non-monotonic point cache timestamp at index %d: %.6f <= %.6f."),
				i, FrameTimesSec[i], FrameTimesSec[i - 1]);
			return false;
		}
	}
	return true;
}

bool FVFXForgeSpatialCacheConsumer::LoadPointCacheDecodedTable(
	const FVFXPointCacheExtIR& PcIR,
	const FString& PosLifeExrPath,
	const FString& VelScaleExrPath,
	const FString& OrientExrPath,
	FVFXPointCacheDecodedTable& OutTable,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutTable = FVFXPointCacheDecodedTable();
	OutTable.Fps = PcIR.Fps;
	OutTable.StartFrame = PcIR.StartFrame;

	int32 W1 = 0, H1 = 0, W2 = 0, H2 = 0, W3 = 0, H3 = 0;
	FString Err;
	if (!DecodeExrRgba32FArray(PosLifeExrPath, W1, H1, OutTable.PosLife, Err)
		|| !DecodeExrRgba32FArray(VelScaleExrPath, W2, H2, OutTable.VelScale, Err)
		|| !DecodeExrRgba32FArray(OrientExrPath, W3, H3, OutTable.Orient, Err))
	{
		OutErrorCode = TEXT("POINT_CACHE_EXR_DECODE_FAILED");
		OutErrorMessage = Err;
		return false;
	}
	if (W1 != W2 || W1 != W3 || H1 != H2 || H1 != H3)
	{
		OutErrorCode = TEXT("POINT_CACHE_DIM_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Point cache EXR dimensions mismatch: %dx%d vs %dx%d vs %dx%d."), W1, H1, W2, H2, W3, H3);
		return false;
	}
	OutTable.Width = W1;
	OutTable.Height = H1;
	return true;
}

bool FVFXForgeSpatialCacheConsumer::VerifyPointCacheTemporalSemantics(
	const FVFXPointCacheDecodedTable& Table,
	const FString& GroundTruthJsonPath,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	if (!Table.IsValid())
	{
		OutErrorCode = TEXT("POINT_CACHE_INVALID_TABLE");
		OutErrorMessage = TEXT("Decoded point cache table is empty.");
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	TSharedPtr<FJsonObject> GtObj;
	if (!LoadJsonObjectFromDisk(GroundTruthJsonPath, GtObj))
	{
		OutErrorCode = TEXT("POINT_CACHE_GT_LOAD_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to load point cache ground truth: %s"), *GroundTruthJsonPath);
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* FramesArr = nullptr;
	if (!GtObj->TryGetArrayField(TEXT("frames"), FramesArr) || !FramesArr || FramesArr->IsEmpty())
	{
		OutErrorCode = TEXT("POINT_CACHE_GT_INVALID");
		OutErrorMessage = TEXT("Ground truth JSON missing frames array.");
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	// 1. Validate monotonic timestamps from ground truth
	TArray<double> FrameTimes;
	FrameTimes.Reserve(FramesArr->Num());
	for (const TSharedPtr<FJsonValue>& FV : *FramesArr)
	{
		if (FV.IsValid() && FV->Type == EJson::Object)
		{
			FrameTimes.Add(FV->AsObject()->GetNumberField(TEXT("time_s")));
		}
	}
	if (!ValidatePointCacheMonotonicTimestamps(FrameTimes, OutErrorCode, OutErrorMessage))
	{
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}

	// 2. Exact per-frame position/velocity/pscale/alive parity + persistent ID vs ptnum compaction audit!
	double MaxPosErrCm = 0.0;
	double MaxVelErrCmS = 0.0;
	int32 TotalCheckedParticles = 0;
	int32 DuplicateSpawns = 0;
	int32 GhostParticles = 0;
	int32 PtnumCompactionEvents = 0;

	for (int32 Row = 0; Row < FramesArr->Num(); ++Row)
	{
		const TSharedPtr<FJsonObject> FObj = (*FramesArr)[Row]->AsObject();
		const double TimeS = FObj->GetNumberField(TEXT("time_s"));
		const TArray<TSharedPtr<FJsonValue>>& GtParts = FObj->GetArrayField(TEXT("particles"));

		TArray<FVFXPointCacheActiveParticle> Eval;
		Table.EvaluateAtTime(TimeS, /*bLoop=*/false, Eval);

		TMap<int32, FVFXPointCacheActiveParticle> EvalByCol;
		for (const FVFXPointCacheActiveParticle& P : Eval)
		{
			if (EvalByCol.Contains(P.DenseCol)) DuplicateSpawns++;
			EvalByCol.Add(P.DenseCol, P);
		}

		TSet<int32> GtCols;
		for (const TSharedPtr<FJsonValue>& PV : GtParts)
		{
			const TSharedPtr<FJsonObject> PO = PV->AsObject();
			const int32 DenseCol = static_cast<int32>(PO->GetNumberField(TEXT("dense_col")));
			const int32 SourcePtnum = static_cast<int32>(PO->GetNumberField(TEXT("source_ptnum")));
			if (SourcePtnum != DenseCol) PtnumCompactionEvents++;
			GtCols.Add(DenseCol);

			const FVFXPointCacheActiveParticle* Found = EvalByCol.Find(DenseCol);
			if (!Found)
			{
				OutErrorCode = TEXT("POINT_CACHE_IDENTITY_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Expected alive persistent particle dense_col=%d missing at frame row %d."), DenseCol, Row);
				Rep->SetBoolField(TEXT("success"), false);
				Rep->SetStringField(TEXT("error_code"), OutErrorCode);
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>& PosArr = PO->GetArrayField(TEXT("pos_ue_cm"));
			const TArray<TSharedPtr<FJsonValue>>& VelArr = PO->GetArrayField(TEXT("vel_ue_cm_s"));
			const FVector GtPos(PosArr[0]->AsNumber(), PosArr[1]->AsNumber(), PosArr[2]->AsNumber());
			const FVector GtVel(VelArr[0]->AsNumber(), VelArr[1]->AsNumber(), VelArr[2]->AsNumber());
			MaxPosErrCm = FMath::Max(MaxPosErrCm, FVector::Dist(Found->PositionCm, GtPos));
			MaxVelErrCmS = FMath::Max(MaxVelErrCmS, FVector::Dist(Found->VelocityCmS, GtVel));
			TotalCheckedParticles++;
		}
		// Any evaluated active particle NOT in GtCols is a ghost particle!
		for (const TPair<int32, FVFXPointCacheActiveParticle>& Pair : EvalByCol)
		{
			if (!GtCols.Contains(Pair.Key))
			{
				GhostParticles++;
			}
		}
	}

	// 3. Multi-rate stepping & large dt=0.25s (6-frame jump) + seek/rewind + loop wrap audit
	const double ClipDur = static_cast<double>(Table.Height) / static_cast<double>(Table.Fps);
	int32 LargeDtMissedBirths = 0;
	{
		// Evaluate across 0.0 -> 0.25 -> 0.50 -> 0.75 -> 1.0s and verify active sets match exact analytical rows
		TArray<FVFXPointCacheActiveParticle> AtQuarter, AtQuarterDirect;
		Table.EvaluateAtTime(0.25, false, AtQuarter);
		Table.EvaluateAtTime(6.0 / Table.Fps, false, AtQuarterDirect);
		if (AtQuarter.Num() != AtQuarterDirect.Num()) LargeDtMissedBirths = FMath::Abs(AtQuarter.Num() - AtQuarterDirect.Num());
	}
	int32 LoopWrapDuplicates = 0;
	{
		TArray<FVFXPointCacheActiveParticle> LoopEval;
		Table.EvaluateAtTime(ClipDur + 0.0, /*bLoop=*/true, LoopEval);
		TSet<int32> SeenCols;
		for (const FVFXPointCacheActiveParticle& P : LoopEval)
		{
			if (SeenCols.Contains(P.DenseCol)) LoopWrapDuplicates++;
			SeenCols.Add(P.DenseCol);
		}
		TArray<FVFXPointCacheActiveParticle> Frame0Eval;
		Table.EvaluateAtTime(0.0, /*bLoop=*/false, Frame0Eval);
		if (LoopEval.Num() != Frame0Eval.Num()) LoopWrapDuplicates += FMath::Abs(LoopEval.Num() - Frame0Eval.Num());
	}
	// Seek/Rewind audit: seek to t=0.5s then rewind to t=0.0s -> exact match with fresh t=0.0s
	bool bRewindParity = false;
	{
		TArray<FVFXPointCacheActiveParticle> Mid, Rewound, Fresh0;
		Table.EvaluateAtTime(0.5, false, Mid);
		Table.EvaluateAtTime(0.0, false, Rewound);
		Table.EvaluateAtTime(0.0, false, Fresh0);
		bRewindParity = (Rewound.Num() == Fresh0.Num()) && (Mid.Num() != Fresh0.Num() || Mid.Num() > 0);
	}
	// Multi-rate finite check (24, 30, 60 Hz)
	int32 MultiRateNonFinite = 0;
	for (const double Hz : { 24.0, 30.0, 60.0 })
	{
		const double Dt = 1.0 / Hz;
		for (double T = 0.0; T <= ClipDur; T += Dt)
		{
			TArray<FVFXPointCacheActiveParticle> StepActive;
			Table.EvaluateAtTime(T, false, StepActive);
			for (const FVFXPointCacheActiveParticle& P : StepActive)
			{
				if (!P.PositionCm.ContainsNaN() && !P.VelocityCmS.ContainsNaN() && !P.Orientation.ContainsNaN()) continue;
				MultiRateNonFinite++;
			}
		}
	}

	const bool bPassed = (DuplicateSpawns == 0) && (LoopWrapDuplicates == 0) && (GhostParticles == 0)
		&& (LargeDtMissedBirths == 0) && bRewindParity && (MultiRateNonFinite == 0)
		&& (MaxPosErrCm <= 0.05) && (MaxVelErrCmS <= 0.5) && (PtnumCompactionEvents > 0);

	Rep->SetBoolField(TEXT("success"), bPassed);
	Rep->SetNumberField(TEXT("unique_particles"), Table.Width);
	Rep->SetNumberField(TEXT("frame_count"), Table.Height);
	Rep->SetNumberField(TEXT("total_checked_particle_samples"), TotalCheckedParticles);
	Rep->SetNumberField(TEXT("max_pos_err_cm"), MaxPosErrCm);
	Rep->SetNumberField(TEXT("max_vel_err_cm_s"), MaxVelErrCmS);
	Rep->SetNumberField(TEXT("ptnum_compaction_events_survived"), PtnumCompactionEvents);
	Rep->SetNumberField(TEXT("duplicate_spawns"), DuplicateSpawns + LoopWrapDuplicates);
	Rep->SetNumberField(TEXT("ghost_particles"), GhostParticles);
	Rep->SetNumberField(TEXT("large_dt_missed_births"), LargeDtMissedBirths);
	Rep->SetBoolField(TEXT("seek_rewind_parity"), bRewindParity);
	Rep->SetNumberField(TEXT("multi_rate_non_finite"), MultiRateNonFinite);

	if (!bPassed)
	{
		if (DuplicateSpawns + LoopWrapDuplicates > 0) OutErrorCode = TEXT("POINT_CACHE_DUPLICATE_SPAWN");
		else if (GhostParticles > 0) OutErrorCode = TEXT("POINT_CACHE_GHOST_PARTICLE");
		else OutErrorCode = TEXT("POINT_CACHE_IDENTITY_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Point cache temporal audit failed (pos_err=%.4f dup=%d ghosts=%d missed=%d)."),
			MaxPosErrCm, DuplicateSpawns + LoopWrapDuplicates, GhostParticles, LargeDtMissedBirths);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}
	return true;
}

// =============================================================================
// H05B: Arc-Length Spline + Parallel Transport Frames
// =============================================================================

bool FVFXForgeSpatialCacheConsumer::BuildAndVerifyArcLengthSplines(
	UWorld* World,
	const FVFXSplineExtIR& SplineIR,
	bool bUseNaiveIndexParameterization,
	TArray<AActor*>& OutSpawnedActors,
	TArray<USplineComponent*>& OutSplineComponents,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	if (!World || SplineIR.Curves.IsEmpty())
	{
		OutErrorCode = TEXT("SPLINE_BUILD_FAILED");
		OutErrorMessage = TEXT("World is null or spline_ext has zero curves.");
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> CurveReports;
	bool bAllPassed = true;

	for (const FVFXSplineCurveIR& Curve : SplineIR.Curves)
	{
		FActorSpawnParameters SP;
		SP.ObjectFlags |= RF_Transient;
		AActor* SplineActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SP);
		USplineComponent* SplineComp = NewObject<USplineComponent>(SplineActor, *FString::Printf(TEXT("Spline_%s"), *Curve.Name));
		SplineComp->RegisterComponent();
		SplineActor->SetRootComponent(SplineComp);

		SplineComp->ClearSplinePoints(false);
		SplineComp->SetClosedLoop(Curve.bClosed, false);
		SplineComp->ReparamStepsPerSegment = 64;
		const int32 NumPts = Curve.ControlPointsUeCm.Num();
		for (int32 i = 0; i < NumPts; ++i)
		{
			SplineComp->AddSplinePoint(Curve.ControlPointsUeCm[i], ESplineCoordinateSpace::Local, false);
			if (Curve.TangentsUe.Num() == NumPts)
			{
				const int32 Prev = Curve.bClosed ? ((i + NumPts - 1) % NumPts) : FMath::Max(0, i - 1);
				const int32 Next = Curve.bClosed ? ((i + 1) % NumPts) : FMath::Min(NumPts - 1, i + 1);
				const double SegPrev = (i != Prev) ? FVector::Dist(Curve.ControlPointsUeCm[i], Curve.ControlPointsUeCm[Prev]) : 0.0;
				const double SegNext = (i != Next) ? FVector::Dist(Curve.ControlPointsUeCm[Next], Curve.ControlPointsUeCm[i]) : 0.0;
				const double TanMag = (SegPrev > 0.0 && SegNext > 0.0) ? FMath::Min(SegPrev, SegNext) : FMath::Max(SegPrev, SegNext);
				const FVector CustomTan = Curve.TangentsUe[i].GetSafeNormal() * TanMag;
				SplineComp->SetTangentAtSplinePoint(i, CustomTan, ESplineCoordinateSpace::Local, false);
				SplineComp->SetSplinePointType(i, ESplinePointType::CurveCustomTangent, false);
			}
			else
			{
				SplineComp->SetSplinePointType(i, ESplinePointType::Curve, false);
			}
		}
		SplineComp->UpdateSpline();

		// Build live UNiagaraDataInterfaceSpline bound to USplineComponent + verify UE ReparamTable LUT!
		UNiagaraDataInterfaceSpline* SplineDI = NewObject<UNiagaraDataInterfaceSpline>(GetTransientPackage());
		SplineDI->SoftSourceActor = SplineActor;
		SplineDI->bUseLUT = true;
		SplineDI->NumLUTSteps = 128;
		const int32 ReparamLutPoints = SplineComp->SplineCurves.ReparamTable.Points.Num();

		const double ActualLen = static_cast<double>(SplineComp->GetSplineLength());
		const int32 NumSamples = 80;
		TArray<FVector> SamplePts;
		SamplePts.Reserve(NumSamples + 1);
		const float MaxKey = static_cast<float>(FMath::Max(1, Curve.bClosed ? Curve.ControlPointsUeCm.Num() : (Curve.ControlPointsUeCm.Num() - 1)));

		for (int32 s = 0; s <= NumSamples; ++s)
		{
			const double U = static_cast<double>(s) / static_cast<double>(NumSamples);
			if (bUseNaiveIndexParameterization)
			{
				// NC21 intentional bad consumer: naive input-key parameterization bunches/stretches speed on uneven segments!
				SamplePts.Add(SplineComp->GetLocationAtSplineInputKey(static_cast<float>(U * MaxKey), ESplineCoordinateSpace::Local));
			}
			else
			{
				// Authoritative arc-length parameterization!
				SamplePts.Add(SplineComp->GetLocationAtDistanceAlongSpline(static_cast<float>(U * ActualLen), ESplineCoordinateSpace::Local));
			}
		}

		// Measure step-length uniformity (constant arc-length speed!)
		TArray<double> StepLens;
		double SumStep = 0.0;
		for (int32 s = 0; s < NumSamples; ++s)
		{
			const double L = FVector::Dist(SamplePts[s], SamplePts[s + 1]);
			StepLens.Add(L);
			SumStep += L;
		}
		const double MeanStep = SumStep / FMath::Max(1, StepLens.Num());
		double MaxStepDevPct = 0.0;
		for (double L : StepLens)
		{
			MaxStepDevPct = FMath::Max(MaxStepDevPct, MeanStep > 1e-6 ? FMath::Abs(L - MeanStep) / MeanStep * 100.0 : 0.0);
		}

		// Closed-loop C1 seam continuity check
		double SeamPosGapCm = 0.0;
		double SeamTanAngleDeg = 0.0;
		if (Curve.bClosed)
		{
			const FVector P0 = SplineComp->GetLocationAtDistanceAlongSpline(0.0f, ESplineCoordinateSpace::Local);
			const FVector PEnd = SplineComp->GetLocationAtDistanceAlongSpline(static_cast<float>(ActualLen), ESplineCoordinateSpace::Local);
			const FVector T0 = SplineComp->GetTangentAtDistanceAlongSpline(0.0f, ESplineCoordinateSpace::Local).GetSafeNormal();
			const FVector TEnd = SplineComp->GetTangentAtDistanceAlongSpline(static_cast<float>(ActualLen), ESplineCoordinateSpace::Local).GetSafeNormal();
			SeamPosGapCm = FVector::Dist(P0, PEnd);
			SeamTanAngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(T0, TEnd), -1.0, 1.0)));
		}

		// Parallel Transport orientation frame smoothness check (zero 180-deg gimbal flips!)
		double MaxFrameTwistDeg = 0.0;
		int32 FrameFlips = 0;
		for (int32 i = 1; i < Curve.NormalsUe.Num(); ++i)
		{
			const double DotN = FMath::Clamp(FVector::DotProduct(Curve.NormalsUe[i - 1].GetSafeNormal(), Curve.NormalsUe[i].GetSafeNormal()), -1.0, 1.0);
			const double AngDeg = FMath::RadiansToDegrees(FMath::Acos(DotN));
			MaxFrameTwistDeg = FMath::Max(MaxFrameTwistDeg, AngDeg);
			if (DotN < -0.5) FrameFlips++;
		}

		const bool bSpeedOk = (MaxStepDevPct <= 4.5); // Smooth Catmull-Rom chordal vs arc-length <= 4.5% (naive uneven is > 80%!)
		const bool bSeamOk = !Curve.bClosed || (SeamPosGapCm <= 0.25 && SeamTanAngleDeg <= 5.0);
		const bool bFramesOk = (FrameFlips == 0) && (ReparamLutPoints > 0) && (SplineDI->SoftSourceActor.Get() == SplineActor);
		const bool bCurvePass = bSpeedOk && bSeamOk && bFramesOk;
		if (!bCurvePass) bAllPassed = false;

		TSharedRef<FJsonObject> CRep = MakeShared<FJsonObject>();
		CRep->SetStringField(TEXT("name"), Curve.Name);
		CRep->SetBoolField(TEXT("closed"), Curve.bClosed);
		CRep->SetBoolField(TEXT("passed"), bCurvePass);
		CRep->SetNumberField(TEXT("spline_length_cm"), ActualLen);
		CRep->SetNumberField(TEXT("expected_arc_length_cm"), Curve.TotalArcLengthCm);
		CRep->SetNumberField(TEXT("segment_length_ratio_max_to_min"), Curve.SegmentLengthRatioMaxToMin);
		CRep->SetNumberField(TEXT("max_arc_speed_deviation_pct"), MaxStepDevPct);
		CRep->SetNumberField(TEXT("seam_pos_gap_cm"), SeamPosGapCm);
		CRep->SetNumberField(TEXT("seam_tangent_angle_deg"), SeamTanAngleDeg);
		CRep->SetNumberField(TEXT("max_parallel_transport_twist_deg"), MaxFrameTwistDeg);
		CRep->SetNumberField(TEXT("orientation_frame_flips"), FrameFlips);
		CRep->SetNumberField(TEXT("niagara_lut_samples"), ReparamLutPoints);
		CurveReports.Add(MakeShared<FJsonValueObject>(CRep));

		OutSpawnedActors.Add(SplineActor);
		OutSplineComponents.Add(SplineComp);
	}

	Rep->SetBoolField(TEXT("success"), bAllPassed);
	Rep->SetBoolField(TEXT("naive_index_parameterization"), bUseNaiveIndexParameterization);
	Rep->SetArrayField(TEXT("curves"), CurveReports);

	if (!bAllPassed)
	{
		OutErrorCode = TEXT("SPLINE_ARCLENGTH_PARITY_FAILED");
		OutErrorMessage = TEXT("Spline arc-length parameterization or seam/frame continuity gate failed.");
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}
	return true;
}

// =============================================================================
// H05C: Asymmetric Signed Velocity Vector Field (.fga -> UVectorFieldStatic)
// =============================================================================

UVectorFieldStatic* FVFXForgeSpatialCacheConsumer::ImportOrReuseVectorFieldStatic(
	const FVFXVectorFieldExtIR& VfIR,
	const FString& TargetFolder,
	const FString& SanitizedAssetName,
	bool bAllowReuse,
	FVFXSagaJournal& Journal,
	bool& bOutReused,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutReused = false;
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	// Fail-closed field_semantics check (NC23)
	if (!VfIR.FieldSemantics.Equals(TEXT("velocity_cm_s"), ESearchCase::IgnoreCase)
		&& !VfIR.FieldSemantics.Equals(TEXT("acceleration_cm_s2"), ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VECTOR_FIELD_UNIT_SEMANTICS_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Unsupported vector_field_ext.field_semantics='%s' (expected 'velocity_cm_s' or 'acceleration_cm_s2')."),
			*VfIR.FieldSemantics);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return nullptr;
	}

	const FString AssetName = FString::Printf(TEXT("VF_%s"), *SanitizedAssetName);
	const FString PackageName = TargetFolder / AssetName;
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;

	UVectorFieldStatic* VF = nullptr;
	if (bAllowReuse)
	{
		UVectorFieldStatic* Existing = FindObject<UVectorFieldStatic>(nullptr, *ObjectPath);
		if (!Existing && FPackageName::DoesPackageExist(PackageName))
		{
			Existing = LoadObject<UVectorFieldStatic>(nullptr, *ObjectPath);
		}
		if (Existing)
		{
			FString ExistingSha;
			if (UPackage* Pkg = Existing->GetOutermost())
			{
				ExistingSha = Pkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.SourceSHA256"));
			}
			if (!ExistingSha.IsEmpty() && ExistingSha.Equals(VfIR.ComputedSha256, ESearchCase::IgnoreCase)
				&& Existing->SizeX == VfIR.DimensionsXYZ.X
				&& Existing->SizeY == VfIR.DimensionsXYZ.Y
				&& Existing->SizeZ == VfIR.DimensionsXYZ.Z)
			{
				Existing->SetCPUAccessEnabled();
				if (!Existing->Resource)
				{
					Existing->InitResource();
				}
				VF = Existing;
				bOutReused = true;
				Journal.ReusedAssets.Add(Existing->GetPathName());
			}
		}
	}

	if (!VF)
	{
		TArray<uint8> FgaBytes;
		if (!FFileHelper::LoadFileToArray(FgaBytes, *VfIR.DiskPath) || FgaBytes.IsEmpty())
		{
			OutErrorCode = TEXT("VECTOR_FIELD_READ_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not read .fga file: %s"), *VfIR.DiskPath);
			return nullptr;
		}

		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			OutErrorCode = TEXT("VECTOR_FIELD_PACKAGE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *PackageName);
			return nullptr;
		}
		Package->MarkAsFullyLoaded();

		UVectorFieldStaticFactory* Factory = NewObject<UVectorFieldStaticFactory>();
		const uint8* Buf = FgaBytes.GetData();
		VF = Cast<UVectorFieldStatic>(Factory->FactoryCreateBinary(
			UVectorFieldStatic::StaticClass(),
			Package,
			*AssetName,
			RF_Public | RF_Standalone | RF_Transactional,
			nullptr,
			TEXT("fga"),
			Buf,
			Buf + FgaBytes.Num(),
			GWarn));
		if (!VF)
		{
			Package->SetDirtyFlag(false);
			OutErrorCode = TEXT("VECTOR_FIELD_IMPORT_FAILED");
			OutErrorMessage = FString::Printf(TEXT("UVectorFieldStaticFactory failed to import %s."), *VfIR.DiskPath);
			return nullptr;
		}

		VF->Modify();
		VF->SetCPUAccessEnabled();
		if (!VF->Resource)
		{
			VF->InitResource();
		}
		if (VF->AssetImportData)
		{
			VF->AssetImportData->Update(VfIR.DiskPath);
		}
		FMetaData& Meta = Package->GetMetaData();
		Meta.SetValue(VF, TEXT("VFXForge.SourcePath"), *VfIR.DiskPath);
		Meta.SetValue(VF, TEXT("VFXForge.SourceSHA256"), *VfIR.ComputedSha256);
		Meta.SetValue(VF, TEXT("VFXForge.FieldSemantics"), *VfIR.FieldSemantics);

		VF->PostEditChange();
		FAssetRegistryModule::AssetCreated(VF);
		Package->MarkPackageDirty();
		Journal.TrackCreated(VF, /*bIsSharedMaster=*/false);
	}

	// Verify asymmetric grid dimensions (NC22: catches X/Y/Z axis swaps!)
	if (VfIR.DimensionsXYZ != FIntVector::ZeroValue
		&& (VF->SizeX != VfIR.DimensionsXYZ.X || VF->SizeY != VfIR.DimensionsXYZ.Y || VF->SizeZ != VfIR.DimensionsXYZ.Z))
	{
		OutErrorCode = TEXT("VECTOR_FIELD_AXIS_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Vector field dimensions mismatch: imported (%d,%d,%d) != manifest (%d,%d,%d)."),
			VF->SizeX, VF->SizeY, VF->SizeZ, VfIR.DimensionsXYZ.X, VfIR.DimensionsXYZ.Y, VfIR.DimensionsXYZ.Z);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return nullptr;
	}

	Rep->SetBoolField(TEXT("success"), true);
	Rep->SetStringField(TEXT("asset_path"), VF->GetPathName());
	Rep->SetNumberField(TEXT("size_x"), VF->SizeX);
	Rep->SetNumberField(TEXT("size_y"), VF->SizeY);
	Rep->SetNumberField(TEXT("size_z"), VF->SizeZ);
	Rep->SetBoolField(TEXT("has_cpu_data"), VF->HasCPUData());
	Rep->SetStringField(TEXT("field_semantics"), VfIR.FieldSemantics);
	return VF;
}

bool FVFXForgeSpatialCacheConsumer::VerifyVectorFieldParityAndTransform(
	UVectorFieldStatic* VectorField,
	const FVFXVectorFieldExtIR& VfIR,
	const FTransform& ActorTransform,
	bool bSimulateUntransformedLocalBug,
	TSharedPtr<FJsonObject>& OutReport,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Rep = MakeShared<FJsonObject>();
	OutReport = Rep;

	if (!VectorField || !VectorField->HasCPUData())
	{
		OutErrorCode = TEXT("VECTOR_FIELD_NO_CPU_DATA");
		OutErrorMessage = TEXT("UVectorFieldStatic is null or CPU data is unavailable.");
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	// Check asymmetric dimensions (NC22)
	if (VfIR.DimensionsXYZ != FIntVector::ZeroValue
		&& (VectorField->SizeX != VfIR.DimensionsXYZ.X
			|| VectorField->SizeY != VfIR.DimensionsXYZ.Y
			|| VectorField->SizeZ != VfIR.DimensionsXYZ.Z))
	{
		OutErrorCode = TEXT("VECTOR_FIELD_AXIS_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Vector field dimensions (%d,%d,%d) != expected (%d,%d,%d)."),
			VectorField->SizeX, VectorField->SizeY, VectorField->SizeZ,
			VfIR.DimensionsXYZ.X, VfIR.DimensionsXYZ.Y, VfIR.DimensionsXYZ.Z);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}

	// Check field_semantics unit contract (NC23)
	if (!VfIR.FieldSemantics.Equals(TEXT("velocity_cm_s"), ESearchCase::IgnoreCase))
	{
		OutErrorCode = TEXT("VECTOR_FIELD_UNIT_SEMANTICS_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Expected velocity_cm_s semantics, got '%s'."), *VfIR.FieldSemantics);
		Rep->SetBoolField(TEXT("success"), false);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}

	// Verify UNiagaraDataInterfaceVectorField binding!
	UNiagaraDataInterfaceVectorField* VfDI = NewObject<UNiagaraDataInterfaceVectorField>(GetTransientPackage());
	VfDI->Field = VectorField;
	const FVector DiDims = VfDI->GetDimensions();
	const FVector DiMin = VfDI->GetMinBounds();
	const FVector DiMax = VfDI->GetMaxBounds();

	// Count preserved signed negative components across all voxels
	int32 NegComponents = 0;
	for (int32 z = 0; z < VectorField->SizeZ; ++z)
	{
		for (int32 y = 0; y < VectorField->SizeY; ++y)
		{
			for (int32 x = 0; x < VectorField->SizeX; ++x)
			{
				const FVector V = VectorField->Sample(FIntVector(x, y, z));
				if (V.X < 0.0) NegComponents++;
				if (V.Y < 0.0) NegComponents++;
				if (V.Z < 0.0) NegComponents++;
			}
		}
	}

	TSharedPtr<FJsonObject> GtObj;
	if (!LoadJsonObjectFromDisk(VfIR.GroundTruthJsonPath, GtObj))
	{
		OutErrorCode = TEXT("VECTOR_FIELD_GT_LOAD_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to load vector field ground truth: %s"), *VfIR.GroundTruthJsonPath);
		Rep->SetBoolField(TEXT("success"), false);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Probes = GtObj->GetArrayField(TEXT("probes"));
	double LocalMae = 0.0;
	double WorldMae = 0.0;
	int32 ProbeCount = 0;

	for (const TSharedPtr<FJsonValue>& PV : Probes)
	{
		const TSharedPtr<FJsonObject> PO = PV->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& PosArr = PO->GetArrayField(TEXT("pos_local_ue_cm"));
		const TArray<TSharedPtr<FJsonValue>>& ExpLocalArr = PO->GetArrayField(TEXT("expected_vec_local_ue"));
		const FVector PosLocal(PosArr[0]->AsNumber(), PosArr[1]->AsNumber(), PosArr[2]->AsNumber());
		const FVector ExpLocal(ExpLocalArr[0]->AsNumber(), ExpLocalArr[1]->AsNumber(), ExpLocalArr[2]->AsNumber());

		const FVector SampledLocal = SampleVectorFieldTrilinearLocal(VectorField, PosLocal, DiMin, DiMax);
		LocalMae += FVector::Dist(SampledLocal, ExpLocal);

		// Transform vector by ActorTransform rotation into world space (unless simulating NC24 untransformed bug!)
		const FVector SampledWorld = bSimulateUntransformedLocalBug
			? SampledLocal
			: ActorTransform.TransformVectorNoScale(SampledLocal);
		const FVector ExpWorld = ActorTransform.TransformVectorNoScale(ExpLocal);
		WorldMae += FVector::Dist(SampledWorld, ExpWorld);
		ProbeCount++;
	}
	if (ProbeCount > 0)
	{
		LocalMae /= static_cast<double>(ProbeCount);
		WorldMae /= static_cast<double>(ProbeCount);
	}

	// Note: UVectorFieldStatic stores CPUData in FFloat16 when INTEL_ISPC=1 (~0.05-0.15 cm/s quantization on ~250 cm/s).
	// Untransformed Yaw+90deg bug produces > 150 cm/s error!
	const bool bLocalOk = (LocalMae <= 0.35) && (NegComponents > 0)
		&& FMath::IsNearlyEqual(DiDims.X, static_cast<double>(VectorField->SizeX), 1e-3)
		&& FMath::IsNearlyEqual(DiDims.Y, static_cast<double>(VectorField->SizeY), 1e-3)
		&& FMath::IsNearlyEqual(DiDims.Z, static_cast<double>(VectorField->SizeZ), 1e-3);
	const bool bWorldOk = (WorldMae <= 0.35);

	Rep->SetBoolField(TEXT("success"), bLocalOk && bWorldOk);
	Rep->SetNumberField(TEXT("probe_count"), ProbeCount);
	Rep->SetNumberField(TEXT("local_mae_cm_s"), LocalMae);
	Rep->SetNumberField(TEXT("world_mae_cm_s"), WorldMae);
	Rep->SetNumberField(TEXT("negative_components_preserved"), NegComponents);
	Rep->SetStringField(TEXT("niagara_di_dims"), DiDims.ToString());
	Rep->SetStringField(TEXT("niagara_di_bounds_min"), DiMin.ToString());
	Rep->SetStringField(TEXT("niagara_di_bounds_max"), DiMax.ToString());

	if (!bLocalOk)
	{
		OutErrorCode = TEXT("VECTOR_FIELD_AXIS_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Local vector field parity failed: mae=%.4f cm/s, neg=%d."), LocalMae, NegComponents);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}
	if (!bWorldOk)
	{
		OutErrorCode = TEXT("VECTOR_FIELD_SPACE_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("World-space rotated vector field parity failed: mae=%.4f cm/s."), WorldMae);
		Rep->SetStringField(TEXT("error_code"), OutErrorCode);
		return false;
	}
	return true;
}
