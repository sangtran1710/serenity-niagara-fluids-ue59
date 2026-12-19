#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeReviewPng.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "ImageUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewSweepPlanTest, "VFXForge.ReviewSweep.Plan", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReviewSweepPlanTest::RunTest(const FString&)
{
	using namespace VFXForgeReviewSweep;
	auto Input=MakeShared<FJsonObject>(); FPlan Plan; FString Error;
	TestTrue(TEXT("Default artist review parses"),Parse(Input,Plan,Error)); TestEqual(TEXT("Four moments"),Plan.Times.Num(),4);TestEqual(TEXT("Three real perspectives"),Plan.Views.Num(),3);
	Input->SetNumberField(TEXT("focus_time_seconds"),.35);TestTrue(TEXT("Detail window parses"),Parse(Input,Plan,Error));TestEqual(TEXT("Nine detail frames"),Plan.Times.Num(),9);TestTrue(TEXT("Window around chosen transition"),FMath::IsNearlyEqual(Plan.Times[0],.25)&&FMath::IsNearlyEqual(Plan.Times.Last(),.45));
	Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(0),MakeShared<FJsonValueNumber>(.2),MakeShared<FJsonValueNumber>(.3)});TestFalse(TEXT("No silent override of exact times"),Parse(Input,Plan,Error));
	Input->RemoveField(TEXT("focus_time_seconds"));Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(0),MakeShared<FJsonValueNumber>(.3),MakeShared<FJsonValueNumber>(.2)});TestFalse(TEXT("Unordered ages refused"),Parse(Input,Plan,Error));
	Input->RemoveField(TEXT("sample_times_seconds"));Input->SetArrayField(TEXT("camera_views"),{MakeShared<FJsonValueString>(TEXT("side")),MakeShared<FJsonValueString>(TEXT("side"))});TestFalse(TEXT("Duplicate cameras refused"),Parse(Input,Plan,Error));
	Input->RemoveField(TEXT("camera_views"));Input->SetBoolField(TEXT("check_repeatability"),true);Input->SetNumberField(TEXT("random_seed_offset"),.5);TestFalse(TEXT("Fractional seed refused"),Parse(Input,Plan,Error));
	Input->RemoveField(TEXT("random_seed_offset"));Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(8),MakeShared<FJsonValueNumber>(9),MakeShared<FJsonValueNumber>(10)});Input->SetNumberField(TEXT("simulation_step_seconds"),1.0/240);TestFalse(TEXT("Excess integration work refused before scene mutation"),Parse(Input,Plan,Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewSweepSheetTest, "VFXForge.ReviewSweep.ContactSheetAndDifferences", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReviewSweepSheetTest::RunTest(const FString&)
{
	using namespace VFXForgeReviewSweep;
	const FString Root=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewSweep/01_SheetFixture");IFileManager::Get().MakeDirectory(*Root,true);
	auto Image=[&](const TCHAR* Name,FColor Color){TArray<FColor> Pixels;Pixels.Init(Color,64*32);TArray64<uint8> Png;FImageUtils::PNGCompressImageArray(64,32,Pixels,Png);return FFileHelper::SaveArrayToFile(Png,*(Root/Name));};
	if(!TestTrue(TEXT("Synthetic red tile written"),Image(TEXT("Red.png"),FColor::Red))||!TestTrue(TEXT("Synthetic blue tile written"),Image(TEXT("Blue.png"),FColor::Blue)))return false;
	TArray<FRow> Rows={{TEXT("SIDE"),{Root/TEXT("Red.png"),Root/TEXT("Blue.png"),Root/TEXT("Red.png")}}};FString Error;
	TestTrue(TEXT("Labeled sheet composed"),ContactSheet(Rows,{.05,.15,.6},Root/TEXT("Sheet.png"),Error));
	VFXForgeReviewPng::FDecoded Decoded;bool Limit=false;TestTrue(TEXT("Real PNG decodes"),VFXForgeReviewPng::Decode(Root/TEXT("Sheet.png"),Decoded,Limit));TestEqual(TEXT("Grid columns preserved"),Decoded.Width,1084);TestEqual(TEXT("Grid row preserved"),Decoded.Height,224);
	TSharedPtr<FJsonObject> Difference;TestTrue(TEXT("Same frame comparison"),Compare(Root/TEXT("Red.png"),Root/TEXT("Red.png"),Difference,Error));TestTrue(TEXT("Exact RGB detected"),Difference->GetBoolField(TEXT("rgb_exact_match")));
	TestTrue(TEXT("Changed frame comparison"),Compare(Root/TEXT("Red.png"),Root/TEXT("Blue.png"),Difference,Error));TestFalse(TEXT("Difference detected"),Difference->GetBoolField(TEXT("rgb_exact_match")));TestTrue(TEXT("Measured mean RGB difference"),FMath::IsNearlyEqual(Difference->GetNumberField(TEXT("rgb_mean_absolute_difference_8bit")),170.0));
	Rows[0].Images[1]=Root/TEXT("Missing.png");TestFalse(TEXT("Missing tile fails instead of blank success"),ContactSheet(Rows,{.05,.15,.6},Root/TEXT("Failed.png"),Error));
	return true;
}
#endif
