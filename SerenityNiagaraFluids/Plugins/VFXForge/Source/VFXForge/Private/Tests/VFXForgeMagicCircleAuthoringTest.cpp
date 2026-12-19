#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeMagicCircleTestTarget.h"
#include "VFXForgeNiagaraRecipeOperations.h"

/**
 * Structural coverage for the Magic Circle recipe: it authors a system into a throwaway folder and
 * asserts the shape of what came out.
 *
 * The authoring step runs on every pass. It used to be skipped whenever the delivered asset already
 * existed, which meant that after the first delivery the test only re-checked a saved asset and never
 * ran the recipe again - a recipe regression would not have failed anything. Authoring into a fresh
 * scratch folder with save_assets=false decouples the two: the recipe is exercised every time without
 * loading or writing any persistent example asset.
 *
 * The scratch folder sits beneath the recipe's own allowed prefix because the recipe refuses to write
 * anywhere else by design, and nothing is ever saved, so the packages exist in memory only.
 */

namespace VFXForgeMagicCircleAuthoringTest
{
/** The three emitters the recipe is specified to produce. */
const TCHAR* const ExpectedEmitters[] = { TEXT("Glyph"), TEXT("Ring"), TEXT("Sparks") };

/** A scratch destination beneath the recipe's allowed prefix, removed again on destruction. */
struct FScratchDestination
{
	FString Folder;
	FString SystemName;

	FScratchDestination()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Folder = FString::Printf(
			TEXT("%s/AuthoringProbe_%s"),
			FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix(),
			*Unique);
		SystemName = TEXT("NS_MagicCircle_Probe");
	}

	FString ObjectPath() const
	{
		return FString::Printf(TEXT("%s/%s.%s"), *Folder, *SystemName, *SystemName);
	}

