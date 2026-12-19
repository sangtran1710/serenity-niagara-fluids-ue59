#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "LevelEditorViewport.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"
#include "NiagaraSpriteRendererProperties.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "VFXForgeCaptureNaming.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/SavePackage.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVFXReviewToolset.h"

/**
 * Diagnostic rendered evidence for one RAM CPU sprite.
 *
 * The factory's continuous SpawnRate has no decay, so this fixture turns that rate off,
 * adds one instantaneous burst, and sets a finite lifetime and loop duration. The three
 * capture ages are the even samples capture_vfx_review_sequence actually writes.
 * A second system is the same stack with a zero burst. Neither capture hides level actors.
 */

namespace VFXForgeSpriteReviewCapture
{
const TCHAR* const NiagaraTools = TEXT("Niagara");
const TCHAR* const ReviewTools = TEXT("VFXReview");
const TCHAR* const EmitterName = TEXT("SpriteReview");
const TCHAR* const SpawnBurstScript = TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous");
const TCHAR* const InitializeParticleScript = TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle");
const TCHAR* const DefaultSpriteMaterialPath = TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial");

constexpr double LifetimeSeconds = 1.2;
constexpr double LoopDurationSeconds = 4.0;
constexpr double SequenceStartSeconds = 0.15;
constexpr double SequenceEndSeconds = 1.5;
constexpr int32 FrameCount = 3;
constexpr double ActiveAgeSeconds = (SequenceStartSeconds + SequenceEndSeconds) * 0.5;
constexpr int32 EffectSpawnCount = 48;
constexpr double SpriteSize = 64.0;
constexpr double CameraFovDegrees = 60.0;
constexpr double ActorZ = 0.0;
constexpr double BoundsCenterTolerance = 1.0;
constexpr double CameraDistance = 400.0;
constexpr double StabilityMaxMeanAbs = 3.0 / 255.0;
constexpr double OccupancyMinMeanAbs = 12.0 / 255.0;
constexpr int32 DeterministicSeed = 12345;
constexpr int32 FrameStallLimit = 240;

static_assert(ActiveAgeSeconds < LifetimeSeconds, "The middle sample must be inside the authored lifetime.");
static_assert(SequenceEndSeconds > LifetimeSeconds, "The last sample must be after the authored lifetime.");
static_assert(SequenceEndSeconds < LoopDurationSeconds, "The last sample must be before the next burst loop.");

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorText(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	return FString::Printf(TEXT("%s %s"), *Code, *Message);
}

TSharedRef<FJsonObject> Xyz(const double X, const double Y, const double Z)
{
	TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
	Value->SetNumberField(TEXT("x"), X);
	Value->SetNumberField(TEXT("y"), Y);
	Value->SetNumberField(TEXT("z"), Z);
	return Value;
}

struct FFixture
{
	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UNiagaraEmitter> SourceEmitter;
	FString ObjectPath;
	FString ScratchFolder;
	int32 SpawnCount = 0;

	bool Create(const FString& Name, const int32 InSpawnCount)
	{
		SpawnCount = InSpawnCount;
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/SpriteReview_%s"), *Unique);
		Package.Reset(CreatePackage(*(ScratchFolder / Name)));
		if (!Package.IsValid())
		{
			return false;
		}
		Package->MarkAsFullyLoaded();
		System.Reset(NewObject<UNiagaraSystem>(Package.Get(), *Name, RF_Public | RF_Standalone | RF_Transactional));
		if (!System.IsValid())
		{
			Package.Reset();
			return false;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System.Get(), true);
		ObjectPath = System->GetPathName();

		SourceEmitter.Reset(NewObject<UNiagaraEmitter>(
			GetTransientPackage(), *FString::Printf(TEXT("NE_%s_%s"), *Name, *Unique), RF_Transactional));
		if (!SourceEmitter.IsValid())
		{
			return false;
		}
		UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter.Get(), true);
		FVersionedNiagaraEmitterData* SourceData = SourceEmitter->GetEmitterData(SourceEmitter->GetExposedVersion().VersionGuid);
		if (!SourceData)
		{
			return false;
		}
		SourceData->bDeterminism = true;
		SourceData->RandomSeed = DeterministicSeed;
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, true);
		if (FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; }))
		{
			Handle->SetName(FName(EmitterName), *System);
		}
		ArmDeterminism();
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
		return System->GetEmitterHandles().Num() == 1 && SourceEmitter.IsValid();
	}

	bool ArmDeterminism() const
	{
		if (!System.IsValid() || System->GetEmitterHandles().Num() < 1)
		{
			return false;
		}
		const FVersionedNiagaraEmitter Instance = System->GetEmitterHandles()[0].GetInstance();
		FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.Emitter->GetEmitterData(Instance.Version) : nullptr;
		if (!Data)
		{
			return false;
		}
		Data->bDeterminism = true;
		Data->RandomSeed = DeterministicSeed;
		return Data->bDeterminism && Data->RandomSeed == DeterministicSeed;
	}

	void Release()
	{
		if (System.IsValid())
		{
			FAssetRegistryModule::AssetDeleted(System.Get());
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Package.IsValid())
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		System.Reset();
		SourceEmitter.Reset();
		Package.Reset();
	}

	bool ScratchAbsent() const
	{
		FString Directory;
		return ScratchFolder.IsEmpty()
			|| !FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			|| !IFileManager::Get().DirectoryExists(*Directory);
	}
};

struct FViewSnapshot
{
	bool bValid = false;
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	float Fov = 0.0f;
	EViewModeIndex ViewMode = VMI_Lit;
	bool bGameView = false;
	bool bBillboards = false;
	bool bModeWidgets = false;
	bool bSelectionOutline = false;
	bool bCompositePrimitives = false;
	bool bWorldDirty = false;

	static FViewSnapshot Capture()
	{
		FViewSnapshot Shot;
		if (!GEditor || !GEditor->GetEditorWorldContext().World())
		{
			return Shot;
		}
		Shot.bWorldDirty = GEditor->GetEditorWorldContext().World()->GetOutermost()->IsDirty();
		FLevelEditorViewportClient* Viewport = FindPerspectiveViewport();
		if (!Viewport)
		{
			return Shot;
		}
		Shot.bValid = true;
		Shot.Location = Viewport->GetViewLocation();
		Shot.Rotation = Viewport->GetViewRotation();
		Shot.Fov = Viewport->ViewFOV;
		Shot.ViewMode = Viewport->GetViewMode();
		Shot.bGameView = Viewport->IsInGameView();
		Shot.bBillboards = Viewport->EngineShowFlags.BillboardSprites != 0;
		Shot.bModeWidgets = Viewport->EngineShowFlags.ModeWidgets != 0;
		Shot.bSelectionOutline = Viewport->EngineShowFlags.SelectionOutline != 0;
		Shot.bCompositePrimitives = Viewport->EngineShowFlags.CompositeEditorPrimitives != 0;
		return Shot;
	}

	static FLevelEditorViewportClient* FindPerspectiveViewport()
	{
		if (!GEditor)
		{
			return nullptr;
		}
		if (GCurrentLevelEditingViewportClient
			&& GCurrentLevelEditingViewportClient->IsPerspective()
			&& GCurrentLevelEditingViewportClient->Viewport)
		{
			return GCurrentLevelEditingViewportClient;
		}
		for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
		{
			if (Candidate && Candidate->IsPerspective() && Candidate->Viewport)
			{
				return Candidate;
			}
		}
		return nullptr;
	}
};

struct FPixels
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Bgra;
};

bool DecodePng(const FString& Path, FPixels& Out, FString& OutError)
{
	TArray<uint8> Compressed;
	if (!FFileHelper::LoadFileToArray(Compressed, *Path) || Compressed.IsEmpty())
	{
		OutError = FString::Printf(TEXT("PNG is missing or empty: %s"), *Path);
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Compressed.GetData(), Compressed.Num()))
	{
		OutError = FString::Printf(TEXT("PNG did not decode: %s"), *Path);
		return false;
	}
	TArray<uint8> Raw;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw) || Wrapper->GetWidth() <= 0 || Wrapper->GetHeight() <= 0
		|| Raw.Num() != Wrapper->GetWidth() * Wrapper->GetHeight() * 4)
	{
		OutError = FString::Printf(TEXT("PNG has no finite pixel buffer: %s"), *Path);
		return false;
	}
	Out.Width = Wrapper->GetWidth();
	Out.Height = Wrapper->GetHeight();
	Out.Bgra = MoveTemp(Raw);
	return true;
}

double MeanAbsoluteChannel(const FPixels& Left, const FPixels& Right, const bool bCenterRoi)
{
	const int32 MinX = bCenterRoi ? Left.Width * 35 / 100 : 0;
	const int32 MaxX = bCenterRoi ? Left.Width * 65 / 100 : Left.Width;
	const int32 MinY = bCenterRoi ? Left.Height * 35 / 100 : 0;
	const int32 MaxY = bCenterRoi ? Left.Height * 65 / 100 : Left.Height;
	double Sum = 0.0;
	int64 Count = 0;
	for (int32 Y = MinY; Y < MaxY; ++Y)
	{
		for (int32 X = MinX; X < MaxX; ++X)
		{
			const int32 Offset = ((Y * Left.Width) + X) * 4;
			Sum += FMath::Abs(int32(Left.Bgra[Offset]) - int32(Right.Bgra[Offset]));
			Sum += FMath::Abs(int32(Left.Bgra[Offset + 1]) - int32(Right.Bgra[Offset + 1]));
			Sum += FMath::Abs(int32(Left.Bgra[Offset + 2]) - int32(Right.Bgra[Offset + 2]));
			++Count;
		}
	}
	return Count > 0 ? Sum / (static_cast<double>(Count) * 3.0 * 255.0) : 1.0;
}

struct FRunState
{
	FAutomationTestBase* Test = nullptr;
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Niagara;
	FVFXForgeVFXReviewToolset Review;
	FFixture Effect;
	FFixture Control;
	FViewSnapshot OriginalView;
	FString ActiveSessionId;
	FString ActiveActorPath;
	FString ActiveComponentPath;
	TArray<FString> EffectPaths;
	TArray<FString> RepeatedEffectPaths;
	TArray<FString> ControlPaths;
	TArray<FString> StabilityPaths;
	TArray<double> EffectAges;
	bool bRegistered = false;
	bool bCleaned = false;

	void Register()
	{
		if (bRegistered)
		{
			return;
		}
		Niagara.RegisterTools(Registry);
		Review.RegisterTools(Registry);
		bRegistered = true;
	}

	void Fail(const FString& Message) const
	{
		if (Test)
		{
			Test->AddError(Message);
		}
	}

	bool Call(
		const TCHAR* Toolset,
		const TCHAR* Tool,
		const TSharedRef<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& Out)
	{
		Registry.ExecuteTool(Toolset, Tool, Input, Out);
		return Succeeded(Out);
	}
};

