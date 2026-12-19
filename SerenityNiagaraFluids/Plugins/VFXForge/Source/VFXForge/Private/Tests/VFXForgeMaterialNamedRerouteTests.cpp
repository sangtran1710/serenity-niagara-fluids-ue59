/**
 * Named Reroute support in the Material staging, commit and inspection paths.
 * Assets are created in memory, never saved, and discarded after each test.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialMentorOperations.h"
#include "VFXForgeMaterialOperationModel.h"

namespace
{
struct FNamedRerouteMaterialFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString ScratchFolder;

	FNamedRerouteMaterialFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/NamedRerouteScratch_%s"), *Unique);
		Package = CreatePackage(*(ScratchFolder / TEXT("M_NamedRerouteProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(
			Package, TEXT("M_NamedRerouteProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			return;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FNamedRerouteMaterialFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Material)
		{
			Material->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);

		FString Directory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	}

	bool IsValid() const { return Package && Material && !ObjectPath.IsEmpty(); }

	FVFXForgeMaterialEditSession MakeSession() const
	{
		FVFXForgeMaterialEditSession Session;
		Session.TargetAssetPath = ObjectPath;
		Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		return Session;
	}
};

FVFXForgeMaterialStagedOperation AddNode(const FString& Alias, const FString& Type, const TSharedPtr<FJsonObject>& Properties = nullptr)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Operation.NodeAlias = Alias;
	Operation.ExpressionType = Type;
	Operation.Properties = Properties.IsValid() ? Properties : MakeShared<FJsonObject>();
	return Operation;
}

FVFXForgeMaterialStagedOperation AddDeclaration(const FString& Alias, const FString& Name)
{
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	Properties->SetStringField(TEXT("name"), Name);
	return AddNode(Alias, TEXT("NamedRerouteDeclaration"), Properties);
}

FVFXForgeMaterialStagedOperation AddUsage(const FString& Alias, const FString& Field, const FString& Value)
{
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	Properties->SetStringField(Field, Value);
	return AddNode(Alias, TEXT("NamedRerouteUsage"), Properties);
}

FVFXForgeMaterialStagedOperation Connect(const FString& Source, const FString& Target, const FString& InputName)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.TargetRef = TEXT("alias:") + Target;
	Operation.TargetInputName = InputName;
	return Operation;
}

FVFXForgeMaterialStagedOperation ConnectOutput(const FString& Source)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.MaterialInput = TEXT("EmissiveColor");
	return Operation;
}

TSet<FString> CollectIssueCodes(const TSharedPtr<FJsonObject>& Validation, const TCHAR* Field)
{
	TSet<FString> Codes;
	const TArray<TSharedPtr<FJsonValue>>* Issues = nullptr;
	if (Validation.IsValid() && Validation->TryGetArrayField(Field, Issues))
	{
		for (const TSharedPtr<FJsonValue>& Issue : *Issues)
		{
			Codes.Add(Issue->AsObject()->GetStringField(TEXT("code")));
		}
	}
	return Codes;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNamedRerouteValidationTest,
	"VFXForge.Material.NamedReroute.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialNamedRerouteValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("Declaration is allowlisted"),
		FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes().Contains(TEXT("NamedRerouteDeclaration")));
	TestEqual(TEXT("Declaration resolves to the engine class"),
		FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("NamedRerouteDeclaration")),
		UMaterialExpressionNamedRerouteDeclaration::StaticClass());
	TestEqual(TEXT("Usage resolves to the engine class"),
		FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("NamedRerouteUsage")),
		UMaterialExpressionNamedRerouteUsage::StaticClass());
	TestTrue(TEXT("Usage exposes an output"), FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("NamedRerouteUsage")) > 0);

	FString Error;
	TestFalse(TEXT("Declaration needs a name"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("NamedRerouteDeclaration"), MakeShared<FJsonObject>(), Error));
	TSharedRef<FJsonObject> Padded = MakeShared<FJsonObject>();
	Padded->SetStringField(TEXT("name"), TEXT(" Age"));
	TestFalse(TEXT("Declaration rejects padded names"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("NamedRerouteDeclaration"), Padded, Error));
	TSharedRef<FJsonObject> BadColor = MakeShared<FJsonObject>();
	BadColor->SetStringField(TEXT("name"), TEXT("Age"));
	BadColor->SetStringField(TEXT("node_color"), TEXT("red"));
	TestFalse(TEXT("Declaration rejects a non-object node_color"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("NamedRerouteDeclaration"), BadColor, Error));
	TestFalse(TEXT("Usage needs a declaration reference"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("NamedRerouteUsage"), MakeShared<FJsonObject>(), Error));
	TSharedRef<FJsonObject> Both = MakeShared<FJsonObject>();
	Both->SetStringField(TEXT("declaration_ref"), TEXT("alias:Decl"));
	Both->SetStringField(TEXT("declaration_name"), TEXT("Age"));
	TestFalse(TEXT("Usage refuses both ref and name"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("NamedRerouteUsage"), Both, Error));

	FNamedRerouteMaterialFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		AddNode(TEXT("Clock"), TEXT("Time")),
		AddDeclaration(TEXT("AgeA"), TEXT("Age")),
		AddDeclaration(TEXT("AgeB"), TEXT("age")),
		AddUsage(TEXT("Missing"), TEXT("declaration_name"), TEXT("NoSuchName")),
		AddUsage(TEXT("NotADecl"), TEXT("declaration_ref"), TEXT("alias:Clock")),
		AddDeclaration(TEXT("Dangling"), TEXT("Dangling")),
		AddUsage(TEXT("ReadsDangling"), TEXT("declaration_ref"), TEXT("alias:Dangling")),
		Connect(TEXT("Clock"), TEXT("AgeA"), TEXT("Input")),
		ConnectOutput(TEXT("Clock")),
	};
	TSharedPtr<FJsonObject> Validation;
	TestTrue(TEXT("Validator runs"), FVFXForgeMaterialEditValidator::Validate(Session, Validation));
	const TSet<FString> Errors = CollectIssueCodes(Validation, TEXT("errors"));
	TestTrue(TEXT("Case-insensitive duplicate name refused"), Errors.Contains(TEXT("DUPLICATE_NAMED_REROUTE")));
	TestTrue(TEXT("Unknown declaration refused"), Errors.Contains(TEXT("UNRESOLVED_NAMED_REROUTE")));
	TestTrue(TEXT("Used but unconnected declaration refused"), Errors.Contains(TEXT("NAMED_REROUTE_DECLARATION_UNCONNECTED")));
	TestFalse(TEXT("Declaration Input is a valid pin"), Errors.Contains(TEXT("INVALID_TARGET_INPUT")));

	// A usage that feeds back into its own declaration is a cycle even though no wire closes it.
	FVFXForgeMaterialEditSession CycleSession = Fixture.MakeSession();
	CycleSession.StagedOperations = {
		AddDeclaration(TEXT("Loop"), TEXT("Loop")),
		AddUsage(TEXT("LoopRead"), TEXT("declaration_ref"), TEXT("alias:Loop")),
		AddNode(TEXT("Wave"), TEXT("Sine")),
		Connect(TEXT("LoopRead"), TEXT("Wave"), TEXT("Input")),
		Connect(TEXT("Wave"), TEXT("Loop"), TEXT("Input")),
		ConnectOutput(TEXT("Wave")),
	};
	TSharedPtr<FJsonObject> CycleValidation;
	TestTrue(TEXT("Cycle validator runs"), FVFXForgeMaterialEditValidator::Validate(CycleSession, CycleValidation));
	TestTrue(TEXT("Cycle through a named reroute detected"),
		CollectIssueCodes(CycleValidation, TEXT("errors")).Contains(TEXT("CYCLE_DETECTED")));

	// Declarations copy-pasted in the editor can share a GUID (seen in shipped content). Such a
	// handle must be refused as declaration_ref, while declaration_name still resolves.
	const FGuid SharedGuid = FGuid::NewGuid();
	for (const TCHAR* Name : { TEXT("Roughness"), TEXT("Metallic") })
	{
		UMaterialExpressionNamedRerouteDeclaration* Copy = NewObject<UMaterialExpressionNamedRerouteDeclaration>(Fixture.Material);
		Copy->MaterialExpressionGuid = SharedGuid;
		Copy->Name = Name;
		Fixture.Material->GetExpressionCollection().AddExpression(Copy);
	}
	const FString SharedHandle = FString::Printf(TEXT("material-expression:%s"), *SharedGuid.ToString());
	FVFXForgeMaterialEditSession Ambiguous = Fixture.MakeSession();
	Ambiguous.StagedOperations = {
		AddUsage(TEXT("ByHandle"), TEXT("declaration_ref"), SharedHandle),
		AddUsage(TEXT("ByName"), TEXT("declaration_name"), TEXT("Metallic")),
	};
	TSharedPtr<FJsonObject> AmbiguousValidation;
	FVFXForgeMaterialEditValidator::Validate(Ambiguous, AmbiguousValidation);
	const TSet<FString> AmbiguousErrors = CollectIssueCodes(AmbiguousValidation, TEXT("errors"));
	TestTrue(TEXT("Shared-GUID declaration_ref refused"), AmbiguousErrors.Contains(TEXT("AMBIGUOUS_TARGET_HANDLE")));
	TestFalse(TEXT("declaration_name still resolves"), AmbiguousErrors.Contains(TEXT("UNRESOLVED_NAMED_REROUTE")));

	TSharedPtr<FJsonObject> Inspection;
	FVFXForgeMaterialInspection::Inspect(Fixture.ObjectPath, 100, Inspection);
	for (const TSharedPtr<FJsonValue>& Entry : Inspection->GetArrayField(TEXT("named_reroutes")))
	{
		TestFalse(TEXT("Shared-GUID declaration marked unstable in the index"), Entry->AsObject()->GetBoolField(TEXT("handle_is_stable")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNamedRerouteCommitTest,
	"VFXForge.Material.NamedReroute.CommitAndInspect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialNamedRerouteCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FNamedRerouteMaterialFixture Fixture;
	if (!TestTrue(TEXT("Fixture created"), Fixture.IsValid()))
	{
		return false;
	}

	TSharedRef<FJsonObject> Declaration = MakeShared<FJsonObject>();
	Declaration->SetStringField(TEXT("name"), TEXT("Age"));
	TSharedRef<FJsonObject> Color = MakeShared<FJsonObject>();
	Color->SetNumberField(TEXT("r"), 0.1);
	Color->SetNumberField(TEXT("g"), 0.8);
	Color->SetNumberField(TEXT("b"), 0.3);
	Declaration->SetObjectField(TEXT("node_color"), Color);

	FVFXForgeMaterialEditSession Session = Fixture.MakeSession();
	Session.StagedOperations = {
		// The alias usage is staged before its declaration on purpose: binding must not depend on order.
		AddUsage(TEXT("AgeForWave"), TEXT("declaration_ref"), TEXT("alias:AgeDecl")),
		AddNode(TEXT("Clock"), TEXT("Time")),
		AddNode(TEXT("AgeDecl"), TEXT("NamedRerouteDeclaration"), Declaration),
		AddUsage(TEXT("AgeForScale"), TEXT("declaration_name"), TEXT("age")),
		AddNode(TEXT("Wave"), TEXT("Sine")),
		AddNode(TEXT("Scaled"), TEXT("Multiply")),
		Connect(TEXT("Clock"), TEXT("AgeDecl"), TEXT("Input")),
		Connect(TEXT("AgeForWave"), TEXT("Wave"), TEXT("Input")),
		Connect(TEXT("Wave"), TEXT("Scaled"), TEXT("A")),
		Connect(TEXT("AgeForScale"), TEXT("Scaled"), TEXT("B")),
		ConnectOutput(TEXT("Scaled")),
	};

	TSharedPtr<FJsonObject> Validation;
	TestTrue(TEXT("Validator runs"), FVFXForgeMaterialEditValidator::Validate(Session, Validation));
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("Named reroute graph validates"), bValid))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Named reroute graph commits and compiles"), FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)))
	{
		FString Code, Message;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), Code);
			Result->TryGetStringField(TEXT("error_message"), Message);
		}
		AddError(FString::Printf(TEXT("Commit failed: %s: %s"), *Code, *Message));
		return false;
	}

	UMaterialExpressionNamedRerouteDeclaration* WrittenDeclaration = nullptr;
	TArray<UMaterialExpressionNamedRerouteUsage*> WrittenUsages;
	for (UMaterialExpression* Expression : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (auto* AsDeclaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Expression)) WrittenDeclaration = AsDeclaration;
		if (auto* AsUsage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression)) WrittenUsages.Add(AsUsage);
	}
	if (!TestNotNull(TEXT("Declaration exists"), WrittenDeclaration) || !TestEqual(TEXT("Two usages exist"), WrittenUsages.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("Declaration name persisted"), WrittenDeclaration->Name, FName(TEXT("Age")));
	TestEqual(TEXT("Declaration colour persisted"), WrittenDeclaration->NodeColor.G, 0.8f);
	TestTrue(TEXT("Declaration input wired to Time"), Cast<UMaterialExpressionTime>(WrittenDeclaration->Input.Expression) != nullptr);
	for (const UMaterialExpressionNamedRerouteUsage* Usage : WrittenUsages)
	{
		TestTrue(TEXT("Usage bound to the declaration"), Usage->Declaration == WrittenDeclaration);
		TestEqual(TEXT("Usage GUID matches the declaration variable"), Usage->DeclarationGuid, WrittenDeclaration->VariableGuid);
	}

	TSharedPtr<FJsonObject> Inspection;
	TestTrue(TEXT("Inspect succeeds"), FVFXForgeMaterialInspection::Inspect(Fixture.ObjectPath, 100, Inspection));
	const TArray<TSharedPtr<FJsonValue>>& Index = Inspection->GetArrayField(TEXT("named_reroutes"));
	if (TestEqual(TEXT("Inspection indexes one declaration"), Index.Num(), 1))
	{
		TestEqual(TEXT("Index name"), Index[0]->AsObject()->GetStringField(TEXT("name")), FString(TEXT("Age")));
		TestEqual(TEXT("Index usage count"), static_cast<int32>(Index[0]->AsObject()->GetNumberField(TEXT("usage_count"))), 2);
		TestTrue(TEXT("Index reports a connected input"), Index[0]->AsObject()->GetBoolField(TEXT("input_connected")));
	}
	int32 UsageEntries = 0;
	for (const TSharedPtr<FJsonValue>& Value : Inspection->GetArrayField(TEXT("expressions")))
	{
		const TSharedPtr<FJsonObject>* Info = nullptr;
		if (Value->AsObject()->TryGetObjectField(TEXT("named_reroute"), Info)
			&& (*Info)->GetStringField(TEXT("role")) == TEXT("usage"))
		{
			++UsageEntries;
			TestEqual(TEXT("Usage reports its declaration name"), (*Info)->GetStringField(TEXT("name")), FString(TEXT("Age")));
		}
	}
	TestEqual(TEXT("Both usages annotated"), UsageEntries, 2);

	// Tracing from the output must cross the wireless usage -> declaration link and reach Time.
	TSharedPtr<FJsonObject> Trace;
	TestTrue(TEXT("Trace succeeds"),
		FVFXForgeMaterialMentorOperations::TraceFlow(Fixture.ObjectPath, TEXT("material_output:EmissiveColor"), TEXT("upstream"), 16, 64, Trace));
	bool bReachedTime = false;
	bool bSawRerouteLink = false;
	const TSharedPtr<FJsonObject> Upstream = Trace->GetObjectField(TEXT("upstream"));
	for (const TSharedPtr<FJsonValue>& Node : Upstream->GetArrayField(TEXT("nodes")))
	{
		bReachedTime |= Node->AsObject()->GetStringField(TEXT("class")) == TEXT("MaterialExpressionTime");
	}
	for (const TSharedPtr<FJsonValue>& Connection : Upstream->GetArrayField(TEXT("connections")))
	{
		FString Kind;
		bSawRerouteLink |= Connection->AsObject()->TryGetStringField(TEXT("connection_kind"), Kind) && Kind == TEXT("named_reroute");
	}
	TestTrue(TEXT("Upstream trace reaches Time through the named reroute"), bReachedTime);
	TestTrue(TEXT("Trace labels the implicit link"), bSawRerouteLink);

	// A second session may reuse the committed declaration by name and must not redeclare it.
	FVFXForgeMaterialEditSession Reuse = Fixture.MakeSession();
	Reuse.StagedOperations = { AddDeclaration(TEXT("AgeAgain"), TEXT("AGE")) };
	TSharedPtr<FJsonObject> ReuseValidation;
	FVFXForgeMaterialEditValidator::Validate(Reuse, ReuseValidation);
	TestTrue(TEXT("Existing declaration name is protected"),
		CollectIssueCodes(ReuseValidation, TEXT("errors")).Contains(TEXT("DUPLICATE_NAMED_REROUTE")));
	return true;
}
#endif
