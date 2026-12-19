#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraEmitterInstance.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "Misc/ScopeExit.h"
#include "Engine/StaticMesh.h"
#include "VFXForgeCaptureNaming.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

/**
 * Coverage for the renderer property pair: get_niagara_renderer_properties reading what a renderer is set
 * to, and set_niagara_renderer_property changing one of those values.
 *
 * Every test builds its own UNiagaraSystem in an in-memory /Game package with a factory emitter, and tears
 * it down before returning. bAddDefaultModulesAndRenderers=true is what makes the fixture worth anything
 * here: it brings a real sprite renderer, so the tools are tested against the class an artist actually
 * edits rather than a hand-built stand-in. No persistent project content is loaded: a tool whose
 * purpose is to write an existing asset must be proven against disposable fixtures.
 *
 * Values are read back through the reader rather than off the renderer object. The pair is only useful if
 * the value one reports is the value the other wrote, and asserting against the UObject directly would let
 * the two drift apart while both tests still passed.
 *
 * Property names are looked up rather than hardcoded wherever a test only needs "a property of this kind"
 * - an unwritable one, an enum one. Hardcoding those would tie the tests to one engine version's field
 * list, which is the same reason the tools use reflection in the first place. SubImageSize is named
 * directly, because a sprite renderer without it would be a genuine change worth failing on.
 *
 * What is not covered, and why: there is no way to make a correct Niagara compile fail on demand from
 * outside the system, so COMPILE_ERRORS, COMPILE_PENDING and VALUE_NOT_PERSISTED have no test that
 * provokes them. Their shared rollback is exercised through the refusals that can be provoked, each of
 * which is asserted to leave the stored value untouched.
 */

namespace VFXForgeNiagaraRendererPropertyTest
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const ReadTool = TEXT("get_niagara_renderer_properties");
const TCHAR* const WriteTool = TEXT("set_niagara_renderer_property");
const TCHAR* const EmitterName = TEXT("Renderable");
const TCHAR* const SubImageSizeProperty = TEXT("SubImageSize");

/** A system with one factory emitter, which brings a sprite renderer with it. */
struct FRendererFixture
{
	UPackage* Package = nullptr;
	UNiagaraSystem* System = nullptr;
	FString SystemObjectPath;
	FString ScratchFolder;

	FRendererFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		// A /Game/ folder rather than /Temp/, because the writer refuses anything outside /Game/ by design.
		// Nothing is saved, so the folder exists in memory only; the destructor removes it either way.
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/RendererPropertyScratch_%s"), *Unique);

		Package = CreatePackage(*(ScratchFolder / TEXT("NS_RendererProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		System = NewObject<UNiagaraSystem>(
			Package, TEXT("NS_RendererProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!System)
		{
			return;
		}
		UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
		SystemObjectPath = System->GetPathName();

		UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(
			GetTransientPackage(),
			*FString::Printf(TEXT("NE_RendererSrc_%s"), *Unique),
			RF_Transactional);
		if (!Source)
		{
			return;
		}
		UNiagaraEmitterFactoryNew::InitializeEmitter(Source, /*bAddDefaultModulesAndRenderers=*/true);

		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *Source, Source->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
		if (FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; }))
		{
			Handle->SetName(FName(EmitterName), *System);
		}

		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	}

	~FRendererFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (System)
		{
			System->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);

		// Belt and braces: if anything did put a file on disk under the scratch folder, remove the folder
		// rather than leave content behind in /Game/.
		FString ScratchDirectory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory)
			&& IFileManager::Get().DirectoryExists(*ScratchDirectory))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return Package && System && System->GetEmitterHandles().Num() == 1;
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

/** Error code plus message, for failures a test did not expect and whoever reads the log has to diagnose. */
FString ResultErrorDetail(const TSharedPtr<FJsonObject>& Result)
{
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	const FString Code = ResultErrorCode(Result);
	return Message.IsEmpty() ? Code : FString::Printf(TEXT("%s: %s"), *Code, *Message);
}

bool ResultSucceeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

/** Runs the reader with the given filters. */
bool ReadRenderers(
	const FString& ObjectPath,
	const FString& EmitterFilter,
	const int32 RendererIndex,
	const FString& PropertyFilter,
	TSharedPtr<FJsonObject>& OutResult)
{
	FVFXForgeNiagaraInspection::FRendererQuery Query;
	Query.AssetPath = ObjectPath;
	Query.EmitterName = EmitterFilter;
	Query.RendererIndex = RendererIndex;
	Query.PropertyName = PropertyFilter;
	return FVFXForgeNiagaraInspection::ReadRendererProperties(Query, OutResult);
}

/** The first renderer object the reader reported, or null. */
TSharedPtr<FJsonObject> FirstRenderer(const TSharedPtr<FJsonObject>& Result)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter)
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
		if (!(*Emitter)->TryGetArrayField(TEXT("renderers"), Renderers) || !Renderers)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& RendererValue : *Renderers)
		{
			const TSharedPtr<FJsonObject>* Renderer = nullptr;
			if (RendererValue.IsValid() && RendererValue->TryGetObject(Renderer) && Renderer)
			{
				return *Renderer;
			}
		}
	}
	return nullptr;
}

