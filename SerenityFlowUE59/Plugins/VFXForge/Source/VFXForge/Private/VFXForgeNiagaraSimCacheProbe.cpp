#include "VFXForgeNiagaraSimCacheProbe.h"
#include "VFXForgeNiagaraLookdevCapture.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSimCache.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstanceController.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
TSharedRef<FJsonObject> MakeProbeError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

double PercentileSorted(const TArray<double>& Sorted, double Pct01)
{
	if (Sorted.IsEmpty())
	{
		return 0.0;
	}
	const double Pos = FMath::Clamp(Pct01, 0.0, 1.0) * static_cast<double>(Sorted.Num() - 1);
	const int32 Lo = FMath::FloorToInt(Pos);
	const int32 Hi = FMath::Min(Sorted.Num() - 1, Lo + 1);
	const double Frac = Pos - static_cast<double>(Lo);
	return FMath::Lerp(Sorted[Lo], Sorted[Hi], Frac);
}

bool TryReadJsonVec3(const TSharedPtr<FJsonObject>& Parent, const TCHAR* FieldName, FVector& OutVec)
{
	if (!Parent.IsValid() || !Parent->HasField(FieldName))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Obj = nullptr;
	if (Parent->TryGetObjectField(FieldName, Obj) && Obj && Obj->IsValid())
	{
		double X = 0.0, Y = 0.0, Z = 0.0;
		const bool bHasAny = (*Obj)->TryGetNumberField(TEXT("x"), X)
			| (*Obj)->TryGetNumberField(TEXT("y"), Y)
			| (*Obj)->TryGetNumberField(TEXT("z"), Z);
		if (bHasAny && FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(Z))
		{
			OutVec = FVector(X, Y, Z);
			return true;
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (Parent->TryGetArrayField(FieldName, Arr) && Arr && Arr->Num() >= 3)
	{
		double X = 0.0, Y = 0.0, Z = 0.0;
		if ((*Arr)[0]->TryGetNumber(X) && (*Arr)[1]->TryGetNumber(Y) && (*Arr)[2]->TryGetNumber(Z)
			&& FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(Z))
		{
			OutVec = FVector(X, Y, Z);
			return true;
		}
	}
	return false;
}

TSharedRef<FJsonObject> Vec3ToJson(const FVector& V)
{
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("x"), V.X);
	J->SetNumberField(TEXT("y"), V.Y);
	J->SetNumberField(TEXT("z"), V.Z);
	return J;
}

struct FLabColor
{
	double L = 0.0;
	double a = 0.0;
	double b = 0.0;
};

FLabColor LinearRgbToCieLabD65(const FLinearColor& Lin)
{
	auto Norm = [](double c) -> double
	{
		const double pos = FMath::Max(0.0, c);
		return pos > 1.0 ? (1.0 + FMath::Loge(pos)) / (1.0 + FMath::Loge(pos) + 0.35) : pos;
	};
	const double R = Norm(Lin.R);
	const double G = Norm(Lin.G);
	const double B = Norm(Lin.B);

	const double X = (0.4124564 * R + 0.3575761 * G + 0.1804375 * B) / 0.95047;
	const double Y = (0.2126729 * R + 0.7151522 * G + 0.0721750 * B) / 1.00000;
	const double Z = (0.0193339 * R + 0.1191920 * G + 0.9503041 * B) / 1.08883;

	auto F = [](double t) -> double
	{
		constexpr double Delta = 6.0 / 29.0;
		constexpr double Delta3 = Delta * Delta * Delta;
		return (t > Delta3) ? FMath::Pow(t, 1.0 / 3.0) : (t / (3.0 * Delta * Delta) + 4.0 / 29.0);
	};

	const double fx = F(X);
	const double fy = F(Y);
	const double fz = F(Z);

	FLabColor Out;
	Out.L = 116.0 * fy - 16.0;
	Out.a = 500.0 * (fx - fy);
	Out.b = 200.0 * (fy - fz);
	return Out;
}

/** Exact Sharma-Wu-Dalal (2005) CIE DeltaE2000 perceptual color difference. */
double ComputeCieDeltaE2000(const FLabColor& Lab1, const FLabColor& Lab2)
{
	const double L1 = Lab1.L, a1 = Lab1.a, b1 = Lab1.b;
	const double L2 = Lab2.L, a2 = Lab2.a, b2 = Lab2.b;

	const double C1 = FMath::Sqrt(a1 * a1 + b1 * b1);
	const double C2 = FMath::Sqrt(a2 * a2 + b2 * b2);
	const double CBar = 0.5 * (C1 + C2);
	const double CBar7 = FMath::Pow(CBar, 7.0);
	const double G = 0.5 * (1.0 - FMath::Sqrt(CBar7 / (CBar7 + FMath::Pow(25.0, 7.0))));

	const double a1p = (1.0 + G) * a1;
	const double a2p = (1.0 + G) * a2;
	const double C1p = FMath::Sqrt(a1p * a1p + b1 * b1);
	const double C2p = FMath::Sqrt(a2p * a2p + b2 * b2);

	auto HueDeg = [](double bVal, double apVal) -> double
	{
		if (FMath::Abs(bVal) < 1e-12 && FMath::Abs(apVal) < 1e-12) return 0.0;
		double deg = FMath::RadiansToDegrees(FMath::Atan2(bVal, apVal));
		return deg < 0.0 ? deg + 360.0 : deg;
	};
	const double h1p = HueDeg(b1, a1p);
	const double h2p = HueDeg(b2, a2p);

	const double dLp = L2 - L1;
	const double dCp = C2p - C1p;

	double dhp = 0.0;
	if (C1p * C2p > 1e-12)
	{
		if (FMath::Abs(h2p - h1p) <= 180.0) dhp = h2p - h1p;
		else if (h2p - h1p > 180.0) dhp = (h2p - h1p) - 360.0;
		else dhp = (h2p - h1p) + 360.0;
	}
	const double dHp = 2.0 * FMath::Sqrt(C1p * C2p) * FMath::Sin(FMath::DegreesToRadians(0.5 * dhp));

	const double LBarp = 0.5 * (L1 + L2);
	const double CBarp = 0.5 * (C1p + C2p);
	double hBarp = h1p + h2p;
	if (C1p * C2p > 1e-12)
	{
		if (FMath::Abs(h1p - h2p) <= 180.0) hBarp = 0.5 * (h1p + h2p);
		else if (h1p + h2p < 360.0) hBarp = 0.5 * (h1p + h2p + 360.0);
		else hBarp = 0.5 * (h1p + h2p - 360.0);
	}

	const double T = 1.0
		- 0.17 * FMath::Cos(FMath::DegreesToRadians(hBarp - 30.0))
		+ 0.24 * FMath::Cos(FMath::DegreesToRadians(2.0 * hBarp))
		+ 0.32 * FMath::Cos(FMath::DegreesToRadians(3.0 * hBarp + 6.0))
		- 0.20 * FMath::Cos(FMath::DegreesToRadians(4.0 * hBarp - 63.0));

	const double dTheta = 30.0 * FMath::Exp(-FMath::Square((hBarp - 275.0) / 25.0));
	const double CBarp7 = FMath::Pow(CBarp, 7.0);
	const double RC = 2.0 * FMath::Sqrt(CBarp7 / (CBarp7 + FMath::Pow(25.0, 7.0)));
	const double Lm50Sq = FMath::Square(LBarp - 50.0);
	const double SL = 1.0 + (0.015 * Lm50Sq) / FMath::Sqrt(20.0 + Lm50Sq);
	const double SC = 1.0 + 0.045 * CBarp;
	const double SH = 1.0 + 0.015 * CBarp * T;
	const double RT = -FMath::Sin(FMath::DegreesToRadians(2.0 * dTheta)) * RC;

	const double TermL = dLp / SL;
	const double TermC = dCp / SC;
	const double TermH = dHp / SH;
	return FMath::Sqrt(TermL * TermL + TermC * TermC + TermH * TermH + RT * TermC * TermH);
}

double EstimateLucasKanadeFlowP50(
	const TArray<FLinearColor>& Frame0,
	const TArray<FLinearColor>& Frame1,
	int32 Width,
	int32 Height,
	double DtSec)
{
	if (Frame0.Num() < Width * Height || Frame1.Num() < Width * Height || Width < 16 || Height < 16 || DtSec <= 1e-6)
	{
		return 0.0;
	}
	const int32 GW = FMath::Min(Width, 192);
	const int32 GH = FMath::Max(16, (Height * GW) / Width);
	auto DownLuma = [&](const TArray<FLinearColor>& Pix) -> TArray<float>
	{
		TArray<float> L;
		L.SetNumZeroed(GW * GH);
		for (int32 gy = 0; gy < GH; ++gy)
		{
			const int32 y0 = (gy * Height) / GH;
			const int32 y1 = FMath::Max(y0 + 1, ((gy + 1) * Height) / GH);
			for (int32 gx = 0; gx < GW; ++gx)
			{
				const int32 x0 = (gx * Width) / GW;
				const int32 x1 = FMath::Max(x0 + 1, ((gx + 1) * Width) / GW);
				double Sum = 0.0;
				int32 Cnt = 0;
				for (int32 y = y0; y < y1 && y < Height; ++y)
				{
					for (int32 x = x0; x < x1 && x < Width; ++x)
					{
						const FLinearColor& C = Pix[y * Width + x];
						Sum += 0.2126 * FMath::Max(0.0f, C.R) + 0.7152 * FMath::Max(0.0f, C.G) + 0.0722 * FMath::Max(0.0f, C.B);
						++Cnt;
					}
				}
				L[gy * GW + gx] = Cnt > 0 ? static_cast<float>(Sum / Cnt) : 0.0f;
			}
		}
		return L;
	};
	const TArray<float> L0 = DownLuma(Frame0);
	const TArray<float> L1 = DownLuma(Frame1);
	const double ScalePx = static_cast<double>(Width) / static_cast<double>(GW);

	TArray<double> Speeds;
	for (int32 cy = 3; cy < GH - 3; cy += 2)
	{
		for (int32 cx = 3; cx < GW - 3; cx += 2)
		{
			if (L0[cy * GW + cx] < 0.012f && L1[cy * GW + cx] < 0.012f)
			{
				continue;
			}
			double Sxx = 0.0, Syy = 0.0, Sxy = 0.0, Sxt = 0.0, Syt = 0.0;
			for (int32 wy = -2; wy <= 2; ++wy)
			{
				for (int32 wx = -2; wx <= 2; ++wx)
				{
					const int32 x = cx + wx;
					const int32 y = cy + wy;
					const double Ix = 0.25 * (static_cast<double>(L0[y * GW + x + 1] - L0[y * GW + x - 1])
						+ static_cast<double>(L1[y * GW + x + 1] - L1[y * GW + x - 1]));
					const double Iy = 0.25 * (static_cast<double>(L0[(y + 1) * GW + x] - L0[(y - 1) * GW + x])
						+ static_cast<double>(L1[(y + 1) * GW + x] - L1[(y - 1) * GW + x]));
					const double It = static_cast<double>(L1[y * GW + x] - L0[y * GW + x]);
					Sxx += Ix * Ix;
					Syy += Iy * Iy;
					Sxy += Ix * Iy;
					Sxt += Ix * It;
					Syt += Iy * It;
				}
			}
			const double Trace = Sxx + Syy;
			const double Det = Sxx * Syy - Sxy * Sxy;
			if (Trace < 1e-6 || Det < 1e-10 || (Det / (Trace * Trace)) < 0.012)
			{
				Speeds.Add(0.0);
				continue;
			}
			const double Vx = (-Syy * Sxt + Sxy * Syt) / Det;
			const double Vy = (Sxy * Sxt - Sxx * Syt) / Det;
			const double Disp = FMath::Sqrt(Vx * Vx + Vy * Vy);
			if (FMath::IsFinite(Disp) && Disp <= 14.0)
			{
				Speeds.Add((Disp * ScalePx) / DtSec);
			}
		}
	}
	if (Speeds.IsEmpty())
	{
		return 0.0;
	}
	Speeds.Sort();
	return PercentileSorted(Speeds, 0.50);
}

bool CaptureSingleSimCacheFrame(UNiagaraComponent& Comp, TStrongObjectPtr<UNiagaraSimCache>& OutCache)
{
	OutCache = TStrongObjectPtr<UNiagaraSimCache>(NewObject<UNiagaraSimCache>(GetTransientPackage(), NAME_None, RF_Transient));
	if (!OutCache.IsValid())
	{
		return false;
	}
	const FNiagaraSimCacheCreateParameters Params = FNiagaraSimCacheCreateParameters::CreateForDebugging();
	if (!OutCache->BeginWrite(Params, &Comp))
	{
		return false;
	}
	const bool bWrote = OutCache->WriteFrame(&Comp);
	const bool bEnded = OutCache->EndWrite(false);
	return bWrote && bEnded && OutCache->GetNumFrames() == 1;
}

TArray<double> BuildSpatialStateVector(UNiagaraSimCache& Cache, const FBox& DomainBox, int32 NX = 8, int32 NY = 8, int32 NZ = 4)
{
	const int32 Bins = NX * NY * NZ;
	TArray<double> State;
	State.Init(0.0, Bins * 4);
	const FVector Span = (DomainBox.Max - DomainBox.Min).ComponentMax(FVector(1.0, 1.0, 1.0));

	const TArray<FName> Emitters = Cache.GetEmitterNames();
	for (const FName& EmName : Emitters)
	{
		const int32 EmIdx = Cache.GetEmitterIndex(EmName);
		if (EmIdx == INDEX_NONE || Cache.GetEmitterNumInstances(EmIdx, 0) <= 0)
		{
			continue;
		}
		TArray<FVector> Pos;
		TArray<FVector> Vel;
		Cache.ReadPositionAttribute(Pos, FName(TEXT("Position")), EmName, true, 0);
		Cache.ReadVectorAttribute(Vel, FName(TEXT("Velocity")), EmName, 0);
		const int32 N = Pos.Num();
		for (int32 i = 0; i < N; ++i)
		{
			if (!FMath::IsFinite(Pos[i].X) || !FMath::IsFinite(Pos[i].Y) || !FMath::IsFinite(Pos[i].Z))
			{
				continue;
			}
			const int32 bx = FMath::Clamp(FMath::FloorToInt(((Pos[i].X - DomainBox.Min.X) / Span.X) * NX), 0, NX - 1);
			const int32 by = FMath::Clamp(FMath::FloorToInt(((Pos[i].Y - DomainBox.Min.Y) / Span.Y) * NY), 0, NY - 1);
			const int32 bz = FMath::Clamp(FMath::FloorToInt(((Pos[i].Z - DomainBox.Min.Z) / Span.Z) * NZ), 0, NZ - 1);
			const int32 Base = ((bz * NY + by) * NX + bx) * 4;
			State[Base + 0] += 1.0;
			if (Vel.IsValidIndex(i) && FMath::IsFinite(Vel[i].X))
			{
				State[Base + 1] += Vel[i].X * 0.01;
				State[Base + 2] += Vel[i].Y * 0.01;
				State[Base + 3] += Vel[i].Z * 0.01;
			}
		}
	}
	return State;
}

double PearsonCorrelation(const TArray<double>& A, const TArray<double>& B)
{
	if (A.Num() != B.Num() || A.Num() < 4)
	{
		return 0.0;
	}
	double MeanA = 0.0, MeanB = 0.0;
	for (int32 i = 0; i < A.Num(); ++i)
	{
		MeanA += A[i];
		MeanB += B[i];
	}
	MeanA /= A.Num();
	MeanB /= B.Num();
	double Num = 0.0, DenA = 0.0, DenB = 0.0;
	for (int32 i = 0; i < A.Num(); ++i)
	{
		const double da = A[i] - MeanA;
		const double db = B[i] - MeanB;
		Num += da * db;
		DenA += da * da;
		DenB += db * db;
	}
	const double Den = FMath::Sqrt(DenA * DenB);
	return Den > 1e-12 ? FMath::Clamp(Num / Den, -1.0, 1.0) : 1.0;
}

int32 CountConnectedComponents2D(const TArray<bool>& Mask, int32 W, int32 H)
{
	if (Mask.Num() < W * H || W <= 0 || H <= 0)
	{
		return 0;
	}
	TArray<bool> Visited;
	Visited.Init(false, W * H);
	int32 Components = 0;
	TArray<int32> Queue;
	Queue.Reserve(W * H);

	for (int32 y = 0; y < H; ++y)
	{
		for (int32 x = 0; x < W; ++x)
		{
			const int32 StartIdx = y * W + x;
			if (!Mask[StartIdx] || Visited[StartIdx])
			{
				continue;
			}
			++Components;
			Visited[StartIdx] = true;
			Queue.Reset();
			Queue.Add(StartIdx);
			int32 Head = 0;
			while (Head < Queue.Num())
			{
				const int32 Cur = Queue[Head++];
				const int32 cy = Cur / W;
				const int32 cx = Cur % W;
				for (int32 dy = -1; dy <= 1; ++dy)
				{
					for (int32 dx = -1; dx <= 1; ++dx)
					{
						if (dx == 0 && dy == 0) continue;
						const int32 nx = cx + dx;
						const int32 ny = cy + dy;
						if (nx < 0 || nx >= W || ny < 0 || ny >= H) continue;
						const int32 NIdx = ny * W + nx;
						if (Mask[NIdx] && !Visited[NIdx])
						{
							Visited[NIdx] = true;
							Queue.Add(NIdx);
						}
					}
				}
			}
		}
	}
	return Components;
}

struct FProjectedHierarchyStats
{
	int32 OccupiedCells = 0;
	int32 SilhouetteComponents = 0;
	int32 RidgeCoreComponents = 0;
	double RayMultiLayerOverlapRatio = 0.0;
};

FProjectedHierarchyStats AnalyzeViewProjection(
	const TArray<FVector>& AllPositions,
	const FVector& OriginCenter,
	const FVector& ViewForward,
	int32 GridN,
	double DzHollowCm)
{
	FProjectedHierarchyStats Stats;
	if (AllPositions.IsEmpty() || GridN < 4)
	{
		return Stats;
	}

	FVector Fwd = ViewForward.GetSafeNormal();
	if (Fwd.IsNearlyZero())
	{
		Fwd = FVector(0.0, 0.0, -1.0);
	}
	const FVector RefUp = (FMath::Abs(Fwd.Z) < 0.95) ? FVector(0.0, 0.0, 1.0) : FVector(1.0, 0.0, 0.0);
	const FVector Right = FVector::CrossProduct(RefUp, Fwd).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Fwd, Right).GetSafeNormal();

	TArray<double> Us, Vs, Depths;
	Us.Reserve(AllPositions.Num());
	Vs.Reserve(AllPositions.Num());
	Depths.Reserve(AllPositions.Num());

	double MinU = 1e18, MaxU = -1e18, MinV = 1e18, MaxV = -1e18;
	for (const FVector& P : AllPositions)
	{
		const FVector Rel = P - OriginCenter;
		const double u = FVector::DotProduct(Rel, Right);
		const double v = FVector::DotProduct(Rel, Up);
		const double d = FVector::DotProduct(Rel, Fwd);
		Us.Add(u);
		Vs.Add(v);
		Depths.Add(d);
		MinU = FMath::Min(MinU, u);
		MaxU = FMath::Max(MaxU, u);
		MinV = FMath::Min(MinV, v);
		MaxV = FMath::Max(MaxV, v);
	}

	const double SpanU = FMath::Max(1.0, MaxU - MinU);
	const double SpanV = FMath::Max(1.0, MaxV - MinV);
	const int32 TotalCells = GridN * GridN;
	TArray<int32> Counts;
	Counts.Init(0, TotalCells);
	TArray<TArray<double>> CellDepths;
	CellDepths.SetNum(TotalCells);

	for (int32 i = 0; i < Us.Num(); ++i)
	{
		const int32 iu = FMath::Clamp(FMath::FloorToInt(((Us[i] - MinU) / SpanU) * GridN), 0, GridN - 1);
		const int32 iv = FMath::Clamp(FMath::FloorToInt(((Vs[i] - MinV) / SpanV) * GridN), 0, GridN - 1);
		const int32 CellIdx = iv * GridN + iu;
		++Counts[CellIdx];
		CellDepths[CellIdx].Add(Depths[i]);
	}

	TArray<double> NonZeroCounts;
	int32 RayMultiLayerCells = 0;
	TArray<bool> SilhouetteMask;
	SilhouetteMask.Init(false, TotalCells);

	for (int32 c = 0; c < TotalCells; ++c)
	{
		if (Counts[c] > 0)
		{
			++Stats.OccupiedCells;
			SilhouetteMask[c] = true;
			NonZeroCounts.Add(static_cast<double>(Counts[c]));

			TArray<double>& Ds = CellDepths[c];
			if (Ds.Num() >= 2)
			{
				Ds.Sort();
				double MaxRayGap = 0.0;
				for (int32 k = 0; k + 1 < Ds.Num(); ++k)
				{
					MaxRayGap = FMath::Max(MaxRayGap, Ds[k + 1] - Ds[k]);
				}
				if (MaxRayGap > DzHollowCm)
				{
					++RayMultiLayerCells;
				}
			}
		}
	}

	NonZeroCounts.Sort();
	const double RidgeThreshold = FMath::Max(1.0, PercentileSorted(NonZeroCounts, 0.70));
	TArray<bool> RidgeMask;
	RidgeMask.Init(false, TotalCells);
	for (int32 c = 0; c < TotalCells; ++c)
	{
		if (static_cast<double>(Counts[c]) >= RidgeThreshold)
		{
			RidgeMask[c] = true;
		}
	}

	Stats.SilhouetteComponents = CountConnectedComponents2D(SilhouetteMask, GridN, GridN);
	Stats.RidgeCoreComponents = CountConnectedComponents2D(RidgeMask, GridN, GridN);
	Stats.RayMultiLayerOverlapRatio = Stats.OccupiedCells > 0
		? static_cast<double>(RayMultiLayerCells) / static_cast<double>(Stats.OccupiedCells)
		: 0.0;
	return Stats;
}
} // namespace

