#include "VFXForgeNiagaraHlslPhysicsLinter.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Regex.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSystem.h"
#include "UObject/UnrealType.h"

namespace
{
TSharedRef<FJsonObject> MakeLintError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

struct FLintFinding
{
	FString RuleId;
	FString Severity; // "ERROR" | "WARNING"
	FString SourceName;
	int32 LineNumber = 0;
	FString Snippet;
	FString Message;
	FString ProvenFix;
};

FString StripHlslCommentsPreserveNewlines(const FString& Raw)
{
	FString Out;
	Out.Reserve(Raw.Len());
	int32 i = 0;
	const int32 N = Raw.Len();
	while (i < N)
	{
		if (i + 1 < N && Raw[i] == '/' && Raw[i + 1] == '/')
		{
			i += 2;
			while (i < N && Raw[i] != '\n') ++i;
			continue;
		}
		if (i + 1 < N && Raw[i] == '/' && Raw[i + 1] == '*')
		{
			i += 2;
			while (i + 1 < N && !(Raw[i] == '*' && Raw[i + 1] == '/'))
			{
				if (Raw[i] == '\n') Out.AppendChar('\n');
				++i;
			}
			i += 2;
			continue;
		}
		Out.AppendChar(Raw[i]);
		++i;
	}
	return Out;
}

bool RegexMatches(const FString& Text, const FString& PatternStr)
{
	const FRegexPattern Pat(PatternStr);
	FRegexMatcher Matcher(Pat, Text);
	return Matcher.FindNext();
}

void AuditCommentConstantDrift(
	const FString& SourceLabel,
	const FString& RawCode,
	const FString& CleanCode,
	TArray<FLintFinding>& OutFindings)
{
	struct FDocSpec
	{
		double Value = 0.0;
		int32 LineNo = 1;
	};
	TMap<FString, FDocSpec> DocSpecs;

	TArray<FString> RawLines;
	RawCode.ParseIntoArrayLines(RawLines, false);

	const FRegexPattern DocPat(TEXT("([A-Za-z_][A-Za-z0-9_]{2,})\\s*=\\s*([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)f?\\b"));
	bool bInBlock = false;
	for (int32 idx = 0; idx < RawLines.Num(); ++idx)
	{
		FString Cur = RawLines[idx];
		TArray<FString> Chunks;
		if (bInBlock)
		{
			const int32 EndIdx = Cur.Find(TEXT("*/"), ESearchCase::CaseSensitive);
			if (EndIdx != INDEX_NONE)
			{
				Chunks.Add(Cur.Left(EndIdx));
				Cur = Cur.Mid(EndIdx + 2);
				bInBlock = false;
			}
			else
			{
				Chunks.Add(Cur);
				Cur.Empty();
			}
		}
		int32 StartBlock = INDEX_NONE;
		while ((StartBlock = Cur.Find(TEXT("/*"), ESearchCase::CaseSensitive)) != INDEX_NONE)
		{
			const int32 EndBlock = Cur.Find(TEXT("*/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, StartBlock + 2);
			if (EndBlock != INDEX_NONE)
			{
				Chunks.Add(Cur.Mid(StartBlock + 2, EndBlock - (StartBlock + 2)));
				Cur = Cur.Left(StartBlock) + TEXT(" ") + Cur.Mid(EndBlock + 2);
			}
			else
			{
				Chunks.Add(Cur.Mid(StartBlock + 2));
				Cur = Cur.Left(StartBlock);
				bInBlock = true;
				break;
			}
		}
		const int32 LineComment = Cur.Find(TEXT("//"), ESearchCase::CaseSensitive);
		if (LineComment != INDEX_NONE)
		{
			Chunks.Add(Cur.Mid(LineComment + 2));
		}

		for (const FString& Chunk : Chunks)
		{
			FRegexMatcher M(DocPat, Chunk);
			while (M.FindNext())
			{
				const int32 MatchBegin = M.GetMatchBeginning();
				const int32 MatchEnd = M.GetMatchEnding();
				if (MatchBegin > 0)
				{
					const TCHAR Prev = Chunk[MatchBegin - 1];
					if (Prev == '=' || Prev == '!' || Prev == '<' || Prev == '>') continue;
				}
				if (MatchEnd < Chunk.Len() && Chunk[MatchEnd] == '=') continue;
				// Check for == between ident and number
				const FString Whole = M.GetCaptureGroup(0);
				if (Whole.Contains(TEXT("=="))) continue;

				const FString Ident = M.GetCaptureGroup(1);
				if (Ident.Equals(TEXT("float"), ESearchCase::IgnoreCase)
					|| Ident.Equals(TEXT("int"), ESearchCase::IgnoreCase)
					|| Ident.Equals(TEXT("uint"), ESearchCase::IgnoreCase)
					|| Ident.Equals(TEXT("det"), ESearchCase::IgnoreCase))
				{
					continue;
				}
				const double Val = FCString::Atod(*M.GetCaptureGroup(2));
				if (FMath::IsFinite(Val) && !DocSpecs.Contains(Ident))
				{
					DocSpecs.Add(Ident, FDocSpec{ Val, idx + 1 });
				}
			}
		}
	}

	if (DocSpecs.IsEmpty())
	{
		return;
	}

	TArray<FString> CleanLines;
	CleanCode.ParseIntoArrayLines(CleanLines, false);
	const FRegexPattern AssignPat(TEXT("\\b([A-Za-z_][A-Za-z0-9_]{2,})\\s*=\\s*([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)f?\\s*;"));

	for (int32 idx = 0; idx < CleanLines.Num(); ++idx)
	{
		const FString& CLine = CleanLines[idx];
		FRegexMatcher M(AssignPat, CLine);
		while (M.FindNext())
		{
			if (M.GetCaptureGroup(0).Contains(TEXT("=="))) continue;
			const FString Ident = M.GetCaptureGroup(1);
			const FDocSpec* Spec = DocSpecs.Find(Ident);
			if (!Spec) continue;

			const double BodyVal = FCString::Atod(*M.GetCaptureGroup(2));
			const double Tol = FMath::Max(1e-5, 1e-3 * FMath::Max(FMath::Abs(Spec->Value), FMath::Abs(BodyVal)));
			if (FMath::Abs(Spec->Value - BodyVal) > Tol)
			{
				FLintFinding F;
				F.RuleId = TEXT("HLSL_DOC_001_COMMENT_CONSTANT_DRIFT");
				F.Severity = TEXT("WARNING");
				F.SourceName = SourceLabel;
				F.LineNumber = idx + 1;
				F.Snippet = CLine.TrimStartAndEnd().Left(140);
				F.Message = FString::Printf(
					TEXT("Comment/header at line %d documents `%s = %.4g`, but HLSL body assigns `%s = %.4g`."),
					Spec->LineNo, *Ident, Spec->Value, *Ident, BodyVal);
				F.ProvenFix = FString::Printf(TEXT("Synchronize header comment and code literal for `%s` so parameter audits never read stale documentation."), *Ident);
				OutFindings.Add(MoveTemp(F));
			}
		}
	}
}

// Fast deterministic 3D Simplex Noise + Analytical Gradient (SNOISE3_GRAD) supporting both C^3 0.5 and Ashima mod289 0.6 kernels
struct FSimplex3Grad
{
	static FORCEINLINE int32 FastFloor(double x)
	{
		const int32 xi = static_cast<int32>(x);
		return x < xi ? xi - 1 : xi;
	}

	static FORCEINLINE uint32 Hash3(int32 x, int32 y, int32 z)
	{
		uint32 h = static_cast<uint32>(x) * 374761393u + static_cast<uint32>(y) * 668265263u + static_cast<uint32>(z) * 2147483647u;
		h = (h ^ (h >> 13)) * 1274126177u;
		return h ^ (h >> 16);
	}

	static FORCEINLINE FVector Grad3Pcg(uint32 h)
	{
		static const FVector Grads[12] = {
			FVector(1,1,0), FVector(-1,1,0), FVector(1,-1,0), FVector(-1,-1,0),
			FVector(1,0,1), FVector(-1,0,1), FVector(1,0,-1), FVector(-1,0,-1),
			FVector(0,1,1), FVector(0,-1,1), FVector(0,1,-1), FVector(0,-1,-1)
		};
		return Grads[h % 12];
	}

	static FORCEINLINE double Mod289(double x)
	{
		return x - FMath::FloorToDouble(x * (1.0 / 289.0)) * 289.0;
	}

	static FORCEINLINE double Permute289(double x)
	{
		return Mod289(((x * 34.0) + 1.0) * x);
	}

	static FORCEINLINE FVector Grad3Ashima(int32 ix, int32 iy, int32 iz)
	{
		const double p = Permute289(Permute289(Permute289(Mod289(iz)) + Mod289(iy)) + Mod289(ix));
		constexpr double NsZ = 0.142857142857;
		constexpr double NsX = 2.0 * NsZ;
		constexpr double NsY = 0.5 * NsZ - 1.0;

		const double j = p - 49.0 * FMath::FloorToDouble(p * NsZ * NsZ);
		const double x_ = FMath::FloorToDouble(j * NsZ);
		const double y_ = FMath::FloorToDouble(j - 7.0 * x_);
		const double x = x_ * NsX + NsY;
		const double y = y_ * NsX + NsY;
		const double h = 1.0 - FMath::Abs(x) - FMath::Abs(y);

		const double sx = FMath::FloorToDouble(x) * 2.0 + 1.0;
		const double sy = FMath::FloorToDouble(y) * 2.0 + 1.0;
		const double sh = (h <= 0.0) ? -1.0 : 0.0;

		const FVector g(x + sx * sh, y + sy * sh, h);
		const double norm = 1.79284291400159 - 0.85373472095314 * g.SizeSquared();
		return g * norm;
	}

	static double Eval(const FVector& P, FVector& OutGrad, bool bAshima0p6 = false)
	{
		constexpr double F3 = 1.0 / 3.0;
		constexpr double G3 = 1.0 / 6.0;

		const double s = (P.X + P.Y + P.Z) * F3;
		const int32 i = FastFloor(P.X + s);
		const int32 j = FastFloor(P.Y + s);
		const int32 k = FastFloor(P.Z + s);

		const double t = (i + j + k) * G3;
		const FVector X0(P.X - (i - t), P.Y - (j - t), P.Z - (k - t));

		int32 i1, j1, k1, i2, j2, k2;
		if (X0.X >= X0.Y)
		{
			if (X0.Y >= X0.Z)      { i1=1; j1=0; k1=0; i2=1; j2=1; k2=0; }
			else if (X0.X >= X0.Z) { i1=1; j1=0; k1=0; i2=1; j2=0; k2=1; }
			else                   { i1=0; j1=0; k1=1; i2=1; j2=0; k2=1; }
		}
		else
		{
			if (X0.Y < X0.Z)       { i1=0; j1=0; k1=1; i2=0; j2=1; k2=1; }
			else if (X0.X < X0.Z)  { i1=0; j1=1; k1=0; i2=0; j2=1; k2=1; }
			else                   { i1=0; j1=1; k1=0; i2=1; j2=1; k2=0; }
		}

		const FVector Corners[4] = {
			X0,
			FVector(X0.X - i1 + G3, X0.Y - j1 + G3, X0.Z - k1 + G3),
			FVector(X0.X - i2 + 2.0 * G3, X0.Y - j2 + 2.0 * G3, X0.Z - k2 + 2.0 * G3),
			FVector(X0.X - 1.0 + 3.0 * G3, X0.Y - 1.0 + 3.0 * G3, X0.Z - 1.0 + 3.0 * G3)
		};
		const FVector Grads[4] = {
			bAshima0p6 ? Grad3Ashima(i, j, k) : Grad3Pcg(Hash3(i, j, k)),
			bAshima0p6 ? Grad3Ashima(i + i1, j + j1, k + k1) : Grad3Pcg(Hash3(i + i1, j + j1, k + k1)),
			bAshima0p6 ? Grad3Ashima(i + i2, j + j2, k + k2) : Grad3Pcg(Hash3(i + i2, j + j2, k + k2)),
			bAshima0p6 ? Grad3Ashima(i + 1, j + 1, k + 1) : Grad3Pcg(Hash3(i + 1, j + 1, k + 1))
		};

		const double R2Cutoff = bAshima0p6 ? 0.6 : 0.5;
		const double NormScale = bAshima0p6 ? 42.0 : 52.0;

		double Val = 0.0;
		FVector GradSum = FVector::ZeroVector;
		for (int32 c = 0; c < 4; ++c)
		{
			const double t_c = R2Cutoff - Corners[c].SizeSquared();
			if (t_c > 0.0)
			{
				const double t2 = t_c * t_c;
				const double t4 = t2 * t2;
				const double gdot = FVector::DotProduct(Grads[c], Corners[c]);
				Val += t4 * gdot;
				GradSum += (t4 * Grads[c]) - (8.0 * t2 * t_c * gdot * Corners[c]);
			}
		}
		OutGrad = GradSum * NormScale;
		return Val * NormScale;
	}

	static FVector WarpDisplacement(const FVector& P, double Amp, double Freq, bool bAshima0p6 = false)
	{
		FVector G0, G1, G2;
		const double Wx = Eval(P * Freq + FVector(0.0, 0.0, 0.0), G0, bAshima0p6);
		const double Wy = Eval(P * Freq + FVector(31.416, -17.32, 9.81), G1, bAshima0p6);
		const double Wz = Eval(P * Freq + FVector(-19.13, 42.77, -23.5), G2, bAshima0p6);
		return FVector(Wx, Wy, Wz) * Amp;
	}

	static FVector Curl3(const FVector& P, double Freq, bool bAshima0p6 = false)
	{
		FVector Gx, Gy, Gz;
		Eval(P * Freq + FVector(0.0, 0.0, 0.0), Gx, bAshima0p6);
		Eval(P * Freq + FVector(31.416, -17.32, 9.81), Gy, bAshima0p6);
		Eval(P * Freq + FVector(-19.13, 42.77, -23.5), Gz, bAshima0p6);
		return FVector(
			Gz.Y - Gy.Z,
			Gx.Z - Gz.X,
			Gy.X - Gx.Y) * Freq;
	}
};

void AuditHlslSourceText(
	const FString& SourceLabel,
	const FString& RawCode,
	double OptionalVoxelSize,
	TArray<FLintFinding>& OutFindings)
{
	const FString Clean = StripHlslCommentsPreserveNewlines(RawCode);
	AuditCommentConstantDrift(SourceLabel, RawCode, Clean, OutFindings);

	TArray<FString> Lines;
	Clean.ParseIntoArrayLines(Lines, false);

	const bool bHasSoftClipAnywhere = RegexMatches(Clean, TEXT("\\b(tanh|atan|SoftClip|soft_clip)\\b"))
		|| RegexMatches(Clean, TEXT("/\\s*\\(\\s*1(\\.0f?)?\\s*\\+"));
	const bool bHasStartupAgeRamp =
		(RegexMatches(Clean, TEXT("\\b(SystemAge|EmitterAge|NormalizedAge|SimAge|WarmupRamp|StartupRamp|age_ramp|startup_ramp)\\b"))
			&& RegexMatches(Clean, TEXT("\\b(smoothstep|saturate|clamp|min|lerp)\\b")))
		|| RegexMatches(Clean, TEXT("smoothstep\\s*\\([^;]*\\bAge\\b"));

	bool bHasVerticalPositiveBias = false;
	bool bHasVerticalReturnOrZeroMean = RegexMatches(Clean, TEXT("\\b(return_flow|ReturnFlow|recirc|Recirc|zero_mean|flux)\\b"));
	int32 FirstVortexLine = 0;
	FString FirstVortexSnippet;

	for (int32 idx = 0; idx < Lines.Num(); ++idx)
	{
		const FString Line = Lines[idx].TrimStartAndEnd();
		if (Line.IsEmpty())
		{
			continue;
		}
		const int32 LineNo = idx + 1;

		// 1. FPS-dependent velocity damping / decay without DeltaTime
		const bool bMutatesVel = RegexMatches(Line, TEXT("\\b(vel|Vel|velocity|Velocity|OutVelocity|ParticlesVelocity)\\s*(\\*=|\\-=|=)"));
		if (bMutatesVel)
		{
			const bool bLineHasDt = RegexMatches(Line, TEXT("\\b(DeltaTime|dt|DT|DeltaSeconds|SimDt|StepDt|exp|exp2|pow)\\b"));
			const bool bLooksLikePerTickDecay =
				RegexMatches(Line, TEXT("\\*=\\s*\\(?\\s*(0\\.\\d+|1(\\.0f?)?\\s*\\-)"))
				|| RegexMatches(Line, TEXT("=\\s*(vel|Vel|velocity|Velocity)\\s*\\*\\s*\\(?\\s*(0\\.\\d+|1(\\.0f?)?\\s*\\-)"))
				|| (RegexMatches(Line, TEXT("\\blerp\\s*\\(\\s*(vel|Vel|velocity|Velocity)")) && !bLineHasDt);

			if (bLooksLikePerTickDecay && !bLineHasDt)
			{
				FLintFinding F;
				F.RuleId = TEXT("HLSL_PHYS_001_FPS_DEPENDENT_DAMPING");
				F.Severity = TEXT("ERROR");
				F.SourceName = SourceLabel;
				F.LineNumber = LineNo;
				F.Snippet = Line.Left(140);
				F.Message = TEXT("Per-tick velocity damping/lerp lacks analytical DeltaTime scaling; 60 FPS fixed capture will diverge from 100-120 FPS live gameplay.");
				F.ProvenFix = TEXT("Replace `vel *= (1.0 - k * mask)` with `vel = lerp(vel, target_vel, 1.0 - exp(-k * mask * DeltaTime))` or `vel *= pow(max(1.0 - k, 1e-4), DeltaTime * 60.0)`.");
				OutFindings.Add(MoveTemp(F));
			}
		}

		// 1b. Inline `sign(...)` or `step(...)` velocity/force jump (word-bounded so `smoothstep` does NOT match)
		if (RegexMatches(Line, TEXT("\\b(sign|step)\\s*\\("))
			&& RegexMatches(Line, TEXT("\\b(vel|Vel|velocity|Velocity|OutVelocity|ParticlesVelocity|force|Force|accel|Accel|flow|Flow|suction|Suction)\\b")))
		{
			FLintFinding F;
			F.RuleId = TEXT("HLSL_PHYS_002b_INLINE_SIGN_OR_STEP_VELOCITY_JUMP");
			F.Severity = TEXT("ERROR");
			F.SourceName = SourceLabel;
			F.LineNumber = LineNo;
			F.Snippet = Line.Left(140);
			F.Message = TEXT("Inline `sign(...)` or `step(...)` inside a velocity/force expression creates an instantaneous jump across 1 voxel and shear tearing.");
			F.ProvenFix = TEXT("Replace `sign(x)` with C1 smooth `x * rsqrt(x * x + L * L)` or `tanh(x / L)`, and replace `step(e, x)` with `smoothstep(e - w, e + w, x)`.");
			OutFindings.Add(MoveTemp(F));
		}

		// 2. FP32 unstable large-multiplier sin() pseudo-random hash
		if (RegexMatches(Line, TEXT("frac\\s*\\(\\s*sin\\s*\\(")) || RegexMatches(Line, TEXT("sin\\s*\\([^;]*\\)\\s*\\*\\s*[1-9]\\d{3,}")))
		{
			FLintFinding F;
			F.RuleId = TEXT("HLSL_PHYS_003_FP32_SIN_HASH_INSTABILITY");
			F.Severity = TEXT("ERROR");
			F.SourceName = SourceLabel;
			F.LineNumber = LineNo;
			F.Snippet = Line.Left(140);
			F.Message = TEXT("Large-argument `sin(...) * 43758.5` hash loses mantissa precision in FP32 on GPUs and causes spatial banding across LWC coordinates.");
			F.ProvenFix = TEXT("Use integer bit-mixing (PCG3D / `uint` hash: `h = (h ^ 61u) ^ (h >> 16); h *= 9u; ...`) converted via `(h & 0x00FFFFFFu) / float(0x01000000u)`.");
			OutFindings.Add(MoveTemp(F));
		}

		// 3. One-sided wall boundary trap
		if (RegexMatches(Line, TEXT("if\\s*\\([^\\)]*([xXyYzZ]|pos|Pos)[^\\)]*\\*[^\\)]*(vel|Vel|v[xyzXYZ])[^\\)]*>\\s*0"))
			|| (RegexMatches(Line, TEXT("if\\s*\\([^\\)]*(>|>=|<|<=)[^\\)]*&&[^\\)]*(vel|Vel|v[xyzXYZ])[^\\)]*(>|<)\\s*0"))))
		{
			FLintFinding F;
			F.RuleId = TEXT("HLSL_PHYS_004_ONE_SIDED_WALL_BOUNDARY");
			F.Severity = TEXT("ERROR");
			F.SourceName = SourceLabel;
			F.LineNumber = LineNo;
			F.Snippet = Line.Left(140);
			F.Message = TEXT("One-sided wall condition blocks outward escape while allowing unclamped inward suction toward the hard wall, draining boundary/valley particles.");
			F.ProvenFix = TEXT("Apply smooth C1 normal boundary attenuation (`smoothstep(0.0, cushion_width, wall_dist)`) to BOTH normal velocity components or pair wall cushion with gentle inward repulsive potential.");
			OutFindings.Add(MoveTemp(F));
		}

		// 4. Hard discontinuous `if (...)` step cut on velocity / force field without smoothstep
		if (RegexMatches(Line, TEXT("^if\\s*\\(")))
		{
			FString BlockWindow = Line;
			for (int32 k = 1; k <= 3 && idx + k < Lines.Num(); ++k)
			{
				BlockWindow += TEXT(" ") + Lines[idx + k].TrimStartAndEnd();
			}
			const bool bAssignsVelInBranch = RegexMatches(BlockWindow, TEXT("\\b(vel|Vel|velocity|Velocity|force|Force)\\b[^;]*(=|\\+=|\\-=|\\*=)"));
			const bool bSmoothInBranch = RegexMatches(BlockWindow, TEXT("\\b(smoothstep|lerp|exp|tanh)\\b"));
			if (bAssignsVelInBranch && !bSmoothInBranch)
			{
				FLintFinding F;
				F.RuleId = TEXT("HLSL_PHYS_002_DISCONTINUOUS_VELOCITY_STEP");
				F.Severity = TEXT("WARNING");
				F.SourceName = SourceLabel;
				F.LineNumber = LineNo;
				F.Snippet = Line.Left(140);
				F.Message = TEXT("Hard `if (...)` branch mutates velocity/force without C0/C1 smoothstep/lerp blending, creating shear seams and artificial divergence spikes.");
				F.ProvenFix = TEXT("Replace branch cutoff with continuous C1 mask: `float w = smoothstep(edge0, edge1, s); vel = lerp(vel_a, vel_b, w);`.");
				OutFindings.Add(MoveTemp(F));
			}
		}

		// 5. Curl / swirl / vortex checks (soft-clip + SystemAge startup ramp)
		if (RegexMatches(Line, TEXT("\\b(curl|Curl|swirl|Swirl|vortex|Vortex)\\w*\\b")))
		{
			if (FirstVortexLine == 0)
			{
				FirstVortexLine = LineNo;
				FirstVortexSnippet = Line.Left(140);
			}
			if (!bHasSoftClipAnywhere)
			{
				FLintFinding F;
				F.RuleId = TEXT("HLSL_PHYS_005_UNCLIPPED_VORTEX_CENTRIFUGAL");
				F.Severity = TEXT("WARNING");
				F.SourceName = SourceLabel;
				F.LineNumber = LineNo;
				F.Snippet = Line.Left(140);
				F.Message = TEXT("Curl/vortex velocity lacks soft speed clipping (`p99 |grad n| ~ 2.4x p50` produces ~6x centrifugal acceleration V^2/R and cavitates vortex cores in FLIP/PBD).");
				F.ProvenFix = TEXT("Soft-clip rotational speed before integration: `float spd = length(v_curl); v_curl *= (spd > 1e-5) ? (v_max * tanh(spd / v_max) / spd) : 1.0;`.");
				OutFindings.Add(MoveTemp(F));
			}
		}

		// 6. Track vertical updraft / top-suction without return flow
		if (RegexMatches(Line, TEXT("\\b(vel|Vel|velocity|Velocity|force|Force)\\.z\\s*\\+=\\s*[^\\-;]+;")))
		{
			bHasVerticalPositiveBias = true;
			if (Line.Contains(TEXT("-")))
			{
				bHasVerticalReturnOrZeroMean = true;
			}
		}

		// 7. Geometric / SDF coordinate domain warp warning
		if (RegexMatches(Line, TEXT("\\b(sdf|SDF|dist|Dist)\\w*\\s*\\([^;]*\\+\\s*[^;]*(warp|Warp|noise|Noise|curl|Curl)")))
		{
			FLintFinding F;
			F.RuleId = TEXT("HLSL_PHYS_008_SDF_DOMAIN_WARP_FOLD_RISK");
			F.Severity = TEXT("WARNING");
			F.SourceName = SourceLabel;
			F.LineNumber = LineNo;
			F.Snippet = Line.Left(140);
			F.Message = TEXT("Direct domain-warping of SDF coordinates shares folding risk (`det(J) <= 0` tears SDF surfaces when `amp * freq * max_grad >= 1`); never share high-amplitude color/UV warp with SDF geometry.");
			F.ProvenFix = TEXT("Pass `domain_warp_amplitude` and `domain_warp_frequency` to `lint_niagara_hlsl_physics` to verify `det(J) <= 0` folding < 1%, and decouple small geometric warp from larger color/texture advection.");
			OutFindings.Add(MoveTemp(F));
		}
	}

	if (FirstVortexLine > 0 && !bHasStartupAgeRamp)
	{
		FLintFinding F;
		F.RuleId = TEXT("HLSL_PHYS_005b_MISSING_VORTEX_STARTUP_RAMP");
		F.Severity = TEXT("WARNING");
		F.SourceName = SourceLabel;
		F.LineNumber = FirstVortexLine;
		F.Snippet = FirstVortexSnippet;
		F.Message = TEXT("Curl/swirl/vortex field runs at full amplitude at `SystemAge == 0` without a startup ramp, risking immediate vortex core cavitation at warmup start.");
		F.ProvenFix = TEXT("Gate rotational suction/curl by `float startup_ramp = smoothstep(0.0, t_ramp, SystemAge);` (e.g. `t_ramp = 0.5..1.5s`).");
		OutFindings.Add(MoveTemp(F));
	}

	if (bHasVerticalPositiveBias && !bHasVerticalReturnOrZeroMean)
	{
		FLintFinding F;
		F.RuleId = TEXT("HLSL_PHYS_006_UNBALANCED_VERTICAL_FLUX");
		F.Severity = TEXT("WARNING");
		F.SourceName = SourceLabel;
		F.LineNumber = 1;
		F.Snippet = TEXT("vel.z += ... (one-way upward feed)");
		F.Message = TEXT("Unidirectional vertical velocity/force addition detected without zero-mean return-flow compensation (`integral_0^H v_feed(z) dz != 0`), risking floor/valley particle depletion.");
		F.ProvenFix = TEXT("Use a flux-balanced depth profile with `z_0 <= 0.45 * H_min` (e.g. `v_feed(u) = A * (1.0 - 4.0 * pow(1.0 - u, 3))`) so net vertical mass transport integrates to ~0 without PBD shear lock.");
		OutFindings.Add(MoveTemp(F));
	}

	(void)OptionalVoxelSize;
}

void CollectSystemCustomHlslSnippets(UNiagaraSystem& System, TArray<TPair<FString, FString>>& OutSnippets)
{
	auto ScanScript = [&](const FString& Prefix, UNiagaraScript* Script)
	{
		if (!Script) return;
		UNiagaraScriptSource* Src = Cast<UNiagaraScriptSource>(Script->GetLatestSource());
		if (!Src || !Src->NodeGraph) return;
		for (UEdGraphNode* EdNode : Src->NodeGraph->Nodes)
		{
			if (!EdNode) continue;
			if (EdNode->GetClass()->GetName().Contains(TEXT("CustomHlsl")))
			{
				if (const FStrProperty* Prop = FindFProperty<FStrProperty>(EdNode->GetClass(), TEXT("CustomHlsl")))
				{
					const FString Code = Prop->GetPropertyValue_InContainer(EdNode);
					if (!Code.TrimStartAndEnd().IsEmpty())
					{
						OutSnippets.Emplace(FString::Printf(TEXT("%s::%s"), *Prefix, *EdNode->GetNodeTitle(ENodeTitleType::ListView).ToString()), Code);
					}
				}
			}
		}
	};

	for (int32 i = 0; i < System.ScratchPadScripts.Num(); ++i)
	{
		if (UNiagaraScript* SP = System.ScratchPadScripts[i])
		{
			ScanScript(FString::Printf(TEXT("SystemScratchPad[%s]"), *SP->GetName()), SP);
		}
	}
	ScanScript(TEXT("SystemSpawn"), System.GetSystemSpawnScript());
	ScanScript(TEXT("SystemUpdate"), System.GetSystemUpdateScript());
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData())
		{
			TArray<UNiagaraScript*> Scripts;
			Data->GetScripts(Scripts, false, false);
			for (UNiagaraScript* S : Scripts)
			{
				if (S)
				{
					ScanScript(FString::Printf(TEXT("%s::%s"), *Handle.GetName().ToString(), *S->GetName()), S);
				}
			}
		}
	}
}
} // namespace