/** Every property object the reader reported for the first renderer. */
TArray<TSharedPtr<FJsonObject>> RendererPropertyList(const TSharedPtr<FJsonObject>& Result)
{
	TArray<TSharedPtr<FJsonObject>> Properties;
	const TSharedPtr<FJsonObject> Renderer = FirstRenderer(Result);
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Renderer.IsValid() || !Renderer->TryGetArrayField(TEXT("properties"), Values) || !Values)
	{
		return Properties;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Object) && Object)
		{
			Properties.Add(*Object);
		}
	}
	return Properties;
}

/** One property of renderer 0 as the reader reports it, or null when it is not listed. */
TSharedPtr<FJsonObject> ReadProperty(const FString& ObjectPath, const FString& PropertyName)
{
	TSharedPtr<FJsonObject> Result;
	if (!ReadRenderers(ObjectPath, EmitterName, 0, PropertyName, Result))
	{
		return nullptr;
	}
	const TArray<TSharedPtr<FJsonObject>> Properties = RendererPropertyList(Result);
	return Properties.Num() == 1 ? Properties[0] : nullptr;
}

/** The x/y a reported vec2 property holds. */
bool ReadVec2(const TSharedPtr<FJsonObject>& Property, double& OutX, double& OutY)
{
	const TSharedPtr<FJsonObject>* Value = nullptr;
	if (!Property.IsValid() || !Property->TryGetObjectField(TEXT("value"), Value) || !Value)
	{
		return false;
	}
	return (*Value)->TryGetNumberField(TEXT("x"), OutX) && (*Value)->TryGetNumberField(TEXT("y"), OutY);
}

TSharedRef<FJsonValue> MakeVec2(const double X, const double Y)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("x"), X);
	Object->SetNumberField(TEXT("y"), Y);
	return MakeShared<FJsonValueObject>(Object);
}

TSharedRef<FJsonObject> MakeWriteInput(
	const FString& ObjectPath,
	const FString& PropertyName,
	const TSharedPtr<FJsonValue>& Value,
	const int32 RendererIndex = 0,
	const FString& EmitterFilter = EmitterName)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), ObjectPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterFilter);
	Input->SetNumberField(TEXT("renderer_index"), RendererIndex);
	Input->SetStringField(TEXT("property_name"), PropertyName);
	Input->SetField(TEXT("value"), Value);
	// Never true in these tests: the fixture package has no file on disk, and a test that saved one would
	// leave content behind in /Game/ if it failed part way.
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

/** Name of the first property the reader marks unwritable, so a refusal test does not hardcode a field. */
FString FindUnwritableProperty(const FString& ObjectPath)
{
	TSharedPtr<FJsonObject> Result;
	if (!ReadRenderers(ObjectPath, EmitterName, 0, FString(), Result))
	{
		return FString();
	}
	for (const TSharedPtr<FJsonObject>& Property : RendererPropertyList(Result))
	{
		bool bWritable = true;
		FString Name;
		if (Property->TryGetBoolField(TEXT("writable"), bWritable)
			&& !bWritable
			&& Property->TryGetStringField(TEXT("name"), Name))
		{
			return Name;
		}
	}
	return FString();
}

/** An enum property with at least two entries, plus an entry name that is not the current value. */
bool FindEnumProperty(const FString& ObjectPath, FString& OutName, FString& OutOtherEntry)
{
	TSharedPtr<FJsonObject> Result;
	if (!ReadRenderers(ObjectPath, EmitterName, 0, FString(), Result))
	{
		return false;
	}
	for (const TSharedPtr<FJsonObject>& Property : RendererPropertyList(Result))
	{
		bool bWritable = false;
		const TSharedPtr<FJsonObject>* Constraints = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		FString Current;
		if (!Property->TryGetBoolField(TEXT("writable"), bWritable) || !bWritable
			|| !Property->TryGetObjectField(TEXT("constraints"), Constraints) || !Constraints
			|| !(*Constraints)->TryGetArrayField(TEXT("enum_values"), Entries) || !Entries
			|| Entries->Num() < 2
			|| !Property->TryGetStringField(TEXT("value"), Current))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			FString EntryName;
			if (Entry.IsValid() && Entry->TryGetString(EntryName) && EntryName != Current)
			{
				Property->TryGetStringField(TEXT("name"), OutName);
				OutOtherEntry = EntryName;
				return !OutName.IsEmpty();
			}
		}
	}
	return false;
}

