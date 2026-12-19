#include "VFXForgeNiagaraRuntimeContracts.h"
#include "VFXForgeNiagaraLookdevCapture.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraSimCache.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
TSharedRef<FJsonObject> MakeContractError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

bool WriteSimCacheSnapshot(UNiagaraComponent& Comp, TStrongObjectPtr<UNiagaraSimCache>& OutCache)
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

uint64 MakeCompositeIdKey(const FNiagaraID& Id)
{
	return (static_cast<uint64>(static_cast<uint32>(Id.AcquireTag)) << 32) | static_cast<uint64>(static_cast<uint32>(Id.Index));
}

double MaxCacheColorChannelRgb(UNiagaraSimCache& Cache, int64& OutColorSamples)
{
	double MaxRgb = 0.0;
	OutColorSamples = 0;
	for (const FName& EmName : Cache.GetEmitterNames())
	{
		const int32 EmIdx = Cache.GetEmitterIndex(EmName);
		if (EmIdx == INDEX_NONE || Cache.GetEmitterNumInstances(EmIdx, 0) <= 0)
		{
			continue;
		}
		TArray<FLinearColor> Colors;
		Cache.ReadColorAttribute(Colors, FName(TEXT("Color")), EmName, 0);
		for (const FLinearColor& C : Colors)
		{
			if (FMath::IsFinite(C.R) && FMath::IsFinite(C.G) && FMath::IsFinite(C.B))
			{
				MaxRgb = FMath::Max(MaxRgb, static_cast<double>(FMath::Max3(C.R, C.G, C.B)));
				++OutColorSamples;
			}
		}
	}
	return MaxRgb;
}

double MaxRenderedLinearRgb(UWorld* World, const FBox& TargetBounds, bool& bOutRendered)
{
	bOutRendered = false;
	if (!World || !FApp::CanEverRender() || !GDynamicRHI || FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase))
	{
		return 0.0;
	}
	constexpr int32 RTSize = 256;
	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, RTSize, RTSize, RTF_RGBA16f, FLinearColor::Black, false));
	TStrongObjectPtr<USceneCaptureComponent2D> Cap(NewObject<USceneCaptureComponent2D>(World, NAME_None, RF_Transient));
	if (!RT.IsValid() || !Cap.IsValid())
	{
		return 0.0;
	}
	const FVector Center = TargetBounds.IsValid ? TargetBounds.GetCenter() : FVector::ZeroVector;
	const double Dist = TargetBounds.IsValid ? FMath::Max(150.0, TargetBounds.GetExtent().Size() * 1.8) : 300.0;
	const FVector CamPos = Center + FVector(-Dist, 0.0, Dist * 0.35);

	Cap->TextureTarget = RT.Get();
	Cap->ProjectionType = ECameraProjectionMode::Perspective;
	Cap->FOVAngle = 60.0f;
	Cap->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
	Cap->bCaptureEveryFrame = false;
	Cap->bCaptureOnMovement = false;
	Cap->ShowFlags.SetBloom(false);
	Cap->ShowFlags.SetAtmosphere(false);
	Cap->ShowFlags.SetFog(false);
	Cap->ShowFlags.SetMotionBlur(false);
	Cap->ShowFlags.SetTemporalAA(false);
	Cap->SetWorldLocationAndRotation(CamPos, (Center - CamPos).Rotation());
	Cap->RegisterComponentWithWorld(World);
	World->SendAllEndOfFrameUpdates();

	Cap->CaptureScene();
	FlushRenderingCommands();

	double MaxVal = 0.0;
	TArray<FLinearColor> Pixels;
	if (FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource())
	{
		if (Res->ReadLinearColorPixels(Pixels))
		{
			bOutRendered = true;
			for (const FLinearColor& P : Pixels)
			{
				MaxVal = FMath::Max(MaxVal, static_cast<double>(FMath::Max3(P.R, P.G, P.B)));
			}
		}
	}
	Cap->TextureTarget = nullptr;
	Cap->UnregisterComponent();
	World->SendAllEndOfFrameUpdates();
	FlushRenderingCommands();
	return MaxVal;
}

