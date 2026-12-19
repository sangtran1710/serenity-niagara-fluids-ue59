#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor/EditorPerformanceSettings.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeCaptureClock.h"
#include "VFXForgeCaptureTelemetry.h"
#include "VFXForgeNiagaraInspection.h"

// Coverage for the capture "eyes" upgrade: review-sequence limits and file naming, the scoped
// fixed-step/throttle clock used by PIE capture, and get_niagara_module_inputs reporting
// binding defaults as script_default_binding instead of their unused stored bytes.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCaptureLimitsTest,
	"VFXForge.Capture.SequenceLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCaptureLimitsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeCaptureLimits;
	FString Error;
	TestTrue(TEXT("30 per-frame-reinit frames stay allowed"), ValidateSequenceFrames(30, false, true, Error));
	TestTrue(TEXT("240 continuous frames allowed"), ValidateSequenceFrames(240, true, false, Error));
	TestFalse(TEXT("241 frames rejected"), ValidateSequenceFrames(241, true, false, Error));
	TestFalse(TEXT("2 frames rejected"), ValidateSequenceFrames(2, true, false, Error));
	TestFalse(TEXT("31 frames need continuous simulation"), ValidateSequenceFrames(31, false, false, Error));
	TestTrue(TEXT("continuous requirement is explained"), Error.Contains(TEXT("continuous_simulation")));
	TestFalse(TEXT("31 frames exclude CPU particle samples"), ValidateSequenceFrames(31, true, true, Error));

	TestEqual(TEXT("Legacy name"), SequenceFrameFileName(0, 30), FString(TEXT("01_Frame.png")));
	TestEqual(TEXT("99 frames keep two digits"), SequenceFrameFileName(98, 99), FString(TEXT("99_Frame.png")));
	TestEqual(TEXT("Long clip uses three digits"), SequenceFrameFileName(0, 240), FString(TEXT("001_Frame.png")));
	TestEqual(TEXT("Long clip last frame"), SequenceFrameFileName(239, 240), FString(TEXT("240_Frame.png")));

	const TArray<int32> Short = PrepassIndices(10);
	TestEqual(TEXT("Short sequences prepass every frame"), Short.Num(), 10);
	const TArray<int32> Long = PrepassIndices(240);
	TestEqual(TEXT("Long prepass is bounded"), Long.Num(), MaxPrepassSamples);
	TestTrue(TEXT("Prepass keeps first frame"), Long.Num() > 0 && Long[0] == 0);
	TestTrue(TEXT("Prepass keeps last frame"), Long.Num() > 0 && Long.Last() == 239);
	bool bIncreasing = true;
	for (int32 Index = 1; Index < Long.Num(); ++Index) bIncreasing &= Long[Index] > Long[Index - 1];
	TestTrue(TEXT("Prepass indices strictly increase"), bIncreasing);

	TestEqual(TEXT("Execution state label"), FString(VFXForgeExecutionStateName(ENiagaraExecutionState::InactiveClear)), FString(TEXT("inactive_clear")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCaptureClockRestoreTest,
	"VFXForge.Capture.ClockRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCaptureClockRestoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>();
	if (!TestNotNull(TEXT("Editor performance settings"), Settings)) return false;
	const bool bFixedBefore = FApp::UseFixedTimeStep();
	const double DeltaBefore = FApp::GetFixedDeltaTime();
	const bool bThrottleBefore = Settings->bThrottleCPUWhenNotForeground != 0;

	// Exercise both directions of the throttle flag so restore is not vacuous.
	for (const bool bStartThrottle : { true, false })
	{
		Settings->bThrottleCPUWhenNotForeground = bStartThrottle;
		{
			FVFXForgeScopedCaptureClock Clock(30.0, true);
			TestTrue(TEXT("Fixed step applied"), FApp::UseFixedTimeStep() && Clock.IsFixedStepApplied());
			TestTrue(TEXT("Fixed delta is 1/30"), FMath::IsNearlyEqual(FApp::GetFixedDeltaTime(), 1.0 / 30.0, 1.e-9));
			TestFalse(TEXT("Throttle bypassed while active"), Settings->bThrottleCPUWhenNotForeground != 0);
			TestEqual(TEXT("Previous throttle reported"), Clock.WasThrottleEnabled(), bStartThrottle);
		}
		TestEqual(TEXT("Destructor restores fixed-step flag"), FApp::UseFixedTimeStep(), bFixedBefore);
		TestTrue(TEXT("Destructor restores fixed delta"), FMath::IsNearlyEqual(FApp::GetFixedDeltaTime(), DeltaBefore, 1.e-12));
		TestEqual(TEXT("Destructor restores throttle"), Settings->bThrottleCPUWhenNotForeground != 0, bStartThrottle);
	}

	{
		FVFXForgeScopedCaptureClock Clock(60.0, false);
		Clock.Restore();
		TestEqual(TEXT("Explicit restore"), FApp::UseFixedTimeStep(), bFixedBefore);
		Clock.Restore();
		TestEqual(TEXT("Restore is idempotent"), FApp::UseFixedTimeStep(), bFixedBefore);
	}
	{
		FVFXForgeScopedCaptureClock Clock(0.0, false);
		TestFalse(TEXT("Zero fps leaves the real clock"), Clock.IsFixedStepApplied());
		TestEqual(TEXT("Real clock unchanged"), FApp::UseFixedTimeStep(), bFixedBefore);
	}

	Settings->bThrottleCPUWhenNotForeground = bThrottleBefore;
	return true;
}

namespace VFXForgeCaptureEyesTest
{
/** One default-stack emitter in an in-memory /Game package, removed again on destruction. */
struct FBindingFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString ScratchFolder;

	FBindingFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/BindingScratch_%s"), *Unique);
		Package = CreatePackage(*(ScratchFolder / TEXT("NS_BindingProbe")));
		if (!Package) return;
		Package->MarkAsFullyLoaded();
		System = NewObject<UNiagaraSystem>(Package, TEXT("NS_BindingProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System) return;
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(GetTransientPackage(), *FString::Printf(TEXT("NE_BindingSrc_%s"), *Unique), RF_Transactional);
		UNiagaraEmitterFactoryNew::InitializeEmitter(Source, /*bAddDefaultModulesAndRenderers=*/true);
		FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Source, Source->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
		System->RequestCompile(false);
		System->WaitForCompilationComplete(false, false);
	}
	~FBindingFixture()
	{
		if (Package) { Package->SetDirtyFlag(false); Package->ClearFlags(RF_Public | RF_Standalone); }
		if (System) System->ClearFlags(RF_Public | RF_Standalone);
		System = nullptr; Package = nullptr;
		CollectGarbage(RF_NoFlags);
		FString ScratchDirectory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory)
			&& IFileManager::Get().DirectoryExists(*ScratchDirectory))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDirectory, false, true);
		}
	}
};

