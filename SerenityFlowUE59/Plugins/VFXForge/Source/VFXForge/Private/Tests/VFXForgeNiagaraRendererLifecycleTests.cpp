#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraRendererOperations.h"

namespace VFXForgeRendererLifecycleTest
{
struct FFixture
{
	FString ScratchFolder;
	UPackage* SystemPackage = nullptr;
	UPackage* EmitterPackage = nullptr;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* SourceEmitter = nullptr;

	FFixture()
	{
		ScratchFolder = FString::Printf(
			TEXT("/Game/VFXForge/Tests/RendererScratch_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		SystemPackage = CreatePackage(*(ScratchFolder / TEXT("NS_RendererLifecycle")));
		EmitterPackage = CreatePackage(*(ScratchFolder / TEXT("NE_Empty")));
		if (!SystemPackage || !EmitterPackage)
		{
			return;
		}
		SystemPackage->MarkAsFullyLoaded();
		EmitterPackage->MarkAsFullyLoaded();
		System = NewObject<UNiagaraSystem>(
			SystemPackage, TEXT("NS_RendererLifecycle"), RF_Public | RF_Standalone | RF_Transactional);
		SourceEmitter = NewObject<UNiagaraEmitter>(
			EmitterPackage, TEXT("NE_Empty"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System || !SourceEmitter)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		UNiagaraEmitterFactoryNew::InitializeEmitter(
			SourceEmitter, /*bAddDefaultModulesAndRenderers=*/false);
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System,
			*SourceEmitter,
			SourceEmitter->GetExposedVersion().VersionGuid,
			/*bCreateCopy=*/true);
		FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
		if (Handle)
		{
			Handle->SetName(TEXT("Lifecycle"), *System);
		}
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	}

	~FFixture()
	{
		for (UPackage* Package : { SystemPackage, EmitterPackage })
		{
			if (Package)
			{
				Package->SetDirtyFlag(false);
				Package->ClearFlags(RF_Public | RF_Standalone);
			}
		}
		if (System) System->ClearFlags(RF_Public | RF_Standalone);
		if (SourceEmitter) SourceEmitter->ClearFlags(RF_Public | RF_Standalone);
		CollectGarbage(RF_NoFlags);
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return System && SourceEmitter && System->GetEmitterHandles().Num() == 1;
	}

	FVersionedNiagaraEmitterData* Data() const
	{
		return IsValid() ? System->GetEmitterHandles()[0].GetInstance().GetEmitterData() : nullptr;
	}
};

TSharedRef<FJsonObject> BaseInput(const FFixture& Fixture)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	Input->SetStringField(TEXT("emitter_name"), TEXT("Lifecycle"));
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}
} // namespace VFXForgeRendererLifecycleTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRendererLifecycleTest,
	"VFXForge.Niagara.RendererLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRendererLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeRendererLifecycleTest;
	FFixture Fixture;
	if (!Fixture.IsValid() || !Fixture.Data())
	{
		AddError(TEXT("Could not create the empty Niagara renderer fixture."));
		return false;
	}

	struct FAddCase
	{
		const TCHAR* Type;
		UClass* ExpectedClass;
	};
	const FAddCase Cases[] =
	{
		{ TEXT("sprite"), UNiagaraSpriteRendererProperties::StaticClass() },
		{ TEXT("mesh"), UNiagaraMeshRendererProperties::StaticClass() },
		{ TEXT("ribbon"), UNiagaraRibbonRendererProperties::StaticClass() },
		{ TEXT("light"), UNiagaraLightRendererProperties::StaticClass() }
	};

