#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraSystem.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "VFXForgeMagicCircleTestTarget.h"
#include "UObject/UObjectGlobals.h"

#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"

#if WITH_EDITOR
#include "Editor.h"
#endif

/**
 * Is the delivered system actually drawable, rather than merely structured correctly?
 *
 * A system can hold three well-formed emitters and still show nothing. Four independent things have
 * to hold, and each is checked here:
 *   - every emitter is enabled and carries at least one enabled renderer,
 *   - every renderer has a material, and every mesh renderer has a mesh in the slot it draws from,
 *   - every emitter actually simulates particles when the system is instanced and ticked,
 *   - the sparks reach the renderer at the authored sprite size rather than the engine default,
 *     which is what the Write SpriteSize gate decides and what no particle count can reveal.
 *
 * Those are the conditions whose absence caused the earlier versions to be invisible, so they are
 * what this test pins down. It deliberately does not try to measure pixels: an offscreen
 * FPreviewScene + USceneCaptureComponent2D harness was tried here and could not render *any* Niagara,
 * not even a stock engine template, so its verdict carried no information about the asset. Whether the
 * effect looks right is confirmed by a viewport HighResShot capture, which is a human judgement.
 *
 * Nothing is saved and the preview scene is torn down on every exit path.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraMagicCircleRenderTest,
	"VFXForge.Niagara.MagicCircleRenders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace VFXForgeMagicCircleRenderTest
{
/** Sprite size the recipe authors for the sparks; see the Module.Sprite Size write in the recipe. */
constexpr float ExpectedSparkSpriteSize = 22.0f;
/** Particles.SpriteSize default, i.e. what a closed Write SpriteSize gate leaves behind. */
constexpr float DefaultSpriteSize = 10.0f;

/**
 * Reads Particles.SpriteSize straight off the sparks emitter's simulated particle buffer.
 *
 * Simulating the right number of particles does not mean they are visible: InitializeParticle gates
 * each output behind a companion bool, so with Write SpriteSize false the authored size is computed
 * and then discarded in favour of Particles.SpriteSize (10). Both cases tick identically, so this is
 * the only assertion that separates them.
 */
void VerifySparkSpriteSize(FAutomationTestBase& Test, FNiagaraSystemInstance& SystemInstance)
{
	for (const FNiagaraEmitterInstanceRef& EmitterInstance : SystemInstance.GetEmitters())
	{
		const UNiagaraEmitter* Emitter = EmitterInstance->GetEmitter();
		const FString Name = Emitter ? Emitter->GetUniqueEmitterName() : FString();
		if (!Name.Contains(TEXT("Spark")))
		{
			continue;
		}

		const FNiagaraDataSet& ParticleData = EmitterInstance->GetParticleData();
		const FNiagaraDataSetReaderFloat<FVector2f> SizeReader =
			FNiagaraDataSetAccessor<FVector2f>::CreateReader(ParticleData, TEXT("SpriteSize"));
		if (!Test.TestTrue(TEXT("Sparks expose a readable SpriteSize attribute"), SizeReader.IsValid()))
		{
			return;
		}

		const int32 NumParticles = EmitterInstance->GetNumParticles();
		if (!Test.TestTrue(TEXT("Sparks have particles to measure"), NumParticles > 0))
		{
			return;
		}

		float MinSize = FLT_MAX;
		float MaxSize = -FLT_MAX;
		for (int32 Index = 0; Index < NumParticles; ++Index)
		{
			const float Size = SizeReader.Get(Index).X;
			MinSize = FMath::Min(MinSize, Size);
			MaxSize = FMath::Max(MaxSize, Size);
		}

		Test.AddInfo(FString::Printf(
			TEXT("Sparks SpriteSize over %d particles: min %.2f, max %.2f (expected %.2f)"),
			NumParticles, MinSize, MaxSize, ExpectedSparkSpriteSize));

		// Equality within a small tolerance rather than "greater than the default": a size that drifts
		// from the authored value means some module is still scaling it, which is the defect that made
		// the sparks read at 5.53 before ScaleSpriteSize was removed.
		Test.TestTrue(
			FString::Printf(
				TEXT("Sparks reach the renderer at the authored size %.1f, not the %.1f default"),
				ExpectedSparkSpriteSize, DefaultSpriteSize),
			FMath::IsNearlyEqual(MinSize, ExpectedSparkSpriteSize, 0.01f)
				&& FMath::IsNearlyEqual(MaxSize, ExpectedSparkSpriteSize, 0.01f));
		return;
	}

	Test.AddError(TEXT("No sparks emitter instance was found to measure."));
}
} // namespace VFXForgeMagicCircleRenderTest

