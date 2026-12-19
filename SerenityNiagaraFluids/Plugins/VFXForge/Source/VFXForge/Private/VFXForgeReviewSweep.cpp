#include "VFXForgeReviewSweep.h"
#include "VFXForgeReviewPng.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"

namespace VFXForgeReviewSweep
{
namespace
{
bool Running = false;
// A small neutral bitmap label font keeps the sheet independent of UI focus/RHI.
void Text(TArray<FColor>& Pixels, int32 Width, int32 Height, int32 X, int32 Y, const FString& Value)
{
	static const TCHAR* Alphabet = TEXT("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.- /:");
	static const char* Glyphs[] = {
		"111101101101111","010110010010111","111001111100111","111001111001111","101101111001001",
		"111100111001111","111100111101111","111001010010010","111101111101111","111101111001111",
		"010101111101101","110101110101110","111100100100111","110101101101110","111100110100111",
		"111100110100100","111100101101111","101101111101101","111010010010111","001001001101111",
		"101101110101101","100100100100111","101111111101101","101111111111101","111101101101111",
		"111101111100100","111101101111001","110101110101101","111100111001111","111010010010010",
		"101101101101111","101101101101010","101101111111101","101101010101101","101101010010010",
		"111001010100111","000000000000010","000000111000000","000000000000000","001001010100100","000010000010000"};
	for (TCHAR C : Value.ToUpper())
	{
		const TCHAR* Found = FCString::Strchr(Alphabet, C);
		if (Found)
		{
			const char* Glyph = Glyphs[Found - Alphabet];
			for (int32 Gy = 0; Gy < 5; ++Gy) for (int32 Gx = 0; Gx < 3; ++Gx)
				if (Glyph[Gy * 3 + Gx] == '1') for (int32 Sy = 0; Sy < 2; ++Sy) for (int32 Sx = 0; Sx < 2; ++Sx)
				{
					const int32 Px = X + Gx * 2 + Sx, Py = Y + Gy * 2 + Sy;
					if (Px >= 0 && Px < Width && Py >= 0 && Py < Height) Pixels[Py * Width + Px] = FColor(220, 224, 230);
				}
		}
		X += 8;
	}
}
}
bool IsRunning() { return Running; }
FVector ViewDirection(const FString& View)
{
 if(View==TEXT("front"))return FVector(0,-1,0);
 if(View==TEXT("side"))return FVector(-1,0,0);
 if(View==TEXT("combat"))return FVector(-1,-1,FMath::Sqrt(2.0)).GetSafeNormal();
 return FVector(0,0,1);
}
void SetRunning(bool Value) { Running = Value; }

bool Parse(const TSharedPtr<FJsonObject>& Input, FPlan& Out, FString& Error)
{
	Out = {}; Error.Reset();
	if (!Input) { Error = TEXT("Missing request."); return false; }
	Out.Times = {0.05, 0.15, 0.35, 0.60};
	Out.Views = {TEXT("front"), TEXT("side"), TEXT("top_down")};
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Input->HasField(TEXT("sample_times_seconds")))
	{
		if (!Input->TryGetArrayField(TEXT("sample_times_seconds"), Values) || !Values || Values->Num() < 3 || Values->Num() > 12)
		{ Error = TEXT("sample_times_seconds requires 3..12 strictly increasing ages in [0,10]."); return false; }
		Out.Times.Reset();
		for (const auto& V : *Values)
		{
			double Age = 0;
			if (!V || V->Type != EJson::Number || !V->TryGetNumber(Age) || !FMath::IsFinite(Age) || Age < 0 || Age > 10 || (!Out.Times.IsEmpty() && Age <= Out.Times.Last()))
			{ Error = TEXT("Invalid or unordered system ages."); return false; }
			Out.Times.Add(Age);
		}
	}
	if (Input->HasField(TEXT("focus_time_seconds")))
	{
		double Center = 0, Radius = 0.1;
		if (Input->HasField(TEXT("sample_times_seconds")) || !Input->TryGetNumberField(TEXT("focus_time_seconds"), Center) || !FMath::IsFinite(Center)
			|| (Input->HasField(TEXT("focus_radius_seconds")) && !Input->TryGetNumberField(TEXT("focus_radius_seconds"), Radius))
			|| !FMath::IsFinite(Radius) || Radius <= 0 || Center - Radius < 0 || Center + Radius > 10)
		{ Error = TEXT("Focus requires a finite nonempty window inside [0,10], without sample_times_seconds."); return false; }
		Out.Times.Reset(); for (int32 I = 0; I < 9; ++I) Out.Times.Add(Center - Radius + 2 * Radius * I / 8.0);
	}
	else if (Input->HasField(TEXT("focus_radius_seconds"))) { Error = TEXT("focus_radius_seconds requires focus_time_seconds."); return false; }
	if (Input->HasField(TEXT("camera_views")))
	{
		if (!Input->TryGetArrayField(TEXT("camera_views"), Values) || !Values || Values->Num() < 1 || Values->Num() > 3)
		{ Error = TEXT("camera_views requires 1..3 unique side/combat/top_down views."); return false; }
		Out.Views.Reset();
		for (const auto& V : *Values)
		{
			FString View;
			if (!V || !V->TryGetString(View) || (View != TEXT("front") && View != TEXT("side") && View != TEXT("combat") && View != TEXT("top_down")) || Out.Views.Contains(View))
			{ Error = TEXT("Unknown or duplicate camera view."); return false; }
			Out.Views.Add(View);
		}
	}
	auto Number = [&](const TCHAR* Key, double& Value, double Min, double Max)
	{
		if (!Input->HasField(Key)) return true;
		if (!Input->TryGetNumberField(Key, Value) || !FMath::IsFinite(Value) || Value < Min || Value > Max) { Error = FString(Key) + TEXT(" is outside its finite range."); return false; }
		return true;
	};
	double Seed = 0;
	if (!Number(TEXT("simulation_step_seconds"), Out.Step, 1.0 / 240, 1.0 / 15)
		|| !Number(TEXT("manual_exposure_ev100"), Out.EV100, -16, 32) || !Number(TEXT("horizontal_fov_degrees"), Out.Fov, 20, 140)
		|| !Number(TEXT("camera_yaw_offset_degrees"), Out.Yaw, -180, 180) || !Number(TEXT("framing_scale"), Out.Framing, .15, 4)
		|| !Number(TEXT("random_seed_offset"), Seed, MIN_int32, MAX_int32) || Seed != FMath::FloorToDouble(Seed))
	{ if (Error.IsEmpty()) Error = TEXT("Seed must be an integer."); return false; }
	Out.Seed = int32(Seed);
	for (auto Pair : {TPair<const TCHAR*, bool*>(TEXT("check_repeatability"), &Out.Repeat), {TEXT("require_seed_lock"), &Out.RequireSeed}})
		if (Input->HasField(Pair.Key) && !Input->TryGetBoolField(Pair.Key, *Pair.Value)) { Error = FString(Pair.Key) + TEXT(" must be boolean."); return false; }
	double Steps = 0; for (double Age : Out.Times) Steps += FMath::CeilToDouble(Age / Out.Step);
	if (Steps * 3 * (Out.Views.Num() + (Out.Repeat ? 1 : 0)) > 24000)
	{ Error = TEXT("Review exceeds 24000 seek integration steps; narrow time window, views or sampling."); return false; }
	return true;
}

