#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraTypes.h"
#include "ObjectTools.h"
#include "PackageTools.h"
#include "HAL/FileManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeNiagaraRecipeOperations.h"

/**
 * Structural coverage for the system the magic-circle recipe assembles.
 *
 * This is the one test in the suite that runs the recipe's success path, because the two defects it
 * has to catch only exist in the assembled UNiagaraSystem and cannot be reached through validation:
 *
 *   - emitters appearing in the timeline while the System Overview graph holds no emitter nodes,
 *     which is what UNiagaraSystem::AddEmitterHandle produced (it appends to the runtime
 *     EmitterHandles array and never touches the editor-only overview graph);
 *   - emitter copies in the system package that no handle and no inheritance snapshot points at.
 *
 * Running the success path means authoring real content, so it is confined as tightly as the
 * recipe's own safety model allows: a GUID-suffixed scratch folder under the recipe's allowed
 * prefix, which cannot collide with anything (the recipe refuses to overwrite, so a collision would
 * fail the call rather than touch an existing asset), and every package this test creates is
 * deleted before it returns, on the failure paths as well as the success one. Nothing outside that
 * scratch folder is read, written or deleted.
 */

namespace VFXForgeNiagaraStructureTest
{
const TCHAR* const ExpectedHandleNames[] = { TEXT("Glyph"), TEXT("Ring"), TEXT("Sparks") };

/** Resolves the on-disk .uasset path for a package, empty when the package has never been saved. */
FString PackageFileOnDisk(const UPackage* Package)
{
	FString Filename;
	if (Package && FPackageName::DoesPackageExist(Package->GetName(), &Filename))
	{
		return Filename;
	}
	return FString();
}

/**
 * Removes every asset created under the scratch folder, whether or not it reached disk.
 *
 * Deletion is scoped by package name: only packages whose name starts with the scratch folder this
 * test created are touched, so a bug in the recipe's path handling cannot turn cleanup into a
 * delete of project content.
 */
void CleanUpScratchFolder(const FString& ScratchFolder)
{
	TArray<UObject*> ToDelete;
	TArray<FString> FilesToDelete;

	for (TObjectIterator<UPackage> It; It; ++It)
	{
		UPackage* Package = *It;
		if (!Package || !Package->GetName().StartsWith(ScratchFolder + TEXT("/")))
		{
			continue;
		}

		const FString Filename = PackageFileOnDisk(Package);
		if (!Filename.IsEmpty())
		{
			FilesToDelete.Add(Filename);
		}

		TArray<UObject*> Contents;
		GetObjectsWithOuter(Package, Contents, EGetObjectsFlags::None);
		for (UObject* Object : Contents)
		{
			if (Object && Object->IsAsset())
			{
				ToDelete.Add(Object);
			}
		}
	}

	if (!ToDelete.IsEmpty())
	{
		// Unchecked: these are assets this test created seconds ago, so there is no user to prompt
		// and no pre-existing referencer to warn about.
		ObjectTools::ForceDeleteObjects(ToDelete, /*ShowConfirmation=*/false);
	}
	for (const FString& Filename : FilesToDelete)
	{
		if (IFileManager::Get().FileExists(*Filename))
		{
			IFileManager::Get().Delete(*Filename, /*RequireExists=*/false, /*EvenReadOnly=*/true, /*Quiet=*/true);
		}
	}

	// Deleting the assets leaves the scratch directory itself behind. It is removed only if empty, so
	// an unexpected leftover file is left on disk to be seen rather than silently deleted.
	FString ScratchDirectory;
	if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory))
	{
		IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/false);
	}
}

/** RAII so an early return or a failed check still leaves the project as it was found. */
struct FScratchFolderScope
{
	FString Folder;

	explicit FScratchFolderScope(const FString& InFolder)
		: Folder(InFolder)
	{
	}

	~FScratchFolderScope()
	{
		CleanUpScratchFolder(Folder);
	}
};

FString ResultErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