bool FVFXForgeNiagaraMagicCircleRenderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

#if !WITH_EDITOR
	AddError(TEXT("This test requires an editor build."));
	return false;
#else
	const FString SystemPath = VFXForgeMagicCircleTestTarget::ObjectPath();

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!TestNotNull(TEXT("Target system loaded"), System))
	{
		return false;
	}

	// Renderer coverage is a property of the asset and can be read without simulating, so it is
	// checked first: an emitter with no enabled renderer contributes nothing visible no matter how
	// many particles it spawns.
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FString HandleName = Handle.GetName().ToString();
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
		if (!Data)
		{
			AddError(FString::Printf(TEXT("Handle %s has no emitter data."), *HandleName));
			continue;
		}

		int32 EnabledRenderers = 0;
		Data->ForEachEnabledRenderer([&EnabledRenderers](const UNiagaraRendererProperties*) { ++EnabledRenderers; });
		AddInfo(FString::Printf(
			TEXT("Emitter %s: enabled=%s, enabledRenderers=%d"),
			*HandleName,
			Handle.GetIsEnabled() ? TEXT("true") : TEXT("false"),
			EnabledRenderers));

		// A renderer with no material, or a mesh renderer whose drawn slot has no mesh, is enabled and
		// still draws nothing. Both were real defects in earlier versions, so both are asserted rather
		// than merely reported.
		Data->ForEachEnabledRenderer([this, &HandleName](const UNiagaraRendererProperties* Props)
		{
			TArray<UMaterialInterface*> Materials;
			Props->GetUsedMaterials(nullptr, Materials);
			FString MaterialNames;
			int32 NullMaterials = 0;
			for (const UMaterialInterface* Material : Materials)
			{
				MaterialNames += FString::Printf(TEXT("%s "), Material ? *Material->GetName() : TEXT("<null>"));
				NullMaterials += Material ? 0 : 1;
			}

			FString MeshInfo;
			int32 EmptyMeshSlots = 0;
			int32 MeshSlots = 0;
			if (const UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Props))
			{
				MeshSlots = Mesh->Meshes.Num();
				MeshInfo = FString::Printf(TEXT(", meshSlots=%d"), MeshSlots);
				for (const FNiagaraMeshRendererMeshProperties& Slot : Mesh->Meshes)
				{
					MeshInfo += FString::Printf(
						TEXT(" [mesh=%s scale=%s]"),
						Slot.Mesh ? *Slot.Mesh->GetName() : TEXT("<null>"),
						*Slot.Scale.ToCompactString());
					EmptyMeshSlots += Slot.Mesh ? 0 : 1;
				}
			}

			const FString RendererName = Props->GetClass()->GetName();
			AddInfo(FString::Printf(
				TEXT("  %s renderer %s: materials=%d (%s)%s"),
				*HandleName, *RendererName, Materials.Num(), *MaterialNames, *MeshInfo));

			TestTrue(
				FString::Printf(TEXT("%s renderer %s has at least one material"), *HandleName, *RendererName),
				Materials.Num() > 0);
			TestEqual(
				FString::Printf(TEXT("%s renderer %s has no null material"), *HandleName, *RendererName),
				NullMaterials, 0);
			if (MeshSlots > 0)
			{
				TestEqual(
					FString::Printf(TEXT("%s renderer %s has no empty mesh slot"), *HandleName, *RendererName),
					EmptyMeshSlots, 0);
			}
		});

		TestTrue(FString::Printf(TEXT("Emitter %s is enabled"), *HandleName), Handle.GetIsEnabled());
		TestTrue(
			FString::Printf(TEXT("Emitter %s has an enabled renderer"), *HandleName),
			EnabledRenderers > 0);
	}

	if (!TestNotNull(TEXT("Editor is available"), GEditor))
	{
		return false;
	}

	// A dedicated preview scene rather than the editor world: the component is the only thing in it, so
	// simulating it cannot be perturbed by level content and does not touch the open level at all.
	FPreviewScene PreviewScene(
		FPreviewScene::ConstructionValues()
			.SetCreateDefaultLighting(true)
			.SetCreatePhysicsScene(false)
			.AllowAudioPlayback(false));
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world is available"), World))
	{
		return false;
	}

	// A Niagara scene proxy takes its GPU compute dispatch interface from the world's FX system
	// (NiagaraSceneProxy.h:51), and FPreviewScene's construction values have no option to create one.
	// GPU emitters need it to simulate at all, so the world is given one if it lacks it.
	if (!World->FXSystem)
	{
		AddInfo(TEXT("Preview world had no FX system; creating one."));
		World->CreateFXSystem();
	}

	UNiagaraComponent* Component = NewObject<UNiagaraComponent>();
	Component->SetAsset(System);
	Component->SetForceSolo(true);
	Component->bAutoActivate = false;
	PreviewScene.AddComponent(Component, FTransform::Identity);
	Component->Activate(/*bReset=*/true);
	ON_SCOPE_EXIT
	{
		Component->Deactivate();
		PreviewScene.RemoveComponent(Component);
	};

	// Deterministic: fixed tick count and delta rather than waiting on wall-clock frames, so the
	// result does not depend on how fast the machine runs.
	Component->AdvanceSimulation(/*TickCount=*/30, /*TickDeltaSeconds=*/1.0f / 30.0f);
	FlushRenderingCommands();

	// Reached through the controller: UNiagaraComponent::GetSystemInstance was deprecated in 5.0
	// (NiagaraComponent.h:392-393) in favour of the controller interface.
	const FNiagaraSystemInstanceControllerConstPtr Controller = Component->GetSystemInstanceController();
	if (!TestTrue(TEXT("System instance controller is valid"), Controller.IsValid()))
	{
		return false;
	}
	FNiagaraSystemInstance* SystemInstance = Controller->GetSystemInstance_Unsafe();
	if (!TestNotNull(TEXT("System instance was created"), SystemInstance))
	{
		return false;
	}

	AddInfo(FString::Printf(
		TEXT("Component active=%s, emitter instances=%d"),
		Component->IsActive() ? TEXT("true") : TEXT("false"),
		SystemInstance->GetEmitters().Num()));

	TestEqual(
		TEXT("System instance has one emitter instance per handle"),
		SystemInstance->GetEmitters().Num(),
		System->GetEmitterHandles().Num());

	int32 TotalParticles = 0;
	for (const FNiagaraEmitterInstanceRef& EmitterInstance : SystemInstance->GetEmitters())
	{
		const UNiagaraEmitter* Emitter = EmitterInstance->GetEmitter();
		const FString Name = Emitter ? Emitter->GetUniqueEmitterName() : TEXT("<unknown>");
		const int32 NumParticles = EmitterInstance->GetNumParticles();
		TotalParticles += NumParticles;

		AddInfo(FString::Printf(
			TEXT("Emitter instance %s: particles=%d, complete=%s"),
			*Name, NumParticles,
			EmitterInstance->IsComplete() ? TEXT("true") : TEXT("false")));

		TestTrue(
			FString::Printf(TEXT("Emitter %s simulated at least one particle"), *Name),
			NumParticles > 0);
	}

	AddInfo(FString::Printf(TEXT("Total particles after 30 ticks: %d"), TotalParticles));
	TestTrue(TEXT("The system simulates particles"), TotalParticles > 0);

	// A spark that simulates is still invisible if it reaches the renderer at the default size. The
	// authored 22 units survives to the particle only because InitializeParticle's Write SpriteSize
	// gate is set; with that bool false the module computes the authored size and then discards it for
	// Particles.SpriteSize, which is 10. Both cases simulate the same particle count, so the count
	// assertion above cannot tell them apart - this reads the value the renderer will actually use.
	VFXForgeMagicCircleRenderTest::VerifySparkSpriteSize(*this, *SystemInstance);

	return true;
#endif
}

#endif // WITH_DEV_AUTOMATION_TESTS