bool ContactSheet(const TArray<FRow>& Rows, const TArray<double>& Times, const FString& Path, FString& Error)
{
	if (Rows.Num() < 1 || Rows.Num() > 6 || Times.Num() < 3 || Times.Num() > 12) { Error = TEXT("Invalid sheet dimensions."); return false; }
	constexpr int32 TileW = 320, TileH = 180, Gap = 4, Left = 112, Top = 40;
	const int32 Width = Left + Times.Num() * (TileW + Gap), Height = Top + Rows.Num() * (TileH + Gap);
	TArray<FColor> Pixels; Pixels.Init(FColor(18, 20, 24), Width * Height);
	Text(Pixels, Width, Height, 8, 14, TEXT("SYSTEM AGE"));
	for (int32 C = 0; C < Times.Num(); ++C) Text(Pixels, Width, Height, Left + C * (TileW + Gap) + 8, 14, FString::Printf(TEXT("%.3f S"), Times[C]));
	for (int32 R = 0; R < Rows.Num(); ++R)
	{
		if (Rows[R].Images.Num() != Times.Num()) { Error = TEXT("Missing sheet cells."); return false; }
		Text(Pixels, Width, Height, 8, Top + R * (TileH + Gap) + 12, Rows[R].Label.Left(13));
		for (int32 C = 0; C < Times.Num(); ++C)
		{
			VFXForgeReviewPng::FDecoded Image; bool Limit = false;
			if (!VFXForgeReviewPng::Decode(Rows[R].Images[C], Image, Limit)) { Error = TEXT("Cannot decode bounded source PNG."); return false; }
			const double Scale = FMath::Min(double(TileW) / Image.Width, double(TileH) / Image.Height);
			const int32 W = FMath::Max(1, FMath::RoundToInt(Image.Width * Scale)), H = FMath::Max(1, FMath::RoundToInt(Image.Height * Scale));
			const int32 Ox = Left + C * (TileW + Gap) + (TileW - W) / 2, Oy = Top + R * (TileH + Gap) + (TileH - H) / 2;
			TArray<FColor> Source; Source.SetNumUninitialized(Image.Width * Image.Height); FMemory::Memcpy(Source.GetData(), Image.Bgra.GetData(), Image.Bgra.Num());
			TArray<FColor> Resized; FImageUtils::ImageResize(Image.Width, Image.Height, Source, W, H, Resized, false);
			for (int32 Y = 0; Y < H; ++Y) for (int32 X = 0; X < W; ++X) { FColor P = Resized[Y * W + X]; P.A = 255; Pixels[(Oy + Y) * Width + Ox + X] = P; }
		}
	}
	TArray64<uint8> Png; FImageUtils::PNGCompressImageArray(Width, Height, Pixels, Png);
	if (!FFileHelper::SaveArrayToFile(Png, *Path)) { Error = TEXT("Cannot save contact sheet."); return false; }
	return true;
}

