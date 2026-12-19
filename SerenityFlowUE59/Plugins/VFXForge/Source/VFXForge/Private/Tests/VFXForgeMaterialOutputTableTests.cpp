/**
 * VFXForge Material output-table tests
 *
 * The allowlist of drivable material outputs used to exist as five separate hand-written copies (the
 * schema enum, the validator's connectivity sweep, the validator's name-to-property lookup, the
 * committer's connected-output report and the inspection fingerprint). These tests pin the two
 * properties that made consolidating them worthwhile:
 *
 *   1. Every entry resolves to a real FExpressionInput on a stock UMaterial. UMaterial::
 *      GetExpressionInputForProperty is documented to return NULL for properties that have been
 *      removed from the UI, so an entry can be spelled correctly, compile, and still be dead. That
 *      failure is silent at the commit site -- it surfaces as COMMIT_APPLY_FAILED with no hint that
 *      the output name itself is the problem.
 *   2. The name list and the table stay in agreement, so the schema an agent reads cannot advertise
 *      an output the committer will refuse (or hide one it would accept).
 */

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "SceneTypes.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialOutputTableResolvesTest,
	"VFXForge.Material.OutputTable_Entries_Resolve_To_Real_Inputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialOutputTableResolvesTest::RunTest(const FString& Parameters)
{
	const TArray<TPair<FString, EMaterialProperty>>& Table =
		FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable();

	TestTrue(TEXT("The output table is not empty"), Table.Num() > 0);

	// A transient material is enough: GetExpressionInputForProperty maps a property onto a member of
	// the UMaterial itself, so it does not depend on the graph contents or on the asset being saved.
	UMaterial* Material = NewObject<UMaterial>(
		GetTransientPackage(),
		*FString::Printf(TEXT("M_OutputTableProbe_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
		RF_Transient);
	if (!Material)
	{
		AddError(TEXT("Could not create the probe UMaterial."));
		return false;
	}

	TSet<FString> SeenNames;
	TSet<int32> SeenProperties;
	for (const TPair<FString, EMaterialProperty>& Entry : Table)
	{
		TestFalse(
			FString::Printf(TEXT("Output name is not empty (%s)"), *Entry.Key),
			Entry.Key.IsEmpty());
		TestNotEqual(
			FString::Printf(TEXT("%s is not MP_MAX"), *Entry.Key),
			static_cast<int32>(Entry.Value),
			static_cast<int32>(MP_MAX));

		// The point of the test: a name that compiles but yields no input would fail only at commit.
		TestNotNull(
			FString::Printf(TEXT("%s resolves to a live FExpressionInput"), *Entry.Key),
			Material->GetExpressionInputForProperty(Entry.Value));

		bool bNameAlreadySeen = false;
		SeenNames.Add(Entry.Key, &bNameAlreadySeen);
		TestFalse(FString::Printf(TEXT("Output name %s appears once"), *Entry.Key), bNameAlreadySeen);

		// Two names pointing at one property would let an agent connect the same input twice under
		// different names, and the second connection would silently replace the first.
		bool bPropertyAlreadySeen = false;
		SeenProperties.Add(static_cast<int32>(Entry.Value), &bPropertyAlreadySeen);
		TestFalse(
			FString::Printf(TEXT("Property behind %s is not aliased by another name"), *Entry.Key),
			bPropertyAlreadySeen);
	}

	Material->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialOutputTableIsSingleSourceTest,
	"VFXForge.Material.OutputTable_Is_Single_Source_Of_Truth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialOutputTableIsSingleSourceTest::RunTest(const FString& Parameters)
{
	const TArray<TPair<FString, EMaterialProperty>>& Table =
		FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable();
	const TArray<FString>& Names = FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs();

	TestEqual(TEXT("The name list has one entry per table entry"), Names.Num(), Table.Num());
	for (int32 Index = 0; Index < Table.Num() && Index < Names.Num(); ++Index)
	{
		TestEqual(
			FString::Printf(TEXT("Name list preserves table order at index %d"), Index),
			Names[Index],
			Table[Index].Key);
	}

	// Round-trip: every advertised name resolves, and resolves to the property the table pairs it with.
	for (const TPair<FString, EMaterialProperty>& Entry : Table)
	{
		EMaterialProperty Resolved = MP_MAX;
		const bool bResolved =
			FVFXForgeMaterialOperationModel::ResolveMaterialProperty(Entry.Key, Resolved);
		TestTrue(FString::Printf(TEXT("%s resolves"), *Entry.Key), bResolved);
		if (bResolved)
		{
			TestEqual(
				FString::Printf(TEXT("%s resolves to its own property"), *Entry.Key),
				static_cast<int32>(Resolved),
				static_cast<int32>(Entry.Value));
		}
		TestTrue(
			FString::Printf(TEXT("%s is reported as an allowed input"), *Entry.Key),
			FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Entry.Key));
	}

	// Names that must stay out. Substrate's front-material and the material-attributes bundle would
	// bypass the per-output model entirely; the rest are either hidden, deprecated, or Lightmass
	// internals that the details panel does not expose either. "Emissive" is MP_EmissiveColor's
	// engine DisplayName rather than its enum name, and is deliberately not an accepted alias.
	for (const TCHAR* Rejected : { TEXT("MaterialAttributes"), TEXT("FrontMaterial"), TEXT("DiffuseColor"),
			TEXT("PixelDepthOffset"), TEXT("ShadingModel"), TEXT("Displacement"), TEXT(""),
			TEXT("Emissive"), TEXT("Base Color"), TEXT("BaseColour") })
	{
		EMaterialProperty Resolved = MP_MAX;
		TestFalse(
			FString::Printf(TEXT("'%s' does not resolve"), Rejected),
			FVFXForgeMaterialOperationModel::ResolveMaterialProperty(Rejected, Resolved));
		TestFalse(
			FString::Printf(TEXT("'%s' is not an allowed input"), Rejected),
			FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Rejected));
	}

	// Output-name matching is case-insensitive, because FString::operator== and TArray::Contains are
	// (UEOpEquals forwards to Equals(..., ESearchCase::IgnoreCase)). That predates the table -- the
	// TMap lookups this replaced hashed case-insensitively too -- so it is pinned as intended rather
	// than tightened: an agent that sends "basecolor" gets the connection it meant, and no two entries
	// in the table differ only by case (the uniqueness check above runs under the same comparison).
	{
		EMaterialProperty Resolved = MP_MAX;
		TestTrue(
			TEXT("Lowercased 'basecolor' resolves"),
			FVFXForgeMaterialOperationModel::ResolveMaterialProperty(TEXT("basecolor"), Resolved));
		TestEqual(
			TEXT("Lowercased 'basecolor' resolves to MP_BaseColor"),
			static_cast<int32>(Resolved),
			static_cast<int32>(MP_BaseColor));
		TestTrue(
			TEXT("Uppercased 'AMBIENTOCCLUSION' resolves"),
			FVFXForgeMaterialOperationModel::ResolveMaterialProperty(TEXT("AMBIENTOCCLUSION"), Resolved));
		TestEqual(
			TEXT("Uppercased 'AMBIENTOCCLUSION' resolves to MP_AmbientOcclusion"),
			static_cast<int32>(Resolved),
			static_cast<int32>(MP_AmbientOcclusion));
	}

	// The three outputs added when the copies were consolidated. Pinned by name because the whole
	// point of the consolidation was that adding an output is now a one-line change; a revert that
	// drops them would otherwise pass every other assertion here.
	for (const TCHAR* Expected : { TEXT("Specular"), TEXT("AmbientOcclusion"), TEXT("Refraction") })
	{
		TestTrue(
			FString::Printf(TEXT("%s is present"), Expected),
			FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Expected));
	}

	// The outputs that existed before, still present.
	for (const TCHAR* Expected : { TEXT("BaseColor"), TEXT("EmissiveColor"), TEXT("Opacity"),
			TEXT("OpacityMask"), TEXT("Roughness"), TEXT("Metallic"), TEXT("Normal"),
			TEXT("WorldPositionOffset") })
	{
		TestTrue(
			FString::Printf(TEXT("%s is still present"), Expected),
			FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Expected));
	}

	return true;
}

