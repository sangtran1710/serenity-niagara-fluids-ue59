#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeVisualProbeOperations.h"

namespace
{
FString ProbeErrorCode(FVFXForgeLiveMaterialSessionStore& Store, const TSharedPtr<FJsonObject>& Input)
{
	TSharedPtr<FJsonObject> Result;
	FVFXForgeVisualProbeOperations::ProbeLiveMaterialSession(Store, Input, Result);
	FString Code;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
	return Code;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVisualProbeInputValidationTest,
	"VFXForge.VisualProbe.InputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVisualProbeInputValidationTest::RunTest(const FString& Parameters)
{
	FVFXForgeLiveMaterialSessionStore Store;

	// thiếu live_session_id
	TestEqual(TEXT("Missing live_session_id"), ProbeErrorCode(Store, MakeShared<FJsonObject>()), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// live_session_id rỗng
	TSharedRef<FJsonObject> Input1 = MakeShared<FJsonObject>();
	Input1->SetStringField(TEXT("live_session_id"), TEXT(""));
	TestEqual(TEXT("Empty live_session_id"), ProbeErrorCode(Store, Input1), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// image_size không phải integer
	TSharedRef<FJsonObject> Input2 = MakeShared<FJsonObject>();
	Input2->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input2->SetNumberField(TEXT("image_size"), 256.5);
	TestEqual(TEXT("Non-integer image_size"), ProbeErrorCode(Store, Input2), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// image_size=127 bị từ chối
	TSharedRef<FJsonObject> Input3 = MakeShared<FJsonObject>();
	Input3->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input3->SetNumberField(TEXT("image_size"), 127);
	TestEqual(TEXT("image_size=127"), ProbeErrorCode(Store, Input3), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// image_size=1025 bị từ chối
	TSharedRef<FJsonObject> Input4 = MakeShared<FJsonObject>();
	Input4->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input4->SetNumberField(TEXT("image_size"), 1025);
	TestEqual(TEXT("image_size=1025"), ProbeErrorCode(Store, Input4), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// image_size=128 hợp lệ và đi tới SESSION_NOT_FOUND
	TSharedRef<FJsonObject> Input5 = MakeShared<FJsonObject>();
	Input5->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input5->SetNumberField(TEXT("image_size"), 128);
	TestEqual(TEXT("image_size=128"), ProbeErrorCode(Store, Input5), TEXT("VISUAL_PROBE_SESSION_NOT_FOUND"));

	// image_size=1024 hợp lệ và đi tới SESSION_NOT_FOUND
	TSharedRef<FJsonObject> Input6 = MakeShared<FJsonObject>();
	Input6->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input6->SetNumberField(TEXT("image_size"), 1024);
	TestEqual(TEXT("image_size=1024"), ProbeErrorCode(Store, Input6), TEXT("VISUAL_PROBE_SESSION_NOT_FOUND"));

	// filename_stem rỗng khi field hiện diện
	TSharedRef<FJsonObject> Input7 = MakeShared<FJsonObject>();
	Input7->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input7->SetStringField(TEXT("filename_stem"), TEXT(""));
	TestEqual(TEXT("Empty filename_stem"), ProbeErrorCode(Store, Input7), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// ../test
	TSharedRef<FJsonObject> Input8 = MakeShared<FJsonObject>();
	Input8->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input8->SetStringField(TEXT("filename_stem"), TEXT("../test"));
	TestEqual(TEXT("../test"), ProbeErrorCode(Store, Input8), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// test/test
	TSharedRef<FJsonObject> Input9 = MakeShared<FJsonObject>();
	Input9->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input9->SetStringField(TEXT("filename_stem"), TEXT("test/test"));
	TestEqual(TEXT("test/test"), ProbeErrorCode(Store, Input9), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// test\test
	TSharedRef<FJsonObject> Input10 = MakeShared<FJsonObject>();
	Input10->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input10->SetStringField(TEXT("filename_stem"), TEXT("test\\test"));
	TestEqual(TEXT("test\\test"), ProbeErrorCode(Store, Input10), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// có khoảng trắng
	TSharedRef<FJsonObject> Input11 = MakeShared<FJsonObject>();
	Input11->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input11->SetStringField(TEXT("filename_stem"), TEXT("test test"));
	TestEqual(TEXT("Has space"), ProbeErrorCode(Store, Input11), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// dài hơn 64
	TSharedRef<FJsonObject> Input12 = MakeShared<FJsonObject>();
	Input12->SetStringField(TEXT("live_session_id"), TEXT("test"));
	FString LongStem;
	for (int i = 0; i < 65; ++i) LongStem.AppendChar('A');
	Input12->SetStringField(TEXT("filename_stem"), LongStem);
	TestEqual(TEXT("Too long"), ProbeErrorCode(Store, Input12), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// safe_name-01 hợp lệ
	TSharedRef<FJsonObject> Input13 = MakeShared<FJsonObject>();
	Input13->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input13->SetStringField(TEXT("filename_stem"), TEXT("safe_name-01"));
	TestEqual(TEXT("safe_name-01"), ProbeErrorCode(Store, Input13), TEXT("VISUAL_PROBE_SESSION_NOT_FOUND"));

	TSharedRef<FJsonObject> UnicodeStemInput = MakeShared<FJsonObject>();
	UnicodeStemInput->SetStringField(TEXT("live_session_id"), TEXT("test"));
	UnicodeStemInput->SetStringField(TEXT("filename_stem"), TEXT("probe_á"));
	TestEqual(TEXT("Unicode filename stem"), ProbeErrorCode(Store, UnicodeStemInput), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// unknown field
	TSharedRef<FJsonObject> Input14 = MakeShared<FJsonObject>();
	Input14->SetStringField(TEXT("live_session_id"), TEXT("test"));
	Input14->SetStringField(TEXT("unknown_field"), TEXT("val"));
	TestEqual(TEXT("Unknown field"), ProbeErrorCode(Store, Input14), TEXT("VISUAL_PROBE_INVALID_ARGUMENT"));

	// unknown session
	TSharedRef<FJsonObject> Input15 = MakeShared<FJsonObject>();
	Input15->SetStringField(TEXT("live_session_id"), TEXT("non-existent"));
	TestEqual(TEXT("Unknown session"), ProbeErrorCode(Store, Input15), TEXT("VISUAL_PROBE_SESSION_NOT_FOUND"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