bool Compare(const FString& A, const FString& B, TSharedPtr<FJsonObject>& Out, FString& Error)
{
	VFXForgeReviewPng::FDecoded L, R; bool Limit = false;
	if (!VFXForgeReviewPng::Decode(A, L, Limit) || !VFXForgeReviewPng::Decode(B, R, Limit) || L.Width != R.Width || L.Height != R.Height)
	{ Error = TEXT("Comparison PNG missing, oversized or dimensions differ."); return false; }
	double Sum = 0; int64 Changed = 0;
	for (int64 I = 0; I < L.Bgra.Num(); I += 4)
	{
		bool Different = false;
		for (int32 C = 0; C < 3; ++C) { int32 D = FMath::Abs(int32(L.Bgra[I + C]) - int32(R.Bgra[I + C])); Sum += D; Different |= D != 0; }
		Changed += Different ? 1 : 0;
	}
	Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("rgb_exact_match"), Changed == 0);
	Out->SetNumberField(TEXT("rgb_mean_absolute_difference_8bit"), Sum / (double(L.Width) * L.Height * 3));
	Out->SetNumberField(TEXT("changed_pixel_fraction"), double(Changed) / (double(L.Width) * L.Height));
	Out->SetStringField(TEXT("scope"), TEXT("Composited RGB at these sampled frames only; includes background/temporal rendering. No effect visibility, art or global determinism certificate."));
	return true;
}
}