	~FScratchDestination()
	{
		// save_assets was false, so teardown is in-memory: drop the flags that keep the recipe's packages
		// rooted and let GC take them.
		TArray<UPackage*> Packages;
		for (TObjectIterator<UPackage> It; It; ++It)
		{
			if (It->GetName().StartsWith(Folder + TEXT("/"), ESearchCase::CaseSensitive))
			{
				Packages.Add(*It);
			}
		}
		for (UPackage* Package : Packages)
		{
			TArray<UObject*> Contents;
			GetObjectsWithOuter(Package, Contents, EGetObjectsFlags::IncludeNestedObjects);
			for (UObject* Object : Contents)
			{
				Object->ClearFlags(RF_Public | RF_Standalone);
			}
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);

		// Belt and braces: if anything did reach disk, remove the scratch folder rather than leave content
		// behind inside the tutorial folder.
		FString ScratchDirectory;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder / TEXT(""), ScratchDirectory)
			&& IFileManager::Get().DirectoryExists(*ScratchDirectory))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}
};
} // namespace VFXForgeMagicCircleAuthoringTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAuthorMagicCircle,
	"VFXForge.Niagara.Authoring.MagicCircle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAuthorMagicCircle::RunTest(const FString& Parameters)
{
	using namespace VFXForgeMagicCircleAuthoringTest;

	(void)Parameters;

	FScratchDestination Scratch;
	const FString SystemObjectPath = Scratch.ObjectPath();

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("folder_path"), Scratch.Folder);
	Input->SetStringField(TEXT("system_name"), Scratch.SystemName);
	// Never true: a test that saves would leave assets inside the tutorial folder if it failed part way.
	Input->SetBoolField(TEXT("save_assets"), false);

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(Input, Result))
	{
		FString Code, Message;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), Code);
			Result->TryGetStringField(TEXT("error_message"), Message);
		}
		AddError(FString::Printf(TEXT("Authoring failed: %s / %s"), *Code, *Message));
		return false;
	}

	double SystemNodes = 0.0;
	double EmitterNodes = 0.0;
	Result->TryGetNumberField(TEXT("overview_system_nodes"), SystemNodes);
	Result->TryGetNumberField(TEXT("overview_emitter_nodes"), EmitterNodes);
	AddInfo(FString::Printf(
		TEXT("Authored %s (overview system nodes=%d, emitter nodes=%d)"),
		*SystemObjectPath, static_cast<int32>(SystemNodes), static_cast<int32>(EmitterNodes)));

	// The reported counts are part of the tool's contract, so they are asserted rather than only logged.
	TestEqual(TEXT("The recipe reports one overview system node"), static_cast<int32>(SystemNodes), 1);
	TestEqual(TEXT("The recipe reports three overview emitter nodes"), static_cast<int32>(EmitterNodes), 3);

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemObjectPath);
	if (!System)
	{
		AddError(FString::Printf(TEXT("%s could not be resolved after authoring."), *SystemObjectPath));
		return false;
	}

	// Timeline side: the runtime emitter handles, which is what the emitter timeline lists.
	TArray<FString> HandleNames;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		HandleNames.Add(Handle.GetName().ToString());
	}
	HandleNames.Sort();
	AddInfo(FString::Printf(TEXT("Timeline handles (%d): %s"), HandleNames.Num(), *FString::Join(HandleNames, TEXT(", "))));

	TestEqual(TEXT("Authored system has three emitter handles"), HandleNames.Num(), 3);
	for (const TCHAR* Expected : ExpectedEmitters)
	{
		TestTrue(
			FString::Printf(TEXT("Authored timeline contains %s"), Expected),
			HandleNames.Contains(FString(Expected)));
	}

	// System Overview side: the editor-only graph, which is the half the old path never populated.
	int32 OverviewSystemNodes = 0;
	TArray<FString> OverviewEmitterNames;
	const UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	TestTrue(TEXT("Authored system has system editor data"), EditorData != nullptr);
	const UEdGraph* OverviewGraph = EditorData ? EditorData->GetSystemOverviewGraph() : nullptr;
	TestTrue(TEXT("Authored system has a System Overview graph"), OverviewGraph != nullptr);
	if (OverviewGraph)
	{
		for (const UEdGraphNode* Node : OverviewGraph->Nodes)
		{
			const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
			if (!OverviewNode)
			{
				continue;
			}
			const FGuid Guid = OverviewNode->GetEmitterHandleGuid();
			if (!Guid.IsValid())
			{
				++OverviewSystemNodes;
				continue;
			}
			const FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
				[&Guid](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == Guid; });
			OverviewEmitterNames.Add(Handle ? Handle->GetName().ToString() : TEXT("<unresolved>"));
		}
	}
	OverviewEmitterNames.Sort();
	AddInfo(FString::Printf(
		TEXT("System Overview: %d system node(s), %d emitter node(s): %s"),
		OverviewSystemNodes, OverviewEmitterNames.Num(), *FString::Join(OverviewEmitterNames, TEXT(", "))));

	TestEqual(TEXT("Authored overview has one system node"), OverviewSystemNodes, 1);
	TestEqual(TEXT("Authored overview has three emitter nodes"), OverviewEmitterNames.Num(), 3);
	for (const TCHAR* Expected : ExpectedEmitters)
	{
		TestTrue(
			FString::Printf(TEXT("Authored System Overview contains %s"), Expected),
			OverviewEmitterNames.Contains(FString(Expected)));
	}

	// Duplication: every emitter object in the package must be either a handle instance or that
	// instance's ParentAtLastMerge snapshot.
	TSet<const UObject*> Instances;
	TSet<const UObject*> Snapshots;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (!Instance.Emitter)
		{
			continue;
		}
		Instances.Add(Instance.Emitter);
		if (const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData())
		{
			if (const UNiagaraEmitter* Snapshot = Data->GetParentAtLastMerge().Emitter)
			{
				Snapshots.Add(Snapshot);
			}
		}
	}

	TArray<UObject*> PackageContents;
	GetObjectsWithOuter(System->GetOutermost(), PackageContents, EGetObjectsFlags::IncludeNestedObjects);
	TArray<FString> Unattributed;
	int32 EmitterObjects = 0;
	for (const UObject* Object : PackageContents)
	{
		if (!Object || !Object->IsA<UNiagaraEmitter>())
		{
			continue;
		}
		++EmitterObjects;
		if (!Instances.Contains(Object) && !Snapshots.Contains(Object))
		{
			Unattributed.Add(Object->GetPathName());
		}
	}
	AddInfo(FString::Printf(
		TEXT("Emitter objects in package: %d (%d instances + %d merge snapshots)"),
		EmitterObjects, Instances.Num(), Snapshots.Num()));
	TestEqual(TEXT("Authored system has one emitter instance per handle"), Instances.Num(), 3);
	TestEqual(
		FString::Printf(TEXT("Authored system has no duplicated emitters (found: %s)"), *FString::Join(Unattributed, TEXT(", "))),
		Unattributed.Num(), 0);

	// The persistent example asset is the render tests' subject, not this one's. Naming it here records
	// that authoring tests and persistent render fixtures are deliberately separate concerns.
	AddInfo(FString::Printf(
		TEXT("Persistent render target %s is not loaded or modified by this test."),
		*VFXForgeMagicCircleTestTarget::ObjectPath()));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