TSharedPtr<FJsonObject> FindStage(const TSharedPtr<FJsonObject>& Inspection, const FString& StageName)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Inspection.IsValid() || !Inspection->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		FString Name;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter || !(*Emitter)->TryGetStringField(TEXT("name"), Name)
			|| Name != EmitterName)
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
		{
			return nullptr;
		}
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* Stage = nullptr;
			FString Label;
			if (StageValue.IsValid() && StageValue->TryGetObject(Stage) && Stage && Stage->IsValid()
				&& (*Stage)->TryGetStringField(TEXT("stage"), Label) && Label == StageName)
			{
				return *Stage;
			}
		}
	}
	return nullptr;
}

TSharedPtr<FJsonObject> FindModule(const TSharedPtr<FJsonObject>& Stage, const FString& FunctionName, int32& OutIndex)
{
	const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
	if (!Stage.IsValid() || !Stage->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < Modules->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Module = nullptr;
		FString Name;
		if ((*Modules)[Index].IsValid() && (*Modules)[Index]->TryGetObject(Module) && Module && Module->IsValid()
			&& (*Module)->TryGetStringField(TEXT("function_name"), Name) && Name == FunctionName)
		{
			OutIndex = Index;
			return *Module;
		}
	}
	return nullptr;
}

TSharedPtr<FJsonObject> FindInput(const TSharedPtr<FJsonObject>& Module, const FString& InputName)
{
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (!Module.IsValid() || !Module->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
	{
		const TSharedPtr<FJsonObject>* Input = nullptr;
		FString Name;
		if (InputValue.IsValid() && InputValue->TryGetObject(Input) && Input && Input->IsValid()
			&& (*Input)->TryGetStringField(TEXT("name"), Name) && Name == InputName)
		{
			return *Input;
		}
	}
	return nullptr;
}

TSharedPtr<FJsonObject> FindPin(const TSharedPtr<FJsonObject>& Module, const FString& Suffix)
{
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (!Module.IsValid() || !Module->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
	{
		const TSharedPtr<FJsonObject>* Input = nullptr;
		FString Name;
		if (!InputValue.IsValid() || !InputValue->TryGetObject(Input) || !Input || !Input->IsValid()
			|| !(*Input)->TryGetStringField(TEXT("name"), Name))
		{
			continue;
		}
		if (Name.Equals(Suffix, ESearchCase::IgnoreCase) || Name.EndsWith(TEXT(".") + Suffix, ESearchCase::IgnoreCase))
		{
			return *Input;
		}
	}
	return nullptr;
}

bool DeclaredEnumEntry(const TSharedPtr<FJsonObject>& Input, const TCHAR* Wanted, FString& OutEntry)
{
	const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(TEXT("enum_choices"), Choices) || !Choices)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Choices)
	{
		const TSharedPtr<FJsonObject>* Choice = nullptr;
		FString Name;
		FString Display;
		if (!Value.IsValid() || !Value->TryGetObject(Choice) || !Choice || !Choice->IsValid())
		{
			continue;
		}
		(*Choice)->TryGetStringField(TEXT("name"), Name);
		(*Choice)->TryGetStringField(TEXT("display_name"), Display);
		if (Name.Equals(Wanted, ESearchCase::IgnoreCase) || Display.Equals(Wanted, ESearchCase::IgnoreCase))
		{
			OutEntry = Name;
			return !OutEntry.IsEmpty();
		}
	}
	return false;
}

FString EnumChoiceNames(const TSharedPtr<FJsonObject>& Input)
{
	FString Listed;
	const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(TEXT("enum_choices"), Choices) || !Choices)
	{
		return TEXT("<none>");
	}
	for (const TSharedPtr<FJsonValue>& Value : *Choices)
	{
		const TSharedPtr<FJsonObject>* Choice = nullptr;
		FString Name;
		if (Value.IsValid() && Value->TryGetObject(Choice) && Choice && (*Choice)->TryGetStringField(TEXT("name"), Name))
		{
			Listed += Name + TEXT(" ");
		}
	}
	return Listed.IsEmpty() ? TEXT("<none>") : Listed;
}