FString ResultErrorMessage(const TSharedPtr<FJsonObject>& Result)
{
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	return Message;
}

/** What the test asserts on, gathered from a system in memory. */
struct FSystemStructure
{
	int32 HandleCount = 0;
	TArray<FName> HandleNames;
	int32 OverviewSystemNodes = 0;
	int32 OverviewEmitterNodes = 0;
	TArray<FGuid> OverviewEmitterGuids;
	/** UNiagaraEmitter objects owned by the system's own package, by object path. */
	TArray<FString> OwnedEmitterPaths;
	/** Of those, the ones an emitter handle points at. */
	TArray<FString> HandleInstanceEmitterPaths;
	/** Of those, the ParentAtLastMerge inheritance snapshots nested inside an instance. */
	TArray<FString> MergeSnapshotEmitterPaths;
	/** Of those, the ones that are neither: an extra copy nothing references. */
	TArray<FString> UnattributedEmitterPaths;
	/** Handle name -> whether at least one rapid iteration parameter is namespaced to it. */
	TMap<FName, bool> HandleHasNamespacedParameter;
	TArray<FName> UniqueEmitterNames;
	bool bHasEditorData = false;
	bool bHasOverviewGraph = false;
};

FSystemStructure ReadStructure(UNiagaraSystem& System)
{
	FSystemStructure Out;

	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		++Out.HandleCount;
		Out.HandleNames.Add(Handle.GetName());

		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (!Instance.Emitter)
		{
			Out.HandleHasNamespacedParameter.Add(Handle.GetName(), false);
			continue;
		}
		Out.UniqueEmitterNames.Add(FName(*Instance.Emitter->GetUniqueEmitterName()));

		// Module inputs are stored as rapid iteration parameters named through the emitter
		// namespace, e.g. Constants.Glyph.EmitterState.Loop Duration. If the rename broke the
		// binding, no parameter carries the handle name any more.
		bool bFound = false;
		const FString Needle = FString::Printf(TEXT(".%s."), *Handle.GetName().ToString());
		if (const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData())
		{
			TArray<UNiagaraScript*> Scripts;
			Data->GetScripts(Scripts, /*bCompilableOnly=*/false);
			for (const UNiagaraScript* Script : Scripts)
			{
				if (!Script)
				{
					continue;
				}
				TArray<FNiagaraVariable> Parameters;
				Script->RapidIterationParameters.GetParameters(Parameters);
				for (const FNiagaraVariable& Parameter : Parameters)
				{
					if (Parameter.GetName().ToString().Contains(Needle))
					{
						bFound = true;
						break;
					}
				}
				if (bFound)
				{
					break;
				}
			}
		}
		Out.HandleHasNamespacedParameter.Add(Handle.GetName(), bFound);
	}

	// Emitter objects living in the system's package, split into the instances the handles point at
	// and the ParentAtLastMerge snapshots Niagara nests inside each instance.
	//
	// A system whose emitters inherit from a standalone NE_ asset legitimately holds two emitter
	// objects per handle: the instance (Glyph_0) and the merge snapshot nested under it
	// (Glyph_0.Glyph_0), which is what FVersionedNiagaraEmitterData::GetParentAtLastMerge returns and
	// what the inheritance stack diffs against. This was verified against the two existing project
	// versions and against engine-authored templates: V1 and V2 both hold six emitter objects for
	// three handles with the same nesting, and the engine templates hold three for three only because
	// their emitters have no parent at all (parent <none>). So the raw count carries no signal; what
	// matters is that every emitter object is accounted for as either an instance or a snapshot of
	// one, and that no unattributed extra copy is left behind.
	TSet<const UObject*> HandleInstances;
	TSet<const UObject*> MergeSnapshots;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (!Instance.Emitter)
		{
			continue;
		}
		HandleInstances.Add(Instance.Emitter);
		if (const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData())
		{
			if (const UNiagaraEmitter* Snapshot = Data->GetParentAtLastMerge().Emitter)
			{
				MergeSnapshots.Add(Snapshot);
			}
		}
	}

	TArray<UObject*> PackageContents;
	GetObjectsWithOuter(System.GetOutermost(), PackageContents, EGetObjectsFlags::IncludeNestedObjects);
	for (const UObject* Object : PackageContents)
	{
		if (!Object || !Object->IsA<UNiagaraEmitter>())
		{
			continue;
		}
		Out.OwnedEmitterPaths.Add(Object->GetPathName());
		if (HandleInstances.Contains(Object))
		{
			Out.HandleInstanceEmitterPaths.Add(Object->GetPathName());
		}
		else if (MergeSnapshots.Contains(Object))
		{
			Out.MergeSnapshotEmitterPaths.Add(Object->GetPathName());
		}
		else
		{
			Out.UnattributedEmitterPaths.Add(Object->GetPathName());
		}
	}

	const UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System.GetEditorData());
	Out.bHasEditorData = EditorData != nullptr;
	if (EditorData)
	{
		if (const UEdGraph* OverviewGraph = EditorData->GetSystemOverviewGraph())
		{
			Out.bHasOverviewGraph = true;
			for (const UEdGraphNode* Node : OverviewGraph->Nodes)
			{
				const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
				if (!OverviewNode)
				{
					continue;
				}
				// The system node carries no emitter handle guid; every other node is an emitter
				// node (NiagaraOverviewNode.h, the two Initialize overloads).
				if (OverviewNode->GetEmitterHandleGuid().IsValid())
				{
					++Out.OverviewEmitterNodes;
					Out.OverviewEmitterGuids.Add(OverviewNode->GetEmitterHandleGuid());
				}
				else
				{
					++Out.OverviewSystemNodes;
				}
			}
		}
	}
	return Out;
}
} // namespace VFXForgeNiagaraStructureTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraSystemStructureTest,
	"VFXForge.Niagara.MagicCircleSystemStructure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraSystemStructureTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraStructureTest;
	(void)Parameters;

	// A fresh folder per run, so this can never collide with project content or with a previous run
	// that was interrupted before cleanup.
	const FString ScratchFolder = FString::Printf(
		TEXT("%s/AutomationScratch_%s"),
		FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix(),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString SystemName = TEXT("NS_StructureProbe");
	const FScratchFolderScope Cleanup(ScratchFolder);

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("folder_path"), ScratchFolder);
	Input->SetStringField(TEXT("system_name"), SystemName);
	// Saved so the reload half of the test has files to reload from.
	Input->SetBoolField(TEXT("save_assets"), true);

	TSharedPtr<FJsonObject> Result;
	const bool bAuthored = FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(Input, Result);
	if (!bAuthored)
	{
		AddError(FString::Printf(
			TEXT("AuthorMagicCircleSystem failed: %s / %s"),
			*ResultErrorCode(Result), *ResultErrorMessage(Result)));
		return false;
	}

	const FString SystemObjectPath = FString::Printf(
		TEXT("%s/%s.%s"), *ScratchFolder, *SystemName, *SystemName);

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemObjectPath);
	if (!System)
	{
		AddError(FString::Printf(TEXT("The authored system could not be resolved at %s."), *SystemObjectPath));
		return false;
	}

	// --- Structure as authored ---------------------------------------------------------
	{
		const FSystemStructure Structure = ReadStructure(*System);

		TestEqual(TEXT("System has exactly three emitter handles"), Structure.HandleCount, 3);
		for (const TCHAR* Expected : ExpectedHandleNames)
		{
			TestTrue(
				FString::Printf(TEXT("Handle named %s exists"), Expected),
				Structure.HandleNames.Contains(FName(Expected)));
		}

		// The uniqued-rename failure mode: a handle called Glyph_1 rather than Glyph would still
		// pass a count check, so the names are asserted exactly.
		for (const FName& Name : Structure.HandleNames)
		{
			TestTrue(
				FString::Printf(TEXT("Handle name %s is one of Glyph/Ring/Sparks"), *Name.ToString()),
				Name == FName(TEXT("Glyph")) || Name == FName(TEXT("Ring")) || Name == FName(TEXT("Sparks")));
		}

		// Diagnostic: attribute every emitter object in the package before asserting on the count.
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			if (!Instance.Emitter)
			{
				continue;
			}
			const FVersionedNiagaraEmitterData* ParentData = Instance.GetEmitterData();
			const FVersionedNiagaraEmitter Parent =
				ParentData ? ParentData->GetParent() : FVersionedNiagaraEmitter();
			const FVersionedNiagaraEmitter ParentAtLastMerge =
				ParentData ? ParentData->GetParentAtLastMerge() : FVersionedNiagaraEmitter();
			AddInfo(FString::Printf(
				TEXT("handle %s -> instance %s | parent %s | parentAtLastMerge %s"),
				*Handle.GetName().ToString(),
				*Instance.Emitter->GetPathName(),
				Parent.Emitter ? *Parent.Emitter->GetPathName() : TEXT("<none>"),
				ParentAtLastMerge.Emitter ? *ParentAtLastMerge.Emitter->GetPathName() : TEXT("<none>")));
		}

		// Duplication: exactly one emitter instance per handle, and every other emitter object in the
		// package accounted for as that instance's inheritance snapshot. An unattributed emitter is a
		// copy nothing points at, which is the actual duplicate defect.
		TestEqual(
			FString::Printf(
				TEXT("One emitter instance per handle (found: %s)"),
				*FString::Join(Structure.HandleInstanceEmitterPaths, TEXT(", "))),
			Structure.HandleInstanceEmitterPaths.Num(), 3);
		TestEqual(
			FString::Printf(
				TEXT("No unattributed emitter copies (found: %s)"),
				*FString::Join(Structure.UnattributedEmitterPaths, TEXT(", "))),
			Structure.UnattributedEmitterPaths.Num(), 0);
		TestEqual(
			FString::Printf(
				TEXT("Emitter objects are instances plus their merge snapshots (all: %s)"),
				*FString::Join(Structure.OwnedEmitterPaths, TEXT(", "))),
			Structure.OwnedEmitterPaths.Num(),
			Structure.HandleInstanceEmitterPaths.Num() + Structure.MergeSnapshotEmitterPaths.Num());

		// The overview graph, which is the check that actually distinguishes AddEmitterToSystem from
		// the previous AddEmitterHandle path.
		TestTrue(TEXT("System has UNiagaraSystemEditorData"), Structure.bHasEditorData);
		TestTrue(TEXT("System editor data has an overview graph"), Structure.bHasOverviewGraph);
		TestEqual(TEXT("Overview graph has one system node"), Structure.OverviewSystemNodes, 1);
		TestEqual(TEXT("Overview graph has three emitter nodes"), Structure.OverviewEmitterNodes, 3);

		// Each overview emitter node must point at a handle that exists, otherwise the overview would
		// draw nodes for emitters the system no longer has.
		for (const FGuid& Guid : Structure.OverviewEmitterGuids)
		{
			const bool bResolves = System->GetEmitterHandles().ContainsByPredicate(
				[&Guid](const FNiagaraEmitterHandle& Handle)
				{
					return Handle.GetId() == Guid;
				});
			TestTrue(TEXT("Overview emitter node resolves to a live handle"), bResolves);
		}

		// The rename has to keep the module inputs addressable: they are stored as rapid iteration
		// parameters namespaced by the emitter name, so a rename that did not fix them up leaves the
		// stack pointing at a namespace that no longer exists.
		for (const TCHAR* Expected : ExpectedHandleNames)
		{
			const bool* bBound = Structure.HandleHasNamespacedParameter.Find(FName(Expected));
			TestTrue(
				FString::Printf(TEXT("Module parameters resolve in the %s namespace"), Expected),
				bBound != nullptr && *bBound);
		}
		for (const TCHAR* Expected : ExpectedHandleNames)
		{
			TestTrue(
				FString::Printf(TEXT("Emitter instance unique name is %s"), Expected),
				Structure.UniqueEmitterNames.Contains(FName(Expected)));
		}
	}

	// The recipe reports the overview counts, so a caller that never opens the asset still sees them.
	{
		double ReportedSystemNodes = 0.0;
		double ReportedEmitterNodes = 0.0;
		TestTrue(
			TEXT("Result reports overview_system_nodes"),
			Result->TryGetNumberField(TEXT("overview_system_nodes"), ReportedSystemNodes));
		TestTrue(
			TEXT("Result reports overview_emitter_nodes"),
			Result->TryGetNumberField(TEXT("overview_emitter_nodes"), ReportedEmitterNodes));
		TestEqual(TEXT("Reported system node count"), static_cast<int32>(ReportedSystemNodes), 1);
		TestEqual(TEXT("Reported emitter node count"), static_cast<int32>(ReportedEmitterNodes), 3);

		bool bSaved = false;
		Result->TryGetBoolField(TEXT("saved"), bSaved);
		TestTrue(TEXT("Packages were saved"), bSaved);
	}

	// --- Structure after a save and reload ---------------------------------------------
	// The in-memory checks above pass on data that was never serialized. The overview graph is
	// editor-only UPROPERTY data on a separate UObject, so whether it survives a round trip through
	// the .uasset is a distinct question from whether it was built.
	{
		UPackage* SystemPackage = System->GetOutermost();
		TestFalse(TEXT("System package is not dirty after saving"), SystemPackage->IsDirty());

		TArray<UPackage*> ToReload;
		ToReload.Add(SystemPackage);
		// AssumeNegative: never prompt, and never silently save anything on the way out.
		FText ReloadError;
		const bool bReloaded = UPackageTools::ReloadPackages(
			ToReload, ReloadError, EReloadPackagesInteractionMode::AssumeNegative);
		TestTrue(
			FString::Printf(TEXT("System package reloaded (%s)"), *ReloadError.ToString()),
			bReloaded);

		UNiagaraSystem* Reloaded = LoadObject<UNiagaraSystem>(nullptr, *SystemObjectPath);
		if (!Reloaded)
		{
			AddError(TEXT("The system could not be resolved after reload."));
			return false;
		}

		const FSystemStructure Structure = ReadStructure(*Reloaded);
		TestEqual(TEXT("Reloaded system has three emitter handles"), Structure.HandleCount, 3);
		for (const TCHAR* Expected : ExpectedHandleNames)
		{
			TestTrue(
				FString::Printf(TEXT("Reloaded handle named %s exists"), Expected),
				Structure.HandleNames.Contains(FName(Expected)));
		}
		TestEqual(
			FString::Printf(
				TEXT("Reloaded system has one emitter instance per handle (found: %s)"),
				*FString::Join(Structure.HandleInstanceEmitterPaths, TEXT(", "))),
			Structure.HandleInstanceEmitterPaths.Num(), 3);
		TestEqual(
			FString::Printf(
				TEXT("Reloaded system has no unattributed emitter copies (found: %s)"),
				*FString::Join(Structure.UnattributedEmitterPaths, TEXT(", "))),
			Structure.UnattributedEmitterPaths.Num(), 0);
		TestTrue(TEXT("Reloaded system has editor data"), Structure.bHasEditorData);
		TestTrue(TEXT("Reloaded system has an overview graph"), Structure.bHasOverviewGraph);
		TestEqual(TEXT("Reloaded overview graph has one system node"), Structure.OverviewSystemNodes, 1);
		TestEqual(TEXT("Reloaded overview graph has three emitter nodes"), Structure.OverviewEmitterNodes, 3);
		for (const TCHAR* Expected : ExpectedHandleNames)
		{
			const bool* bBound = Structure.HandleHasNamespacedParameter.Find(FName(Expected));
			TestTrue(
				FString::Printf(TEXT("Reloaded module parameters resolve in the %s namespace"), Expected),
				bBound != nullptr && *bBound);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
