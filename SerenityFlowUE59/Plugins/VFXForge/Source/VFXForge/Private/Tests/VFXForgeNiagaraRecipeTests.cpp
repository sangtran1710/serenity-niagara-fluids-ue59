#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraRecipeOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

/**
 * Coverage for the create-only magic-circle recipe: request validation, default safety of the
 * typed flags, and the registered schema.
 *
 * Every case here stops before any asset is created. That is deliberate: the recipe writes under
 * /Game, so a success-path test would author real content into whatever project runs the suite.
 * The happy path and the collision refusal are exercised by invoking the tool against a scratch
 * folder in an editor session, not from automation.
 */

namespace
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const RecipeTool = TEXT("author_magic_circle_system");

FString AllowedFolder()
{
	return FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix();
}

/** A request that passes validation. Individual tests then break exactly one field. */
TSharedRef<FJsonObject> MakeRecipeInput()
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("folder_path"), AllowedFolder());
	Input->SetStringField(TEXT("system_name"), TEXT("NS_MagicCircle_Test"));
	return Input;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

FString ErrorMessage(const TSharedPtr<FJsonObject>& Result)
{
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	return Message;
}

/** Runs validation only; never reaches asset creation. */
bool Validate(const TSharedRef<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString Folder;
	FString SystemName;
	return FVFXForgeNiagaraRecipeOperations::ValidateRecipeRequest(Input, Folder, SystemName, OutResult);
}

const TSharedPtr<FJsonObject>* FindRecipeTool(const TSharedRef<FJsonObject>& DescribeResult)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!DescribeResult->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Tool) || !Tool || !Tool->IsValid())
		{
			continue;
		}
		FString Name;
		if ((*Tool)->TryGetStringField(TEXT("name"), Name) && Name == RecipeTool)
		{
			return Tool;
		}
	}
	return nullptr;
}

bool RequiredContains(const TSharedPtr<FJsonObject>& Schema, const FString& FieldName)
{
	const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
	if (!Schema->TryGetArrayField(TEXT("required"), Required) || !Required)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Required)
	{
		FString Field;
		if (Value.IsValid() && Value->TryGetString(Field) && Field == FieldName)
		{
			return true;
		}
	}
	return false;
}