	TSharedPtr<FJsonObject> Result;
	for (const FAddCase& AddCase : Cases)
	{
		TSharedRef<FJsonObject> Input = BaseInput(Fixture);
		Input->SetStringField(TEXT("renderer_type"), AddCase.Type);
		if (FCString::Stricmp(AddCase.Type, TEXT("mesh")) == 0)
		{
			Input->SetStringField(TEXT("mesh_path"), TEXT("/Engine/BasicShapes/Cube.Cube"));
			Input->SetStringField(
				TEXT("material_path"),
				TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial"));
		}
		Result.Reset();
		TestTrue(
			FString::Printf(TEXT("Add %s renderer returns true"), AddCase.Type),
			FVFXForgeNiagaraRendererOperations::AddRenderer(Input, Result));
		TestTrue(
			FString::Printf(TEXT("Add %s renderer reports success"), AddCase.Type),
			Succeeded(Result));
		const TArray<UNiagaraRendererProperties*>& Renderers = Fixture.Data()->GetRenderers();
		if (!TestTrue(TEXT("Renderer count advances"), Renderers.Num() > 0))
		{
			return false;
		}
		TestTrue(
			FString::Printf(TEXT("%s renderer has its native class"), AddCase.Type),
			Renderers.Last() && Renderers.Last()->IsA(AddCase.ExpectedClass));
	}

	const TArray<UNiagaraRendererProperties*>& Added = Fixture.Data()->GetRenderers();
	TestEqual(TEXT("All four renderer types exist"), Added.Num(), 4);
	if (Added.Num() != 4)
	{
		return false;
	}
	const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Added[0]);
	const UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Added[1]);
	const UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Added[2]);
	TestNotNull(TEXT("Sprite uses a default material"), Sprite ? Sprite->Material.Get() : nullptr);
	TestTrue(TEXT("Mesh owns one valid mesh slot"), Mesh && Mesh->Meshes.Num() == 1 && Mesh->Meshes[0].Mesh != nullptr);
	TestTrue(TEXT("Mesh override is applied"), Mesh && Mesh->bOverrideMaterials && Mesh->OverrideMaterials.Num() == 1 && Mesh->OverrideMaterials[0].ExplicitMat != nullptr);
	TestNotNull(TEXT("Ribbon uses a default material"), Ribbon ? Ribbon->Material.Get() : nullptr);

	TSharedRef<FJsonObject> StaleRemove = BaseInput(Fixture);
	StaleRemove->SetNumberField(TEXT("renderer_index"), 0);
	StaleRemove->SetStringField(TEXT("expected_renderer_class"), TEXT("NiagaraLightRendererProperties"));
	Result.Reset();
	TestFalse(TEXT("A stale renderer-class precondition is refused"),
		FVFXForgeNiagaraRendererOperations::RemoveRenderer(StaleRemove, Result));
	TestEqual(TEXT("Refusal leaves all renderers intact"), Fixture.Data()->GetRenderers().Num(), 4);

	TSharedRef<FJsonObject> Move = BaseInput(Fixture);
	Move->SetNumberField(TEXT("renderer_index"), 3);
	Move->SetNumberField(TEXT("target_index"), 1);
	Move->SetStringField(TEXT("expected_renderer_class"), TEXT("NiagaraLightRendererProperties"));
	Result.Reset();
	TestTrue(TEXT("Move Light to index 1 succeeds"),
		FVFXForgeNiagaraRendererOperations::MoveRenderer(Move, Result));
	TestTrue(TEXT("Light occupies the requested index"),
		Fixture.Data()->GetRenderers().IsValidIndex(1)
		&& Fixture.Data()->GetRenderers()[1]->IsA<UNiagaraLightRendererProperties>());

	TSharedRef<FJsonObject> Remove = BaseInput(Fixture);
	Remove->SetNumberField(TEXT("renderer_index"), 2);
	Remove->SetStringField(TEXT("expected_renderer_class"), TEXT("NiagaraMeshRendererProperties"));
	Result.Reset();
	TestTrue(TEXT("Remove guarded Mesh succeeds"),
		FVFXForgeNiagaraRendererOperations::RemoveRenderer(Remove, Result));
	TestEqual(TEXT("Renderer count decreases"), Fixture.Data()->GetRenderers().Num(), 3);
	TestTrue(TEXT("Remaining order is Sprite, Light, Ribbon"),
		Fixture.Data()->GetRenderers().Num() == 3
		&& Fixture.Data()->GetRenderers()[0]->IsA<UNiagaraSpriteRendererProperties>()
		&& Fixture.Data()->GetRenderers()[1]->IsA<UNiagaraLightRendererProperties>()
		&& Fixture.Data()->GetRenderers()[2]->IsA<UNiagaraRibbonRendererProperties>());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