const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
		{
			FString Name;
			if ((*Entry)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
			{
				return Entry;
			}
		}
	}
	return nullptr;
}
} // namespace VFXForgeNiagaraRendererPropertyTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRendererPropertyReadTest,
	"VFXForge.Niagara.RendererPropertyRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRendererPropertyReadTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;

	FRendererFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the renderer fixture system."));
		return false;
	}

	// The fixture builds the system in memory, so its package is already dirty before any tool runs. What a
	// read-only tool must not do is change that flag, so the baseline is captured rather than assumed clean.
	const bool bDirtyBeforeReads = Fixture.Package->IsDirty();

	TSharedPtr<FJsonObject> Result;
	if (!ReadRenderers(Fixture.SystemObjectPath, FString(), INDEX_NONE, FString(), Result))
	{
		AddError(FString::Printf(TEXT("Reading renderers failed: %s"), *ResultErrorDetail(Result)));
		return false;
	}

	int32 RendererTotal = 0;
	Result->TryGetNumberField(TEXT("returned_renderer_total"), RendererTotal);
	TestTrue(TEXT("The factory emitter reports at least one renderer"), RendererTotal >= 1);

	const TSharedPtr<FJsonObject> Renderer = FirstRenderer(Result);
	if (!Renderer.IsValid())
	{
		AddError(TEXT("The reader reported no renderer object."));
		return false;
	}

	FString RendererClass;
	Renderer->TryGetStringField(TEXT("class"), RendererClass);
	TestTrue(
		FString::Printf(TEXT("The renderer class is reported (%s)"), *RendererClass),
		!RendererClass.IsEmpty());

	int32 PropertyCount = 0;
	Renderer->TryGetNumberField(TEXT("property_count"), PropertyCount);
	// Reflection is the whole point of the design: a renderer declares dozens of editable properties, so a
	// handful would mean the walk is finding almost none of them.
	TestTrue(
		FString::Printf(TEXT("Reflection found a realistic number of properties (%d)"), PropertyCount),
		PropertyCount >= 10);

	// SubImageSize is named directly rather than looked up: a sprite renderer without it would be a real
	// change worth failing on, and the write test needs a known vec2 to set.
	const TSharedPtr<FJsonObject> SubImageSize = ReadProperty(Fixture.SystemObjectPath, SubImageSizeProperty);
	if (!SubImageSize.IsValid())
	{
		AddError(TEXT("SubImageSize was not reported for renderer 0 of the factory emitter."));
		return false;
	}

	FString TypeName;
	SubImageSize->TryGetStringField(TEXT("type"), TypeName);
	TestEqual(TEXT("SubImageSize is reported as a vec2"), TypeName, FString(TEXT("vec2")));

	bool bWritable = false;
	SubImageSize->TryGetBoolField(TEXT("writable"), bWritable);
	TestTrue(TEXT("SubImageSize is writable"), bWritable);

	bool bValueSupported = false;
	SubImageSize->TryGetBoolField(TEXT("value_supported"), bValueSupported);
	TestTrue(TEXT("SubImageSize's value decodes"), bValueSupported);

	double X = 0.0;
	double Y = 0.0;
	TestTrue(TEXT("SubImageSize reports both components"), ReadVec2(SubImageSize, X, Y));

	FString Category;
	SubImageSize->TryGetStringField(TEXT("category"), Category);
	TestTrue(TEXT("The details-panel category is reported"), !Category.IsEmpty());

	// A renderer carries types this codec cannot represent - platform sets, attribute bindings, material
	// parameter arrays. Those must be listed with a refusal reason rather than omitted, so a caller can see
	// the property exists and why it cannot be written.
	const FString Unwritable = FindUnwritableProperty(Fixture.SystemObjectPath);
	if (!Unwritable.IsEmpty())
	{
		const TSharedPtr<FJsonObject> Property = ReadProperty(Fixture.SystemObjectPath, Unwritable);
		FString Reason;
		if (Property.IsValid())
		{
			Property->TryGetStringField(TEXT("write_refusal_reason"), Reason);
		}
		TestTrue(
			FString::Printf(TEXT("Unwritable property %s explains itself"), *Unwritable),
			!Reason.IsEmpty());
	}

	// Reading must not mark the asset as edited; a read-only tool that dirties a package would show up as
	// an unsaved change the artist did not make.
	TestEqual(
		TEXT("Reading does not change the package dirty state"),
		Fixture.Package->IsDirty(),
		bDirtyBeforeReads);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRendererPropertyFilterTest,
	"VFXForge.Niagara.RendererPropertyFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRendererPropertyFilterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;

	FRendererFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the renderer fixture system."));
		return false;
	}

	// See the read test: the in-memory fixture package starts dirty, so the invariant is that reads leave the
	// flag where they found it.
	const bool bDirtyBeforeReads = Fixture.Package->IsDirty();

	TSharedPtr<FJsonObject> Result;

	TestFalse(
		TEXT("An empty asset path is rejected"),
		ReadRenderers(FString(), FString(), INDEX_NONE, FString(), Result));
	TestFalse(TEXT("The rejection carries an error code"), ResultErrorCode(Result).IsEmpty());

	TestFalse(
		TEXT("A path with no asset is rejected"),
		ReadRenderers(TEXT("/Game/Nonexistent/NS_NoSuchThing"), FString(), INDEX_NONE, FString(), Result));
	TestFalse(TEXT("The missing asset carries an error code"), ResultErrorCode(Result).IsEmpty());

	// A filter matching nothing is an error rather than an empty result: an empty renderer list would read
	// as "this emitter has no renderers" when the truth is a mistyped name.
	TestFalse(
		TEXT("An unknown emitter name is rejected"),
		ReadRenderers(Fixture.SystemObjectPath, TEXT("NoSuchEmitter"), INDEX_NONE, FString(), Result));
	TestEqual(TEXT("Unknown emitter reports EMITTER_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));

	TestFalse(
		TEXT("An out-of-range renderer index is rejected"),
		ReadRenderers(Fixture.SystemObjectPath, EmitterName, 99, FString(), Result));
	TestEqual(TEXT("Bad index reports RENDERER_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("RENDERER_NOT_FOUND")));

	TestFalse(
		TEXT("An unknown property name is rejected"),
		ReadRenderers(Fixture.SystemObjectPath, EmitterName, 0, TEXT("NoSuchProperty"), Result));
	TestEqual(TEXT("Bad property reports PROPERTY_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("PROPERTY_NOT_FOUND")));

	// The unique emitter name is accepted alongside the handle name, matching the module input reader.
	const FString UniqueName = Fixture.System->GetEmitterHandles()[0].GetInstance().Emitter
		? Fixture.System->GetEmitterHandles()[0].GetInstance().Emitter->GetUniqueEmitterName()
		: FString();
	if (!UniqueName.IsEmpty())
	{
		TestTrue(
			FString::Printf(TEXT("The unique emitter name %s resolves"), *UniqueName),
			ReadRenderers(Fixture.SystemObjectPath, UniqueName, INDEX_NONE, FString(), Result));
	}

	// Truncation is reported rather than silently returning a short list.
	FVFXForgeNiagaraInspection::FRendererQuery Capped;
	Capped.AssetPath = Fixture.SystemObjectPath;
	Capped.EmitterName = EmitterName;
	Capped.MaxPropertiesPerRenderer = 1;
	if (FVFXForgeNiagaraInspection::ReadRendererProperties(Capped, Result))
	{
		bool bTruncated = false;
		Result->TryGetBoolField(TEXT("properties_truncated"), bTruncated);
		TestTrue(TEXT("A one-property cap reports truncation"), bTruncated);
		int32 Returned = 0;
		Result->TryGetNumberField(TEXT("returned_property_total"), Returned);
		TestEqual(TEXT("The cap is honoured"), Returned, 1);
	}
	else
	{
		AddError(FString::Printf(TEXT("Capped read failed: %s"), *ResultErrorDetail(Result)));
	}

	TestEqual(
		TEXT("Filtered reads do not change the package dirty state"),
		Fixture.Package->IsDirty(),
		bDirtyBeforeReads);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRendererPropertyWriteTest,
	"VFXForge.Niagara.RendererPropertyWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRendererPropertyWriteTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;

	FRendererFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the renderer fixture system."));
		return false;
	}

	const TSharedPtr<FJsonObject> Before = ReadProperty(Fixture.SystemObjectPath, SubImageSizeProperty);
	double BeforeX = 0.0;
	double BeforeY = 0.0;
	if (!ReadVec2(Before, BeforeX, BeforeY))
	{
		AddError(TEXT("Could not read SubImageSize before the write."));
		return false;
	}

	// Deliberately different from the default 1x1 sub-image layout, so value_changed is meaningful.
	const double TargetX = BeforeX + 3.0;
	const double TargetY = BeforeY + 1.0;

	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(TargetX, TargetY)),
			Result))
	{
		AddError(FString::Printf(TEXT("Setting SubImageSize failed: %s"), *ResultErrorDetail(Result)));
		return false;
	}

	TestTrue(TEXT("The write reports success"), ResultSucceeded(Result));

	bool bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("The write reports the value changed"), bValueChanged);

	FString CompileStatus;
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("The system compiled"), CompileStatus, FString(TEXT("compiled")));

	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("Nothing was saved to disk"), bSaved);

	// The reported previous value has to be the value the reader gave before the write, or a caller could
	// not restore it from the result alone.
	const TSharedPtr<FJsonObject>* PreviousValue = nullptr;
	if (Result->TryGetObjectField(TEXT("previous_value"), PreviousValue) && PreviousValue)
	{
		double PrevX = 0.0;
		double PrevY = 0.0;
		(*PreviousValue)->TryGetNumberField(TEXT("x"), PrevX);
		(*PreviousValue)->TryGetNumberField(TEXT("y"), PrevY);
		TestEqual(TEXT("previous_value.x matches what was read before"), PrevX, BeforeX);
		TestEqual(TEXT("previous_value.y matches what was read before"), PrevY, BeforeY);
	}
	else
	{
		AddError(TEXT("The write did not report a previous value."));
	}

	// Read back through the reader: the pair is only useful if it agrees with itself.
	const TSharedPtr<FJsonObject> After = ReadProperty(Fixture.SystemObjectPath, SubImageSizeProperty);
	double AfterX = 0.0;
	double AfterY = 0.0;
	if (ReadVec2(After, AfterX, AfterY))
	{
		TestEqual(TEXT("The reader reports the written x"), AfterX, TargetX);
		TestEqual(TEXT("The reader reports the written y"), AfterY, TargetY);
	}
	else
	{
		AddError(TEXT("Could not read SubImageSize back after the write."));
	}

	// Writing the same value again is allowed but reported as no change, so a caller can tell an applied
	// edit from a redundant one.
	if (FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(TargetX, TargetY)),
			Result))
	{
		bool bChangedAgain = true;
		Result->TryGetBoolField(TEXT("value_changed"), bChangedAgain);
		TestFalse(TEXT("Rewriting the same value reports no change"), bChangedAgain);
	}
	else
	{
		AddError(FString::Printf(TEXT("Rewriting the same value failed: %s"), *ResultErrorDetail(Result)));
	}

	// An enum is set by entry name. The property is looked up rather than named, because which enums a
	// renderer carries is exactly the sort of thing that shifts between engine versions.
	FString EnumProperty;
	FString EnumEntry;
	if (FindEnumProperty(Fixture.SystemObjectPath, EnumProperty, EnumEntry))
	{
		if (FVFXForgeNiagaraRendererOperations::SetRendererProperty(
				MakeWriteInput(
					Fixture.SystemObjectPath,
					EnumProperty,
					MakeShared<FJsonValueString>(EnumEntry)),
				Result))
		{
			FString Applied;
			Result->TryGetStringField(TEXT("applied_value"), Applied);
			TestEqual(
				FString::Printf(TEXT("%s holds the entry it was set to"), *EnumProperty),
				Applied,
				EnumEntry);

			const TSharedPtr<FJsonObject> EnumAfter = ReadProperty(Fixture.SystemObjectPath, EnumProperty);
			FString ReadBack;
			if (EnumAfter.IsValid())
			{
				EnumAfter->TryGetStringField(TEXT("value"), ReadBack);
			}
			TestEqual(TEXT("The reader agrees on the enum entry"), ReadBack, EnumEntry);
		}
		else
		{
			AddError(FString::Printf(
				TEXT("Setting enum %s to %s failed: %s"),
				*EnumProperty, *EnumEntry, *ResultErrorDetail(Result)));
		}

		// A name the enum has no entry for is refused rather than coerced to a number.
		TestFalse(
			TEXT("An unknown enum entry name is refused"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(
				MakeWriteInput(
					Fixture.SystemObjectPath,
					EnumProperty,
					MakeShared<FJsonValueString>(TEXT("NotAnEntryOfThisEnum"))),
				Result));
		TestEqual(TEXT("The bad entry is an argument error"),
			ResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}

	// The package is dirty because it was edited in memory; nothing was written to disk, which the saved
	// flag above already asserted. The fixture clears the flag in its destructor.
	TestTrue(TEXT("The edited package is marked dirty"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRendererPropertyRefusalTest,
	"VFXForge.Niagara.RendererPropertyRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRendererPropertyRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;

	FRendererFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("Could not build the renderer fixture system."));
		return false;
	}

	double BaselineX = 0.0;
	double BaselineY = 0.0;
	if (!ReadVec2(ReadProperty(Fixture.SystemObjectPath, SubImageSizeProperty), BaselineX, BaselineY))
	{
		AddError(TEXT("Could not read the baseline SubImageSize."));
		return false;
	}

	TSharedPtr<FJsonObject> Result;

	// Every target field is required. A partially addressed renderer is a caller mistake, not something to
	// resolve by guessing.
	{
		TSharedRef<FJsonObject> Input =
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0));
		Input->RemoveField(TEXT("renderer_index"));
		TestFalse(
			TEXT("A missing renderer_index is refused"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Result));
		TestEqual(TEXT("Missing renderer_index is an argument error"),
			ResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0));
		Input->RemoveField(TEXT("save_asset"));
		TestFalse(
			TEXT("A missing save_asset is refused"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Result));
	}
	{
		TSharedRef<FJsonObject> Input =
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0));
		Input->RemoveField(TEXT("value"));
		TestFalse(
			TEXT("A missing value is refused"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Result));
	}

	// Engine content is out of bounds regardless of what the property is.
	TestFalse(
		TEXT("A non-/Game/ asset path is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(TEXT("/Engine/Something/NS_Engine"), SubImageSizeProperty, MakeVec2(2.0, 2.0)),
			Result));
	TestEqual(TEXT("Engine content reports TARGET_NOT_PROJECT_ASSET"),
		ResultErrorCode(Result), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));

	TestFalse(
		TEXT("A missing asset is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(
				TEXT("/Game/Nonexistent/NS_NoSuchThing"), SubImageSizeProperty, MakeVec2(2.0, 2.0)),
			Result));
	TestEqual(TEXT("A missing asset reports ASSET_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	TestFalse(
		TEXT("An unknown emitter is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(
				Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0), 0, TEXT("NoSuchEmitter")),
			Result));
	TestEqual(TEXT("An unknown emitter reports EMITTER_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));

	// There is no System scope for renderers, so the name the module tools accept must not resolve here.
	TestFalse(
		TEXT("System is not an emitter for renderer purposes"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(
				Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0), 0, TEXT("System")),
			Result));

	TestFalse(
		TEXT("An out-of-range renderer index is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeVec2(2.0, 2.0), 99),
			Result));
	TestEqual(TEXT("A bad index reports RENDERER_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("RENDERER_NOT_FOUND")));

	TestFalse(
		TEXT("An unknown property is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(Fixture.SystemObjectPath, TEXT("NoSuchProperty"), MakeVec2(2.0, 2.0)),
			Result));
	TestEqual(TEXT("An unknown property reports PROPERTY_NOT_FOUND"),
		ResultErrorCode(Result), FString(TEXT("PROPERTY_NOT_FOUND")));

	// What the reader marks unwritable, the writer must refuse. If those two disagreed, a caller following
	// the reader's advice would still be able to write a property that should be off limits.
	const FString Unwritable = FindUnwritableProperty(Fixture.SystemObjectPath);
	if (!Unwritable.IsEmpty())
	{
		TestFalse(
			FString::Printf(TEXT("Unwritable property %s is refused"), *Unwritable),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(
				MakeWriteInput(Fixture.SystemObjectPath, Unwritable, MakeShared<FJsonValueNumber>(1.0)),
				Result));
		TestEqual(TEXT("An unwritable property reports PROPERTY_NOT_WRITABLE"),
			ResultErrorCode(Result), FString(TEXT("PROPERTY_NOT_WRITABLE")));
	}

	// A partial vector is refused rather than zeroing the component the caller left out.
	{
		TSharedRef<FJsonObject> Partial = MakeShared<FJsonObject>();
		Partial->SetNumberField(TEXT("x"), 4.0);
		TestFalse(
			TEXT("A vec2 missing a component is refused"),
			FVFXForgeNiagaraRendererOperations::SetRendererProperty(
				MakeWriteInput(
					Fixture.SystemObjectPath,
					SubImageSizeProperty,
					MakeShared<FJsonValueObject>(Partial)),
				Result));
		TestEqual(TEXT("A partial vector is an argument error"),
			ResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}

	// A scalar where a vector belongs is refused rather than broadcast across the components.
	TestFalse(
		TEXT("A number for a vec2 property is refused"),
		FVFXForgeNiagaraRendererOperations::SetRendererProperty(
			MakeWriteInput(Fixture.SystemObjectPath, SubImageSizeProperty, MakeShared<FJsonValueNumber>(4.0)),
			Result));

	// Every refusal above must have left the value alone. This is the assertion that the rollback path
	// actually restores rather than merely reporting failure.
	double AfterX = 0.0;
	double AfterY = 0.0;
	if (ReadVec2(ReadProperty(Fixture.SystemObjectPath, SubImageSizeProperty), AfterX, AfterY))
	{
		TestEqual(TEXT("SubImageSize.x survived every refusal"), AfterX, BaselineX);
		TestEqual(TEXT("SubImageSize.y survived every refusal"), AfterY, BaselineY);
	}
	else
	{
		AddError(TEXT("Could not read SubImageSize after the refusals."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRendererPropertyRegistrationTest,
	"VFXForge.Niagara.RendererPropertyRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRendererPropertyRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset, so the toolset
	// has to outlive it.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);

	const TSharedPtr<FJsonObject>* WriteEntry = FindTool(Describe, WriteTool);
	if (!WriteEntry)
	{
		AddError(TEXT("set_niagara_renderer_property is not registered in the Niagara toolset."));
		return false;
	}
	bool bGated = false;
	(*WriteEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("The writer is knowledge gated"), bGated);

	// The read-only counterpart must not be gated. The pair is only correct if that asymmetry holds: an
	// agent has to be able to look before it decides whether it needs to change anything.
	if (const TSharedPtr<FJsonObject>* ReadEntry = FindTool(Describe, ReadTool))
	{
		bool bReadGated = true;
		(*ReadEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bReadGated);
		TestFalse(TEXT("The reader stays ungated"), bReadGated);
	}
	else
	{
		AddError(TEXT("get_niagara_renderer_properties is not registered, so the pair is incomplete."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeLightBindingTest, "VFXForge.Niagara.LightRendererBindings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeLightBindingTest::RunTest(const FString&)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;
	FRendererFixture Fixture;
	if (!TestTrue(TEXT("Factory fixture"), Fixture.IsValid())) return false;
	const auto Instance = Fixture.System->GetEmitterHandles()[0].GetInstance();
	auto* Light = NewObject<UNiagaraLightRendererProperties>(Instance.Emitter, NAME_None, RF_Transactional);
	Instance.Emitter->AddRenderer(Light, Instance.Version);
	Fixture.System->RequestCompile(false, nullptr, nullptr); Fixture.System->WaitForCompilationComplete(false, false);
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName); Input->SetNumberField(TEXT("renderer_index"), 1);
	TSharedPtr<FJsonObject> Out;
	if (!TestTrue(TEXT("Read all bindings"), FVFXForgeNiagaraRendererOperations::GetLightRendererBindings(Input, Out))) { AddError(ResultErrorDetail(Out)); return false; }
	const auto Rows = Out->GetArrayField(TEXT("bindings"));
	for (const auto& RowValue : Rows)
	{
		const auto Row = RowValue->AsObject(); const FString Name = Row->GetStringField(TEXT("binding_name"));
		const auto Candidates = Row->GetArrayField(TEXT("candidates"));
		if (!TestTrue(*FString::Printf(TEXT("Typed candidate for %s"), *Name), Candidates.Num() > 0)) continue;
		Input->SetStringField(TEXT("binding_name"), Name); Input->SetStringField(TEXT("attribute_name"), Candidates[0]->AsString()); Input->SetBoolField(TEXT("save_asset"), false);
		if (!TestTrue(*Name, FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(Input, Out))) AddError(ResultErrorDetail(Out));
		else for (const auto& Fresh : Out->GetArrayField(TEXT("bindings")))
			if (Fresh->AsObject()->GetStringField(TEXT("binding_name")) == Name)
				TestTrue(TEXT("Exact typed dataset membership including LinearColor"), Fresh->AsObject()->GetBoolField(TEXT("dataset_member")));
	}
	Input->SetStringField(TEXT("binding_name"), TEXT("IntensityBinding"));
	TestFalse(TEXT("No invented intensity binding"), FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(Input, Out));
	Input->SetStringField(TEXT("binding_name"), TEXT("RadiusBinding")); Input->SetStringField(TEXT("attribute_name"), TEXT("Particles.Color"));
	TestFalse(TEXT("Wrong type refused"), FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(Input, Out));
	Input->SetStringField(TEXT("attribute_name"), TEXT("Particles.DoesNotExist"));
	TestFalse(TEXT("Absent refused"), FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(Input, Out));
	Input->RemoveField(TEXT("binding_name")); Input->RemoveField(TEXT("attribute_name"));
	Input->SetStringField(TEXT("property_name"), TEXT("RadiusScale")); Input->SetNumberField(TEXT("value"), 2);
	TestTrue(TEXT("Existing scalar RadiusScale writer"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Out));
	Input->SetStringField(TEXT("property_name"), TEXT("bUseInverseSquaredFalloff")); Input->SetBoolField(TEXT("value"), false);
	TestTrue(TEXT("Existing scalar falloff writer"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Out));
	if (TestTrue(TEXT("Read scalar after compile"), FVFXForgeNiagaraRendererOperations::GetLightRendererBindings(Input, Out)))
	{ TestEqual(TEXT("RadiusScale"), Out->GetNumberField(TEXT("RadiusScale")), 2.0); TestFalse(TEXT("Falloff"), Out->GetBoolField(TEXT("bUseInverseSquaredFalloff"))); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeLightSurfaceTest, "VFXForge.Niagara.LightSurfaceRuntime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeLightSurfaceTest::RunTest(const FString&)
{
	using namespace VFXForgeNiagaraRendererPropertyTest;
	const auto FixtureOwner = MakeShared<FRendererFixture>();
	auto& Fixture = *FixtureOwner;
	if (!TestTrue(TEXT("Factory CPU system"), Fixture.IsValid())) return false;
	const auto Instance = Fixture.System->GetEmitterHandles()[0].GetInstance();
	auto* Light = NewObject<UNiagaraLightRendererProperties>(Instance.Emitter, NAME_None, RF_Transactional);
	Instance.Emitter->AddRenderer(Light, Instance.Version);
	Instance.GetEmitterData()->GetRenderers()[0]->SetIsEnabled(false); // No emissive sprite can illuminate the evidence.
	Fixture.System->RequestCompile(false, nullptr, nullptr); Fixture.System->WaitForCompilationComplete(false, false);
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName); Input->SetNumberField(TEXT("renderer_index"), 1); Input->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Out;
	for (const TCHAR* Binding : { TEXT("ColorBinding"), TEXT("RadiusBinding"), TEXT("LightExponentBinding") })
	{
		Input->SetStringField(TEXT("binding_name"), Binding);
		Input->SetStringField(TEXT("attribute_name"), FString(Binding) == TEXT("ColorBinding") ? TEXT("Particles.Color") : TEXT("Particles.Lifetime"));
		if (!TestTrue(TEXT("Author binding through Forge"), FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(Input, Out))) { AddError(ResultErrorDetail(Out)); return false; }
	}
	Input->RemoveField(TEXT("binding_name")); Input->RemoveField(TEXT("attribute_name"));
	Input->SetStringField(TEXT("property_name"), TEXT("RadiusScale")); Input->SetNumberField(TEXT("value"), 150);
	if (!TestTrue(TEXT("Author radius scalar"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Out))) return false;
	Input->SetStringField(TEXT("property_name"), TEXT("bUseInverseSquaredFalloff")); Input->SetBoolField(TEXT("value"), false);
	if (!TestTrue(TEXT("Author falloff scalar"), FVFXForgeNiagaraRendererOperations::SetRendererProperty(Input, Out))) return false;
	Light->ColorAdd = FVector3f(10, 0, 0); // Red direct light; never a surface emissive material.
	Light->bAlphaScalesBrightness = false;
	const auto WorldOptions = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).RequiresHitProxies(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &WorldOptions);
	if (!TestNotNull(TEXT("Isolated runtime world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL()); World->BeginPlay();
	auto* Floor = World->SpawnActor<AStaticMeshActor>();
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")));
	Floor->SetActorScale3D(FVector(10));
	auto* Actor = World->SpawnActor<AActor>();
	auto* Component = NewObject<UNiagaraComponent>(Actor); Actor->AddInstanceComponent(Component); Component->SetAsset(Fixture.System);
	Component->SetWorldLocation(FVector(0, 0, 60)); Component->SetForceSolo(true); Component->RegisterComponentWithWorld(World);
	Component->Activate(true);
	Component->SetSystemFixedBounds(FBox(FVector(-1000), FVector(1000)));
	auto* CaptureActor = World->SpawnActor<AActor>();
	auto* Capture = NewObject<USceneCaptureComponent2D>(CaptureActor); CaptureActor->AddInstanceComponent(Capture);
	Capture->SetWorldLocation(FVector(-450, 0, 400)); Capture->SetWorldRotation((FVector::ZeroVector - Capture->GetComponentLocation()).Rotation());
	Capture->bCaptureEveryFrame = false; Capture->bCaptureOnMovement = false;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->PostProcessSettings.bOverride_AutoExposureMethod = true; Capture->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true; Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true; Capture->PostProcessSettings.AutoExposureBias = 0;
	Capture->ShowFlags.SetAtmosphere(false); Capture->ShowFlags.SetFog(false); Capture->ShowFlags.SetBloom(false);
	Capture->ShowFlags.SetParticles(true); Capture->ShowFlags.SetNiagara(true); Capture->ShowFlags.SetLighting(true);
	auto* Target = NewObject<UTextureRenderTarget2D>(Capture); Target->InitCustomFormat(256, 256, PF_B8G8R8A8, false); Target->UpdateResourceImmediate(true);
	Capture->TextureTarget = Target; Capture->RegisterComponentWithWorld(World);
	const auto Evidence = MakeShared<VFXForgeCaptureNaming::FReservation>();
	if (!TestTrue(TEXT("Evidence directory"), Evidence->Acquire(FPaths::ProjectSavedDir() / TEXT("Forge/Effects"), TEXT("LightSurface"), TEXT("Runtime"))))
	{ GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return false; }
	Fixture.System->AddToRoot();
	auto Simulate = [this, Light, Component, World](bool Enabled)
	{
		Light->SetIsEnabled(Enabled); Component->ReinitializeSystem();
		Component->RecreateRenderState_Concurrent();
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge); Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(1.f / 60.f); Component->SeekToDesiredAge(.5f); Component->TickComponent(0, LEVELTICK_All, nullptr);
		Component->UpdateBounds(); Component->MarkRenderTransformDirty(); Component->MarkRenderDynamicDataDirty();
		World->SendAllEndOfFrameUpdates(); FlushRenderingCommands();
		int32 Particles = 0;
		if (const auto Controller = Component->GetSystemInstanceController())
			if (const auto* SystemInstance = Controller->GetSoloSystemInstance())
				for (const auto& Emitter : SystemInstance->GetEmitters()) Particles += Emitter->GetNumParticles();
		TestTrue(TEXT("Real CPU particles alive at half second"), Particles > 0);
		AddInfo(FString::Printf(TEXT("Light fixture enabled=%d particles=%d"), Enabled, Particles));
	};
	auto Render = [Capture, Target, Evidence](const TCHAR* FileName, double& Energy) -> bool
	{
		for (int32 Tick = 0; Tick < 4; ++Tick) { Capture->CaptureScene(); FlushRenderingCommands(); }
		TArray<FColor> Pixels;
		if (!Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) || Pixels.Num() != 256 * 256) return false;
		Energy = 0; for (const auto& Pixel : Pixels) Energy += .2126 * Pixel.R + .7152 * Pixel.G + .0722 * Pixel.B;
		TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(256, 256, Pixels, PNG);
		return FFileHelper::SaveArrayToFile(PNG, *(Evidence->Directory / FileName));
	};
	// Yield to actual engine/render frames. Repeated synchronous captures are not a frame boundary.
	const auto OffEnergy = MakeShared<double>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Simulate]() { Simulate(false); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Frames = 0]() mutable { return ++Frames > 4; }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Render, OffEnergy, Simulate]() { TestTrue(TEXT("Render light off"), Render(TEXT("01_LightOff.png"), *OffEnergy)); Simulate(true); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Frames = 0]() mutable { return ++Frames > 4; }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Render, OffEnergy, Evidence, Component, World, FixtureOwner]()
	{
		double On = 0; TestTrue(TEXT("Render light on"), Render(TEXT("02_LightOn.png"), On));
		const bool Brightened = On > *OffEnergy + 256 * 256 * 2;
		TestTrue(TEXT("Opaque floor receives actual light, no sprites"), Brightened);
		auto Receipt = MakeShared<FJsonObject>(); Receipt->SetNumberField(TEXT("off_luminance_sum"), *OffEnergy); Receipt->SetNumberField(TEXT("on_luminance_sum"), On);
		Receipt->SetBoolField(TEXT("surface_brightened"), Brightened); Receipt->SetBoolField(TEXT("sprite_enabled"), false);
		Receipt->SetStringField(TEXT("scope"), TEXT("Isolated D3D12 world, opaque plane, manual exposure, no emissive sprite, CPU Niagara Light renderer off/on across engine frames. Visual review still required."));
		VFXForgeCaptureNaming::SaveJson(Evidence->Directory / TEXT("runtime.json"), Receipt); Evidence->Finish(Brightened ? TEXT("completed") : TEXT("runtime_failed"), TEXT("runtime.json"));
		Component->DeactivateImmediate(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); FixtureOwner->System->RemoveFromRoot(); return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