/** Returns the declared "type" of a schema property, or an empty string when absent. */
FString PropertyType(const TSharedPtr<FJsonObject>& Schema, const FString& PropertyName)
{
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!Schema->TryGetObjectField(TEXT("properties"), Properties) || !Properties || !Properties->IsValid())
	{
		return FString();
	}
	const TSharedPtr<FJsonObject>* Property = nullptr;
	if (!(*Properties)->TryGetObjectField(PropertyName, Property) || !Property || !Property->IsValid())
	{
		return FString();
	}
	FString Type;
	(*Property)->TryGetStringField(TEXT("type"), Type);
	return Type;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRecipeValidationTest,
	"VFXForge.Niagara.MagicCircleRecipeValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRecipeValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	// Baseline stays valid so each rejection below isolates one defect.
	TestTrue(TEXT("Accepts a well-formed request"), Validate(MakeRecipeInput(), Result));

	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), AllowedFolder() / TEXT("Nested/Deeper"));
		TestTrue(TEXT("Accepts a folder beneath the allowed prefix"), Validate(Input, Result));
	}
	{
		// Trailing separators are trimmed rather than producing a double-slash package name.
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), AllowedFolder() + TEXT("//"));
		FString Folder;
		FString SystemName;
		TestTrue(
			TEXT("Accepts and trims trailing separators"),
			FVFXForgeNiagaraRecipeOperations::ValidateRecipeRequest(Input, Folder, SystemName, Result));
		TestEqual(TEXT("Trailing separators removed"), Folder, AllowedFolder());
	}

	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), TEXT("/Game/SomeoneElsesFolder"));
		TestFalse(TEXT("Rejects a folder outside the allowed prefix"), Validate(Input, Result));
		TestEqual(
			TEXT("Outside-scope error code"),
			ErrorCode(Result),
			FString(TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE")));
	}
	{
		// A sibling folder that merely shares the prefix as a string is still outside scope.
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), AllowedFolder() + TEXT("_Sibling"));
		TestFalse(TEXT("Rejects a prefix-adjacent sibling folder"), Validate(Input, Result));
		TestEqual(
			TEXT("Prefix-adjacent error code"),
			ErrorCode(Result),
			FString(TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), AllowedFolder() / TEXT("../../Escaped"));
		TestFalse(TEXT("Rejects a traversal in folder_path"), Validate(Input, Result));
		TestEqual(
			TEXT("Traversal error code"),
			ErrorCode(Result),
			FString(TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), TEXT("/Engine/Transient"));
		TestFalse(TEXT("Rejects an engine folder"), Validate(Input, Result));
	}

	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->RemoveField(TEXT("folder_path"));
		TestFalse(TEXT("Rejects a missing folder_path"), Validate(Input, Result));
		TestEqual(TEXT("Missing folder_path error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), FString());
		TestFalse(TEXT("Rejects an empty folder_path"), Validate(Input, Result));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->RemoveField(TEXT("system_name"));
		TestFalse(TEXT("Rejects a missing system_name"), Validate(Input, Result));
		TestEqual(TEXT("Missing system_name error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		// system_name is concatenated into package paths, so separators and dots must not survive.
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("system_name"), TEXT("Sub/NS_Circle"));
		TestFalse(TEXT("Rejects a path separator in system_name"), Validate(Input, Result));
		TestEqual(TEXT("Unsafe name error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

		Input->SetStringField(TEXT("system_name"), TEXT("NS_Circle.NS_Circle"));
		TestFalse(TEXT("Rejects a dot in system_name"), Validate(Input, Result));

		Input->SetStringField(TEXT("system_name"), TEXT("../NS_Circle"));
		TestFalse(TEXT("Rejects a traversal in system_name"), Validate(Input, Result));

		// Quote, space and comma are all in INVALID_OBJECTNAME_CHARACTERS.
		Input->SetStringField(TEXT("system_name"), TEXT("NS\"Circle"));
		TestFalse(TEXT("Rejects invalid object-name characters"), Validate(Input, Result));
	}

	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetBoolField(TEXT("force"), true);
		TestFalse(TEXT("Rejects an unknown argument field"), Validate(Input, Result));
		TestEqual(TEXT("Unknown field error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
		TestTrue(
			TEXT("Unknown field message names the field"),
			ErrorMessage(Result).Contains(TEXT("force")));
	}
	{
		// analysis_id belongs to the registry knowledge gate and must not trip unknown-field checks.
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("analysis_id"), TEXT("analysis-123"));
		TestTrue(TEXT("Accepts the knowledge gate analysis_id"), Validate(Input, Result));
	}
	{
		TestFalse(TEXT("Rejects an empty argument object"), Validate(MakeShared<FJsonObject>(), Result));
		TestEqual(TEXT("Empty object error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		// The registry substitutes an empty object for a null input, but the operation is public and
		// must not dereference a null argument object either.
		const TSharedPtr<FJsonObject> NullInput;
		FString Folder;
		FString SystemName;
		TestFalse(
			TEXT("Rejects a null argument object"),
			FVFXForgeNiagaraRecipeOperations::ValidateRecipeRequest(NullInput, Folder, SystemName, Result));
		TestEqual(TEXT("Null object error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRecipeDefaultSafetyTest,
	"VFXForge.Niagara.MagicCircleRecipeDefaultSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRecipeDefaultSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	// Both flags are optional, and both default to the conservative value when absent.
	TestTrue(TEXT("Flags are optional"), Validate(MakeRecipeInput(), Result));

	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetBoolField(TEXT("overwrite_existing"), false);
		Input->SetBoolField(TEXT("save_assets"), false);
		TestTrue(TEXT("Accepts explicit false flags"), Validate(Input, Result));

		Input->SetBoolField(TEXT("overwrite_existing"), true);
		Input->SetBoolField(TEXT("save_assets"), true);
		TestTrue(TEXT("Accepts explicit true flags"), Validate(Input, Result));
	}

	// The flags must be JSON booleans. FJsonValue::TryGetBool coerces strings and numbers, so a
	// loose "true" would otherwise silently request an overwrite; the recipe checks the JSON type.
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("overwrite_existing"), TEXT("true"));
		TestFalse(TEXT("Rejects a string overwrite_existing"), Validate(Input, Result));
		TestEqual(TEXT("String flag error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
		TestTrue(
			TEXT("String flag message names the field"),
			ErrorMessage(Result).Contains(TEXT("overwrite_existing")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetNumberField(TEXT("overwrite_existing"), 1);
		TestFalse(TEXT("Rejects a numeric overwrite_existing"), Validate(Input, Result));
		TestEqual(TEXT("Numeric flag error code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetField(TEXT("overwrite_existing"), MakeShared<FJsonValueNull>());
		TestFalse(TEXT("Rejects a null overwrite_existing"), Validate(Input, Result));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("save_assets"), TEXT("1"));
		TestFalse(TEXT("Rejects a string save_assets"), Validate(Input, Result));
		TestTrue(
			TEXT("String save_assets message names the field"),
			ErrorMessage(Result).Contains(TEXT("save_assets")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetNumberField(TEXT("save_assets"), 0);
		TestFalse(TEXT("Rejects a numeric save_assets"), Validate(Input, Result));
	}

	// AuthorMagicCircleSystem re-reads both flags strictly, so a bad flag cannot slip through even
	// if a caller reaches the entry point without going through validation first. These calls are
	// refused before any package is created.
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("overwrite_existing"), TEXT("true"));
		TestFalse(
			TEXT("Entry point rejects a coerced overwrite flag"),
			FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(Input, Result));
		TestEqual(
			TEXT("Entry point flag error code"),
			ErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetStringField(TEXT("folder_path"), TEXT("/Game/Elsewhere"));
		Input->SetBoolField(TEXT("overwrite_existing"), true);
		TestFalse(
			TEXT("Entry point enforces scope regardless of the overwrite flag"),
			FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(Input, Result));
		TestEqual(
			TEXT("Entry point scope error code"),
			ErrorCode(Result),
			FString(TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE")));
	}

	// The prefix itself is a fixed compile-time constant under /Game, not caller-supplied.
	const FString Prefix = AllowedFolder();
	TestTrue(TEXT("Allowed prefix is a /Game path"), Prefix.StartsWith(TEXT("/Game/")));
	TestFalse(TEXT("Allowed prefix is not the whole of /Game"), Prefix == TEXT("/Game"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRecipeSchemaTest,
	"VFXForge.Niagara.MagicCircleRecipeSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRecipeSchemaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Declared before the registry: the registry holds raw delegates bound to this toolset, so the
	// toolset has to outlive it.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	bool bDescribeOk = false;
	Describe->TryGetBoolField(TEXT("success"), bDescribeOk);
	TestTrue(TEXT("Niagara toolset is registered"), bDescribeOk);

	const TSharedPtr<FJsonObject>* Tool = FindRecipeTool(Describe);
	TestNotNull(TEXT("author_magic_circle_system is registered"), Tool);
	if (!Tool)
	{
		return false;
	}

	bool bGated = false;
	(*Tool)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("Recipe tool is knowledge gated"), bGated);

	FString Description;
	(*Tool)->TryGetStringField(TEXT("description"), Description);
	TestTrue(
		TEXT("Description states the allowed prefix"),
		Description.Contains(AllowedFolder()));
	TestTrue(
		TEXT("Description states the create-only contract"),
		Description.Contains(TEXT("Create-only")));

	// The placeholder status is part of the advertised contract, not only of the result payload: a
	// caller choosing this tool has to know before it runs that the glyph layer is not the tutorial
	// look, otherwise the only signal is a success result it may never inspect.
	TestTrue(
		TEXT("Description declares the glyph layer a placeholder"),
		Description.Contains(TEXT("placeholder")));
	TestTrue(
		TEXT("Description names the placeholder_glyph result field"),
		Description.Contains(TEXT("placeholder_glyph=true")));
	TestTrue(
		TEXT("Description names the tutorial_parity result field"),
		Description.Contains(TEXT("tutorial_parity=false")));
	TestFalse(
		TEXT("Description does not claim tutorial parity"),
		Description.Contains(TEXT("tutorial magic-circle")));

	const TSharedPtr<FJsonObject>* SchemaPtr = nullptr;
	TestTrue(
		TEXT("Recipe tool exposes an input schema"),
		(*Tool)->TryGetObjectField(TEXT("input_schema"), SchemaPtr) && SchemaPtr && SchemaPtr->IsValid());
	if (!SchemaPtr || !SchemaPtr->IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Schema = *SchemaPtr;

	FString SchemaType;
	Schema->TryGetStringField(TEXT("type"), SchemaType);
	TestEqual(TEXT("Schema is an object schema"), SchemaType, FString(TEXT("object")));

	bool bAdditional = true;
	Schema->TryGetBoolField(TEXT("additionalProperties"), bAdditional);
	TestFalse(TEXT("Schema forbids additional properties"), bAdditional);

	TestEqual(TEXT("folder_path is a string"), PropertyType(Schema, TEXT("folder_path")), FString(TEXT("string")));
	TestEqual(TEXT("system_name is a string"), PropertyType(Schema, TEXT("system_name")), FString(TEXT("string")));
	// The flags are typed in the schema as well as in the implementation, so a coerced value is
	// rejected at the boundary rather than only inside the operation.
	TestEqual(TEXT("save_assets is a boolean"), PropertyType(Schema, TEXT("save_assets")), FString(TEXT("boolean")));
	TestEqual(
		TEXT("overwrite_existing is a boolean"),
		PropertyType(Schema, TEXT("overwrite_existing")),
		FString(TEXT("boolean")));
	TestEqual(
		TEXT("Knowledge gate injects analysis_id"),
		PropertyType(Schema, TEXT("analysis_id")),
		FString(TEXT("string")));

	TestTrue(TEXT("folder_path is required"), RequiredContains(Schema, TEXT("folder_path")));
	TestTrue(TEXT("system_name is required"), RequiredContains(Schema, TEXT("system_name")));
	TestTrue(TEXT("analysis_id is required"), RequiredContains(Schema, TEXT("analysis_id")));
	TestFalse(TEXT("save_assets is optional"), RequiredContains(Schema, TEXT("save_assets")));
	TestFalse(TEXT("overwrite_existing is optional"), RequiredContains(Schema, TEXT("overwrite_existing")));

	// Every field the schema advertises must also be accepted by the operation's own field filter,
	// otherwise a schema-valid call would be rejected as an unknown argument.
	{
		TSharedRef<FJsonObject> Input = MakeRecipeInput();
		Input->SetBoolField(TEXT("save_assets"), false);
		Input->SetBoolField(TEXT("overwrite_existing"), false);
		Input->SetStringField(TEXT("analysis_id"), TEXT("analysis-123"));
		TSharedPtr<FJsonObject> Result;
		TestTrue(TEXT("Schema-complete request passes validation"), Validate(Input, Result));
	}

	// The gate is enforced by the registry, not the recipe: a bound validator blocks dispatch.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString&, const FString& ToolsetName, const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult)
		{
			TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetBoolField(TEXT("success"), false);
			Error->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_TEST_BLOCK"));
			Error->SetStringField(TEXT("error_message"), ToolsetName + TEXT(".") + ToolName);
			OutResult = Error;
			return false;
		}));

	TSharedPtr<FJsonObject> GateResult;
	TestFalse(
		TEXT("Knowledge gate blocks the recipe tool"),
		Registry.ExecuteTool(NiagaraToolset, RecipeTool, MakeRecipeInput(), GateResult));
	TestEqual(
		TEXT("Gate rejection reaches the caller"),
		ErrorCode(GateResult),
		FString(TEXT("KNOWLEDGE_GATE_TEST_BLOCK")));

	// With the gate satisfied, dispatch reaches the recipe, which still enforces its own rules.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&)
		{
			return true;
		}));

	TSharedRef<FJsonObject> OutOfScope = MakeRecipeInput();
	OutOfScope->SetStringField(TEXT("folder_path"), TEXT("/Game/Elsewhere"));
	OutOfScope->SetStringField(TEXT("analysis_id"), TEXT("analysis-123"));
	TSharedPtr<FJsonObject> DispatchResult;
	TestFalse(
		TEXT("Gated dispatch reaches the recipe"),
		Registry.ExecuteTool(NiagaraToolset, RecipeTool, OutOfScope, DispatchResult));
	TestEqual(
		TEXT("Recipe scope rule applies through the registry"),
		ErrorCode(DispatchResult),
		FString(TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