/**
 * The table reaches the two places an agent actually meets it: the advertised schema enum, and the
 * stage-time argument check. Both used to be able to disagree with the committer -- the enum because it
 * was a sixth hand-written list, and the staging path because it validated source_ref but not
 * material_input, so an unsupported name was accepted at staging and only refused later by the
 * validator.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialOutputStagingContractTest,
	"VFXForge.Material.OutputTable_Schema_And_Staging_Agree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialOutputStagingContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const TArray<FString>& Allowed = FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs();

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	Toolset.RegisterTools(Registry);

	// ---- The advertised enum is the table, entry for entry ----
	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(TEXT("Material"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	bool bFoundEnum = false;
	if (Description->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* ToolObj = nullptr;
			if (!ToolValue.IsValid() || !ToolValue->TryGetObject(ToolObj) || !ToolObj || !ToolObj->IsValid())
			{
				continue;
			}
			FString ToolName;
			(*ToolObj)->TryGetStringField(TEXT("name"), ToolName);
			if (ToolName != TEXT("stage_connect_material_output"))
			{
				continue;
			}

			const TSharedPtr<FJsonObject>* Schema = nullptr;
			const TSharedPtr<FJsonObject>* Props = nullptr;
			const TSharedPtr<FJsonObject>* MaterialInput = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* EnumValues = nullptr;
			if ((*ToolObj)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema && Schema->IsValid()
				&& (*Schema)->TryGetObjectField(TEXT("properties"), Props) && Props && Props->IsValid()
				&& (*Props)->TryGetObjectField(TEXT("material_input"), MaterialInput) && MaterialInput && MaterialInput->IsValid()
				&& (*MaterialInput)->TryGetArrayField(TEXT("enum"), EnumValues) && EnumValues)
			{
				bFoundEnum = true;
				TestEqual(TEXT("Schema enum lists every table entry"), EnumValues->Num(), Allowed.Num());
				for (const FString& Name : Allowed)
				{
					const bool bAdvertised = EnumValues->ContainsByPredicate(
						[&Name](const TSharedPtr<FJsonValue>& Value)
						{
							return Value.IsValid() && Value->AsString() == Name;
						});
					TestTrue(FString::Printf(TEXT("Schema advertises %s"), *Name), bAdvertised);
				}
			}
			break;
		}
	}
	TestTrue(TEXT("stage_connect_material_output advertises a material_input enum"), bFoundEnum);

	// ---- Staging accepts exactly the allowlist, and refuses the rest on the spot ----
	// The session is created straight through the store: staging validates its arguments before it
	// touches the target, so this needs a session ID rather than a real asset on disk.
	FString SessionId;
	if (!TestTrue(TEXT("Creates an edit session"), SessionStore.Create(TEXT("/Game/VFXForgeScratch/M_Unused"), TEXT("baseline"), SessionId)))
	{
		return false;
	}

	const auto Stage = [&Registry, &SessionId](const FString& MaterialInput, TSharedPtr<FJsonObject>& OutResult)
	{
		const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		Input->SetStringField(TEXT("source_ref"), TEXT("alias:Src"));
		Input->SetNumberField(TEXT("output_index"), 0);
		Input->SetStringField(TEXT("material_input"), MaterialInput);
		return Registry.ExecuteTool(TEXT("Material"), TEXT("stage_connect_material_output"), Input, OutResult);
	};

	for (const FString& Name : Allowed)
	{
		TSharedPtr<FJsonObject> Result;
		Stage(Name, Result);
		bool bSuccess = false;
		if (Result.IsValid())
		{
			Result->TryGetBoolField(TEXT("success"), bSuccess);
		}
		TestTrue(FString::Printf(TEXT("Staging accepts %s"), *Name), bSuccess);
	}

	// These are the names MCP probing showed being accepted at staging before the guard was added.
	// MaterialAttributes would bypass the per-output model entirely; the others are hidden, deprecated
	// or Substrate-only properties, or a display name rather than an enum name.
	for (const TCHAR* Rejected : { TEXT("MaterialAttributes"), TEXT("FrontMaterial"), TEXT("PixelDepthOffset"),
			TEXT("Emissive"), TEXT("Displacement"), TEXT("ShadingModel") })
	{
		TSharedPtr<FJsonObject> Result;
		Stage(Rejected, Result);
		bool bSuccess = true;
		FString ErrorCode;
		if (Result.IsValid())
		{
			Result->TryGetBoolField(TEXT("success"), bSuccess);
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
		}
		TestFalse(FString::Printf(TEXT("Staging refuses %s"), Rejected), bSuccess);
		TestEqual(FString::Printf(TEXT("%s is refused as INVALID_MATERIAL_INPUT"), Rejected), ErrorCode, FString(TEXT("INVALID_MATERIAL_INPUT")));
	}

	// Refused operations must not have been recorded. Only the accepted ones are staged, so a guard that
	// reported an error after storing the operation would still leave the session poisoned.
	FVFXForgeMaterialEditSession Session;
	if (SessionStore.Get(SessionId, Session))
	{
		TestEqual(TEXT("Only the allowlisted operations were staged"), Session.StagedOperations.Num(), Allowed.Num());
	}

	return true;
}