FBox ComputeCacheUnionBounds(UNiagaraSimCache& Cache)
{
	FBox Box(EForceInit::ForceInit);
	for (const FName& EmName : Cache.GetEmitterNames())
	{
		const int32 EmIdx = Cache.GetEmitterIndex(EmName);
		if (EmIdx == INDEX_NONE || Cache.GetEmitterNumInstances(EmIdx, 0) <= 0) continue;
		TArray<FVector> Pos;
		Cache.ReadPositionAttribute(Pos, FName(TEXT("Position")), EmName, true, 0);
		for (const FVector& P : Pos)
		{
			if (FMath::IsFinite(P.X) && FMath::IsFinite(P.Y) && FMath::IsFinite(P.Z))
			{
				Box += P;
			}
		}
	}
	return Box;
}
} // namespace

bool FVFXForgeNiagaraRuntimeContracts::VerifyRuntimeContracts(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeContractError(TEXT("GAME_THREAD_REQUIRED"), TEXT("verify_niagara_runtime_contracts must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeContractError(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeContractError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeContractError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
		return false;
	}
	if (System->HasOutstandingCompilationRequests(true))
	{
		OutResult = MakeContractError(TEXT("COMPILE_PENDING"), TEXT("Niagara System has pending compilation requests."));
		return false;
	}

	const bool bDirtyBefore = System->GetOutermost()->IsDirty();
	const double StartedAt = FPlatformTime::Seconds();

	int32 WarmupTicks = 60;
	int32 SettleTicks = 45;
	int32 Seed = 42;
	double Dt = 1.0 / 60.0;
	double MinContinuityRatio = 0.92;
	double MaxTrajectoryErrorCm = 20.0;
	double BlackRgbEpsilon = 1e-4;
	bool bVerifyWhiteContrast = true;

	if (Input->HasField(TEXT("warmup_ticks")))
	{
		double V = 60.0;
		Input->TryGetNumberField(TEXT("warmup_ticks"), V);
		WarmupTicks = FMath::Clamp(FMath::RoundToInt(V), 2, 1800);
	}
	if (Input->HasField(TEXT("black_settle_ticks")))
	{
		double V = 45.0;
		Input->TryGetNumberField(TEXT("black_settle_ticks"), V);
		SettleTicks = FMath::Clamp(FMath::RoundToInt(V), 2, 1800);
	}
	if (Input->HasField(TEXT("dt")))
	{
		Input->TryGetNumberField(TEXT("dt"), Dt);
		Dt = FMath::Clamp(Dt, 1.0 / 240.0, 1.0 / 15.0);
	}
	if (Input->HasField(TEXT("random_seed_offset")))
	{
		double S = 42.0;
		Input->TryGetNumberField(TEXT("random_seed_offset"), S);
		Seed = FMath::RoundToInt(S);
	}
	Input->TryGetNumberField(TEXT("min_continuity_ratio"), MinContinuityRatio);
	Input->TryGetNumberField(TEXT("max_trajectory_error_cm"), MaxTrajectoryErrorCm);
	Input->TryGetNumberField(TEXT("black_rgb_epsilon"), BlackRgbEpsilon);
	Input->TryGetBoolField(TEXT("verify_white_contrast"), bVerifyWhiteContrast);

	// Auto-build live_swap_parameters and black/white test maps if color_parameter_name is given, or use explicit maps
	TSharedPtr<FJsonObject> LiveSwapParams;
	if (Input->HasField(TEXT("live_swap_parameters")))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Input->TryGetObjectField(TEXT("live_swap_parameters"), Obj) && Obj) LiveSwapParams = *Obj;
	}

	FString ColorOrTexParamName;
	Input->TryGetStringField(TEXT("color_or_texture_parameter"), ColorOrTexParamName);

	TSharedPtr<FJsonObject> BlackParams;
	TSharedPtr<FJsonObject> WhiteParams;
	if (Input->HasField(TEXT("black_test_parameters")))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Input->TryGetObjectField(TEXT("black_test_parameters"), Obj) && Obj) BlackParams = *Obj;
	}
	if (Input->HasField(TEXT("white_test_parameters")))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Input->TryGetObjectField(TEXT("white_test_parameters"), Obj) && Obj) WhiteParams = *Obj;
	}

	if (!ColorOrTexParamName.IsEmpty())
	{
		// Inspect parameter type on System to automatically build pure-black (0,0,0) and pure-white (1,1,1) payloads
		TArray<FNiagaraVariable> Exposed;
		System->GetExposedParameters().GetUserParameters(Exposed);
		FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*ColorOrTexParamName));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);

		const FNiagaraVariable* Found = nullptr;
		for (const FNiagaraVariable& V : Exposed)
		{
			FNiagaraVariableBase Qual = V;
			FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qual);
			if (Qual.GetName().ToString().Equals(Wanted.GetName().ToString(), ESearchCase::IgnoreCase))
			{
				Found = &V;
				break;
			}
		}
		if (!Found)
		{
			OutResult = MakeContractError(TEXT("USER_PARAMETER_NOT_FOUND"), FString::Printf(TEXT("color_or_texture_parameter '%s' not found on %s."), *ColorOrTexParamName, *System->GetPathName()));
			return false;
		}
		const UClass* Cls = Found->GetType().GetClass();
		const bool bIsTex = Cls && (Cls->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()) || Cls->IsChildOf(UTexture::StaticClass()));

		if (!BlackParams.IsValid())
		{
			BlackParams = MakeShared<FJsonObject>();
			if (bIsTex)
			{
				BlackParams->SetStringField(ColorOrTexParamName, TEXT("__SOLID_BLACK__"));
			}
			else
			{
				TArray<TSharedPtr<FJsonValue>> ZeroRgba = {
					MakeShared<FJsonValueNumber>(0.0),
					MakeShared<FJsonValueNumber>(0.0),
					MakeShared<FJsonValueNumber>(0.0),
					MakeShared<FJsonValueNumber>(1.0)
				};
				BlackParams->SetArrayField(ColorOrTexParamName, ZeroRgba);
			}
		}
		if (!WhiteParams.IsValid())
		{
			WhiteParams = MakeShared<FJsonObject>();
			if (bIsTex)
			{
				WhiteParams->SetStringField(ColorOrTexParamName, TEXT("__SOLID_WHITE__"));
			}
			else
			{
				TArray<TSharedPtr<FJsonValue>> OneRgba = {
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0)
				};
				WhiteParams->SetArrayField(ColorOrTexParamName, OneRgba);
			}
		}
		if (!LiveSwapParams.IsValid())
		{
			LiveSwapParams = WhiteParams;
		}
	}

	if (!LiveSwapParams.IsValid() && !BlackParams.IsValid())
	{
		// If user didn't pass any parameter map yet, auto-select the first exposed User.* float/color/texture parameter for 0-reset verification
		TArray<FNiagaraVariable> Exposed;
		System->GetExposedParameters().GetUserParameters(Exposed);
		for (const FNiagaraVariable& V : Exposed)
		{
			FNiagaraVariableBase Qual = V;
			FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qual);
			const FString QName = Qual.GetName().ToString();
			const UClass* Cls = V.GetType().GetClass();
			if (Cls && (Cls->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()) || Cls->IsChildOf(UTexture::StaticClass())))
			{
				LiveSwapParams = MakeShared<FJsonObject>();
				LiveSwapParams->SetStringField(QName, TEXT("__SOLID_WHITE__"));
				break;
			}
			if (V.GetType() == FNiagaraTypeDefinition::GetColorDef())
			{
				LiveSwapParams = MakeShared<FJsonObject>();
				LiveSwapParams->SetArrayField(QName, {
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0),
					MakeShared<FJsonValueNumber>(1.0)
				});
				break;
			}
			if (V.GetType() == FNiagaraTypeDefinition::GetFloatDef())
			{
				LiveSwapParams = MakeShared<FJsonObject>();
				LiveSwapParams->SetNumberField(QName, 1.0);
				break;
			}
		}
	}

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bAllowAudioPlayback = false;
	CVs.bForceMipsResident = true;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* SimWorld = Preview.GetWorld();
	if (!SimWorld)
	{
		OutResult = MakeContractError(TEXT("NO_PREVIEW_WORLD"), TEXT("Could not create private preview world."));
		return false;
	}
	if (!SimWorld->FXSystem)
	{
		SimWorld->CreateFXSystem();
	}

	TStrongObjectPtr<UNiagaraComponent> Comp(NewObject<UNiagaraComponent>(SimWorld, NAME_None, RF_Transient));
	TArray<TStrongObjectPtr<UTexture2D>> TransientTextures;
	auto Teardown = [&]()
	{
		if (Comp.IsValid())
		{
			Comp->DeactivateImmediate();
			Comp->DestroyInstance();
			Preview.RemoveComponent(Comp.Get());
		}
		SimWorld->SendAllEndOfFrameUpdates();
		FlushRenderingCommands();
	};
	ON_SCOPE_EXIT { Teardown(); };

	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->SetAutoActivate(false);
	Comp->SetRandomSeedOffset(Seed);
	System->GetExposedParameters().CopyParametersTo(
		Comp->GetOverrideParameters(),
		false,
		FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);

	Preview.AddComponent(Comp.Get(), FTransform::Identity);
	SimWorld->SendAllEndOfFrameUpdates();
	Comp->Activate(true);

	const double Deadline = StartedAt + 120.0;
	FString ErrCode, ErrMsg;
	if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), WarmupTicks, Dt, Deadline, ErrCode, ErrMsg))
	{
		OutResult = MakeContractError(ErrCode, ErrMsg);
		return false;
	}

	// =========================================================================
	// CONTRACT 1: LiveSwap 0-Reset Continuity
	// =========================================================================
	bool bLiveSwapTested = false;
	bool bLiveSwapPass = true;
	TSharedRef<FJsonObject> LiveSwapReport = MakeShared<FJsonObject>();

	if (LiveSwapParams.IsValid() && !LiveSwapParams->Values.IsEmpty())
	{
		bLiveSwapTested = true;
		const double AgePre = Comp->GetSystemInstanceController().IsValid() ? Comp->GetSystemInstanceController()->GetAge() : -1.0;
		TStrongObjectPtr<UNiagaraSimCache> CachePre;
		if (!WriteSimCacheSnapshot(*Comp.Get(), CachePre) || !CachePre.IsValid())
		{
			OutResult = MakeContractError(TEXT("SIMCACHE_PRE_FAILED"), TEXT("Failed capturing pre-swap SimCache snapshot."));
			return false;
		}

		// Live mutation WITHOUT ResetSystem / ReinitializeSystem!
		if (!FVFXForgeNiagaraLookdevCapture::ApplyUserParameterOverrides(*System, *Comp.Get(), LiveSwapParams, TransientTextures, ErrCode, ErrMsg))
		{
			OutResult = MakeContractError(ErrCode, ErrMsg);
			return false;
		}

		if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), 1, Dt, Deadline, ErrCode, ErrMsg))
		{
			OutResult = MakeContractError(ErrCode, ErrMsg);
			return false;
		}

		const double AgePost = Comp->GetSystemInstanceController().IsValid() ? Comp->GetSystemInstanceController()->GetAge() : -1.0;
		TStrongObjectPtr<UNiagaraSimCache> CachePost;
		if (!WriteSimCacheSnapshot(*Comp.Get(), CachePost) || !CachePost.IsValid())
		{
			OutResult = MakeContractError(TEXT("SIMCACHE_POST_FAILED"), TEXT("Failed capturing post-swap SimCache snapshot."));
			return false;
		}

		const bool bAgeMonotonic = (AgePre > 0.0) && (AgePost > AgePre) && (FMath::Abs((AgePost - AgePre) - Dt) <= 0.6 * Dt);

		int64 ExpectedSurvivors = 0;
		int64 MatchedSurvivors = 0;
		TArray<double> TrajectoryErrorsCm;

		for (const FName& EmName : CachePre->GetEmitterNames())
		{
			const int32 PreIdx = CachePre->GetEmitterIndex(EmName);
			const int32 PostIdx = CachePost->GetEmitterIndex(EmName);
			if (PreIdx == INDEX_NONE || PostIdx == INDEX_NONE) continue;
			const int32 NPre = CachePre->GetEmitterNumInstances(PreIdx, 0);
			const int32 NPost = CachePost->GetEmitterNumInstances(PostIdx, 0);
			if (NPre <= 0) continue;

			TArray<FVector> PosPre, VelPre, PosPost;
			TArray<float> AgeArrPre, LifeArrPre;
			TArray<int32> UniquePre, UniquePost;
			TArray<FNiagaraID> IdPre, IdPost;

			CachePre->ReadPositionAttribute(PosPre, FName(TEXT("Position")), EmName, true, 0);
			CachePre->ReadVectorAttribute(VelPre, FName(TEXT("Velocity")), EmName, 0);
			CachePre->ReadFloatAttribute(AgeArrPre, FName(TEXT("Age")), EmName, 0);
			CachePre->ReadFloatAttribute(LifeArrPre, FName(TEXT("Lifetime")), EmName, 0);
			CachePre->ReadIntAttribute(UniquePre, FName(TEXT("UniqueID")), EmName, 0);
			CachePre->ReadIDAttribute(IdPre, FName(TEXT("ID")), EmName, 0);

			if (NPost > 0)
			{
				CachePost->ReadPositionAttribute(PosPost, FName(TEXT("Position")), EmName, true, 0);
				CachePost->ReadIntAttribute(UniquePost, FName(TEXT("UniqueID")), EmName, 0);
				CachePost->ReadIDAttribute(IdPost, FName(TEXT("ID")), EmName, 0);
			}

			TMap<int32, int32> PostByUniqueId;
			if (UniquePost.Num() == NPost && PosPost.Num() == NPost)
			{
				for (int32 j = 0; j < NPost; ++j) PostByUniqueId.Add(UniquePost[j], j);
			}
			TMap<uint64, int32> PostByPersistentId;
			if (IdPost.Num() == NPost && PosPost.Num() == NPost)
			{
				for (int32 j = 0; j < NPost; ++j) PostByPersistentId.Add(MakeCompositeIdKey(IdPost[j]), j);
			}

			for (int32 i = 0; i < PosPre.Num(); ++i)
			{
				// Skip particles scheduled to die naturally on this tick
				if (AgeArrPre.IsValidIndex(i) && LifeArrPre.IsValidIndex(i) && LifeArrPre[i] > 0.0f)
				{
					if (AgeArrPre[i] + static_cast<float>(Dt) * 1.15f >= LifeArrPre[i])
					{
						continue;
					}
				}
				++ExpectedSurvivors;
				const FVector PredPos = PosPre[i] + (VelPre.IsValidIndex(i) ? VelPre[i] * Dt : FVector::ZeroVector);

				int32 MatchedPostIdx = INDEX_NONE;
				if (UniquePre.Num() == NPre && PostByUniqueId.Contains(UniquePre[i]))
				{
					MatchedPostIdx = PostByUniqueId[UniquePre[i]];
				}
				else if (IdPre.Num() == NPre && PostByPersistentId.Contains(MakeCompositeIdKey(IdPre[i])))
				{
					MatchedPostIdx = PostByPersistentId[MakeCompositeIdKey(IdPre[i])];
				}
				else if (!PosPost.IsEmpty())
				{
					// Nearest trajectory fallback when neither UniqueID nor Persistent ID is stored in emitter dataset
					double BestDistSq = FMath::Square(MaxTrajectoryErrorCm);
					for (int32 j = 0; j < PosPost.Num(); ++j)
					{
						const double DSq = FVector::DistSquared(PredPos, PosPost[j]);
						if (DSq <= BestDistSq)
						{
							BestDistSq = DSq;
							MatchedPostIdx = j;
						}
					}
				}

				if (MatchedPostIdx != INDEX_NONE && PosPost.IsValidIndex(MatchedPostIdx))
				{
					const double ErrCm = FVector::Distance(PredPos, PosPost[MatchedPostIdx]);
					TrajectoryErrorsCm.Add(ErrCm);
					if (ErrCm <= MaxTrajectoryErrorCm)
					{
						++MatchedSurvivors;
					}
				}
			}
		}

		TrajectoryErrorsCm.Sort();
		const double ContinuityRatio = ExpectedSurvivors > 0 ? static_cast<double>(MatchedSurvivors) / ExpectedSurvivors : 1.0;
		const double MedianTrajErr = TrajectoryErrorsCm.IsEmpty() ? 0.0 : TrajectoryErrorsCm[TrajectoryErrorsCm.Num() / 2];

		bLiveSwapPass = bAgeMonotonic && (ExpectedSurvivors > 0) && (ContinuityRatio >= MinContinuityRatio);

		LiveSwapReport->SetBoolField(TEXT("tested"), true);
		LiveSwapReport->SetBoolField(TEXT("pass"), bLiveSwapPass);
		LiveSwapReport->SetNumberField(TEXT("system_age_pre_seconds"), AgePre);
		LiveSwapReport->SetNumberField(TEXT("system_age_post_seconds"), AgePost);
		LiveSwapReport->SetBoolField(TEXT("system_age_monotonic_zero_reset"), bAgeMonotonic);
		LiveSwapReport->SetNumberField(TEXT("expected_surviving_particles"), static_cast<double>(ExpectedSurvivors));
		LiveSwapReport->SetNumberField(TEXT("matched_surviving_particles"), static_cast<double>(MatchedSurvivors));
		LiveSwapReport->SetNumberField(TEXT("continuity_ratio"), ContinuityRatio);
		LiveSwapReport->SetNumberField(TEXT("median_trajectory_error_cm"), MedianTrajErr);
	}
	else
	{
		LiveSwapReport->SetBoolField(TEXT("tested"), false);
		LiveSwapReport->SetBoolField(TEXT("pass"), true);
		LiveSwapReport->SetStringField(TEXT("note"), TEXT("No User.* parameters exposed or provided for LiveSwap test."));
	}

	// =========================================================================
	// CONTRACT 2: Pure Black (0,0,0) Zero-Lift Preservation + White (1,1,1) Response
	// =========================================================================
	bool bBlackTested = false;
	bool bBlackPass = true;
	TSharedRef<FJsonObject> BlackReport = MakeShared<FJsonObject>();

	if (BlackParams.IsValid() && !BlackParams->Values.IsEmpty())
	{
		bBlackTested = true;
		if (!FVFXForgeNiagaraLookdevCapture::ApplyUserParameterOverrides(*System, *Comp.Get(), BlackParams, TransientTextures, ErrCode, ErrMsg))
		{
			OutResult = MakeContractError(ErrCode, ErrMsg);
			return false;
		}
		// Reinitialize with pure-black input so all newly spawned and updated particles evaluate the (0,0,0) branch cleanly
		Comp->ReinitializeSystem();
		if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), SettleTicks, Dt, Deadline, ErrCode, ErrMsg))
		{
			OutResult = MakeContractError(ErrCode, ErrMsg);
			return false;
		}

		TStrongObjectPtr<UNiagaraSimCache> BlackCache;
		if (!WriteSimCacheSnapshot(*Comp.Get(), BlackCache) || !BlackCache.IsValid())
		{
			OutResult = MakeContractError(TEXT("BLACK_SIMCACHE_FAILED"), TEXT("Failed capturing SimCache for pure-black contract."));
			return false;
		}

		int64 ColorSamples = 0;
		const double MaxCacheBlackRgb = MaxCacheColorChannelRgb(*BlackCache.Get(), ColorSamples);
		const FBox BlackBounds = ComputeCacheUnionBounds(*BlackCache.Get());
		bool bRenderedBlack = false;
		const double MaxRenderedBlackRgb = MaxRenderedLinearRgb(SimWorld, BlackBounds, bRenderedBlack);

		const bool bZeroLiftOk = bRenderedBlack
			? (MaxRenderedBlackRgb <= BlackRgbEpsilon)
			: (ColorSamples > 0 && MaxCacheBlackRgb <= BlackRgbEpsilon);

		double MaxWhiteRgb = 1.0;
		bool bWhiteActiveOk = true;
		if (bVerifyWhiteContrast && WhiteParams.IsValid() && !WhiteParams->Values.IsEmpty())
		{
			if (!FVFXForgeNiagaraLookdevCapture::ApplyUserParameterOverrides(*System, *Comp.Get(), WhiteParams, TransientTextures, ErrCode, ErrMsg))
			{
				OutResult = MakeContractError(ErrCode, ErrMsg);
				return false;
			}
			Comp->ReinitializeSystem();
			if (!FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(SimWorld, *Comp.Get(), SettleTicks, Dt, Deadline, ErrCode, ErrMsg))
			{
				OutResult = MakeContractError(ErrCode, ErrMsg);
				return false;
			}
			TStrongObjectPtr<UNiagaraSimCache> WhiteCache;
			int64 WhiteSamples = 0;
			double WhiteCacheRgb = 0.0;
			FBox WhiteBounds = BlackBounds;
			if (WriteSimCacheSnapshot(*Comp.Get(), WhiteCache) && WhiteCache.IsValid())
			{
				WhiteCacheRgb = MaxCacheColorChannelRgb(*WhiteCache.Get(), WhiteSamples);
				WhiteBounds = ComputeCacheUnionBounds(*WhiteCache.Get());
			}
			bool bRenderedWhite = false;
			const double WhiteRenderRgb = MaxRenderedLinearRgb(SimWorld, WhiteBounds, bRenderedWhite);
			MaxWhiteRgb = FMath::Max(WhiteCacheRgb, WhiteRenderRgb);
			bWhiteActiveOk = (MaxWhiteRgb > BlackRgbEpsilon * 20.0);
		}

		bBlackPass = bZeroLiftOk && bWhiteActiveOk;
		BlackReport->SetBoolField(TEXT("tested"), true);
		BlackReport->SetBoolField(TEXT("pass"), bBlackPass);
		BlackReport->SetBoolField(TEXT("black_zero_lift_verified"), bZeroLiftOk);
		BlackReport->SetNumberField(TEXT("max_simcache_black_rgb"), MaxCacheBlackRgb);
		BlackReport->SetBoolField(TEXT("hardware_hdr_rendered"), bRenderedBlack);
		BlackReport->SetNumberField(TEXT("max_rendered_hdr_black_rgb"), MaxRenderedBlackRgb);
		BlackReport->SetNumberField(TEXT("black_rgb_epsilon"), BlackRgbEpsilon);
		BlackReport->SetBoolField(TEXT("white_contrast_verified"), bWhiteActiveOk);
		BlackReport->SetNumberField(TEXT("max_white_response_rgb"), MaxWhiteRgb);
	}
	else
	{
		BlackReport->SetBoolField(TEXT("tested"), false);
		BlackReport->SetBoolField(TEXT("pass"), true);
		BlackReport->SetStringField(TEXT("note"), TEXT("Pass color_or_texture_parameter or black_test_parameters to verify pure-black (0,0,0) zero-lift preservation."));
	}

	if (System->GetOutermost()->IsDirty() != bDirtyBefore)
	{
		System->GetOutermost()->SetDirtyFlag(bDirtyBefore);
	}

	const bool bAllContractsPass = bLiveSwapPass && bBlackPass;
	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetBoolField(TEXT("runtime_contracts_pass"), bAllContractsPass);
	Out->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - StartedAt);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetObjectField(TEXT("live_swap_zero_reset_contract"), LiveSwapReport);
	Out->SetObjectField(TEXT("pure_black_zero_lift_contract"), BlackReport);
	Out->SetBoolField(TEXT("package_dirty_preserved"), System->GetOutermost()->IsDirty() == bDirtyBefore);
	OutResult = Out;
	return true;
}