bool FVFXForgeNiagaraHlslPhysicsLinter::LintPhysics(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid())
	{
		OutResult = MakeLintError(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	const double StartedAt = FPlatformTime::Seconds();
	TArray<TPair<FString, FString>> Snippets;

	FString DirectHlsl;
	if (Input->TryGetStringField(TEXT("hlsl_code"), DirectHlsl) && !DirectHlsl.TrimStartAndEnd().IsEmpty())
	{
		FString Label = TEXT("InlineScratchPadHLSL");
		Input->TryGetStringField(TEXT("module_name"), Label);
		Snippets.Emplace(Label, DirectHlsl);
	}

	FString AssetPath;
	if ((Input->TryGetStringField(TEXT("asset_path"), AssetPath) && !AssetPath.IsEmpty())
		|| (Input->TryGetStringField(TEXT("system_path"), AssetPath) && !AssetPath.IsEmpty()))
	{
		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
		if (!System)
		{
			OutResult = MakeLintError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
			return false;
		}
		CollectSystemCustomHlslSnippets(*System, Snippets);
	}

	const bool bHasNumericAuditParams =
		Input->HasField(TEXT("domain_warp_amplitude"))
		|| Input->HasField(TEXT("voxel_size"))
		|| Input->HasField(TEXT("curl_frequency"))
		|| Input->HasField(TEXT("vertical_flux_samples"));

	if (Snippets.IsEmpty() && !bHasNumericAuditParams)
	{
		OutResult = MakeLintError(
			TEXT("NO_HLSL_OR_PHYSICS_INPUT"),
			TEXT("Provide hlsl_code, an asset_path containing CustomHlsl Scratch Pad nodes, or numeric physics parameters (domain_warp_amplitude, voxel_size, curl_frequency, vertical_flux_samples)."));
		return false;
	}

	FString SimplexKernel = TEXT("simplex_0p5_c3");
	Input->TryGetStringField(TEXT("simplex_kernel"), SimplexKernel);
	const bool bAshima0p6 = SimplexKernel.Equals(TEXT("ashima_0p6_mod289"), ESearchCase::IgnoreCase);

	double VoxelSize = 0.0;
	Input->TryGetNumberField(TEXT("voxel_size"), VoxelSize);

	TArray<FLintFinding> Findings;
	for (const TPair<FString, FString>& Item : Snippets)
	{
		AuditHlslSourceText(Item.Key, Item.Value, VoxelSize, Findings);
	}

	TSharedRef<FJsonObject> NumericReport = MakeShared<FJsonObject>();
	NumericReport->SetStringField(TEXT("simplex_kernel"), bAshima0p6 ? TEXT("ashima_0p6_mod289") : TEXT("simplex_0p5_c3"));

	// Numeric Check 1: Sub-Voxel Force Spike (sigma < 0.5 * voxel_size)
	if (Input->HasField(TEXT("voxel_size")) && Input->HasField(TEXT("force_sigma")))
	{
		double ForceSigma = 0.0;
		Input->TryGetNumberField(TEXT("force_sigma"), ForceSigma);
		if (VoxelSize > 0.0 && ForceSigma >= 0.0)
		{
			const double MinAllowedSigma = 0.5 * VoxelSize;
			const bool bSubVoxelOk = (ForceSigma >= MinAllowedSigma);
			NumericReport->SetNumberField(TEXT("voxel_size"), VoxelSize);
			NumericReport->SetNumberField(TEXT("force_sigma"), ForceSigma);
			NumericReport->SetNumberField(TEXT("sigma_to_voxel_ratio"), ForceSigma / VoxelSize);
			NumericReport->SetBoolField(TEXT("subvoxel_sigma_pass"), bSubVoxelOk);
			if (!bSubVoxelOk)
			{
				FLintFinding F;
				F.RuleId = TEXT("HLSL_PHYS_007_SUB_VOXEL_FORCE_SPIKE");
				F.Severity = TEXT("ERROR");
				F.SourceName = TEXT("NumericPhysicsSpec");
				F.LineNumber = 0;
				F.Snippet = FString::Printf(TEXT("force_sigma=%.4f < 0.5 * voxel_size=%.4f"), ForceSigma, MinAllowedSigma);
				F.Message = FString::Printf(TEXT("Sub-voxel force profile width (sigma=%.4f, ratio=%.3f < 0.50) injects high intra-voxel velocity variance and sheet tearing."), ForceSigma, ForceSigma / VoxelSize);
				F.ProvenFix = FString::Printf(TEXT("Widen force_sigma to >= %.4f (0.5 * voxel_size) while keeping spawn sheet thickness thin at emission."), MinAllowedSigma);
				Findings.Add(MoveTemp(F));
			}
		}
	}

	// Numeric Check 2: 3D Domain Warp Jacobian det(J) <= 0 Folding Audit (< 1% folding threshold)
	if (Input->HasField(TEXT("domain_warp_amplitude")))
	{
		double WarpAmp = 0.0;
		double WarpFreq = 1.0;
		double MaxAllowedFolding = 0.01;
		Input->TryGetNumberField(TEXT("domain_warp_amplitude"), WarpAmp);
		if (Input->HasField(TEXT("domain_warp_frequency"))) Input->TryGetNumberField(TEXT("domain_warp_frequency"), WarpFreq);
		if (Input->HasField(TEXT("max_folding_fraction"))) Input->TryGetNumberField(TEXT("max_folding_fraction"), MaxAllowedFolding);

		constexpr int32 GridN = 24;
		constexpr double Eps = 1e-3;
		int32 FoldedCount = 0;
		int32 TotalSamples = GridN * GridN * GridN;
		double MinDetJ = 1e9;
		double SumDetJ = 0.0;

		for (int32 iz = 0; iz < GridN; ++iz)
		{
			const double z = -2.0 + 4.0 * (iz + 0.5) / GridN;
			for (int32 iy = 0; iy < GridN; ++iy)
			{
				const double y = -2.0 + 4.0 * (iy + 0.5) / GridN;
				for (int32 ix = 0; ix < GridN; ++ix)
				{
					const double x = -2.0 + 4.0 * (ix + 0.5) / GridN;
					const FVector P(x, y, z);
					const FVector dWx = (FSimplex3Grad::WarpDisplacement(P + FVector(Eps, 0, 0), WarpAmp, WarpFreq, bAshima0p6)
						- FSimplex3Grad::WarpDisplacement(P - FVector(Eps, 0, 0), WarpAmp, WarpFreq, bAshima0p6)) / (2.0 * Eps);
					const FVector dWy = (FSimplex3Grad::WarpDisplacement(P + FVector(0, Eps, 0), WarpAmp, WarpFreq, bAshima0p6)
						- FSimplex3Grad::WarpDisplacement(P - FVector(0, Eps, 0), WarpAmp, WarpFreq, bAshima0p6)) / (2.0 * Eps);
					const FVector dWz = (FSimplex3Grad::WarpDisplacement(P + FVector(0, 0, Eps), WarpAmp, WarpFreq, bAshima0p6)
						- FSimplex3Grad::WarpDisplacement(P - FVector(0, 0, Eps), WarpAmp, WarpFreq, bAshima0p6)) / (2.0 * Eps);

					const double J00 = 1.0 + dWx.X, J01 = dWy.X,       J02 = dWz.X;
					const double J10 = dWx.Y,       J11 = 1.0 + dWy.Y, J12 = dWz.Y;
					const double J20 = dWx.Z,       J21 = dWy.Z,       J22 = 1.0 + dWz.Z;

					const double DetJ =
						J00 * (J11 * J22 - J12 * J21)
						- J01 * (J10 * J22 - J12 * J20)
						+ J02 * (J10 * J21 - J11 * J20);

					SumDetJ += DetJ;
					MinDetJ = FMath::Min(MinDetJ, DetJ);
					if (DetJ <= 0.0)
					{
						++FoldedCount;
					}
				}
			}
		}

		const double FoldingFraction = static_cast<double>(FoldedCount) / static_cast<double>(TotalSamples);
		const bool bJacobianPass = (FoldingFraction <= MaxAllowedFolding);
		NumericReport->SetNumberField(TEXT("domain_warp_amplitude"), WarpAmp);
		NumericReport->SetNumberField(TEXT("domain_warp_frequency"), WarpFreq);
		NumericReport->SetNumberField(TEXT("jacobian_min_det"), MinDetJ);
		NumericReport->SetNumberField(TEXT("jacobian_mean_det"), SumDetJ / TotalSamples);
		NumericReport->SetNumberField(TEXT("jacobian_folding_fraction"), FoldingFraction);
		NumericReport->SetBoolField(TEXT("jacobian_injective_pass"), bJacobianPass);

		if (!bJacobianPass)
		{
			FLintFinding F;
			F.RuleId = TEXT("HLSL_PHYS_009_DOMAIN_WARP_JACOBIAN_FOLDING");
			F.Severity = TEXT("ERROR");
			F.SourceName = TEXT("NumericJacobian3D");
			F.LineNumber = 0;
			F.Snippet = FString::Printf(TEXT("amp=%.4f, freq=%.4f -> det(J)<=0 in %.2f%% of domain (min det=%.3f)"), WarpAmp, WarpFreq, FoldingFraction * 100.0, MinDetJ);
			F.Message = FString::Printf(TEXT("Domain warp folds non-injectively across %.2f%% of space (limit %.2f%%), shredding smooth SDF geometry into flatfaceted sheets."), FoldingFraction * 100.0, MaxAllowedFolding * 100.0);
			F.ProvenFix = FString::Printf(TEXT("Reduce geometric warp amplitude*frequency product below ~0.18 (e.g. amp <= %.4f at freq=%.4f) and keep heavy warp strictly on UV/color lookup."), 0.16 / FMath::Max(1e-4, WarpFreq), WarpFreq);
			Findings.Add(MoveTemp(F));
		}
	}

	// Numeric Check 3: 3D Simplex Curl p99/p50 Centrifugal Ratio & Divergence Audit
	if (Input->HasField(TEXT("curl_frequency")))
	{
		double CurlFreq = 1.0;
		double CurlGain = 1.0;
		double SoftClipVMax = 0.0;
		Input->TryGetNumberField(TEXT("curl_frequency"), CurlFreq);
		if (Input->HasField(TEXT("curl_gain"))) Input->TryGetNumberField(TEXT("curl_gain"), CurlGain);
		if (Input->HasField(TEXT("soft_clip_vmax"))) Input->TryGetNumberField(TEXT("soft_clip_vmax"), SoftClipVMax);

		constexpr int32 GridN = 16;
		constexpr double Eps = 1e-3;
		TArray<double> Speeds;
		Speeds.Reserve(GridN * GridN * GridN);
		double DivSqSum = 0.0;

		auto EvalVel = [&](const FVector& P) -> FVector
		{
			FVector V = FSimplex3Grad::Curl3(P, CurlFreq, bAshima0p6) * CurlGain;
			if (SoftClipVMax > 0.0)
			{
				const double Spd = V.Size();
				if (Spd > 1e-6)
				{
					V *= (SoftClipVMax * FMath::Tanh(Spd / SoftClipVMax)) / Spd;
				}
			}
			return V;
		};

		for (int32 iz = 0; iz < GridN; ++iz)
		{
			const double z = -1.5 + 3.0 * (iz + 0.5) / GridN;
			for (int32 iy = 0; iy < GridN; ++iy)
			{
				const double y = -1.5 + 3.0 * (iy + 0.5) / GridN;
				for (int32 ix = 0; ix < GridN; ++ix)
				{
					const double x = -1.5 + 3.0 * (ix + 0.5) / GridN;
					const FVector P(x, y, z);
					const FVector V = EvalVel(P);
					Speeds.Add(V.Size());

					const double dVx = (EvalVel(P + FVector(Eps, 0, 0)).X - EvalVel(P - FVector(Eps, 0, 0)).X) / (2.0 * Eps);
					const double dVy = (EvalVel(P + FVector(0, Eps, 0)).Y - EvalVel(P - FVector(0, Eps, 0)).Y) / (2.0 * Eps);
					const double dVz = (EvalVel(P + FVector(0, 0, Eps)).Z - EvalVel(P - FVector(0, 0, Eps)).Z) / (2.0 * Eps);
					const double Div = dVx + dVy + dVz;
					DivSqSum += Div * Div;
				}
			}
		}

		Speeds.Sort();
		const double P50 = Speeds[Speeds.Num() / 2];
		const double P99 = Speeds[FMath::Clamp(FMath::RoundToInt(0.99 * (Speeds.Num() - 1)), 0, Speeds.Num() - 1)];
		const double SpeedRatio = P50 > 1e-6 ? (P99 / P50) : 1.0;
		const double CentrifugalRatio = SpeedRatio * SpeedRatio;
		const double DivRms = FMath::Sqrt(DivSqSum / Speeds.Num());

		NumericReport->SetNumberField(TEXT("curl_speed_p50"), P50);
		NumericReport->SetNumberField(TEXT("curl_speed_p99"), P99);
		NumericReport->SetNumberField(TEXT("curl_p99_to_p50_ratio"), SpeedRatio);
		NumericReport->SetNumberField(TEXT("centrifugal_v2_over_r_p99_to_p50"), CentrifugalRatio);
		NumericReport->SetNumberField(TEXT("curl_divergence_rms"), DivRms);
		NumericReport->SetBoolField(TEXT("soft_clip_applied"), SoftClipVMax > 0.0);
	}

	// Numeric Check 4: Vertical Flux Conservation (\int_0^H v_feed(z) dz == 0) + HLSL_PHYS_006b PBD Depth-Shear (z_0 <= 0.45 * H_min)
	if (Input->HasField(TEXT("vertical_flux_samples")))
	{
		const TArray<TSharedPtr<FJsonValue>>* FluxArr = nullptr;
		if (Input->TryGetArrayField(TEXT("vertical_flux_samples"), FluxArr) && FluxArr && FluxArr->Num() >= 2)
		{
			TArray<double> Vals;
			double AbsSum = 0.0;
			for (const TSharedPtr<FJsonValue>& Item : *FluxArr)
			{
				double V = 0.0;
				if (Item.IsValid() && Item->TryGetNumber(V) && FMath::IsFinite(V))
				{
					Vals.Add(V);
					AbsSum += FMath::Abs(V);
				}
			}
			if (Vals.Num() >= 2)
			{
				double HMinRatio = 1.0;
				if (Input->HasField(TEXT("vertical_h_min_ratio")))
				{
					Input->TryGetNumberField(TEXT("vertical_h_min_ratio"), HMinRatio);
					HMinRatio = FMath::Clamp(HMinRatio, 0.05, 1.0);
				}
				double MaxZeroCrossRatio = 0.45;
				if (Input->HasField(TEXT("max_zero_crossing_ratio")))
				{
					Input->TryGetNumberField(TEXT("max_zero_crossing_ratio"), MaxZeroCrossRatio);
				}

				double Integral = 0.0;
				const double Dz = 1.0 / static_cast<double>(Vals.Num() - 1);
				bool bFoundCrossing = false;
				double ZeroCrossingZ0 = 1.0;

				for (int32 i = 0; i + 1 < Vals.Num(); ++i)
				{
					const double w0 = Vals[i];
					const double w1 = Vals[i + 1];
					Integral += 0.5 * (w0 + w1) * Dz;
					if (!bFoundCrossing)
					{
						if (w0 == 0.0 && i > 0 && Vals[i - 1] * w1 < 0.0)
						{
							ZeroCrossingZ0 = i * Dz;
							bFoundCrossing = true;
						}
						else if (w0 * w1 < 0.0)
						{
							const double Frac = FMath::Abs(w0) / FMath::Max(1e-12, FMath::Abs(w1 - w0));
							ZeroCrossingZ0 = (i + Frac) * Dz;
							bFoundCrossing = true;
						}
					}
				}

				const double MeanAbs = AbsSum / Vals.Num();
				const double NormalizedNetFlux = MeanAbs > 1e-8 ? FMath::Abs(Integral) / MeanAbs : 0.0;
				const bool bFluxBalanced = (NormalizedNetFlux <= 0.08);
				const double MaxAllowedZ0 = MaxZeroCrossRatio * HMinRatio;
				const bool bDepthShearOk = (MeanAbs <= 1e-8) || (bFoundCrossing && ZeroCrossingZ0 <= MaxAllowedZ0 + 1e-6);

				NumericReport->SetNumberField(TEXT("vertical_flux_integral"), Integral);
				NumericReport->SetNumberField(TEXT("vertical_flux_normalized_imbalance"), NormalizedNetFlux);
				NumericReport->SetBoolField(TEXT("vertical_flux_balanced_pass"), bFluxBalanced);
				NumericReport->SetNumberField(TEXT("vertical_h_min_ratio"), HMinRatio);
				NumericReport->SetNumberField(TEXT("return_flow_zero_crossing_z0"), bFoundCrossing ? ZeroCrossingZ0 : -1.0);
				NumericReport->SetNumberField(TEXT("max_allowed_zero_crossing_z0"), MaxAllowedZ0);
				NumericReport->SetBoolField(TEXT("pbd_depth_shear_pass"), bDepthShearOk);

				if (!bFluxBalanced)
				{
					FLintFinding F;
					F.RuleId = TEXT("HLSL_PHYS_010_VERTICAL_FLUX_IMBALANCE");
					F.Severity = TEXT("ERROR");
					F.SourceName = TEXT("VerticalFluxIntegral");
					F.LineNumber = 0;
					F.Snippet = FString::Printf(TEXT("normalized net vertical flux = %.3f (> 0.08)"), NormalizedNetFlux);
					F.Message = TEXT("Vertical feed velocity profile does not conserve depth-integrated mass flux; top suction will drain bottom/wall particle reservoirs.");
					F.ProvenFix = TEXT("Use a flux-balanced return profile such as `w(u) = 1.0 - 4.0 * pow(1.0 - u, 3)` (`integral == 0`, `z_0 = 0.37 * H`).");
					Findings.Add(MoveTemp(F));
				}
				if (!bDepthShearOk)
				{
					FLintFinding F;
					F.RuleId = TEXT("HLSL_PHYS_006b_PBD_DEPTH_SHEAR_CANCELLATION");
					F.Severity = TEXT("ERROR");
					F.SourceName = TEXT("VerticalFluxIntegral");
					F.LineNumber = 0;
					F.Snippet = FString::Printf(TEXT("z0=%.4f > 0.45 * H_min=%.4f"), bFoundCrossing ? ZeroCrossingZ0 : 1.0, MaxAllowedZ0);
					F.Message = TEXT("Return-flow sign-reversal height `z_0` exceeds `0.45 * H_min`, intruding into shallow troughs where PBD inter-particle shear friction locks opposing layers and cancels >75% of surface suction speed.");
					F.ProvenFix = TEXT("Confine bottom return layer to `z_0 <= 0.45 * H_min` (e.g. `w(u) = 1.0 - 4.0 * pow(1.0 - u, 3)` where `z_0 = 0.37 * H`).");
					Findings.Add(MoveTemp(F));
				}
			}
		}
	}

	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	TArray<TSharedPtr<FJsonValue>> FindingsJson;
	for (const FLintFinding& F : Findings)
	{
		if (F.Severity == TEXT("ERROR")) ++ErrorCount;
		else ++WarningCount;

		TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetStringField(TEXT("rule_id"), F.RuleId);
		J->SetStringField(TEXT("severity"), F.Severity);
		J->SetStringField(TEXT("source"), F.SourceName);
		J->SetNumberField(TEXT("line"), F.LineNumber);
		J->SetStringField(TEXT("snippet"), F.Snippet);
		J->SetStringField(TEXT("message"), F.Message);
		J->SetStringField(TEXT("proven_fix"), F.ProvenFix);
		FindingsJson.Add(MakeShared<FJsonValueObject>(J));
	}

	bool bStrictWarnings = false;
	Input->TryGetBoolField(TEXT("fail_on_warnings"), bStrictWarnings);
	const bool bGatePass = (ErrorCount == 0) && (!bStrictWarnings || WarningCount == 0);

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetBoolField(TEXT("physics_lint_pass"), bGatePass);
	Out->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - StartedAt);
	Out->SetNumberField(TEXT("inspected_snippet_count"), Snippets.Num());
	Out->SetNumberField(TEXT("error_count"), ErrorCount);
	Out->SetNumberField(TEXT("warning_count"), WarningCount);
	Out->SetArrayField(TEXT("findings"), FindingsJson);
	Out->SetObjectField(TEXT("numeric_physics_audit"), NumericReport);
	OutResult = Out;
	return true;
}