bool FVFXForgeNiagaraSimCacheProbe::ProbeSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeProbeError(TEXT("GAME_THREAD_REQUIRED"), TEXT("probe_niagara_simcache must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeProbeError(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeProbeError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeProbeError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
		return false;
	}
	if (System->HasOutstandingCompilationRequests(true))
	{
		OutResult = MakeProbeError(TEXT("COMPILE_PENDING"), TEXT("Niagara System has pending compilation requests."));
		return false;
	}

	const bool bDirtyBefore = System->GetOutermost()->IsDirty();
	const double StartedAt = FPlatformTime::Seconds();

	int32 WarmupTicks = 60;
	int32 RandomSeedOffset = 42;
	double Dt = 1.0 / 60.0;
	int32 GridNX = 16, GridNY = 16, GridNZ = 1;
	FString OccupancyPlane = TEXT("XY");

	// Split seam CIE DeltaE2000 contract: <= 4.5 for Continuous Single-Medium Continuum, <= 10.0 for Secondary Splash/Foam
	FString SeamMediumMode = TEXT("continuous_single_medium");
	Input->TryGetStringField(TEXT("seam_medium_mode"), SeamMediumMode);
	const bool bIsSecondarySplash = SeamMediumMode.Equals(TEXT("secondary_splash_foam"), ESearchCase::IgnoreCase);
	double MaxAllowedSeamDe2000 = bIsSecondarySplash ? 10.0 : 4.5;
	if (Input->HasField(TEXT("max_allowed_seam_de2000")))
	{
		Input->TryGetNumberField(TEXT("max_allowed_seam_de2000"), MaxAllowedSeamDe2000);
	}

	double MaxAllowedPeriodicAcf = 0.85;
	bool bCheckOpticalAperture = true;
	bool bIsolatedPreview = true;

	if (Input->HasField(TEXT("warmup_ticks")))
	{
		double V = 60.0;
		if (!Input->TryGetNumberField(TEXT("warmup_ticks"), V) || !FMath::IsFinite(V) || V < 1.0 || V > 3600.0)
		{
			OutResult = MakeProbeError(TEXT("INVALID_ARGUMENT"), TEXT("warmup_ticks must be in [1, 3600]."));
			return false;
		}
		WarmupTicks = FMath::RoundToInt(V);
	}
	if (Input->HasField(TEXT("dt")))
	{
		if (!Input->TryGetNumberField(TEXT("dt"), Dt) || !FMath::IsFinite(Dt) || Dt < 1.0 / 240.0 || Dt > 1.0 / 15.0)
		{
			OutResult = MakeProbeError(TEXT("INVALID_ARGUMENT"), TEXT("dt must be in [1/240, 1/15]."));
			return false;
		}
	}
	if (Input->HasField(TEXT("random_seed_offset")))
	{
		double S = 42.0;
		Input->TryGetNumberField(TEXT("random_seed_offset"), S);
		RandomSeedOffset = FMath::RoundToInt(S);
	}
	Input->TryGetStringField(TEXT("occupancy_plane"), OccupancyPlane);
	Input->TryGetNumberField(TEXT("max_allowed_periodic_acf"), MaxAllowedPeriodicAcf);
	Input->TryGetBoolField(TEXT("check_optical_aperture"), bCheckOpticalAperture);
	Input->TryGetBoolField(TEXT("isolated_preview"), bIsolatedPreview);

	if (Input->HasField(TEXT("occupancy_grid_dims")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Dims = nullptr;
		if (Input->TryGetArrayField(TEXT("occupancy_grid_dims"), Dims) && Dims && Dims->Num() >= 2)
		{
			GridNX = FMath::Clamp(FMath::RoundToInt((*Dims)[0]->AsNumber()), 2, 64);
			GridNY = FMath::Clamp(FMath::RoundToInt((*Dims)[1]->AsNumber()), 2, 64);
			if (Dims->Num() >= 3)
			{
				GridNZ = FMath::Clamp(FMath::RoundToInt((*Dims)[2]->AsNumber()), 1, 32);
			}
		}
	}

	TArray<double> LagSeconds;
	if (Input->HasField(TEXT("autocorrelation_lags_seconds")))
	{
		const TArray<TSharedPtr<FJsonValue>>* LagsArr = nullptr;
		if (Input->TryGetArrayField(TEXT("autocorrelation_lags_seconds"), LagsArr) && LagsArr)
		{
			for (const TSharedPtr<FJsonValue>& Item : *LagsArr)
			{
				double Lag = 0.0;
				if (Item.IsValid() && Item->TryGetNumber(Lag) && FMath::IsFinite(Lag) && Lag > 0.0 && Lag <= 40.0)
				{
					LagSeconds.AddUnique(Lag);
				}
			}
			LagSeconds.Sort();
		}
	}

	UWorld* EditorWorld = (GEditor && !bIsolatedPreview) ? GEditor->GetEditorWorldContext().World() : nullptr;
	TUniquePtr<FPreviewScene> OwnedPreview;
	UWorld* SimWorld = EditorWorld;
	if (!SimWorld)
	{
		FPreviewScene::ConstructionValues CVs;
		CVs.bDefaultLighting = false;
		CVs.bAllowAudioPlayback = false;
		CVs.bForceMipsResident = true;
		CVs.bCreatePhysicsScene = false;
		OwnedPreview = MakeUnique<FPreviewScene>(CVs);
		SimWorld = OwnedPreview->GetWorld();
		bIsolatedPreview = true;
	}
	if (!SimWorld)
	{
		OutResult = MakeProbeError(TEXT("NO_SIM_WORLD"), TEXT("Failed acquiring simulation world."));
		return false;
	}
	if (!SimWorld->FXSystem)
	{
		SimWorld->CreateFXSystem();
	}

	TStrongObjectPtr<UNiagaraComponent> Comp(NewObject<UNiagaraComponent>(SimWorld, NAME_None, RF_Transient));
	TArray<TStrongObjectPtr<UTexture2D>> TransientTextures;
	bool bRegistered = false;
	auto Cleanup = [&]()
	{
		if (Comp.IsValid())
		{
			Comp->DeactivateImmediate();
			Comp->DestroyInstance();
			if (OwnedPreview.IsValid()) OwnedPreview->RemoveComponent(Comp.Get());
			else if (bRegistered) Comp->UnregisterComponent();
		}
		if (SimWorld) SimWorld->SendAllEndOfFrameUpdates();
		FlushRenderingCommands();
	};
	ON_SCOPE_EXIT { Cleanup(); };

	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->SetAutoActivate(false);
	Comp->SetRandomSeedOffset(RandomSeedOffset);

	FString ErrCode, ErrMsg;
	if (Input->HasField(TEXT("user_parameters")))
	{
		const TSharedPtr<FJsonObject>* UserParams = nullptr;
		if (Input->TryGetObjectField(TEXT("user_parameters"), UserParams) && UserParams && UserParams->IsValid())
		{
			if (!FVFXForgeNiagaraLookdevCapture::ApplyUserParameterOverrides(*System, *Comp.Get(), *UserParams, TransientTextures, ErrCode, ErrMsg))
			{
				OutResult = MakeProbeError(ErrCode, ErrMsg);
				return false;
			}
		}
	}

	if (OwnedPreview.IsValid())
	{
		OwnedPreview->AddComponent(Comp.Get(), FTransform::Identity);
	}
	else
	{
		Comp->RegisterComponentWithWorld(SimWorld);
		bRegistered = true;
	}
	SimWorld->SendAllEndOfFrameUpdates();
	Comp->Activate(true);

	const double Deadline = StartedAt + 180.0;
	if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), WarmupTicks, Dt, Deadline, ErrCode, ErrMsg))
	{
		OutResult = MakeProbeError(ErrCode, ErrMsg);
		return false;
	}

	TStrongObjectPtr<UNiagaraSimCache> CacheT0;
	if (!CaptureSingleSimCacheFrame(*Comp.Get(), CacheT0) || !CacheT0.IsValid())
	{
		OutResult = MakeProbeError(TEXT("SIMCACHE_CAPTURE_FAILED"), TEXT("UNiagaraSimCache::WriteFrame failed at baseline frame."));
		return false;
	}

	FVector ExpectedFlowDir = FVector::ZeroVector;
	bool bHasExpectedFlowDir = false;
	if (TryReadJsonVec3(Input, TEXT("expected_flow_direction"), ExpectedFlowDir))
	{
		ExpectedFlowDir = ExpectedFlowDir.GetSafeNormal();
		bHasExpectedFlowDir = !ExpectedFlowDir.IsNearlyZero();
	}
	const bool bHasMinValidZ = Input->HasField(TEXT("min_valid_z"));
	double MinValidZ = -1e9;
	if (bHasMinValidZ) Input->TryGetNumberField(TEXT("min_valid_z"), MinValidZ);

	struct FEmitterExtracted
	{
		FString Name;
		int32 AliveCount = 0;
		TArray<FVector> Positions;
		TArray<FVector> Velocities;
		TArray<FLinearColor> Colors;
		TArray<FVector2D> SpriteSizes;
		TArray<float> Ages;
		TArray<float> Lifetimes;
		FBox Bounds = FBox(EForceInit::ForceInit);
	};

	TArray<FEmitterExtracted> Extracted;
	FBox UnionBounds(EForceInit::ForceInit);
	int64 TotalAliveParticles = 0;
	TArray<double> AllSpeedsCms;
	TArray<double> AllSpriteDiamsCm;
	TArray<FVector> AllFinitePositions;
	TArray<FVector> AllAlignedVelocities;
	FVector SumPositions = FVector::ZeroVector;
	FVector SumVelocities = FVector::ZeroVector;
	int64 FiniteVelCount = 0;

	for (const FName& EmFName : CacheT0->GetEmitterNames())
	{
		const int32 EmIdx = CacheT0->GetEmitterIndex(EmFName);
		if (EmIdx == INDEX_NONE) continue;
		const int32 Count = CacheT0->GetEmitterNumInstances(EmIdx, 0);
		FEmitterExtracted E;
		E.Name = EmFName.ToString();
		E.AliveCount = Count;
		if (Count > 0)
		{
			CacheT0->ReadPositionAttribute(E.Positions, FName(TEXT("Position")), EmFName, true, 0);
			CacheT0->ReadVectorAttribute(E.Velocities, FName(TEXT("Velocity")), EmFName, 0);
			CacheT0->ReadColorAttribute(E.Colors, FName(TEXT("Color")), EmFName, 0);
			CacheT0->ReadVector2Attribute(E.SpriteSizes, FName(TEXT("SpriteSize")), EmFName, 0);
			CacheT0->ReadFloatAttribute(E.Ages, FName(TEXT("Age")), EmFName, 0);
			CacheT0->ReadFloatAttribute(E.Lifetimes, FName(TEXT("Lifetime")), EmFName, 0);

			for (int32 i = 0; i < E.Positions.Num(); ++i)
			{
				const FVector& P = E.Positions[i];
				if (FMath::IsFinite(P.X) && FMath::IsFinite(P.Y) && FMath::IsFinite(P.Z))
				{
					E.Bounds += P;
					UnionBounds += P;
					AllFinitePositions.Add(P);
					SumPositions += P;
					const FVector V = (E.Velocities.IsValidIndex(i)
						&& FMath::IsFinite(E.Velocities[i].X)
						&& FMath::IsFinite(E.Velocities[i].Y)
						&& FMath::IsFinite(E.Velocities[i].Z))
						? E.Velocities[i]
						: FVector::ZeroVector;
					AllAlignedVelocities.Add(V);
				}
			}
			for (const FVector& V : E.Velocities)
			{
				if (FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z))
				{
					AllSpeedsCms.Add(V.Size());
					SumVelocities += V;
					++FiniteVelCount;
				}
			}
			for (const FVector2D& Sz : E.SpriteSizes)
			{
				if (FMath::IsFinite(Sz.X) && FMath::IsFinite(Sz.Y))
				{
					AllSpriteDiamsCm.Add(0.5 * (FMath::Abs(Sz.X) + FMath::Abs(Sz.Y)));
				}
			}
		}
		TotalAliveParticles += Count;
		Extracted.Add(MoveTemp(E));
	}

	if (!UnionBounds.IsValid)
	{
		UnionBounds = FBox(FVector(-100.0, -100.0, -100.0), FVector(100.0, 100.0, 100.0));
	}

	// 1. Per-Emitter Diagnostic Summary
	TArray<TSharedPtr<FJsonValue>> EmittersJson;
	for (const FEmitterExtracted& E : Extracted)
	{
		TSharedRef<FJsonObject> EJ = MakeShared<FJsonObject>();
		EJ->SetStringField(TEXT("emitter_name"), E.Name);
		EJ->SetNumberField(TEXT("alive_count"), E.AliveCount);

		TArray<double> Speeds;
		TArray<double> Zs;
		int32 ReverseCount = 0;
		int32 BelowMinZCount = 0;
		for (int32 i = 0; i < E.Positions.Num(); ++i)
		{
			const FVector& P = E.Positions[i];
			if (FMath::IsFinite(P.Z))
			{
				Zs.Add(P.Z);
				if (bHasMinValidZ && P.Z < MinValidZ) ++BelowMinZCount;
			}
			if (E.Velocities.IsValidIndex(i))
			{
				const FVector& V = E.Velocities[i];
				if (FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z))
				{
					Speeds.Add(V.Size());
					if (bHasExpectedFlowDir && FVector::DotProduct(V, ExpectedFlowDir) < -5.0)
					{
						++ReverseCount;
					}
				}
			}
		}
		Speeds.Sort();
		Zs.Sort();
		EJ->SetNumberField(TEXT("speed_p10_cms"), PercentileSorted(Speeds, 0.10));
		EJ->SetNumberField(TEXT("speed_p50_cms"), PercentileSorted(Speeds, 0.50));
		EJ->SetNumberField(TEXT("speed_p90_cms"), PercentileSorted(Speeds, 0.90));
		EJ->SetNumberField(TEXT("speed_p99_cms"), PercentileSorted(Speeds, 0.99));
		EJ->SetNumberField(TEXT("z_p10"), PercentileSorted(Zs, 0.10));
		EJ->SetNumberField(TEXT("z_p50"), PercentileSorted(Zs, 0.50));
		EJ->SetNumberField(TEXT("z_p90"), PercentileSorted(Zs, 0.90));
		EJ->SetNumberField(TEXT("reverse_flow_fraction"), E.AliveCount > 0 ? static_cast<double>(ReverseCount) / E.AliveCount : 0.0);
		EJ->SetNumberField(TEXT("below_min_z_fraction"), E.AliveCount > 0 ? static_cast<double>(BelowMinZCount) / E.AliveCount : 0.0);
		EmittersJson.Add(MakeShared<FJsonValueObject>(EJ));
	}

	// 2. Spatial Occupancy & Empty-Bin / Interior Hole Cavitation Grid
	FBox OccBox = UnionBounds;
	FVector CustomMin, CustomMax;
	if (TryReadJsonVec3(Input, TEXT("occupancy_bounds_min"), CustomMin)
		&& TryReadJsonVec3(Input, TEXT("occupancy_bounds_max"), CustomMax)
		&& (CustomMax.X > CustomMin.X || CustomMax.Y > CustomMin.Y || CustomMax.Z > CustomMin.Z))
	{
		OccBox = FBox(CustomMin, CustomMax);
	}

	const int32 TotalOccBins = GridNX * GridNY * GridNZ;
	TArray<int32> OccCounts;
	OccCounts.Init(0, TotalOccBins);
	const FVector OccSpan = (OccBox.Max - OccBox.Min).ComponentMax(FVector(1e-3, 1e-3, 1e-3));

	for (const FVector& P : AllFinitePositions)
	{
		double u = 0.0, v = 0.0, w = 0.0;
		if (OccupancyPlane.Equals(TEXT("XZ"), ESearchCase::IgnoreCase))
		{
			u = (P.X - OccBox.Min.X) / FMath::Max(1e-3, OccBox.Max.X - OccBox.Min.X);
			v = (P.Z - OccBox.Min.Z) / FMath::Max(1e-3, OccBox.Max.Z - OccBox.Min.Z);
			w = (P.Y - OccBox.Min.Y) / FMath::Max(1e-3, OccBox.Max.Y - OccBox.Min.Y);
		}
		else if (OccupancyPlane.Equals(TEXT("YZ"), ESearchCase::IgnoreCase))
		{
			u = (P.Y - OccBox.Min.Y) / FMath::Max(1e-3, OccBox.Max.Y - OccBox.Min.Y);
			v = (P.Z - OccBox.Min.Z) / FMath::Max(1e-3, OccBox.Max.Z - OccBox.Min.Z);
			w = (P.X - OccBox.Min.X) / FMath::Max(1e-3, OccBox.Max.X - OccBox.Min.X);
		}
		else
		{
			u = (P.X - OccBox.Min.X) / OccSpan.X;
			v = (P.Y - OccBox.Min.Y) / OccSpan.Y;
			w = (P.Z - OccBox.Min.Z) / OccSpan.Z;
		}
		if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0 || (GridNZ > 1 && (w < 0.0 || w > 1.0)))
		{
			continue;
		}
		const int32 ix = FMath::Clamp(FMath::FloorToInt(u * GridNX), 0, GridNX - 1);
		const int32 iy = FMath::Clamp(FMath::FloorToInt(v * GridNY), 0, GridNY - 1);
		const int32 iz = GridNZ > 1 ? FMath::Clamp(FMath::FloorToInt(w * GridNZ), 0, GridNZ - 1) : 0;
		++OccCounts[(iz * GridNY + iy) * GridNX + ix];
	}

	int32 OccupiedBins = 0;
	int32 InteriorHoleBins = 0;
	for (int32 iz = 0; iz < GridNZ; ++iz)
	{
		for (int32 iy = 0; iy < GridNY; ++iy)
		{
			for (int32 ix = 0; ix < GridNX; ++ix)
			{
				const int32 C = OccCounts[(iz * GridNY + iy) * GridNX + ix];
				if (C > 0)
				{
					++OccupiedBins;
				}
				else if (ix > 0 && ix + 1 < GridNX && iy > 0 && iy + 1 < GridNY)
				{
					int32 OccNeighbors = 0;
					if (OccCounts[(iz * GridNY + iy) * GridNX + (ix - 1)] > 0) ++OccNeighbors;
					if (OccCounts[(iz * GridNY + iy) * GridNX + (ix + 1)] > 0) ++OccNeighbors;
					if (OccCounts[(iz * GridNY + (iy - 1)) * GridNX + ix] > 0) ++OccNeighbors;
					if (OccCounts[(iz * GridNY + (iy + 1)) * GridNX + ix] > 0) ++OccNeighbors;
					if (OccNeighbors >= 3)
					{
						++InteriorHoleBins;
					}
				}
			}
		}
	}

	TSharedRef<FJsonObject> OccJson = MakeShared<FJsonObject>();
	OccJson->SetStringField(TEXT("plane"), OccupancyPlane);
	OccJson->SetNumberField(TEXT("total_bins"), TotalOccBins);
	OccJson->SetNumberField(TEXT("occupied_bins"), OccupiedBins);
	OccJson->SetNumberField(TEXT("empty_bins"), TotalOccBins - OccupiedBins);
	OccJson->SetNumberField(TEXT("occupied_fraction"), static_cast<double>(OccupiedBins) / FMath::Max(1, TotalOccBins));
	OccJson->SetNumberField(TEXT("empty_fraction"), static_cast<double>(TotalOccBins - OccupiedBins) / FMath::Max(1, TotalOccBins));
	OccJson->SetNumberField(TEXT("interior_cavitation_hole_bins"), InteriorHoleBins);
	OccJson->SetBoolField(TEXT("cavitation_tearing_detected"), InteriorHoleBins > 0);

	// 3. Multi-Emitter Seam Color CIE DeltaE2000 (Split Thresholds: <= 4.5 Single-Medium Continuum vs <= 10.0 Secondary Splash/Foam)
	constexpr int32 SeamNX = 12, SeamNY = 12, SeamNZ = 4;
	constexpr int32 SeamTotalBins = SeamNX * SeamNY * SeamNZ;
	struct FBinColorAcc { FLinearColor Sum = FLinearColor(0, 0, 0, 0); int32 Count = 0; };
	TArray<TArray<FBinColorAcc>> EmitterBinColors;
	EmitterBinColors.SetNum(Extracted.Num());
	const FVector UnionSpan = (UnionBounds.Max - UnionBounds.Min).ComponentMax(FVector(1.0, 1.0, 1.0));

	for (int32 eIdx = 0; eIdx < Extracted.Num(); ++eIdx)
	{
		EmitterBinColors[eIdx].SetNum(SeamTotalBins);
		const FEmitterExtracted& E = Extracted[eIdx];
		if (E.Colors.Num() != E.Positions.Num()) continue;
		for (int32 i = 0; i < E.Positions.Num(); ++i)
		{
			const FVector& P = E.Positions[i];
			const int32 bx = FMath::Clamp(FMath::FloorToInt(((P.X - UnionBounds.Min.X) / UnionSpan.X) * SeamNX), 0, SeamNX - 1);
			const int32 by = FMath::Clamp(FMath::FloorToInt(((P.Y - UnionBounds.Min.Y) / UnionSpan.Y) * SeamNY), 0, SeamNY - 1);
			const int32 bz = FMath::Clamp(FMath::FloorToInt(((P.Z - UnionBounds.Min.Z) / UnionSpan.Z) * SeamNZ), 0, SeamNZ - 1);
			FBinColorAcc& Acc = EmitterBinColors[eIdx][(bz * SeamNY + by) * SeamNX + bx];
			Acc.Sum += E.Colors[i];
			++Acc.Count;
		}
	}

	TArray<TSharedPtr<FJsonValue>> SeamPairsJson;
	double WorstSeamP90De2000 = 0.0;
	for (int32 eA = 0; eA < Extracted.Num(); ++eA)
	{
		for (int32 eB = eA + 1; eB < Extracted.Num(); ++eB)
		{
			TArray<double> BinDeltas;
			for (int32 b = 0; b < SeamTotalBins; ++b)
			{
				const FBinColorAcc& A = EmitterBinColors[eA][b];
				const FBinColorAcc& B = EmitterBinColors[eB][b];
				if (A.Count > 0 && B.Count > 0)
				{
					const FLinearColor MeanA = A.Sum / static_cast<float>(A.Count);
					const FLinearColor MeanB = B.Sum / static_cast<float>(B.Count);
					const double De = ComputeCieDeltaE2000(LinearRgbToCieLabD65(MeanA), LinearRgbToCieLabD65(MeanB));
					BinDeltas.Add(De);
				}
			}
			if (!BinDeltas.IsEmpty())
			{
				BinDeltas.Sort();
				double SumDe = 0.0;
				for (double d : BinDeltas) SumDe += d;
				const double P90De = PercentileSorted(BinDeltas, 0.90);
				WorstSeamP90De2000 = FMath::Max(WorstSeamP90De2000, P90De);

				TSharedRef<FJsonObject> PairJ = MakeShared<FJsonObject>();
				PairJ->SetStringField(TEXT("emitter_a"), Extracted[eA].Name);
				PairJ->SetStringField(TEXT("emitter_b"), Extracted[eB].Name);
				PairJ->SetNumberField(TEXT("overlapping_bins"), BinDeltas.Num());
				PairJ->SetNumberField(TEXT("mean_cie_de2000"), SumDe / BinDeltas.Num());
				PairJ->SetNumberField(TEXT("p90_cie_de2000"), P90De);
				PairJ->SetNumberField(TEXT("max_cie_de2000"), BinDeltas.Last());
				PairJ->SetBoolField(TEXT("continuous_single_medium_pass"), P90De <= 4.5);
				PairJ->SetBoolField(TEXT("secondary_splash_foam_pass"), P90De <= 10.0);
				PairJ->SetBoolField(TEXT("seam_mismatch_warning"), P90De > MaxAllowedSeamDe2000);
				if (P90De > 4.5)
				{
					PairJ->SetStringField(
						TEXT("uv_lag_compensation_hint"),
						TEXT("Apply 1-line analytical UV lag compensation at spawn (0 extra domain-warp calls): spawn_uv = ev_uv - (ev_vg * tau_lag) / L_domain;"));
				}
				SeamPairsJson.Add(MakeShared<FJsonValueObject>(PairJ));
			}
		}
	}

	TSharedRef<FJsonObject> SeamContractJson = MakeShared<FJsonObject>();
	SeamContractJson->SetStringField(TEXT("seam_medium_mode"), bIsSecondarySplash ? TEXT("secondary_splash_foam") : TEXT("continuous_single_medium"));
	SeamContractJson->SetNumberField(TEXT("active_threshold_cie_de2000"), MaxAllowedSeamDe2000);
	SeamContractJson->SetNumberField(TEXT("continuous_single_medium_threshold"), 4.5);
	SeamContractJson->SetNumberField(TEXT("secondary_splash_foam_threshold"), 10.0);
	SeamContractJson->SetNumberField(TEXT("worst_p90_cie_de2000"), WorstSeamP90De2000);
	SeamContractJson->SetBoolField(TEXT("continuous_single_medium_pass"), WorstSeamP90De2000 <= 4.5);
	SeamContractJson->SetBoolField(TEXT("secondary_splash_foam_pass"), WorstSeamP90De2000 <= 10.0);
	SeamContractJson->SetBoolField(TEXT("active_mode_pass"), WorstSeamP90De2000 <= MaxAllowedSeamDe2000);
	SeamContractJson->SetStringField(TEXT("analytical_spawn_uv_lag_formula"), TEXT("ev_uv - (ev_vg * tau_lag) / L_domain"));

	// 3b. Directional Half-Space ROI (Front/Suction vs Rear/Wake split so trough/suction metrics are never diluted 50%)
	const FVector Centroid = AllFinitePositions.Num() > 0
		? (SumPositions / static_cast<double>(AllFinitePositions.Num()))
		: UnionBounds.GetCenter();
	FVector HalfSpaceOrigin = Centroid;
	TryReadJsonVec3(Input, TEXT("half_space_origin"), HalfSpaceOrigin);

	FVector HalfSpaceAxis = FVector::ZeroVector;
	FString AxisSource = TEXT("fallback_plus_x");
	if (TryReadJsonVec3(Input, TEXT("half_space_axis"), HalfSpaceAxis) && !HalfSpaceAxis.GetSafeNormal().IsNearlyZero())
	{
		HalfSpaceAxis = HalfSpaceAxis.GetSafeNormal();
		AxisSource = TEXT("explicit_half_space_axis");
	}
	else if (bHasExpectedFlowDir)
	{
		HalfSpaceAxis = ExpectedFlowDir;
		AxisSource = TEXT("expected_flow_direction");
	}
	else if (FiniteVelCount > 0)
	{
		const FVector MeanVel = SumVelocities / static_cast<double>(FiniteVelCount);
		FVector HorizVel(MeanVel.X, MeanVel.Y, 0.0);
		if (HorizVel.SizeSquared() > 1e-3)
		{
			HalfSpaceAxis = HorizVel.GetSafeNormal();
			AxisSource = TEXT("simcache_mean_horizontal_velocity");
		}
		else if (MeanVel.SizeSquared() > 1e-3)
		{
			HalfSpaceAxis = MeanVel.GetSafeNormal();
			AxisSource = TEXT("simcache_mean_3d_velocity");
		}
	}
	if (HalfSpaceAxis.IsNearlyZero())
	{
		HalfSpaceAxis = FVector(1.0, 0.0, 0.0);
	}

	auto BuildHalfSpaceStats = [&](bool bPositiveSide) -> TSharedRef<FJsonObject>
	{
		TArray<double> Spds, AxialVels, ZVals;
		for (int32 i = 0; i < AllFinitePositions.Num(); ++i)
		{
			const double Proj = FVector::DotProduct(AllFinitePositions[i] - HalfSpaceOrigin, HalfSpaceAxis);
			const bool bMatch = bPositiveSide ? (Proj >= 0.0) : (Proj < 0.0);
			if (!bMatch) continue;
			ZVals.Add(AllFinitePositions[i].Z);
			if (AllAlignedVelocities.IsValidIndex(i))
			{
				Spds.Add(AllAlignedVelocities[i].Size());
				AxialVels.Add(FVector::DotProduct(AllAlignedVelocities[i], HalfSpaceAxis));
			}
		}
		Spds.Sort();
		AxialVels.Sort();
		ZVals.Sort();
		TSharedRef<FJsonObject> HJ = MakeShared<FJsonObject>();
		HJ->SetNumberField(TEXT("particle_count"), ZVals.Num());
		HJ->SetNumberField(TEXT("speed_p10_cms"), PercentileSorted(Spds, 0.10));
		HJ->SetNumberField(TEXT("speed_p50_cms"), PercentileSorted(Spds, 0.50));
		HJ->SetNumberField(TEXT("speed_p90_cms"), PercentileSorted(Spds, 0.90));
		HJ->SetNumberField(TEXT("axial_velocity_p50_cms"), PercentileSorted(AxialVels, 0.50));
		HJ->SetNumberField(TEXT("z_p10"), PercentileSorted(ZVals, 0.10));
		HJ->SetNumberField(TEXT("z_p50"), PercentileSorted(ZVals, 0.50));
		HJ->SetNumberField(TEXT("z_p90"), PercentileSorted(ZVals, 0.90));
		return HJ;
	};

	const TSharedRef<FJsonObject> FrontHalfJson = BuildHalfSpaceStats(true);
	const TSharedRef<FJsonObject> RearHalfJson = BuildHalfSpaceStats(false);
	const double FrontSpdP50 = FrontHalfJson->GetNumberField(TEXT("speed_p50_cms"));
	const double RearSpdP50 = RearHalfJson->GetNumberField(TEXT("speed_p50_cms"));

	TSharedRef<FJsonObject> HalfSpaceRoiJson = MakeShared<FJsonObject>();
	HalfSpaceRoiJson->SetStringField(TEXT("axis_source"), AxisSource);
	HalfSpaceRoiJson->SetObjectField(TEXT("axis"), Vec3ToJson(HalfSpaceAxis));
	HalfSpaceRoiJson->SetObjectField(TEXT("origin"), Vec3ToJson(HalfSpaceOrigin));
	HalfSpaceRoiJson->SetObjectField(TEXT("front_positive_half_space"), FrontHalfJson);
	HalfSpaceRoiJson->SetObjectField(TEXT("rear_negative_half_space"), RearHalfJson);
	HalfSpaceRoiJson->SetNumberField(
		TEXT("front_to_rear_speed_p50_ratio"),
		RearSpdP50 > 1e-6 ? (FrontSpdP50 / RearSpdP50) : 1.0);
	HalfSpaceRoiJson->SetNumberField(
		TEXT("trough_z_p10_delta_cm"),
		FrontHalfJson->GetNumberField(TEXT("z_p10")) - RearHalfJson->GetNumberField(TEXT("z_p10")));

	// 3c. Camera-Projected Component Hierarchy & Multi-Layer Overhang Ratio (z_top - z_under > dz_hollow)
	double DzHollowCm = FMath::Max(8.0, 0.12 * UnionSpan.Z);
	if (Input->HasField(TEXT("overhang_dz_hollow_cm")))
	{
		Input->TryGetNumberField(TEXT("overhang_dz_hollow_cm"), DzHollowCm);
		DzHollowCm = FMath::Max(0.5, DzHollowCm);
	}

	constexpr int32 OverNX = 24, OverNY = 24;
	TArray<TArray<double>> ColumnZs;
	ColumnZs.SetNum(OverNX * OverNY);
	for (const FVector& P : AllFinitePositions)
	{
		const int32 ix = FMath::Clamp(FMath::FloorToInt(((P.X - UnionBounds.Min.X) / UnionSpan.X) * OverNX), 0, OverNX - 1);
		const int32 iy = FMath::Clamp(FMath::FloorToInt(((P.Y - UnionBounds.Min.Y) / UnionSpan.Y) * OverNY), 0, OverNY - 1);
		ColumnZs[iy * OverNX + ix].Add(P.Z);
	}

	int32 OccupiedXYCols = 0;
	int32 HollowTwoLayerCols = 0;
	int32 ThickZSpanCols = 0;
	double MaxHollowGapCm = 0.0;
	for (TArray<double>& Col : ColumnZs)
	{
		if (Col.IsEmpty()) continue;
		++OccupiedXYCols;
		if (Col.Num() >= 2)
		{
			Col.Sort();
			const double SpanZ = Col.Last() - Col[0];
			if (SpanZ > DzHollowCm) ++ThickZSpanCols;

			double BestGap = 0.0;
			for (int32 k = 0; k + 1 < Col.Num(); ++k)
			{
				BestGap = FMath::Max(BestGap, Col[k + 1] - Col[k]);
			}
			MaxHollowGapCm = FMath::Max(MaxHollowGapCm, BestGap);
			if (BestGap > DzHollowCm)
			{
				++HollowTwoLayerCols;
			}
		}
	}

	const double MultiLayerOverhangRatio = OccupiedXYCols > 0
		? static_cast<double>(HollowTwoLayerCols) / static_cast<double>(OccupiedXYCols)
		: 0.0;
	const double ThickZSpanRatio = OccupiedXYCols > 0
		? static_cast<double>(ThickZSpanCols) / static_cast<double>(OccupiedXYCols)
		: 0.0;

	FVector PrimaryCamForward = FVector(0.72, 0.25, -0.65).GetSafeNormal();
	FString CamForwardSource = TEXT("default_oblique_40deg");
	if (TryReadJsonVec3(Input, TEXT("camera_forward"), PrimaryCamForward) && !PrimaryCamForward.GetSafeNormal().IsNearlyZero())
	{
		PrimaryCamForward = PrimaryCamForward.GetSafeNormal();
		CamForwardSource = TEXT("explicit_camera_forward");
	}
	else if (EditorWorld && Input->HasField(TEXT("camera_actor_name")))
	{
		FString CamActorName;
		if (Input->TryGetStringField(TEXT("camera_actor_name"), CamActorName) && !CamActorName.IsEmpty())
		{
			for (TActorIterator<AActor> It(EditorWorld); It; ++It)
			{
				AActor* Act = *It;
				if (Act && (Act->GetName().Equals(CamActorName, ESearchCase::IgnoreCase) || Act->GetActorLabel().Equals(CamActorName, ESearchCase::IgnoreCase)))
				{
					PrimaryCamForward = Act->GetActorForwardVector().GetSafeNormal();
					CamForwardSource = FString::Printf(TEXT("actor:%s"), *CamActorName);
					break;
				}
			}
		}
	}

	constexpr int32 ProjGridN = 28;
	const FProjectedHierarchyStats TopDownView = AnalyzeViewProjection(
		AllFinitePositions, UnionBounds.GetCenter(), FVector(0.0, 0.0, -1.0), ProjGridN, DzHollowCm);
	const FProjectedHierarchyStats ObliqueCamView = AnalyzeViewProjection(
		AllFinitePositions, UnionBounds.GetCenter(), PrimaryCamForward, ProjGridN, DzHollowCm);

	const bool bTopDownCollapseWarning =
		(ObliqueCamView.RidgeCoreComponents > TopDownView.RidgeCoreComponents)
		|| (ObliqueCamView.SilhouetteComponents > TopDownView.SilhouetteComponents)
		|| (ObliqueCamView.RayMultiLayerOverlapRatio > 0.08 && MultiLayerOverhangRatio < 0.02);

	TSharedRef<FJsonObject> TopDownViewJson = MakeShared<FJsonObject>();
	TopDownViewJson->SetNumberField(TEXT("occupied_cells"), TopDownView.OccupiedCells);
	TopDownViewJson->SetNumberField(TEXT("silhouette_components"), TopDownView.SilhouetteComponents);
	TopDownViewJson->SetNumberField(TEXT("ridge_core_components"), TopDownView.RidgeCoreComponents);
	TopDownViewJson->SetNumberField(TEXT("ray_multi_layer_overlap_ratio"), TopDownView.RayMultiLayerOverlapRatio);

	TSharedRef<FJsonObject> PrimaryCamViewJson = MakeShared<FJsonObject>();
	PrimaryCamViewJson->SetStringField(TEXT("camera_forward_source"), CamForwardSource);
	PrimaryCamViewJson->SetObjectField(TEXT("camera_forward"), Vec3ToJson(PrimaryCamForward));
	PrimaryCamViewJson->SetNumberField(TEXT("occupied_cells"), ObliqueCamView.OccupiedCells);
	PrimaryCamViewJson->SetNumberField(TEXT("silhouette_components"), ObliqueCamView.SilhouetteComponents);
	PrimaryCamViewJson->SetNumberField(TEXT("ridge_core_components"), ObliqueCamView.RidgeCoreComponents);
	PrimaryCamViewJson->SetNumberField(TEXT("ray_multi_layer_overlap_ratio"), ObliqueCamView.RayMultiLayerOverlapRatio);

	TSharedRef<FJsonObject> HierarchyOverhangJson = MakeShared<FJsonObject>();
	HierarchyOverhangJson->SetNumberField(TEXT("dz_hollow_cm"), DzHollowCm);
	HierarchyOverhangJson->SetNumberField(TEXT("occupied_xy_columns"), OccupiedXYCols);
	HierarchyOverhangJson->SetNumberField(TEXT("hollow_two_layer_columns"), HollowTwoLayerCols);
	HierarchyOverhangJson->SetNumberField(TEXT("multi_layer_overhang_ratio"), MultiLayerOverhangRatio);
	HierarchyOverhangJson->SetNumberField(TEXT("thick_z_span_ratio"), ThickZSpanRatio);
	HierarchyOverhangJson->SetNumberField(TEXT("max_observed_hollow_gap_cm"), MaxHollowGapCm);
	HierarchyOverhangJson->SetObjectField(TEXT("top_down_projection"), TopDownViewJson);
	HierarchyOverhangJson->SetObjectField(TEXT("primary_camera_projection"), PrimaryCamViewJson);
	HierarchyOverhangJson->SetBoolField(TEXT("single_valued_heightfield_collapse_warning"), bTopDownCollapseWarning);
	if (bTopDownCollapseWarning)
	{
		HierarchyOverhangJson->SetStringField(
			TEXT("diagnostic_note"),
			TEXT("3D masses appear separated/layered along oblique camera view but flatten/merge into a single-valued heightfield ramp z=f(x,y) from Top-Down (low true hollow 2-layer overhang z_top - z_under > dz_hollow)."));
	}

	// 4. Cross-Check SimCache Physical Velocity vs Screen Optical Flow (Aperture Trap Detector)
	AllSpeedsCms.Sort();
	AllSpriteDiamsCm.Sort();
	const double PhysSpeedP50Cms = PercentileSorted(AllSpeedsCms, 0.50);
	const double PhysSpeedP90Cms = PercentileSorted(AllSpeedsCms, 0.90);
	const double MeanSpriteDiamCm = PercentileSorted(AllSpriteDiamsCm, 0.50);
	const double DomainAreaCm2 = FMath::Max(1.0, UnionSpan.X * UnionSpan.Y);
	const double EstSpacingCm = TotalAliveParticles > 1 ? FMath::Sqrt(DomainAreaCm2 / static_cast<double>(TotalAliveParticles)) : 100.0;
	const double SpriteOverlapRatio = EstSpacingCm > 1e-3 ? (MeanSpriteDiamCm / EstSpacingCm) : 0.0;

	double OpticalFlowP50PxSec = 0.0;
	double ProjectedPhysSpeedP50PxSec = 0.0;
	bool bOpticalMeasured = false;

	if (Input->HasField(TEXT("external_optical_flow_px_per_sec")))
	{
		Input->TryGetNumberField(TEXT("external_optical_flow_px_per_sec"), OpticalFlowP50PxSec);
		bOpticalMeasured = true;
	}

	const bool bCanRenderHardware = FApp::CanEverRender() && GDynamicRHI && !FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase);
	if (bCheckOpticalAperture && bCanRenderHardware)
	{
		constexpr int32 CapW = 960, CapH = 540;
		TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
			SimWorld, CapW, CapH, RTF_RGBA16f, FLinearColor::Black, false));
		TStrongObjectPtr<USceneCaptureComponent2D> CapComp(NewObject<USceneCaptureComponent2D>(SimWorld, NAME_None, RF_Transient));
		if (RT.IsValid() && CapComp.IsValid())
		{
			const FVector Center = UnionBounds.GetCenter();
			const double Radius = FMath::Max(120.0, UnionBounds.GetExtent().Size() * 1.6);
			const FVector CamPos = Center + FVector(-Radius, 0.0, Radius * 0.45);
			const FRotator CamRot = (Center - CamPos).Rotation();

			CapComp->TextureTarget = RT.Get();
			CapComp->ProjectionType = ECameraProjectionMode::Perspective;
			CapComp->FOVAngle = 60.0f;
			CapComp->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
			CapComp->bCaptureEveryFrame = false;
			CapComp->bCaptureOnMovement = false;
			CapComp->ShowFlags.SetMotionBlur(false);
			CapComp->ShowFlags.SetTemporalAA(false);
			CapComp->ShowFlags.SetAntiAliasing(false);
			CapComp->SetWorldLocationAndRotation(CamPos, CamRot);

			if (OwnedPreview.IsValid()) OwnedPreview->AddComponent(CapComp.Get(), CapComp->GetComponentTransform());
			else CapComp->RegisterComponentWithWorld(SimWorld);
			SimWorld->SendAllEndOfFrameUpdates();

			const FVector CamFwd = CamRot.Vector();
			const FVector CamRight = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Y);
			const FVector CamUp = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Z);
			const double FocalPx = (0.5 * CapW) / FMath::Tan(FMath::DegreesToRadians(0.5 * CapComp->FOVAngle));

			TArray<double> ProjSpeedsPx;
			for (const FEmitterExtracted& E : Extracted)
			{
				for (int32 i = 0; i < E.Positions.Num() && i < E.Velocities.Num(); ++i)
				{
					const FVector Rel = E.Positions[i] - CamPos;
					const double Depth = FVector::DotProduct(Rel, CamFwd);
					if (Depth <= 10.0) continue;
					const double VxCam = FVector::DotProduct(E.Velocities[i], CamRight);
					const double VyCam = FVector::DotProduct(E.Velocities[i], CamUp);
					const double PxPerSec = (FMath::Sqrt(VxCam * VxCam + VyCam * VyCam) * FocalPx) / Depth;
					if (FMath::IsFinite(PxPerSec)) ProjSpeedsPx.Add(PxPerSec);
				}
			}
			ProjSpeedsPx.Sort();
			ProjectedPhysSpeedP50PxSec = PercentileSorted(ProjSpeedsPx, 0.50);

			TArray<FLinearColor> Pix0, Pix1;
			CapComp->CaptureScene();
			FlushRenderingCommands();
			if (FTextureRenderTargetResource* Res0 = RT->GameThread_GetRenderTargetResource())
			{
				Res0->ReadLinearColorPixels(Pix0);
			}

			if (FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), 1, Dt, Deadline, ErrCode, ErrMsg))
			{
				CapComp->CaptureScene();
				FlushRenderingCommands();
				if (FTextureRenderTargetResource* Res1 = RT->GameThread_GetRenderTargetResource())
				{
					Res1->ReadLinearColorPixels(Pix1);
				}
				if (!bOpticalMeasured && Pix0.Num() == CapW * CapH && Pix1.Num() == CapW * CapH)
				{
					OpticalFlowP50PxSec = EstimateLucasKanadeFlowP50(Pix0, Pix1, CapW, CapH, Dt);
					bOpticalMeasured = true;
				}
			}

			CapComp->TextureTarget = nullptr;
			if (OwnedPreview.IsValid()) OwnedPreview->RemoveComponent(CapComp.Get());
			else CapComp->UnregisterComponent();
		}
	}

	const double OpticalToPhysicalRatio = ProjectedPhysSpeedP50PxSec > 1e-3
		? (OpticalFlowP50PxSec / ProjectedPhysSpeedP50PxSec)
		: 1.0;

	bool bCrossIterDivergence = false;
	if (Input->HasField(TEXT("previous_simcache_speed_p50_cms")) && Input->HasField(TEXT("previous_optical_flow_px_per_sec")))
	{
		double PrevPhys = 0.0, PrevOpt = 0.0;
		Input->TryGetNumberField(TEXT("previous_simcache_speed_p50_cms"), PrevPhys);
		Input->TryGetNumberField(TEXT("previous_optical_flow_px_per_sec"), PrevOpt);
		if (PrevPhys > 1.0 && PhysSpeedP50Cms > PrevPhys * 1.12 && OpticalFlowP50PxSec <= PrevOpt * 1.02)
		{
			bCrossIterDivergence = true;
		}
	}

	const bool bApertureTrapDetected = bOpticalMeasured && (
		bCrossIterDivergence
		|| (ProjectedPhysSpeedP50PxSec >= 20.0 && OpticalToPhysicalRatio < 0.28)
		|| (PhysSpeedP50Cms >= 25.0 && SpriteOverlapRatio > 2.8 && OpticalToPhysicalRatio < 0.40));

	TSharedRef<FJsonObject> ApertureJson = MakeShared<FJsonObject>();
	ApertureJson->SetBoolField(TEXT("optical_flow_measured"), bOpticalMeasured);
	ApertureJson->SetNumberField(TEXT("simcache_physical_speed_p50_cms"), PhysSpeedP50Cms);
	ApertureJson->SetNumberField(TEXT("simcache_physical_speed_p90_cms"), PhysSpeedP90Cms);
	ApertureJson->SetNumberField(TEXT("projected_physical_speed_p50_px_per_sec"), ProjectedPhysSpeedP50PxSec);
	ApertureJson->SetNumberField(TEXT("screen_optical_flow_p50_px_per_sec"), OpticalFlowP50PxSec);
	ApertureJson->SetNumberField(TEXT("optical_to_physical_ratio"), OpticalToPhysicalRatio);
	ApertureJson->SetNumberField(TEXT("median_sprite_diameter_cm"), MeanSpriteDiamCm);
	ApertureJson->SetNumberField(TEXT("estimated_particle_spacing_cm"), EstSpacingCm);
	ApertureJson->SetNumberField(TEXT("sprite_overlap_ratio"), SpriteOverlapRatio);
	ApertureJson->SetBoolField(TEXT("aperture_trap_warning"), bApertureTrapDetected);
	if (bApertureTrapDetected)
	{
		ApertureJson->SetStringField(
			TEXT("diagnostic_warning"),
			TEXT("APERTURE_TRAP_DETECTED: Physical SimCache particle velocity is active/rising while screen optical flow is saturated/low (particles sliding along iso-color contours or oversized surface sprites smearing micro-contrast). DO NOT increase physical curl/vortex forces further (risk of FLIP/PBD core cavitation). Stratify sprites instead: keep wide base sprites at the floor for coverage and add crisp small top-surface particles to carry visible micro-texture and optical flow."));
	}

	// 5. Temporal Autocorrelation across requested time lags (e.g. 10s / 20s / 30s)
	TArray<TSharedPtr<FJsonValue>> AcfJson;
	double MaxMeasuredAcf = 0.0;
	if (!LagSeconds.IsEmpty())
	{
		const TArray<double> BaselineState = BuildSpatialStateVector(*CacheT0.Get(), UnionBounds);
		double CurrentLagCursor = 0.0;
		for (double TargetLag : LagSeconds)
		{
			const double DeltaSec = TargetLag - CurrentLagCursor;
			const int32 StepTicks = FMath::Max(1, FMath::RoundToInt(DeltaSec / Dt));
			if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), StepTicks, Dt, Deadline, ErrCode, ErrMsg))
			{
				OutResult = MakeProbeError(ErrCode, FString::Printf(TEXT("Autocorrelation lag %.2fs failed: %s"), TargetLag, *ErrMsg));
				return false;
			}
			CurrentLagCursor += StepTicks * Dt;

			TStrongObjectPtr<UNiagaraSimCache> LagCache;
			if (CaptureSingleSimCacheFrame(*Comp.Get(), LagCache) && LagCache.IsValid())
			{
				const TArray<double> LagState = BuildSpatialStateVector(*LagCache.Get(), UnionBounds);
				const double R = PearsonCorrelation(BaselineState, LagState);
				MaxMeasuredAcf = FMath::Max(MaxMeasuredAcf, R);

				TSharedRef<FJsonObject> LJ = MakeShared<FJsonObject>();
				LJ->SetNumberField(TEXT("lag_seconds"), CurrentLagCursor);
				LJ->SetNumberField(TEXT("autocorrelation_r"), R);
				LJ->SetBoolField(TEXT("periodic_warning"), R > MaxAllowedPeriodicAcf);
				AcfJson.Add(MakeShared<FJsonValueObject>(LJ));
			}
		}
	}

	if (System->GetOutermost()->IsDirty() != bDirtyBefore)
	{
		System->GetOutermost()->SetDirtyFlag(bDirtyBefore);
	}

	const bool bOverallProbePass =
		(TotalAliveParticles > 0)
		&& (InteriorHoleBins == 0)
		&& (WorstSeamP90De2000 <= MaxAllowedSeamDe2000)
		&& (LagSeconds.IsEmpty() || MaxMeasuredAcf <= MaxAllowedPeriodicAcf);

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetBoolField(TEXT("simcache_probe_pass"), bOverallProbePass);
	Out->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - StartedAt);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetNumberField(TEXT("total_alive_particles"), static_cast<double>(TotalAliveParticles));
	Out->SetArrayField(TEXT("emitters"), EmittersJson);
	Out->SetObjectField(TEXT("occupancy_audit"), OccJson);
	Out->SetArrayField(TEXT("multi_emitter_seam_cie_de2000"), SeamPairsJson);
	Out->SetObjectField(TEXT("seam_color_contract"), SeamContractJson);
	Out->SetNumberField(TEXT("worst_seam_p90_cie_de2000"), WorstSeamP90De2000);
	Out->SetObjectField(TEXT("directional_half_space_roi"), HalfSpaceRoiJson);
	Out->SetObjectField(TEXT("camera_hierarchy_and_overhang_audit"), HierarchyOverhangJson);
	Out->SetArrayField(TEXT("temporal_autocorrelation"), AcfJson);
	Out->SetBoolField(TEXT("mechanical_periodicity_detected"), !LagSeconds.IsEmpty() && MaxMeasuredAcf > MaxAllowedPeriodicAcf);
	Out->SetObjectField(TEXT("aperture_trap_audit"), ApertureJson);
	Out->SetBoolField(TEXT("package_dirty_preserved"), System->GetOutermost()->IsDirty() == bDirtyBefore);
	OutResult = Out;
	return true;
}