void ForEachInput(const TSharedPtr<FJsonObject>& Result, TFunctionRef<void(const TSharedPtr<FJsonObject>&)> Visit)
{
	auto Arr = [](const TSharedPtr<FJsonObject>& O, const TCHAR* F) { const TArray<TSharedPtr<FJsonValue>>* A = nullptr; return O.IsValid() && O->TryGetArrayField(F, A) && A ? *A : TArray<TSharedPtr<FJsonValue>>(); };
	for (const auto& E : Arr(Result, TEXT("emitters")))
		for (const auto& S : Arr(E->AsObject(), TEXT("stages")))
			for (const auto& M : Arr(S->AsObject(), TEXT("modules")))
				for (const auto& I : Arr(M->AsObject(), TEXT("inputs")))
					if (I.IsValid() && I->Type == EJson::Object) Visit(I->AsObject());
}
} // namespace VFXForgeCaptureEyesTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeScriptDefaultBindingSourceTest,
	"VFXForge.Niagara.ScriptDefaultBindingSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeScriptDefaultBindingSourceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeCaptureEyesTest;
	FBindingFixture Fixture;
	if (!TestNotNull(TEXT("Fixture system"), Fixture.System)) return false;

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = Fixture.System->GetPathName();
	Query.MaxModules = FVFXForgeNiagaraInspection::HardMaxModules;
	Query.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("get_niagara_module_inputs reads the fixture"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) && Result.IsValid())) return false;

	int32 Untouched = 0, Reported = 0, Misreported = 0;
	ForEachInput(Result, [&](const TSharedPtr<FJsonObject>& Input)
	{
		FString Mode, Binding, Source, Name;
		Input->TryGetStringField(TEXT("script_default_mode"), Mode);
		Input->TryGetStringField(TEXT("script_default_binding"), Binding);
		Input->TryGetStringField(TEXT("source"), Source);
		Input->TryGetStringField(TEXT("name"), Name);
		bool bOverride = false, bRapid = false, bStaticSwitch = false;
		Input->TryGetBoolField(TEXT("has_override_pin"), bOverride);
		Input->TryGetBoolField(TEXT("rapid_iteration_present"), bRapid);
		Input->TryGetBoolField(TEXT("has_static_switch_pin"), bStaticSwitch);
		if (Mode != TEXT("Binding") || Binding.IsEmpty() || bOverride || bRapid || bStaticSwitch) return;
		++Untouched;
		if (Source == TEXT("script_default_binding"))
		{
			++Reported;
			bool bSupported = true;
			Input->TryGetBoolField(TEXT("value_supported"), bSupported);
			const TSharedPtr<FJsonValue> Value = Input->TryGetField(TEXT("value"));
			TestFalse(FString::Printf(TEXT("%s value is not claimed"), *Name), bSupported);
			TestTrue(FString::Printf(TEXT("%s value is null"), *Name), !Value.IsValid() || Value->IsNull());
		}
		else
		{
			++Misreported;
			AddError(FString::Printf(TEXT("%s is bound to %s but reports source=%s"), *Name, *Binding, *Source));
		}
	});
	AddInfo(FString::Printf(TEXT("Untouched binding-default inputs in default stack: %d (reported correctly %d)."), Untouched, Reported));
	if (Untouched == 0)
	{
		AddWarning(TEXT("The engine default stack exposed no untouched binding-default input; the source mapping was not exercised."));
	}
	TestEqual(TEXT("No binding default reported as a stored literal"), Misreported, 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