FString InputNames(const TSharedPtr<FJsonObject>& Module)
{
	FString Listed;
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (!Module.IsValid() || !Module->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
	{
		return TEXT("<none>");
	}
	for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
	{
		const TSharedPtr<FJsonObject>* Input = nullptr;
		FString Name;
		if (InputValue.IsValid() && InputValue->TryGetObject(Input) && Input && (*Input)->TryGetStringField(TEXT("name"), Name))
		{
			Listed += Name + TEXT(" ");
		}
	}
	return Listed;
}

bool Nearly(const TSharedPtr<FJsonValue>& Value, const double Expected)
{
	double Number = 0.0;
	return Value.IsValid() && Value->TryGetNumber(Number) && FMath::IsNearlyEqual(Number, Expected, 0.001);
}

bool Author(FRunState& State, FFixture& Fixture)
{
	if (!Fixture.System.IsValid() || !Fixture.SourceEmitter.IsValid())
	{
		State.Fail(TEXT("The sprite fixture lost its system or source emitter before authoring."));
		return false;
	}
	TSharedPtr<FJsonObject> Result;
	FString InitializeName;
	FString BurstName;
	auto AddModule = [&](const TCHAR* Stage, const TCHAR* Script, const TCHAR* Suggested, FString& OutName) -> bool
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
		Input->SetStringField(TEXT("emitter_name"), EmitterName);
		Input->SetStringField(TEXT("stage"), Stage);
		Input->SetStringField(TEXT("module_script_path"), Script);
		Input->SetStringField(TEXT("suggested_name"), Suggested);
		Input->SetBoolField(TEXT("save_asset"), false);
		bool bSaved = true;
		if (!State.Call(NiagaraTools, TEXT("add_niagara_module"), Input, Result)
			|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved)
		{
			State.Fail(FString::Printf(TEXT("add %s failed: %s"), Suggested, *ErrorText(Result)));
			return false;
		}
		if (!Result->TryGetStringField(TEXT("module_name"), OutName) || OutName.IsEmpty())
		{
			State.Fail(FString::Printf(TEXT("malformed add receipt for %s: missing module_name."), Suggested));
			return false;
		}
		return true;
	};
	if (!AddModule(TEXT("ParticleSpawn"), InitializeParticleScript, TEXT("InitializeParticle"), InitializeName)
		|| !AddModule(TEXT("EmitterUpdate"), SpawnBurstScript, TEXT("SpawnBurst_Instantaneous"), BurstName))
	{
		return false;
	}

	TSharedRef<FJsonObject> Read = MakeShared<FJsonObject>();
	Read->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	Read->SetStringField(TEXT("emitter_name"), EmitterName);
	if (!State.Call(NiagaraTools, TEXT("get_niagara_module_inputs"), Read, Result))
	{
		State.Fail(FString::Printf(TEXT("module inspection failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TSharedPtr<FJsonObject> EmitterUpdate = FindStage(Result, TEXT("EmitterUpdate"));
	const TSharedPtr<FJsonObject> ParticleSpawn = FindStage(Result, TEXT("ParticleSpawn"));
	const TSharedPtr<FJsonObject> ParticleUpdate = FindStage(Result, TEXT("ParticleUpdate"));
	int32 Unused = INDEX_NONE;
	const TSharedPtr<FJsonObject> SpawnRate = FindModule(EmitterUpdate, TEXT("SpawnRate"), Unused);
	const TSharedPtr<FJsonObject> EmitterState = FindModule(EmitterUpdate, TEXT("EmitterState"), Unused);
	const TSharedPtr<FJsonObject> Burst = FindModule(EmitterUpdate, BurstName, Unused);
	const TSharedPtr<FJsonObject> Velocity = FindModule(ParticleSpawn, TEXT("AddVelocity"), Unused);
	const TSharedPtr<FJsonObject> Initialize = FindModule(ParticleSpawn, InitializeName, Unused);
	int32 ColorIndex = INDEX_NONE;
	const TSharedPtr<FJsonObject> Color = FindModule(ParticleUpdate, TEXT("Color"), ColorIndex);
	if (!SpawnRate.IsValid() || !EmitterState.IsValid() || !Burst.IsValid() || !Velocity.IsValid() || !Initialize.IsValid() || !Color.IsValid())
	{
		State.Fail(TEXT("The authored stack is missing SpawnRate, EmitterState, SpawnBurst, AddVelocity, InitializeParticle, or Color."));
		return false;
	}
	FString InitializeScript;
	if (!Initialize->TryGetStringField(TEXT("script_path"), InitializeScript) || InitializeScript != InitializeParticleScript)
	{
		State.Fail(FString::Printf(
			TEXT("Added InitializeParticle script_path is '%s', not %s."),
			*InitializeScript, InitializeParticleScript));
		return false;
	}

	auto Write = [&](const TCHAR* Stage, const TCHAR* Module, const TCHAR* InputName, const TCHAR* Type, const TSharedPtr<FJsonValue>& Value) -> bool
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
		Input->SetStringField(TEXT("emitter_name"), EmitterName);
		Input->SetStringField(TEXT("stage"), Stage);
		Input->SetStringField(TEXT("module_name"), Module);
		Input->SetStringField(TEXT("input_name"), InputName);
		Input->SetStringField(TEXT("input_type"), Type);
		Input->SetField(TEXT("value"), Value);
		Input->SetBoolField(TEXT("save_asset"), false);
		FString CompileStatus;
		bool bSaved = true;
		if (!State.Call(NiagaraTools, TEXT("set_niagara_module_input"), Input, Result)
			|| !Result->TryGetStringField(TEXT("compile_status"), CompileStatus) || CompileStatus != TEXT("compiled")
			|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved)
		{
			State.Fail(FString::Printf(TEXT("set %s %s failed: %s"), Module, InputName, *ErrorText(Result)));
			return false;
		}
		return true;
	};

	auto RequireSwitch = [&](const TSharedPtr<FJsonObject>& Module, const TCHAR* Suffix, const TCHAR* Choice, FString& OutPin, FString& OutEntry) -> bool
	{
		const TSharedPtr<FJsonObject> Pin = FindPin(Module, Suffix);
		bool bSwitch = false;
		FString WriteType;
		if (!Pin.IsValid()
			|| !Pin->TryGetBoolField(TEXT("is_static_switch_input"), bSwitch) || !bSwitch
			|| !Pin->TryGetStringField(TEXT("write_type"), WriteType) || WriteType != TEXT("enum")
			|| !Pin->TryGetStringField(TEXT("name"), OutPin) || OutPin.IsEmpty()
			|| !DeclaredEnumEntry(Pin, Choice, OutEntry))
		{
			State.Fail(FString::Printf(
				TEXT("%s is not a static-switch enum with declared choice %s. Inputs: %s Choices: %s"),
				Suffix, Choice, *InputNames(Module), *EnumChoiceNames(Pin)));
			return false;
		}
		return Write(TEXT("ParticleSpawn"), *InitializeName, *OutPin, TEXT("enum"), MakeShared<FJsonValueString>(OutEntry));
	};
	FString LifetimeModePin;
	FString LifetimeModeEntry;
	FString ColorModePin;
	FString ColorModeEntry;
	FString SpriteModePin;
	FString SpriteModeEntry;
	if (!RequireSwitch(Initialize, TEXT("Lifetime Mode"), TEXT("Direct Set"), LifetimeModePin, LifetimeModeEntry)
		|| !RequireSwitch(Initialize, TEXT("Color Mode"), TEXT("Direct Set"), ColorModePin, ColorModeEntry)
		|| !RequireSwitch(Initialize, TEXT("Sprite Size Mode"), TEXT("Uniform"), SpriteModePin, SpriteModeEntry))
	{
		return false;
	}
	if (!State.Call(NiagaraTools, TEXT("get_niagara_module_inputs"), Read, Result))
	{
		State.Fail(FString::Printf(TEXT("module inspection after static switches failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TSharedPtr<FJsonObject> SwitchedSpawn = FindModule(FindStage(Result, TEXT("ParticleSpawn")), InitializeName, Unused);
	auto ActiveLiteral = [&](const TSharedPtr<FJsonObject>& Module, const TCHAR* Suffix, const TCHAR* ExpectedType, FString& OutPin) -> bool
	{
		const TSharedPtr<FJsonObject> Pin = FindPin(Module, Suffix);
		FString WriteType;
		if (!Pin.IsValid() || !Pin->TryGetStringField(TEXT("name"), OutPin) || OutPin.IsEmpty()
			|| !Pin->TryGetStringField(TEXT("write_type"), WriteType) || WriteType != ExpectedType)
		{
			State.Fail(FString::Printf(
				TEXT("Active input %s was not reported as %s after the static switch. Inputs: %s"),
				Suffix, ExpectedType, *InputNames(Module)));
			return false;
		}
		return true;
	};
	FString LifetimePin;
	FString ColorPin;
	FString SpritePin;
	if (!ActiveLiteral(SwitchedSpawn, TEXT("Lifetime"), TEXT("float"), LifetimePin)
		|| !ActiveLiteral(SwitchedSpawn, TEXT("Color"), TEXT("color"), ColorPin)
		|| !ActiveLiteral(SwitchedSpawn, TEXT("Uniform Sprite Size"), TEXT("float"), SpritePin))
	{
		return false;
	}

	const TSharedPtr<FJsonObject> SpawnRatePin = FindPin(SpawnRate, TEXT("SpawnRate"));
	const TSharedPtr<FJsonObject> LoopDurationPin = FindPin(EmitterState, TEXT("Loop Duration"));
	const TSharedPtr<FJsonObject> LoopBehaviorPin = FindPin(EmitterState, TEXT("Loop Behavior"));
	const TSharedPtr<FJsonObject> SpawnCountPin = FindPin(Burst, TEXT("Spawn Count"));
	const TSharedPtr<FJsonObject> VelocityPin = FindPin(Velocity, TEXT("Velocity"));
	FString SpawnRateName;
	FString SpawnRateType;
	FString LoopDurationName;
	FString LoopDurationType;
	FString LoopBehaviorName;
	FString LoopBehaviorType;
	FString LoopBehaviorEntry;
	FString SpawnCountName;
	FString SpawnCountType;
	FString VelocityName;
	FString VelocityType;
	if (!SpawnRatePin.IsValid() || !SpawnRatePin->TryGetStringField(TEXT("name"), SpawnRateName)
		|| !SpawnRatePin->TryGetStringField(TEXT("write_type"), SpawnRateType) || SpawnRateType != TEXT("float")
		|| !LoopDurationPin.IsValid() || !LoopDurationPin->TryGetStringField(TEXT("name"), LoopDurationName)
		|| !LoopDurationPin->TryGetStringField(TEXT("write_type"), LoopDurationType) || LoopDurationType != TEXT("float")
		|| !LoopBehaviorPin.IsValid() || !LoopBehaviorPin->TryGetStringField(TEXT("name"), LoopBehaviorName)
		|| !LoopBehaviorPin->TryGetStringField(TEXT("write_type"), LoopBehaviorType) || LoopBehaviorType != TEXT("enum")
		|| !DeclaredEnumEntry(LoopBehaviorPin, TEXT("Once"), LoopBehaviorEntry)
		|| !SpawnCountPin.IsValid() || !SpawnCountPin->TryGetStringField(TEXT("name"), SpawnCountName)
		|| !SpawnCountPin->TryGetStringField(TEXT("write_type"), SpawnCountType)
		|| (SpawnCountType != TEXT("int") && SpawnCountType != TEXT("float"))
		|| !VelocityPin.IsValid() || !VelocityPin->TryGetStringField(TEXT("name"), VelocityName)
		|| !VelocityPin->TryGetStringField(TEXT("write_type"), VelocityType) || VelocityType != TEXT("vec3"))
	{
		State.Fail(FString::Printf(
			TEXT("Spawn, loop, or velocity pins did not match their reported types. SpawnRate [%s] Loop [%s] Burst [%s] Velocity [%s] Loop choices [%s]"),
			*InputNames(SpawnRate), *InputNames(EmitterState), *InputNames(Burst), *InputNames(Velocity), *EnumChoiceNames(LoopBehaviorPin)));
		return false;
	}

	TSharedRef<FJsonObject> ColorValue = MakeShared<FJsonObject>();
	ColorValue->SetNumberField(TEXT("r"), 0.0);
	ColorValue->SetNumberField(TEXT("g"), 4.0);
	ColorValue->SetNumberField(TEXT("b"), 0.0);
	ColorValue->SetNumberField(TEXT("a"), 1.0);
	if (!Write(TEXT("EmitterUpdate"), TEXT("SpawnRate"), *SpawnRateName, *SpawnRateType, MakeShared<FJsonValueNumber>(0.0))
		|| !Write(TEXT("EmitterUpdate"), TEXT("EmitterState"), *LoopDurationName, *LoopDurationType, MakeShared<FJsonValueNumber>(LoopDurationSeconds))
		|| !Write(TEXT("EmitterUpdate"), TEXT("EmitterState"), *LoopBehaviorName, TEXT("enum"), MakeShared<FJsonValueString>(LoopBehaviorEntry))
		|| !Write(TEXT("EmitterUpdate"), *BurstName, *SpawnCountName, *SpawnCountType, MakeShared<FJsonValueNumber>(Fixture.SpawnCount))
		|| !Write(TEXT("ParticleSpawn"), TEXT("AddVelocity"), *VelocityName, *VelocityType, MakeShared<FJsonValueObject>(Xyz(0.0, 0.0, 0.0)))
		|| !Write(TEXT("ParticleSpawn"), *InitializeName, *LifetimePin, TEXT("float"), MakeShared<FJsonValueNumber>(LifetimeSeconds))
		|| !Write(TEXT("ParticleSpawn"), *InitializeName, *SpritePin, TEXT("float"), MakeShared<FJsonValueNumber>(SpriteSize))
		|| !Write(TEXT("ParticleSpawn"), *InitializeName, *ColorPin, TEXT("color"), MakeShared<FJsonValueObject>(ColorValue)))
	{
		return false;
	}

	FString ColorScript;
	if (FParse::Param(FCommandLine::Get(), TEXT("ForgeReviewRepeatCapture")))
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("ForgeReviewCaptureLocks")))
		{
			State.Fail(TEXT("Repeat capture fixture requires exposure/seed locks."));return false;
		}
		auto Range = MakeShared<FJsonObject>();
		Range->SetStringField(TEXT("asset_path"),Fixture.ObjectPath);
		Range->SetStringField(TEXT("emitter_name"),EmitterName);
		Range->SetStringField(TEXT("stage"),TEXT("ParticleSpawn"));
		Range->SetStringField(TEXT("module_name"),InitializeName);
		Range->SetStringField(TEXT("input_name"),SpritePin);
		Range->SetStringField(TEXT("range_type"),TEXT("float"));
		Range->SetNumberField(TEXT("minimum"),32);Range->SetNumberField(TEXT("maximum"),96);
		Range->SetBoolField(TEXT("save_asset"),false);
		if (!State.Call(NiagaraTools,TEXT("set_niagara_module_input_random_range"),Range,Result)
			|| !State.Call(NiagaraTools,TEXT("get_niagara_module_inputs"),Read,Result))return false;
		const auto RandomPin=FindPin(FindModule(FindStage(Result,TEXT("ParticleSpawn")),InitializeName,Unused),TEXT("Uniform Sprite Size"));
		FString Source,Script;
		if (!RandomPin.IsValid()||!RandomPin->TryGetStringField(TEXT("source"),Source)||Source!=TEXT("dynamic_input")
			||!RandomPin->TryGetStringField(TEXT("dynamic_input_script_path"),Script)
			||Script!=TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"))
		{
			State.Fail(TEXT("Random sprite size source readback missing; no random-render evidence claimed."));return false;
		}
	}
	Color->TryGetStringField(TEXT("script_path"), ColorScript);
	TSharedRef<FJsonObject> Disable = MakeShared<FJsonObject>();
	Disable->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	Disable->SetStringField(TEXT("emitter_name"), EmitterName);
	Disable->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	Disable->SetNumberField(TEXT("module_index"), ColorIndex);
	Disable->SetStringField(TEXT("expected_module_script_path"), ColorScript);
	Disable->SetBoolField(TEXT("enabled"), false);
	Disable->SetBoolField(TEXT("save_asset"), false);
	bool bColorSaved = true;
	if (ColorScript.IsEmpty() || !State.Call(NiagaraTools, TEXT("set_niagara_module_enabled"), Disable, Result)
		|| !Result->TryGetBoolField(TEXT("saved"), bColorSaved) || bColorSaved)
	{
		State.Fail(FString::Printf(TEXT("disabling the update Color module failed: %s"), *ErrorText(Result)));
		return false;
	}

	TSharedRef<FJsonObject> Simulation = MakeShared<FJsonObject>();
	Simulation->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	Simulation->SetStringField(TEXT("emitter_name"), EmitterName);
	Simulation->SetStringField(TEXT("sim_target"), TEXT("CPUSim"));
	Simulation->SetBoolField(TEXT("save_asset"), false);
	bool bSimulationSaved = true;
	if (!State.Call(NiagaraTools, TEXT("set_niagara_emitter_simulation"), Simulation, Result)
		|| !Result->TryGetBoolField(TEXT("saved"), bSimulationSaved) || bSimulationSaved)
	{
		State.Fail(FString::Printf(TEXT("CPU sim target write failed: %s"), *ErrorText(Result)));
		return false;
	}

	TSharedRef<FJsonObject> RendererRead = MakeShared<FJsonObject>();
	RendererRead->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	RendererRead->SetStringField(TEXT("emitter_name"), EmitterName);
	RendererRead->SetStringField(TEXT("property_name"), TEXT("Material"));
	if (!State.Call(NiagaraTools, TEXT("get_niagara_renderer_properties"), RendererRead, Result))
	{
		State.Fail(FString::Printf(TEXT("factory renderer inspection failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* RendererEmitters = nullptr;
	const TSharedPtr<FJsonObject>* RendererEmitter = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), RendererEmitters) || !RendererEmitters)
	{
		State.Fail(TEXT("factory renderer inspection did not return emitters."));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *RendererEmitters)
	{
		FString Name;
		const TSharedPtr<FJsonObject>* Candidate = nullptr;
		if (EmitterValue.IsValid() && EmitterValue->TryGetObject(Candidate) && Candidate
			&& (*Candidate)->TryGetStringField(TEXT("name"), Name) && Name == EmitterName)
		{
			RendererEmitter = Candidate;
			break;
		}
	}
	if (!RendererEmitter || !(*RendererEmitter)->TryGetArrayField(TEXT("renderers"), Renderers) || !Renderers)
	{
		State.Fail(TEXT("factory renderer inspection did not return the sprite emitter."));
		return false;
	}
	int32 SpriteCount = 0;
	int32 SpriteIndex = INDEX_NONE;
	FString SpriteClass;
	FString BaselineMaterial;
	bool bMaterialWritable = false;
	bool bMaterialIsAsset = false;
	bool bSawMaterialProperty = false;
	for (const TSharedPtr<FJsonValue>& RendererValue : *Renderers)
	{
		const TSharedPtr<FJsonObject>* Renderer = nullptr;
		FString ClassName;
		double IndexValue = -1.0;
		if (!RendererValue.IsValid() || !RendererValue->TryGetObject(Renderer) || !Renderer
			|| !(*Renderer)->TryGetStringField(TEXT("class"), ClassName)
			|| !(*Renderer)->TryGetNumberField(TEXT("index"), IndexValue))
		{
			continue;
		}
		if (ClassName != TEXT("NiagaraSpriteRendererProperties"))
		{
			continue;
		}
		++SpriteCount;
		SpriteIndex = static_cast<int32>(IndexValue);
		SpriteClass = ClassName;
		const TArray<TSharedPtr<FJsonValue>>* Properties = nullptr;
		if (!(*Renderer)->TryGetArrayField(TEXT("properties"), Properties) || !Properties)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& PropertyValue : *Properties)
		{
			const TSharedPtr<FJsonObject>* Property = nullptr;
			FString PropertyName;
			if (!PropertyValue.IsValid() || !PropertyValue->TryGetObject(Property) || !Property
				|| !(*Property)->TryGetStringField(TEXT("name"), PropertyName) || PropertyName != TEXT("Material"))
			{
				continue;
			}
			bSawMaterialProperty = true;
			FString PropertyType;
			(*Property)->TryGetStringField(TEXT("type"), PropertyType);
			bMaterialIsAsset = PropertyType == TEXT("asset");
			if (!(*Property)->TryGetBoolField(TEXT("writable"), bMaterialWritable))
			{
				State.Fail(TEXT("factory Material property did not report writable."));
				return false;
			}
			const TSharedPtr<FJsonValue> MaterialValue = (*Property)->TryGetField(TEXT("value"));
			if (!MaterialValue.IsValid() || !MaterialValue->TryGetString(BaselineMaterial))
			{
				State.Fail(TEXT("factory Material value was not a path string."));
				return false;
			}
		}
	}
	if (State.Test)
	{
		State.Test->AddInfo(FString::Printf(
			TEXT("factory sprite index %d class %s material %s"),
			SpriteIndex, *SpriteClass, BaselineMaterial.IsEmpty() ? TEXT("null") : *BaselineMaterial));
	}
	if (SpriteCount != 1 || SpriteIndex == INDEX_NONE || SpriteClass.IsEmpty())
	{
		State.Fail(FString::Printf(TEXT("factory sprite renderer identity failed: count %d."), SpriteCount));
		return false;
	}
	if (bSawMaterialProperty && bMaterialWritable && bMaterialIsAsset)
	{
		TSharedRef<FJsonObject> SetMaterial = MakeShared<FJsonObject>();
		SetMaterial->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
		SetMaterial->SetStringField(TEXT("emitter_name"), EmitterName);
		SetMaterial->SetNumberField(TEXT("renderer_index"), SpriteIndex);
		SetMaterial->SetStringField(TEXT("property_name"), TEXT("Material"));
		SetMaterial->SetStringField(TEXT("value"), DefaultSpriteMaterialPath);
		SetMaterial->SetBoolField(TEXT("save_asset"), false);
		FString CompileStatus;
		FString Applied;
		bool bMaterialSaved = true;
		if (!State.Call(NiagaraTools, TEXT("set_niagara_renderer_property"), SetMaterial, Result)
			|| !Result->TryGetStringField(TEXT("compile_status"), CompileStatus) || CompileStatus != TEXT("compiled")
			|| !Result->TryGetBoolField(TEXT("saved"), bMaterialSaved) || bMaterialSaved
			|| !Result->TryGetStringField(TEXT("applied_value"), Applied) || Applied != DefaultSpriteMaterialPath)
		{
			State.Fail(FString::Printf(TEXT("binding DefaultSpriteMaterial failed: %s"), *ErrorText(Result)));
			return false;
		}
	}
	else
	{
		TSharedRef<FJsonObject> Remove = MakeShared<FJsonObject>();
		Remove->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
		Remove->SetStringField(TEXT("emitter_name"), EmitterName);
		Remove->SetNumberField(TEXT("renderer_index"), SpriteIndex);
		Remove->SetStringField(TEXT("expected_renderer_class"), SpriteClass);
		Remove->SetBoolField(TEXT("save_asset"), false);
		if (!State.Call(NiagaraTools, TEXT("remove_niagara_renderer"), Remove, Result))
		{
			State.Fail(FString::Printf(TEXT("removing the factory sprite renderer failed: %s"), *ErrorText(Result)));
			return false;
		}
		TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
		Add->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
		Add->SetStringField(TEXT("emitter_name"), EmitterName);
		Add->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
		Add->SetStringField(TEXT("material_path"), DefaultSpriteMaterialPath);
		Add->SetBoolField(TEXT("save_asset"), false);
		if (!State.Call(NiagaraTools, TEXT("add_niagara_renderer"), Add, Result))
		{
			State.Fail(FString::Printf(TEXT("adding the default sprite renderer failed: %s"), *ErrorText(Result)));
			return false;
		}
	}

	Fixture.System->EnsureFullyLoaded();
	if (!Fixture.ArmDeterminism())
	{
		State.Fail(TEXT("The copied emitter has no versioned data on which to set determinism and seed."));
		return false;
	}
	Fixture.System->RequestCompile(false, nullptr, nullptr);
	Fixture.System->WaitForCompilationComplete(false, false);

	if (!State.Call(NiagaraTools, TEXT("get_niagara_module_inputs"), Read, Result))
	{
		State.Fail(FString::Printf(TEXT("Fresh readback inspection failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TSharedPtr<FJsonObject> ReadEmitterUpdate = FindStage(Result, TEXT("EmitterUpdate"));
	const TSharedPtr<FJsonObject> ReadParticleSpawn = FindStage(Result, TEXT("ParticleSpawn"));
	const TSharedPtr<FJsonObject> ReadParticleUpdate = FindStage(Result, TEXT("ParticleUpdate"));
	const TSharedPtr<FJsonObject> ReadSpawnRate = FindModule(ReadEmitterUpdate, TEXT("SpawnRate"), Unused);
	const TSharedPtr<FJsonObject> ReadEmitterState = FindModule(ReadEmitterUpdate, TEXT("EmitterState"), Unused);
	const TSharedPtr<FJsonObject> ReadBurst = FindModule(ReadEmitterUpdate, BurstName, Unused);
	const TSharedPtr<FJsonObject> ReadVelocity = FindModule(ReadParticleSpawn, TEXT("AddVelocity"), Unused);
	const TSharedPtr<FJsonObject> ReadInitialize = FindModule(ReadParticleSpawn, InitializeName, Unused);
	const TSharedPtr<FJsonObject> ReadColor = FindModule(ReadParticleUpdate, TEXT("Color"), ColorIndex);
	const TSharedPtr<FJsonObject> SpawnRateInput = FindPin(ReadSpawnRate, TEXT("SpawnRate"));
	const TSharedPtr<FJsonObject> LoopInput = FindPin(ReadEmitterState, TEXT("Loop Duration"));
	const TSharedPtr<FJsonObject> LoopBehaviorInput = FindPin(ReadEmitterState, TEXT("Loop Behavior"));
	const TSharedPtr<FJsonObject> CountInput = FindPin(ReadBurst, TEXT("Spawn Count"));
	const TSharedPtr<FJsonObject> VelocityInput = FindPin(ReadVelocity, TEXT("Velocity"));
	const TSharedPtr<FJsonObject> LifeModeInput = FindPin(ReadInitialize, TEXT("Lifetime Mode"));
	const TSharedPtr<FJsonObject> ColorModeInput = FindPin(ReadInitialize, TEXT("Color Mode"));
	const TSharedPtr<FJsonObject> SpriteModeInput = FindPin(ReadInitialize, TEXT("Sprite Size Mode"));
	const TSharedPtr<FJsonObject> LifeInput = FindPin(ReadInitialize, TEXT("Lifetime"));
	const TSharedPtr<FJsonObject> SizeInput = FindPin(ReadInitialize, TEXT("Uniform Sprite Size"));
	const TSharedPtr<FJsonObject> ColorInput = FindPin(ReadInitialize, TEXT("Color"));
	auto EnumIs = [](const TSharedPtr<FJsonObject>& Input, const FString& Entry) -> bool
	{
		const TSharedPtr<FJsonObject>* Value = nullptr;
		FString Name;
		return Input.IsValid() && Input->TryGetObjectField(TEXT("value"), Value) && Value && Value->IsValid()
			&& (*Value)->TryGetStringField(TEXT("name"), Name) && Name == Entry;
	};
	bool bColorEnabled = true;
	FString SizeType;
	const TSharedPtr<FJsonObject>* ColorObject = nullptr;
	const TSharedPtr<FJsonObject>* VelocityObject = nullptr;
	const bool bColorDisabled = ReadColor.IsValid() && ReadColor->TryGetBoolField(TEXT("enabled"), bColorEnabled) && !bColorEnabled;
	bool SizeVerified=SizeInput.IsValid()&&Nearly(SizeInput->TryGetField(TEXT("value")),SpriteSize);
	if(FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewRepeatCapture")))
	{
		SizeVerified=false;const TSharedPtr<FJsonObject>* Tree=nullptr;const TArray<TSharedPtr<FJsonValue>>* Children=nullptr;FString Source,Script;
		if(SizeInput.IsValid()&&SizeInput->TryGetStringField(TEXT("source"),Source)&&Source==TEXT("dynamic_input")
			&&SizeInput->TryGetStringField(TEXT("dynamic_input_script_path"),Script)&&Script==TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat")
			&&SizeInput->TryGetObjectField(TEXT("source_tree"),Tree)&&Tree&&(*Tree)->TryGetArrayField(TEXT("inputs"),Children)&&Children)
		{
			bool Min=false,Max=false;
			for(const auto& ChildValue:*Children)
			{
				const TSharedPtr<FJsonObject>* Child=nullptr,*ChildSource=nullptr;FString Name,Kind;double Value=0;
				if(!ChildValue->TryGetObject(Child)||!Child||!(*Child)->TryGetStringField(TEXT("input_name"),Name)
					||!(*Child)->TryGetObjectField(TEXT("source"),ChildSource)||!ChildSource
					||!(*ChildSource)->TryGetStringField(TEXT("kind"),Kind)||Kind!=TEXT("literal")||!(*ChildSource)->TryGetNumberField(TEXT("value"),Value))continue;
				if(Name==TEXT("Module.Minimum")||Name==TEXT("Minimum"))Min=Value==32;
				if(Name==TEXT("Module.Maximum")||Name==TEXT("Maximum"))Max=Value==96;
			}
			SizeVerified=Min&&Max;
		}
	}
	if (!SpawnRateInput.IsValid() || !LoopInput.IsValid() || !LoopBehaviorInput.IsValid() || !CountInput.IsValid()
		|| !VelocityInput.IsValid() || !LifeModeInput.IsValid() || !ColorModeInput.IsValid() || !SpriteModeInput.IsValid()
		|| !LifeInput.IsValid() || !SizeInput.IsValid() || !ColorInput.IsValid()
		|| !Nearly(SpawnRateInput->TryGetField(TEXT("value")), 0.0)
		|| !Nearly(LoopInput->TryGetField(TEXT("value")), LoopDurationSeconds)
		|| !EnumIs(LoopBehaviorInput, LoopBehaviorEntry)
		|| !Nearly(CountInput->TryGetField(TEXT("value")), Fixture.SpawnCount)
		|| !EnumIs(LifeModeInput, LifetimeModeEntry)
		|| !EnumIs(ColorModeInput, ColorModeEntry)
		|| !EnumIs(SpriteModeInput, SpriteModeEntry)
		|| !SizeInput->TryGetStringField(TEXT("write_type"), SizeType) || SizeType != TEXT("float")
		|| !SizeVerified
		|| !VelocityInput->TryGetObjectField(TEXT("value"), VelocityObject) || !VelocityObject || !VelocityObject->IsValid()
		|| !Nearly((*VelocityObject)->TryGetField(TEXT("x")), 0.0)
		|| !Nearly((*VelocityObject)->TryGetField(TEXT("y")), 0.0)
		|| !Nearly((*VelocityObject)->TryGetField(TEXT("z")), 0.0)
		|| !Nearly(LifeInput->TryGetField(TEXT("value")), LifetimeSeconds)
		|| !ColorInput->TryGetObjectField(TEXT("value"), ColorObject) || !ColorObject || !ColorObject->IsValid()
		|| !Nearly((*ColorObject)->TryGetField(TEXT("r")), 0.0)
		|| !Nearly((*ColorObject)->TryGetField(TEXT("g")), 4.0)
		|| !Nearly((*ColorObject)->TryGetField(TEXT("b")), 0.0)
		|| !Nearly((*ColorObject)->TryGetField(TEXT("a")), 1.0)
		|| !bColorDisabled)
	{
		State.Fail(TEXT("Fresh readback did not match the authored switches, lifetime, color channels, uniform sprite size, loop policy, or spawn count."));
		return false;
	}

	TSharedRef<FJsonObject> Inspect = MakeShared<FJsonObject>();
	Inspect->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	if (!State.Call(NiagaraTools, TEXT("inspect_niagara_system"), Inspect, Result))
	{
		State.Fail(FString::Printf(TEXT("emitter metadata inspection failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	const TSharedPtr<FJsonObject>* EmitterObject = nullptr;
	bool bFoundEmitter = false;
	if (Result->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters)
	{
		for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
		{
			FString Name;
			if (EmitterValue.IsValid() && EmitterValue->TryGetObject(EmitterObject) && EmitterObject
				&& (*EmitterObject)->TryGetStringField(TEXT("name"), Name) && Name == EmitterName)
			{
				bFoundEmitter = true;
				break;
			}
		}
	}
	bool bDeterministic = false;
	bool bLocalSpace = false;
	double Seed = 0.0;
	FString SimTarget;
	if (!bFoundEmitter || !EmitterObject || !(*EmitterObject)->TryGetBoolField(TEXT("local_space"), bLocalSpace))
	{
		State.Fail(TEXT("Emitter metadata is missing required local_space."));
		return false;
	}
	if (State.Test)
	{
		State.Test->AddInfo(FString::Printf(
			TEXT("%s local_space %s"), *Fixture.ObjectPath, bLocalSpace ? TEXT("true") : TEXT("false")));
	}
	if (!(*EmitterObject)->TryGetBoolField(TEXT("determinism"), bDeterministic) || !bDeterministic
		|| !(*EmitterObject)->TryGetNumberField(TEXT("random_seed"), Seed) || !FMath::IsNearlyEqual(Seed, static_cast<double>(DeterministicSeed), 0.001)
		|| !(*EmitterObject)->TryGetStringField(TEXT("sim_target"), SimTarget) || SimTarget != TEXT("CPUSim"))
	{
		State.Fail(FString::Printf(
			TEXT("Emitter metadata did not read determinism, seed %d, and CPUSim. sim_target='%s'."),
			DeterministicSeed, *SimTarget));
		return false;
	}

	TSharedRef<FJsonObject> Diagnostics = MakeShared<FJsonObject>();
	Diagnostics->SetStringField(TEXT("asset_path"), Fixture.ObjectPath);
	bool bHealthy = false;
	bool bOutstanding = true;
	double ErrorScripts = -1.0;
	if (!State.Call(ReviewTools, TEXT("get_niagara_compile_diagnostics"), Diagnostics, Result)
		|| !Result->TryGetBoolField(TEXT("compile_healthy"), bHealthy) || !bHealthy
		|| !Result->TryGetBoolField(TEXT("outstanding_compilation"), bOutstanding) || bOutstanding
		|| !Result->TryGetNumberField(TEXT("error_script_count"), ErrorScripts) || ErrorScripts != 0.0)
	{
		State.Fail(FString::Printf(TEXT("compile is not ready: %s"), *ErrorText(Result)));
		return false;
	}
	if (!State.Call(NiagaraTools, TEXT("get_niagara_renderer_properties"), RendererRead, Result))
	{
		State.Fail(FString::Printf(TEXT("fresh renderer inspection failed: %s"), *ErrorText(Result)));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* FreshEmitters = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* FreshRenderers = nullptr;
	int32 FreshSpriteCount = 0;
	FString FreshMaterial;
	if (Result->TryGetArrayField(TEXT("emitters"), FreshEmitters) && FreshEmitters)
	{
		for (const TSharedPtr<FJsonValue>& EmitterValue : *FreshEmitters)
		{
			const TSharedPtr<FJsonObject>* Emitter = nullptr;
			FString Name;
			if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter
				|| !(*Emitter)->TryGetStringField(TEXT("name"), Name) || Name != EmitterName
				|| !(*Emitter)->TryGetArrayField(TEXT("renderers"), FreshRenderers) || !FreshRenderers)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& RendererValue : *FreshRenderers)
			{
				const TSharedPtr<FJsonObject>* Renderer = nullptr;
				FString ClassName;
				if (!RendererValue.IsValid() || !RendererValue->TryGetObject(Renderer) || !Renderer
					|| !(*Renderer)->TryGetStringField(TEXT("class"), ClassName)
					|| ClassName != TEXT("NiagaraSpriteRendererProperties"))
				{
					continue;
				}
				++FreshSpriteCount;
				const TArray<TSharedPtr<FJsonValue>>* Properties = nullptr;
				if (!(*Renderer)->TryGetArrayField(TEXT("properties"), Properties) || !Properties)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& PropertyValue : *Properties)
				{
					const TSharedPtr<FJsonObject>* Property = nullptr;
					FString PropertyName;
					if (PropertyValue.IsValid() && PropertyValue->TryGetObject(Property) && Property
						&& (*Property)->TryGetStringField(TEXT("name"), PropertyName) && PropertyName == TEXT("Material"))
					{
						const TSharedPtr<FJsonValue> MaterialValue = (*Property)->TryGetField(TEXT("value"));
						if (MaterialValue.IsValid())
						{
							MaterialValue->TryGetString(FreshMaterial);
						}
					}
				}
			}
		}
	}
	const FVersionedNiagaraEmitter FreshInstance = Fixture.System.IsValid() && Fixture.System->GetEmitterHandles().Num() == 1
		? Fixture.System->GetEmitterHandles()[0].GetInstance()
		: FVersionedNiagaraEmitter();
	const FVersionedNiagaraEmitterData* FreshData = FreshInstance.Emitter ? FreshInstance.GetEmitterData() : nullptr;
	const UNiagaraSpriteRendererProperties* NativeSprite = nullptr;
	int32 NativeSpriteCount = 0;
	if (FreshData)
	{
		for (const UNiagaraRendererProperties* Renderer : FreshData->GetRenderers())
		{
			if (const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				++NativeSpriteCount;
				NativeSprite = Sprite;
			}
		}
	}
	const UMaterialInterface* NativeMaterial = NativeSprite ? NativeSprite->Material.Get() : nullptr;
	if (FreshSpriteCount != 1 || FreshMaterial != DefaultSpriteMaterialPath
		|| NativeSpriteCount != 1 || !NativeMaterial
		|| NativeMaterial->GetPathName() != DefaultSpriteMaterialPath
		|| !NativeMaterial->GetUsageByFlag(MATUSAGE_NiagaraSprites))
	{
		State.Fail(FString::Printf(
			TEXT("Sprite material did not read back as %s with Niagara Sprites usage. public '%s' native %s."),
			DefaultSpriteMaterialPath, *FreshMaterial, NativeMaterial ? *NativeMaterial->GetPathName() : TEXT("null")));
		return false;
	}
	return Fixture.ScratchAbsent();
}

TSharedRef<FJsonObject> CaptureRequest(const FString& SessionId)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("review_session_id"), SessionId);
	Input->SetNumberField(TEXT("start_seconds"), SequenceStartSeconds);
	Input->SetNumberField(TEXT("end_seconds"), SequenceEndSeconds);
	Input->SetNumberField(TEXT("frame_count"), FrameCount);
	if(FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewExplicitTimes")))
	{
		Input->RemoveField(TEXT("start_seconds"));Input->RemoveField(TEXT("end_seconds"));Input->RemoveField(TEXT("frame_count"));
		Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(SequenceStartSeconds),MakeShared<FJsonValueNumber>(ActiveAgeSeconds),MakeShared<FJsonValueNumber>(1.45)});
	}
	Input->SetNumberField(TEXT("horizontal_fov_degrees"), CameraFovDegrees);
	Input->SetNumberField(TEXT("simulation_step_seconds"), 1.0 / 60.0);
	Input->SetBoolField(TEXT("sample_cpu_particles"), false);
	if (FParse::Param(FCommandLine::Get(), TEXT("ForgeReviewCaptureLocks")))
	{
		Input->SetNumberField(TEXT("manual_exposure_ev100"), 1.0);
		Input->SetNumberField(TEXT("random_seed_offset"), 17);
	}
	Input->SetObjectField(TEXT("camera_location"), Xyz(0.0, -CameraDistance, ActorZ));
	Input->SetObjectField(TEXT("look_at_location"), Xyz(0.0, 0.0, ActorZ));
	Input->SetBoolField(TEXT("continuous_simulation"),FParse::Param(FCommandLine::Get(),TEXT("ForgeArtReviewContinuous")));
	return Input;
}

TArray<TSharedRef<FRunState>>& UnresolvedSpriteFixtures();

class FSpriteSequenceCommand final : public IAutomationLatentCommand
{
public:
	explicit FSpriteSequenceCommand(const TSharedRef<FRunState>& InState) : State(InState) {}

	virtual ~FSpriteSequenceCommand() override
	{
		Cleanup();
	}

	virtual bool Update() override
	{
		if (State->bCleaned)
		{
			return true;
		}
		switch (Phase)
		{
		case EPhase::BeginEffect:
			if (!State->Effect.System.IsValid() || !Begin(State->Effect.ObjectPath, TEXT("effect"))) return Finish();
			Phase = EPhase::Warm;
			WarmTarget = &State->EffectPaths;
			WarmAges = &State->EffectAges;
			NextAfterWarm = EPhase::EndEffect;
			return false;
		case EPhase::Warm:
			return Warm();
		case EPhase::Retry:
			return Retry();
		case EPhase::EndEffect:
			if (!EndSession()) return Finish();
			Phase = FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewRepeatCapture"))?EPhase::BeginRepeatedEffect:EPhase::BeginControl;
			return false;
		case EPhase::BeginRepeatedEffect:
			if (!Begin(State->Effect.ObjectPath,TEXT("effect repeat")))return Finish();
			Phase=EPhase::Warm;WarmTarget=&State->RepeatedEffectPaths;WarmAges=nullptr;NextAfterWarm=EPhase::EndRepeatedEffect;
			return false;
		case EPhase::EndRepeatedEffect:
			if (!EndSession())return Finish();
			Phase=EPhase::BeginControl;
			return false;
		case EPhase::BeginControl:
			if (!State->Control.System.IsValid() || !Begin(State->Control.ObjectPath, TEXT("control"))) return Finish();
			Phase = EPhase::Warm;
			WarmTarget = &State->ControlPaths;
			WarmAges = nullptr;
			NextAfterWarm = EPhase::EndControl;
			return false;
		case EPhase::EndControl:
			if (!EndSession()) return Finish();
			Phase = EPhase::BeginStability;
			return false;
		case EPhase::BeginStability:
			if (!State->Control.System.IsValid() || !Begin(State->Control.ObjectPath, TEXT("control stability"))) return Finish();
			Phase = EPhase::Warm;
			WarmTarget = &State->StabilityPaths;
			WarmAges = nullptr;
			NextAfterWarm = EPhase::EndStability;
			return false;
		case EPhase::EndStability:
			if (!EndSession()) return Finish();
			Judge();
			return Finish();
		default:
			return Finish();
		}
	}

private:
	enum class EPhase
	{
		BeginEffect,
		Warm,
		Retry,
		EndEffect,
		BeginRepeatedEffect,
		EndRepeatedEffect,
		BeginControl,
		EndControl,
		BeginStability,
		EndStability
	};

	bool Begin(const FString& ObjectPath, const TCHAR* Label)
	{
		if (!FViewSnapshot::FindPerspectiveViewport())
		{
			State->Fail(TEXT("NO_LEVEL_VIEWPORT: rendered capture is unverified. This is not a pass."));
			return false;
		}
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("system_path"), ObjectPath);
		Input->SetStringField(TEXT("placement_mode"), TEXT("world"));
		Input->SetObjectField(TEXT("transform"), MakeShared<FJsonObject>());
		Input->GetObjectField(TEXT("transform"))->SetObjectField(TEXT("location"), Xyz(0.0, 0.0, ActorZ));
		TSharedPtr<FJsonObject> Result;
		FString SessionId;
		FString ActorPath;
		FString ComponentPath;
		FString SystemPath;
		bool bTransient = false;
		if (!State->Call(ReviewTools, TEXT("begin_vfx_review_session"), Input, Result)
			|| !Result->TryGetStringField(TEXT("review_session_id"), SessionId) || SessionId.IsEmpty()
			|| !Result->TryGetStringField(TEXT("actor_path"), ActorPath) || ActorPath.IsEmpty()
			|| !Result->TryGetStringField(TEXT("component_path"), ComponentPath) || ComponentPath.IsEmpty()
			|| !Result->TryGetStringField(TEXT("system_path"), SystemPath) || SystemPath != ObjectPath
			|| !Result->TryGetBoolField(TEXT("transient_actor"), bTransient) || !bTransient)
		{
			State->Fail(FString::Printf(TEXT("begin %s failed or returned a malformed identity receipt: %s"), Label, *ErrorText(Result)));
			return false;
		}
		State->ActiveSessionId = SessionId;
		State->ActiveActorPath = ActorPath;
		State->ActiveComponentPath = ComponentPath;
		return true;
	}

	bool Warm()
	{
		TSharedPtr<FJsonObject> Result;
		State->Registry.ExecuteTool(ReviewTools, TEXT("capture_vfx_review_sequence"), CaptureRequest(State->ActiveSessionId), Result);
		FString Code;
		bool bRetryable = false;
		if (!Result.IsValid() || !Result->TryGetStringField(TEXT("error_code"), Code))
		{
			State->Fail(FString::Printf(TEXT("malformed warmup receipt: %s"), *ErrorText(Result)));
			return Finish();
		}
		if (Code == TEXT("NO_LEVEL_VIEWPORT"))
		{
			State->Fail(TEXT("NO_LEVEL_VIEWPORT: rendered capture is unverified. This is not a pass."));
			return Finish();
		}
		if (Code != TEXT("RENDER_WARMUP_REQUIRED") || !Result->TryGetBoolField(TEXT("retryable"), bRetryable) || !bRetryable)
		{
			State->Fail(FString::Printf(
				TEXT("The first capture did not return one retryable warmup. Result: %s"), *ErrorText(Result)));
			return Finish();
		}
		WarmupFrame = GFrameCounter;
		bAwaitLaterFrame = true;
		StallCount = 0;
		Phase = EPhase::Retry;
		return false;
	}

	bool Retry()
	{
		if (bAwaitLaterFrame)
		{
			if (GFrameCounter == WarmupFrame)
			{
				if (++StallCount >= FrameStallLimit)
				{
					State->Fail(FString::Printf(
						TEXT("The editor frame counter stayed at %llu for %d latent updates, so the warmup retry never reached a later frame."),
						WarmupFrame, StallCount));
					return Finish();
				}
				return false;
			}
			bAwaitLaterFrame = false;
		}
		TSharedPtr<FJsonObject> Result;
		if (!State->Call(ReviewTools, TEXT("capture_vfx_review_sequence"), CaptureRequest(State->ActiveSessionId), Result))
		{
			State->Fail(FString::Printf(TEXT("capture on a later editor frame failed: %s"), *ErrorText(Result)));
			return Finish();
		}
		if (!CollectFrames(Result))
		{
			return Finish();
		}
		Phase = NextAfterWarm;
		return false;
	}

	bool CollectFrames(const TSharedPtr<FJsonObject>& Result)
	{
		FString SourceRevision, CapturedSystem, CapturedProject, EngineVersion, CapturedAt;
		bool RevisionUnchanged = false;
		if (!Result.IsValid()
			|| !Result->TryGetStringField(TEXT("source_revision"), SourceRevision) || SourceRevision.IsEmpty()
			|| !Result->TryGetStringField(TEXT("system_path"), CapturedSystem)
			|| CapturedSystem != ((WarmTarget == &State->EffectPaths||WarmTarget == &State->RepeatedEffectPaths) ? State->Effect.ObjectPath : State->Control.ObjectPath)
			|| !Result->TryGetStringField(TEXT("project_dir"), CapturedProject)
			|| !FPaths::IsSamePath(CapturedProject, FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))
			|| !Result->TryGetStringField(TEXT("engine_version"), EngineVersion) || EngineVersion.IsEmpty()
			|| !Result->TryGetStringField(TEXT("captured_at_utc"), CapturedAt) || CapturedAt.IsEmpty()
			|| !Result->TryGetBoolField(TEXT("source_revision_unchanged"), RevisionUnchanged) || !RevisionUnchanged)
		{
			State->Fail(TEXT("Capture provenance is missing or belongs to a different source/project."));
			return false;
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("ForgeReviewCaptureLocks")))
		{
			bool ExposureFixed = false, SeedLocked = false;
			double EV = 0, SeedOffset = 0;
			if (!Result.IsValid()
				|| !Result->TryGetBoolField(TEXT("exposure_fixed"), ExposureFixed) || !ExposureFixed
				|| !Result->TryGetBoolField(TEXT("random_seed_offset_locked"), SeedLocked) || !SeedLocked
				|| !Result->TryGetNumberField(TEXT("exposure_ev100"), EV) || EV != 1.0
				|| !Result->TryGetNumberField(TEXT("random_seed_offset"), SeedOffset) || SeedOffset != 17)
			{
				State->Fail(TEXT("Capture lock receipt does not prove requested native exposure/seed state."));
				return false;
			}
		}
		FString SessionId;
		FString CameraMode;
		double FrameCountValue = 0.0;
		double Fov = 0.0;
		double StartSeconds = 0.0;
		double EndSeconds = 0.0;
		if (!WarmTarget || !Result.IsValid()
			|| !Result->TryGetStringField(TEXT("review_session_id"), SessionId) || SessionId != State->ActiveSessionId
			|| !Result->TryGetNumberField(TEXT("frame_count"), FrameCountValue) || FrameCountValue != FrameCount
			|| !Result->TryGetStringField(TEXT("camera_mode"), CameraMode) || CameraMode != TEXT("explicit")
			|| !Result->TryGetNumberField(TEXT("horizontal_fov_degrees"), Fov) || !FMath::IsNearlyEqual(Fov, CameraFovDegrees, 0.001)
			|| !Result->TryGetNumberField(TEXT("start_seconds"), StartSeconds) || !FMath::IsNearlyEqual(StartSeconds, SequenceStartSeconds, 0.001)
			|| !Result->TryGetNumberField(TEXT("end_seconds"), EndSeconds) || !FMath::IsNearlyEqual(EndSeconds, FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewExplicitTimes"))?1.45:SequenceEndSeconds, 0.001))
		{
			State->Fail(TEXT("Malformed capture receipt: identity, FOV, or age range is missing or does not match the request."));
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Frames = nullptr;
		if (!Result->TryGetArrayField(TEXT("frames"), Frames) || !Frames || Frames->Num() != FrameCount)
		{
			State->Fail(TEXT("Capture did not return exactly three frames."));
			return false;
		}
        if(FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewCaptureLocks")))
        {
            State->Test->TestTrue(TEXT("Receipt records exposure during capture"),Result->GetBoolField(TEXT("exposure_fixed")));
            State->Test->TestEqual(TEXT("Receipt EV is captured EV, not restored viewport EV"),Result->GetNumberField(TEXT("exposure_ev100")),1.0);
        }
        if(FParse::Param(FCommandLine::Get(),TEXT("ForgeArtReviewContinuous")))
        {
            State->Test->TestTrue(TEXT("Continuous flag recorded"),Result->GetBoolField(TEXT("continuous_simulation")));
            State->Test->TestEqual(TEXT("One initialization in recorded segment"),Result->GetNumberField(TEXT("recorded_segment_reinitializations")),1.0);
            // The zero-spawn control can complete before the final requested age.
            if(WarmAges)State->Test->TestTrue(TEXT("Effect observed age advances to requested samples"),Result->GetBoolField(TEXT("simulation_progress_verified")));
            State->Test->TestFalse(TEXT("Capture alone never accepts art"),Result->GetBoolField(TEXT("handoff_ready")));
        }
		const FString ReviewRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("VFXForge/Reviews"));
		const double ExpectedAges[FrameCount] = { SequenceStartSeconds, ActiveAgeSeconds, FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewExplicitTimes"))?1.45:SequenceEndSeconds };
		WarmTarget->Reset();
		if (WarmAges)
		{
			WarmAges->Reset();
		}
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			const TSharedPtr<FJsonObject>* Frame = nullptr;
			if (!(*Frames)[Index].IsValid() || !(*Frames)[Index]->TryGetObject(Frame) || !Frame)
			{
				State->Fail(TEXT("A capture frame is not an object."));
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Samples = nullptr;
			if ((*Frame)->TryGetArrayField(TEXT("cpu_particle_samples"), Samples) && Samples && Samples->Num() > 0)
			{
				State->Fail(TEXT("sample_cpu_particles=false still returned particle samples."));
				return false;
			}
			double Age = 0.0;
			if (!(*Frame)->TryGetNumberField(TEXT("simulation_age"), Age) || !FMath::IsNearlyEqual(Age, ExpectedAges[Index], 0.001))
			{
				State->Fail(FString::Printf(TEXT("Frame %d age %f is not the authored sample."), Index, Age));
				return false;
			}
			FString Path;
			if (!(*Frame)->TryGetStringField(TEXT("file_path"), Path) || Path.IsEmpty())
			{
				State->Fail(TEXT("Malformed capture receipt: a frame is missing file_path."));
				return false;
			}
			FPaths::NormalizeFilename(Path);
			FString ActualHash,RecordedHash;VFXForgeSourceArt::FFailure HashFailure;
			if(!(*Frame)->TryGetStringField(TEXT("png_sha256"),RecordedHash)||!VFXForgeSourceArt::HashFile(Path,ActualHash,HashFailure)||!ActualHash.Equals(RecordedHash,ESearchCase::IgnoreCase))
			{State->Fail(TEXT("Captured PNG must match its per-frame SHA256 receipt."));return false;}
			const FString FullPath = FPaths::ConvertRelativePathToFull(Path);
			FString CanonicalCapture;
			if (!FPaths::IsUnderDirectory(FullPath, ReviewRoot) && !VFXForgeCaptureNaming::CanonicalCaptureDirectory(FPaths::GetPath(FullPath), CanonicalCapture))
			{
				State->Fail(FString::Printf(TEXT("Frame path is outside declared legacy/numbered capture roots: %s"), *FullPath));
				return false;
			}
			WarmTarget->Add(FullPath);
			if (WarmAges)
			{
				WarmAges->Add(Age);
				FString BoundsSource;
				bool bBoundsValid = false;
				const TSharedPtr<FJsonObject>* Bounds = nullptr;
				const TSharedPtr<FJsonObject>* MinObject = nullptr;
				const TSharedPtr<FJsonObject>* MaxObject = nullptr;
				FVector Min = FVector::ZeroVector;
				FVector Max = FVector::ZeroVector;
				auto FiniteAxis = [](const TSharedPtr<FJsonObject>& Value, const TCHAR* Axis, double& Out) -> bool
				{
					return Value.IsValid() && Value->TryGetNumberField(Axis, Out) && FMath::IsFinite(Out);
				};
				double MinX = 0.0;
				double MinY = 0.0;
				double MinZ = 0.0;
				double MaxX = 0.0;
				double MaxY = 0.0;
				double MaxZ = 0.0;
				const bool bBoundsReceipt = (*Frame)->TryGetStringField(TEXT("runtime_bounds_source"), BoundsSource) && !BoundsSource.IsEmpty()
					&& (*Frame)->TryGetObjectField(TEXT("runtime_bounds"), Bounds) && Bounds && Bounds->IsValid()
					&& (*Bounds)->TryGetBoolField(TEXT("valid"), bBoundsValid)
					&& (*Bounds)->TryGetObjectField(TEXT("min"), MinObject) && MinObject
					&& (*Bounds)->TryGetObjectField(TEXT("max"), MaxObject) && MaxObject
					&& FiniteAxis(*MinObject, TEXT("x"), MinX) && FiniteAxis(*MinObject, TEXT("y"), MinY) && FiniteAxis(*MinObject, TEXT("z"), MinZ)
					&& FiniteAxis(*MaxObject, TEXT("x"), MaxX) && FiniteAxis(*MaxObject, TEXT("y"), MaxY) && FiniteAxis(*MaxObject, TEXT("z"), MaxZ);
				if (!bBoundsReceipt)
				{
					State->Fail(FString::Printf(TEXT("Malformed effect frame %d bounds receipt."), Index));
					return false;
				}
				Min = FVector(MinX, MinY, MinZ);
				Max = FVector(MaxX, MaxY, MaxZ);
				const FVector Center = (Min + Max) * 0.5;
				if (State->Test)
				{
					State->Test->AddInfo(FString::Printf(
						TEXT("effect frame %d bounds source %s valid %s min (%.3f, %.3f, %.3f) max (%.3f, %.3f, %.3f) center (%.3f, %.3f, %.3f)"),
						Index, *BoundsSource, bBoundsValid ? TEXT("true") : TEXT("false"),
						Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z, Center.X, Center.Y, Center.Z));
				}
				if (Index < 2)
				{
					const FVector LookAt(0.0, 0.0, ActorZ);
					if (!bBoundsValid || BoundsSource != TEXT("emitter_runtime_union") || FVector::Dist(Center, LookAt) > BoundsCenterTolerance)
					{
						State->Fail(FString::Printf(
							TEXT("Active frame %d is not an emitter_runtime_union box centered within %.1f of the look-at. source %s valid %s center (%.3f, %.3f, %.3f). Bounds are not pixel success."),
							Index, BoundsCenterTolerance, *BoundsSource, bBoundsValid ? TEXT("true") : TEXT("false"),
							Center.X, Center.Y, Center.Z));
						return false;
					}
				}
			}
		}
		if (State->Test)
		{
			State->Test->AddInfo(FString::Printf(TEXT("Retained capture %s"), *FPaths::GetPath((*WarmTarget)[0])));
		}
		return true;
	}

	bool ActorReleased(const FString& Path, FString& Why) const
	{
		if (Path.IsEmpty())
		{
			Why = TEXT("the actor path is empty");
			return false;
		}
		AActor* Actor = FindObject<AActor>(nullptr, *Path);
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() == nullptr)
		{
			return true;
		}
		Why = TEXT("the actor is still a live world member");
		return false;
	}

	bool ComponentReleased(const FString& Path, FString& Why) const
	{
		if (Path.IsEmpty())
		{
			Why = TEXT("the component path is empty");
			return false;
		}
		UActorComponent* Component = FindObject<UActorComponent>(nullptr, *Path);
		if (!IsValid(Component) || !Component->IsRegistered())
		{
			return true;
		}
		if (UNiagaraComponent* Niagara = Cast<UNiagaraComponent>(Component))
		{
			const FNiagaraSystemInstanceControllerPtr Controller = Niagara->GetSystemInstanceController();
			if (Controller.IsValid() && Controller->IsValid())
			{
				Why = TEXT("the Niagara component is still registered and its system controller is live");
				return false;
			}
		}
		Why = TEXT("the component is still registered");
		return false;
	}

	bool EndSession()
	{
		if (!State->ActiveSessionId.IsEmpty())
		{
			TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
			Input->SetStringField(TEXT("review_session_id"), State->ActiveSessionId);
			TSharedPtr<FJsonObject> Result;
			const bool bEnded = State->Call(ReviewTools, TEXT("end_vfx_review_session"), Input, Result);
			if (!bEnded)
			{
				State->Fail(FString::Printf(TEXT("end review failed: %s"), *ErrorText(Result)));
				return false;
			}
			const FString EndedSessionId = State->ActiveSessionId;
			State->ActiveSessionId.Reset();
			bool bSuccess = false;
			FString EndedId;
			FString DestroyedPath;
			if (!Result->TryGetBoolField(TEXT("success"), bSuccess) || !bSuccess
				|| !Result->TryGetStringField(TEXT("review_session_id"), EndedId) || EndedId != EndedSessionId
				|| !Result->TryGetStringField(TEXT("destroyed_actor_path"), DestroyedPath) || DestroyedPath.IsEmpty())
			{
				State->Fail(TEXT("malformed end receipt: success, review_session_id, or destroyed_actor_path is missing. The session id was consumed by the tool and is not retried."));
				return false;
			}
		}
		if (State->ActiveActorPath.IsEmpty() && State->ActiveComponentPath.IsEmpty())
		{
			return true;
		}
		FString ActorWhy;
		FString ComponentWhy;
		if (!ActorReleased(State->ActiveActorPath, ActorWhy) || !ComponentReleased(State->ActiveComponentPath, ComponentWhy))
		{
			State->Fail(FString::Printf(
				TEXT("unresolved cleanup: %s; %s. DestroySession calls DestroyActor and does not guarantee the UObject is gone, the viewport is restored, or a dirty world stays unchanged."),
				*ActorWhy, *ComponentWhy));
			return false;
		}
		State->ActiveActorPath.Reset();
		State->ActiveComponentPath.Reset();
		return true;
	}

	void Judge()
	{
		if (State->Test)
		{
			State->Test->AddInfo(FString::Printf(
				TEXT("capture paths effect [%s] control [%s] stability [%s]"),
				*FString::Join(State->EffectPaths, TEXT(" ")),
				*FString::Join(State->ControlPaths, TEXT(" ")),
				*FString::Join(State->StabilityPaths, TEXT(" "))));
		}
		FPixels Effect[FrameCount];
		FPixels Control[FrameCount];
		FPixels Stability[FrameCount];
		FString DecodeError;
		if (State->EffectPaths.Num() != FrameCount || State->ControlPaths.Num() != FrameCount || State->StabilityPaths.Num() != FrameCount)
		{
			State->Fail(TEXT("Capture did not retain three paths for the effect, control, and stability sessions."));
			return;
		}
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			if (!DecodePng(State->EffectPaths[Index], Effect[Index], DecodeError)
				|| !DecodePng(State->ControlPaths[Index], Control[Index], DecodeError)
				|| !DecodePng(State->StabilityPaths[Index], Stability[Index], DecodeError))
			{
				State->Fail(DecodeError);
				return;
			}
			if (Effect[Index].Width != Effect[0].Width || Effect[Index].Height != Effect[0].Height
				|| Control[Index].Width != Effect[0].Width || Control[Index].Height != Effect[0].Height
				|| Stability[Index].Width != Effect[0].Width || Stability[Index].Height != Effect[0].Height)
			{
				State->Fail(TEXT("Effect and control frames do not share one resolution."));
				return;
			}
		}
		double FullDrift[FrameCount];
		if (FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewRepeatCapture")))
		{
			if (State->RepeatedEffectPaths.Num()!=FrameCount){State->Fail(TEXT("Repeat effect capture missing frames."));return;}
			for (int32 Index=0;Index<FrameCount;++Index)
			{
				FPixels Repeated;
				if (!DecodePng(State->RepeatedEffectPaths[Index],Repeated,DecodeError)) {State->Fail(DecodeError);return;}
				if (Repeated.Width!=Effect[Index].Width||Repeated.Height!=Effect[Index].Height){State->Fail(TEXT("Repeated effect resolution changed."));return;}
				const double Full=MeanAbsoluteChannel(Effect[Index],Repeated,false),Roi=MeanAbsoluteChannel(Effect[Index],Repeated,true);
				if(State->Test)State->Test->AddInfo(FString::Printf(TEXT("Random-size effect repeated frame%d full MAE %.9f ROI MAE %.9f (normalized RGB); original %s repeated %s"),Index,Full,Roi,*State->EffectPaths[Index],*State->RepeatedEffectPaths[Index]));
				if(Full>StabilityMaxMeanAbs||Roi>StabilityMaxMeanAbs){State->Fail(TEXT("Repeated randomized effect exceeds existing raster stability tolerance; not repeatable."));return;}
			}
		}
		double RoiDrift[FrameCount];
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			FullDrift[Index] = MeanAbsoluteChannel(Control[Index], Stability[Index], false);
			RoiDrift[Index] = MeanAbsoluteChannel(Control[Index], Stability[Index], true);
		}
		const double Onset = MeanAbsoluteChannel(Effect[0], Control[0], true);
		const double Active = MeanAbsoluteChannel(Effect[1], Control[1], true);
		const double Decay = MeanAbsoluteChannel(Effect[2], Control[2], true);
		if (State->Test)
		{
			State->Test->AddInfo(FString::Printf(
				TEXT("measured full drift %.6f %.6f %.6f; center ROI drift %.6f %.6f %.6f; occupancy onset %.6f active %.6f decay %.6f. Fixed diagnostic tolerances full/ROI %.6f and occupancy floor %.6f are not calibration proof."),
				FullDrift[0], FullDrift[1], FullDrift[2], RoiDrift[0], RoiDrift[1], RoiDrift[2],
				Onset, Active, Decay, StabilityMaxMeanAbs, OccupancyMinMeanAbs));
		}
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			if (FullDrift[Index] > StabilityMaxMeanAbs || RoiDrift[Index] > StabilityMaxMeanAbs)
			{
				State->Fail(FString::Printf(
					TEXT("INCONCLUSIVE: repeated control frame %d full drift %.6f ROI drift %.6f exceeds %.6f. Background drift is not ruled out, so this is not a raster pass."),
					Index, FullDrift[Index], RoiDrift[Index], StabilityMaxMeanAbs));
				return;
			}
		}
		if (Onset < OccupancyMinMeanAbs || Active < OccupancyMinMeanAbs || Decay > StabilityMaxMeanAbs || Active <= Decay)
		{
			State->Fail(FString::Printf(
				TEXT("Sprite occupancy does not follow the authored lifetime. ROI mean abs onset %.6f active %.6f decay %.6f; floor %.6f stability %.6f."),
				Onset, Active, Decay, OccupancyMinMeanAbs, StabilityMaxMeanAbs));
		}
	}

	bool Finish()
	{
		Cleanup();
		return true;
	}

	void Cleanup()
	{
		if (State->bCleaned)
		{
			return;
		}
		State->bCleaned = true;
		if (!EndSession())
		{
			State->Fail(TEXT("unresolved cleanup: the review session or its actor is still owned. RAM fixtures stay strongly referenced and were not released."));
			UnresolvedSpriteFixtures().Add(State);
		}
		else
		{
			State->Effect.Release();
			State->Control.Release();
		}
		if (GEditor && GEditor->GetEditorWorldContext().World())
		{
			const bool bDirty = GEditor->GetEditorWorldContext().World()->GetOutermost()->IsDirty();
			if (bDirty != State->OriginalView.bWorldDirty)
			{
				State->Fail(FString::Printf(
					TEXT("World dirty changed from %s to %s and was left as observed."),
					State->OriginalView.bWorldDirty ? TEXT("dirty") : TEXT("clean"),
					bDirty ? TEXT("dirty") : TEXT("clean")));
			}
		}
		FLevelEditorViewportClient* Viewport = FViewSnapshot::FindPerspectiveViewport();
		if (!State->OriginalView.bValid || !Viewport)
		{
			State->Fail(TEXT("The original Perspective viewport is gone, so camera restoration failed."));
		}
		else
		{
			const bool bRestored = Viewport->GetViewLocation().Equals(State->OriginalView.Location, 0.01)
				&& Viewport->GetViewRotation().Equals(State->OriginalView.Rotation, 0.01f)
				&& FMath::IsNearlyEqual(Viewport->ViewFOV, State->OriginalView.Fov, 0.01f)
				&& Viewport->GetViewMode() == State->OriginalView.ViewMode
				&& Viewport->IsInGameView() == State->OriginalView.bGameView
				&& ((Viewport->EngineShowFlags.BillboardSprites != 0) == State->OriginalView.bBillboards)
				&& ((Viewport->EngineShowFlags.ModeWidgets != 0) == State->OriginalView.bModeWidgets)
				&& ((Viewport->EngineShowFlags.SelectionOutline != 0) == State->OriginalView.bSelectionOutline)
				&& ((Viewport->EngineShowFlags.CompositeEditorPrimitives != 0) == State->OriginalView.bCompositePrimitives);
			if (!bRestored)
			{
				State->Fail(TEXT("The level camera or view flags were not restored."));
			}
		}
		if (!State->Effect.ScratchAbsent() || !State->Control.ScratchAbsent())
		{
			State->Fail(TEXT("A sprite review package directory exists on disk."));
		}
	}

	TSharedRef<FRunState> State;
	EPhase Phase = EPhase::BeginEffect;
	EPhase NextAfterWarm = EPhase::EndEffect;
	TArray<FString>* WarmTarget = nullptr;
	TArray<double>* WarmAges = nullptr;
	uint64 WarmupFrame = 0;
	int32 StallCount = 0;
	bool bAwaitLaterFrame = false;
};

TArray<TSharedRef<FRunState>>& UnresolvedSpriteFixtures()
{
	static TArray<TSharedRef<FRunState>> Held;
	return Held;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeSpriteReviewCaptureTest,
	"VFXForge.VFXReview.SpriteSequenceFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeSpriteReviewCaptureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeSpriteReviewCapture;
	if (!GEditor || !GEditor->GetEditorWorldContext().World() || !FViewSnapshot::FindPerspectiveViewport())
	{
		AddError(TEXT("NO_LEVEL_VIEWPORT: a full editor Perspective viewport is required. Capture is unverified and this is not a pass."));
		return false;
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("ForgeReviewStaticWorld")))
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("unattended"))
			|| !IFileManager::Get().FileExists(*(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade")))
			|| GEditor->GetEditorWorldContext().World()->GetOutermost()->IsDirty())
		{
			AddError(TEXT("Static-world fixture requires unattended isolated lab and a clean initial world; no dirty map discarded."));
			return false;
		}
		if (!FAutomationEditorCommonUtils::CreateNewMap())
		{
			AddError(TEXT("Static-world fixture could not create a transient empty map."));
			return false;
		}
		AddInfo(TEXT("Controlled transient empty-world fixture: no animated sky/background; not representative-scene or OpenWorld repeatability proof. No map saved."));
	}
	const TSharedRef<FRunState> State = MakeShared<FRunState>();
	State->Test = this;
	State->OriginalView = FViewSnapshot::Capture();
	State->Register();
	if (!State->Effect.Create(TEXT("NS_SpriteEffect"), EffectSpawnCount) || !Author(*State, State->Effect)
		|| !State->Control.Create(TEXT("NS_SpriteControl"), 0) || !Author(*State, State->Control))
	{
		State->Effect.Release();
		State->Control.Release();
		AddError(TEXT("The RAM sprite fixture or its zero-spawn control could not be authored."));
		return false;
	}
	if (!State->Effect.ScratchAbsent() || !State->Control.ScratchAbsent())
	{
		State->Effect.Release();
		State->Control.Release();
		AddError(TEXT("Authoring wrote a sprite review directory to disk."));
		return false;
	}
	AddCommand(new FSpriteSequenceCommand(State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeWriteCaptureTransportFixture,
	"VFXForge.VFXReview.WriteCaptureTransportFixture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeWriteCaptureTransportFixture::RunTest(const FString&)
{
	using namespace VFXForgeSpriteReviewCapture;
	if (!FParse::Param(FCommandLine::Get(), TEXT("ForgeWriteCaptureTransportFixture"))
		|| !IFileManager::Get().FileExists(*(FPaths::ProjectDir() / TEXT(".vfxforge-isolated-upgrade"))))
	{
		AddError(TEXT("Explicit fixture switch and isolated lab marker required; no asset written."));
		return false;
	}
	const TSharedRef<FRunState> State = MakeShared<FRunState>();State->Test=this;State->Register();
	if (!State->Effect.Create(TEXT("NS_CaptureTransport"), EffectSpawnCount) || !Author(*State,State->Effect))return false;
	const FString File=FPackageName::LongPackageNameToFilename(State->Effect.Package->GetName(),FPackageName::GetAssetPackageExtension());
	if (!TestFalse(TEXT("New GUID fixture never overwrites"),IFileManager::Get().FileExists(*File)))return false;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
	FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
	if (!TestTrue(TEXT("Fixture saved with native package API"),UPackage::SavePackage(State->Effect.Package.Get(),State->Effect.System.Get(),*File,Save)))return false;
	auto Receipt=MakeShared<FJsonObject>();Receipt->SetStringField(TEXT("asset_path"),State->Effect.ObjectPath);Receipt->SetStringField(TEXT("file"),File);Receipt->SetStringField(TEXT("scope"),TEXT("Owned deterministic sprite fixture for MCP capture transport; not user artwork."));
	FString Text;FJsonSerializer::Serialize(Receipt,TJsonWriterFactory<>::Create(&Text));
	const FString ReceiptFile=FPaths::ProjectSavedDir()/TEXT("ReviewBridgePushLive01/fixture.json");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(ReceiptFile),true);
	if (!TestTrue(TEXT("Owned fixture location recorded"),FFileHelper::SaveStringToFile(Text,*ReceiptFile)))return false;
	AddInfo(FString::Printf(TEXT("Retained owned MCP fixture %s"),*State->Effect.ObjectPath));return true;
}
#include "VFXForgeReviewSweepRendered.inl"
#include "VFXForgeFrameReviewTests.inl"
#endif
