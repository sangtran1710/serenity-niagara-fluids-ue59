#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeOp.h"
#include "NiagaraNodeStaticSwitch.h"
#include "NiagaraNodeReadDataSet.h"
#include "NiagaraNodeReroute.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScriptVariable.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraConstants.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraPureHlsl.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMcpServer.h"
#include "Serialization/JsonSerializer.h"

// Keep bounded translation cases outside the large native fixture test body.
struct FInitialTypedCase
{
	FNiagaraTypeDefinition Type;
	const TCHAR* Name;
	const TCHAR* Literal;
	double Value;
	TArray<double> Components = {};
	ENiagaraDefaultMode Mode = ENiagaraDefaultMode::Value;
};

static TArray<FInitialTypedCase> InitialTypedCases()
{
	return {
		{FNiagaraTypeDefinition::GetIntDef(), TEXT("InitialTypedInt"), TEXT("2147483647"), 2147483647.0},
		{FNiagaraTypeDefinition::GetBoolDef(), TEXT("InitialTypedBool"), TEXT("true"), 1.0},
		{FNiagaraTypeDefinition::GetVec2Def(), TEXT("InitialTypedVec2"), TEXT("(X=1.0,Y=2.0)"), 0, {1,2}},
		{FNiagaraTypeDefinition::GetVec3Def(), TEXT("InitialTypedVec3"), TEXT("1.0,2.0,3.0"), 0, {1,2,3}},
		{FNiagaraTypeDefinition::GetVec4Def(), TEXT("InitialTypedVec4"), TEXT("1.0,2.0,3.0,4.0"), 0, {1,2,3,4}},
		{FNiagaraTypeDefinition::GetColorDef(), TEXT("InitialTypedColor"), TEXT("(R=0.25,G=0.5,B=0.75,A=1.0)"), 0, {0.25,0.5,0.75,1}},
		{FNiagaraTypeDefinition::GetFloatDef(), TEXT("InitialBinding"), TEXT("5.0"), 5.0, {}, ENiagaraDefaultMode::Binding},
		{FNiagaraTypeDefinition::GetFloatDef(), TEXT("InitialCustom"), TEXT("6.0"), 6.0, {}, ENiagaraDefaultMode::Custom}
	};
}

static FORCENOINLINE bool CheckTypedInitialSources(FAutomationTestBase& Test, const FJsonObject& Receipt, bool Expected, bool ExpectDefaultMetadata = true)
{
	for (const auto& Case : InitialTypedCases())
	{
		const FString Name = TEXT("Particles.Initial.") + FString(Case.Name); int32 Observed = 0, Resolved = 0;
		for (const auto& Context : Receipt.GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
			for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Value->AsObject(); if (Row->GetStringField(TEXT("variable")) != Name) continue;
				++Observed; const auto Source = Row->GetObjectField(TEXT("initial_source_composition"));
				if (!Source->GetBoolField(TEXT("read_source_resolved")))
				{
					if (Expected) { FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(Name + TEXT(": ") + Diagnostic); }
					continue;
				}
				++Resolved;
				if (Case.Mode != ENiagaraDefaultMode::Value)
				{
					const auto& Ignored = Source->GetArrayField(TEXT("ignored_default_dependencies"));
					const FString Mode = !ExpectDefaultMetadata ? TEXT("unavailable_not_inferred") : Case.Mode == ENiagaraDefaultMode::Binding ? TEXT("Binding") : TEXT("Custom");
					bool ExactModeObserved = false;
					for (const auto& Item : Ignored)
					{
						const auto Evidence = Item->AsObject();
						ExactModeObserved |= Evidence->GetStringField(TEXT("default_mode")) == Mode;
						Test.TestFalse(Name + TEXT(" ignored dependency not used or provider-certified"), Evidence->GetBoolField(TEXT("default_dependency_used")) || Evidence->GetBoolField(TEXT("binding_target_provider_verified")));
						Test.TestTrue(Name + TEXT(" exact native Initial suppression retained"), Evidence->GetBoolField(TEXT("native_initial_load_default_suppression_verified")));
					}
					Test.TestTrue(Name + (ExpectDefaultMetadata ? TEXT(" actual metadata mode exercised, not missing-metadata fallback") : TEXT(" absent metadata explicitly reported without inventing default mode")), ExactModeObserved);
				}
				Test.TestTrue(Name + TEXT(" Spawn source composed, not dataset-only"), Source->GetBoolField(TEXT("spawn_initialization_source_verified")));
				Test.TestTrue(Name + TEXT(" later write excluded"), Source->GetNumberField(TEXT("later_write_count")) > 0);
				const auto Spawn = Row->GetObjectField(TEXT("temporal_spawn_source_history"));
				const auto Literal = Row->GetObjectField(TEXT("temporal_storage"))->GetObjectField(TEXT("spawn_translation"))->GetObjectField(TEXT("source_literal"));
				if (Case.Components.IsEmpty())
				{
					Test.TestEqual(Name + TEXT(" exact typed Spawn literal"), Spawn->GetNumberField(TEXT("literal_value")), Case.Value);
					Test.TestEqual(Name + TEXT(" exact typed translation literal"), Literal->GetNumberField(TEXT("value")), Case.Value);
				}
				else
				{
					const auto GraphValues = Spawn->GetArrayField(TEXT("literal_components")); const auto Translation = Literal->GetArrayField(TEXT("components"));
					if (!Test.TestEqual(Name + TEXT(" graph component count"), GraphValues.Num(), Case.Components.Num())
						|| !Test.TestEqual(Name + TEXT(" translation component count"), Translation.Num(), Case.Components.Num())) return false;
					for (int32 At = 0; At < Case.Components.Num(); ++At)
					{
						Test.TestEqual(Name + TEXT(" graph component"), GraphValues[At]->AsNumber(), Case.Components[At]);
						Test.TestEqual(Name + TEXT(" translation component"), Translation[At]->AsNumber(), Case.Components[At]);
					}
				}
				Test.TestFalse(Name + TEXT(" not runtime or whole-chain"), Source->GetBoolField(TEXT("runtime_value_verified")) || Source->GetBoolField(TEXT("whole_source_chain_verified")));
			}
		if (!Test.TestTrue(Name + TEXT(" actual native read observed"), Observed > 0)
			|| !Test.TestEqual(Name + TEXT(" source expectation"), Resolved > 0, Expected)) return false;
	}
	return true;
}

static FORCENOINLINE void CheckInitialLiteralSource(FAutomationTestBase& Test, const FString& SpawnCopy,
	const TArray<FNiagaraVariableBase>& InitialAttributes, const FNiagaraVariable& InitialAge)
{
	auto SourceCheck = [&](const FString& Text) { return VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(Text, InitialAttributes, InitialAge)->GetObjectField(TEXT("source_literal")); };
	for (const auto& Case : InitialTypedCases())
	{
		const FNiagaraVariable Variable(Case.Type, TEXT("Particles.Initial.Probe"));
		const TArray<FNiagaraVariableBase> Attributes = {FNiagaraVariableBase(Case.Type, TEXT("Initial.Probe"))};
		const FString TypeName = Case.Components.Num() ? FString::Printf(TEXT("float%d"), Case.Components.Num())
			: Case.Type == FNiagaraTypeDefinition::GetIntDef() ? TEXT("int") : Case.Type == FNiagaraTypeDefinition::GetFloatDef() ? TEXT("float") : TEXT("bool");
		TArray<FString> Parts; for (double Value : Case.Components) Parts.Add(FString::Printf(TEXT("%g"), Value));
		const FString TypedLiteral = Case.Components.IsEmpty() ? FString(Case.Literal) : TypeName + TEXT("(") + FString::Join(Parts, TEXT(",")) + TEXT(")");
		auto Check = [&](const FString& Literal, bool Local = false)
		{
			const FString Body = TEXT("void Simulate(inout FSimulationContext Context)\n{\n")
				+ (Local ? TypeName + TEXT(" Constant77 = ") + Literal + TEXT(";\n") : TEXT(""))
				+ TEXT("Context.Map.Particles.Probe = ") + (Local ? TEXT("Constant77") : Literal) + TEXT(";\n")
				+ TEXT("// Begin HandleMissingDefaultValues\nContext.Map.Particles.Initial.Probe = Context.Map.Particles.Probe;\n// End HandleMissingDefaultValues\n}\n");
			return VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(Body, Attributes, Variable)->GetObjectField(TEXT("source_literal"));
		};
		Test.TestTrue(TypeName + TEXT(" native typed constant direct"), Check(TypedLiteral)->GetBoolField(TEXT("translated_source_literal_verified")));
		Test.TestTrue(TypeName + TEXT(" native typed constant local"), Check(TypedLiteral, true)->GetBoolField(TEXT("translated_source_literal_verified")));
		if (Case.Components.IsEmpty()) Test.TestEqual(TypeName + TEXT(" exact value without float rounding"), Check(TypedLiteral)->GetNumberField(TEXT("value")), Case.Value);
		else for (const FString& Invalid : {TypeName + TEXT("(1.0)"), TypeName + TEXT("(1.0,OtherValue)"), TypeName + TEXT("(1.0,2.0,NaN)"), TypeName + TEXT("(1.0,2.0,3.0,4.0,5.0)")})
			Test.TestFalse(TypeName + TEXT(" component count/expression invalid"), Check(Invalid)->GetBoolField(TEXT("translated_source_literal_verified")));
		const TArray<FString> InvalidLiterals = Case.Type == FNiagaraTypeDefinition::GetFloatDef()
			? TArray<FString>{TEXT("NaN"), TEXT("1.5garbage"), TEXT("truegarbage"), TEXT("OtherValue")}
			: TArray<FString>{TEXT("2147483648"), TEXT("1.5"), TEXT("truegarbage"), TEXT("OtherValue")};
		for (const FString& Invalid : InvalidLiterals)
			Test.TestFalse(TypeName + TEXT(" malformed/out-of-range literal refused"), Check(Invalid)->GetBoolField(TEXT("translated_source_literal_verified")));
	}
	Test.TestTrue(TEXT("Spawn final direct literal source resolved separately"), SourceCheck(SpawnCopy)->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestEqual(TEXT("Spawn final literal source value"), SourceCheck(SpawnCopy)->GetNumberField(TEXT("value")), 9.0);
	Test.TestFalse(TEXT("Spawn source receipt is not a graph source certificate"), SourceCheck(SpawnCopy)->GetBoolField(TEXT("whole_source_chain_verified")));
	Test.TestFalse(TEXT("Spawn missing writer never borrows Initial copy as source"), SourceCheck(SpawnCopy.Replace(TEXT("Context.Map.Particles.Age = 9.0;"), TEXT("")))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Spawn nonliteral overwrite takes precedence"), SourceCheck(SpawnCopy.Replace(TEXT("= 9.0;"), TEXT("= 9.0;\nContext.Map.Particles.Age = Context.Map.Particles.Other;")))->GetBoolField(TEXT("translated_source_literal_verified")));
	const FString LastLiteral = SpawnCopy.Replace(TEXT("= 9.0;"), TEXT("= 9.0;\nContext.Map.Particles.Age = 3.0;"));
	Test.TestEqual(TEXT("Spawn final assignment wins, not first literal"), SourceCheck(LastLiteral)->GetNumberField(TEXT("value")), 3.0);
	Test.TestFalse(TEXT("Spawn inout Context call after source is unresolved"), SourceCheck(SpawnCopy.Replace(TEXT("// Begin"), TEXT("Opaque(Context);\n// Begin")))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Spawn source component write is unresolved"), SourceCheck(SpawnCopy.Replace(TEXT("// Begin"), TEXT("Context.Map.Particles.Age.x = 4.0;\n// Begin")))->GetBoolField(TEXT("translated_source_literal_verified")));
	for (const FString& Target : {FString(TEXT("Context.Touch()")), FString(TEXT("Context.Map..Other")), FString(TEXT("Context.Map.2Other")), FString(TEXT("Context.Map.Other[0]")), FString(TEXT("Context.Map.Other += 1; Context.Map.Next"))})
		Test.TestFalse(TEXT("Spawn invalid Context lvalue never bypasses constructor check"), SourceCheck(SpawnCopy.Replace(TEXT("// Begin"), *(Target + TEXT(" = float2(1.0,2.0);\n// Begin"))))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestTrue(TEXT("Spawn unrelated valid Context constructor assignment remains supported"), SourceCheck(SpawnCopy.Replace(TEXT("// Begin"), TEXT("Context.Map.Particles.Other = float2(1.0,2.0);\n// Begin")))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Spawn malformed numeric suffix is rejected"), SourceCheck(SpawnCopy.Replace(TEXT("9.0"), TEXT("9.0garbage")))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Spawn nonfinite literal is rejected"), SourceCheck(SpawnCopy.Replace(TEXT("9.0"), TEXT("1e1000")))->GetBoolField(TEXT("translated_source_literal_verified")));
	const FString LocalCopy = SpawnCopy.Replace(TEXT("Context.Map.Particles.Age = 9.0;"), TEXT("float Constant70 = 9.0f;\nContext.Map.Particles.Age = Constant70;"));
	Test.TestTrue(TEXT("Native local float constant resolves one hop"), SourceCheck(LocalCopy)->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Local duplicate declaration is refused"), SourceCheck(LocalCopy.Replace(TEXT("float Constant70 ="), TEXT("float Constant70 = 4.0;\nfloat Constant70 =")))->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Local nonliteral declaration is refused"), SourceCheck(LocalCopy.Replace(TEXT("9.0f"), TEXT("OtherValue")))->GetBoolField(TEXT("translated_source_literal_verified")));
	const FString Helper = TEXT("void HandlePreviousValuesForSpawn(inout FSimulationContext Context)\n{\nContext.Map.Particles.Previous.Age = Context.Map.Particles.Age;\n}\n");
	const FString CallCopy = SpawnCopy.Replace(TEXT("// Begin"), TEXT("HandlePreviousValuesForSpawn(Context);\n// Begin"));
	Test.TestTrue(TEXT("Inspected native Previous-only helper preserves current source"), SourceCheck(Helper + CallCopy)->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Native helper name alone is not evidence"), SourceCheck(CallCopy)->GetBoolField(TEXT("translated_source_literal_verified")));
	Test.TestFalse(TEXT("Modified helper writing current source is refused"), SourceCheck(Helper.Replace(TEXT("Particles.Previous.Age ="), TEXT("Particles.Age =")) + CallCopy)->GetBoolField(TEXT("translated_source_literal_verified")));
	const FString Expression = SpawnCopy.Replace(TEXT("Context.Map.Particles.Age = 9.0;"), TEXT("float First = 2.0f;\nfloat Second = 3.0;\nfloat Result = First + Second;\nContext.Map.Particles.Age = Result;"));
	Test.TestTrue(TEXT("Initial closed float expression structure recorded"), SourceCheck(Expression)->GetBoolField(TEXT("translated_source_expression_verified")));
	Test.TestEqual(TEXT("Initial Add structure preserves float bits and operand order"), SourceCheck(Expression)->GetStringField(TEXT("expression_signature")), FString(TEXT("add(n:40000000,n:40400000)")));
	for (const FString& Mutation : {FString(TEXT("First += 1.0;")), FString(TEXT("First++;")), FString(TEXT("Opaque(First);")), FString(TEXT("First = 7.0;")), FString(TEXT("float First = 7.0;"))})
		Test.TestFalse(TEXT("Initial mutated or duplicate local never proves expression structure"), SourceCheck(Expression.Replace(TEXT("float Result ="), *(Mutation + TEXT("\nfloat Result ="))))->GetBoolField(TEXT("translated_source_expression_verified")));
	Test.TestFalse(TEXT("Initial unsupported expression call not executed or certified"), SourceCheck(Expression.Replace(TEXT("First + Second"), TEXT("sin(First)")))->GetBoolField(TEXT("translated_source_expression_verified")));
	FString Expansion = TEXT("float Expanded0 = 2.0;\n");
	for (int32 At = 1; At <= 20; ++At) Expansion += FString::Printf(TEXT("float Expanded%d = Expanded%d + Expanded%d;\n"), At, At - 1, At - 1);
	Expansion += TEXT("Context.Map.Particles.Age = Expanded20;");
	const auto Expanded = SourceCheck(SpawnCopy.Replace(TEXT("Context.Map.Particles.Age = 9.0;"), *Expansion));
	Test.TestFalse(TEXT("Initial local expansion is bounded before allocating fingerprint"), Expanded->GetBoolField(TEXT("translated_source_expression_verified")));
	Test.TestTrue(TEXT("Initial expanded fingerprint never exceeds8192 characters"), Expanded->GetStringField(TEXT("expression_signature")).Len() <= 8192);
}

static FORCENOINLINE bool CheckNativeInitialSource(FAutomationTestBase& Test,
	const TSharedPtr<FJsonObject>& SpawnTranslation, UNiagaraScript* SpawnScript)
{
	const auto InitialSource = SpawnTranslation->GetObjectField(TEXT("source_literal"));
	Test.AddInfo(TEXT("Initial native literal source: ") + InitialSource->GetStringField(TEXT("limitation")));
	if (!InitialSource->GetBoolField(TEXT("translated_source_literal_verified")))
	{
		const FString& Text = SpawnScript->GetVMExecutableData().LastHlslTranslation;
		const int32 Begin = Text.Find(TEXT("void Simulate"));
		Test.AddInfo(TEXT("Diagnostic native source: ") + (Begin == INDEX_NONE ? TEXT("missing") : Text.Mid(Begin, 18000)));
	}
	if (!Test.TestTrue(TEXT("Native Spawn InitialProbe final literal resolved"), InitialSource->GetBoolField(TEXT("translated_source_literal_verified")))) return false;
	Test.TestEqual(TEXT("Native Spawn source preserved literal9"), InitialSource->GetNumberField(TEXT("value")), 9.0);
	return true;
}

static FORCENOINLINE bool CheckInitialSpawnHistorySource(FAutomationTestBase& Test, const FJsonObject& Receipt,
	const UNiagaraSystem& System, const UEdGraphPin& Writer, bool ExpectDefaultMetadata = true)
{
	int32 Verified = 0, Composed = 0;
	for (const auto& Context : Receipt.GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Read : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Read->AsObject();
			if (Row->GetStringField(TEXT("variable")) != TEXT("Particles.Initial.InitialProbe")) continue;
			const auto Source = Row->GetObjectField(TEXT("temporal_spawn_source_history"));
			if (!Source->GetBoolField(TEXT("spawn_final_literal_writer_verified")))
			{ FString Diagnostic; FJsonSerializer::Serialize(Source.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Initial spawn-history source: ") + Diagnostic); continue; }
			++Verified;
			Test.TestEqual(TEXT("Initial spawn writer keeps native pin identity"), Source->GetStringField(TEXT("writer_pin_id")), Writer.PinId.ToString());
			Test.TestEqual(TEXT("Initial source never borrows another emitter"), Source->GetStringField(TEXT("emitter_handle_id")), System.GetEmitterHandles()[0].GetId().ToString());
			Test.TestTrue(TEXT("Initial spawn writer literal is typed"), Source->GetObjectField(TEXT("writer_value"))->GetBoolField(TEXT("value_default_verified")));
			Test.TestFalse(TEXT("Spawn writer proof never certifies runtime or all sources"), Source->GetBoolField(TEXT("runtime_value_verified")) || Source->GetBoolField(TEXT("whole_source_chain_verified")));
			const auto Initial = Row->GetObjectField(TEXT("initial_source_composition"));
			if (Initial->GetBoolField(TEXT("read_source_resolved")))
			{
				++Composed;
				Test.TestTrue(TEXT("Initial source uses the native write prefix at this read"), Initial->GetBoolField(TEXT("native_read_write_prefix_verified")));
				Test.TestTrue(TEXT("A later Initial write does not invalidate the earlier dataset source"), Initial->GetNumberField(TEXT("later_write_count")) > 0);
				Test.TestEqual(TEXT("Initial composed source retains exact native Spawn writer"), Initial->GetStringField(TEXT("source_pin_id")), Writer.PinId.ToString());
				Test.TestFalse(TEXT("Initial composition is not runtime or whole-system certification"), Initial->GetBoolField(TEXT("runtime_value_verified")) || Initial->GetBoolField(TEXT("whole_source_chain_verified")));
			}
			else
			{ FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Initial composition: ") + Diagnostic); }
		}
	return CheckTypedInitialSources(Test, Receipt, true, ExpectDefaultMetadata)
		&& Test.TestTrue(TEXT("Native spawn history actually resolves Initial base writer"), Verified > 0)
		&& Test.TestTrue(TEXT("Native Initial source composition resolves an actual Update read"), Composed > 0);
}

static FORCENOINLINE bool CheckInitialCompositionRefusal(FAutomationTestBase& Test, UNiagaraSystem& System, const TCHAR* Label)
{
	const FString Name(Label);
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), System.GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(Name + TEXT(" returns a native audit"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
	int32 Observed = 0;
	for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Value->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Particles.Initial.InitialProbe")) continue;
			++Observed;
			if (!Test.TestFalse(Name + TEXT(" cannot promote Initial source"), Row->GetObjectField(TEXT("initial_source_composition"))->GetBoolField(TEXT("read_source_resolved")))) return false;
		}
	return CheckTypedInitialSources(Test, *Receipt, false) && Test.TestTrue(Name + TEXT(" actually observes Initial reads"), Observed > 0);
}

static FORCENOINLINE bool CheckInitialMissingTranslation(FAutomationTestBase& Test, UNiagaraSystem& System, bool CheckBindingInputs = true);
static FORCENOINLINE bool CheckPrimaryInputProvider(FAutomationTestBase& Test, UNiagaraSystem& System, bool Expected, FName VariableName = TEXT("Particles.InitialProbe"))
{
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), System.GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(TEXT("Primary input provider native audit"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
	int32 Observed = 0, Resolved = 0;
	for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Item : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Item->AsObject(); if (Row->GetStringField(TEXT("variable")) != VariableName.ToString()) continue;
			const TSharedPtr<FJsonObject>* Proof = nullptr; if (!Row->TryGetObjectField(TEXT("primary_attribute_source_composition"), Proof)) continue;
			++Observed; if ((*Proof)->GetBoolField(TEXT("read_source_resolved")))
			{
				++Resolved;
				Test.TestEqual(TEXT("Primary provider does not borrow later current-frame writer"), (*Proof)->GetStringField(TEXT("source_kind")), FString(TEXT("native_particle_update_input_dataset_provider")));
				if (VariableName == TEXT("Particles.InitialBinding") || VariableName == TEXT("Particles.InitialCustom"))
				{
					const FString Mode = VariableName == TEXT("Particles.InitialBinding") ? TEXT("Binding") : TEXT("Custom");
					bool ExactModeObserved = false;
					for (const auto& IgnoredItem : (*Proof)->GetArrayField(TEXT("ignored_default_dependencies")))
					{
						const auto Evidence = IgnoredItem->AsObject();
						ExactModeObserved |= Evidence->GetStringField(TEXT("default_mode")) == Mode;
						Test.TestFalse(TEXT("Primary suppressed default not used or provider-certified"), Evidence->GetBoolField(TEXT("default_dependency_used")) || Evidence->GetBoolField(TEXT("binding_target_provider_verified")));
					}
					Test.TestTrue(TEXT("Primary actual Binding/Custom metadata exercised"), ExactModeObserved);
				}
				Test.TestTrue(TEXT("Primary provider excludes later writer"), (*Proof)->GetNumberField(TEXT("later_write_count")) > 0);
				Test.TestFalse(TEXT("Primary input load does not certify origin/runtime/initialization"), (*Proof)->GetBoolField(TEXT("runtime_value_verified")) || (*Proof)->GetBoolField(TEXT("whole_source_chain_verified")) || (*Proof)->GetBoolField(TEXT("spawn_initialization_source_verified")));
			}
			else if (Expected) { FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Primary provider unresolved: ") + Diagnostic); }
		}
	return Test.TestTrue(TEXT("Primary provider actual native read observed"), Observed > 0) && Test.TestEqual(TEXT("Primary provider source expectation"), Resolved > 0, Expected);
}
static bool CheckCustomExternalSources(FAutomationTestBase& Test, const FJsonObject& Receipt, bool UserExpected)
{
	bool Valid = true;
	for (const FString Label : {FString(TEXT("Engine")), FString(TEXT("User"))})
	{
		int32 Observed = 0, Resolved = 0;
		for (const auto& Context : Receipt.GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
			for (const auto& Item : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Item->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Local.CustomExternal") + Label) continue;
				++Observed; const auto Proof = Row->GetObjectField(TEXT("source_resolution"));
				if (!Proof->GetBoolField(TEXT("read_source_resolved"))) continue;
				++Resolved; const auto& Edges = Proof->GetObjectField(TEXT("selected_dependencies"))->GetArrayField(TEXT("parameter_read_dependencies"));
				Valid &= Test.TestEqual(Label + TEXT(" Custom external exact dependency count"), Edges.Num(), 1);
				if (Edges.Num() != 1) continue;
				const auto Edge = Edges[0]->AsObject();
				Valid &= Test.TestEqual(Label + TEXT(" Custom external distinct provenance"), Edge->GetStringField(TEXT("writer_kind")), FString(TEXT("native_external_provider_dependency")));
				Valid &= Test.TestFalse(Label + TEXT(" no fake external writer"), Edge->HasField(TEXT("writer_node_id")));
				const auto Source = Edge->GetObjectField(TEXT("external_source"));
				Valid &= Test.TestFalse(Label + TEXT(" no runtime certificate"), Source->GetBoolField(TEXT("runtime_value_verified")));
				Valid &= Test.TestEqual(Label + TEXT(" correct external typed identity"), Source->GetStringField(TEXT("variable")),
					Label == TEXT("Engine") ? FString(TEXT("Engine.DeltaTime")) : FString(TEXT("User.ImportedBindingValue")));
			}
		Valid &= Test.TestTrue(Label + TEXT(" Custom external actual reads"), Observed > 0);
		Valid &= Test.TestEqual(Label + TEXT(" Custom external source expectation"), Resolved > 0, Label == TEXT("Engine") || UserExpected);
	}
	return Valid;
}

static FORCENOINLINE bool CheckBindingInputSources(FAutomationTestBase& Test, UNiagaraSystem& System, bool Expected,
	bool PriorWriter = false, bool InitialAvailable = true)
{
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), System.GetPathName()); TSharedPtr<FJsonObject> Receipt;
	const auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(System.GetEmitterHandles()[0].GetEmitterData()->GraphSource);
	const FGuid Revision = Graph->GetChangeID(); const bool Dirty = System.GetOutermost()->IsDirty();
	if (!Test.TestTrue(TEXT("Binding input dataset native system query"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
	bool Valid = true;
	Valid &= Test.TestEqual(TEXT("Binding input query preserves graph revision"), Graph->GetChangeID(), Revision);
	Valid &= Test.TestEqual(TEXT("Binding input query preserves dirty state"), System.GetOutermost()->IsDirty(), Dirty);
	if (Expected) Valid &= CheckCustomExternalSources(Test, *Receipt, true);
	for (const auto& Case : InitialTypedCases())
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		const bool PreviousTarget = Variant == 1, InitialTarget = Variant == 2;
		const bool ExpectedCase = Expected && (!InitialTarget || InitialAvailable);
		const FString Name = FString(InitialTarget ? TEXT("Local.BindingInitial.") : PreviousTarget ? TEXT("Local.BindingPrevious.") : TEXT("Local.BindingInput.")) + Case.Name; int32 Observed = 0, Resolved = 0;
		for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		{
			if (Context->AsObject()->GetStringField(TEXT("emitter_handle_id")).IsEmpty()) continue;
			for (const auto& Entry : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Entry->AsObject(); if (Row->GetStringField(TEXT("variable")) != Name) continue;
				++Observed; const auto Proof = Row->GetObjectField(TEXT("source_resolution"));
				if (!Proof->GetBoolField(TEXT("read_source_resolved")))
				{
					if (ExpectedCase) { FString Text; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)); Test.AddInfo(TEXT("Binding input unresolved: ") + Text); }
					continue;
				}
				++Resolved;
				const bool Literal = PriorWriter && Variant == 0 && FString(Case.Name) == TEXT("InitialBinding");
				Valid &= Test.TestEqual(Name + TEXT(" exact native source kind"), Proof->GetStringField(TEXT("source_kind")),
					FString(Literal ? TEXT("native_local_binding_prior_literal") : InitialTarget ? TEXT("native_local_binding_initial_input_dataset") : PreviousTarget ? TEXT("native_local_binding_previous_input_dataset") : TEXT("native_local_binding_particle_input_dataset")));
				const auto Binding = Proof->GetObjectField(TEXT("selected_binding"));
				Valid &= Test.TestEqual(Name + TEXT(" exact bound variable"), Binding->GetStringField(TEXT("resolved_binding_variable")), FString(InitialTarget ? TEXT("Particles.Initial.") : PreviousTarget ? TEXT("Particles.Previous.") : TEXT("Particles.")) + Case.Name);
				if (Literal)
				{
					Valid &= Test.TestFalse(Name + TEXT(" prior writer prevents dataset fallback"), Binding->GetBoolField(TEXT("binding_root_map_input_verified")));
					const auto LiteralProof = Binding->GetObjectField(TEXT("prior_writer_literal"));
					Valid &= Test.TestTrue(Name + TEXT(" prior writer is a verified typed literal"), LiteralProof->GetBoolField(TEXT("value_default_verified")));
					Valid &= Test.TestEqual(Name + TEXT(" literal proof identifies exact prior writer pin"), LiteralProof->GetStringField(TEXT("default_pin_id")), Binding->GetStringField(TEXT("prior_writer_pin_id")));
				}
				else
				{
					Valid &= Test.TestTrue(Name + TEXT(" native map root reached without prior target writer"), Binding->GetBoolField(TEXT("binding_root_map_input_verified")));
					const auto Storage = Proof->GetObjectField(TEXT("binding_input_dataset"));
					Valid &= Test.TestTrue(Name + TEXT(" exact current typed dataset"), Storage->GetBoolField(TEXT("compiled_storage_verified")));
					Valid &= Test.TestEqual(Name + TEXT(" actual native load source"), Storage->GetObjectField(TEXT("load_translation"))->GetStringField(TEXT("source_variable")), FString(InitialTarget ? TEXT("Particles.Initial.") : TEXT("Particles.")) + Case.Name);
					if (InitialTarget) Valid &= Test.TestTrue(Name + TEXT(" actual Spawn source and copy"), Proof->GetBoolField(TEXT("spawn_initialization_source_verified")));
				}
				Valid &= Test.TestFalse(Name + TEXT(" input provider not runtime certification"), Proof->GetBoolField(TEXT("runtime_value_verified")));
			}
		}
		Valid &= Test.TestTrue(Name + TEXT(" actual emitter read observed"), Observed > 0);
		Valid &= Test.TestEqual(Name + TEXT(" resolution expectation"), Resolved > 0, ExpectedCase);
	}
	for (int32 Variant = 0; Variant < 3; ++Variant)
	for (int32 Site = 0; Site < 3; ++Site)
	{
		const FString Label = Variant == 2 ? TEXT("Initial") : Variant == 1 ? TEXT("Previous") : TEXT("Input");
		const FString Name = Site == 0 ? TEXT("Local.Custom") + Label : TEXT("Local.CustomNested") + Label + (Site == 1 ? TEXT("First") : TEXT("Second"));
		int32 Observed = 0, Resolved = 0;
		const bool ExpectedCase = Expected && (Variant != 2 || InitialAvailable);
		for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		{
			if (Context->AsObject()->GetStringField(TEXT("emitter_handle_id")).IsEmpty()) continue;
			for (const auto& Entry : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Entry->AsObject(); if (Row->GetStringField(TEXT("variable")) != Name) continue;
				++Observed; const auto Proof = Row->GetObjectField(TEXT("source_resolution"));
				if (!Proof->GetBoolField(TEXT("read_source_resolved")))
				{
					if (ExpectedCase) { FString Text; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)); Test.AddInfo(TEXT("Custom dataset unresolved: ") + Text); }
					continue;
				}
				++Resolved; Valid &= Test.TestEqual(Name + TEXT(" exact Custom source"), Proof->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_custom_default")));
				const auto Dependencies = Proof->GetObjectField(TEXT("selected_dependencies"));
				Valid &= Test.TestTrue(Name + TEXT(" dependency structure verified"), Dependencies->GetBoolField(TEXT("custom_dependencies_verified")));
				const auto& Edges = Dependencies->GetArrayField(TEXT("parameter_read_dependencies"));
				Valid &= Test.TestEqual(Name + TEXT(" exact one dataset read"), Edges.Num(), 1);
				if (Edges.Num() != 1) continue;
				const auto Edge = Edges[0]->AsObject(); const auto Provider = Edge->GetObjectField(TEXT("dataset_source"));
				Valid &= Test.TestEqual(Name + TEXT(" dataset provenance"), Edge->GetStringField(TEXT("writer_kind")), FString(TEXT("native_input_dataset_dependency")));
				Valid &= Test.TestFalse(Name + TEXT(" no invented writer"), Edge->HasField(TEXT("writer_node_id")));
				Valid &= Test.TestTrue(Name + TEXT(" verified current provider"), Provider->GetBoolField(TEXT("read_source_resolved")));
				const auto& Arguments = Provider->GetArrayField(TEXT("parameter_map_arguments"));
				Valid &= Test.TestEqual(Name + TEXT(" exact native map argument count"), Arguments.Num(), Site == 0 ? 0 : 1);
				if (Site != 0 && Arguments.Num() == 1)
				{
					const auto Argument = Arguments[0]->AsObject();
					Valid &= Test.TestFalse(Name + TEXT(" map caller identity recorded"), Argument->GetStringField(TEXT("call_node_id")).IsEmpty());
					Valid &= Test.TestFalse(Name + TEXT(" map input pin identity recorded"), Argument->GetStringField(TEXT("caller_argument_pin_id")).IsEmpty());
				}
				Valid &= Test.TestEqual(Name + TEXT(" exact provider kind"), Provider->GetStringField(TEXT("source_kind")),
					FString(Variant == 2 ? TEXT("native_expression_initial_input_dataset") : Variant == 1 ? TEXT("native_expression_previous_input_dataset") : TEXT("native_expression_particle_input_dataset")));
				if (Variant == 2) Valid &= Test.TestTrue(Name + TEXT(" native Spawn source and copy"), Provider->GetBoolField(TEXT("spawn_initialization_source_verified")));
				Valid &= Test.TestFalse(Name + TEXT(" no runtime certificate"), Provider->GetBoolField(TEXT("runtime_value_verified")));
			}
		}
		Valid &= Test.TestTrue(Name + TEXT(" actual Custom read observed"), Observed > 0);
		Valid &= Test.TestEqual(Name + TEXT(" Custom source expectation"), Resolved > 0, ExpectedCase);
	}
	return Valid;
}

static FORCENOINLINE bool CheckInterpolatedInitialSources(FAutomationTestBase& Test, const UNiagaraSystem& Source, const UEdGraphPin& Writer)
{
	auto InspectMetadata = [&](const UNiagaraSystem& Candidate, const TCHAR* Phase) -> int32
	{
		const auto* Emitter = Candidate.GetEmitterHandles()[0].GetEmitterData();
		const auto* ScriptSource = Emitter ? Cast<UNiagaraScriptSource>(Emitter->GraphSource) : nullptr;
		const auto* Graph = ScriptSource ? ScriptSource->NodeGraph.Get() : nullptr;
		if (!Graph) { Test.AddInfo(FString(Phase) + TEXT(": graph unavailable")); return INDEX_NONE; }
		int32 Reads = 0, Metadata = 0;
		for (const UEdGraphNode* Node : Graph->Nodes) for (const UEdGraphPin* Pin : Node->Pins)
			if (Pin && Pin->Direction == EGPD_Output && Pin->PinName.ToString().StartsWith(TEXT("Particles.Initial.")))
			{
				++Reads; const auto* Variable = Graph->GetScriptVariable(Pin->PinName); Metadata += Variable ? 1 : 0;
				Test.AddInfo(FString::Printf(TEXT("%s: %s node=%s pin=%s metadata=%s"), Phase, *Pin->PinName.ToString(),
					*Node->NodeGuid.ToString(), *Pin->PinId.ToString(), Variable ? *Variable->Variable.GetType().GetName() : TEXT("missing")));
			}
		Test.AddInfo(FString::Printf(TEXT("%s: Initial reads=%d metadata=%d"), Phase, Reads, Metadata));
		return Metadata;
	};
	InspectMetadata(Source, TEXT("Interpolation source before duplicate"));
	// Copy the isolated native fixture: no production asset or already saved
	// normal-spawn fixture is changed to make the interpolation case pass.
	const FString PackageName = TEXT("/Game/VFXForge/Tests/InterpolatedInitial_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NS_InterpolatedInitialProbe");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!Test.TestFalse(TEXT("Interpolated Initial never overwrites an asset"), IFileManager::Get().FileExists(*Filename))) return false;
	auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
	TStrongObjectPtr<UNiagaraSystem> Fixture(DuplicateObject<UNiagaraSystem>(&Source, Package, TEXT("NS_InterpolatedInitialProbe")));
	if (!Test.TestNotNull(TEXT("Interpolated Initial fixture copy"), Fixture.Get()) || Fixture->GetEmitterHandles().IsEmpty()) return false;
	Test.TestEqual(TEXT("Native emitter copy has no synthetic Initial metadata"), InspectMetadata(*Fixture, TEXT("Interpolation copy before compile")), 0);
	auto* Data = Fixture->GetEmitterHandles()[0].GetInstance().GetEmitterData();
	if (!Test.TestNotNull(TEXT("Interpolated Initial emitter data"), Data)) return false;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
	Data->InterpolatedSpawnMode = ENiagaraInterpolatedSpawnMode::Interpolation;
#else
	Data->bInterpolatedSpawning = true;
#endif
	auto* Spawn = Data->SpawnScriptProps.Script.Get();
	auto* GraphSource = Cast<UNiagaraScriptSource>(Spawn->GetLatestSource());
	auto* Output = GraphSource ? GraphSource->NodeGraph->FindEquivalentOutputNode(Spawn->GetUsage(), Spawn->GetUsageId()) : nullptr;
	if (!Test.TestNotNull(TEXT("Interpolated Initial native Spawn output"), Output)) return false;
	Spawn->SetUsage(ENiagaraScriptUsage::ParticleSpawnScriptInterpolated); Output->SetUsage(ENiagaraScriptUsage::ParticleSpawnScriptInterpolated);
	static_cast<UNiagaraScriptSourceBase*>(GraphSource)->MarkNotSynchronized(TEXT("Isolated native interpolated Initial acceptance"));
	Fixture->RequestCompile(true); Fixture->WaitForCompilationComplete(false, false);
	Test.TestEqual(TEXT("Native interpolation compile does not inject Initial metadata"), InspectMetadata(*Fixture, TEXT("Interpolation copy after compile")), 0);
	if (!Test.TestFalse(TEXT("Interpolated Initial compile has completed"), Fixture->HasOutstandingCompilationRequests(true))
		|| !Test.TestTrue(TEXT("Interpolated Initial Spawn executable is current"), Spawn->AreScriptAndSourceSynchronized())
		|| !Test.TestTrue(TEXT("Interpolated Initial fixture really compiled MapSpawn body"), Spawn->GetVMExecutableData().LastHlslTranslation.Contains(TEXT("void SimulateMapSpawn(inout FSimulationContext Context)")))) return false;
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture->GetPathName()); TSharedPtr<FJsonObject> Receipt;
	const bool Dirty = Fixture->GetOutermost()->IsDirty(); const FGuid Revision = GraphSource->NodeGraph->GetChangeID();
	const bool Audited = VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt);
	if (!Audited && Receipt.IsValid())
	{ FString Diagnostic; FJsonSerializer::Serialize(Receipt.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Interpolated audit refusal: ") + Diagnostic); }
	if (!Test.TestTrue(TEXT("Interpolated Initial native system audit"), Audited)) return false;
	Test.TestEqual(TEXT("Interpolated validator preserves dirty state"), Fixture->GetOutermost()->IsDirty(), Dirty);
	Test.TestEqual(TEXT("Interpolated validator preserves graph revision"), GraphSource->NodeGraph->GetChangeID(), Revision);
	// Duplication above is separately asserted to omit all root metadata. Keep
	// that coverage: require an explicit unavailable mode and native load proof,
	// while the original fixture must still exercise actual Binding/Custom modes.
	if (!CheckInitialSpawnHistorySource(Test, *Receipt, *Fixture, Writer, false)) return false;
	if (!CheckInitialMissingTranslation(Test, *Fixture, false)) return false;
	Fixture->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
	FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
	if (!Test.TestTrue(TEXT("Save isolated interpolated Initial fixture"), UPackage::SavePackage(Package, Fixture.Get(), *Filename, Save))) return false;
	const FString Discovery = FString::Printf(TEXT("{\"asset_path\":\"%s\",\"scope\":\"native_interpolated_initial_source_not_runtime_or_complete_system\"}"), *Fixture->GetPathName());
	return Test.TestTrue(TEXT("Interpolated Initial fixture discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(FPaths::ProjectSavedDir() / TEXT("InterpolatedInitialFixture.json"))));
}

static FORCENOINLINE bool AddInitialValueMetadata(FAutomationTestBase& Test, UNiagaraGraph& Graph, UEdGraphPin& Read)
{
	auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(&Read));
	if (!Test.TestNotNull(TEXT("Initial fixture has a native default pair"), Default)) return false;
	auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph);
	Metadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Read.PinName);
	Metadata->DefaultMode = ENiagaraDefaultMode::Value;
	Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
	Default->DefaultValue = TEXT("0.0");
	return true;
}

static FORCENOINLINE bool CheckLinkedInitialDependencies(FAutomationTestBase& Test, const UNiagaraSystem& Source, FName Operation)
{
	const FString PackageName = TEXT("/Game/VFXForge/Tests/LinkedInitial_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NS_LinkedInitialProbe");
	auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
	TStrongObjectPtr<UNiagaraSystem> Fixture(DuplicateObject<UNiagaraSystem>(&Source, Package, TEXT("NS_LinkedInitialProbe")));
	if (!Test.TestNotNull(TEXT("Linked Initial fixture copy"), Fixture.Get()) || Fixture->GetEmitterHandles().IsEmpty()) return false;
	auto* Data = Fixture->GetEmitterHandles()[0].GetEmitterData();
	auto* Script = Data ? Data->SpawnScriptProps.Script.Get() : nullptr;
	auto* ScriptSource = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	if (!Test.TestNotNull(TEXT("Linked Initial Spawn graph"), ScriptSource)) return false;
	auto* Graph = ScriptSource->NodeGraph.Get(); UEdGraphPin* Writer = nullptr; int32 Matches = 0;
	const auto* SpawnOutput = Graph->FindEquivalentOutputNode(Script->GetUsage(), Script->GetUsageId());
	const auto* SpawnMap = SpawnOutput ? VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*SpawnOutput) : nullptr;
	if (!Test.TestNotNull(TEXT("Linked Initial exact Spawn output map"), SpawnMap) || !Test.TestEqual(TEXT("Linked Spawn map has one terminal writer"), SpawnMap->LinkedTo.Num(), 1)) return false;
	UEdGraphNode* Node = SpawnMap->LinkedTo[0]->GetOwningNode();
	for (UEdGraphPin* Pin : Node->Pins)
		if (Node->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapSet") && Pin && Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Particles.InitialProbe"))
		{ Writer = Pin; ++Matches; }
	if (!Test.TestEqual(TEXT("Linked Initial exact Spawn writer"), Matches, 1)) return false;
	auto* Op = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Op); Op->CreateNewGuid(); Op->OpName = Operation; Op->AllocateDefaultPins();
	const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef());
	for (UEdGraphPin* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = Type;
	Op->Pins[0]->DefaultValue = TEXT("2.0"); Op->Pins[1]->DefaultValue = TEXT("3.0"); Writer->BreakAllPinLinks(); Op->Pins[2]->MakeLinkTo(Writer);
	static_cast<UNiagaraScriptSourceBase*>(ScriptSource)->MarkNotSynchronized(TEXT("Isolated linked Initial dependency fixture"));
	Fixture->RequestCompile(true); Fixture->WaitForCompilationComplete(false, false);
	if (!Test.TestTrue(TEXT("Linked Initial native executable current"), Script->AreScriptAndSourceSynchronized())) return false;
	const bool Dirty = Package->IsDirty(); const FGuid Revision = Graph->GetChangeID();
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), Fixture->GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(TEXT("Linked Initial native audit"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
	Test.TestEqual(TEXT("Linked Initial validator preserves dirty"), Package->IsDirty(), Dirty);
	Test.TestEqual(TEXT("Linked Initial validator preserves revision"), Graph->GetChangeID(), Revision);
	int32 Observed = 0;
	for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Item : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Item->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Particles.Initial.InitialProbe")) continue;
			const auto Spawn = Row->GetObjectField(TEXT("temporal_spawn_source_history"));
			const TSharedPtr<FJsonObject>* Dependencies = nullptr;
			if (!Spawn->TryGetObjectField(TEXT("writer_expression_dependencies"), Dependencies)) continue;
			++Observed;
			Test.TestTrue(TEXT("Linked Spawn Add/Multiply dependency graph proved"), (*Dependencies)->GetBoolField(TEXT("custom_dependencies_verified")));
			Test.TestEqual(TEXT("Linked Spawn literals both recorded"), (*Dependencies)->GetArrayField(TEXT("literal_dependencies")).Num(), 2);
			Test.TestEqual(TEXT("Linked Spawn exact writer identity"), Spawn->GetStringField(TEXT("writer_pin_id")), Writer->PinId.ToString());
			Test.TestFalse(TEXT("Linked dependency is not literal source certification"), Spawn->GetBoolField(TEXT("spawn_final_literal_writer_verified")));
			const auto SourceProof = Row->GetObjectField(TEXT("initial_source_composition"));
			if (!SourceProof->GetBoolField(TEXT("read_source_resolved")))
			{
				FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Linked source mismatch: ") + Diagnostic);
				const auto& Hlsl = Script->GetVMExecutableData().LastHlslTranslation; const int32 Start = Hlsl.Find(TEXT("void Simulate"));
				Test.AddInfo(TEXT("Linked native Spawn body: ") + Hlsl.Mid(Start == INDEX_NONE ? 0 : Start, 12000));
			}
			Test.TestTrue(TEXT("Linked Initial source requires matching native expression structure"), SourceProof->GetBoolField(TEXT("read_source_resolved")));
			Test.TestTrue(TEXT("Linked Initial expression correspondence proved"), SourceProof->GetBoolField(TEXT("expression_structure_correspondence_verified")));
			Test.TestFalse(TEXT("Linked expression is not evaluated or whole-chain certified"), SourceProof->GetBoolField(TEXT("runtime_value_verified")) || SourceProof->GetBoolField(TEXT("whole_source_chain_verified")));
		}
	if (!Test.TestTrue(TEXT("Actual linked Initial read dependency receipt observed"), Observed > 0) || !CheckInitialMissingTranslation(Test, *Fixture, false)) return false;
	auto& Hlsl = const_cast<FNiagaraVMExecutableData&>(Script->GetVMExecutableData()).LastHlslTranslation;
	const FString Original = Hlsl; ON_SCOPE_EXIT { Hlsl = Original; };
	const TCHAR* From = Operation == TEXT("Numeric::Add") ? TEXT(" + ") : TEXT(" * ");
	const TCHAR* To = Operation == TEXT("Numeric::Add") ? TEXT(" * ") : TEXT(" + ");
	Hlsl = Hlsl.Replace(From, To, ESearchCase::CaseSensitive);
	if (!Test.TestTrue(TEXT("Native fixture mismatch actually changes translation operator"), Hlsl != Original)) return false;
	TSharedPtr<FJsonObject> Mismatch;
	if (!Test.TestTrue(TEXT("Linked mismatch audit remains read-only"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Mismatch))) return false;
	int32 Rejected = 0;
	for (const auto& Context : Mismatch->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Item : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Item->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Particles.Initial.InitialProbe")) continue;
			const auto Proof = Row->GetObjectField(TEXT("initial_source_composition"));
			Test.TestFalse(TEXT("Actual graph/translation operator mismatch never resolves Initial"), Proof->GetBoolField(TEXT("read_source_resolved")));
			FString Limitation; if (Proof->TryGetStringField(TEXT("limitation"), Limitation) && Limitation == TEXT("initial_graph_and_translation_expression_structure_mismatch")) ++Rejected;
		}
	if (!Test.TestTrue(TEXT("Native mismatch rejected specifically by expression correspondence"), Rejected > 0)) return false;
	Hlsl = Original;
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!Test.TestFalse(TEXT("Linked Initial acceptance fixture never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
	Fixture->ClearFlags(RF_Transient); Fixture->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
	FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
	if (!Test.TestTrue(TEXT("Save linked Initial fixture only after native translation restored"), UPackage::SavePackage(Package, Fixture.Get(), *Filename, Save))) return false;
	const FString Label = Operation == TEXT("Numeric::Add") ? TEXT("LinkedInitialAdd") : TEXT("LinkedInitialMultiply");
	const FString Discovery = FString::Printf(TEXT("{\"asset_path\":\"%s\",\"scope\":\"closed_float_expression_source_not_runtime_or_whole_system\"}"), *Fixture->GetPathName());
	return Test.TestTrue(TEXT("Linked Initial fixture discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(FPaths::ProjectSavedDir() / (Label + TEXT("Fixture.json")))));
}

struct FPreviousTypedCase
{
	FNiagaraTypeDefinition Type;
	const TCHAR* Name;
	const TCHAR* Literal;
	int32 Components;
	const TCHAR* Operation;
	ENiagaraDefaultMode Mode = ENiagaraDefaultMode::Value;
};

static FORCENOINLINE bool AddTypedInitialCases(FAutomationTestBase& Test, UNiagaraGraph& Graph,
	UEdGraphPin& Upstream, UNiagaraNode& UpdateSet, UNiagaraNode& SpawnSet)
{
	auto* Class = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
	if (!Test.TestNotNull(TEXT("Typed Initial native MapGet class"), Class)) return false;
	auto* Get = NewObject<UNiagaraNode>(&Graph, Class); Graph.AddNode(Get); Get->CreateNewGuid(); Get->AllocateDefaultPins();
	auto* Map = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Get));
	if (!Test.TestNotNull(TEXT("Typed Initial map input"), Map)) return false; Upstream.MakeLinkTo(Map);
	TArray<UEdGraphPin*> Reads, PrimaryReads; const auto Cases = InitialTypedCases();
	for (const auto& Case : Cases)
	{
		const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Case.Type);
		const FString Base = TEXT("Particles.") + FString(Case.Name), Initial = TEXT("Particles.Initial.") + FString(Case.Name);
		auto* Writer = SpawnSet.CreatePin(EGPD_Input, Type, FName(*Base)); Writer->DefaultValue = Case.Literal; Writer->PersistentGuid = FGuid::NewGuid();
		auto* Read = Get->CreatePin(EGPD_Output, Type, FName(*Initial)); Read->PinType.PinSubCategory = TEXT("ParameterPin"); Read->PersistentGuid = FGuid::NewGuid(); Reads.Add(Read);
		auto* Primary = Get->CreatePin(EGPD_Output, Type, FName(*Base)); Primary->PinType.PinSubCategory = TEXT("ParameterPin"); Primary->PersistentGuid = FGuid::NewGuid(); PrimaryReads.Add(Primary);
		auto* PrimaryResult = UpdateSet.CreatePin(EGPD_Input, Type, FName(*(Base + TEXT("PrimaryReadResult")))); Primary->MakeLinkTo(PrimaryResult);
		auto* LaterPrimary = UpdateSet.CreatePin(EGPD_Input, Type, FName(*Base)); LaterPrimary->DefaultValue = Case.Literal; LaterPrimary->PersistentGuid = FGuid::NewGuid();
		auto* Sink = UpdateSet.CreatePin(EGPD_Input, Type, FName(*(Base + TEXT("ReadResult")))); Read->MakeLinkTo(Sink);
		auto* Later = UpdateSet.CreatePin(EGPD_Input, Type, FName(*Initial)); Later->DefaultValue = Case.Type == FNiagaraTypeDefinition::GetFloatDef() ? TEXT("1.0") : Case.Type == FNiagaraTypeDefinition::GetIntDef() ? TEXT("1") : TEXT("false"); Later->PersistentGuid = FGuid::NewGuid();
	}
	Get->PostLoad();
	for (int32 At = 0; At < Cases.Num(); ++At)
	{
		auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Reads[At]));
		if (!Test.TestNotNull(TEXT("Typed Initial default pair"), Default)) return false;
		auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph); Metadata->Variable = FNiagaraVariable(Cases[At].Type, Reads[At]->PinName);
		Metadata->DefaultMode = Cases[At].Mode; Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
		Default->DefaultValue = Cases[At].Type == FNiagaraTypeDefinition::GetFloatDef() ? TEXT("0.0") : Cases[At].Components.IsEmpty() ? (Cases[At].Type == FNiagaraTypeDefinition::GetIntDef() ? TEXT("0") : TEXT("false")) : Cases[At].Literal;
		auto* PrimaryDefault = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(PrimaryReads[At]));
		if (!Test.TestNotNull(TEXT("Typed primary input native default pair"), PrimaryDefault)) return false;
		auto* PrimaryMetadata = NewObject<UNiagaraScriptVariable>(&Graph); PrimaryMetadata->Variable = FNiagaraVariable(Cases[At].Type, PrimaryReads[At]->PinName);
		PrimaryMetadata->DefaultMode = Cases[At].Mode; Graph.GetAllMetaData().Add(PrimaryMetadata->Variable, PrimaryMetadata);
		PrimaryDefault->DefaultValue = Default->DefaultValue;
		if (Cases[At].Mode == ENiagaraDefaultMode::Binding)
		{
			Metadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime"));
			PrimaryMetadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime"));
		}
		if (Cases[At].Mode == ENiagaraDefaultMode::Custom)
			for (auto* CustomDefault : {Default, PrimaryDefault})
			{
				auto* Op = NewObject<UNiagaraNodeOp>(&Graph); Graph.AddNode(Op); Op->CreateNewGuid(); Op->OpName = TEXT("Numeric::Add"); Op->AllocateDefaultPins();
				const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Cases[At].Type);
				for (auto* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = Type;
				Op->Pins[0]->DefaultValue = TEXT("2.5"); Op->Pins[1]->DefaultValue = TEXT("3.5"); Op->Pins[2]->MakeLinkTo(CustomDefault);
			}
	}
	return true;
}

static FORCENOINLINE bool AddBindingInputCases(FAutomationTestBase& Test, UNiagaraGraph& Graph, UEdGraphPin& Upstream, UNiagaraNode& Sink,
	UEdGraphPin*& ReadMap)
{
	auto* GetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
	if (!Test.TestNotNull(TEXT("Binding dataset native MapGet class"), GetClass)) return false;
	// Use the existing stage input identity. A second disconnected Map input
	// is not registered as this executable's parameter-map input by native.
	UEdGraphPin* RootPin = &Upstream; TSet<const UEdGraphNode*> Seen;
	for (int32 Step = 0; Step < 128 && !Cast<UNiagaraNodeInput>(RootPin->GetOwningNode()); ++Step)
	{
		auto* Node = Cast<UNiagaraNode>(RootPin->GetOwningNode());
		if (!Node || Node->GetGraph() != &Graph || Seen.Contains(Node)) return false;
		Seen.Add(Node);
		const auto* Input = VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Node);
		if (!Input || Input->LinkedTo.Num() != 1) return false;
		RootPin = Input->LinkedTo[0];
	}
	auto* Root = Cast<UNiagaraNodeInput>(RootPin->GetOwningNode());
	if (!Test.TestNotNull(TEXT("Binding dataset uses existing native stage root"), Root)) return false;
	auto* Get = NewObject<UNiagaraNode>(&Graph, GetClass); Graph.AddNode(Get); Get->CreateNewGuid(); Get->AllocateDefaultPins();
	ReadMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Get));
	if (!Test.TestNotNull(TEXT("Binding dataset native read map input"), ReadMap) || !Test.TestEqual(TEXT("Binding dataset root has exact single map pin"), Root->Pins.Num(), 1)) return false;
	RootPin->MakeLinkTo(ReadMap);
	TArray<UEdGraphPin*> Reads;
	for (const auto& Case : InitialTypedCases())
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		const bool PreviousTarget = Variant == 1, InitialTarget = Variant == 2;
		const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Case.Type);
		auto* Read = Get->CreatePin(EGPD_Output, Type, FName(*(FString(InitialTarget ? TEXT("Local.BindingInitial.") : PreviousTarget ? TEXT("Local.BindingPrevious.") : TEXT("Local.BindingInput.")) + Case.Name)));
		Read->PinType.PinSubCategory = TEXT("ParameterPin"); Read->PersistentGuid = FGuid::NewGuid(); Reads.Add(Read);
		auto* Result = Sink.CreatePin(EGPD_Input, Type, FName(*(FString(InitialTarget ? TEXT("Particles.BindingInitialResult.") : PreviousTarget ? TEXT("Particles.BindingPreviousResult.") : TEXT("Particles.BindingInputResult.")) + Case.Name))); Result->PersistentGuid = FGuid::NewGuid(); Read->MakeLinkTo(Result);
	}
	Get->PostLoad(); const auto Cases = InitialTypedCases();
	for (int32 At = 0; At < Reads.Num(); ++At)
	{
		const auto& Case = Cases[At / 3]; const bool PreviousTarget = (At % 3) == 1, InitialTarget = (At % 3) == 2;
		if (!Test.TestNotNull(TEXT("Binding dataset exact default pair"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(Reads[At]))) return false;
		auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph); Metadata->Variable = FNiagaraVariable(Case.Type, Reads[At]->PinName);
		Metadata->DefaultMode = ENiagaraDefaultMode::Binding; Metadata->DefaultBinding.SetName(FName(*(FString(InitialTarget ? TEXT("Particles.Initial.") : PreviousTarget ? TEXT("Particles.Previous.") : TEXT("Particles.")) + Case.Name)));
		Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
	}
	// Custom expressions read the same native root dataset through real Get
	// pins, not Binding metadata or a synthetic previous writer.
	auto* Sources = NewObject<UNiagaraNode>(&Graph, GetClass); Graph.AddNode(Sources); Sources->CreateNewGuid(); Sources->AllocateDefaultPins();
	auto* Customs = NewObject<UNiagaraNode>(&Graph, GetClass); Graph.AddNode(Customs); Customs->CreateNewGuid(); Customs->AllocateDefaultPins();
	// Native defaults use the translator's active stage, not a new generic map.
	auto* BeginDefaults = NewObject<UNiagaraNodeInput>(&Graph); Graph.AddNode(BeginDefaults); BeginDefaults->CreateNewGuid();
	BeginDefaults->Usage = ENiagaraInputNodeUsage::TranslatorConstant; BeginDefaults->Input = TRANSLATOR_PARAM_BEGIN_DEFAULTS;
	BeginDefaults->ExposureOptions.bCanAutoBind = true; BeginDefaults->ExposureOptions.bHidden = true;
	BeginDefaults->ExposureOptions.bRequired = false; BeginDefaults->ExposureOptions.bExposed = false; BeginDefaults->AllocateDefaultPins();
	if (!Test.TestEqual(TEXT("Custom native Begin Defaults map output"), BeginDefaults->Pins.Num(), 1)) return false;
	for (auto* Node : {Sources, Customs})
	{
		auto* Map = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Node));
		if (!Test.TestNotNull(TEXT("Custom dataset exact map input"), Map)) return false;
		(Node == Sources ? BeginDefaults->Pins[0] : RootPin)->MakeLinkTo(Map);
	}
	const auto FloatType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef());
	TArray<UEdGraphPin*> DataReads, CustomReads;
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		const FString Label = Variant == 2 ? TEXT("Initial") : Variant == 1 ? TEXT("Previous") : TEXT("Input");
		const FString Source = FString(Variant == 2 ? TEXT("Particles.Initial.") : Variant == 1 ? TEXT("Particles.Previous.") : TEXT("Particles.")) + TEXT("InitialBinding");
		auto* DataRead = Sources->CreatePin(EGPD_Output, FloatType, FName(*Source)); DataRead->PinType.PinSubCategory = TEXT("ParameterPin"); DataRead->PersistentGuid = FGuid::NewGuid(); DataReads.Add(DataRead);
		auto* CustomRead = Customs->CreatePin(EGPD_Output, FloatType, FName(*(TEXT("Local.Custom") + Label)));
		CustomRead->PinType.PinSubCategory = TEXT("ParameterPin"); CustomRead->PersistentGuid = FGuid::NewGuid(); CustomReads.Add(CustomRead);
		auto* Result = Sink.CreatePin(EGPD_Input, FloatType, FName(*(TEXT("Particles.CustomResult") + Label))); Result->PersistentGuid = FGuid::NewGuid(); CustomRead->MakeLinkTo(Result);
	}
	Sources->PostLoad(); Customs->PostLoad();
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(CustomReads[Variant]));
		if (!Test.TestNotNull(TEXT("Custom dataset exact default pair"), Default)) return false;
		auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph); Metadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), CustomReads[Variant]->PinName);
		Metadata->DefaultMode = ENiagaraDefaultMode::Custom; Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
		auto* Op = NewObject<UNiagaraNodeOp>(&Graph); Graph.AddNode(Op); Op->CreateNewGuid(); Op->OpName = TEXT("Numeric::Add"); Op->AllocateDefaultPins();
		if (!Test.TestEqual(TEXT("Custom dataset supported Add pins"), Op->Pins.Num(), 4)) return false;
		for (auto* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = FloatType;
		Op->Pins[1]->DefaultValue = TEXT("1.0"); DataReads[Variant]->MakeLinkTo(Op->Pins[0]); Op->Pins[2]->MakeLinkTo(Default);
	}
	for (const FString Label : {FString(TEXT("Engine")), FString(TEXT("User"))})
	{
		const FName Name(*(Label == TEXT("Engine") ? FString(TEXT("Engine.DeltaTime")) : FString(TEXT("User.ImportedBindingValue"))));
		auto* DataRead = Sources->CreatePin(EGPD_Output, FloatType, Name); DataRead->PinType.PinSubCategory = TEXT("ParameterPin"); DataRead->PersistentGuid = FGuid::NewGuid(); Sources->PostLoad();
		auto* ProviderMetadata = NewObject<UNiagaraScriptVariable>(&Graph); ProviderMetadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Name);
		ProviderMetadata->DefaultMode = ENiagaraDefaultMode::Value; Graph.GetAllMetaData().Add(ProviderMetadata->Variable, ProviderMetadata);
		auto* Local = Customs->CreatePin(EGPD_Output, FloatType, FName(*(TEXT("Local.CustomExternal") + Label)));
		Local->PinType.PinSubCategory = TEXT("ParameterPin"); Local->PersistentGuid = FGuid::NewGuid(); Customs->PostLoad();
		auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Local));
		if (!Test.TestNotNull(TEXT("External Custom exact default"), Default)) return false;
		auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph); Metadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Local->PinName);
		Metadata->DefaultMode = ENiagaraDefaultMode::Custom; Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
		auto* Add = NewObject<UNiagaraNodeOp>(&Graph); Graph.AddNode(Add); Add->CreateNewGuid(); Add->OpName = TEXT("Numeric::Add"); Add->AllocateDefaultPins();
		if (!Test.TestEqual(TEXT("External Custom Add exact pins"), Add->Pins.Num(), 4)) return false;
		for (auto* Pin : Add->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = FloatType;
		DataRead->MakeLinkTo(Add->Pins[0]); Add->Pins[1]->DefaultValue = TEXT("1.0"); Add->Pins[2]->MakeLinkTo(Default);
		auto* Result = Sink.CreatePin(EGPD_Input, FloatType, FName(*(TEXT("Particles.CustomExternalResult") + Label))); Result->PersistentGuid = FGuid::NewGuid(); Local->MakeLinkTo(Result);
	}
	// Reuse each function at two call sites. Its dataset read crosses a required
	// map argument to the caller's exact native Begin Defaults input.
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		const FString Label = Variant == 2 ? TEXT("Initial") : Variant == 1 ? TEXT("Previous") : TEXT("Input");
		auto* Function = NewObject<UNiagaraScript>(&Graph); Function->SetUsage(ENiagaraScriptUsage::Function);
		auto* FunctionSource = NewObject<UNiagaraScriptSource>(Function); Function->SetLatestSource(FunctionSource);
		auto* Body = NewObject<UNiagaraGraph>(FunctionSource); FunctionSource->NodeGraph = Body; Body->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* MapInput = NewObject<UNiagaraNodeInput>(Body); Body->AddNode(MapInput); MapInput->CreateNewGuid();
		MapInput->Usage = ENiagaraInputNodeUsage::Parameter; MapInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
		MapInput->ExposureOptions.bRequired = true; MapInput->ExposureOptions.bCanAutoBind = false; MapInput->ExposureOptions.bExposed = true; MapInput->AllocateDefaultPins();
		auto* Data = NewObject<UNiagaraNode>(Body, GetClass); Body->AddNode(Data); Data->CreateNewGuid(); Data->AllocateDefaultPins();
		auto* Map = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Data));
		if (!Test.TestNotNull(TEXT("Nested Custom dataset map"), Map) || !Test.TestEqual(TEXT("Nested Custom required map pin"), MapInput->Pins.Num(), 1)) return false;
		MapInput->Pins[0]->MakeLinkTo(Map);
		auto* DataRead = Data->CreatePin(EGPD_Output, FloatType, DataReads[Variant]->PinName); DataRead->PinType.PinSubCategory = TEXT("ParameterPin"); DataRead->PersistentGuid = FGuid::NewGuid(); Data->PostLoad();
		auto* Add = NewObject<UNiagaraNodeOp>(Body); Body->AddNode(Add); Add->CreateNewGuid(); Add->OpName = TEXT("Numeric::Add"); Add->AllocateDefaultPins();
		if (!Test.TestEqual(TEXT("Nested Custom Add exact pins"), Add->Pins.Num(), 4)) return false;
		for (auto* Pin : Add->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = FloatType;
		DataRead->MakeLinkTo(Add->Pins[0]); Add->Pins[1]->DefaultValue = TEXT("1.0");
		auto* Output = NewObject<UNiagaraNodeOutput>(Body); Body->AddNode(Output); Output->CreateNewGuid(); Output->SetUsage(ENiagaraScriptUsage::Function);
		Output->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Result"))); Output->AllocateDefaultPins(); Add->Pins[2]->MakeLinkTo(Output->Pins[0]);
		for (const FString Site : {FString(TEXT("First")), FString(TEXT("Second"))})
		{
			auto* Local = Customs->CreatePin(EGPD_Output, FloatType, FName(*(TEXT("Local.CustomNested") + Label + Site)));
			Local->PinType.PinSubCategory = TEXT("ParameterPin"); Local->PersistentGuid = FGuid::NewGuid(); Customs->PostLoad();
			auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Local));
			if (!Test.TestNotNull(TEXT("Nested Custom default pair"), Default)) return false;
			auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph); Metadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Local->PinName);
			Metadata->DefaultMode = ENiagaraDefaultMode::Custom; Graph.GetAllMetaData().Add(Metadata->Variable, Metadata);
			auto* Call = NewObject<UNiagaraNodeFunctionCall>(&Graph); Graph.AddNode(Call); Call->CreateNewGuid(); Call->FunctionScript = Function; Call->AllocateDefaultPins();
			auto* Argument = Call->FindPin(TEXT("Map"), EGPD_Input); auto* Result = Call->FindPin(TEXT("Result"), EGPD_Output);
			if (!Test.TestNotNull(TEXT("Nested Custom exact caller argument"), Argument) || !Test.TestNotNull(TEXT("Nested Custom exact caller result"), Result)) return false;
			BeginDefaults->Pins[0]->MakeLinkTo(Argument); Result->MakeLinkTo(Default);
			auto* SinkPin = Sink.CreatePin(EGPD_Input, FloatType, FName(*(TEXT("Particles.CustomNestedResult") + Label + Site))); SinkPin->PersistentGuid = FGuid::NewGuid(); Local->MakeLinkTo(SinkPin);
		}
	}
	return true;
}

static FORCENOINLINE bool CheckBindingPriorWriter(FAutomationTestBase& Test, UNiagaraSystem& System, UEdGraphPin& ReadMap)
{
	auto* Graph = Cast<UNiagaraGraph>(ReadMap.GetOwningNode()->GetGraph());
	if (!Test.TestNotNull(TEXT("Binding prior writer fixture graph"), Graph) || !Test.TestEqual(TEXT("Binding fixture exact root map link"), ReadMap.LinkedTo.Num(), 1)) return false;
	auto* RootPin = ReadMap.LinkedTo[0];
	auto* SetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
	if (!Test.TestNotNull(TEXT("Binding prior writer native MapSet class"), SetClass)) return false;
	auto* Set = NewObject<UNiagaraNode>(Graph, SetClass); Graph->AddNode(Set); Set->CreateNewGuid(); Set->AllocateDefaultPins();
	bool Restored = false;
	auto Restore = [&]() { ReadMap.BreakAllPinLinks(); RootPin->MakeLinkTo(&ReadMap); for (auto* Pin : Set->Pins) Pin->BreakAllPinLinks(); Graph->RemoveNode(Set); };
	ON_SCOPE_EXIT { if (!Restored) Restore(); };
	auto* SetIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Set)); UEdGraphPin* SetOut = nullptr;
	for (auto* Pin : Set->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) SetOut = Pin;
	if (!Test.TestNotNull(TEXT("Binding prior writer map input"), SetIn) || !Test.TestNotNull(TEXT("Binding prior writer map output"), SetOut)) return false;
	auto* Writer = Set->CreatePin(EGPD_Input, GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef()), TEXT("Particles.InitialBinding"));
	Writer->DefaultValue = TEXT("7.0"); Writer->PersistentGuid = FGuid::NewGuid();
	ReadMap.BreakAllPinLinks(); RootPin->MakeLinkTo(SetIn); SetOut->MakeLinkTo(&ReadMap);
	auto* Source = Cast<UNiagaraScriptSource>(System.GetEmitterHandles()[0].GetEmitterData()->GraphSource);
	// This fixture requires retained native HLSL evidence. A DDC hit can restore
	// the executable without this Transient field, especially after restoring
	// the original graph. Force only owned fixture compilation, never queries.
	auto Compile = [&]() { static_cast<UNiagaraScriptSourceBase*>(Source)->MarkNotSynchronized(TEXT("Isolated Binding input precedence acceptance")); System.RequestCompile(true); System.WaitForCompilationComplete(false, false); };
	Compile();
	if (!CheckBindingInputSources(Test, System, true, true)) return false;
	float WriterValue = 0;
	if (!Test.TestTrue(TEXT("Binding prior writer retains exact numeric literal"), LexTryParseString(WriterValue, *Writer->DefaultValue))
		|| !Test.TestEqual(TEXT("Binding prior writer value remains seven"), WriterValue, 7.0f)) return false;
	Writer->DefaultValue = TEXT("invalid-binding-writer");
	static_cast<UNiagaraScriptSourceBase*>(Source)->MarkNotSynchronized(TEXT("Isolated invalid Binding writer; no compile"));
	if (!CheckBindingInputSources(Test, System, false)) return false;
	Restore(); Restored = true; Compile();
	return CheckBindingInputSources(Test, System, true);
}

static TArray<FPreviousTypedCase> PreviousTypedCases()
{
	return {
		{FNiagaraTypeDefinition::GetIntDef(), TEXT("PreviousTypedInt"), TEXT("3"), 1, TEXT("Int")},
		{FNiagaraTypeDefinition::GetBoolDef(), TEXT("PreviousTypedBool"), TEXT("true"), 1, TEXT("Bool")},
		{FNiagaraTypeDefinition::GetVec2Def(), TEXT("PreviousTypedVec2"), TEXT("(X=1.0,Y=2.0)"), 2, TEXT("Float")},
		{FNiagaraTypeDefinition::GetVec3Def(), TEXT("PreviousTypedVec3"), TEXT("1.0,2.0,3.0"), 3, TEXT("Float")},
		{FNiagaraTypeDefinition::GetVec4Def(), TEXT("PreviousTypedVec4"), TEXT("1.0,2.0,3.0,4.0"), 4, TEXT("Float")},
		{FNiagaraTypeDefinition::GetColorDef(), TEXT("PreviousTypedColor"), TEXT("(R=0.1,G=0.2,B=0.3,A=0.4)"), 4, TEXT("Float")},
		{FNiagaraTypeDefinition::GetFloatDef(), TEXT("PreviousBinding"), TEXT("3.0"), 1, TEXT("Float"), ENiagaraDefaultMode::Binding},
		{FNiagaraTypeDefinition::GetFloatDef(), TEXT("PreviousCustom"), TEXT("3.0"), 1, TEXT("Float"), ENiagaraDefaultMode::Custom}
	};
}

static FORCENOINLINE bool AddTypedPreviousCases(FAutomationTestBase& Test, UNiagaraGraph& Graph, UEdGraphPin& Upstream, UNiagaraNode& Set)
{
	auto* Class = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
	if (!Test.TestNotNull(TEXT("Typed Previous native MapGet class"), Class)) return false;
	auto* Get = NewObject<UNiagaraNode>(&Graph, Class); Graph.AddNode(Get); Get->CreateNewGuid(); Get->AllocateDefaultPins();
	auto* Map = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Get));
	if (!Test.TestNotNull(TEXT("Typed Previous map input"), Map)) return false;
	Upstream.MakeLinkTo(Map);
	const auto Cases = PreviousTypedCases(); TArray<UEdGraphPin*> Reads;
	for (const auto& Case : Cases)
	{
		const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Case.Type);
		const FString Base = TEXT("Particles.") + FString(Case.Name);
		const FString Previous = TEXT("Particles.Previous.") + FString(Case.Name);
		auto* Read = Get->CreatePin(EGPD_Output, Type, FName(*Previous));
		Read->PinType.PinSubCategory = TEXT("ParameterPin"); Read->PersistentGuid = FGuid::NewGuid(); Reads.Add(Read);
		auto* Result = Set.CreatePin(EGPD_Input, Type, FName(*(Base + TEXT("ReadResult")))); Read->MakeLinkTo(Result);
		for (const FString& Name : {Base, Previous})
		{
			auto* Write = Set.CreatePin(EGPD_Input, Type, FName(*Name)); Write->DefaultValue = Case.Literal; Write->PersistentGuid = FGuid::NewGuid();
		}
	}
	Get->PostLoad();
	for (int32 Index = 0; Index < Cases.Num(); ++Index)
	{
		auto* Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Reads[Index]));
		if (!Test.TestNotNull(TEXT("Typed Previous read has exact default pair"), Default)) return false;
		auto* Metadata = NewObject<UNiagaraScriptVariable>(&Graph);
		Metadata->Variable = FNiagaraVariable(Cases[Index].Type, Reads[Index]->PinName); Metadata->DefaultMode = Cases[Index].Mode;
		Graph.GetAllMetaData().Add(Metadata->Variable, Metadata); Default->DefaultValue = Cases[Index].Literal;
		if (Cases[Index].Mode == ENiagaraDefaultMode::Binding) Metadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime"));
		if (Cases[Index].Mode == ENiagaraDefaultMode::Custom)
		{
			auto* Op = NewObject<UNiagaraNodeOp>(&Graph); Graph.AddNode(Op); Op->CreateNewGuid(); Op->OpName = TEXT("Numeric::Add"); Op->AllocateDefaultPins();
			const auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Cases[Index].Type);
			for (auto* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = Type;
			Op->Pins[0]->DefaultValue = TEXT("2.5"); Op->Pins[1]->DefaultValue = TEXT("3.5"); Op->Pins[2]->MakeLinkTo(Default);
		}
	}
	return true;
}

static FORCENOINLINE bool CheckTypedPreviousSources(FAutomationTestBase& Test, const FJsonObject& Receipt, bool Expected, bool OnlyValue = false)
{
	for (const auto& Case : PreviousTypedCases())
	{
		if (OnlyValue && Case.Mode != ENiagaraDefaultMode::Value) continue;
		const FString Previous = TEXT("Particles.Previous.") + FString(Case.Name); int32 Observed = 0, Resolved = 0;
		for (const auto& Context : Receipt.GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
			for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Value->AsObject(); if (Row->GetStringField(TEXT("variable")) != Previous) continue;
				++Observed; const auto Source = Row->GetObjectField(TEXT("previous_source_composition"));
				if (!Source->GetBoolField(TEXT("read_source_resolved")))
				{
					if (Expected) { FString Diagnostic; FJsonSerializer::Serialize(Source.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(Previous + TEXT(": ") + Diagnostic); }
					continue;
				}
				++Resolved;
				if (Case.Mode != ENiagaraDefaultMode::Value)
				{
					const auto& Ignored = Source->GetArrayField(TEXT("ignored_default_dependencies"));
					Test.TestTrue(Previous + TEXT(" ignored default evidence retained"), Ignored.Num() > 0);
					for (const auto& Item : Ignored) Test.TestFalse(Previous + TEXT(" default not used or provider-certified"), Item->AsObject()->GetBoolField(TEXT("default_dependency_used")) || Item->AsObject()->GetBoolField(TEXT("binding_target_provider_verified")));
				}
				Test.TestTrue(Previous + TEXT(" ignores later writer at this read"), Source->GetNumberField(TEXT("later_write_count")) > 0);
				Test.TestEqual(Previous + TEXT(" dataset source identity"), Source->GetStringField(TEXT("source_variable")), TEXT("Particles.") + FString(Case.Name));
				const auto& Registers = Source->GetObjectField(TEXT("native_dataset_load"))->GetArrayField(TEXT("component_registers"));
				Test.TestEqual(Previous + TEXT(" complete typed component layout"), Registers.Num(), Case.Components);
				for (const auto& Register : Registers) Test.TestEqual(Previous + TEXT(" native register operation"), Register->AsObject()->GetStringField(TEXT("operation")), FString(Case.Operation));
				Test.TestFalse(Previous + TEXT(" not runtime/Spawn/whole-chain certification"), Source->GetBoolField(TEXT("runtime_value_verified")) || Source->GetBoolField(TEXT("spawn_initialization_source_verified")) || Source->GetBoolField(TEXT("whole_source_chain_verified")));
			}
		if (!Test.TestTrue(Previous + TEXT(" actual native reads observed"), Observed > 0)
			|| !Test.TestEqual(Previous + TEXT(" provider expectation"), Resolved > 0, Expected)) return false;
	}
	return true;
}

static FORCENOINLINE bool CheckMalformedTypedPreviousDefaults(FAutomationTestBase& Test, UNiagaraSystem& System)
{
	auto* Data = System.GetEmitterHandles()[0].GetEmitterData();
	auto* Source = Cast<UNiagaraScriptSource>(Data->UpdateScriptProps.Script->GetLatestSource());
	if (!Test.TestNotNull(TEXT("Malformed Previous fixture source"), Source)) return false;
	TArray<UEdGraphPin*> Defaults; TArray<FString> Values;
	ON_SCOPE_EXIT { for (int32 Index = 0; Index < Defaults.Num(); ++Index) Defaults[Index]->DefaultValue = Values[Index]; };
	for (const auto& Case : PreviousTypedCases())
	{
		if (Case.Mode != ENiagaraDefaultMode::Value) continue;
		UEdGraphPin* Default = nullptr; int32 Matches = 0;
		const FName Name(*(TEXT("Particles.Previous.") + FString(Case.Name)));
		for (UEdGraphNode* Node : Source->NodeGraph->Nodes)
			for (auto* Pin : Node->Pins)
				if (Pin && Pin->Direction == EGPD_Output && Pin->PinName == Name)
				{ Default = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Pin)); ++Matches; }
		if (!Test.TestEqual(TEXT("Malformed Previous exact native read"), Matches, 1)
			|| !Test.TestNotNull(TEXT("Malformed Previous exact default"), Default)) return false;
		Defaults.Add(Default); Values.Add(Default->DefaultValue); Default->DefaultValue = TEXT("invalid");
	}
	auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("asset_path"), System.GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(TEXT("Malformed typed Previous returns an audit, not parser fallback"), VFXForgeNiagaraStackAudit::ValidateSystem(Request, Receipt))) return false;
	return CheckTypedPreviousSources(Test, *Receipt, false, true);
}

static FORCENOINLINE bool CheckPreviousDatasetSource(FAutomationTestBase& Test, UNiagaraSystem& System, bool Expected, const TCHAR* Label)
{
	auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("asset_path"), System.GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(FString(Label) + TEXT(" Previous native query"), VFXForgeNiagaraStackAudit::ValidateSystem(Request, Receipt))) return false;
	if (!CheckTypedPreviousSources(Test, *Receipt, Expected)) return false;
	int32 Observed = 0, Resolved = 0;
	for (const auto& Context : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Value->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Particles.Previous.TemporalProbe")) continue;
			++Observed; const auto Source = Row->GetObjectField(TEXT("previous_source_composition"));
			if (Source->GetBoolField(TEXT("read_source_resolved")))
			{
				++Resolved;
				Test.TestEqual(TEXT("Previous provider uses input dataset base, not current write"), Source->GetStringField(TEXT("source_variable")), FString(TEXT("Particles.TemporalProbe")));
				Test.TestTrue(TEXT("Later Previous write does not replace provider at read"), Source->GetNumberField(TEXT("later_write_count")) > 0);
				Test.TestFalse(TEXT("Previous provider does not certify Spawn or runtime"), Source->GetBoolField(TEXT("spawn_initialization_source_verified")) || Source->GetBoolField(TEXT("runtime_value_verified")) || Source->GetBoolField(TEXT("whole_source_chain_verified")));
			}
			else if (Expected) { FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Previous source: ") + Diagnostic); }
		}
	return Test.TestTrue(TEXT("Actual Previous reads are observed"), Observed > 0)
		&& Test.TestEqual(FString(Label) + TEXT(" Previous resolution expectation"), Resolved > 0, Expected);
}

static FORCENOINLINE bool CheckInitialMissingTranslation(FAutomationTestBase& Test, UNiagaraSystem& System, bool CheckBindingInputs)
{
	auto* Data = System.GetEmitterHandles()[0].GetEmitterData();
	FString SpawnText = Data->SpawnScriptProps.Script->GetVMExecutableData().LastHlslTranslation;
	FString UpdateText = Data->UpdateScriptProps.Script->GetVMExecutableData().LastHlslTranslation;
	ON_SCOPE_EXIT {
		Data->SpawnScriptProps.Script->GetVMExecutableData().LastHlslTranslation = SpawnText;
		Data->UpdateScriptProps.Script->GetVMExecutableData().LastHlslTranslation = UpdateText;
	};
	// Only the disposable fixture's retained text is varied; no compile, save or
	// source graph mutation. This models unavailable transient text after reopen.
	Data->SpawnScriptProps.Script->GetVMExecutableData().LastHlslTranslation.Empty();
	if (!CheckInitialCompositionRefusal(Test, System, TEXT("Missing Spawn translation"))) return false;
	if (!CheckPreviousDatasetSource(Test, System, true, TEXT("Missing Spawn translation"))) return false;
	if (CheckBindingInputs && !CheckBindingInputSources(Test, System, true, false, false)) return false;
	Data->SpawnScriptProps.Script->GetVMExecutableData().LastHlslTranslation = SpawnText;
	Data->UpdateScriptProps.Script->GetVMExecutableData().LastHlslTranslation.Empty();
	if (!CheckPrimaryInputProvider(Test, System, false)) return false;
	for (const auto& Case : InitialTypedCases()) if (!CheckPrimaryInputProvider(Test, System, false, FName(*(TEXT("Particles.") + FString(Case.Name))))) return false;
	if (CheckBindingInputs && !CheckBindingInputSources(Test, System, false)) return false;
	return CheckInitialCompositionRefusal(Test, System, TEXT("Missing Update translation"))
		&& CheckPreviousDatasetSource(Test, System, false, TEXT("Missing Update translation"));
}

static bool PersistSourceAcceptanceFixture(FAutomationTestBase& Test, UNiagaraScript* Caller, UNiagaraGraph* Graph, const FString& Label)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistSelectedSourceFixture"))) return true;
	FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
	if (!Test.TestTrue(TEXT("Source acceptance fixture marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
	Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
	if (!Test.TestTrue(TEXT("Source acceptance fixture binds exact trial"), Marker.Equals(Project, ESearchCase::IgnoreCase))) return false;
	const FString AssetName = TEXT("NScript_") + Label;
	const FString PackageName = TEXT("/Game/VFXForge/Tests/") + Label + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/") + AssetName;
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!Test.TestFalse(TEXT("Source acceptance fixture never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
	auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
	auto* Persisted = Cast<UNiagaraScript>(StaticDuplicateObject(Caller, Package, *AssetName));
	if (!Test.TestNotNull(TEXT("Source acceptance caller duplicated"), Persisted)) return false;
	auto* Embedded = Cast<UNiagaraScript>(StaticDuplicateObject(Graph->GetTypedOuter<UNiagaraScript>(), Persisted, TEXT("AcceptanceModule")));
	if (!Test.TestNotNull(TEXT("Source acceptance module embedded"), Embedded)) return false;
	Persisted->ClearFlags(RF_Transient); Persisted->SetFlags(RF_Public | RF_Standalone);
	auto* PersistedSource = Cast<UNiagaraScriptSource>(Persisted->GetLatestSource());
	if (!Test.TestNotNull(TEXT("Source acceptance persisted graph exists"), PersistedSource)) return false;
	TArray<UNiagaraNodeFunctionCall*> Calls; PersistedSource->NodeGraph->GetNodesOfClass(Calls);
	if (!Test.TestEqual(TEXT("Source acceptance caller has exactly one module"), Calls.Num(), 1)) return false;
	Calls[0]->FunctionScript = Embedded;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
	FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
	if (!Test.TestTrue(TEXT("Source acceptance fixture saved without compile"), UPackage::SavePackage(Package, Persisted, *Filename, Save))) return false;
	const FString Discovery = FString::Printf(TEXT("{\"script_path\":\"%s\",\"scope\":\"source_acceptance_not_runtime_or_complete_system\"}"), *Persisted->GetPathName());
	return Test.TestTrue(TEXT("Source acceptance discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(Project / TEXT("Saved/") + Label + TEXT("Fixture.json"))));
}

static FORCENOINLINE bool CheckStaticMapSystemSource(FAutomationTestBase& Test, UNiagaraGraph* Graph, bool Choice)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistSelectedSourceFixture"))) return true;
	FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
	if (!Test.TestTrue(TEXT("Static map system requires isolated marker"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
	Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
	if (!Test.TestTrue(TEXT("Static map system marker matches project"), Project.Equals(Marker, ESearchCase::IgnoreCase))) return false;
	const FString Label = Choice ? TEXT("StaticMapSystemTrue") : TEXT("StaticMapSystemFalse");
	const FString PackageName = TEXT("/Game/VFXForge/Tests/") + Label + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NS_BranchSource");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	if (!Test.TestFalse(TEXT("Static map system never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
	auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
	auto* System = NewObject<UNiagaraSystem>(Package, TEXT("NS_BranchSource"), RF_Public | RF_Standalone | RF_Transactional);
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	auto* Module = Cast<UNiagaraScript>(StaticDuplicateObject(Graph->GetTypedOuter<UNiagaraScript>(), System, TEXT("BranchSourceModule")));
	if (!Test.TestNotNull(TEXT("Static map module embedded in test system"), Module)) return false;
	// The inspection-only seed fixture used a namespaced scalar export. Native
	// function HLSL emits it verbatim (Out_Particles.Probe), an invalid identifier.
	// Rename ONLY the embedded clone's boundary export, keeping the map read,
	// switch, writer, GUIDs and every connection intact.
	auto* ModuleSource = Cast<UNiagaraScriptSource>(Module->GetLatestSource());
	if (!Test.TestNotNull(TEXT("Embedded module source exists"), ModuleSource)) return false;
	TArray<UNiagaraNodeOutput*> ModuleOutputs; ModuleSource->NodeGraph->GetNodesOfClass(ModuleOutputs);
	if (!Test.TestEqual(TEXT("Embedded fixture has one module output"), ModuleOutputs.Num(), 1)) return false;
	int32 Renamed = 0;
	for (auto& Export : ModuleOutputs[0]->Outputs)
		if (Export.GetName() == TEXT("Particles.Probe") && Export.GetType() == FNiagaraTypeDefinition::GetFloatDef())
		{
			UEdGraphPin* Boundary = nullptr; int32 Matches = 0;
			for (auto* Pin : ModuleOutputs[0]->Pins) if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Export.GetName()) { Boundary = Pin; ++Matches; }
			if (!Test.TestEqual(TEXT("Scalar export boundary pin unambiguous"), Matches, 1)) return false;
			Export.SetName(TEXT("ProbeValue")); Boundary->PinName = TEXT("ProbeValue"); ++Renamed;
		}
	if (!Test.TestEqual(TEXT("Only namespaced fixture scalar export renamed"), Renamed, 1)) return false;
	Module->GetLatestSource()->MarkNotSynchronized(TEXT("Isolated fixture scalar export identifier"));
	auto* SourceEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage()); UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter, true);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FNiagaraEditorUtilities::AddEmitterToSystem(*System, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, true);
		auto* Data = System->GetEmitterHandles()[Index].GetEmitterData();
		auto* Source = Cast<UNiagaraScriptSource>(Data->UpdateScriptProps.Script->GetLatestSource());
		auto* Output = Source ? Source->NodeGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid()) : nullptr;
		if (!Test.TestNotNull(TEXT("Static map emitter update exists"), Output)) return false;
		if (!Test.TestNotNull(TEXT("Same static module used independently in two emitters"), FNiagaraStackGraphUtilities::AddScriptModuleToStack(Module, *Output))) return false;
	}
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), System->GetPathName()); TSharedPtr<FJsonObject> Receipt;
	if (!Test.TestTrue(TEXT("Static map system audit returns report"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
	const auto History = Receipt->GetObjectField(TEXT("system_parameter_map_history"));
	const TArray<TSharedPtr<FJsonValue>>* Contexts = nullptr;
	if (!History->TryGetArrayField(TEXT("contexts"), Contexts))
	{
		FString Diagnostic; FJsonSerializer::Serialize(History.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(Diagnostic); return false;
	}
	TSet<FString> Emitters; int32 Verified = 0;
	for (const auto& Context : *Contexts) for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
	{
		const auto Row = Value->AsObject(); if (Row->GetStringField(TEXT("variable")) != TEXT("Local.Probe")) continue;
		const auto Resolution = Row->GetObjectField(TEXT("source_resolution"));
		if (!Resolution->GetBoolField(TEXT("read_source_resolved")))
		{
			FString Diagnostic; FJsonSerializer::Serialize(Row.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("System static map unresolved: ") + Diagnostic);
		}
		else
		{
			++Verified; Emitters.Add(Context->AsObject()->GetStringField(TEXT("emitter_handle_id")));
			Test.TestEqual(TEXT("System map branch chooses correct selected source"), Resolution->GetStringField(TEXT("source_kind")), FString(Choice ? TEXT("native_prior_literal_write") : TEXT("native_local_value_default")));
			Test.TestFalse(TEXT("System selected source never certifies runtime"), Resolution->GetBoolField(TEXT("runtime_value_verified")));
		}
	}
	Emitters.Remove(FString());
	if (!Test.TestTrue(TEXT("Native system source resolved independently in both emitters"), Verified >= 2 && Emitters.Num() == 2))
	{
		const TArray<TSharedPtr<FJsonValue>>* Evidence = nullptr;
		if (History->TryGetArrayField(TEXT("static_selector_evidence"), Evidence)) for (const auto& Value : *Evidence)
			if (!Value->AsObject()->GetBoolField(TEXT("selector_verified")))
			{
				FString Diagnostic; FJsonSerializer::Serialize(Value->AsObject().ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); Test.AddInfo(TEXT("Unresolved system selector evidence: ") + Diagnostic);
			}
		return false;
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
	FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
	for (const auto& Handle : System->GetEmitterHandles())
	{
		auto* Stage = Handle.GetEmitterData()->UpdateScriptProps.Script.Get();
		auto StageInput = MakeShared<FJsonObject>(); StageInput->SetStringField(TEXT("script_path"), Stage->GetPathName());
		TSharedPtr<FJsonObject> StageReceipt;
		if (!Test.TestTrue(TEXT("Embedded stage uses existing contextual adapter"), VFXForgeNiagaraStackAudit::Validate(StageInput, StageReceipt))) return false;
		if (!Test.TestTrue(TEXT("Legacy stage history retained"), StageReceipt->HasField(TEXT("parameter_map_history")))) return false;
		if (!Test.TestTrue(TEXT("Stage analysis preserves dirty state"), StageReceipt->GetBoolField(TEXT("package_dirty_unchanged")))) return false;
		const auto Projected = StageReceipt->GetObjectField(TEXT("system_parameter_map_history"));
		if (!Test.TestTrue(TEXT("Stage pointer belongs to exact native emitter"), Projected->GetBoolField(TEXT("native_stage_identity_verified")))) return false;
		int32 StageVerified = 0;
		for (const auto& Context : Projected->GetArrayField(TEXT("contexts")))
		{
			if (!Test.TestEqual(TEXT("Stage never imports sibling emitter reads"), Context->AsObject()->GetStringField(TEXT("emitter_handle_id")), Handle.GetId().ToString())) return false;
			for (const auto& Value : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Value->AsObject();
				Test.TestEqual(TEXT("Projected read exact usage"), Row->GetIntegerField(TEXT("stage_usage")), static_cast<int32>(Stage->GetUsage()));
				Test.TestEqual(TEXT("Projected read exact usage GUID"), Row->GetStringField(TEXT("stage_usage_id")), Stage->GetUsageId().ToString());
				if (Row->GetStringField(TEXT("variable")) != TEXT("Local.Probe")) continue;
				const auto Resolution = Row->GetObjectField(TEXT("source_resolution"));
				if (Resolution->GetBoolField(TEXT("read_source_resolved")))
				{
					++StageVerified;
					Test.TestEqual(TEXT("Stage branch source matches system result"), Resolution->GetStringField(TEXT("source_kind")), FString(Choice ? TEXT("native_prior_literal_write") : TEXT("native_local_value_default")));
					Test.TestFalse(TEXT("Stage resolution is not runtime certification"), Resolution->GetBoolField(TEXT("runtime_value_verified")));
				}
			}
		}
		if (!Test.TestTrue(TEXT("Each embedded stage actually resolves selected Local source"), StageVerified > 0)) return false;
	}
	if (!Test.TestTrue(TEXT("Static map system fixture saved without compile"), UPackage::SavePackage(Package, System, *Filename, Save))) return false;
	const FString Discovery = FString::Printf(TEXT("{\"asset_path\":\"%s\",\"scope\":\"two_emitter_static_map_source_not_runtime\"}"), *System->GetPathName());
	return Test.TestTrue(TEXT("Static map system discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(Project / TEXT("Saved/") + Label + TEXT("Fixture.json"))));
}

static FORCENOINLINE bool CheckSelectedLocalSource(FAutomationTestBase& Test, UNiagaraScript* Caller,
	UNiagaraGraph* Graph, UEdGraphPin* Read, UEdGraphPin* Default, UNiagaraScriptVariable* Metadata)
{
	const auto OriginalVariable = Metadata->Variable; const FName OriginalName = Read->PinName;
	const FString OriginalDefault = Default->DefaultValue;
	const auto OriginalMode = Metadata->DefaultMode; const auto OriginalBinding = Metadata->DefaultBinding;
	Graph->GetAllMetaData().Remove(OriginalVariable);
	Read->PinName = TEXT("Local.Probe"); Metadata->Variable.SetName(Read->PinName);
	Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
	ON_SCOPE_EXIT
	{
		Graph->GetAllMetaData().Remove(Metadata->Variable); Metadata->Variable = OriginalVariable;
		Graph->GetAllMetaData().Add(OriginalVariable, Metadata); Read->PinName = OriginalName; Default->DefaultValue = OriginalDefault;
		Metadata->DefaultMode = OriginalMode; Metadata->DefaultBinding = OriginalBinding;
	};
	auto Query = [&]() -> TSharedPtr<FJsonObject>
	{
		Caller->GetLatestSource()->MarkNotSynchronized(TEXT("Selected source acceptance fixture"));
		auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("script_path"), Caller->GetPathName());
		TSharedPtr<FJsonObject> Result;
		if (!VFXForgeNiagaraStackAudit::Validate(Input, Result)) return nullptr;
		const auto History = Result->GetObjectField(TEXT("parameter_map_history"));
		const TArray<TSharedPtr<FJsonValue>>* Reads = nullptr;
		if (!History->TryGetArrayField(TEXT("reads"), Reads))
		{
			FString Diagnostic; FJsonSerializer::Serialize(History.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic));
			Test.AddInfo(TEXT("Selected-source native traversal diagnostic: ") + Diagnostic);
			return nullptr;
		}
		for (const auto& Value : *Reads)
			if (Value->AsObject()->GetStringField(TEXT("node_id")) == Read->GetOwningNode()->NodeGuid.ToString()
				&& Value->AsObject()->GetStringField(TEXT("pin_id")) == Read->PinId.ToString())
				return Value->AsObject()->GetObjectField(TEXT("source_resolution"));
		return nullptr;
	};
	const auto Resolved = Query();
	if (!Test.TestTrue(TEXT("Selected Local Value source receipt exists"), Resolved.IsValid())) return false;
	Test.TestTrue(TEXT("Local default resolves selected typed source, not just candidate"), Resolved->GetBoolField(TEXT("read_source_resolved")));
	Test.TestFalse(TEXT("Selected local source does not certify runtime"), Resolved->GetBoolField(TEXT("runtime_value_verified")));
	Default->DefaultValue = TEXT("invalid-literal");
	const auto Invalid = Query();
	if (!Test.TestTrue(TEXT("Invalid selected source receipt exists"), Invalid.IsValid())) return false;
	Test.TestFalse(TEXT("Invalid selected Local default cannot resolve source"), Invalid->GetBoolField(TEXT("read_source_resolved")));
	Default->DefaultValue = OriginalDefault;
	Metadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
	const auto Required = Query();
	if (!Test.TestTrue(TEXT("Required Local read has source report"), Required.IsValid())) return false;
	Test.TestFalse(TEXT("Required Local read never accepts literal fallback"), Required->GetBoolField(TEXT("read_source_resolved")));
	Test.TestEqual(TEXT("Exhausted isolated Local required read proves violation"), Required->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
	Test.TestTrue(TEXT("Missing-source proof is explicit, not absent PreviousWritePin alone"), Required->GetBoolField(TEXT("source_absence_verified")));
	if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("MissingLocalSource"))) return false;
	Metadata->DefaultMode = ENiagaraDefaultMode::Value;
	{
		Graph->GetAllMetaData().Remove(Metadata->Variable);
		Read->PinName = TEXT("Engine.DeltaTime"); Metadata->Variable.SetName(Read->PinName);
		Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
		const auto External = Query();
		if (!Test.TestTrue(TEXT("External source report exists"), External.IsValid())) return false;
		Test.TestTrue(TEXT("Typed native Engine provider resolves before ordinary default"), External->GetBoolField(TEXT("read_source_resolved")));
		Metadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
		const auto RequiredExternal = Query();
		if (!Test.TestTrue(TEXT("Required external source report exists"), RequiredExternal.IsValid())) return false;
		Test.TestFalse(TEXT("Engine buffer cannot certify required-write dependency"), RequiredExternal->GetBoolField(TEXT("read_source_resolved")));
		Graph->GetAllMetaData().Remove(Metadata->Variable);
		Read->PinName = TEXT("Local.Probe"); Metadata->Variable.SetName(Read->PinName);
		Graph->GetAllMetaData().Add(Metadata->Variable, Metadata); Metadata->DefaultMode = ENiagaraDefaultMode::Value;
	}
	// A preceding MapSet must supersede the read's malformed default.
	auto* SetClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
	if (!Test.TestNotNull(TEXT("Native MapSet class exists for precedence fixture"), SetClass)) return false;
	auto* Set = NewObject<UNiagaraNode>(Graph, SetClass); Graph->AddNode(Set); Set->CreateNewGuid(); Set->AllocateDefaultPins();
	auto* MapInput = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Set));
	UEdGraphPin* MapOutput = nullptr;
	for (auto* Pin : Set->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) MapOutput = Pin;
	auto* ReadMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CastChecked<UNiagaraNode>(Read->GetOwningNode())));
	if (!MapInput || !MapOutput || !ReadMap || ReadMap->LinkedTo.Num() != 1) { Graph->RemoveNode(Set); return false; }
	auto* Upstream = ReadMap->LinkedTo[0]; ReadMap->BreakLinkTo(Upstream);
	Upstream->MakeLinkTo(MapInput); MapOutput->MakeLinkTo(ReadMap);
	auto* Writer = Set->CreatePin(EGPD_Input, Read->PinType, Read->PinName); Writer->DefaultValue = TEXT("7.0");
	ON_SCOPE_EXIT
	{
		MapOutput->BreakLinkTo(ReadMap); Upstream->BreakLinkTo(MapInput); Upstream->MakeLinkTo(ReadMap); Graph->RemoveNode(Set);
	};
	Default->DefaultValue = TEXT("invalid-literal");
	const auto Written = Query();
	if (!Test.TestTrue(TEXT("Selected upstream source receipt exists"), Written.IsValid())) return false;
	Test.TestTrue(TEXT("Upstream literal overrides invalid current default"), Written->GetBoolField(TEXT("read_source_resolved")));
	Metadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
	const auto RequiredWithWriter = Query();
	if (!Test.TestTrue(TEXT("Required read with prior writer has report"), RequiredWithWriter.IsValid())) return false;
	Test.TestTrue(TEXT("Required read accepts actual preceding writer"), RequiredWithWriter->GetBoolField(TEXT("read_source_resolved")));
	Metadata->DefaultMode = ENiagaraDefaultMode::Value;
	if (Written->GetBoolField(TEXT("read_source_resolved")))
		Test.TestEqual(TEXT("Selected source is a prior write"), Written->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
	Writer->DefaultValue = TEXT("invalid-writer"); Default->DefaultValue = TEXT("2.5");
	const auto InvalidWriter = Query();
	if (!Test.TestTrue(TEXT("Invalid writer receipt exists"), InvalidWriter.IsValid())) return false;
	Test.TestFalse(TEXT("Valid current default cannot repair invalid selected writer"), InvalidWriter->GetBoolField(TEXT("read_source_resolved")));
	// A temporal alias may be explicitly overwritten on the current map. That
	// source is distinct from an unresolved previous-frame/spawn dataset source.
	for (const TCHAR* TemporalName : { TEXT("Particles.Initial.Probe"), TEXT("Particles.Previous.Probe") })
	{
		Graph->GetAllMetaData().Remove(Metadata->Variable);
		Read->PinName = TemporalName; Writer->PinName = TemporalName; Metadata->Variable.SetName(Read->PinName);
		Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
		ON_SCOPE_EXIT
		{
			Graph->GetAllMetaData().Remove(Metadata->Variable); Read->PinName = TEXT("Local.Probe"); Writer->PinName = Read->PinName;
			Metadata->Variable.SetName(Read->PinName); Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
		};
		Writer->DefaultValue = TEXT("7.0"); Default->DefaultValue = TEXT("invalid-default");
		const auto TemporalWritten = Query();
		if (!Test.TestTrue(TEXT("Temporal explicit write has native read receipt"), TemporalWritten.IsValid())) return false;
		Test.TestTrue(TEXT("Exact preceding temporal MapSet resolves before dataset/default"), TemporalWritten->GetBoolField(TEXT("read_source_resolved")));
		Test.TestTrue(TEXT("Temporal source records current-map precedence explicitly"), TemporalWritten->GetBoolField(TEXT("temporal_current_map_write_precedence_verified")));
		Test.TestFalse(TEXT("Temporal preceding write is not a runtime certificate"), TemporalWritten->GetBoolField(TEXT("runtime_value_verified")));
		Writer->DefaultValue = TEXT("invalid-writer"); Default->DefaultValue = TEXT("2.5");
		const auto TemporalInvalid = Query();
		if (!Test.TestTrue(TEXT("Temporal malformed writer has receipt"), TemporalInvalid.IsValid())) return false;
		Test.TestFalse(TEXT("Temporal valid default cannot repair malformed selected write"), TemporalInvalid->GetBoolField(TEXT("read_source_resolved")));
		MapOutput->BreakLinkTo(ReadMap); Upstream->BreakLinkTo(MapInput); Upstream->MakeLinkTo(ReadMap);
		TStrongObjectPtr<UNiagaraNode> PreservedWriter(Set); Graph->RemoveNode(Set);
		ON_SCOPE_EXIT { Graph->AddNode(Set); Upstream->BreakLinkTo(ReadMap); Upstream->MakeLinkTo(MapInput); MapOutput->MakeLinkTo(ReadMap); };
		const auto TemporalBypass = Query();
		if (!Test.TestTrue(TEXT("Temporal bypass has receipt"), TemporalBypass.IsValid())) return false;
		Test.TestFalse(TEXT("Temporal default never proves dataset or spawn source"), TemporalBypass->GetBoolField(TEXT("read_source_resolved")));
	}
	// The native history, not Forge, must select the active map branch. Both
	// branches remain in preflight so an inactive cycle cannot evade the guard.
	{
		auto* Switch = NewObject<UNiagaraNodeStaticSwitch>(Graph); Graph->AddNode(Switch); Switch->CreateNewGuid();
		Switch->InputParameterName = TEXT("SelectedSourceBranch"); Switch->SwitchTypeData.bExposeAsPin = true;
		Switch->OutputVars.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")));
		Switch->OutputVarGuids.Add(FGuid::NewGuid()); Switch->AllocateDefaultPins();
		UEdGraphPin* Selector = nullptr; UEdGraphPin* SelectedMap = nullptr; TArray<UEdGraphPin*> Choices;
		for (auto* Pin : Switch->Pins)
		{
			if (Pin->PersistentGuid == Switch->SelectorGuid) Selector = Pin;
			else if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
			{ if (Pin->Direction == EGPD_Input) Choices.Add(Pin); else SelectedMap = Pin; }
		}
		if (!Selector || !SelectedMap || Choices.Num() != 2) { Graph->RemoveNode(Switch); return false; }
		MapOutput->BreakLinkTo(ReadMap); MapOutput->MakeLinkTo(Choices[0]); Upstream->MakeLinkTo(Choices[1]); SelectedMap->MakeLinkTo(ReadMap);
		ON_SCOPE_EXIT
		{
			SelectedMap->BreakLinkTo(ReadMap); MapOutput->BreakLinkTo(Choices[0]); Upstream->BreakLinkTo(Choices[1]);
			MapOutput->MakeLinkTo(ReadMap); Graph->RemoveNode(Switch);
		};
		Writer->DefaultValue = TEXT("7.0"); Default->DefaultValue = TEXT("2.5");
		Selector->DefaultValue = TEXT("true"); const auto TrueBranch = Query();
		if (!Test.TestTrue(TEXT("Native true static branch source exists"), TrueBranch.IsValid())) return false;
		Test.TestTrue(TEXT("Native true static branch resolves source"), TrueBranch->GetBoolField(TEXT("read_source_resolved")));
		Test.TestEqual(TEXT("Native true branch selects MapSet"), TrueBranch->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
		if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("StaticBranchTrue"))) return false;
		Selector->DefaultValue = TEXT("false"); const auto FalseBranch = Query();
		if (!Test.TestTrue(TEXT("Native false static branch source exists"), FalseBranch.IsValid())) return false;
		Test.TestTrue(TEXT("Native false static branch resolves source"), FalseBranch->GetBoolField(TEXT("read_source_resolved")));
		Test.TestEqual(TEXT("Native false branch bypasses MapSet"), FalseBranch->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_value_default")));
		if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("StaticBranchFalse"))) return false;
		{
			auto* GetClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
			if (!Test.TestNotNull(TEXT("Static map source native class exists"), GetClass)) return false;
			auto* StaticGet = NewObject<UNiagaraNode>(Graph, GetClass); Graph->AddNode(StaticGet); StaticGet->CreateNewGuid(); StaticGet->AllocateDefaultPins();
			const auto StaticType = FNiagaraTypeDefinition::GetBoolDef().ToStaticDef();
			auto StaticPinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(StaticType);
			StaticPinType.PinSubCategory = TEXT("ParameterPin");
			auto* StaticRead = StaticGet->CreatePin(EGPD_Output, StaticPinType, TEXT("Local.BranchChoice")); StaticRead->PersistentGuid = FGuid::NewGuid();
			auto* StaticDefault = StaticGet->CreatePin(EGPD_Input, StaticPinType, TEXT("BranchChoiceDefault")); StaticDefault->PersistentGuid = FGuid::NewGuid();
			auto* PairProperty = FindFProperty<FMapProperty>(GetClass, TEXT("PinOutputToPinDefaultPersistentId"));
			if (!Test.TestNotNull(TEXT("Static map native default mapping exists"), PairProperty)) { Graph->RemoveNode(StaticGet); return false; }
			FScriptMapHelper Pairs(PairProperty, PairProperty->ContainerPtrToValuePtr<void>(StaticGet)); Pairs.AddPair(&StaticRead->PersistentGuid, &StaticDefault->PersistentGuid);
			auto* StaticMetadata = NewObject<UNiagaraScriptVariable>(Graph); StaticMetadata->Variable = FNiagaraVariable(StaticType, StaticRead->PinName); StaticMetadata->DefaultMode = ENiagaraDefaultMode::Value;
			Graph->GetAllMetaData().Add(StaticMetadata->Variable, StaticMetadata);
			auto* StaticMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*StaticGet));
			Upstream->MakeLinkTo(StaticMap); StaticRead->MakeLinkTo(Selector);
			ON_SCOPE_EXIT { StaticRead->BreakLinkTo(Selector); Upstream->BreakLinkTo(StaticMap); Graph->GetAllMetaData().Remove(StaticMetadata->Variable); Graph->RemoveNode(StaticGet); };
			StaticDefault->DefaultValue = TEXT("true"); const auto MapTrue = Query();
			if (!Test.TestTrue(TEXT("Native static map true source receipt exists"), MapTrue.IsValid())) return false;
			Test.TestTrue(TEXT("Static map true resolves branch source"), MapTrue->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Static map true selects preceding writer"), MapTrue->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("StaticMapBoolTrue"))) return false;
			if (!CheckStaticMapSystemSource(Test, Graph, true)) return false;
			StaticDefault->DefaultValue = TEXT("false"); const auto MapFalse = Query();
			if (!Test.TestTrue(TEXT("Native static map false source receipt exists"), MapFalse.IsValid())) return false;
			Test.TestTrue(TEXT("Static map false resolves branch source"), MapFalse->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Static map false selects local default"), MapFalse->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_value_default")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("StaticMapBoolFalse"))) return false;
			if (!CheckStaticMapSystemSource(Test, Graph, false)) return false;
			StaticDefault->DefaultValue = TEXT("unresolved-symbol");
			{
				auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("script_path"), Caller->GetPathName()); TSharedPtr<FJsonObject> InvalidMap;
				Test.TestTrue(TEXT("Invalid static map source returns bounded report"), VFXForgeNiagaraStackAudit::Validate(Args, InvalidMap));
				const auto MapChecks = InvalidMap->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("static_selector_checks"));
				if (Test.TestEqual(TEXT("Invalid map source has selector evidence"), MapChecks.Num(), 1))
					Test.TestFalse(TEXT("Native zero fallback cannot prove malformed map source"), MapChecks[0]->AsObject()->GetBoolField(TEXT("selector_verified")));
			}
			StaticDefault->DefaultValue = TEXT("false"); StaticMetadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
			{
				auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("script_path"), Caller->GetPathName()); TSharedPtr<FJsonObject> RequiredMap;
				Test.TestTrue(TEXT("Required static map source returns bounded report"), VFXForgeNiagaraStackAudit::Validate(Args, RequiredMap));
				const auto MapChecks = RequiredMap->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("static_selector_checks"));
				if (Test.TestEqual(TEXT("Required map source has selector evidence"), MapChecks.Num(), 1))
					Test.TestFalse(TEXT("Required map read cannot borrow Value literal"), MapChecks[0]->AsObject()->GetBoolField(TEXT("selector_verified")));
			}
			StaticMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		}
		{
			auto* Logic = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Logic); Logic->CreateNewGuid();
			Logic->OpName = TEXT("Boolean::LogicOr"); Logic->AllocateDefaultPins();
			const auto StaticBool = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetBoolDef().ToStaticDef());
			TArray<UEdGraphPin*> Operands; UEdGraphPin* LogicOutput = nullptr;
			for (auto* Pin : Logic->Pins)
				if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin).IsValid())
				{ Pin->PinType = StaticBool; if (Pin->Direction == EGPD_Input) Operands.Add(Pin); else LogicOutput = Pin; }
			if (!Test.TestEqual(TEXT("Native static OR has two operands"), Operands.Num(), 2) || !Test.TestNotNull(TEXT("Native static OR output exists"), LogicOutput)) return false;
			auto* Route = NewObject<UNiagaraNodeReroute>(Graph); Graph->AddNode(Route); Route->CreateNewGuid(); Route->AllocateDefaultPins();
			Route->Pins[0]->PinType = StaticBool; Route->Pins[1]->PinType = StaticBool;
			LogicOutput->MakeLinkTo(Route->Pins[0]); Route->Pins[1]->MakeLinkTo(Selector);
			ON_SCOPE_EXIT { Route->Pins[1]->BreakLinkTo(Selector); LogicOutput->BreakLinkTo(Route->Pins[0]); Graph->RemoveNode(Route); Graph->RemoveNode(Logic); };
			Selector->DefaultValue = TEXT("invalid-ignored-default"); Operands[0]->DefaultValue = TEXT("false"); Operands[1]->DefaultValue = TEXT("true");
			const auto LinkedTrue = Query();
			if (!Test.TestTrue(TEXT("Linked static true source receipt exists"), LinkedTrue.IsValid())) return false;
			Test.TestTrue(TEXT("Linked OR resolves source through reroute"), LinkedTrue->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Native linked OR true selects prior writer"), LinkedTrue->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("LinkedStaticBoolTrue"))) return false;
			Operands[1]->DefaultValue = TEXT("false"); const auto LinkedFalse = Query();
			if (!Test.TestTrue(TEXT("Linked static false source receipt exists"), LinkedFalse.IsValid())) return false;
			Test.TestTrue(TEXT("Linked OR false resolves selected default"), LinkedFalse->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Native linked OR false bypasses writer"), LinkedFalse->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_value_default")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("LinkedStaticBoolFalse"))) return false;
			Logic->OpName = TEXT("Boolean::LogicAnd"); Operands[0]->DefaultValue = TEXT("true"); Operands[1]->DefaultValue = TEXT("true");
			const auto AndTrue = Query();
			if (!Test.TestTrue(TEXT("Linked static AND source receipt exists"), AndTrue.IsValid())) return false;
			Test.TestTrue(TEXT("Native linked AND true resolves source"), AndTrue->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Native linked AND true selects writer"), AndTrue->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("LinkedStaticAndTrue"))) return false;
			Operands[1]->DefaultValue = TEXT("false"); const auto AndFalse = Query();
			if (!Test.TestTrue(TEXT("Linked static AND false source receipt exists"), AndFalse.IsValid())) return false;
			Test.TestEqual(TEXT("Native linked AND false selects default"), AndFalse->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_value_default")));
			{
			// Removing a native op pin reallocates every pin. Use a real unary
			// node instead of retaining stale OR pin pointers across that callback.
			auto* Unary = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Unary); Unary->CreateNewGuid();
			Unary->OpName = TEXT("Boolean::LogicNot"); Unary->AllocateDefaultPins();
			UEdGraphPin* UnaryInput = nullptr; UEdGraphPin* UnaryOutput = nullptr;
			for (auto* Pin : Unary->Pins)
				if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin).IsValid())
				{ Pin->PinType = StaticBool; if (Pin->Direction == EGPD_Input) UnaryInput = Pin; else UnaryOutput = Pin; }
			if (!Test.TestNotNull(TEXT("Native NOT input exists"), UnaryInput) || !Test.TestNotNull(TEXT("Native NOT output exists"), UnaryOutput))
			{ Graph->RemoveNode(Unary); return false; }
			TStrongObjectPtr<UNiagaraNodeOp> PreservedBinary(Logic);
			LogicOutput->BreakLinkTo(Route->Pins[0]); Graph->RemoveNode(Logic);
			UnaryOutput->MakeLinkTo(Route->Pins[0]); UnaryInput->DefaultValue = TEXT("true");
			ON_SCOPE_EXIT { UnaryOutput->BreakLinkTo(Route->Pins[0]); Graph->AddNode(Logic); LogicOutput->MakeLinkTo(Route->Pins[0]); Graph->RemoveNode(Unary); };
			const auto NotFalse = Query();
			if (!Test.TestTrue(TEXT("Linked static NOT source receipt exists"), NotFalse.IsValid())) return false;
			Test.TestTrue(TEXT("Native linked NOT false resolves source"), NotFalse->GetBoolField(TEXT("read_source_resolved")));
			Test.TestEqual(TEXT("Native NOT true selects false branch"), NotFalse->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_value_default")));
			if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("LinkedStaticNotFalse"))) return false;
			UnaryInput->DefaultValue = TEXT("false"); const auto NotTrue = Query();
			if (!Test.TestTrue(TEXT("Linked static NOT true source receipt exists"), NotTrue.IsValid())) return false;
			Test.TestEqual(TEXT("Native NOT false selects true branch"), NotTrue->GetStringField(TEXT("source_kind")), FString(TEXT("native_prior_literal_write")));
			}
			Logic->OpName = TEXT("Boolean::LogicOr");
			Operands[0]->DefaultValue = TEXT("true"); Operands[1]->DefaultValue = TEXT("unresolved-symbol");
			auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("script_path"), Caller->GetPathName()); TSharedPtr<FJsonObject> Rejected;
			Test.TestTrue(TEXT("Malformed linked selector returns bounded report"), VFXForgeNiagaraStackAudit::Validate(Input, Rejected));
			const auto Checks = Rejected->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("static_selector_checks"));
			if (Test.TestEqual(TEXT("Malformed linked selector has one receipt"), Checks.Num(), 1))
			{
				Test.TestFalse(TEXT("OR true cannot hide invalid other operand via short circuit"), Checks[0]->AsObject()->GetBoolField(TEXT("selector_verified")));
				Test.TestEqual(TEXT("No parser fallback is accepted"), Checks[0]->AsObject()->GetStringField(TEXT("limitation")), FString(TEXT("linked_static_bool_literal_invalid_no_parser_fallback")));
			}
			Operands[1]->DefaultValue = TEXT("false"); Operands[0]->PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetBoolDef());
			Test.TestTrue(TEXT("Nonstatic operand returns report"), VFXForgeNiagaraStackAudit::Validate(Input, Rejected));
			Test.TestFalse(TEXT("Nonstatic bool never certifies static operation"), Rejected->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("static_selector_checks"))[0]->AsObject()->GetBoolField(TEXT("selector_verified")));
		}
		Selector->DefaultValue = TEXT("invalid"); Caller->GetLatestSource()->MarkNotSynchronized(TEXT("Unknown selector fixture"));
		auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("script_path"), Caller->GetPathName()); TSharedPtr<FJsonObject> Unknown;
		if (!Test.TestTrue(TEXT("Unknown selector produces bounded report"), VFXForgeNiagaraStackAudit::Validate(Input, Unknown))) return false;
		const auto UnknownHistory = Unknown->GetObjectField(TEXT("parameter_map_history"));
		Test.TestEqual(TEXT("Unknown selector refuses traversal before native analysis"), UnknownHistory->GetStringField(TEXT("limitation")), FString(TEXT("conditional_or_external_graph_context_unresolved")));
		const auto Checks = UnknownHistory->GetArrayField(TEXT("static_selector_checks"));
		Test.TestEqual(TEXT("Unknown selector has one contextual receipt"), Checks.Num(), 1);
		if (Checks.Num() == 1) Test.TestFalse(TEXT("Invalid selector never proves a branch"), Checks[0]->AsObject()->GetBoolField(TEXT("selector_verified")));
		// System source resolution must not inherit an unrelated selector's
		// uncertainty, but must retain an unresolved upstream sibling dependency.
		auto BranchRow = MakeShared<FJsonObject>(); BranchRow->SetBoolField(TEXT("module_path_verified"), true);
		BranchRow->SetStringField(TEXT("module_path_guids"), TEXT("/"));
		BranchRow->SetStringField(TEXT("node_id"), Read->GetOwningNode()->NodeGuid.ToString());
		BranchRow->SetStringField(TEXT("pin_id"), Read->PinId.ToString()); BranchRow->SetStringField(TEXT("variable"), TEXT("Local.Probe"));
		BranchRow->SetNumberField(TEXT("stage_usage"), static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
		int32 BranchWork = 0;
		auto BranchProof = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Graph, *BranchRow, BranchWork);
		Test.TestFalse(TEXT("Unresolved upstream selector blocks this read"), BranchProof->GetBoolField(TEXT("branch_context_verified")));
		SelectedMap->BreakLinkTo(ReadMap); MapOutput->MakeLinkTo(ReadMap);
		BranchProof = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Graph, *BranchRow, BranchWork);
		Test.TestTrue(TEXT("Disconnected unresolved selector does not block read proof"), BranchProof->GetBoolField(TEXT("branch_context_verified")));
		Test.TestEqual(TEXT("Disconnected selector is outside read dependency closure"), BranchProof->GetArrayField(TEXT("static_selector_checks")).Num(), 0);
		BranchRow->SetStringField(TEXT("pin_id"), FGuid::NewGuid().ToString());
		BranchProof = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Graph, *BranchRow, BranchWork);
		Test.TestFalse(TEXT("Read branch proof rejects stale pin identity"), BranchProof->GetBoolField(TEXT("branch_context_verified")));
		BranchRow->SetStringField(TEXT("pin_id"), Read->PinId.ToString()); BranchWork = 262144;
		BranchProof = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Graph, *BranchRow, BranchWork);
		Test.TestFalse(TEXT("Read branch proof exposes exhausted aggregate budget"), BranchProof->GetBoolField(TEXT("branch_context_verified")));
		MapOutput->BreakLinkTo(ReadMap); SelectedMap->MakeLinkTo(ReadMap);
	}
	// Resolve the actual selected Local Binding rather than its candidate pin.
	Writer->PinName = TEXT("Local.BoundSource"); Writer->DefaultValue = TEXT("7.0");
	Metadata->DefaultMode = ENiagaraDefaultMode::Binding; Metadata->DefaultBinding.SetName(Writer->PinName);
	const auto Binding = Query();
	if (!Test.TestTrue(TEXT("Selected Binding receipt exists"), Binding.IsValid())) return false;
	if (!Binding->GetBoolField(TEXT("read_source_resolved")))
	{
		FString Diagnostic; auto Json = TJsonWriterFactory<>::Create(&Diagnostic); FJsonSerializer::Serialize(Binding.ToSharedRef(), Json);
		Test.AddInfo(TEXT("Selected Binding source diagnostic: ") + Diagnostic);
	}
	Test.TestTrue(TEXT("Selected Local Binding resolves prior literal target"), Binding->GetBoolField(TEXT("read_source_resolved")));
	Writer->DefaultValue = TEXT("invalid-bound-writer"); const auto BadBinding = Query();
	if (!Test.TestTrue(TEXT("Invalid Binding receipt exists"), BadBinding.IsValid())) return false;
	Test.TestFalse(TEXT("Binding does not resolve invalid target writer"), BadBinding->GetBoolField(TEXT("read_source_resolved")));
	{
		auto* Op = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Op); Op->CreateNewGuid(); Op->OpName = TEXT("Numeric::Add"); Op->AllocateDefaultPins();
		for (auto* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = Writer->PinType;
		Op->Pins[0]->DefaultValue = TEXT("2.0"); Op->Pins[1]->DefaultValue = TEXT("3.0"); Op->Pins[2]->MakeLinkTo(Writer);
		ON_SCOPE_EXIT { Op->Pins[2]->BreakLinkTo(Writer); Graph->RemoveNode(Op); };
		const auto ExpressionBinding = Query();
		if (!Test.TestTrue(TEXT("Selected Binding expression receipt exists"), ExpressionBinding.IsValid())) return false;
		Test.TestTrue(TEXT("Selected Binding resolves prior expression, not malformed unlinked fallback"), ExpressionBinding->GetBoolField(TEXT("read_source_resolved")));
		if (ExpressionBinding->GetBoolField(TEXT("read_source_resolved")))
			Test.TestEqual(TEXT("Binding expression keeps distinct source provenance"), ExpressionBinding->GetStringField(TEXT("source_kind")), FString(TEXT("native_local_binding_prior_expression")));
		Test.TestFalse(TEXT("Binding expression never certifies runtime"), ExpressionBinding->GetBoolField(TEXT("runtime_value_verified")));
		if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("SelectedBindingExpression"))) return false;
		{
			// The selected source must compose the nested Binding receipt, not
			// merely report that its dependency adapter visited a valid writer.
			auto* BaseSet = NewObject<UNiagaraNode>(Graph, SetClass); Graph->AddNode(BaseSet); BaseSet->CreateNewGuid(); BaseSet->AllocateDefaultPins();
			auto* BaseMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BaseSet));
			UEdGraphPin* BaseMapOut = nullptr;
			for (auto* Pin : BaseSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) BaseMapOut = Pin;
			if (!Test.TestNotNull(TEXT("Selected nested Binding base map input"), BaseMapIn) || !Test.TestNotNull(TEXT("Selected nested Binding base map output"), BaseMapOut)) return false;
			auto* BaseValue = BaseSet->CreatePin(EGPD_Input, Read->PinType, TEXT("Local.NestedBindingTarget")); BaseValue->DefaultValue = TEXT("11.0");
			auto* GetClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
			if (!Test.TestNotNull(TEXT("Selected nested Binding Get class"), GetClass)) return false;
			auto* BaseGet = NewObject<UNiagaraNode>(Graph, GetClass); Graph->AddNode(BaseGet); BaseGet->CreateNewGuid(); BaseGet->AllocateDefaultPins();
			auto* BaseGetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BaseGet));
			if (!Test.TestNotNull(TEXT("Selected nested Binding Get map input"), BaseGetMap)) return false;
			auto* BaseRead = BaseGet->CreatePin(EGPD_Output, Read->PinType, TEXT("Local.NestedBindingRead")); BaseRead->PersistentGuid = FGuid::NewGuid();
			auto* BaseDefault = BaseGet->CreatePin(EGPD_Input, Read->PinType, TEXT("NestedDefault")); BaseDefault->PersistentGuid = FGuid::NewGuid(); BaseDefault->DefaultValue = TEXT("invalid-unused-binding-text");
			auto* PairProperty = FindFProperty<FMapProperty>(GetClass, TEXT("PinOutputToPinDefaultPersistentId"));
			if (!Test.TestNotNull(TEXT("Selected nested Binding native default mapping"), PairProperty)) return false;
			FScriptMapHelper Pairs(PairProperty, PairProperty->ContainerPtrToValuePtr<void>(BaseGet)); Pairs.AddPair(&BaseRead->PersistentGuid, &BaseDefault->PersistentGuid);
			auto* BaseMetadata = NewObject<UNiagaraScriptVariable>(Graph); BaseMetadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), BaseRead->PinName);
			BaseMetadata->DefaultMode = ENiagaraDefaultMode::Binding; BaseMetadata->DefaultBinding.SetName(BaseValue->PinName); Graph->GetAllMetaData().Add(BaseMetadata->Variable, BaseMetadata);
			Upstream->BreakLinkTo(MapInput); Upstream->MakeLinkTo(BaseMapIn); BaseMapOut->MakeLinkTo(MapInput); BaseMapOut->MakeLinkTo(BaseGetMap); BaseRead->MakeLinkTo(Op->Pins[0]);
			ON_SCOPE_EXIT
			{
				BaseRead->BreakAllPinLinks(); BaseMapOut->BreakAllPinLinks(); Upstream->BreakLinkTo(BaseMapIn); Upstream->MakeLinkTo(MapInput);
				Graph->GetAllMetaData().Remove(BaseMetadata->Variable); Graph->RemoveNode(BaseGet); Graph->RemoveNode(BaseSet);
			};
			auto CheckNested = [&]() -> bool
			{
				const auto Nested = Query(); if (!Test.TestTrue(TEXT("Selected nested Binding receipt exists"), Nested.IsValid())) return false;
				Test.TestTrue(TEXT("Selected expression composes nested Binding exact prior source"), Nested->GetBoolField(TEXT("read_source_resolved")));
				Test.TestFalse(TEXT("Nested Binding source never certifies runtime"), Nested->GetBoolField(TEXT("runtime_value_verified")));
				return true;
			};
			if (!CheckNested() || !PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("SelectedNestedBindingLiteral"))) return false;
			BaseValue->DefaultValue = TEXT("invalid"); const auto InvalidNested = Query();
			if (!Test.TestTrue(TEXT("Selected invalid nested Binding receipt exists"), InvalidNested.IsValid())) return false;
			Test.TestFalse(TEXT("Selected nested Binding rejects malformed target literal"), InvalidNested->GetBoolField(TEXT("read_source_resolved"))); BaseValue->DefaultValue = TEXT("11.0");
			auto* BaseOp = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(BaseOp); BaseOp->CreateNewGuid(); BaseOp->OpName = TEXT("Numeric::Mul"); BaseOp->AllocateDefaultPins();
			for (auto* Pin : BaseOp->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = Read->PinType;
			BaseOp->Pins[0]->DefaultValue = TEXT("4.0"); BaseOp->Pins[1]->DefaultValue = TEXT("5.0"); BaseOp->Pins[2]->MakeLinkTo(BaseValue);
			ON_SCOPE_EXIT { BaseOp->Pins[2]->BreakAllPinLinks(); Graph->RemoveNode(BaseOp); };
			if (!CheckNested() || !PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("SelectedNestedBindingExpression"))) return false;
			BaseOp->Pins[1]->DefaultValue = TEXT("nan"); const auto InvalidLeaf = Query();
			if (!Test.TestTrue(TEXT("Selected nested Binding expression invalid leaf receipt exists"), InvalidLeaf.IsValid())) return false;
			Test.TestFalse(TEXT("Selected nested Binding expression rejects nonfinite leaf"), InvalidLeaf->GetBoolField(TEXT("read_source_resolved"))); BaseOp->Pins[1]->DefaultValue = TEXT("5.0");
			BaseMapOut->BreakLinkTo(BaseGetMap); Upstream->MakeLinkTo(BaseGetMap); const auto WrongBranch = Query();
			if (!Test.TestTrue(TEXT("Selected nested Binding sibling-map receipt exists"), WrongBranch.IsValid())) return false;
			Test.TestFalse(TEXT("Selected nested Binding cannot borrow sibling-map writer"), WrongBranch->GetBoolField(TEXT("read_source_resolved")));
			Upstream->BreakLinkTo(BaseGetMap); BaseMapOut->MakeLinkTo(BaseGetMap);
			Metadata->DefaultMode = ENiagaraDefaultMode::Custom; Op->Pins[2]->BreakLinkTo(Writer); Op->Pins[2]->MakeLinkTo(Default);
			ON_SCOPE_EXIT { Op->Pins[2]->BreakLinkTo(Default); Op->Pins[2]->MakeLinkTo(Writer); Metadata->DefaultMode = ENiagaraDefaultMode::Binding; };
			if (!CheckNested() || !PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("SelectedCustomNestedBinding"))) return false;
		}
		Op->Pins[0]->DefaultValue = TEXT("invalid"); const auto InvalidExpression = Query();
		if (!Test.TestTrue(TEXT("Malformed Binding expression returns receipt"), InvalidExpression.IsValid())) return false;
		Test.TestFalse(TEXT("Binding expression cannot hide malformed operand"), InvalidExpression->GetBoolField(TEXT("read_source_resolved")));
		Op->Pins[0]->DefaultValue = TEXT("2.0"); Op->OpName = TEXT("Numeric::Div"); const auto UnsupportedExpression = Query();
		if (!Test.TestTrue(TEXT("Unsupported Binding expression returns receipt"), UnsupportedExpression.IsValid())) return false;
		Test.TestFalse(TEXT("Binding expression cannot promote unsupported operation"), UnsupportedExpression->GetBoolField(TEXT("read_source_resolved")));
	}
	Metadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime")); const auto EngineBinding = Query();
	if (!Test.TestTrue(TEXT("Selected external Binding receipt exists"), EngineBinding.IsValid())) return false;
	Test.TestTrue(TEXT("Selected Local Binding resolves native Engine provider"), EngineBinding->GetBoolField(TEXT("read_source_resolved")));
	Metadata->DefaultBinding.SetName(TEXT("Engine.NotARealProvider")); const auto MissingEngine = Query();
	if (!Test.TestTrue(TEXT("Unknown external Binding receipt exists"), MissingEngine.IsValid())) return false;
	Test.TestFalse(TEXT("Engine prefix alone cannot resolve Binding source"), MissingEngine->GetBoolField(TEXT("read_source_resolved")));
	Metadata->DefaultMode = ENiagaraDefaultMode::Custom;
	Writer->DefaultValue = TEXT("7.0");
	auto* Expression = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Expression); Expression->CreateNewGuid();
	Expression->OpName = TEXT("Numeric::Add"); Expression->AllocateDefaultPins();
	Expression->Pins[0]->PinType = Read->PinType; Expression->Pins[1]->PinType = Read->PinType; Expression->Pins[2]->PinType = Read->PinType;
	Expression->Pins[0]->DefaultValue = TEXT("2.0"); Expression->Pins[1]->DefaultValue = TEXT("3.0"); Expression->Pins[2]->MakeLinkTo(Default);
	ON_SCOPE_EXIT { Expression->Pins[2]->BreakLinkTo(Default); Graph->RemoveNode(Expression); };
	const auto Custom = Query();
	if (!Test.TestTrue(TEXT("Selected Custom receipt exists"), Custom.IsValid())) return false;
	Test.TestTrue(TEXT("Selected Local Custom resolves all literal expression dependencies"), Custom->GetBoolField(TEXT("read_source_resolved")));
	if (!PersistSourceAcceptanceFixture(Test, Caller, Graph, TEXT("SelectedSource"))) return false;
	Expression->Pins[0]->DefaultValue = TEXT("invalid"); const auto BadCustom = Query();
	if (!Test.TestTrue(TEXT("Invalid Custom receipt exists"), BadCustom.IsValid())) return false;
	Test.TestFalse(TEXT("Custom source cannot hide invalid dependency literal"), BadCustom->GetBoolField(TEXT("read_source_resolved")));
	return true;
}

static FORCENOINLINE bool CheckCompilerStaticSelectors(FAutomationTestBase& Test)
{
		// Native compiler providers are context values, not cached node values.
		auto* System = NewObject<UNiagaraSystem>(GetTransientPackage());
		auto* EmitterObject = NewObject<UNiagaraEmitter>(GetTransientPackage());
		UNiagaraEmitterFactoryNew::InitializeEmitter(EmitterObject, true);
		auto* Emitter = EmitterObject->GetLatestEmitterData();
		if (!Test.TestNotNull(TEXT("Compiler constant fixture has emitter version"), Emitter)) return false;
		{
			auto* Root = NewObject<UNiagaraGraph>(GetTransientPackage());
			auto* Call = NewObject<UNiagaraNodeFunctionCall>(Root); Root->AddNode(Call); Call->CreateNewGuid();
			auto* Value = Call->CreatePin(EGPD_Output, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetFloatDef().GetScriptStruct(), TEXT("Result"));
			auto MakeOutput = [&](ENiagaraScriptUsage Usage)
			{
				auto* Output = NewObject<UNiagaraNodeOutput>(Root); Root->AddNode(Output); Output->CreateNewGuid(); Output->SetUsage(Usage);
				Output->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Result"))); Output->AllocateDefaultPins();
				return Output;
			};
			auto* Update = MakeOutput(ENiagaraScriptUsage::ParticleUpdateScript); Value->MakeLinkTo(Update->Pins[0]); int32 Work = 0;
			Test.TestEqual(TEXT("Root function usage follows linked update output, not emitter-spawn history"),
				VFXForgeNiagaraStackAudit::ResolveRootUsageForTest(Root, Call, Work), static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
			auto* Spawn = MakeOutput(ENiagaraScriptUsage::EmitterSpawnScript); Value->MakeLinkTo(Spawn->Pins[0]);
			Test.TestEqual(TEXT("Shared root function across usages is ambiguous, not last-entry wins"), VFXForgeNiagaraStackAudit::ResolveRootUsageForTest(Root, Call, Work), INDEX_NONE);
			Value->BreakLinkTo(Spawn->Pins[0]); Value->BreakLinkTo(Update->Pins[0]);
			Test.TestEqual(TEXT("Disconnected function cannot borrow history usage"), VFXForgeNiagaraStackAudit::ResolveRootUsageForTest(Root, Call, Work), INDEX_NONE);
			Value->MakeLinkTo(Update->Pins[0]); Work = 262144;
			Test.TestEqual(TEXT("Usage traversal retains aggregate budget"), VFXForgeNiagaraStackAudit::ResolveRootUsageForTest(Root, Call, Work), INDEX_NONE);
		}
		auto Check = [&](FName Name, ENiagaraStaticSwitchType Kind, UEnum* EnumType, const FVersionedNiagaraEmitterData* Context,
			ENiagaraScriptUsage Usage = ENiagaraScriptUsage::ParticleUpdateScript)
		{
			auto* Graph = NewObject<UNiagaraGraph>(GetTransientPackage());
			auto* Switch = NewObject<UNiagaraNodeStaticSwitch>(Graph); Graph->AddNode(Switch); Switch->CreateNewGuid();
			Switch->SwitchTypeData.SwitchConstant = Name; Switch->SwitchTypeData.SwitchType = Kind; Switch->SwitchTypeData.Enum = EnumType;
			Switch->OutputVars.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")));
			Switch->OutputVarGuids.Add(FGuid::NewGuid()); Switch->AllocateDefaultPins();
			return VFXForgeNiagaraStackAudit::InspectCompilerStaticSelectorForTest(Switch, System, Context, Usage);
		};
		for (const FName Name : {FName(TEXT("Emitter.Localspace")), FName(TEXT("Emitter.Determinism")), FName(TEXT("Emitter.InterpolatedSpawn"))})
		{
			const auto SystemReceipt = Check(Name, ENiagaraStaticSwitchType::Bool, nullptr, nullptr);
			Test.TestTrue(TEXT("Native system bool provider resolves ") + Name.ToString(), SystemReceipt->GetBoolField(TEXT("selector_verified")));
			if (SystemReceipt->GetBoolField(TEXT("selector_verified")))
				Test.TestEqual(TEXT("Native system bool default ") + Name.ToString(), static_cast<int32>(SystemReceipt->GetNumberField(TEXT("native_context_value"))), Name == TEXT("Emitter.Determinism") ? 1 : 0);
			const auto EmitterReceipt = Check(Name, ENiagaraStaticSwitchType::Bool, nullptr, Emitter);
			Test.TestTrue(TEXT("Native emitter bool provider resolves ") + Name.ToString(), EmitterReceipt->GetBoolField(TEXT("selector_verified")));
		}
		Emitter->bLocalSpace = true; Emitter->bDeterminism = true;
		for (const FName Name : {FName(TEXT("Emitter.Localspace")), FName(TEXT("Emitter.Determinism"))})
		{
			const auto Receipt = Check(Name, ENiagaraStaticSwitchType::Bool, nullptr, Emitter);
			if (Receipt->GetBoolField(TEXT("selector_verified"))) Test.TestEqual(TEXT("Changed emitter provider uses current context"), static_cast<int32>(Receipt->GetNumberField(TEXT("native_context_value"))), 1);
		}
		for (const auto Usage : {ENiagaraScriptUsage::SystemSpawnScript, ENiagaraScriptUsage::EmitterSpawnScript,
			ENiagaraScriptUsage::ParticleSpawnScript, ENiagaraScriptUsage::ParticleSpawnScriptInterpolated,
			ENiagaraScriptUsage::ParticleUpdateScript, ENiagaraScriptUsage::ParticleEventScript})
		{
			const auto UsageReceipt = Check(TEXT("Script.Usage"), ENiagaraStaticSwitchType::Enum, FNiagaraTypeDefinition::GetScriptUsageEnum(), Emitter, Usage);
			Test.TestTrue(TEXT("Native usage enum selector resolves"), UsageReceipt->GetBoolField(TEXT("selector_verified")));
			if (UsageReceipt->GetBoolField(TEXT("selector_verified"))) Test.TestEqual(TEXT("Usage is native conversion, not raw usage ordinal"),
				static_cast<int32>(UsageReceipt->GetNumberField(TEXT("native_context_value"))), static_cast<int32>(FNiagaraUtilities::ConvertScriptUsageToStaticSwitchUsage(Usage)));
			Test.TestTrue(TEXT("Native context enum selector resolves"), Check(TEXT("Script.Context"), ENiagaraStaticSwitchType::Enum,
				FNiagaraTypeDefinition::GetScriptContextEnum(), Emitter, Usage)->GetBoolField(TEXT("selector_verified")));
		}
		Emitter->SimTarget = ENiagaraSimTarget::GPUComputeSim;
		const auto GPU = Check(TEXT("Emitter.SimulationTarget"), ENiagaraStaticSwitchType::Enum, FNiagaraTypeDefinition::GetSimulationTargetEnum(), Emitter);
		Test.TestTrue(TEXT("Compiler simulation target uses versioned emitter"), GPU->GetBoolField(TEXT("selector_verified")));
		if (GPU->GetBoolField(TEXT("selector_verified"))) Test.TestEqual(TEXT("GPU constant does not borrow system CPU default"), static_cast<int32>(GPU->GetNumberField(TEXT("native_context_value"))), static_cast<int32>(ENiagaraSimTarget::GPUComputeSim));
		Test.TestFalse(TEXT("Missing native constant cannot resolve from a name"), Check(TEXT("Emitter.NoSuchConstant"), ENiagaraStaticSwitchType::Bool, nullptr, Emitter)->GetBoolField(TEXT("selector_verified")));
		Test.TestFalse(TEXT("Wrong compiler selector type is refused"), Check(TEXT("Script.Usage"), ENiagaraStaticSwitchType::Bool, nullptr, Emitter)->GetBoolField(TEXT("selector_verified")));
		Test.TestFalse(TEXT("Standalone usage cannot borrow concrete native context"), Check(TEXT("Emitter.Localspace"), ENiagaraStaticSwitchType::Bool, nullptr, Emitter, ENiagaraScriptUsage::Function)->GetBoolField(TEXT("selector_verified")));
		Test.TestFalse(TEXT("Debug state requires separate per-call evidence"), Check(TEXT("Function.DebugState"), ENiagaraStaticSwitchType::Enum, FNiagaraTypeDefinition::GetFunctionDebugStateEnum(), Emitter)->GetBoolField(TEXT("selector_verified")));

	return true;
}

static FORCENOINLINE bool CheckCallerStaticSelectors(FAutomationTestBase& Test)
{
	const auto Float = FNiagaraTypeDefinition::GetFloatDef();
	auto* Root = NewObject<UNiagaraGraph>(GetTransientPackage()); Root->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Function = NewObject<UNiagaraScript>(GetTransientPackage()); Function->SetUsage(ENiagaraScriptUsage::Function);
	auto* Source = NewObject<UNiagaraScriptSource>(Function); Function->SetLatestSource(Source);
	auto* Body = NewObject<UNiagaraGraph>(Source); Source->NodeGraph = Body; Body->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Switch = NewObject<UNiagaraNodeStaticSwitch>(Body); Body->AddNode(Switch); Switch->CreateNewGuid();
	Switch->InputParameterName = TEXT("SelectValue"); Switch->SwitchTypeData.SwitchType = ENiagaraStaticSwitchType::Bool;
	Switch->OutputVars.Add(FNiagaraVariable(Float, TEXT("Result"))); Switch->OutputVarGuids.Add(FGuid::NewGuid()); Switch->AllocateDefaultPins();
	auto* Output = NewObject<UNiagaraNodeOutput>(Body); Body->AddNode(Output); Output->CreateNewGuid(); Output->SetUsage(ENiagaraScriptUsage::Function);
	Output->Outputs.Add(FNiagaraVariable(Float, TEXT("Result"))); Output->AllocateDefaultPins();
	for (auto* Pin : Switch->Pins) if (Pin->Direction == EGPD_Output) Pin->MakeLinkTo(Output->Pins[0]);
	auto MakeCall = [&]()
	{
		auto* Call = NewObject<UNiagaraNodeFunctionCall>(Root); Root->AddNode(Call); Call->CreateNewGuid(); Call->FunctionScript = Function; Call->AllocateDefaultPins(); return Call;
	};
	auto* First = MakeCall(); auto* Second = MakeCall();
	auto* FirstPin = First->FindPin(TEXT("SelectValue"), EGPD_Input); auto* SecondPin = Second->FindPin(TEXT("SelectValue"), EGPD_Input);
	if (!Test.TestNotNull(TEXT("Native first caller exposes static input"), FirstPin) || !Test.TestNotNull(TEXT("Native second caller exposes static input"), SecondPin)) return false;
	FirstPin->DefaultValue = TEXT("true"); SecondPin->DefaultValue = TEXT("false");
	auto Query = [&](const UNiagaraNodeFunctionCall* Call) { return VFXForgeNiagaraStackAudit::InspectCallerStaticSelectorForTest(Switch, {Call}); };
	const auto A = Query(First), B = Query(Second);
	Test.TestTrue(TEXT("First native static caller resolves"), A->GetBoolField(TEXT("selector_verified")));
	Test.TestTrue(TEXT("Reused function resolves second caller separately"), B->GetBoolField(TEXT("selector_verified")));
	if (A->GetBoolField(TEXT("selector_verified")) && B->GetBoolField(TEXT("selector_verified")))
	{
		Test.TestEqual(TEXT("First caller true value"), static_cast<int32>(A->GetNumberField(TEXT("native_context_value"))), 1);
		Test.TestEqual(TEXT("Second caller false does not borrow first"), static_cast<int32>(B->GetNumberField(TEXT("native_context_value"))), 0);
	}
	auto* RootOutput = NewObject<UNiagaraNodeOutput>(Root); Root->AddNode(RootOutput); RootOutput->CreateNewGuid(); RootOutput->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
	RootOutput->Outputs = {FNiagaraVariable(Float, TEXT("First")), FNiagaraVariable(Float, TEXT("Second"))}; RootOutput->AllocateDefaultPins();
	for (auto* Pin : First->Pins) if (Pin->Direction == EGPD_Output) Pin->MakeLinkTo(RootOutput->Pins[0]);
	for (auto* Pin : Second->Pins) if (Pin->Direction == EGPD_Output) Pin->MakeLinkTo(RootOutput->Pins[1]);
	auto Row = MakeShared<FJsonObject>(); Row->SetBoolField(TEXT("module_path_verified"), true); Row->SetStringField(TEXT("module_path_guids"), TEXT("/"));
	Row->SetStringField(TEXT("node_id"), RootOutput->NodeGuid.ToString()); Row->SetStringField(TEXT("pin_id"), RootOutput->Pins[0]->PinId.ToString());
	Row->SetStringField(TEXT("variable"), TEXT("Local.Probe")); Row->SetNumberField(TEXT("stage_usage"), static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript));
	auto Branch = [&]() { int32 Work = 0; return VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *Row, Work); };
	const auto Both = Branch(); Test.TestTrue(TEXT("Branch traversal supports both caller contexts"), Both->GetBoolField(TEXT("branch_context_verified")));
	if (Both->HasField(TEXT("static_selector_checks"))) Test.TestEqual(TEXT("Done cache retains two occurrences of reused switch"), Both->GetArrayField(TEXT("static_selector_checks")).Num(), 2);
	TArray<TSharedPtr<FJsonValue>> SharedEvidence; TMap<FString, int32> SharedIndex;
	const auto Compact = VFXForgeNiagaraStackAudit::CompactBranchEvidenceForTest(Both, SharedEvidence, SharedIndex);
	const auto Again = VFXForgeNiagaraStackAudit::CompactBranchEvidenceForTest(Both, SharedEvidence, SharedIndex);
	Test.TestEqual(TEXT("Shared selector evidence stores each distinct caller once"), SharedEvidence.Num(), 2);
	Test.TestEqual(TEXT("Per-read selector reference count preserved"), Compact->GetArrayField(TEXT("static_selector_checks")).Num(), 2);
	Test.TestEqual(TEXT("Compacting evidence preserves branch verdict"), Compact->GetBoolField(TEXT("branch_context_verified")), Both->GetBoolField(TEXT("branch_context_verified")));
	if (SharedEvidence.Num() == 2)
	{
		Test.TestEqual(TEXT("Caller pin provenance retained in shared receipt"), SharedEvidence[0]->AsObject()->GetArrayField(TEXT("caller_literal_sources")).Num(), 1);
		Test.TestEqual(TEXT("Reference resolves to exact contextual receipt"), Compact->GetArrayField(TEXT("static_selector_checks"))[0]->AsObject()->GetStringField(TEXT("evidence_id")), SharedEvidence[0]->AsObject()->GetStringField(TEXT("evidence_id")));
		Test.TestEqual(TEXT("Repeated proof references the same receipt"), Compact->GetArrayField(TEXT("static_selector_checks"))[0]->AsObject()->GetStringField(TEXT("evidence_id")), Again->GetArrayField(TEXT("static_selector_checks"))[0]->AsObject()->GetStringField(TEXT("evidence_id")));
	}
	TMap<FString, TSharedPtr<FJsonObject>> ProofCache; int32 CachedWork = 0;
	VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *Row, CachedWork, &ProofCache); const int32 FirstWork = CachedWork;
	Row->SetStringField(TEXT("pin_id"), RootOutput->Pins[1]->PinId.ToString());
	Test.TestTrue(TEXT("Sibling output reuses node closure after identity check"), VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *Row, CachedWork, &ProofCache)->GetBoolField(TEXT("branch_context_verified")));
	Test.TestEqual(TEXT("Shared node proof does not spend traversal budget twice"), CachedWork, FirstWork);
	Row->SetStringField(TEXT("pin_id"), FGuid::NewGuid().ToString());
	Test.TestFalse(TEXT("Stale output GUID cannot borrow cached node proof"), VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *Row, CachedWork, &ProofCache)->GetBoolField(TEXT("branch_context_verified")));
	Row->SetStringField(TEXT("pin_id"), RootOutput->Pins[0]->PinId.ToString());
	SecondPin->DefaultValue = TEXT("invalid"); Test.TestFalse(TEXT("Second caller cannot reuse Done proof of first"), Branch()->GetBoolField(TEXT("branch_context_verified")));
	SecondPin->DefaultValue = TEXT("false");
	FirstPin->DefaultValue = TEXT("TRUE"); Test.TestFalse(TEXT("Malformed bool is not native parser fallback proof"), Query(First)->GetBoolField(TEXT("selector_verified"))); FirstPin->DefaultValue = TEXT("true");
	FirstPin->bOrphanedPin = true; Test.TestFalse(TEXT("Orphan caller pin refused"), Query(First)->GetBoolField(TEXT("selector_verified"))); FirstPin->bOrphanedPin = false;
	First->SetEnabledState(ENodeEnabledState::Disabled); Test.TestFalse(TEXT("Disabled caller cannot certify static branch"), Query(First)->GetBoolField(TEXT("selector_verified"))); First->SetEnabledState(ENodeEnabledState::Enabled);
	auto* Duplicate = First->CreatePin(EGPD_Input, FirstPin->PinType, FirstPin->PinName); Duplicate->DefaultValue = TEXT("true");
	Test.TestFalse(TEXT("Ambiguous caller pins do not choose first match"), Query(First)->GetBoolField(TEXT("selector_verified"))); First->RemovePin(Duplicate);
	auto* BoolSource = NewObject<UNiagaraNodeInput>(Root); Root->AddNode(BoolSource); BoolSource->CreateNewGuid();
	BoolSource->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), TEXT("LinkedChoice")); BoolSource->Usage = ENiagaraInputNodeUsage::Parameter; BoolSource->AllocateDefaultPins();
	BoolSource->Pins[0]->MakeLinkTo(FirstPin); Test.TestFalse(TEXT("Linked caller selector does not borrow its literal default"), Query(First)->GetBoolField(TEXT("selector_verified"))); BoolSource->Pins[0]->BreakLinkTo(FirstPin);
	const auto OldType = FirstPin->PinType; FirstPin->PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Float);
	Test.TestFalse(TEXT("Wrong caller input type cannot match"), Query(First)->GetBoolField(TEXT("selector_verified"))); FirstPin->PinType = OldType;
	// An unresolved selector in the inactive option is not a dependency of the
	// selected option. Reusing the body with a different caller must expose it.
	auto* Inactive = NewObject<UNiagaraNodeStaticSwitch>(Body); Body->AddNode(Inactive); Inactive->CreateNewGuid();
	Inactive->InputParameterName = TEXT("UnresolvedInactiveChoice"); Inactive->SwitchTypeData.SwitchType = ENiagaraStaticSwitchType::Bool;
	Inactive->OutputVars.Add(FNiagaraVariable(Float, TEXT("Result"))); Inactive->OutputVarGuids.Add(FGuid::NewGuid()); Inactive->AllocateDefaultPins();
	TArray<UEdGraphPin*> Choices;
	for (auto* Pin : Switch->Pins) if (Pin->Direction == EGPD_Input && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == Float) Choices.Add(Pin);
	UEdGraphPin* InactiveOutput = nullptr;
	for (auto* Pin : Inactive->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == Float) InactiveOutput = Pin;
	if (!Test.TestEqual(TEXT("Native bool has true/false option groups"), Choices.Num(), 2) || !Test.TestNotNull(TEXT("Inactive native output exists"), InactiveOutput)) return false;
	InactiveOutput->MakeLinkTo(Choices[1]); SecondPin->DefaultValue = TEXT("true");
	const auto Pruned = Branch();
	Test.TestTrue(TEXT("Unresolved inactive branch is not traversed"), Pruned->GetBoolField(TEXT("branch_context_verified")));
	if (Pruned->HasField(TEXT("static_selector_checks")))
	{
		Test.TestEqual(TEXT("Only selected caller selector receipts emitted"), Pruned->GetArrayField(TEXT("static_selector_checks")).Num(), 2);
		for (const auto& Value : Pruned->GetArrayField(TEXT("static_selector_checks")))
			Test.TestTrue(TEXT("Native option group has explicit pin proof"), Value->AsObject()->GetBoolField(TEXT("native_option_group_verified")));
	}
	SecondPin->DefaultValue = TEXT("false");
	Test.TestFalse(TEXT("Second caller selects unresolved branch independently"), Branch()->GetBoolField(TEXT("branch_context_verified")));
	InactiveOutput->BreakLinkTo(Choices[1]); Body->RemoveNode(Inactive);
	{
		// The unresolved ParticleUpdate body is irrelevant to a verified global
		// external read in SystemUpdate, but remains relevant for required writes.
		SecondPin->DefaultValue = TEXT("invalid");
		auto* GetClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
		if (!Test.TestNotNull(TEXT("Native MapGet class for external precedence"), GetClass)) return false;
		auto* Get = NewObject<UNiagaraNode>(Root, GetClass); Root->AddNode(Get); Get->CreateNewGuid(); Get->AllocateDefaultPins();
		auto* EnginePin = Get->CreatePin(EGPD_Output, GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Float), TEXT("Engine.DeltaTime"));
		auto* EngineMetadata = NewObject<UNiagaraScriptVariable>(Root);
		EngineMetadata->Variable = FNiagaraVariable(Float, EnginePin->PinName); EngineMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		Root->GetAllMetaData().Add(EngineMetadata->Variable, EngineMetadata);
		auto* EngineOutput = NewObject<UNiagaraNodeOutput>(Root); Root->AddNode(EngineOutput); EngineOutput->CreateNewGuid();
		EngineOutput->SetUsage(ENiagaraScriptUsage::SystemUpdateScript); EngineOutput->Outputs = {FNiagaraVariable(Float, TEXT("ExternalResult"))}; EngineOutput->AllocateDefaultPins();
		EnginePin->MakeLinkTo(EngineOutput->Pins[0]);
		auto ExternalRow = MakeShared<FJsonObject>(); ExternalRow->Values = Row->Values;
		ExternalRow->SetStringField(TEXT("node_id"), Get->NodeGuid.ToString()); ExternalRow->SetStringField(TEXT("pin_id"), EnginePin->PinId.ToString());
		ExternalRow->SetStringField(TEXT("variable"), EnginePin->PinName.ToString()); ExternalRow->SetNumberField(TEXT("stage_usage"), static_cast<int32>(ENiagaraScriptUsage::SystemUpdateScript));
		TMap<FString, TSharedPtr<FJsonObject>> ExternalCache; int32 ExternalWork = 0;
		const auto External = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *ExternalRow, ExternalWork, &ExternalCache);
		Test.TestTrue(TEXT("Verified Engine provider excludes unrelated usage selector"), External->GetBoolField(TEXT("branch_context_verified")));
		Test.TestTrue(TEXT("External precedence scope is explicit"), External->GetBoolField(TEXT("external_provider_precedes_other_usage_writes")));
		EngineMetadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
		const auto Required = VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *ExternalRow, ExternalWork, &ExternalCache);
		Test.TestFalse(TEXT("Required read cannot borrow cached external precedence"), Required->GetBoolField(TEXT("branch_context_verified")));
		EngineMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		ExternalRow->SetStringField(TEXT("variable"), TEXT("Engine.NoSuchProvider"));
		Test.TestFalse(TEXT("Mismatched variable cannot borrow external proof"), VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(Root, *ExternalRow, ExternalWork, &ExternalCache)->GetBoolField(TEXT("branch_context_verified")));
		EnginePin->BreakLinkTo(EngineOutput->Pins[0]); Root->RemoveNode(EngineOutput); Root->RemoveNode(Get);
		Root->GetAllMetaData().Remove(EngineMetadata->Variable); SecondPin->DefaultValue = TEXT("false");
	}
	// Propagation deliberately leaves an invalid cached child default. The
	// read-only adapter must select the renamed higher caller instead.
	FNiagaraPropagatedVariable Propagated(FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), TEXT("SelectValue"))); Propagated.PropagatedName = TEXT("FromParent"); First->PropagatedStaticSwitchParameters.Add(Propagated);
	FirstPin->bDefaultValueIsIgnored = true; FirstPin->DefaultValue = TEXT("invalid");
	auto* ParentFunction = NewObject<UNiagaraScript>(GetTransientPackage()); ParentFunction->SetUsage(ENiagaraScriptUsage::Function);
	auto* ParentSource = NewObject<UNiagaraScriptSource>(ParentFunction); ParentFunction->SetLatestSource(ParentSource); ParentSource->NodeGraph = Root;
	RootOutput->SetUsage(ENiagaraScriptUsage::Function);
	auto* Top = NewObject<UNiagaraGraph>(GetTransientPackage()); Top->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Parent = NewObject<UNiagaraNodeFunctionCall>(Top); Top->AddNode(Parent); Parent->CreateNewGuid(); Parent->FunctionScript = ParentFunction; Parent->AllocateDefaultPins();
	auto* ParentPin = Parent->FindPin(TEXT("FromParent"), EGPD_Input);
	if (!Test.TestNotNull(TEXT("Native propagated caller pin exists"), ParentPin)) return false;
	ParentPin->DefaultValue = TEXT("false");
	const auto Prop = VFXForgeNiagaraStackAudit::InspectCallerStaticSelectorForTest(Switch, {Parent, First});
	Test.TestTrue(TEXT("Renamed propagated static caller resolves without mutation"), Prop->GetBoolField(TEXT("selector_verified")));
	if (Prop->GetBoolField(TEXT("selector_verified")))
	{
		Test.TestEqual(TEXT("Propagation reports both caller identities"), Prop->GetArrayField(TEXT("caller_literal_sources")).Num(), 2);
		Test.TestEqual(TEXT("Stale child true is not used"), static_cast<int32>(Prop->GetNumberField(TEXT("native_context_value"))), 0);
	}
	Test.TestEqual(TEXT("Ignored child default remains unchanged"), FirstPin->DefaultValue, FString(TEXT("invalid")));
	Test.TestFalse(TEXT("Propagation missing outer caller remains unresolved"), Query(First)->GetBoolField(TEXT("selector_verified")));
	ParentPin->DefaultValue = TEXT("invalid"); Test.TestFalse(TEXT("Propagated invalid literal refused"), VFXForgeNiagaraStackAudit::InspectCallerStaticSelectorForTest(Switch, {Parent, First})->GetBoolField(TEXT("selector_verified")));
	auto CheckTyped = [&](ENiagaraStaticSwitchType Kind, UEnum* Enum, const FString& Literal)
	{
		auto* TypedFunction = NewObject<UNiagaraScript>(GetTransientPackage()); TypedFunction->SetUsage(ENiagaraScriptUsage::Function);
		auto* TypedSource = NewObject<UNiagaraScriptSource>(TypedFunction); TypedFunction->SetLatestSource(TypedSource);
		auto* Graph = NewObject<UNiagaraGraph>(TypedSource); TypedSource->NodeGraph = Graph; Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* TypedSwitch = NewObject<UNiagaraNodeStaticSwitch>(Graph); Graph->AddNode(TypedSwitch); TypedSwitch->CreateNewGuid();
		TypedSwitch->InputParameterName = TEXT("TypedChoice"); TypedSwitch->SwitchTypeData.SwitchType = Kind; TypedSwitch->SwitchTypeData.Enum = Enum;
		TypedSwitch->OutputVars.Add(FNiagaraVariable(Float, TEXT("Result"))); TypedSwitch->OutputVarGuids.Add(FGuid::NewGuid());
		if (auto* Count = FindFProperty<FIntProperty>(TypedSwitch->GetClass(), TEXT("NumOptionsPerVariable"))) Count->SetPropertyValue_InContainer(TypedSwitch, 2);
		TypedSwitch->AllocateDefaultPins();
		auto* TypedCall = NewObject<UNiagaraNodeFunctionCall>(Top); Top->AddNode(TypedCall); TypedCall->CreateNewGuid(); TypedCall->FunctionScript = TypedFunction; TypedCall->AllocateDefaultPins();
		auto* Pin = TypedCall->FindPin(TEXT("TypedChoice"), EGPD_Input);
		if (Pin) Pin->DefaultValue = Literal;
		return VFXForgeNiagaraStackAudit::InspectCallerStaticSelectorForTest(TypedSwitch, {TypedCall});
	};
	Test.TestTrue(TEXT("Canonical caller int resolves"), CheckTyped(ENiagaraStaticSwitchType::Integer, nullptr, TEXT("1"))->GetBoolField(TEXT("selector_verified")));
	for (const FString Literal : {FString(TEXT("1tail")), FString(TEXT("2147483648")), FString(TEXT("-1")), FString(TEXT(""))})
		Test.TestFalse(TEXT("Invalid or out-of-case caller int refused ") + Literal, CheckTyped(ENiagaraStaticSwitchType::Integer, nullptr, Literal)->GetBoolField(TEXT("selector_verified")));
	auto* UsageEnum = FNiagaraTypeDefinition::GetScriptUsageEnum();
	Test.TestTrue(TEXT("Canonical caller enum resolves by native name/index"), CheckTyped(ENiagaraStaticSwitchType::Enum, UsageEnum, UsageEnum->GetNameStringByIndex(0))->GetBoolField(TEXT("selector_verified")));
	Test.TestFalse(TEXT("Unknown caller enum cannot borrow default option"), CheckTyped(ENiagaraStaticSwitchType::Enum, UsageEnum, TEXT("NoSuchValue"))->GetBoolField(TEXT("selector_verified")));
	return true;
}

static FORCENOINLINE bool CheckImportedEmitterContexts(FAutomationTestBase& Test, const UNiagaraSystem& System, const FJsonObject& Receipt)
{
	bool Valid = true; TSet<FString> Observed, EngineOrigins, ExternalProviders, ResolvedBindingVariables; int32 ImportedBindings = 0, BindingDiagnostics = 0;
	const auto History = Receipt.GetObjectField(TEXT("system_parameter_map_history"));
	for (const auto& Value : History->GetArrayField(TEXT("isolated_copy_metadata_observations")))
	{
		const auto Metadata = Value->AsObject();
		Valid &= Test.TestEqual(TEXT("Isolated emitter retains every source metadata entry"), Metadata->GetNumberField(TEXT("isolated_graph_metadata_count")), Metadata->GetNumberField(TEXT("original_graph_metadata_count")));
		FString Text; FJsonSerializer::Serialize(Metadata.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)); Test.AddInfo(TEXT("Isolated emitter metadata diagnostic: ") + Text);
	}
	for (const auto& Entry : History->GetArrayField(TEXT("contexts")))
	{
		for (const auto& Value : Entry->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Value->AsObject();
			if (Row->GetStringField(TEXT("variable")).Contains(TEXT("ImportedBinding")) && BindingDiagnostics++ < 10)
			{
				auto Diagnostic = MakeShared<FJsonObject>(); Diagnostic->SetStringField(TEXT("context_emitter"), Entry->AsObject()->GetStringField(TEXT("emitter_handle_id")));
				for (const TCHAR* Field : { TEXT("variable"), TEXT("module_name"), TEXT("node_id"), TEXT("pin_id"), TEXT("module_path_limitation") })
				{ FString Text; if (Row->TryGetStringField(Field, Text)) Diagnostic->SetStringField(Field, Text); }
				for (const TCHAR* Field : { TEXT("imported_emitter_context"), TEXT("binding_default"), TEXT("source_resolution") })
				{ const TSharedPtr<FJsonObject>* Object = nullptr; if (Row->TryGetObjectField(Field, Object)) Diagnostic->SetObjectField(Field, *Object); }
				FString Text; FJsonSerializer::Serialize(Diagnostic, TJsonWriterFactory<>::Create(&Text)); Test.AddInfo(TEXT("Imported Binding identity diagnostic: ") + Text);
			}
		}
		if (!Entry->AsObject()->GetStringField(TEXT("emitter_handle_id")).IsEmpty()) continue;
		for (const auto& Value : Entry->AsObject()->GetArrayField(TEXT("reads")))
		{
			const auto Row = Value->AsObject(); const TSharedPtr<FJsonObject>* Origin = nullptr;
			if (!Row->TryGetObjectField(TEXT("imported_emitter_context"), Origin)) continue;
			Valid &= Test.TestTrue(TEXT("Native imported read origin is uniquely verified"), (*Origin)->GetBoolField(TEXT("context_verified")));
			if (!(*Origin)->GetBoolField(TEXT("context_verified"))) continue;
			const FString Id = (*Origin)->GetStringField(TEXT("emitter_handle_id")); Observed.Add(Id);
			if (Row->GetStringField(TEXT("variable")) == TEXT("Engine.DeltaTime")) EngineOrigins.Add(Id);
			const auto* Handle = System.GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId().ToString() == Id; });
			Valid &= Test.TestNotNull(TEXT("Imported origin uses an actual emitter handle, not an alias guess"), Handle);
			if (!Handle || !Handle->GetEmitterData()) continue;
			const auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Handle->GetEmitterData()->GraphSource);
			Valid &= Test.TestNotNull(TEXT("Imported origin has original versioned emitter graph"), Graph);
			if (Graph) Valid &= Test.TestEqual(TEXT("Imported origin selects emitter graph rather than system graph"), (*Origin)->GetStringField(TEXT("graph_path")), Graph->GetPathName());
			Valid &= Test.TestFalse(TEXT("Origin identity never certifies runtime value"), (*Origin)->GetBoolField(TEXT("runtime_value_verified")));
			const auto Binding = Row->GetObjectField(TEXT("binding_default"));
			if (Binding->GetBoolField(TEXT("binding_target_verified")))
			{
				++ImportedBindings;
				Valid &= Test.TestEqual(TEXT("Imported Binding provider uses exact child usage"), Binding->GetNumberField(TEXT("provider_usage")), (*Origin)->GetNumberField(TEXT("usage")));
				Valid &= Test.TestEqual(TEXT("Imported Binding retains parent write-order usage"), Binding->GetNumberField(TEXT("parent_history_usage")), Row->GetNumberField(TEXT("stage_usage")));
				Valid &= Test.TestTrue(TEXT("Imported Binding retains verified emitter context"), Binding->GetBoolField(TEXT("provider_has_emitter_context")));
				if (Binding->GetStringField(TEXT("resolved_binding_variable")).StartsWith(TEXT("Engine.")))
					Valid &= Test.TestEqual(TEXT("Binding Engine evidence uses child, not system usage"), Binding->GetObjectField(TEXT("engine_provider"))->GetNumberField(TEXT("stage_usage")), (*Origin)->GetNumberField(TEXT("usage")));
				Valid &= Test.TestFalse(TEXT("Binding context is not whole-source certification"), Binding->GetBoolField(TEXT("whole_source_chain_verified")));
			}
			const auto Source = Row->GetObjectField(TEXT("source_resolution")); const TSharedPtr<FJsonObject>* Provider = nullptr;
			const FString Variable = Row->GetStringField(TEXT("variable"));
			if (Variable == TEXT("Local.ImportedBindingProbe") || Variable == TEXT("Local.ImportedUserBindingProbe"))
			{
				ResolvedBindingVariables.Add(Variable);
				Valid &= Test.TestTrue(TEXT("Imported Binding read resolves the selected external source, not only its identity"), Source->GetBoolField(TEXT("read_source_resolved")));
				FString Kind; Source->TryGetStringField(TEXT("source_kind"), Kind);
				Valid &= Test.TestEqual(TEXT("Imported Binding selects the native external provider"), Kind, FString(TEXT("native_local_binding_external_provider")));
				Valid &= Test.TestFalse(TEXT("Resolved Binding never certifies runtime value"), Source->GetBoolField(TEXT("runtime_value_verified")));
				if (Variable == TEXT("Local.ImportedUserBindingProbe"))
				{
					Valid &= Test.TestEqual(TEXT("User Binding uses the exact declared target"), Binding->GetStringField(TEXT("resolved_binding_variable")), FString(TEXT("User.ImportedBindingValue")));
					Valid &= Test.TestTrue(TEXT("User Binding verifies the typed system declaration"), Binding->GetObjectField(TEXT("external_declaration"))->GetBoolField(TEXT("declaration_verified")));
				}
			}
			if (Source->TryGetObjectField(TEXT("provider_evidence"), Provider))
			{
				ExternalProviders.Add(Id);
				Valid &= Test.TestEqual(TEXT("Imported external source uses exact child usage"), Source->GetNumberField(TEXT("provider_usage")), (*Origin)->GetNumberField(TEXT("usage")));
				Valid &= Test.TestEqual(TEXT("Imported external source keeps parent usage distinct"), Source->GetNumberField(TEXT("parent_history_usage")), Row->GetNumberField(TEXT("stage_usage")));
				Valid &= Test.TestTrue(TEXT("Imported external source retains emitter provider context"), Source->GetBoolField(TEXT("provider_has_emitter_context")));
				if (Row->GetStringField(TEXT("variable")).StartsWith(TEXT("Engine.")))
					Valid &= Test.TestEqual(TEXT("Engine evidence does not borrow parent system usage"), (*Provider)->GetNumberField(TEXT("stage_usage")), (*Origin)->GetNumberField(TEXT("usage")));
				Valid &= Test.TestFalse(TEXT("Provider context correction never certifies runtime"), Source->GetBoolField(TEXT("runtime_value_verified")));
			}
			const TSharedPtr<FJsonObject>* Branch = nullptr;
			if (Row->TryGetObjectField(TEXT("read_branch_context"), Branch))
			{
				Valid &= Test.TestEqual(TEXT("Branch retains exact imported emitter handle"), (*Branch)->GetStringField(TEXT("read_origin_emitter_handle_id")), Id);
				Valid &= Test.TestEqual(TEXT("Branch uses child usage for native context"), (*Branch)->GetNumberField(TEXT("history_originating_usage")), (*Origin)->GetNumberField(TEXT("usage")));
				Valid &= Test.TestEqual(TEXT("Parent system history usage remains distinct"), (*Branch)->GetNumberField(TEXT("parent_history_usage")), Row->GetNumberField(TEXT("stage_usage")));
				FString Limitation; (*Branch)->TryGetStringField(TEXT("limitation"), Limitation);
				Valid &= Test.TestTrue(TEXT("Imported path no longer fails by searching the wrong graph"), Limitation != TEXT("read_branch_call_identity_unresolved") && Limitation != TEXT("read_branch_leaf_pin_identity_unresolved"));
			}
		}
	}
	for (const auto& Handle : System.GetEmitterHandles())
		if (Handle.GetIsEnabled())
		{
			Valid &= Test.TestTrue(TEXT("Each enabled native fixture emitter has imported read evidence"), Observed.Contains(Handle.GetId().ToString()));
			Valid &= Test.TestTrue(TEXT("Shared Engine read retains each exact emitter root instead of inheriting the system root"), EngineOrigins.Contains(Handle.GetId().ToString()));
			Valid &= Test.TestTrue(TEXT("Each enabled emitter has external provider context evidence"), ExternalProviders.Contains(Handle.GetId().ToString()));
		}
	Valid &= Test.TestTrue(TEXT("Native fixture exercises actual imported Binding occurrences"), ImportedBindings > 0);
	Valid &= Test.TestTrue(TEXT("Native fixture resolves the imported Engine Binding"), ResolvedBindingVariables.Contains(TEXT("Local.ImportedBindingProbe")));
	Valid &= Test.TestTrue(TEXT("Native fixture resolves the imported User Binding"), ResolvedBindingVariables.Contains(TEXT("Local.ImportedUserBindingProbe")));
	return Valid;
}

static FORCENOINLINE bool CheckImportedUserDeclarationFailures(FAutomationTestBase& Test, UNiagaraSystem& System)
{
	const FNiagaraVariable Declared(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.ImportedBindingValue"));
	const FNiagaraVariable WrongType(FNiagaraTypeDefinition::GetIntDef(), Declared.GetName());
	auto& Store = System.GetExposedParameters();
	if (!Test.TestTrue(TEXT("Negative imported User fixture starts with an actual float declaration"), Store.IndexOf(Declared) != INDEX_NONE)) return false;
	const float OriginalValue = Store.GetParameterValue<float>(Declared);
	ON_SCOPE_EXIT
	{
		Store.RemoveParameter(WrongType); Store.RemoveParameter(Declared);
		Store.AddParameter(Declared); Store.SetParameterValue(OriginalValue, Declared);
	};
	TMap<const UNiagaraGraph*, FGuid> Revisions;
	for (const auto& Handle : System.GetEmitterHandles())
		if (const auto* Data = Handle.GetEmitterData())
			if (const auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource)) Revisions.Add(Graph, Graph->GetChangeID());
	for (const auto* Script : {System.GetSystemSpawnScript(), System.GetSystemUpdateScript()})
		if (Script) if (const auto* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource()))
			if (Source->NodeGraph) Revisions.Add(Source->NodeGraph, Source->NodeGraph->GetChangeID());
	auto Input = MakeShared<FJsonObject>(); Input->SetStringField(TEXT("asset_path"), System.GetPathName());
	for (bool TypeMismatch : {false, true})
	{
		Store.RemoveParameter(Declared);
		if (TypeMismatch) { Store.AddParameter(WrongType); Store.SetParameterValue(int32(7), WrongType); }
		const bool Dirty = System.GetOutermost()->IsDirty();
		TArray<FNiagaraVariable> Before; Store.GetParameters(Before);
		TSharedPtr<FJsonObject> Receipt;
		if (!Test.TestTrue(TEXT("Imported missing/wrong User declaration audit returns a report"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Receipt))) return false;
		if (!CheckCustomExternalSources(Test, *Receipt, false)) return false;
		int32 Observed = 0;
		for (const auto& Entry : Receipt->GetObjectField(TEXT("system_parameter_map_history"))->GetArrayField(TEXT("contexts")))
		{
			if (!Entry->AsObject()->GetStringField(TEXT("emitter_handle_id")).IsEmpty()) continue;
			for (const auto& Value : Entry->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Value->AsObject();
				if (Row->GetStringField(TEXT("variable")) != TEXT("Local.ImportedUserBindingProbe")) continue;
				++Observed;
				const auto Binding = Row->GetObjectField(TEXT("binding_default"));
				Test.TestFalse(TEXT("Missing/wrong User declaration never certifies Binding source"), Binding->GetBoolField(TEXT("binding_source_declaration_verified")));
				Test.TestFalse(TEXT("Imported missing/wrong User source stays unresolved at the exact read"), Row->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
				const TSharedPtr<FJsonObject>* Declaration = nullptr;
				if (!Test.TestTrue(TEXT("Negative imported Binding retains declaration evidence"), Binding->TryGetObjectField(TEXT("external_declaration"), Declaration))) return false;
				Test.TestFalse(TEXT("Invalid declaration is not repaired or accepted"), (*Declaration)->GetBoolField(TEXT("declaration_verified")));
				Test.TestEqual(TEXT("Declaration evidence distinguishes missing name from wrong type"), (*Declaration)->GetNumberField(TEXT("name_matches")), TypeMismatch ? 1.0 : 0.0);
				if (TypeMismatch) Test.TestEqual(TEXT("Actual native User declaration type mismatch is a proven violation"), (*Declaration)->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
			}
		}
		if (!Test.TestTrue(TEXT("Negative User declaration checks actual imported read occurrences"), Observed > 0)) return false;
		TArray<FNiagaraVariable> After; Store.GetParameters(After);
		Test.TestTrue(TEXT("Validator leaves the negative fixture parameter declarations unchanged"), Before == After);
		Test.TestEqual(TEXT("Negative declaration audit preserves dirty state"), System.GetOutermost()->IsDirty(), Dirty);
		for (const auto& Pair : Revisions) Test.TestEqual(TEXT("Negative declaration audit preserves original graph revision"), Pair.Key->GetChangeID(), Pair.Value);
		Store.RemoveParameter(WrongType); Store.AddParameter(Declared); Store.SetParameterValue(OriginalValue, Declared);
	}
	TSharedPtr<FJsonObject> Restored;
	if (!Test.TestTrue(TEXT("Restored User declaration can be audited again"), VFXForgeNiagaraStackAudit::ValidateSystem(Input, Restored))) return false;
	return CheckImportedEmitterContexts(Test, System, *Restored);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraFunctionClosureTest, "VFXForge.Niagara.FunctionLocalClosure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraFunctionClosureTest::RunTest(const FString& Parameters)
{
	auto* Script = NewObject<UNiagaraScript>(GetTransientPackage()); Script->SetUsage(ENiagaraScriptUsage::Function);
	auto* Source = NewObject<UNiagaraScriptSource>(Script); Script->SetLatestSource(Source);
	auto* Graph = NewObject<UNiagaraGraph>(Source); Source->NodeGraph = Graph; Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Input = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(Input); Input->CreateNewGuid();
	Input->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("OrdinaryInput"));
	Input->Usage = ENiagaraInputNodeUsage::Parameter; Input->AllocateDefaultPins();
	auto* Output = NewObject<UNiagaraNodeOutput>(Graph); Graph->AddNode(Output); Output->CreateNewGuid(); Output->SetUsage(ENiagaraScriptUsage::Function);
	Output->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Result"))); Output->AllocateDefaultPins();
	auto* NativePin = Input->FindPin(TEXT("Input"), EGPD_Output);
	if (!TestNotNull(TEXT("Native input output is named Input rather than the variable"), NativePin)) return false;
	NativePin->MakeLinkTo(Output->Pins[0]);
	auto* Root = NewObject<UNiagaraGraph>(GetTransientPackage()); Root->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Call = NewObject<UNiagaraNodeFunctionCall>(Root); Root->AddNode(Call); Call->CreateNewGuid(); Call->FunctionScript = Script; Call->AllocateDefaultPins();
	auto Check = [&](const FString& Variable = TEXT("Local.Probe")) { int32 Work = 0; return VFXForgeNiagaraStackAudit::FunctionHasNoLocalReferenceForTest(Call, Variable, Work); };
	TestTrue(TEXT("Ordinary native function proves absence of target Local"), Check());
	TestTrue(TEXT("Ordinary native function proves absence of exact Particle attribute"), Check(TEXT("Particles.Initial.Probe")));
	Input->Input.SetName(TEXT("Particles.Initial.Probe"));
	TestFalse(TEXT("Particle declaration cannot be hidden by generic native Input pin"), Check(TEXT("Particles.Initial.Probe")));
	TestFalse(TEXT("Particle attribute comparisons retain native FName case semantics"), Check(TEXT("Particles.Initial.pRoBe")));
	TestTrue(TEXT("Another Particle attribute cannot borrow the referenced attribute result"), Check(TEXT("Particles.Initial.Other")));
	Input->Input.SetName(TEXT("OrdinaryInput"));
	Output->Outputs[0].SetName(TEXT("Particles.Initial.Probe"));
	TestFalse(TEXT("Particle export cannot be hidden by stale output pin"), Check(TEXT("Particles.Initial.Probe")));
	Output->Outputs[0].SetName(TEXT("Result"));
	TestFalse(TEXT("Module alias is not a fixed-namespace absence proof"), Check(TEXT("Module.Probe")));
	TestFalse(TEXT("Emitter alias requires native caller resolution"), Check(TEXT("Emitter.Probe")));
	TestFalse(TEXT("Engine provider is not a graph absence proof"), Check(TEXT("Engine.Probe")));
	Input->Input.SetName(TEXT("Local.Probe"));
	TestEqual(TEXT("Changing declaration does not change generic native output pin"), NativePin->PinName, FName(TEXT("Input")));
	TestFalse(TEXT("Declared Local read cannot be hidden by generic Input pin"), Check());
	TestFalse(TEXT("Native FName comparison catches different case"), Check(TEXT("Local.pRoBe")));
	TestTrue(TEXT("Proof for another variable remains independent"), Check(TEXT("Local.Other")));
	Input->Input.SetName(TEXT("OrdinaryInput"));
	Output->Outputs[0].SetName(TEXT("Local.Probe"));
	TestFalse(TEXT("Declared Local export cannot be hidden by stale output pin"), Check());
	Output->Outputs[0].SetName(TEXT("Result"));
	auto* Metadata = NewObject<UNiagaraScriptVariable>(Graph); Metadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Local.Other"));
	Metadata->DefaultMode = ENiagaraDefaultMode::Binding; Metadata->DefaultBinding.SetName(TEXT("Local.Probe"));
	Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
	TestFalse(TEXT("Binding metadata is a dependency even without connected pins"), Check());
	Graph->GetAllMetaData().Remove(Metadata->Variable);
	Metadata->DefaultBinding.SetName(TEXT("Particles.Initial.Probe"));
	Graph->GetAllMetaData().Add(Metadata->Variable, Metadata);
	TestFalse(TEXT("Particle Binding remains a dependency even without pins"), Check(TEXT("Particles.Initial.Probe")));
	Graph->GetAllMetaData().Remove(Metadata->Variable);
	TestTrue(TEXT("Removing isolated metadata restores independent body"), Check());
	Graph->SubGraphs.Add(NewObject<UNiagaraGraph>(Graph));
	TestFalse(TEXT("Child graph cannot be silently omitted"), Check()); Graph->SubGraphs.Empty();
	int32 Exhausted = 262144;
	TestFalse(TEXT("Work budget cannot silently certify incomplete body"), VFXForgeNiagaraStackAudit::FunctionHasNoLocalReferenceForTest(Call, TEXT("Local.Probe"), Exhausted));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraNativeHlslContractTest, "VFXForge.Niagara.NativeHlslValueContract", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraNativeHlslContractTest::RunTest(const FString& Parameters)
{
	auto* Graph = NewObject<UNiagaraGraph>(GetTransientPackage()); Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* Node = NewObject<UNiagaraNodeCustomHlsl>(Graph); Graph->AddNode(Node); Node->CreateNewGuid();
	const auto Quat = FNiagaraTypeDefinition::GetQuatDef();
	const auto PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Quat);
	Node->Signature.Inputs = {FNiagaraVariable(Quat, TEXT("Quat1")), FNiagaraVariable(Quat, TEXT("Quat2"))};
	Node->Signature.Outputs = {FNiagaraVariable(Quat, TEXT("Result"))};
	auto* First = Node->CreatePin(EGPD_Input, PinType, TEXT("Quat1"));
	Node->CreatePin(EGPD_Input, PinType, TEXT("Quat2"));
	Node->CreatePin(EGPD_Output, PinType, TEXT("Result"));
	const FEdGraphPinType AddType(UEdGraphSchema_Niagara::PinCategoryMisc, TEXT("DynamicAddPin"), nullptr, EPinContainerType::None, false, FEdGraphTerminalType());
	Node->CreatePin(EGPD_Input, AddType, TEXT("Add")); Node->CreatePin(EGPD_Output, AddType, TEXT("Add"));
	const auto* Code = FindFProperty<FStrProperty>(Node->GetClass(), TEXT("CustomHlsl"));
	if (!TestNotNull(TEXT("Native custom HLSL reflected field exists"), Code)) return false;
	Code->SetPropertyValue_InContainer(Node, TEXT("Result = Quat1 * Quat2;"));
	auto Check = [&]() { return VFXForgeNiagaraStackAudit::CustomHlslHasClosedValueContractForTest(Node); };
	TestTrue(TEXT("Native signature and pure value pins form a closed contract"), Check());
	TestEqual(TEXT("Read-only contract leaves code intact"), Code->GetPropertyValue_InContainer(Node), FString(TEXT("Result = Quat1 * Quat2;")));
	First->PinName = TEXT("Other"); TestFalse(TEXT("Signature/pin identity mismatch refused"), Check()); First->PinName = TEXT("Quat1");
	First->bOrphanedPin = true; TestFalse(TEXT("Orphaned native pin refused"), Check()); First->bOrphanedPin = false;
	const auto SavedType = First->PinType;
	First->PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetVec3Def());
	TestFalse(TEXT("Signature/pin type mismatch refused"), Check()); First->PinType = SavedType;
	Code->SetPropertyValue_InContainer(Node, TEXT("Result = Local.Probe;")); TestFalse(TEXT("Native hidden map symbol refused"), Check());
	Code->SetPropertyValue_InContainer(Node, TEXT("Result = Helper(Quat1);")); TestFalse(TEXT("Native unknown helper refused"), Check());
	Code->SetPropertyValue_InContainer(Node, TEXT("Result = Quat1 * Quat2;"));
	for (const FName Name : {FName(TEXT("AbsoluteIncludeFilePaths")), FName(TEXT("VirtualIncludeFilePaths"))})
	{
		const auto* Property = FindFProperty<FArrayProperty>(Node->GetClass(), Name);
		if (!TestNotNull(TEXT("Native include property exists"), Property)) return false;
		FScriptArrayHelper Includes(Property, Property->ContainerPtrToValuePtr<void>(Node));
		Includes.AddValue(); TestFalse(TEXT("Even an empty include entry is outside the closed contract"), Check()); Includes.EmptyValues();
	}
	TestTrue(TEXT("Restored native value contract accepted"), Check());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraPureHlslTest, "VFXForge.Niagara.PureHlslClosure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraPureHlslTest::RunTest(const FString& Parameters)
{
	const TMap<FString, int32> Inputs = {{TEXT("Quat1"), 4}, {TEXT("Quat2"), 4}};
	const TMap<FString, int32> Outputs = {{TEXT("Result"), 4}};
	auto Check = [&](const FString& Code) { return VFXForgeNiagaraPureHlsl::Check(Code, Inputs, Outputs); };
	const FString Quaternion = TEXT("float4 SIGN_MASK0 = float4(1.f,-1.f,1.f,-1.f);\n")
		TEXT("float4 SIGN_MASK1 = float4(1.f,1.f,-1.f,-1.f);\n")
		TEXT("float4 SIGN_MASK2 = float4(-1.f,1.f,1.f,-1.f);\n")
		TEXT("Result = (Quat1.wwww * Quat2);\n")
		TEXT("Result = ((Quat1.xxxx * Quat2.wzyx) * SIGN_MASK0) + Result;\n")
		TEXT("Result = ((Quat1.yyyy * Quat2.zwxy) * SIGN_MASK1) + Result;\n")
		TEXT("Result = ((Quat1.zzzz * Quat2.yxwz) * SIGN_MASK2) + Result;");
	TestTrue(TEXT("Closed quaternion arithmetic accepted without evaluating HLSL"), Check(Quaternion));
	TestTrue(TEXT("Comments mentioning map variables are inert"), Check(TEXT("/* Local.Probe */ Result = Quat1; // Local.Other\n")));
	TestTrue(TEXT("Scalar broadcast accepted"), Check(TEXT("Result = Quat1 * 2.0f;")));
	TestFalse(TEXT("HLSL swizzle is case sensitive"), Check(TEXT("Result = Quat1.XYZW;")));
	TestFalse(TEXT("Swizzle cannot exceed the declared pin width"), VFXForgeNiagaraPureHlsl::Check(TEXT("Result = Small.zzzz;"), {{TEXT("Small"), 2}}, Outputs));
	for (const FString& Code : {
		FString(TEXT("Result = Local.Probe;")), FString(TEXT("Result = UnknownValue;")),
		FString(TEXT("#define HIDDEN Local.Probe\nResult = HIDDEN;")),
		FString(TEXT("#include \"hidden.ush\"\nResult = Quat1;")),
		FString(TEXT("Result = Helper(Quat1);")), FString(TEXT("Result = Quat1.qwer;")),
		FString(TEXT("Result = Quat1.xgba;")), FString(TEXT("Result = Quat1.xy;")),
		FString(TEXT("float4 Temp = Result; Result = Temp;")),
		FString(TEXT("float4 Temp = Temp; Result = Temp;")),
		FString(TEXT("Quat1 = Quat2; Result = Quat1;")),
		FString(TEXT("Result.x = 1.0;")), FString(TEXT("Result += Quat1;")),
		FString(TEXT("Result = Quat1; /* missing end")),
		FString(TEXT("float4 Quat1 = Quat2; Result = Quat1;")),
		FString(TEXT("Result = float4(1., 2., 3.);")),
		FString(TEXT("if (1) Result = Quat1;")), FString(TEXT("Result = Quat1; garbage")) })
		TestFalse(TEXT("Unknown/malformed/uninitialized/mutating code refused: ") + Code, Check(Code));
	TestFalse(TEXT("Pin namespace is not a closed local identifier"), VFXForgeNiagaraPureHlsl::Check(TEXT("Result = Quat1;"), {{TEXT("Local.Probe"), 4}}, Outputs));
	TestFalse(TEXT("Input/output identity collision refused"), VFXForgeNiagaraPureHlsl::Check(TEXT("Quat1 = Quat2;"), Inputs, {{TEXT("Quat1"), 4}}));
	TestFalse(TEXT("Missing output assignment refused"), Check(TEXT("float Temp = 1.0;")));
	TestFalse(TEXT("Oversized code refused"), Check(FString::ChrN(65537, ' ') + TEXT("Result = Quat1;")));
	TestFalse(TEXT("Excessive nesting refused"), Check(TEXT("Result = ") + FString::ChrN(65, '(') + TEXT("Quat1") + FString::ChrN(65, ')') + TEXT(";")));
	return true;
}

using FFixtureRpc = TFunction<TSharedRef<FJsonObject>(FVFXForgeMcpServer&, const FString&, const TMap<FString, TArray<FString>>&, bool&, FString&)>;
static FORCENOINLINE bool CheckEmitterSystemPaging(FAutomationTestBase& Test, UNiagaraSystem& System, const FFixtureRpc& Dispatch)
{
	FVFXForgeToolRegistry Registry; VFXForgeNiagaraStackAudit::Register(Registry); FVFXForgeMcpServer Server(Registry);
	bool Notification = false; FString Session, Unused;
	Dispatch(Server, TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})"), {}, Notification, Session);
	TMap<FString, TArray<FString>> Headers; Headers.Add(TEXT("Mcp-Session-Id"), {Session});
	Dispatch(Server, TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), Headers, Notification, Unused);
	ON_SCOPE_EXIT { Server.Stop(); };
	auto Request = [&](const TSharedPtr<FJsonObject>& Arguments, TSharedPtr<FJsonObject>& Result)
	{
		auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("Niagara")); Meta->SetStringField(TEXT("tool_name"), TEXT("validate_niagara_system_dependencies")); Meta->SetObjectField(TEXT("arguments"), Arguments);
		auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool")); Params->SetObjectField(TEXT("arguments"), Meta);
		auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetNumberField(TEXT("id"), 2); Rpc->SetObjectField(TEXT("params"), Params);
		FString Body; FJsonSerializer::Serialize(Rpc, TJsonWriterFactory<>::Create(&Body));
		const auto Response = Dispatch(Server, Body, Headers, Notification, Unused);
		const TSharedPtr<FJsonObject>* Value = nullptr; const TSharedPtr<FJsonObject>* Content = nullptr;
		if (!Response->TryGetObjectField(TEXT("result"), Value) || !(*Value)->TryGetObjectField(TEXT("structuredContent"), Content)) return false;
		Result = *Content; bool Success = false; return Result->TryGetBoolField(TEXT("success"), Success) && Success;
	};
	const bool Dirty = System.GetOutermost()->IsDirty();
	TArray<UNiagaraGraph*> Graphs; TArray<FGuid> Revisions;
	for (const auto& Handle : System.GetEmitterHandles())
	{
		const auto* Source = Cast<UNiagaraScriptSource>(Handle.GetEmitterData()->GraphSource);
		if (!Test.TestNotNull(TEXT("System paging emitter graph exists"), Source)) return false;
		Graphs.Add(Source->NodeGraph.Get()); Revisions.Add(Source->NodeGraph->GetChangeID());
	}
	if (!Test.TestEqual(TEXT("Paging fixture really has two emitters"), Graphs.Num(), 2)) return false;
	auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("asset_path"), System.GetPathName()); Args->SetStringField(TEXT("report_mode"), TEXT("summary")); TSharedPtr<FJsonObject> Summary;
	if (!Test.TestTrue(TEXT("Native two-emitter summary succeeds through dispatch"), Request(Args, Summary))) return false;
	const FString Token = Summary->GetStringField(TEXT("snapshot_token")); const int32 Total = Summary->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count"));
	if (!Test.TestTrue(TEXT("Two-emitter report contains real detail records"), Total > 100)) return false;
	Args->SetStringField(TEXT("report_mode"), TEXT("details")); Args->SetStringField(TEXT("snapshot_token"), Token); Args->SetNumberField(TEXT("page_size"), 100);
	auto Walk = [&](int32 Expected, bool RequireRead)
	{
		Args->Values.Remove(TEXT("cursor")); TSet<FString> Ids; int32 Count = 0, Pages = 0; FString Cursor; bool SawRead = false, SawSource = false;
		do
		{
			if (!Cursor.IsEmpty()) Args->SetStringField(TEXT("cursor"), Cursor);
			TSharedPtr<FJsonObject> Page; if (!Test.TestTrue(TEXT("Native emitter-system detail page succeeds"), Request(Args, Page))) return false;
			FString Json; FJsonSerializer::Serialize(Page.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
			Test.TestTrue(TEXT("Native system detail is at most64KiB UTF8"), FTCHARToUTF8(*Json).Length() <= 65536);
			Test.TestEqual(TEXT("Every page retains complete snapshot total"), Page->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")), Total);
			Test.TestFalse(TEXT("Native output filters do not alter dependency analysis"), Page->GetBoolField(TEXT("filters_affect_analysis")));
			for (const auto& Value : Page->GetArrayField(TEXT("records")))
			{
				const auto Record = Value->AsObject(); ++Count; Ids.Add(Record->GetStringField(TEXT("record_id")));
				SawRead |= Record->HasField(TEXT("module_name"));
				SawSource |= Record->HasField(TEXT("read_source_resolved"));
			}
			Cursor = Page->GetStringField(TEXT("next_cursor")); if (++Pages > Total + 1) return false;
		} while (!Cursor.IsEmpty());
		Args->Values.Remove(TEXT("cursor"));
		return Test.TestEqual(TEXT("Native page walk loses no records"), Count, Expected) && Test.TestEqual(TEXT("Native page walk duplicates no records"), Ids.Num(), Count)
			&& (!RequireRead || Test.TestTrue(TEXT("Filtered native output includes read rows and separate source receipts"), SawRead && SawSource));
	};
	if (!Walk(Total, true)) return false;
	Args->SetStringField(TEXT("filter_emitter"), System.GetEmitterHandles()[0].GetId().ToString()); Args->SetStringField(TEXT("filter_variable"), TEXT("Particles.Initial.InitialProbe"));
	TSharedPtr<FJsonObject> Filtered; if (!Test.TestTrue(TEXT("Emitter and variable output filter succeeds"), Request(Args, Filtered))) return false;
	const int32 FilteredCount = Filtered->GetIntegerField(TEXT("filtered_record_count"));
	if (!Test.TestTrue(TEXT("Native filter selects a nonempty proper subset"), FilteredCount > 0 && FilteredCount < Total) || !Walk(FilteredCount, true)) return false;
	Test.TestEqual(TEXT("Emitter-system paging preserves dirty state"), System.GetOutermost()->IsDirty(), Dirty);
	for (int32 At = 0; At < Graphs.Num(); ++At) Test.TestEqual(TEXT("Emitter-system paging preserves native graph revision"), Graphs[At]->GetChangeID(), Revisions[At]);
	Test.AddInfo(FString::Printf(TEXT("Native emitter-system paging: total=%d filtered=%d; no source certificate"), Total, FilteredCount));
	return true;
}

static FORCENOINLINE bool AddEmitterBindingFixture(FAutomationTestBase& Test, UNiagaraGraph& Graph,
	const FName ReadName, const FName BindingName, const FName ResultName)
{
	auto* Output = Graph.FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid());
	auto* Sink = Output ? const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Output)) : nullptr;
	if (!Test.TestNotNull(TEXT("Binding fixture exact emitter update output"), Sink)
		|| !Test.TestEqual(TEXT("Binding fixture single upstream map"), Sink->LinkedTo.Num(), 1)) return false;
	// Native PostLoad discards script-variable metadata on top-level emitter
	// graphs. Keep the Binding contract in an owned module, where Unreal stores
	// and reloads it, rather than relying on pre-save-only root metadata.
	auto* Module = NewObject<UNiagaraScript>(&Graph);
	Module->SetUsage(ENiagaraScriptUsage::Module); Module->CheckVersionDataAvailable();
	auto* ModuleSource = NewObject<UNiagaraScriptSource>(Module); Module->SetLatestSource(ModuleSource);
	auto* ModuleGraph = NewObject<UNiagaraGraph>(ModuleSource); ModuleSource->NodeGraph = ModuleGraph;
	ModuleGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* ModuleInput = NewObject<UNiagaraNodeInput>(ModuleGraph); ModuleGraph->AddNode(ModuleInput); ModuleInput->CreateNewGuid();
	ModuleInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
	ModuleInput->Usage = ENiagaraInputNodeUsage::Parameter; ModuleInput->AllocateDefaultPins();
	auto* ModuleOutput = NewObject<UNiagaraNodeOutput>(ModuleGraph); ModuleGraph->AddNode(ModuleOutput); ModuleOutput->CreateNewGuid();
	ModuleOutput->SetUsage(ENiagaraScriptUsage::Module);
	ModuleOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); ModuleOutput->AllocateDefaultPins();
	auto* GetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
	auto* SetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
	if (!Test.TestNotNull(TEXT("Binding fixture native Get"), GetClass) || !Test.TestNotNull(TEXT("Binding fixture native Set"), SetClass)) return false;
	auto* Get = NewObject<UNiagaraNode>(ModuleGraph, GetClass); ModuleGraph->AddNode(Get); Get->CreateNewGuid(); Get->AllocateDefaultPins();
	auto* Set = NewObject<UNiagaraNode>(ModuleGraph, SetClass); ModuleGraph->AddNode(Set); Set->CreateNewGuid(); Set->AllocateDefaultPins();
	auto Type = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef()); Type.PinSubCategory = TEXT("ParameterPin");
	auto* Read = Get->CreatePin(EGPD_Output, Type, ReadName); Read->PersistentGuid = FGuid::NewGuid(); Get->PostLoad();
	if (!AddInitialValueMetadata(Test, *ModuleGraph, *Read)) return false;
	UNiagaraScriptVariable* Metadata = ModuleGraph->GetAllMetaData().FindRef(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Read->PinName));
	if (!Test.TestNotNull(TEXT("Binding fixture exact metadata"), Metadata)) return false;
	Metadata->DefaultMode = ENiagaraDefaultMode::Binding; Metadata->DefaultBinding.SetName(BindingName);
	auto* Value = Set->CreatePin(EGPD_Input, Type, ResultName); Value->PersistentGuid = FGuid::NewGuid(); Read->MakeLinkTo(Value);
	auto* GetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Get));
	auto* SetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Set)); UEdGraphPin* SetOut = nullptr;
	for (auto* Pin : Set->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) SetOut = Pin;
	if (!GetMap || !SetMap || !SetOut) return false;
	auto* ModuleSink = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ModuleOutput));
	if (!Test.TestNotNull(TEXT("Binding module output map"), ModuleSink)
		|| !Test.TestEqual(TEXT("Binding module input map count"), ModuleInput->Pins.Num(), 1)) return false;
	ModuleInput->Pins[0]->MakeLinkTo(GetMap); ModuleInput->Pins[0]->MakeLinkTo(SetMap); SetOut->MakeLinkTo(ModuleSink);
	ModuleGraph->PostLoad();
	const auto* ReloadedMetadata = ModuleGraph->GetAllMetaData().FindRef(Metadata->Variable).Get();
	if (!Test.TestTrue(TEXT("Native module PostLoad retains exact Binding metadata"), ReloadedMetadata == Metadata)
		|| !Test.TestTrue(TEXT("Native module PostLoad retains Binding mode"), ReloadedMetadata && ReloadedMetadata->DefaultMode == ENiagaraDefaultMode::Binding)
		|| !Test.TestEqual(TEXT("Native module PostLoad retains Binding target"), ReloadedMetadata ? ReloadedMetadata->DefaultBinding.GetName() : NAME_None, BindingName)) return false;
	return Test.TestNotNull(TEXT("Owned Binding module inserted into emitter update"), FNiagaraStackGraphUtilities::AddScriptModuleToStack(Module, *Output));
}

static bool CheckPersistedValidatorPreservation(FAutomationTestBase& Test, UNiagaraSystem& System, const FString& Filename)
{
	TArray<uint8> SavedBytes;
	if (!Test.TestTrue(TEXT("Saved preservation fixture can be read"), FFileHelper::LoadFileToArray(SavedBytes, *Filename))
		|| !Test.TestTrue(TEXT("Saved preservation fixture is nonempty"), SavedBytes.Num() > 0)) return false;
	TArray<UNiagaraScript*> Scripts = {System.GetSystemSpawnScript(), System.GetSystemUpdateScript()};
	UNiagaraScript* Stage = nullptr;
	for (const auto& Handle : System.GetEmitterHandles())
		if (const auto* Data = Handle.GetEmitterData())
		{
			TArray<UNiagaraScript*> EmitterScripts; Data->GetScripts(EmitterScripts, false, false); Scripts.Append(EmitterScripts);
			if (!Stage) Stage = Data->UpdateScriptProps.Script;
		}
	if (!Test.TestNotNull(TEXT("Saved preservation update stage exists"), Stage)) return false;
	TArray<TArray<uint8>> ParameterBytes;
	TArray<bool> Synchronized;
	TMap<UNiagaraGraph*, FGuid> Revisions;
	for (const auto* Script : Scripts)
	{
		if (!Test.TestNotNull(TEXT("Preservation script exists"), Script)) return false;
		ParameterBytes.Add(Script->RapidIterationParameters.GetParameterDataArray());
		Synchronized.Add(Script->AreScriptAndSourceSynchronized());
		if (const auto* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource()))
			if (Source->NodeGraph) Revisions.Add(Source->NodeGraph, Source->NodeGraph->GetChangeID());
	}
	const bool Dirty = System.GetOutermost()->IsDirty();
	const bool Pending = System.HasOutstandingCompilationRequests(true);
	const auto ExposedBytes = System.GetExposedParameters().GetParameterDataArray();
	TArray<FNiagaraVariable> Declarations; System.GetExposedParameters().GetParameters(Declarations);
	for (int32 Query = 0; Query < 3; ++Query)
	{
		auto Args = MakeShared<FJsonObject>(); TSharedPtr<FJsonObject> Receipt;
		if (Query == 0)
		{
			Args->SetStringField(TEXT("asset_path"), System.GetPathName());
			if (!Test.TestTrue(TEXT("Saved system preservation query succeeds"), VFXForgeNiagaraStackAudit::ValidateSystem(Args, Receipt))) return false;
		}
		else if (Query == 1)
		{
			Args->SetStringField(TEXT("script_path"), Stage->GetPathName());
			if (!Test.TestTrue(TEXT("Saved stack preservation query succeeds"), VFXForgeNiagaraStackAudit::Validate(Args, Receipt))) return false;
		}
		else
		{
			Args->SetNumberField(TEXT("asset_path"), 1);
			if (!Test.TestFalse(TEXT("Malformed saved system query refuses"), VFXForgeNiagaraStackAudit::ValidateSystem(Args, Receipt))) return false;
		}
		TArray<uint8> AfterBytes; TArray<FNiagaraVariable> AfterDeclarations;
		if (!Test.TestTrue(TEXT("Preservation asset remains readable after each query"), FFileHelper::LoadFileToArray(AfterBytes, *Filename))) return false;
		Test.TestTrue(TEXT("Each successful/refused validator preserves every saved asset byte"), SavedBytes == AfterBytes);
		Test.TestEqual(TEXT("Saved validator preserves dirty state"), System.GetOutermost()->IsDirty(), Dirty);
		Test.TestEqual(TEXT("Saved validator does not start compilation"), System.HasOutstandingCompilationRequests(true), Pending);
		System.GetExposedParameters().GetParameters(AfterDeclarations);
		Test.TestTrue(TEXT("Saved validator preserves exposed declarations and values"), Declarations == AfterDeclarations && ExposedBytes == System.GetExposedParameters().GetParameterDataArray());
		for (int32 Index = 0; Index < Scripts.Num(); ++Index)
		{
			Test.TestTrue(TEXT("Saved validator preserves all script parameter bytes"), ParameterBytes[Index] == Scripts[Index]->RapidIterationParameters.GetParameterDataArray());
			Test.TestEqual(TEXT("Saved validator preserves source synchronization"), Scripts[Index]->AreScriptAndSourceSynchronized(), Synchronized[Index]);
		}
		for (const auto& Entry : Revisions) Test.TestEqual(TEXT("Saved validator preserves each graph revision"), Entry.Key->GetChangeID(), Entry.Value);
	}
	Test.AddInfo(TEXT("Persisted validator preservation: system/stack success and malformed refusal; exact disk bytes, parameters, revision, dirty and compilation state; direct calls, not MCP transport"));
	return true;
}

static FORCENOINLINE bool CheckTransportFixture(FAutomationTestBase& Test, const FFixtureRpc& Dispatch)
{
	if (FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistDataflowFixture")))
	{
		FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
		if (!Test.TestTrue(TEXT("Explicit isolated fixture marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
		Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
		if (!Test.TestTrue(TEXT("Marker binds exact project directory"), Project.Equals(Marker, ESearchCase::IgnoreCase))) return false;
		const FString PackageName = TEXT("/Game/VFXForge/Tests/DataflowTransport_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NS_DataflowProbe");
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		if (!Test.TestFalse(TEXT("Fixture never overwrites existing asset"), IFileManager::Get().FileExists(*Filename))) return false;
		auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
		auto* Fixture = NewObject<UNiagaraSystem>(Package, TEXT("NS_DataflowProbe"), RF_Public | RF_Standalone | RF_Transactional);
		UNiagaraSystemFactoryNew::InitializeSystem(Fixture, true);
		auto* SourceEmitter = NewObject<UNiagaraEmitter>(GetTransientPackage()); UNiagaraEmitterFactoryNew::InitializeEmitter(SourceEmitter, true);
		FNiagaraEditorUtilities::AddEmitterToSystem(*Fixture, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, true);
		auto* Data = Fixture->GetEmitterHandles()[0].GetInstance().GetEmitterData();
		Data->bRequiresPersistentIDs = true;
		auto* UpdateSource = Cast<UNiagaraScriptSource>(Data->UpdateScriptProps.Script->GetLatestSource());
		FNiagaraVariable UserBindingValue(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.ImportedBindingValue"));
		Fixture->GetExposedParameters().AddParameter(UserBindingValue);
		Fixture->GetExposedParameters().SetParameterValue(2.5f, UserBindingValue);
		if (!Test.TestNotNull(TEXT("Binding fixture source"), UpdateSource)
			|| !AddEmitterBindingFixture(Test, *UpdateSource->NodeGraph, TEXT("Local.ImportedBindingProbe"), TEXT("Engine.DeltaTime"), TEXT("Emitter.ImportedBindingResult"))
			|| !AddEmitterBindingFixture(Test, *UpdateSource->NodeGraph, TEXT("Local.ImportedUserBindingProbe"), TEXT("User.ImportedBindingValue"), TEXT("Emitter.ImportedUserBindingResult"))) return false;
		auto* UpdateOutput = UpdateSource ? UpdateSource->NodeGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid()) : nullptr;
		auto* Generator = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Events/GenerateLocationEvent.GenerateLocationEvent"));
		if (!Test.TestNotNull(TEXT("Native location event generator exists"), Generator) || !Test.TestNotNull(TEXT("Fixture particle update output"), UpdateOutput)) return false;
		if (!Test.TestNotNull(TEXT("Native event generator added to isolated fixture"), FNiagaraStackGraphUtilities::AddScriptModuleToStack(Generator, *UpdateOutput))) return false;
		// The event-only fixture can legitimately compile with no persistent particle
		// attributes. Create the storage this test requires; do not assume a float
		// attribute exists simply because the system compiled.
		UClass* TemporalSetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
		if (!Test.TestNotNull(TEXT("Temporal storage native MapSet class"), TemporalSetClass)) return false;
		auto* TemporalSet = NewObject<UNiagaraNode>(UpdateSource->NodeGraph, TemporalSetClass);
		UpdateSource->NodeGraph->AddNode(TemporalSet); TemporalSet->CreateNewGuid(); TemporalSet->AllocateDefaultPins();
		auto* TemporalValue = TemporalSet->CreatePin(EGPD_Input, GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef()), TEXT("Particles.TemporalProbe"));
		TemporalValue->DefaultValue = TEXT("5.0"); TemporalValue->PersistentGuid = FGuid::NewGuid();
		auto* TemporalMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*TemporalSet));
		auto* TemporalOutputIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*UpdateOutput));
		UEdGraphPin* TemporalMapOut = nullptr;
		for (auto* Pin : TemporalSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) TemporalMapOut = Pin;
		if (!Test.TestNotNull(TEXT("Temporal storage map input"), TemporalMapIn) || !Test.TestNotNull(TEXT("Temporal storage map output"), TemporalMapOut)
			|| !Test.TestNotNull(TEXT("Temporal storage stage output input"), TemporalOutputIn) || !Test.TestEqual(TEXT("Temporal stage has one upstream map"), TemporalOutputIn->LinkedTo.Num(), 1)) return false;
		auto* TemporalUpstream = TemporalOutputIn->LinkedTo[0]; TemporalOutputIn->BreakAllPinLinks();
		TemporalUpstream->MakeLinkTo(TemporalMapIn); TemporalMapOut->MakeLinkTo(TemporalOutputIn);
		// A real spawn writer plus update Initial read, not a fabricated dataset.
		auto* SpawnOutput = UpdateSource->NodeGraph->FindEquivalentOutputNode(Data->SpawnScriptProps.Script->GetUsage(), Data->SpawnScriptProps.Script->GetUsageId());
		if (!Test.TestNotNull(TEXT("Initial fixture spawn output"), SpawnOutput)) return false;
		auto* SpawnSet = NewObject<UNiagaraNode>(UpdateSource->NodeGraph, TemporalSetClass);
		UpdateSource->NodeGraph->AddNode(SpawnSet); SpawnSet->CreateNewGuid(); SpawnSet->AllocateDefaultPins();
		auto* SpawnValue = SpawnSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.InitialProbe"));
		// Native float rounds this spelling to 9; composition must compare typed
		// float values, not require equality of double-parsed source spellings.
		SpawnValue->DefaultValue = TEXT("9.0000001"); SpawnValue->PersistentGuid = FGuid::NewGuid();
		auto* SpawnSink = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*SpawnOutput));
		auto* SpawnMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*SpawnSet));
		UEdGraphPin* SpawnMapOut = nullptr;
		for (auto* Pin : SpawnSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) SpawnMapOut = Pin;
		if (!Test.TestNotNull(TEXT("Initial spawn map input"), SpawnSink) || !Test.TestNotNull(TEXT("Initial spawn writer input"), SpawnMapIn)
			|| !Test.TestNotNull(TEXT("Initial spawn writer output"), SpawnMapOut) || !Test.TestEqual(TEXT("Initial spawn has one upstream map"), SpawnSink->LinkedTo.Num(), 1)) return false;
		auto* SpawnUpstream = SpawnSink->LinkedTo[0]; SpawnSink->BreakAllPinLinks(); SpawnUpstream->MakeLinkTo(SpawnMapIn); SpawnMapOut->MakeLinkTo(SpawnSink);
		UClass* InitialGetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
		if (!Test.TestNotNull(TEXT("Initial native MapGet class"), InitialGetClass)) return false;
		auto* InitialGet = NewObject<UNiagaraNode>(UpdateSource->NodeGraph, InitialGetClass);
		UpdateSource->NodeGraph->AddNode(InitialGet); InitialGet->CreateNewGuid(); InitialGet->AllocateDefaultPins();
		auto* InitialMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*InitialGet));
		if (!Test.TestNotNull(TEXT("Initial read map input"), InitialMapIn)) return false;
		TemporalUpstream->MakeLinkTo(InitialMapIn);
		auto* InitialRead = InitialGet->CreatePin(EGPD_Output, TemporalValue->PinType, TEXT("Particles.Initial.InitialProbe"));
		InitialRead->PinType.PinSubCategory = TEXT("ParameterPin"); InitialRead->PersistentGuid = FGuid::NewGuid();
		auto* PreviousRead = InitialGet->CreatePin(EGPD_Output, TemporalValue->PinType, TEXT("Particles.Previous.TemporalProbe"));
		PreviousRead->PinType.PinSubCategory = TEXT("ParameterPin"); PreviousRead->PersistentGuid = FGuid::NewGuid();
		auto* PrimaryRead = InitialGet->CreatePin(EGPD_Output, TemporalValue->PinType, TEXT("Particles.InitialProbe"));
		PrimaryRead->PinType.PinSubCategory = TEXT("ParameterPin"); PrimaryRead->PersistentGuid = FGuid::NewGuid();
		// This test creates pins without the private, unexported typed-pin API.
		// Run the node's native serialization normalization before compilation:
		// MapGet::PostLoad creates/pairs its default pin. Otherwise reopen changes
		// the graph and invalidates the executable; do not weaken the stale gate.
		InitialGet->PostLoad();
		if (!AddInitialValueMetadata(Test, *UpdateSource->NodeGraph, *InitialRead)) return false;
		if (!AddInitialValueMetadata(Test, *UpdateSource->NodeGraph, *PreviousRead)) return false;
		if (!AddInitialValueMetadata(Test, *UpdateSource->NodeGraph, *PrimaryRead)) return false;
		auto* PrimaryResult = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.PrimaryInputReadResult")); PrimaryRead->MakeLinkTo(PrimaryResult);
		auto* LaterPrimary = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.InitialProbe")); LaterPrimary->DefaultValue = TEXT("23.0"); LaterPrimary->PersistentGuid = FGuid::NewGuid();
		auto* InitialResult = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.InitialReadResult"));
		InitialRead->MakeLinkTo(InitialResult);
		// The read is compiled before this MapSet assignment. Its final history
		// includes this later writer, but source selection at the read does not.
		auto* LaterInitialValue = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.Initial.InitialProbe"));
		LaterInitialValue->DefaultValue = TEXT("12.0"); LaterInitialValue->PersistentGuid = FGuid::NewGuid();
		auto* PreviousResult = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.PreviousReadResult"));
		PreviousRead->MakeLinkTo(PreviousResult);
		auto* LaterPreviousValue = TemporalSet->CreatePin(EGPD_Input, TemporalValue->PinType, TEXT("Particles.Previous.TemporalProbe"));
		LaterPreviousValue->DefaultValue = TEXT("17.0"); LaterPreviousValue->PersistentGuid = FGuid::NewGuid();
		if (!AddTypedPreviousCases(Test, *UpdateSource->NodeGraph, *TemporalUpstream, *TemporalSet)) return false;
		if (!AddTypedInitialCases(Test, *UpdateSource->NodeGraph, *TemporalUpstream, *TemporalSet, *SpawnSet)) return false;
		UEdGraphPin* BindingInputMap = nullptr;
		if (!AddBindingInputCases(Test, *UpdateSource->NodeGraph, *TemporalUpstream, *TemporalSet, BindingInputMap)) return false;
		static_cast<UNiagaraScriptSourceBase*>(UpdateSource)->MarkNotSynchronized(TEXT("Isolated explicit temporal storage writer"));
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		FName EventName;
		for (const auto& Dataset : Data->UpdateScriptProps.Script->GetVMExecutableData().WriteDataSets)
			if (Dataset.ID.Type == ENiagaraDataSetType::Event) { EventName = Dataset.ID.Name; break; }
		if (!Test.TestFalse(TEXT("Compiled generator writes a real event dataset"), EventName.IsNone())) return false;
		const FGuid EventUsageId = FGuid::NewGuid();
		auto* EventGraph = UpdateSource->NodeGraph.Get();
		auto* EventInput = NewObject<UNiagaraNodeInput>(EventGraph); EventGraph->AddNode(EventInput); EventInput->CreateNewGuid();
		EventInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); EventInput->Usage = ENiagaraInputNodeUsage::Parameter; EventInput->AllocateDefaultPins();
		auto* EventOutput = NewObject<UNiagaraNodeOutput>(EventGraph); EventGraph->AddNode(EventOutput); EventOutput->CreateNewGuid();
		EventOutput->SetUsage(ENiagaraScriptUsage::ParticleEventScript); EventOutput->SetUsageId(EventUsageId); EventOutput->Outputs = UpdateOutput->Outputs; EventOutput->AllocateDefaultPins();
		EventInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*EventOutput)));
		auto* Receiver = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Events/ReceiveLocationEvent.ReceiveLocationEvent"));
		if (!Test.TestNotNull(TEXT("Native location event receiver exists"), Receiver) || !Test.TestNotNull(TEXT("Native receiver added to event stage"), FNiagaraStackGraphUtilities::AddScriptModuleToStack(Receiver, *EventOutput))) return false;
		FNiagaraEventScriptProperties Event;
		Event.SourceEventName = EventName; Event.ExecutionMode = EScriptExecutionMode::EveryParticle;
		Event.Script = NewObject<UNiagaraScript>(Fixture->GetEmitterHandles()[0].GetInstance().Emitter); Event.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
		Event.Script->SetUsageId(EventUsageId); Event.Script->SetLatestSource(Data->GraphSource);
		Fixture->GetEmitterHandles()[0].GetInstance().Emitter->AddEventHandler(Event, Fixture->GetEmitterHandles()[0].GetInstance().Version);
		// Real source renderer and native compiled dataset, not a hand-built
		// layout. The compiler may retain RibbonID without an explicit writer;
		// inspect actual storage rather than inferring absence from the graph.
		const auto RibbonEmitter = Fixture->GetEmitterHandles()[0].GetInstance();
		auto* NativeRibbon = NewObject<UNiagaraRibbonRendererProperties>(RibbonEmitter.Emitter);
		RibbonEmitter.Emitter->AddRenderer(NativeRibbon, RibbonEmitter.Version);
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		TArray<UNiagaraScript*> SourceScripts; Data->GetScripts(SourceScripts, false, false);
		SourceScripts.Add(Fixture->GetSystemSpawnScript()); SourceScripts.Add(Fixture->GetSystemUpdateScript());
		TArray<TArray<uint8>> ParameterBytes;
		for (const auto* Script : SourceScripts) ParameterBytes.Add(Script->RapidIterationParameters.GetParameterDataArray());
		auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("asset_path"), Fixture->GetPathName()); TSharedPtr<FJsonObject> Receipt;
		if (!Test.TestTrue(TEXT("Positive native system audit fixture"), VFXForgeNiagaraStackAudit::ValidateSystem(Request, Receipt))) return false;
		for (int32 Index = 0; Index < SourceScripts.Num(); ++Index)
			Test.TestTrue(TEXT("Contextual history never changes source rapid-iteration bytes"), ParameterBytes[Index] == SourceScripts[Index]->RapidIterationParameters.GetParameterDataArray());
		if (!Test.TestEqual(TEXT("Fixture contains one audited emitter"), Receipt->GetArrayField(TEXT("emitters")).Num(), 1)) return false;
		TSharedPtr<FJsonObject> RibbonReceipt;
		for (const auto& Renderer : Receipt->GetArrayField(TEXT("emitters"))[0]->AsObject()->GetArrayField(TEXT("renderer_declarations")))
			if (Renderer->AsObject()->GetStringField(TEXT("renderer_path")) == NativeRibbon->GetPathName()) RibbonReceipt = Renderer->AsObject();
		if (!Test.TestTrue(TEXT("Native fixture renderer is reported by exact source path"), RibbonReceipt.IsValid())) return false;
		Test.TestTrue(TEXT("Ribbon uses current native compiled emitter dataset"), RibbonReceipt->GetBoolField(TEXT("current_dataset_supplied")));
		const auto NativeFallback = RibbonReceipt->GetObjectField(TEXT("ribbon_fallback"));
		Test.TestTrue(TEXT("Ribbon native component accessors establish identity and order fallback"), NativeFallback->GetBoolField(TEXT("verified")));
		Test.TestTrue(TEXT("Ribbon integration validates compiled component layout"), NativeFallback->GetBoolField(TEXT("native_accessor_layout_verified")));
		const auto& NativeRendererData = Fixture->GetEmitterCompiledData()[0]->DataSetCompiledData;
		const auto NativeId = NativeRibbon->RibbonIdBinding.GetDataSetBindableVariable();
		const bool NativeIdPresent = NativeRendererData.Variables.ContainsByPredicate([&](const FNiagaraVariable& Variable) { return Variable.GetName() == NativeId.GetName() && Variable.GetType() == NativeId.GetType(); });
		Test.TestEqual(TEXT("Native Ribbon identity agrees with actual compiled storage, not writer absence"), NativeFallback->GetStringField(TEXT("identity_mode")), FString(NativeIdPresent ? TEXT("bound_ribbon_id") : TEXT("single_ribbon")));
		TStrongObjectPtr<UNiagaraRibbonRendererProperties> MissingIdRibbon(DuplicateObject<UNiagaraRibbonRendererProperties>(NativeRibbon, GetTransientPackage()));
		const FName MissingId(TEXT("Particles.FixtureMissingRibbonIdentity"));
		MissingIdRibbon->RibbonIdBinding.SetValue(MissingId, RibbonEmitter, ENiagaraRendererSourceDataMode::Particles);
		const FName MissingDataId = MissingIdRibbon->RibbonIdBinding.GetDataSetBindableVariable().GetName();
		if (!Test.TestFalse(TEXT("Fallback probe target is absent from the real compiled dataset"), NativeRendererData.Variables.ContainsByPredicate([&](const FNiagaraVariable& Variable) { return Variable.GetName() == MissingDataId; }))) return false;
		const bool RendererDirtyBefore = NativeRibbon->GetOutermost()->IsDirty();
		const auto MissingIdFallback = VFXForgeNiagaraStackAudit::InspectRenderer(*MissingIdRibbon, &NativeRendererData)->GetObjectField(TEXT("ribbon_fallback"));
		Test.TestTrue(TEXT("Real compiled dataset supports the temporary renderer fallback probe"), MissingIdFallback->GetBoolField(TEXT("verified")));
		Test.TestEqual(TEXT("Absent identity binding uses native single-ribbon fallback"), MissingIdFallback->GetStringField(TEXT("identity_mode")), FString(TEXT("single_ribbon")));
		Test.TestEqual(TEXT("Fallback probe does not alter original renderer binding"), NativeRibbon->RibbonIdBinding.GetDataSetBindableVariable().GetName(), NativeId.GetName());
		Test.TestEqual(TEXT("Fallback probe preserves original renderer dirty state"), NativeRibbon->GetOutermost()->IsDirty(), RendererDirtyBefore);
		Test.TestFalse(TEXT("Native renderer layout is not rendered appearance proof"), NativeFallback->GetBoolField(TEXT("runtime_value_verified")));
		const auto ContextHistory = Receipt->GetObjectField(TEXT("system_parameter_map_history"));
		if (!Test.TestEqual(TEXT("Native full-context bridge observes the default fixture"), ContextHistory->GetStringField(TEXT("status")), FString(TEXT("native_system_history_observed_not_complete_source_validation"))))
		{
			FString BridgeLimitation; ContextHistory->TryGetStringField(TEXT("limitation"), BridgeLimitation); Test.AddInfo(TEXT("Bridge limitation: ") + BridgeLimitation); return false;
		}
		Test.TestTrue(TEXT("System context has particle reads"), ContextHistory->GetNumberField(TEXT("read_count")) > 0);
		if (!CheckImportedEmitterContexts(Test, *Fixture, *Receipt)) return false;
		int32 ScalarCandidates = 0;
		if (!CheckImportedUserDeclarationFailures(Test, *Fixture)) return false;
		for (const auto& Context : ContextHistory->GetArrayField(TEXT("contexts")))
			for (const auto& Read : Context->AsObject()->GetArrayField(TEXT("reads")))
			{
				const auto Row = Read->AsObject();
				Test.TestTrue(TEXT("All native contextual fixture reads retain an exact source call path"), Row->GetBoolField(TEXT("module_path_verified")));
				Test.TestTrue(TEXT("Every contextual read reports a source candidate kind"), Row->HasField(TEXT("source_candidate_kind")));
				Test.TestFalse(TEXT("Candidate does not certify a whole source chain"), Row->GetBoolField(TEXT("whole_source_chain_verified")));
				ScalarCandidates += Row->GetObjectField(TEXT("scalar_default"))->GetBoolField(TEXT("value_default_verified")) ? 1 : 0;
			}
		Test.TestTrue(TEXT("Native module defaults resolve through original metadata index"), ScalarCandidates > 0);
		if (!CheckInitialSpawnHistorySource(Test, *Receipt, *Fixture, *SpawnValue)) return false;
		if (!CheckPrimaryInputProvider(Test, *Fixture, true)) return false;
		for (const auto& Case : InitialTypedCases()) if (!CheckPrimaryInputProvider(Test, *Fixture, true, FName(*(TEXT("Particles.") + FString(Case.Name))))) return false;
		if (!CheckBindingInputSources(Test, *Fixture, true) || !CheckBindingPriorWriter(Test, *Fixture, *BindingInputMap)) return false;
		if (!CheckPreviousDatasetSource(Test, *Fixture, true, TEXT("Fresh input dataset"))) return false;
		if (!CheckMalformedTypedPreviousDefaults(Test, *Fixture)) return false;
		if (!CheckInitialMissingTranslation(Test, *Fixture)) return false;
		Test.TestEqual(TEXT("Fresh compiled emitter dataset available"), Receipt->GetArrayField(TEXT("emitters"))[0]->AsObject()->GetStringField(TEXT("compiled_dataset_provenance")), FString(TEXT("system_ready_scripts_synchronized_no_pending_compile")));
		const auto RegisteredEvent = Receipt->GetArrayField(TEXT("emitters"))[0]->AsObject()->GetArrayField(TEXT("event_handlers"))[0]->AsObject()->GetObjectField(TEXT("compiled_contract"));
		Test.TestTrue(TEXT("Contextual native receiver fields match current CPU sender"), RegisteredEvent->GetBoolField(TEXT("receiver_payload_schema_verified")));
		Test.TestFalse(TEXT("Matching static payload still does not prove runtime delivery"), RegisteredEvent->GetBoolField(TEXT("runtime_event_delivery_verified")));
		auto EventReceipt = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[0].GetId(), Event)->GetObjectField(TEXT("compiled_contract"));
		Test.TestTrue(TEXT("Exact compiled sender dataset verified"), EventReceipt->GetBoolField(TEXT("sender_dataset_verified")));
		Test.TestFalse(TEXT("Sender proof does not imply receiver schema"), EventReceipt->GetBoolField(TEXT("receiver_payload_schema_verified")));
		Test.TestFalse(TEXT("Static sender proof does not imply delivery"), EventReceipt->GetBoolField(TEXT("runtime_event_delivery_verified")));
		Test.TestEqual(TEXT("Self events retain separate native phase"), EventReceipt->GetStringField(TEXT("execution_relation")), FString(TEXT("self_emitter_separate_event_phase")));
		Event.SourceEventName = TEXT("NoSuchCompiledEvent");
		EventReceipt = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[0].GetId(), Event)->GetObjectField(TEXT("compiled_contract"));
		Test.TestEqual(TEXT("Missing dataset proven only against current executable"), EventReceipt->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Event.SourceEventName = EventName; Event.ExecutionMode = EScriptExecutionMode::SingleParticle;
		EventReceipt = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[0].GetId(), Event)->GetObjectField(TEXT("compiled_contract"));
		Test.TestEqual(TEXT("Inactive native single-particle implementation is not certified"), EventReceipt->GetStringField(TEXT("classification")), FString(TEXT("warning")));
		// A second emitter consumes the first emitter's dataset. Native compilation
		// establishes dependency groups; do not manufacture a linear stage order.
		const FGuid SenderId = Fixture->GetEmitterHandles()[0].GetId();
		FNiagaraEditorUtilities::AddEmitterToSystem(*Fixture, *SourceEmitter, SourceEmitter->GetExposedVersion().VersionGuid, true);
		const auto Consumer = Fixture->GetEmitterHandles()[1].GetInstance();
		auto* ConsumerData = Consumer.GetEmitterData();
		auto* ConsumerGraph = Cast<UNiagaraScriptSource>(ConsumerData->GraphSource)->NodeGraph.Get();
		const FGuid CrossUsageId = FGuid::NewGuid();
		auto* CrossInput = NewObject<UNiagaraNodeInput>(ConsumerGraph); ConsumerGraph->AddNode(CrossInput); CrossInput->CreateNewGuid();
		CrossInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); CrossInput->Usage = ENiagaraInputNodeUsage::Parameter; CrossInput->AllocateDefaultPins();
		auto* CrossOutput = NewObject<UNiagaraNodeOutput>(ConsumerGraph); ConsumerGraph->AddNode(CrossOutput); CrossOutput->CreateNewGuid();
		CrossOutput->SetUsage(ENiagaraScriptUsage::ParticleEventScript); CrossOutput->SetUsageId(CrossUsageId);
		CrossOutput->Outputs = EventOutput->Outputs; CrossOutput->AllocateDefaultPins();
		CrossInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CrossOutput)));
		auto* CrossReceiverCall = FNiagaraStackGraphUtilities::AddScriptModuleToStack(Receiver, *CrossOutput);
		if (!Test.TestNotNull(TEXT("Cross-emitter receiver module added"), CrossReceiverCall)) return false;
		FNiagaraEventScriptProperties CrossEvent; CrossEvent.SourceEmitterID = SenderId; CrossEvent.SourceEventName = EventName; CrossEvent.ExecutionMode = EScriptExecutionMode::EveryParticle;
		CrossEvent.Script = NewObject<UNiagaraScript>(Consumer.Emitter); CrossEvent.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
		CrossEvent.Script->SetUsageId(CrossUsageId); CrossEvent.Script->SetLatestSource(ConsumerData->GraphSource);
		Consumer.Emitter->AddEventHandler(CrossEvent, Consumer.Version);
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		if (!Test.TestTrue(TEXT("Cross-emitter audit succeeds"), VFXForgeNiagaraStackAudit::ValidateSystem(Request, Receipt))) return false;
		if (!CheckImportedEmitterContexts(Test, *Fixture, *Receipt)) return false;
		const auto CrossContract = Receipt->GetArrayField(TEXT("emitters"))[1]->AsObject()->GetArrayField(TEXT("event_handlers"))[0]->AsObject()->GetObjectField(TEXT("compiled_contract"));
		Test.TestTrue(TEXT("Cross-emitter payload verified against exact source"), CrossContract->GetBoolField(TEXT("receiver_payload_schema_verified")));
		Test.AddInfo(TEXT("Event read registers: ") + CrossContract->GetObjectField(TEXT("compiled_read_registers"))->GetStringField(TEXT("limitation")));
		Test.AddInfo(TEXT("Event write registers: ") + CrossContract->GetArrayField(TEXT("compiled_generators"))[0]->AsObject()->GetObjectField(TEXT("compiled_write_registers"))->GetStringField(TEXT("limitation")));
		Test.TestTrue(TEXT("Current native CPU event register mapping has complete evidence"), CrossContract->GetBoolField(TEXT("native_register_mapping_available")));
		Test.TestTrue(TEXT("Current native CPU event component mapping compatible"), CrossContract->GetBoolField(TEXT("native_register_mapping_compatible")));
		// Swap two same-typed receiver fields in a transient module COPY. The
		// module remains compilable, but slot indices now read different fields.
		TStrongObjectPtr<UNiagaraScript> MismatchedReceiver(DuplicateObject<UNiagaraScript>(Receiver, GetTransientPackage()));
		auto* MismatchSource = Cast<UNiagaraScriptSource>(MismatchedReceiver->GetLatestSource());
		TArray<UNiagaraNodeReadDataSet*> DatasetReaders; MismatchSource->NodeGraph->GetNodesOfClass(DatasetReaders);
		if (!Test.TestEqual(TEXT("Mismatch fixture has one exact native dataset reader"), DatasetReaders.Num(), 1)
			|| !Test.TestTrue(TEXT("Mismatch fixture has two same-typed fields"), DatasetReaders[0]->Variables.Num() >= 2 && DatasetReaders[0]->Variables[0].GetType() == DatasetReaders[0]->Variables[1].GetType())) return false;
		DatasetReaders[0]->Variables.Swap(0, 1); static_cast<UNiagaraScriptSourceBase*>(MismatchSource)->MarkNotSynchronized(TEXT("Isolated receiver field order mismatch"));
		CrossReceiverCall->FunctionScript = MismatchedReceiver.Get(); ConsumerData->GraphSource->MarkNotSynchronized(TEXT("Isolated mismatched receiver module"));
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		if (!Test.TestTrue(TEXT("Compiled mismatched event remains inspectable"), VFXForgeNiagaraStackAudit::ValidateSystem(Request, Receipt))) return false;
		const auto MismatchContract = Receipt->GetArrayField(TEXT("emitters"))[1]->AsObject()->GetArrayField(TEXT("event_handlers"))[0]->AsObject()->GetObjectField(TEXT("compiled_contract"));
		Test.TestTrue(TEXT("Mismatch uses actual current generated register layouts"), MismatchContract->GetBoolField(TEXT("native_register_mapping_available")));
		Test.TestFalse(TEXT("Mismatched event register mapping cannot pass"), MismatchContract->GetBoolField(TEXT("native_register_mapping_compatible")));
		Test.TestEqual(TEXT("Proven event register mismatch classified explicitly"), MismatchContract->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Test.TestTrue(TEXT("Mismatch reports exact field/component differences"), !MismatchContract->GetArrayField(TEXT("register_mapping_differences")).IsEmpty());
		CrossReceiverCall->FunctionScript = Receiver; ConsumerData->GraphSource->MarkNotSynchronized(TEXT("Restore isolated receiver module"));
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		Test.TestEqual(TEXT("Native source group precedes consumer"), CrossContract->GetStringField(TEXT("execution_relation")), FString(TEXT("native_dependency_group_before_consumer")));
		Fixture->GetEmitterHandles()[0].SetIsEnabled(false, *Fixture, false);
		Test.TestEqual(TEXT("Disabled event producer warns, never passes"), VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[1].GetId(), CrossEvent)->GetStringField(TEXT("classification")), FString(TEXT("warning")));
		Fixture->GetEmitterHandles()[0].SetIsEnabled(true, *Fixture, false);
		// SetIsEnabled marks the system source unsynchronized even when immediate
		// recompile is false. Restore a current executable before the positive test.
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		// LastHlslTranslation is native Transient debug evidence: a DDC hit or
		// reopen does not retain it. Force compilation ONLY of this owned test
		// fixture; validators must never compile to manufacture missing evidence.
		Fixture->RequestCompile(true); Fixture->WaitForCompilationComplete(false, false);
		const auto& TemporalDataset = Fixture->GetEmitterCompiledData()[0]->DataSetCompiledData;
		const FNiagaraVariableBase* TemporalSource = nullptr;
		for (const auto& Candidate : TemporalDataset.Variables)
			if (Candidate.GetType().GetScriptStruct()
				&& !Candidate.GetType().GetScriptStruct()->GetMetaData(TEXT("NiagaraClearEachFrame")).Equals(TEXT("true"), ESearchCase::IgnoreCase)) { TemporalSource = &Candidate; break; }
		if (!Test.TestNotNull(TEXT("Compiled fixture has a persistent typed particle storage field"), TemporalSource)) return false;
		Test.AddInfo(TEXT("Temporal storage fixture field: ") + TemporalSource->GetName().ToString() + TEXT(" / ") + TemporalSource->GetType().GetName());
		const FString TemporalName = TemporalSource->GetName().ToString();
		const FNiagaraVariable PreviousStorage(TemporalSource->GetType(), FName(*(TEXT("Particles.Previous.") + TemporalName)));
		const auto Storage = VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, PreviousStorage, ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId());
		Test.AddInfo(TEXT("Temporal storage result: ") + Storage->GetStringField(TEXT("limitation")));
		if (!Test.TestTrue(TEXT("Previous base dataset storage resolved by exact current typed slot"), Storage->GetBoolField(TEXT("compiled_storage_verified")))) return false;
		Test.TestEqual(TEXT("Compiled storage uses native basic attribute name"), Storage->GetStringField(TEXT("storage_variable")), TemporalName);
		Test.TestFalse(TEXT("Typed storage does not prove VM load mapping"), Storage->GetBoolField(TEXT("load_mapping_verified")));
		Test.TestFalse(TEXT("Typed storage does not prove initialization"), Storage->GetBoolField(TEXT("initialization_verified")));
		Test.TestFalse(TEXT("Typed storage does not prove whole chain"), Storage->GetBoolField(TEXT("whole_source_chain_verified")));
		Test.TestTrue(TEXT("Temporal storage includes verified component layout"), Storage->GetObjectField(TEXT("component_layout"))->GetBoolField(TEXT("component_layout_verified")));
		FNiagaraDataSetCompiledData LayoutFixture;
		LayoutFixture.Variables = {FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Age")), FNiagaraVariableBase(FNiagaraTypeDefinition::GetVec3Def(), TEXT("Velocity")), FNiagaraVariableBase(FNiagaraTypeDefinition::GetIntDef(), TEXT("UniqueID"))};
		LayoutFixture.BuildLayout();
		Test.TestTrue(TEXT("Native temporal layout with mixed components accepted"), VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(LayoutFixture, 1)->GetBoolField(TEXT("component_layout_verified")));
		const auto OriginalLayout = LayoutFixture.VariableLayouts[1];
		LayoutFixture.VariableLayouts[1].SetFloatComponentStart(0);
		Test.TestFalse(TEXT("Temporal overlap cannot certify storage"), VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(LayoutFixture, 1)->GetBoolField(TEXT("component_layout_verified")));
		LayoutFixture.VariableLayouts[1] = OriginalLayout;
		LayoutFixture.TotalFloatComponents += 1;
		Test.TestFalse(TEXT("Temporal total mismatch cannot certify storage"), VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(LayoutFixture, 1)->GetBoolField(TEXT("component_layout_verified")));
		LayoutFixture.TotalFloatComponents -= 1;
		LayoutFixture.VariableLayouts[1].LayoutInfo = LayoutFixture.VariableLayouts[0].LayoutInfo;
		Test.TestFalse(TEXT("Temporal wrong native component count rejected"), VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(LayoutFixture, 1)->GetBoolField(TEXT("component_layout_verified")));
		LayoutFixture.VariableLayouts[1] = OriginalLayout;
		Test.TestTrue(TEXT("Restoring only malformed layout restores proof"), VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(LayoutFixture, 1)->GetBoolField(TEXT("component_layout_verified")));
		const FString NativeLoad = TEXT("void SimulateMain()\n{\nContext.Map.Particles.Age = InputDataFloat(0, 0);\nContext.Map.Particles.Previous.Age = Context.Map.Particles.Age;\nReadDataSets(Context);\nSimulate(Context);\n}\n");
		const TArray<FNiagaraVariableBase> LoadAttributes = {FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Age"))};
		const FNiagaraVariable PreviousAge(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Previous.Age"));
		auto LoadCheck = [&](const FString& Text) { return VFXForgeNiagaraStackAudit::InspectTemporalLoadTranslation(Text, LoadAttributes, PreviousAge); };
		Test.TestTrue(TEXT("Previous exact primary load and later copy translated"), LoadCheck(NativeLoad)->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestTrue(TEXT("Native RHS tab preserves exact copy tokens"), LoadCheck(NativeLoad.Replace(TEXT("= Context.Map.Particles.Age;"), TEXT("= \tContext.Map.Particles.Age;")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Translation does not prove VM execution"), LoadCheck(NativeLoad)->GetBoolField(TEXT("vm_execution_verified")));
		const FNiagaraVariable InitialAge(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Initial.Age"));
		const TArray<FNiagaraVariableBase> InitialAttributes = {FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Initial.Age"))};
		const FString InitialLoad = TEXT("void SimulateMain()\n{\nContext.Map.Particles.Initial.Age = InputDataFloat(0, 0);\nReadDataSets(Context);\n}\n");
		Test.TestTrue(TEXT("Initial reads its own persisted attribute"), VFXForgeNiagaraStackAudit::InspectTemporalLoadTranslation(InitialLoad, InitialAttributes, InitialAge)->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Initial cannot borrow base attribute load"), VFXForgeNiagaraStackAudit::InspectTemporalLoadTranslation(NativeLoad, LoadAttributes, InitialAge)->GetBoolField(TEXT("translated_load_mapping_verified")));
		const FString SpawnCopy = TEXT("void Simulate(inout FSimulationContext Context)\n{\nContext.Map.Particles.Age = 9.0;\n// Begin HandleMissingDefaultValues\nContext.Map.Particles.Initial.Age = Context.Map.Particles.Age;\n// End HandleMissingDefaultValues\n}\n");
		auto SpawnCheck = [&](const FString& Text) { return VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(Text, InitialAttributes, InitialAge); };
		Test.TestTrue(TEXT("Initial native spawn copy has separate translation receipt"), SpawnCheck(SpawnCopy)->GetBoolField(TEXT("translated_initial_copy_verified")));
		CheckInitialLiteralSource(Test, SpawnCopy, InitialAttributes, InitialAge);
		const FString InterpolatedCopy = SpawnCopy.Replace(TEXT("void Simulate("), TEXT("void SimulateMapSpawn(")).Replace(TEXT("Context.Map."), TEXT("Context.MapSpawn."));
		Test.TestTrue(TEXT("Interpolated spawn uses its own named map body"), VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(InterpolatedCopy, InitialAttributes, InitialAge, true)->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Interpolated copy never borrows ordinary body"), VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(SpawnCopy, InitialAttributes, InitialAge, true)->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn copy is not source precedence or VM initialization"), SpawnCheck(SpawnCopy)->GetBoolField(TEXT("initialization_verified")));
		Test.TestFalse(TEXT("Spawn missing translation is unknown"), SpawnCheck(TEXT(""))->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn wrong source is rejected"), SpawnCheck(SpawnCopy.Replace(TEXT("= Context.Map.Particles.Age;"), TEXT("= Context.Map.Particles.Other;")))->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn unbraced conditional is rejected"), SpawnCheck(SpawnCopy.Replace(TEXT("// Begin"), TEXT("if (false)\n// Begin")))->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn commented copy is rejected"), SpawnCheck(SpawnCopy.Replace(TEXT("Context.Map.Particles.Initial.Age ="), TEXT("// Context.Map.Particles.Initial.Age =")))->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn duplicate body is ambiguous"), SpawnCheck(SpawnCopy + SpawnCopy)->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestFalse(TEXT("Spawn attribute wrong type cannot certify copy"), VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(SpawnCopy,
			{FNiagaraVariableBase(FNiagaraTypeDefinition::GetIntDef(), TEXT("Initial.Age"))}, InitialAge)->GetBoolField(TEXT("translated_initial_copy_verified")));
		Test.TestTrue(TEXT("Native stat scope comment is not a conditional load"), LoadCheck(NativeLoad.Replace(TEXT("{\n"), TEXT("{\nEnterStatScope(0 /**Main*/);\n")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Commented load never counts as executable evidence"), LoadCheck(NativeLoad.Replace(TEXT("Context.Map.Particles.Age ="), TEXT("//Context.Map.Particles.Age =")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Unbraced conditional copy is not unconditional evidence"), LoadCheck(NativeLoad.Replace(TEXT("Context.Map.Particles.Previous.Age ="), TEXT("if (false)\nContext.Map.Particles.Previous.Age =")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Wrong translated register rejected"), LoadCheck(NativeLoad.Replace(TEXT("Float(0, 0)"), TEXT("Float(0, 1)")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Missing translation does not compile implicitly"), LoadCheck(TEXT(""))->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Duplicate main definition rejected"), LoadCheck(NativeLoad + NativeLoad)->GetBoolField(TEXT("translated_load_mapping_verified")));
		Test.TestFalse(TEXT("Wrong previous copy source rejected"), LoadCheck(NativeLoad.Replace(TEXT("= Context.Map.Particles.Age;"), TEXT("= Context.Map.Particles.Other;")))->GetBoolField(TEXT("translated_load_mapping_verified")));
		const auto PreviousVelocity = VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0,
			FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Previous.Velocity")), ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId());
		if (!Test.TestTrue(TEXT("Compiled native PreviousVelocity storage available"), PreviousVelocity->GetBoolField(TEXT("compiled_storage_verified")))) return false;
		const auto VelocityLoad = PreviousVelocity->GetObjectField(TEXT("load_translation"));
		Test.AddInfo(TEXT("PreviousVelocity translated load: ") + VelocityLoad->GetStringField(TEXT("limitation")));
		if (!VelocityLoad->GetBoolField(TEXT("translated_load_mapping_verified")))
		{
			const FString& Translation = Data->UpdateScriptProps.Script->GetVMExecutableData().LastHlslTranslation;
			const int32 Main = Translation.Find(TEXT("void SimulateMain()"));
			Test.AddInfo(TEXT("Diagnostic native main load prefix: ") + (Main == INDEX_NONE ? TEXT("missing") : Translation.Mid(Main, 12000)));
		}
		Test.TestTrue(TEXT("Retained native PreviousVelocity load and copy verified"), VelocityLoad->GetBoolField(TEXT("translated_load_mapping_verified")));
		const auto InitialStorage = VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0,
			FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Initial.InitialProbe")), ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId());
		if (!Test.TestTrue(TEXT("Native Initial owns a compiled storage slot"), InitialStorage->GetBoolField(TEXT("compiled_storage_verified")))) return false;
		const auto InitialTranslation = InitialStorage->GetObjectField(TEXT("load_translation"));
		Test.AddInfo(TEXT("Initial native load: ") + InitialTranslation->GetStringField(TEXT("limitation")));
		if (!Test.TestTrue(TEXT("Native Initial reads its persisted attribute register"), InitialTranslation->GetBoolField(TEXT("translated_load_mapping_verified")))) return false;
		Test.TestFalse(TEXT("Update Initial load does not certify spawn initialization"), InitialStorage->GetBoolField(TEXT("initialization_verified")));
		const auto SpawnTranslation = InitialStorage->GetObjectField(TEXT("spawn_translation"));
		Test.AddInfo(TEXT("Initial native spawn copy: ") + SpawnTranslation->GetStringField(TEXT("limitation")));
		if (!SpawnTranslation->GetBoolField(TEXT("translated_initial_copy_verified")))
		{
			const FString& Text = Data->SpawnScriptProps.Script->GetVMExecutableData().LastHlslTranslation;
			const int32 Begin = Text.Find(TEXT("void Simulate"));
			Test.AddInfo(TEXT("Diagnostic native spawn: ") + (Begin == INDEX_NONE ? TEXT("missing") : Text.Mid(Begin, 18000)));
		}
		if (!Test.TestTrue(TEXT("Native fixture Initial spawn copy translated"), SpawnTranslation->GetBoolField(TEXT("translated_initial_copy_verified")))) return false;
		if (!CheckNativeInitialSource(Test, SpawnTranslation, Data->SpawnScriptProps.Script)) return false;
		Test.TestFalse(TEXT("Event usage cannot borrow update load contract"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, PreviousStorage, ENiagaraScriptUsage::ParticleEventScript, EventUsageId)->GetBoolField(TEXT("compiled_storage_verified")));
		Test.TestFalse(TEXT("Wrong update usage GUID never borrows another stage"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, PreviousStorage, ENiagaraScriptUsage::ParticleUpdateScript, FGuid::NewGuid())->GetBoolField(TEXT("compiled_storage_verified")));
		Test.TestFalse(TEXT("Missing temporal field is not source proof"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Previous.IsolatedMissingField")), ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId())->GetBoolField(TEXT("compiled_storage_verified")));
		const auto WrongStorageType = TemporalSource->GetType() == FNiagaraTypeDefinition::GetIntDef() ? FNiagaraTypeDefinition::GetFloatDef() : FNiagaraTypeDefinition::GetIntDef();
		Test.TestFalse(TEXT("Same name wrong type is not temporal storage proof"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, FNiagaraVariable(WrongStorageType, PreviousStorage.GetName()), ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId())->GetBoolField(TEXT("compiled_storage_verified")));
		Test.TestFalse(TEXT("Initial requires its own stored attribute, not base storage"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, FNiagaraVariable(TemporalSource->GetType(), FName(*(TEXT("Particles.Initial.") + TemporalName))), ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId())->GetBoolField(TEXT("compiled_storage_verified")));
		if (!CheckInterpolatedInitialSources(Test, *Fixture, *SpawnValue)) return false;
		if (!CheckLinkedInitialDependencies(Test, *Fixture, TEXT("Numeric::Add")) || !CheckLinkedInitialDependencies(Test, *Fixture, TEXT("Numeric::Mul"))) return false;
		// MarkNotSynchronized alone can recompute the SAME semantic compile hash.
		// Change an actual literal in the isolated graph, then invalidate the graph;
		// do not accidentally use the prior enable-toggle invalidation as evidence.
		TemporalValue->DefaultValue = TEXT("6.0");
		static_cast<UNiagaraScriptSourceBase*>(UpdateSource)->MarkNotSynchronized(TEXT("Isolated stale executable fixture"));
		if (!Test.TestFalse(TEXT("Fixture source revision invalidates compiled sender"), Data->UpdateScriptProps.Script->AreScriptAndSourceSynchronized())) return false;
		if (!CheckInitialCompositionRefusal(Test, *Fixture, TEXT("Stale executable"))) return false;
		if (!CheckPreviousDatasetSource(Test, *Fixture, false, TEXT("Stale executable"))) return false;
		Test.TestFalse(TEXT("Stale executable cannot certify temporal storage"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(*Fixture, 0, PreviousStorage, ENiagaraScriptUsage::ParticleUpdateScript, Data->UpdateScriptProps.Script->GetUsageId())->GetBoolField(TEXT("compiled_storage_verified")));
		const auto StaleContract = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[1].GetId(), CrossEvent)->GetObjectField(TEXT("compiled_contract"));
		Test.TestFalse(TEXT("Stale compiled sender is never payload evidence"), StaleContract->GetBoolField(TEXT("sender_dataset_verified")));
		Test.TestFalse(TEXT("Stale compiled receiver is never schema evidence"), StaleContract->GetBoolField(TEXT("receiver_payload_schema_verified")));
		Test.TestEqual(TEXT("Stale context has an explicit limitation"), StaleContract->GetStringField(TEXT("limitation")), FString(TEXT("current_compiled_system_context_unavailable")));
		Fixture->RequestCompile(false); Fixture->WaitForCompilationComplete(false, false);
		Test.TestTrue(TEXT("Fixture compilation restores source synchronization"), Data->UpdateScriptProps.Script->AreScriptAndSourceSynchronized());
		// Force a real isolated system request; script synchronization alone must
		// not let retained event/dataset evidence pass during an in-flight request.
		Fixture->RequestCompile(true);
		if (!Test.TestTrue(TEXT("Native isolated system compilation is pending"), Fixture->HasOutstandingCompilationRequests(true))) return false;
		const bool PendingDirty = Fixture->GetOutermost()->IsDirty();
		const auto PendingContract = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[1].GetId(), CrossEvent)->GetObjectField(TEXT("compiled_contract"));
		Test.TestEqual(TEXT("Pending system has explicit event limitation"), PendingContract->GetStringField(TEXT("limitation")), FString(TEXT("system_compilation_pending")));
		Test.TestFalse(TEXT("Pending system cannot reuse sender dataset"), PendingContract->GetBoolField(TEXT("sender_dataset_verified")));
		Test.TestFalse(TEXT("Pending system cannot certify receiver schema"), PendingContract->GetBoolField(TEXT("receiver_payload_schema_verified")));
		Test.TestTrue(TEXT("Event validator does not wait or finish pending compilation"), Fixture->HasOutstandingCompilationRequests(true));
		Test.TestEqual(TEXT("Event validator preserves dirty state while pending"), Fixture->GetOutermost()->IsDirty(), PendingDirty);
		Fixture->WaitForCompilationComplete(false, false);
		Test.TestFalse(TEXT("Native system compilation has completed"), Fixture->HasOutstandingCompilationRequests(true));
		const auto RestoredContract = VFXForgeNiagaraStackAudit::InspectEventSource(*Fixture, Fixture->GetEmitterHandles()[1].GetId(), CrossEvent)->GetObjectField(TEXT("compiled_contract"));
		Test.TestTrue(TEXT("Completed current sender dataset is restored"), RestoredContract->GetBoolField(TEXT("sender_dataset_verified")));
		if (!CheckEmitterSystemPaging(Test, *Fixture, Dispatch)) return false;
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
		if (!Test.TestTrue(TEXT("Save opt-in transport fixture"), UPackage::SavePackage(Package, Fixture, *Filename, Save))) return false;
		if (!CheckPersistedValidatorPreservation(Test, *Fixture, Filename)) return false;
		const FString Discovery = FString::Printf(TEXT("{\"asset_path\":\"%s\",\"stage_script_path\":\"%s\",\"scope\":\"positive_transport_fixture_not_complete_dataflow_certificate\"}"), *Fixture->GetPathName(), *Fixture->GetEmitterHandles()[0].GetEmitterData()->UpdateScriptProps.Script->GetPathName());
		Test.TestTrue(TEXT("Transport fixture discovery receipt written"), FFileHelper::SaveStringToFile(Discovery, *(Project / TEXT("Saved/DataflowTransportFixture.json"))));
		Test.AddInfo(TEXT("Persisted isolated fixture: ") + Fixture->GetPathName());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraStackAuditTest, "VFXForge.Niagara.StackAudit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraStackAuditTest::RunTest(const FString& Parameters)
{
	if (!CheckCompilerStaticSelectors(*this)) return false;
	if (!CheckCallerStaticSelectors(*this)) return false;
	{
		auto* BudgetStage = NewObject<UNiagaraScript>(GetTransientPackage());
		BudgetStage->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
		auto* BudgetSource = NewObject<UNiagaraScriptSource>(BudgetStage); BudgetStage->SetLatestSource(BudgetSource);
		auto* BudgetGraph = NewObject<UNiagaraGraph>(BudgetSource); BudgetSource->NodeGraph = BudgetGraph;
		BudgetGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* BudgetOutput = NewObject<UNiagaraNodeOutput>(BudgetGraph); BudgetGraph->AddNode(BudgetOutput); BudgetOutput->CreateNewGuid();
		BudgetOutput->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
		BudgetOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); BudgetOutput->AllocateDefaultPins();
		auto* BudgetInput = NewObject<UNiagaraNodeInput>(BudgetGraph); BudgetGraph->AddNode(BudgetInput); BudgetInput->CreateNewGuid();
		BudgetInput->CreatePin(EGPD_Output, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetParameterMapDef().GetScriptStruct(), TEXT("Map"));
		BudgetInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BudgetOutput)));
		for (int32 Index = 0; Index < 4097; ++Index)
		{
			auto* Disconnected = NewObject<UNiagaraNodeReroute>(BudgetGraph);
			BudgetGraph->AddNode(Disconnected); Disconnected->CreateNewGuid(); Disconnected->AllocateDefaultPins();
		}
		const FGuid BudgetRevision = BudgetGraph->GetChangeID();
		const bool BudgetDirty = BudgetStage->GetOutermost()->IsDirty();
		auto BudgetArgs = MakeShared<FJsonObject>(); BudgetArgs->SetStringField(TEXT("script_path"), BudgetStage->GetPathName());
		TSharedPtr<FJsonObject> BudgetResult;
		if (!TestTrue(TEXT("Disconnected node budget returns bounded read-only receipt"), VFXForgeNiagaraStackAudit::Validate(BudgetArgs, BudgetResult))) return false;
		const auto BudgetHistory = BudgetResult->GetObjectField(TEXT("parameter_map_history"));
		TestFalse(TEXT("Oversize disconnected graph never reaches native history"), BudgetHistory->GetBoolField(TEXT("preflight_passed")));
		TestEqual(TEXT("Disconnected nodes consume the original4096-node budget"), BudgetHistory->GetStringField(TEXT("limitation")), FString(TEXT("graph_budget_exceeded")));
		TestFalse(TEXT("Oversize disconnected graph has no native read array"), BudgetHistory->HasField(TEXT("reads")));
		TestEqual(TEXT("Budget refusal preserves graph revision"), BudgetGraph->GetChangeID(), BudgetRevision);
		TestEqual(TEXT("Budget refusal preserves dirty state"), BudgetStage->GetOutermost()->IsDirty(), BudgetDirty);
	}
	{
		auto* Graph = NewObject<UNiagaraGraph>(GetTransientPackage()); Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* Root = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(Root); Root->CreateNewGuid();
		const auto Float = FNiagaraTypeDefinition::GetFloatDef();
		const auto FloatPin = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Float);
		auto* Default = Root->CreatePin(EGPD_Input, FloatPin, TEXT("Default"));
		auto* Metadata = NewObject<UNiagaraScriptVariable>(Graph); Metadata->DefaultMode = ENiagaraDefaultMode::Custom;
		Metadata->Variable = FNiagaraVariable(Float, TEXT("Particles.CustomProbe"));
		auto MakeOp = [&]()
		{
			auto* Op = NewObject<UNiagaraNodeOp>(Graph); Graph->AddNode(Op); Op->CreateNewGuid(); Op->OpName = TEXT("Numeric::Add"); Op->AllocateDefaultPins();
			for (auto* Pin : Op->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = FloatPin;
			Op->Pins[0]->DefaultValue = TEXT("2.5"); Op->Pins[1]->DefaultValue = TEXT("3.5"); return Op;
		};
		auto* Add = MakeOp(); Add->Pins[2]->MakeLinkTo(Default);
		auto Check = [&]() { return VFXForgeNiagaraStackAudit::InspectCustomDefault(Metadata->Variable, Default, Metadata); };
		auto Report = Check();
		TestTrue(TEXT("Custom Add literal dependency graph resolves"), Report->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Both literal leaves reported"), Report->GetArrayField(TEXT("literal_dependencies")).Num(), 2);
		TestFalse(TEXT("Custom dependencies do not certify read precedence"), Report->GetBoolField(TEXT("whole_source_chain_verified")));
		TestFalse(TEXT("Custom graph not evaluated as runtime value"), Report->GetBoolField(TEXT("runtime_value_verified")));
		Add->OpName = TEXT("Numeric::Mul"); TestTrue(TEXT("Native Multiply dependency contract resolves"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
		Add->OpName = TEXT("Numeric::Div"); TestFalse(TEXT("Unsupported op not silently evaluated"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Add->OpName = TEXT("Numeric::Add");
		Add->Pins[0]->DefaultValue = TEXT("nan"); TestFalse(TEXT("Non-finite custom leaf refused"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Add->Pins[0]->DefaultValue = TEXT("2.5");
		Add->Pins[0]->bDefaultValueIsIgnored = true; TestFalse(TEXT("Ignored custom leaf not guessed"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Add->Pins[0]->bDefaultValueIsIgnored = false;
		Add->Pins[0]->PinName = TEXT("Wrong"); TestFalse(TEXT("Operation pin contract checked"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Add->Pins[0]->PinName = TEXT("A");
		Add->Pins[0]->PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetIntDef());
		TestFalse(TEXT("Custom implicit type conversions not guessed"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Add->Pins[0]->PinType = FloatPin;
		Add->Pins[2]->MakeLinkTo(Add->Pins[0]); TestEqual(TEXT("Custom cycle bounded before traversal"), Check()->GetStringField(TEXT("limitation")), FString(TEXT("custom_dependency_cycle"))); Add->Pins[0]->BreakAllPinLinks();
		auto* Shared = MakeOp(); Shared->Pins[2]->MakeLinkTo(Add->Pins[0]); Shared->Pins[2]->MakeLinkTo(Add->Pins[1]);
		TestTrue(TEXT("Reused pure dependency is not a cycle"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
		auto* Extra = MakeOp(); Extra->Pins[2]->MakeLinkTo(Add->Pins[0]); TestFalse(TEXT("Multiple source links refused"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Extra->Pins[2]->BreakAllPinLinks();
		Default->BreakAllPinLinks();
		auto* Knot = NewObject<UNiagaraNodeReroute>(Graph); Graph->AddNode(Knot); Knot->CreateNewGuid(); Knot->AllocateDefaultPins(); for (auto* Pin : Knot->Pins) Pin->PinType = FloatPin;
		Add->Pins[2]->MakeLinkTo(Knot->Pins[0]); Knot->Pins[1]->MakeLinkTo(Default);
		TestTrue(TEXT("Native reroute preserves custom dependency"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
		Knot->Pins[0]->BreakAllPinLinks(); TestFalse(TEXT("Dangling reroute ignored default refused"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
		Default->BreakAllPinLinks(); Add->Pins[2]->MakeLinkTo(Default);
		auto* Parameter = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(Parameter); Parameter->CreateNewGuid();
		Parameter->Input = FNiagaraVariable(Float, TEXT("ParameterNotLiteral")); Parameter->Usage = ENiagaraInputNodeUsage::Parameter; Parameter->Input.SetValue(2.0f); Parameter->AllocateDefaultPins();
		Default->BreakAllPinLinks(); Parameter->Pins[0]->MakeLinkTo(Default);
		TestEqual(TEXT("Parameter data storage is not a literal source"), Check()->GetStringField(TEXT("limitation")), FString(TEXT("custom_function_input_optional_autobind_or_context_unsupported")));
		// Two calls of one native float function must inspect each caller's input,
		// never reuse inner-pin evidence from the first call.
		auto* Function = NewObject<UNiagaraScript>(GetTransientPackage()); Function->SetUsage(ENiagaraScriptUsage::Function);
		auto* FunctionSource = NewObject<UNiagaraScriptSource>(Function); Function->SetLatestSource(FunctionSource);
		auto* Body = NewObject<UNiagaraGraph>(FunctionSource); FunctionSource->NodeGraph = Body; Body->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* Argument = NewObject<UNiagaraNodeInput>(Body); Body->AddNode(Argument); Argument->CreateNewGuid();
		Argument->Usage = ENiagaraInputNodeUsage::Parameter; Argument->Input = FNiagaraVariable(Float, TEXT("Value")); Argument->AllocateDefaultPins();
		auto* Output = NewObject<UNiagaraNodeOutput>(Body); Body->AddNode(Output); Output->CreateNewGuid(); Output->SetUsage(ENiagaraScriptUsage::Function);
		Output->Outputs.Add(FNiagaraVariable(Float, TEXT("Result"))); Output->AllocateDefaultPins(); Argument->Pins[0]->MakeLinkTo(Output->Pins[0]);
		auto MakeCall = [&]()
		{
			auto* Call = NewObject<UNiagaraNodeFunctionCall>(Graph); Graph->AddNode(Call); Call->CreateNewGuid(); Call->FunctionScript = Function; Call->AllocateDefaultPins();
			return Call;
		};
		auto* First = MakeCall(); auto* Second = MakeCall();
		if (!TestEqual(TEXT("Native function caller float input/output pins"), First->Pins.Num(), 2)
			|| !TestEqual(TEXT("Second native function caller pins"), Second->Pins.Num(), 2)) return false;
		First->Pins[0]->DefaultValue = TEXT("4.0"); Second->Pins[0]->DefaultValue = TEXT("5.0");
		Default->BreakAllPinLinks(); Add->Pins[0]->BreakAllPinLinks(); Add->Pins[1]->BreakAllPinLinks();
		First->Pins[1]->MakeLinkTo(Add->Pins[0]); Second->Pins[1]->MakeLinkTo(Add->Pins[1]); Add->Pins[2]->MakeLinkTo(Default);
		Report = Check(); TestTrue(TEXT("Reused float function resolved per caller"), Report->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Both function boundaries reported"), Report->GetArrayField(TEXT("function_dependencies")).Num(), 2);
		Second->Pins[0]->DefaultValue = TEXT("invalid"); TestFalse(TEXT("Second caller invalid literal cannot borrow first caller proof"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Second->Pins[0]->DefaultValue = TEXT("5.0");
		Argument->ExposureOptions.bCanAutoBind = true; TestFalse(TEXT("Function auto-binding not guessed"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Argument->ExposureOptions.bCanAutoBind = false;
		Argument->ExposureOptions.bRequired = false; TestFalse(TEXT("Optional function default not guessed"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Argument->ExposureOptions.bRequired = true;
		Second->Pins[0]->PinName = TEXT("Unknown"); TestFalse(TEXT("Caller name mismatch refused"), Check()->GetBoolField(TEXT("custom_dependencies_verified"))); Second->Pins[0]->PinName = TEXT("Value");
		auto* Disconnected = NewObject<UNiagaraNodeReroute>(Body); Body->AddNode(Disconnected); Disconnected->CreateNewGuid(); Disconnected->AllocateDefaultPins();
		for (auto* Pin : Disconnected->Pins) Pin->PinType = FloatPin;
		Disconnected->Pins[1]->MakeLinkTo(Disconnected->Pins[0]);
		TestEqual(TEXT("Disconnected function body cycle refused before traversal"), Check()->GetStringField(TEXT("limitation")), FString(TEXT("custom_function_graph_cycle_invalid_or_over_budget")));
		Disconnected->Pins[0]->BreakAllPinLinks(); Body->RemoveNode(Disconnected);
		TestTrue(TEXT("Function proof restores after cycle removed"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
		TestFalse(TEXT("Function dependencies do not certify source priority"), Check()->GetBoolField(TEXT("whole_source_chain_verified")));
		First->Pins[1]->BreakAllPinLinks(); Second->Pins[1]->BreakAllPinLinks(); Add->Pins[0]->DefaultValue = TEXT("2.5"); Add->Pins[1]->DefaultValue = TEXT("3.5");
		Default->BreakAllPinLinks(); Add->Pins[2]->MakeLinkTo(Default);
		for (int32 Index = 0; Index < 35; ++Index)
		{
			auto* DepthKnot = NewObject<UNiagaraNodeReroute>(Graph); Graph->AddNode(DepthKnot); DepthKnot->CreateNewGuid(); DepthKnot->AllocateDefaultPins(); for (auto* Pin : DepthKnot->Pins) Pin->PinType = FloatPin;
			auto* Previous = Default->LinkedTo[0]; Default->BreakAllPinLinks(); Previous->MakeLinkTo(DepthKnot->Pins[0]); DepthKnot->Pins[1]->MakeLinkTo(Default);
		}
		TestEqual(TEXT("Custom depth limit cannot be bypassed by reroutes"), Check()->GetStringField(TEXT("limitation")), FString(TEXT("custom_dependency_budget_exceeded")));
		Default->BreakAllPinLinks(); Add->Pins[2]->MakeLinkTo(Default);
		const auto Revision = Graph->GetChangeID(); const bool Dirty = Graph->GetOutermost()->IsDirty();
		Check(); TestEqual(TEXT("Custom resolver preserves revision"), Graph->GetChangeID(), Revision); TestEqual(TEXT("Custom resolver preserves dirty state"), Graph->GetOutermost()->IsDirty(), Dirty);
		Metadata->DefaultMode = ENiagaraDefaultMode::Binding; TestFalse(TEXT("Custom adapter never accepts Binding metadata"), Check()->GetBoolField(TEXT("custom_dependencies_verified")));
	}
	{
		const auto Float = FNiagaraTypeDefinition::GetFloatDef();
		const FNiagaraVariable Source(Float, TEXT("Particles.Age"));
		auto Check = [&](const TCHAR* Name, const TArray<FNiagaraVariable>& Variables)
		{ return VFXForgeNiagaraStackAudit::InspectTemporalAlias(FNiagaraVariable(Float, Name), Variables, ENiagaraScriptUsage::ParticleUpdateScript); };
		for (const TCHAR* Name : {TEXT("Particles.Initial.Age"), TEXT("Particles.Previous.Age"), TEXT("Particles.pReViOuS.Age")})
		{
			const auto Report = Check(Name, {Source});
			TestTrue(TEXT("Temporal native alias recognized"), Report->GetBoolField(TEXT("temporal_alias_mapping_verified")));
			TestEqual(TEXT("Temporal source retains exact namespace"), Report->GetStringField(TEXT("source_variable")), FString(TEXT("Particles.Age")));
			TestTrue(TEXT("Exact typed temporal source observed"), Report->GetBoolField(TEXT("typed_source_observed_in_history")));
			TestFalse(TEXT("History presence is not initialization or source precedence proof"), Report->GetBoolField(TEXT("whole_source_chain_verified")));
		}
		for (const TCHAR* Name : {TEXT("Previous.Age"), TEXT("Particles.Previous"), TEXT("Particles.PreviousAge"), TEXT("Particles.InitialAge")})
			TestFalse(TEXT("Only intermediate whole namespace segments are temporal"), Check(Name, {Source})->GetBoolField(TEXT("temporal_alias_mapping_verified")));
		TestEqual(TEXT("Missing local history source remains cross-usage unresolved"), Check(TEXT("Particles.Initial.Age"), {})->GetStringField(TEXT("limitation")), FString(TEXT("temporal_source_not_in_this_history_cross_usage_unresolved")));
		TestEqual(TEXT("Same name wrong type is not source proof"), Check(TEXT("Particles.Previous.Age"), {FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), TEXT("Particles.Age"))})->GetStringField(TEXT("limitation")), FString(TEXT("temporal_source_type_requires_native_conversion_check")));
		TestEqual(TEXT("Duplicate temporal sources not silently selected"), Check(TEXT("Particles.Previous.Age"), {Source, Source})->GetStringField(TEXT("limitation")), FString(TEXT("temporal_source_identity_ambiguous")));
		TestFalse(TEXT("Mixed Initial/Previous requires translator context"), Check(TEXT("Particles.Initial.Previous.Age"), {})->GetBoolField(TEXT("temporal_alias_mapping_verified")));
		const auto Nested = Check(TEXT("Particles.Previous.Previous.Age"), {});
		TestEqual(TEXT("Native mapping removes first segment only"), Nested->GetStringField(TEXT("source_variable")), FString(TEXT("Particles.Previous.Age")));
		TArray<FNiagaraVariable> Oversize; Oversize.Init(Source, 4097);
		TestEqual(TEXT("Temporal history budget enforced"), Check(TEXT("Particles.Previous.Age"), Oversize)->GetStringField(TEXT("limitation")), FString(TEXT("temporal_history_variable_budget_exceeded")));
	}
	{
		auto Field = [](const TCHAR* Name, const TCHAR* Type)
		{
			auto Object = MakeShared<FJsonObject>(); Object->SetStringField(TEXT("variable"), Name); Object->SetStringField(TEXT("type"), Type);
			return MakeShared<FJsonValueObject>(Object);
		};
		const TArray<TSharedPtr<FJsonValue>> Sender = { Field(TEXT("Position"), TEXT("Vector")), Field(TEXT("Age"), TEXT("Float")) };
		auto Receiver = Sender;
		auto Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestTrue(TEXT("Exact ordered event field match"), Report->GetBoolField(TEXT("exact_ordered_layout_match")));
		TestFalse(TEXT("Equal layouts do not prove runtime event delivery"), Report->GetBoolField(TEXT("runtime_delivery_verified")));
		Receiver.Swap(0, 1); Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestFalse(TEXT("Reordered event fields detected"), Report->GetBoolField(TEXT("exact_ordered_layout_match")));
		TestEqual(TEXT("Both reordered slots reported"), Report->GetArrayField(TEXT("differences")).Num(), 2);
		Receiver = Sender; Receiver[1] = Field(TEXT("Age"), TEXT("Int"));
		Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestEqual(TEXT("Type mismatch has exact reason"), Report->GetArrayField(TEXT("differences"))[0]->AsObject()->GetStringField(TEXT("reason")), FString(TEXT("field_type_differs")));
		Receiver.Pop(); Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestEqual(TEXT("Missing receiver slot reported"), Report->GetArrayField(TEXT("differences"))[0]->AsObject()->GetStringField(TEXT("reason")), FString(TEXT("sender_field_without_receiver_slot")));
		Receiver = Sender; Receiver.Add(Field(TEXT("Colour"), TEXT("Color")));
		Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestEqual(TEXT("Extra receiver slot reported"), Report->GetArrayField(TEXT("differences"))[0]->AsObject()->GetStringField(TEXT("reason")), FString(TEXT("receiver_field_without_sender_slot")));
		Receiver[0] = MakeShared<FJsonValueNull>(); Report = VFXForgeNiagaraStackAudit::CompareEventPayload(Sender, Receiver);
		TestFalse(TEXT("Malformed field identity cannot certify layout"), Report->GetBoolField(TEXT("exact_ordered_layout_match")));
		TestFalse(TEXT("Layout mismatch does not infer native mapping incompatibility"), Report->GetBoolField(TEXT("native_mapping_compatibility_verified")));
		const TArray<TSharedPtr<FJsonValue>> ScalarFields = {Field(TEXT("Age"), TEXT("NiagaraFloat")), Field(TEXT("Alive"), TEXT("NiagaraBool"))};
		const FString ReadTranslation = TEXT("void ReadDataSets(inout FSimulationContext Context)\n{\nContext.EventsRead.Age = InputDataNoadvanceFloat(1, 0);\nContext.EventsRead.Alive = InputDataNoadvanceBool(1, 0);\n}\n");
		auto Registers = VFXForgeNiagaraStackAudit::InspectEventRegisters(ReadTranslation, TEXT("Events"), ScalarFields, true, 1);
		TestTrue(TEXT("Retained CPU read translation proves float/int slots separately"), Registers->GetBoolField(TEXT("register_layout_verified")));
		TestEqual(TEXT("Native bool uses int component bank"), Registers->GetArrayField(TEXT("component_registers"))[1]->AsObject()->GetStringField(TEXT("buffer")), FString(TEXT("int32")));
		TestFalse(TEXT("Generated register proof never implies VM execution"), Registers->GetBoolField(TEXT("vm_execution_verified")));
		TestFalse(TEXT("Missing translation never triggers implicit compile or proof"), VFXForgeNiagaraStackAudit::InspectEventRegisters(TEXT(""), TEXT("Events"), ScalarFields, true, 1)->GetBoolField(TEXT("register_layout_verified")));
		TestFalse(TEXT("Wrong event slot cannot certify registers"), VFXForgeNiagaraStackAudit::InspectEventRegisters(ReadTranslation, TEXT("Events"), ScalarFields, true, 2)->GetBoolField(TEXT("register_layout_verified")));
		TestFalse(TEXT("Duplicate native function identity refused"), VFXForgeNiagaraStackAudit::InspectEventRegisters(ReadTranslation + ReadTranslation, TEXT("Events"), ScalarFields, true, 1)->GetBoolField(TEXT("register_layout_verified")));
		FString ExtraRead = ReadTranslation.Replace(TEXT("}\n"), TEXT("Context.EventsRead.Hidden = InputDataNoadvanceFloat(1, 1);\n}\n"));
		TestFalse(TEXT("Matching subset does not hide extra compiled reads"), VFXForgeNiagaraStackAudit::InspectEventRegisters(ExtraRead, TEXT("Events"), ScalarFields, true, 1)->GetBoolField(TEXT("register_layout_verified")));
		const FString WriteTranslation = TEXT("void WriteDataSets(inout FSimulationContext Context)\n{\n{\nOutputDataFloat(1, 0, TmpWriteIndex, Context.EventsWrite.Age);\nOutputDataBool(1, 0, TmpWriteIndex, Context.EventsWrite.Alive);\n}\n}\n");
		TestTrue(TEXT("Retained CPU sender component slots verified"), VFXForgeNiagaraStackAudit::InspectEventRegisters(WriteTranslation, TEXT("Events"), ScalarFields, false, 1)->GetBoolField(TEXT("register_layout_verified")));
	}
	{
		auto* Graph = NewObject<UNiagaraGraph>(GetTransientPackage()); Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* Node = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(Node); Node->CreateNewGuid();
		auto* Metadata = NewObject<UNiagaraScriptVariable>(Graph); Metadata->DefaultMode = ENiagaraDefaultMode::Value;
		auto Check = [&](const FNiagaraTypeDefinition& Type, const FString& Text)
		{
			Metadata->Variable = FNiagaraVariable(Type, TEXT("Particles.DefaultProbe"));
			auto* Pin = Node->CreatePin(EGPD_Input, UEdGraphSchema_Niagara::PinCategoryType, Type.GetScriptStruct(), TEXT("Default")); Pin->DefaultValue = Text;
			const bool Verified = VFXForgeNiagaraStackAudit::InspectScalarDefault(Metadata->Variable, Pin, Metadata)->GetBoolField(TEXT("value_default_verified"));
			Node->RemovePin(Pin); return Verified;
		};
		TestTrue(TEXT("Finite scalar float Value candidate"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("2.5")));
		TestFalse(TEXT("NaN is not a scalar default proof"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("nan")));
		TestTrue(TEXT("Signed int32 lower limit"), Check(FNiagaraTypeDefinition::GetIntDef(), TEXT("-2147483648")));
		TestFalse(TEXT("Overflow does not silently clamp"), Check(FNiagaraTypeDefinition::GetIntDef(), TEXT("2147483648")));
		TestFalse(TEXT("Fraction cannot be an int default proof"), Check(FNiagaraTypeDefinition::GetIntDef(), TEXT("1.5")));
		TestFalse(TEXT("Trailing junk is not parsed as int"), Check(FNiagaraTypeDefinition::GetIntDef(), TEXT("12oops")));
		TestTrue(TEXT("Canonical bool literal"), Check(FNiagaraTypeDefinition::GetBoolDef(), TEXT("true")));
		TestFalse(TEXT("Unknown bool literal not replaced with false"), Check(FNiagaraTypeDefinition::GetBoolDef(), TEXT("maybe")));
		TestTrue(TEXT("Scientific finite float literal"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("-2.5e-3")));
		TestFalse(TEXT("Incomplete exponent rejected"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("2e+")));
		TestFalse(TEXT("Float overflow rejected"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("1e99")));
		TestTrue(TEXT("Native vector2 labelled format"), Check(FNiagaraTypeDefinition::GetVec2Def(), TEXT("(X=1.000, Y=-2.000)")));
		TestFalse(TEXT("Vector2 missing component is not zero default"), Check(FNiagaraTypeDefinition::GetVec2Def(), TEXT("(X=1.0)")));
		TestTrue(TEXT("Native vector3 CSV format"), Check(FNiagaraTypeDefinition::GetVec3Def(), TEXT("1.0,-2.0,3.0")));
		TestFalse(TEXT("Vector3 empty component rejected"), Check(FNiagaraTypeDefinition::GetVec3Def(), TEXT("1,,3")));
		TestFalse(TEXT("Vector3 extra component rejected"), Check(FNiagaraTypeDefinition::GetVec3Def(), TEXT("1,2,3,4")));
		TestFalse(TEXT("Vector3 NaN not silently replaced"), Check(FNiagaraTypeDefinition::GetVec3Def(), TEXT("1,nan,3")));
		TestFalse(TEXT("Vector3 labelled format not guessed"), Check(FNiagaraTypeDefinition::GetVec3Def(), TEXT("X=1,Y=2,Z=3")));
		TestTrue(TEXT("Native vector4 CSV format"), Check(FNiagaraTypeDefinition::GetVec4Def(), TEXT("1,2,3,4")));
		TestFalse(TEXT("Vector4 missing component rejected"), Check(FNiagaraTypeDefinition::GetVec4Def(), TEXT("1,2,3")));
		TestTrue(TEXT("Native linear colour format with HDR component"), Check(FNiagaraTypeDefinition::GetColorDef(), TEXT("(R=2.000000,G=0.500000,B=0.250000,A=1.000000)")));
		TestFalse(TEXT("Colour missing alpha not inferred"), Check(FNiagaraTypeDefinition::GetColorDef(), TEXT("(R=1,G=1,B=1)")));
		TestFalse(TEXT("Colour repeated component rejected"), Check(FNiagaraTypeDefinition::GetColorDef(), TEXT("(R=1,G=1,B=1,B=1)")));
		TestFalse(TEXT("Colour non-finite component rejected"), Check(FNiagaraTypeDefinition::GetColorDef(), TEXT("(R=inf,G=1,B=1,A=1)")));
		TestFalse(TEXT("Colour trailing junk rejected"), Check(FNiagaraTypeDefinition::GetColorDef(), TEXT("(R=1,G=1,B=1,A=1)junk")));
		Metadata->DefaultMode = ENiagaraDefaultMode::Binding;
		TestFalse(TEXT("Binding is never certified as Value"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("2.5")));
		Metadata->DefaultMode = ENiagaraDefaultMode::FailIfPreviouslyNotSet;
		TestFalse(TEXT("Required previous write never certified as Value"), Check(FNiagaraTypeDefinition::GetFloatDef(), TEXT("2.5")));
	}
	{
		const auto Global = FNiagaraGlobalParameters::GetVariables()[0];
		auto Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(Global, ENiagaraScriptUsage::SystemUpdateScript, false);
		TestTrue(TEXT("Engine global matched native buffer in system context"), Provider->GetBoolField(TEXT("provider_declaration_verified")));
		TestFalse(TEXT("Native provider declaration does not prove runtime value"), Provider->GetBoolField(TEXT("runtime_value_verified")));
		Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(Global, ENiagaraScriptUsage::Function, false);
		TestFalse(TEXT("Engine provider not guessed for standalone function"), Provider->GetBoolField(TEXT("provider_declaration_verified")));
		const auto EmitterVariable = FNiagaraEmitterParameters::GetVariables()[0];
		Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(EmitterVariable, ENiagaraScriptUsage::ParticleUpdateScript, true);
		TestTrue(TEXT("Emitter buffer available in identified particle context"), Provider->GetBoolField(TEXT("provider_declaration_verified")));
		Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(EmitterVariable, ENiagaraScriptUsage::SystemUpdateScript, false);
		TestFalse(TEXT("Emitter provider not inferred in system-only context"), Provider->GetBoolField(TEXT("provider_declaration_verified")));
		Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Engine.NoSuchProvider")), ENiagaraScriptUsage::ParticleUpdateScript, true);
		TestFalse(TEXT("Engine prefix alone never proves a provider"), Provider->GetBoolField(TEXT("provider_declaration_verified")));
	}
	// Opt-in transport fixture: never persist from routine test runs or unmarked projects.
	const FFixtureRpc Dispatch = [](FVFXForgeMcpServer& Server, const FString& Body, const TMap<FString, TArray<FString>>& Headers, bool& Notification, FString& Session)
	{ return Server.HandleJsonRpcRequest(Body, Headers, Notification, Session); };
	if (!CheckTransportFixture(*this, Dispatch)) return false;
	{
		auto* ContextSystem = NewObject<UNiagaraSystem>(GetTransientPackage());
		auto* ContextEmitter = NewObject<UNiagaraEmitter>(ContextSystem); ContextEmitter->CheckVersionDataAvailable();
		FNiagaraEmitterHandle Handle(*ContextEmitter, ContextEmitter->GetExposedVersion().VersionGuid);
		ContextSystem->AddEmitterHandleDirect(Handle);
		FNiagaraEventScriptProperties Event;
		Event.Script = NewObject<UNiagaraScript>(ContextEmitter); Event.SourceEventName = TEXT("Collision");
		Event.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
		auto Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, Handle.GetId(), Event);
		TestTrue(TEXT("Zero event source means self, not missing source"), Receipt->GetBoolField(TEXT("self_source_default")));
		TestEqual(TEXT("Self source resolves exact handle"), Receipt->GetStringField(TEXT("source_emitter_handle_id")), Handle.GetId().ToString());
		TestFalse(TEXT("Existing source never proves event payload"), Receipt->GetBoolField(TEXT("event_payload_and_timing_verified")));
		TestEqual(TEXT("Native self source is not a proven violation"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("unknown")));
		Event.Script->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
		Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, Handle.GetId(), Event);
		TestEqual(TEXT("Event stage mismatch proven"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Event.Script->SetUsage(ENiagaraScriptUsage::ParticleEventScript);
		Event.SourceEmitterID = FGuid::NewGuid();
		Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, Handle.GetId(), Event);
		TestEqual(TEXT("Missing explicit source proven in system context"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Event.SourceEmitterID.Invalidate(); Event.SourceEventName = NAME_None;
		Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, Handle.GetId(), Event);
		TestEqual(TEXT("Empty event name is not accepted"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Event.SourceEventName = TEXT("Collision"); Event.Script = nullptr;
		Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, Handle.GetId(), Event);
		TestEqual(TEXT("Missing event script proven"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		Receipt = VFXForgeNiagaraStackAudit::InspectEventSource(*ContextSystem, FGuid::NewGuid(), Event);
		TestEqual(TEXT("Unknown consumer does not produce false proof"), Receipt->GetStringField(TEXT("classification")), FString(TEXT("unknown")));
		auto* Ribbon = NewObject<UNiagaraRibbonRendererProperties>(ContextEmitter);
		const bool DirtyBefore = Ribbon->GetOutermost()->IsDirty();
		auto RendererReceipt = VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon);
		TestEqual(TEXT("Ribbon attributes alone are not proof of missing RibbonID"), RendererReceipt->GetStringField(TEXT("classification")), FString(TEXT("unknown")));
		TestFalse(TEXT("Cached renderer bindings do not certify fallback"), RendererReceipt->GetBoolField(TEXT("dataset_and_fallback_verified")));
		TestTrue(TEXT("Renderer reports required and optional declarations separately"), RendererReceipt->HasField(TEXT("required_attributes")) && RendererReceipt->HasField(TEXT("optional_attributes")));
		TestEqual(TEXT("Renderer inspection is read-only"), Ribbon->GetOutermost()->IsDirty(), DirtyBefore);
		FNiagaraDataSetCompiledData Dataset; Dataset.SimTarget = ENiagaraSimTarget::CPUSim;
		Dataset.Variables.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Ribbon->NormalizedAgeBinding.GetDataSetBindableVariable().GetName()));
		TestFalse(TEXT("Ribbon metadata without component layout cannot certify fallback"), VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon, &Dataset)->GetObjectField(TEXT("ribbon_fallback"))->GetBoolField(TEXT("verified")));
		Dataset.BuildLayout();
		RendererReceipt = VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon, &Dataset);
		auto Fallback = RendererReceipt->GetObjectField(TEXT("ribbon_fallback"));
		TestTrue(TEXT("CPU ribbon fallback adapter evaluated against supplied fixture"), Fallback->GetBoolField(TEXT("verified")));
		TestEqual(TEXT("Missing ribbon ID uses native single ribbon mode"), Fallback->GetStringField(TEXT("identity_mode")), FString(TEXT("single_ribbon")));
		TestEqual(TEXT("CPU native normalized age order fallback"), Fallback->GetStringField(TEXT("link_order_source")), FString(TEXT("normalized_age_float_fallback")));
		Dataset.Variables.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), TEXT("UniqueID"))); Ribbon->bLinkOrderUseUniqueID = true;
		Dataset.BuildLayout();
		Fallback = VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon, &Dataset)->GetObjectField(TEXT("ribbon_fallback"));
		TestEqual(TEXT("Native unique ID priority before normalized age"), Fallback->GetStringField(TEXT("link_order_source")), FString(TEXT("unique_id_int_fallback")));
		Dataset.VariableLayouts.Reset();
		TestFalse(TEXT("Ribbon stale component layout cannot borrow matching variable names"), VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon, &Dataset)->GetObjectField(TEXT("ribbon_fallback"))->GetBoolField(TEXT("verified")));
		Dataset.BuildLayout();
		Dataset.SimTarget = ENiagaraSimTarget::GPUComputeSim;
		TestFalse(TEXT("CPU fallback adapter cannot certify GPU renderer"), VFXForgeNiagaraStackAudit::InspectRenderer(*Ribbon, &Dataset)->GetObjectField(TEXT("ribbon_fallback"))->GetBoolField(TEXT("verified")));
		auto* Sprite = NewObject<UNiagaraSpriteRendererProperties>(ContextEmitter);
		FNiagaraDataSetCompiledData SpriteData; SpriteData.SimTarget = ENiagaraSimTarget::CPUSim;
		auto SpriteContract = [&]() { return VFXForgeNiagaraStackAudit::InspectRenderer(*Sprite, &SpriteData)->GetObjectField(TEXT("sprite_fallback")); };
		TestFalse(TEXT("Sprite missing current data cannot certify fallback"), VFXForgeNiagaraStackAudit::InspectRenderer(*Sprite)->GetObjectField(TEXT("sprite_fallback"))->GetBoolField(TEXT("verified")));
		const bool SpriteDirty = Sprite->GetOutermost()->IsDirty();
		auto SpriteReceipt = SpriteContract();
		TestTrue(TEXT("Missing optional Sprite size/color have native baseline fallback"), SpriteReceipt->GetBoolField(TEXT("verified")));
		TestEqual(TEXT("Sprite missing size uses native50 baseline"), SpriteReceipt->GetArrayField(TEXT("binding_checks"))[0]->AsObject()->GetArrayField(TEXT("baseline_fallback"))[0]->AsNumber(), 50.0);
		TestEqual(TEXT("Sprite missing color is informational not required violation"), SpriteReceipt->GetArrayField(TEXT("binding_checks"))[1]->AsObject()->GetStringField(TEXT("classification")), FString(TEXT("informational")));
		const TArray<const FNiagaraVariableAttributeBinding*> SpriteProfileBindings = {
			&Sprite->SpriteSizeBinding, &Sprite->ColorBinding, &Sprite->VelocityBinding, &Sprite->SpriteRotationBinding,
			&Sprite->UVScaleBinding, &Sprite->MaterialRandomBinding, &Sprite->CameraOffsetBinding, &Sprite->NormalizedAgeBinding,
			&Sprite->SubImageIndexBinding, &Sprite->DynamicMaterialBinding, &Sprite->DynamicMaterial1Binding,
			&Sprite->DynamicMaterial2Binding, &Sprite->DynamicMaterial3Binding };
		const TArray<int32> SpriteComponents = {2, 4, 3, 1, 2, 1, 1, 1, 1, 4, 4, 4, 4};
		const TArray<double> SpriteBaselineFirst = {50.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
		TestEqual(TEXT("Sprite constant baseline profile reports every supported binding"), SpriteReceipt->GetArrayField(TEXT("binding_checks")).Num(), SpriteProfileBindings.Num());
		for (int32 Index = 0; Index < SpriteProfileBindings.Num(); ++Index)
		{
			const auto Check = SpriteReceipt->GetArrayField(TEXT("binding_checks"))[Index]->AsObject();
			TestEqual(TEXT("Sprite baseline component count"), Check->GetArrayField(TEXT("baseline_fallback")).Num(), SpriteComponents[Index]);
			for (const auto& Component : Check->GetArrayField(TEXT("baseline_fallback")))
				TestEqual(TEXT("Sprite native constant baseline component"), Component->AsNumber(), SpriteBaselineFirst[Index]);
			SpriteData.Variables.Add(SpriteProfileBindings[Index]->GetDataSetBindableVariable());
		}
		SpriteData.BuildLayout();
		SpriteReceipt = SpriteContract(); TestTrue(TEXT("Sprite typed data uses native layout"), SpriteReceipt->GetBoolField(TEXT("verified")));
		for (int32 Index = 0; Index < SpriteProfileBindings.Num(); ++Index)
		{
			const auto Check = SpriteReceipt->GetArrayField(TEXT("binding_checks"))[Index]->AsObject();
			TestTrue(TEXT("Sprite binding typed layout verified individually"), Check->GetBoolField(TEXT("verified")));
			TestEqual(TEXT("Sprite binding component count agrees with native type"), Check->GetNumberField(TEXT("component_count")), static_cast<double>(SpriteComponents[Index]));
			TestEqual(TEXT("Sprite binding native dataset offset"), Check->GetNumberField(TEXT("dataset_offset")), static_cast<double>(SpriteData.VariableLayouts[Index].GetFloatComponentStart()));
			const auto OriginalType = SpriteData.Variables[Index].GetType();
			SpriteData.Variables[Index].SetType(FNiagaraTypeDefinition::GetIntDef()); SpriteData.BuildLayout();
			const auto WrongType = SpriteContract()->GetArrayField(TEXT("binding_checks"))[Index]->AsObject();
			TestFalse(TEXT("Each Sprite binding rejects wrong dataset type"), WrongType->GetBoolField(TEXT("verified")));
			TestEqual(TEXT("Optional wrong type remains warning not proven required violation"), WrongType->GetStringField(TEXT("classification")), FString(TEXT("warning")));
			SpriteData.Variables[Index].SetType(OriginalType); SpriteData.BuildLayout();
		}
		SpriteData.VariableLayouts.Reset();
		TestFalse(TEXT("Sprite present fields without compiled layouts are not fresh layout proof"), SpriteContract()->GetBoolField(TEXT("verified"))); SpriteData.BuildLayout();
		TestEqual(TEXT("Sprite size native component count"), SpriteReceipt->GetArrayField(TEXT("binding_checks"))[0]->AsObject()->GetNumberField(TEXT("component_count")), 2.0);
		TestFalse(TEXT("Sprite layout is not runtime uniform or visual proof"), SpriteReceipt->GetBoolField(TEXT("runtime_value_verified")));
		SpriteData.Variables[0].SetType(FNiagaraTypeDefinition::GetFloatDef()); SpriteData.BuildLayout();
		TestFalse(TEXT("Sprite size wrong dataset type is not silently accepted"), SpriteContract()->GetBoolField(TEXT("verified")));
		SpriteData.Variables[0].SetType(FNiagaraTypeDefinition::GetVec2Def()); SpriteData.BuildLayout();
		const auto DuplicateSpriteSize = SpriteData.Variables[0];
		SpriteData.Variables.Add(DuplicateSpriteSize); SpriteData.BuildLayout();
		TestFalse(TEXT("Sprite duplicate dataset name does not select first match"), SpriteContract()->GetBoolField(TEXT("verified")));
		SpriteData.Variables.Pop(); SpriteData.BuildLayout(); SpriteData.SimTarget = ENiagaraSimTarget::GPUComputeSim;
		TestFalse(TEXT("CPU Sprite profile cannot certify GPU"), SpriteContract()->GetBoolField(TEXT("verified"))); SpriteData.SimTarget = ENiagaraSimTarget::CPUSim;
		Sprite->SourceMode = ENiagaraRendererSourceDataMode::Emitter;
		TestFalse(TEXT("Particle Sprite profile cannot certify emitter source"), SpriteContract()->GetBoolField(TEXT("verified")));
		TestEqual(TEXT("Sprite inspector preserves dirty state"), Sprite->GetOutermost()->IsDirty(), SpriteDirty);
		FNiagaraVariable UserValue(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Probe"));
		ContextSystem->GetExposedParameters().AddParameter(UserValue);
		auto External = VFXForgeNiagaraStackAudit::InspectExternalDeclaration(ContextSystem, UserValue);
		TestTrue(TEXT("User provider matches exact declaration and type"), External->GetBoolField(TEXT("declaration_verified")));
		TestFalse(TEXT("User declaration is not live value proof"), External->GetBoolField(TEXT("runtime_value_verified")));
		External = VFXForgeNiagaraStackAudit::InspectExternalDeclaration(ContextSystem, FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(), TEXT("User.Probe")));
		TestEqual(TEXT("User type mismatch is proven declaration violation"), External->GetStringField(TEXT("classification")), FString(TEXT("proven_violation")));
		TestFalse(TEXT("User without system context not accepted"), VFXForgeNiagaraStackAudit::InspectExternalDeclaration(nullptr, UserValue)->GetBoolField(TEXT("declaration_verified")));
		TestFalse(TEXT("Engine namespace alone not accepted"), VFXForgeNiagaraStackAudit::InspectExternalDeclaration(ContextSystem, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Engine.NotARealProvider")))->GetBoolField(TEXT("declaration_verified")));
		const auto& EngineConstants = FNiagaraConstants::GetEngineConstants();
		if (TestTrue(TEXT("Native engine registry is populated"), !EngineConstants.IsEmpty()))
			TestTrue(TEXT("Actual engine constant declaration verified"), VFXForgeNiagaraStackAudit::InspectExternalDeclaration(ContextSystem, EngineConstants[0])->GetBoolField(TEXT("declaration_verified")));
	}
	{
		auto* NativeStage = NewObject<UNiagaraScript>(GetTransientPackage());
		// Script-variable defaults belong to a standalone module graph. Native
		// PostLoad_ManageScriptVariables deliberately removes them from top-level graphs.
		NativeStage->SetUsage(ENiagaraScriptUsage::Module); NativeStage->CheckVersionDataAvailable();
		auto* NativeSource = NewObject<UNiagaraScriptSource>(NativeStage); NativeStage->SetLatestSource(NativeSource);
		auto* NativeGraph = NewObject<UNiagaraGraph>(NativeSource); NativeSource->NodeGraph = NativeGraph;
		NativeGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* NativeInput = NewObject<UNiagaraNodeInput>(NativeGraph); NativeGraph->AddNode(NativeInput); NativeInput->CreateNewGuid();
		NativeInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
		NativeInput->Usage = ENiagaraInputNodeUsage::Parameter; NativeInput->AllocateDefaultPins();
		auto* NativeOutput = NewObject<UNiagaraNodeOutput>(NativeGraph); NativeGraph->AddNode(NativeOutput); NativeOutput->CreateNewGuid();
		NativeOutput->SetUsage(ENiagaraScriptUsage::Module);
		NativeOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); NativeOutput->AllocateDefaultPins();
		NativeInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*NativeOutput)));
		UClass* GetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
		if (!TestNotNull(TEXT("Native Map Get class available"), GetClass)) return false;
		auto* GetNode = NewObject<UNiagaraNode>(NativeGraph, GetClass); NativeGraph->AddNode(GetNode); GetNode->CreateNewGuid(); GetNode->AllocateDefaultPins();
		NativeInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*GetNode)));
		auto* ReadPin = GetNode->CreatePin(EGPD_Output, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetFloatDef().GetScriptStruct(), TEXT("Particles.Probe"));
		// Required by native FindReferencedVariables / compile hashing. A hand-made
		// plain pin otherwise omits its script-variable metadata from the hash.
		ReadPin->PinType.PinSubCategory = TEXT("ParameterPin");
		auto* SinkPin = NativeOutput->CreatePin(EGPD_Input, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetFloatDef().GetScriptStruct(), TEXT("Particles.Probe"));
		NativeOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Probe"))); ReadPin->MakeLinkTo(SinkPin);
		auto* CallerStage = NewObject<UNiagaraScript>(GetTransientPackage());
		CallerStage->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript); CallerStage->CheckVersionDataAvailable();
		auto* CallerSource = NewObject<UNiagaraScriptSource>(CallerStage); CallerStage->SetLatestSource(CallerSource);
		auto* CallerGraph = NewObject<UNiagaraGraph>(CallerSource); CallerSource->NodeGraph = CallerGraph;
		CallerGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* CallerInput = NewObject<UNiagaraNodeInput>(CallerGraph); CallerGraph->AddNode(CallerInput); CallerInput->CreateNewGuid();
		CallerInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
		CallerInput->Usage = ENiagaraInputNodeUsage::Parameter; CallerInput->AllocateDefaultPins();
		auto* CallerOutput = NewObject<UNiagaraNodeOutput>(CallerGraph); CallerGraph->AddNode(CallerOutput); CallerOutput->CreateNewGuid();
		CallerOutput->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
		CallerOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); CallerOutput->AllocateDefaultPins();
		auto* ModuleCall = NewObject<UNiagaraNodeFunctionCall>(CallerGraph); CallerGraph->AddNode(ModuleCall); ModuleCall->CreateNewGuid();
		ModuleCall->FunctionScript = NativeStage; ModuleCall->AllocateDefaultPins();
		CallerInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ModuleCall)));
		for (auto* Pin : ModuleCall->Pins)
			if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
				Pin->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CallerOutput)));
		auto NativeArgs = MakeShared<FJsonObject>(); NativeArgs->SetStringField(TEXT("script_path"), CallerStage->GetPathName());
		TSharedPtr<FJsonObject> NativeResult;
		const bool NativeDirty = NativeStage->GetOutermost()->IsDirty();
		const auto NativeChange = NativeGraph->GetChangeID();
		if (!TestTrue(TEXT("Native duplicate precompile returns a receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return false;
		const auto History = NativeResult->GetObjectField(TEXT("parameter_map_history"));
		TestEqual(TEXT("Exported module route actually produces history"), History->GetStringField(TEXT("status")), FString(TEXT("native_history_observed_not_source_validated")));
		TestTrue(TEXT("Native parameter map history exists"), History->GetNumberField(TEXT("history_count")) > 0);
		bool SawProbe = false;
		for (const auto& Row : History->GetArrayField(TEXT("reads")))
			if (Row->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				SawProbe = true;
				TestEqual(TEXT("Unresolved read remains unknown"), Row->AsObject()->GetStringField(TEXT("classification")), FString(TEXT("unknown")));
				TestTrue(TEXT("Read has stable node identity"), !Row->AsObject()->GetStringField(TEXT("node_id")).IsEmpty());
			}
		TestTrue(TEXT("Actual native read history contains probe variable"), SawProbe);
		// Create a real default pin pair using the native persistent-GUID mapping.
		ReadPin->PersistentGuid = FGuid::NewGuid();
		auto* DefaultPin = GetNode->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("ProbeDefault"));
		DefaultPin->PersistentGuid = FGuid::NewGuid(); DefaultPin->DefaultValue = TEXT("2.5");
		auto* PairProperty = FindFProperty<FMapProperty>(GetClass, TEXT("PinOutputToPinDefaultPersistentId"));
		if (!TestNotNull(TEXT("Default pin mapping property exists"), PairProperty)) return false;
		FScriptMapHelper Pairs(PairProperty, PairProperty->ContainerPtrToValuePtr<void>(GetNode));
		Pairs.AddPair(&ReadPin->PersistentGuid, &DefaultPin->PersistentGuid);
		TestTrue(TEXT("Read default follows its persistent GUID pair"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(ReadPin) == DefaultPin);
		TestNull(TEXT("Synthetic Binding input is not an output default lookup"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(DefaultPin));
		const FGuid SavedDefaultGuid = DefaultPin->PersistentGuid;
		DefaultPin->PersistentGuid = FGuid::NewGuid();
		TestNull(TEXT("Stale default pair cannot use first variable write"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(ReadPin));
		DefaultPin->PersistentGuid = SavedDefaultGuid;
		auto* DuplicateDefault = GetNode->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("AmbiguousDefault")); DuplicateDefault->PersistentGuid = SavedDefaultGuid;
		TestNull(TEXT("Ambiguous default pin GUID is never first-match selected"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(ReadPin));
		// Restore a distinct identity before native OnPinRemoved; otherwise its
		// reverse lookup removes the legitimate read/default pair as well.
		DuplicateDefault->PersistentGuid = FGuid::NewGuid();
		GetNode->RemovePin(DuplicateDefault);
		DefaultPin->bOrphanedPin = true;
		TestNull(TEXT("Orphaned default pair is not usable source evidence"), VFXForgeNiagaraStackAudit::FindReadDefaultPin(ReadPin)); DefaultPin->bOrphanedPin = false;
		auto* VariableMetadata = NewObject<UNiagaraScriptVariable>(NativeGraph);
		VariableMetadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Probe"));
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		NativeGraph->GetAllMetaData().Add(VariableMetadata->Variable, VariableMetadata);
		if (!TestTrue(TEXT("Float default history can be read"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return false;
		bool VerifiedDefault = false;
		for (const auto& Row : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Row->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				VerifiedDefault |= Row->AsObject()->GetBoolField(TEXT("finite_float_value_default_verified"));
				TestEqual(TEXT("Default provenance identified"), Row->AsObject()->GetStringField(TEXT("source_kind")), FString(TEXT("default_pin")));
				const auto Selection = Row->AsObject()->GetObjectField(TEXT("native_source_selection"));
				TestTrue(TEXT("Native first read default selected at exact occurrence"), Selection->GetBoolField(TEXT("parameter_map_selection_verified")));
				TestEqual(TEXT("First default is not inferred from absent writer alone"), Selection->GetStringField(TEXT("selection")), FString(TEXT("native_first_read_default")));
				TestEqual(TEXT("Exact first default pin retained"), Selection->GetStringField(TEXT("source_pin_id")), DefaultPin->PinId.ToString());
				TestFalse(TEXT("History selection is not translator source proof"), Selection->GetBoolField(TEXT("whole_source_chain_verified")));
			}
		TestTrue(TEXT("Finite float Value default verified"), VerifiedDefault);
		if (!CheckSelectedLocalSource(*this, CallerStage, NativeGraph, ReadPin, DefaultPin, VariableMetadata)) return false;
		// Reuse the same function graph after the first call. The second read
		// must select the prior introduced default, not invent a second default.
		auto* Again = NewObject<UNiagaraNodeFunctionCall>(CallerGraph); CallerGraph->AddNode(Again); Again->CreateNewGuid();
		Again->FunctionScript = NativeStage; Again->AllocateDefaultPins();
		auto* CallerSink = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CallerOutput));
		UEdGraphPin* FirstMap = nullptr; UEdGraphPin* SecondMap = nullptr;
		for (auto* Pin : ModuleCall->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) FirstMap = Pin;
		for (auto* Pin : Again->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) SecondMap = Pin;
		if (!TestNotNull(TEXT("First map output exists"), FirstMap) || !TestNotNull(TEXT("Second map output exists"), SecondMap)) return false;
		FirstMap->BreakLinkTo(CallerSink);
		FirstMap->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Again))); SecondMap->MakeLinkTo(CallerSink);
		if (!TestTrue(TEXT("Reused graph source selection inspected"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return false;
		int32 FirstDefaults = 0, PriorDefaults = 0;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				const auto Selection = Value->AsObject()->GetObjectField(TEXT("native_source_selection"));
				TestTrue(TEXT("Both reused read selections have native proof"), Selection->GetBoolField(TEXT("parameter_map_selection_verified")));
				TestTrue(TEXT("Reused read maps alias and leaf GUID to exact call path"), Value->AsObject()->GetBoolField(TEXT("module_path_verified")));
				FirstDefaults += Selection->GetStringField(TEXT("selection")) == TEXT("native_first_read_default") ? 1 : 0;
				PriorDefaults += Selection->GetStringField(TEXT("selection")) == TEXT("native_previous_write") ? 1 : 0;
				TestTrue(TEXT("A previous write can itself be a default"), Selection->GetBoolField(TEXT("selected_source_is_default")));
			}
		TestEqual(TEXT("Exactly one default introduced"), FirstDefaults, 1);
		TestEqual(TEXT("Second occurrence uses preceding native write"), PriorDefaults, 1);
		// Deliberately duplicate the display name: pointer/alias/GUID alone cannot
		// distinguish calls to a shared graph. Ordered native visits must do so.
		auto* DisplayName = FindFProperty<FStrProperty>(Again->GetClass(), TEXT("FunctionDisplayName"));
		if (!TestNotNull(TEXT("Native function display name property"), DisplayName)) return false;
		const FString SavedName = Again->GetFunctionName();
		DisplayName->SetPropertyValue_InContainer(Again, ModuleCall->GetFunctionName());
		const FString FirstPath = TEXT("/") + ModuleCall->NodeGuid.ToString() + TEXT("/");
		const FString SecondPath = TEXT("/") + Again->NodeGuid.ToString() + TEXT("/");
		TSet<FString> Paths = {TEXT("/"), FirstPath, SecondPath};
		const TArray<const UEdGraphNode*> Visits = {ModuleCall, GetNode, Again, GetNode};
		const TArray<const UEdGraphPin*> ReadPins = {ReadPin, ReadPin};
		const TArray<FName> Aliases = {FName(*ModuleCall->GetFunctionName()), FName(*ModuleCall->GetFunctionName())};
		auto CallPaths = VFXForgeNiagaraStackAudit::ResolveReadVisitationsForTest(CallerGraph, Visits, ReadPins, Aliases, Paths);
		TestEqual(TEXT("First duplicate alias follows first native visit"), CallPaths[0], FirstPath);
		TestEqual(TEXT("Second duplicate alias follows second native visit"), CallPaths[1], SecondPath);
		auto* RootGet = NewObject<UNiagaraNode>(CallerGraph, GetClass); CallerGraph->AddNode(RootGet); RootGet->CreateNewGuid(); RootGet->AllocateDefaultPins();
		auto* RootRead = RootGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.RootIdentityProbe"));
		const auto RootPaths = VFXForgeNiagaraStackAudit::ResolveReadVisitationsForTest(CallerGraph, {RootGet}, {RootRead}, {NAME_None}, {TEXT("/")});
		TestEqual(TEXT("Root NAME_None aliases the empty native call stack"), RootPaths[0], FString(TEXT("/")));
		CallerGraph->RemoveNode(RootGet);
		if (!TestTrue(TEXT("Actual native repeated-alias stage audited"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return false;
		int32 DuplicateAliasReads = 0;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				TestTrue(TEXT("Actual native repeated-alias read retains occurrence identity"), Value->AsObject()->GetBoolField(TEXT("module_path_verified")));
				++DuplicateAliasReads;
			}
		TestEqual(TEXT("Both actual repeated-alias occurrences inspected"), DuplicateAliasReads, 2);
		CallPaths = VFXForgeNiagaraStackAudit::ResolveReadVisitationsForTest(CallerGraph, {ModuleCall, GetNode}, ReadPins, Aliases, Paths);
		TestTrue(TEXT("Visitation/read count mismatch cannot guess occurrences"), CallPaths[0].IsEmpty() && CallPaths[1].IsEmpty());
		Paths.Remove(SecondPath);
		CallPaths = VFXForgeNiagaraStackAudit::ResolveReadVisitationsForTest(CallerGraph, Visits, ReadPins, Aliases, Paths);
		TestTrue(TEXT("Unverified source path cannot certify either occurrence"), CallPaths[0].IsEmpty() && CallPaths[1].IsEmpty());
		DisplayName->SetPropertyValue_InContainer(Again, SavedName);
		// A second module can read the same variable with a different local
		// default. Its own default must not be confused with the selected write.
		auto* OtherStage = DuplicateObject<UNiagaraScript>(NativeStage, GetTransientPackage());
		UNiagaraGraph* OtherGraph = Cast<UNiagaraScriptSource>(OtherStage->GetLatestSource())->NodeGraph;
		UEdGraphPin* OtherDefault = nullptr;
		for (UEdGraphNode* Node : OtherGraph->Nodes)
		{
			Node->CreateNewGuid();
			if (Node->GetClass() == GetClass)
				for (auto* Pin : Node->Pins)
					if (Pin->Direction == EGPD_Output && Pin->PinName == TEXT("Particles.Probe"))
						OtherDefault = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAudit::FindReadDefaultPin(Pin));
		}
		if (!TestNotNull(TEXT("Independent module retains native read/default pair"), OtherDefault)) return false;
		OtherDefault->DefaultValue = TEXT("invalid-literal");
		OtherStage->GetLatestSource()->MarkNotSynchronized(TEXT("Distinct default fixture"));
		Again->FunctionScript = OtherStage;
		static_cast<UNiagaraScriptSourceBase*>(CallerSource)->MarkNotSynchronized(TEXT("Independent second call fixture"));
		if (!TestTrue(TEXT("Different module defaults inspected at exact occurrence"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return false;
		int32 OwnInvalidDefaults = 0;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe")
				&& Value->AsObject()->GetStringField(TEXT("module_path_guids")).Contains(TEXT("/") + Again->NodeGuid.ToString() + TEXT("/")))
			{
				const auto Row = Value->AsObject(); ++OwnInvalidDefaults;
				TestFalse(TEXT("Second read cannot borrow first module's valid literal"), Row->GetObjectField(TEXT("scalar_default"))->GetBoolField(TEXT("value_default_verified")));
				TestEqual(TEXT("Own invalid default does not erase prior native source"), Row->GetObjectField(TEXT("native_source_selection"))->GetStringField(TEXT("selection")), FString(TEXT("native_previous_write")));
			}
		TestEqual(TEXT("Exactly one independent second read checked"), OwnInvalidDefaults, 1);
		Again->FunctionScript = NativeStage;
		static_cast<UNiagaraScriptSourceBase*>(CallerSource)->MarkNotSynchronized(TEXT("Restore reused graph fixture"));
		// Pagination is deliberately session-bound; exercise the authenticated
		// dispatcher rather than bypassing it with a direct validator call.
		FVFXForgeToolRegistry PageRegistry; VFXForgeNiagaraStackAudit::Register(PageRegistry);
		FVFXForgeMcpServer PageServer(PageRegistry); FString PageSession, PageUnused; bool Notification = false;
		PageServer.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})"), {}, Notification, PageSession);
		TMap<FString, TArray<FString>> PageHeaders; PageHeaders.Add(TEXT("Mcp-Session-Id"), {PageSession});
		PageServer.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), PageHeaders, Notification, PageUnused);
		auto ReadPage = [&](const TSharedPtr<FJsonObject>& Arguments, TSharedPtr<FJsonObject>& Output)
		{
			auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("Niagara")); Meta->SetStringField(TEXT("tool_name"), TEXT("validate_niagara_stack")); Meta->SetObjectField(TEXT("arguments"), Arguments);
			auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool")); Params->SetObjectField(TEXT("arguments"), Meta);
			auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetNumberField(TEXT("id"), 2); Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetObjectField(TEXT("params"), Params);
			FString Body; auto Writer = TJsonWriterFactory<>::Create(&Body); FJsonSerializer::Serialize(Rpc, Writer);
			const auto Response = PageServer.HandleJsonRpcRequest(Body, PageHeaders, Notification, PageUnused);
			const TSharedPtr<FJsonObject>* RpcResult = nullptr; const TSharedPtr<FJsonObject>* Content = nullptr;
			if (!Response->TryGetObjectField(TEXT("result"), RpcResult) || !(*RpcResult)->TryGetObjectField(TEXT("structuredContent"), Content)) return false;
			Output = *Content; bool Success = false; return Output->TryGetBoolField(TEXT("success"), Success) && Success;
		};
		auto PageArgs = MakeShared<FJsonObject>(); PageArgs->SetStringField(TEXT("script_path"), CallerStage->GetPathName()); PageArgs->SetStringField(TEXT("report_mode"), TEXT("summary"));
		TSharedPtr<FJsonObject> PageResult;
		if (!TestTrue(TEXT("Repeated read summary succeeds"), ReadPage(PageArgs, PageResult))) return false;
		PageArgs->SetStringField(TEXT("report_mode"), TEXT("details")); PageArgs->SetStringField(TEXT("snapshot_token"), PageResult->GetStringField(TEXT("snapshot_token")));
		PageArgs->SetStringField(TEXT("filter_module_guid"), Again->NodeGuid.ToString()); PageArgs->SetStringField(TEXT("filter_variable"), TEXT("Particles.Probe")); PageArgs->SetNumberField(TEXT("page_size"), 100);
		if (!TestTrue(TEXT("Call GUID filter returns nested native read receipts"), ReadPage(PageArgs, PageResult))) return false;
		TestTrue(TEXT("Call GUID includes actual read, not only function metadata"), PageResult->GetNumberField(TEXT("filtered_record_count")) > 0);
		bool SawFilteredRead = false, SawFilteredSelection = false;
		for (const auto& Value : PageResult->GetArrayField(TEXT("records")))
		{
			const auto Record = Value->AsObject(); FString Path;
			TestTrue(TEXT("Every filtered dependency retains exact parent call"), Record->TryGetStringField(TEXT("context_module_path_guids"), Path) && Path.Contains(TEXT("/") + Again->NodeGuid.ToString() + TEXT("/")));
			SawFilteredRead |= Record->HasField(TEXT("module_name"));
			SawFilteredSelection |= Record->HasField(TEXT("parameter_map_selection_verified"));
		}
		TestTrue(TEXT("Filter contains read row"), SawFilteredRead); TestTrue(TEXT("Filter contains child source receipt"), SawFilteredSelection);
		PageArgs->SetStringField(TEXT("filter_module_guid"), FGuid::NewGuid().ToString());
		if (!TestTrue(TEXT("Unknown call GUID is an empty output filter, not changed analysis"), ReadPage(PageArgs, PageResult))) return false;
		TestEqual(TEXT("Unknown GUID leaks no records"), PageResult->GetNumberField(TEXT("filtered_record_count")), 0.0);
		for (auto* Pin : Again->Pins) Pin->BreakAllPinLinks(); CallerGraph->RemoveNode(Again); FirstMap->MakeLinkTo(CallerSink);
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Binding;
		TestTrue(TEXT("Binding default returns a receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		for (const auto& Row : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Row->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
				TestFalse(TEXT("Binding mode not misreported as value default"), Row->AsObject()->GetBoolField(TEXT("finite_float_value_default_verified")));
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		DefaultPin->DefaultValue = TEXT("not-a-number");
		// Native Binding reads are recorded on the default input, without a
		// PreviousWritePin. Exercise the actual precompiler, not a mocked receipt.
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Binding;
		VariableMetadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime"));
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Binding fixture metadata edit"));
		const auto BindingFixtureChange = NativeGraph->GetChangeID();
		{
			TStrongObjectPtr<UNiagaraScript> DiagnosticCopy(DuplicateObject<UNiagaraScript>(NativeStage, GetTransientPackage()));
			auto* CopiedSource = Cast<UNiagaraScriptSource>(DiagnosticCopy->GetLatestSource());
			const UNiagaraScriptVariable* CopiedMetadata = CopiedSource->NodeGraph->GetAllMetaData().FindRef(VariableMetadata->Variable);
			TestNotNull(TEXT("Module Binding metadata survives native duplicate/PostLoad"), CopiedMetadata);
			if (CopiedMetadata)
			{
				TestEqual(TEXT("Native module duplicate preserves Binding mode"), CopiedMetadata->DefaultMode, ENiagaraDefaultMode::Binding);
				TestEqual(TEXT("Native module duplicate preserves exact Binding target"), CopiedMetadata->DefaultBinding.GetName(), FName(TEXT("Engine.DeltaTime")));
			}
		}
		TestTrue(TEXT("Engine Binding native history succeeds"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		bool BindingResolved = false, SyntheticObserved = false;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
		{
			const auto Row = Value->AsObject();
			AddInfo(FString::Printf(TEXT("Binding diagnostic: variable=%s target=%d limitation=%s"), *Row->GetStringField(TEXT("variable")), Row->GetObjectField(TEXT("binding_default"))->GetBoolField(TEXT("binding_target_verified")), *Row->GetObjectField(TEXT("binding_default"))->GetStringField(TEXT("limitation"))));
			if (Row->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				const auto Binding = Row->GetObjectField(TEXT("binding_default"));
				BindingResolved |= Binding->GetBoolField(TEXT("binding_target_verified")) && Binding->GetBoolField(TEXT("binding_source_declaration_verified"));
				TestFalse(TEXT("Binding declaration does not certify full chain"), Binding->GetBoolField(TEXT("whole_source_chain_verified")));
			}
			if (Row->GetStringField(TEXT("variable")) == TEXT("Engine.DeltaTime"))
			{
				SyntheticObserved = true;
				TestFalse(TEXT("Native synthetic binding read has no previous write"), Row->GetBoolField(TEXT("previous_write_observed")));
				TestFalse(TEXT("Synthetic binding read cannot borrow a later write"), Row->GetObjectField(TEXT("native_source_selection"))->GetBoolField(TEXT("parameter_map_selection_verified")));
			}
		}
		TestTrue(TEXT("Exact native Binding target and Engine declaration resolved"), BindingResolved);
		TestTrue(TEXT("Native synthetic binding read observed"), SyntheticObserved);
		VariableMetadata->DefaultBinding.SetName(TEXT("Engine.NoSuchProvider"));
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Unknown Binding fixture metadata edit"));
		TestTrue(TEXT("Unknown Binding provider remains inspectable"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		bool UnknownTargetObserved = false;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
			{
				const auto Binding = Value->AsObject()->GetObjectField(TEXT("binding_default"));
				UnknownTargetObserved |= Binding->GetBoolField(TEXT("binding_target_verified"));
				TestFalse(TEXT("Engine prefix does not certify Binding source"), Binding->GetBoolField(TEXT("binding_source_declaration_verified")));
			}
		TestTrue(TEXT("Unknown source still has exact native binding identity"), UnknownTargetObserved);
		// Actual map edge + native write occurrence, not a final-history lookup.
		UClass* SetClass = LoadClass<UNiagaraNode>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapSet"));
		if (!TestNotNull(TEXT("Native Map Set class available"), SetClass)) return false;
		auto* BoundSet = NewObject<UNiagaraNode>(NativeGraph, SetClass); NativeGraph->AddNode(BoundSet); BoundSet->CreateNewGuid(); BoundSet->AllocateDefaultPins();
		auto* BoundValue = BoundSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.BindingSource"));
		BoundValue->DefaultValue = TEXT("5.0"); BoundValue->PersistentGuid = FGuid::NewGuid();
		auto* BoundMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BoundSet));
		UEdGraphPin* BoundMapOut = nullptr;
		for (auto* Pin : BoundSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) BoundMapOut = Pin;
		if (!TestNotNull(TEXT("Binding writer map input"), BoundMapIn) || !TestNotNull(TEXT("Binding writer map output"), BoundMapOut)) return false;
		auto* GetMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*GetNode));
		NativeInput->Pins[0]->BreakLinkTo(GetMapIn); NativeInput->Pins[0]->MakeLinkTo(BoundMapIn); BoundMapOut->MakeLinkTo(GetMapIn);
		VariableMetadata->DefaultBinding.SetName(TEXT("Particles.BindingSource"));
		auto BindingPrior = [&]()
		{
			static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Binding local writer fixture"));
			if (!VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult)) return TSharedPtr<FJsonObject>();
			for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
				if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe")) return Value->AsObject()->GetObjectField(TEXT("binding_default"));
			return TSharedPtr<FJsonObject>();
		};
		auto Prior = BindingPrior();
		if (!TestTrue(TEXT("Binding local writer native receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Binding target has literal writer upstream in same native map"), Prior->GetBoolField(TEXT("binding_prior_literal_write_verified")));
		TestEqual(TEXT("Binding receipt identifies exact writer"), Prior->GetStringField(TEXT("prior_writer_node_id")), BoundSet->NodeGuid.ToString());
		TestFalse(TEXT("Prior binding target write does not certify default selection"), Prior->GetBoolField(TEXT("whole_source_chain_verified")));
		TestTrue(TEXT("Prior literal Binding dependencies resolved"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		// A source writer can be an expression, not just an unlinked literal.
		// Exercise through real native history, preserving the writer occurrence.
		auto* BindingExpression = NewObject<UNiagaraNodeOp>(NativeGraph);
		NativeGraph->AddNode(BindingExpression); BindingExpression->CreateNewGuid(); BindingExpression->OpName = TEXT("Numeric::Add"); BindingExpression->AllocateDefaultPins();
		for (auto* Pin : BindingExpression->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = ReadPin->PinType;
		BindingExpression->Pins[0]->DefaultValue = TEXT("2.0"); BindingExpression->Pins[1]->DefaultValue = TEXT("3.0");
		BindingExpression->Pins[2]->MakeLinkTo(BoundValue);
		Prior = BindingPrior();
		if (!TestTrue(TEXT("Linked Binding source native receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Linked Binding writer dependency graph resolved"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		TestFalse(TEXT("Linked Binding writer is not a literal"), Prior->GetBoolField(TEXT("binding_prior_literal_write_verified")));
		TestEqual(TEXT("Linked Binding receipt keeps exact writer node"), Prior->GetStringField(TEXT("prior_writer_node_id")), BoundSet->NodeGuid.ToString());
		TestEqual(TEXT("Linked Binding reports both typed leaves"), Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("literal_dependencies")).Num(), 2);
		TestFalse(TEXT("Linked Binding does not certify default selection"), Prior->GetBoolField(TEXT("whole_source_chain_verified")));
		BindingExpression->Pins[1]->DefaultValue = TEXT("nan"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Invalid linked Binding receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Non-finite linked Binding leaf refused"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BindingExpression->Pins[1]->DefaultValue = TEXT("3.0"); BindingExpression->OpName = TEXT("Numeric::Div"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Unsupported linked Binding receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Unsupported Binding operation not silently resolved"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BindingExpression->OpName = TEXT("Numeric::Add");
		// Binding expression reads another variable written on its own map.
		auto* BaseSet = NewObject<UNiagaraNode>(NativeGraph, SetClass); NativeGraph->AddNode(BaseSet); BaseSet->CreateNewGuid(); BaseSet->AllocateDefaultPins();
		auto* BaseValue = BaseSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.BindingBase")); BaseValue->DefaultValue = TEXT("7.0");
		auto* BaseMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BaseSet));
		UEdGraphPin* BaseMapOut = nullptr;
		for (auto* Pin : BaseSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) BaseMapOut = Pin;
		if (!TestNotNull(TEXT("Binding base writer map output"), BaseMapOut) || !TestNotNull(TEXT("Binding base writer map input"), BaseMapIn)) return false;
		auto* BaseGet = NewObject<UNiagaraNode>(NativeGraph, GetClass); NativeGraph->AddNode(BaseGet); BaseGet->CreateNewGuid(); BaseGet->AllocateDefaultPins();
		auto* BaseRead = BaseGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.BindingBase"));
		auto* BaseGetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*BaseGet));
		if (!TestNotNull(TEXT("Binding base Get map input"), BaseGetMap)) return false;
		NativeInput->Pins[0]->BreakLinkTo(BoundMapIn); NativeInput->Pins[0]->MakeLinkTo(BaseMapIn); BaseMapOut->MakeLinkTo(BoundMapIn); BaseMapOut->MakeLinkTo(BaseGetMap);
		BaseRead->MakeLinkTo(BindingExpression->Pins[0]); Prior = BindingPrior();
		if (!TestTrue(TEXT("Binding parameter-read expression receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Binding parameter-read traces exact prior native writer"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		TestEqual(TEXT("Binding parameter-read receipt names one exact edge"), Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("parameter_read_dependencies")).Num(), 1);
		BaseValue->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Binding parameter writer invalid receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Invalid upstream parameter writer cannot certify dependencies"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseValue->DefaultValue = TEXT("7.0"); BaseMapOut->BreakLinkTo(BaseGetMap); NativeInput->Pins[0]->MakeLinkTo(BaseGetMap); Prior = BindingPrior();
		if (!TestTrue(TEXT("Binding parameter wrong branch receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Binding parameter cannot borrow a writer from sibling map"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		NativeInput->Pins[0]->BreakLinkTo(BaseGetMap); BaseMapOut->MakeLinkTo(BaseGetMap);
		// A Map Get can introduce its own default into native history; it is not
		// a Map Set. Resolve the exact default pair/metadata, never its pin text
		// when the metadata selects Binding or a required source.
		BaseRead->PersistentGuid = FGuid::NewGuid();
		auto* BaseDefault = BaseGet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("BaseDefault"));
		BaseDefault->PersistentGuid = FGuid::NewGuid(); BaseDefault->DefaultValue = TEXT("6.0");
		FScriptMapHelper BasePairs(PairProperty, PairProperty->ContainerPtrToValuePtr<void>(BaseGet));
		BasePairs.AddPair(&BaseRead->PersistentGuid, &BaseDefault->PersistentGuid);
		auto* BaseMetadata = NewObject<UNiagaraScriptVariable>(NativeGraph);
		BaseMetadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), BaseRead->PinName);
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Value; NativeGraph->GetAllMetaData().Add(BaseMetadata->Variable, BaseMetadata);
		const auto OriginalBaseName = BaseValue->PinName; BaseValue->PinName = TEXT("Particles.UnrelatedBase");
		Prior = BindingPrior(); if (!TestTrue(TEXT("Binding Value-default dependency receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Binding expression resolves native first-read Value default"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		if (Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")))
			TestEqual(TEXT("Default dependency is not mislabeled Map Set"), Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("parameter_read_dependencies"))[0]->AsObject()->GetStringField(TEXT("writer_kind")), FString(TEXT("native_read_default_dependency")));
		BaseDefault->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		TestFalse(TEXT("Binding rejects invalid source Value default"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); BaseDefault->DefaultValue = TEXT("6.0");
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Custom;
		auto* DefaultExpression = NewObject<UNiagaraNodeOp>(NativeGraph); NativeGraph->AddNode(DefaultExpression); DefaultExpression->CreateNewGuid();
		DefaultExpression->OpName = TEXT("Numeric::Mul"); DefaultExpression->AllocateDefaultPins();
		for (auto* Pin : DefaultExpression->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = ReadPin->PinType;
		DefaultExpression->Pins[0]->DefaultValue = TEXT("2.0"); DefaultExpression->Pins[1]->DefaultValue = TEXT("3.0"); DefaultExpression->Pins[2]->MakeLinkTo(BaseDefault);
		Prior = BindingPrior(); TestTrue(TEXT("Binding expression resolves native Custom default dependencies"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseRead->MakeLinkTo(BindingExpression->Pins[1]); Prior = BindingPrior();
		if (!TestTrue(TEXT("Shared Custom default receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Reused Custom default is not a dependency cycle"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseRead->BreakLinkTo(BindingExpression->Pins[1]);
		BaseRead->MakeLinkTo(DefaultExpression->Pins[0]);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Custom default cycle fixture"));
		TestTrue(TEXT("Custom read/default cycle returns bounded report"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		TestEqual(TEXT("Custom read/default cycle stopped before native traversal"), NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetStringField(TEXT("limitation")), FString(TEXT("graph_cycle")));
		BaseRead->BreakLinkTo(DefaultExpression->Pins[0]); Prior = BindingPrior();
		if (!TestTrue(TEXT("Custom proof restored after cycle removed"), Prior.IsValid())) return false;
		TestTrue(TEXT("Removing only cycle restores Custom dependency"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Value; Prior = BindingPrior();
		TestFalse(TEXT("Value metadata cannot certify linked Custom dependency"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Custom;
		DefaultExpression->Pins[1]->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		TestFalse(TEXT("Binding rejects invalid nested Custom default literal"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); DefaultExpression->Pins[1]->DefaultValue = TEXT("3.0");
		DefaultExpression->Pins[2]->BreakAllPinLinks(); NativeGraph->RemoveNode(DefaultExpression);
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Binding; BaseMetadata->DefaultBinding.SetName(TEXT("Engine.DeltaTime"));
		Prior = BindingPrior();
		if (!TestTrue(TEXT("Source Binding refusal receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Source Binding pin text cannot be treated as Value default"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		const FName NestedTarget(TEXT("Particles.NestedBindingSource"));
		BaseValue->PinName = NestedTarget; BaseMetadata->DefaultBinding.SetName(NestedTarget); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested Binding literal source receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Nested Binding read resolves exact prior literal target"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		if (Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")))
		{
			const auto& Edge = Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("parameter_read_dependencies"))[0]->AsObject();
			TestEqual(TEXT("Nested Binding provenance is not a direct MapSet read"), Edge->GetStringField(TEXT("writer_kind")), FString(TEXT("native_binding_literal_dependency")));
			TestEqual(TEXT("Nested Binding retains target name"), Edge->GetObjectField(TEXT("binding_literal_source"))->GetStringField(TEXT("resolved_binding_variable")), NestedTarget.ToString());
		}
		BaseValue->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested Binding invalid literal receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Nested Binding rejects invalid target literal"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); BaseValue->DefaultValue = TEXT("7.0");
		NativeGraph->AddNode(DefaultExpression); DefaultExpression->Pins[2]->MakeLinkTo(BaseValue); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested Binding linked target receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Nested Binding linked target shares bounded expression traversal"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		if (Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")))
		{
			const auto& Edge = Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("parameter_read_dependencies"))[0]->AsObject();
			TestEqual(TEXT("Wired Binding provenance remains distinct from literal"), Edge->GetStringField(TEXT("writer_kind")), FString(TEXT("native_binding_expression_dependency")));
			TestTrue(TEXT("Wired Binding identity verified separately"), Edge->GetObjectField(TEXT("binding_writer_source"))->GetBoolField(TEXT("binding_prior_writer_identity_verified")));
			TestFalse(TEXT("Writer identity alone does not certify child dependencies"), Edge->GetObjectField(TEXT("binding_writer_source"))->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
			TestTrue(TEXT("Shared traversal verifies wired dependencies"), Edge->GetBoolField(TEXT("binding_writer_dependencies_verified")));
		}
		DefaultExpression->Pins[1]->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested wired invalid literal receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Nested wired Binding rejects invalid leaf"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); DefaultExpression->Pins[1]->DefaultValue = TEXT("3.0");
		const FName NestedOp = DefaultExpression->OpName; DefaultExpression->OpName = TEXT("Numeric::Sub"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested wired unsupported operation receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Nested wired Binding rejects unsupported operation"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); DefaultExpression->OpName = NestedOp;
		BaseRead->MakeLinkTo(DefaultExpression->Pins[0]);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Nested Binding wired cycle fixture"));
		TestTrue(TEXT("Nested Binding wired cycle returns bounded report"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		TestEqual(TEXT("Nested Binding wired cycle stopped before native traversal"), NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetStringField(TEXT("limitation")), FString(TEXT("graph_cycle")));
		BaseRead->BreakLinkTo(DefaultExpression->Pins[0]); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested wired proof restored receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Removing wired Binding cycle restores dependency proof"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		DefaultExpression->Pins[2]->BreakAllPinLinks(); NativeGraph->RemoveNode(DefaultExpression);
		BaseMapOut->BreakLinkTo(BaseGetMap); NativeInput->Pins[0]->MakeLinkTo(BaseGetMap); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested Binding sibling branch receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Nested Binding cannot borrow sibling-map target writer"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		NativeInput->Pins[0]->BreakLinkTo(BaseGetMap); BaseMapOut->MakeLinkTo(BaseGetMap);
		BaseMetadata->DefaultBinding.SetName(BaseRead->PinName); Prior = BindingPrior();
		if (!TestTrue(TEXT("Self Binding bounded receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Self Binding without prior target writer is not certified"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseMetadata->DefaultBinding.SetName(TEXT("Particles.Probe")); Prior = BindingPrior();
		if (!TestTrue(TEXT("Cyclic metadata Binding bounded receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Cyclic metadata Binding cannot invent a prior literal writer"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BaseValue->PinName = TEXT("Particles.UnrelatedBase");
		BaseMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		const FGuid BasePairId = BaseDefault->PersistentGuid; BaseDefault->PersistentGuid = FGuid::NewGuid(); Prior = BindingPrior();
		TestFalse(TEXT("Source default persistent pair must remain exact"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); BaseDefault->PersistentGuid = BasePairId;
		BaseMetadata->Variable.SetType(FNiagaraTypeDefinition::GetIntDef()); Prior = BindingPrior();
		TestFalse(TEXT("Source metadata wrong type cannot certify default"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); BaseMetadata->Variable.SetType(FNiagaraTypeDefinition::GetFloatDef());
		const bool PersistDefaultDependency = FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistBindingDefaultDependencyFixture"));
		const bool PersistCustomDependency = FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistBindingCustomDependencyFixture"));
		const bool PersistNestedBinding = FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistNestedBindingLiteralFixture"));
		const bool PersistNestedExpression = FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistNestedBindingExpressionFixture"));
		if (PersistNestedBinding || PersistNestedExpression)
		{
			BaseValue->PinName = NestedTarget; BaseMetadata->DefaultMode = ENiagaraDefaultMode::Binding; BaseMetadata->DefaultBinding.SetName(NestedTarget);
			if (PersistNestedExpression) { NativeGraph->AddNode(DefaultExpression); DefaultExpression->Pins[2]->MakeLinkTo(BaseValue); }
			Prior = BindingPrior();
			if (!TestTrue(TEXT("Nested Binding candidate verified before fixture save"), Prior.IsValid() && Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")))) return false;
		}
		if (PersistCustomDependency)
		{
			NativeGraph->AddNode(DefaultExpression);
			BaseMetadata->DefaultMode = ENiagaraDefaultMode::Custom; DefaultExpression->Pins[2]->MakeLinkTo(BaseDefault);
			Prior = BindingPrior();
			if (!TestTrue(TEXT("Custom persisted candidate dependencies verified before save"), Prior.IsValid() && Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")))) return false;
		}
		if (!PersistDefaultDependency && !PersistCustomDependency && !PersistNestedBinding && !PersistNestedExpression) BaseValue->PinName = OriginalBaseName;
		const bool PersistExpression = FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistBindingExpressionFixture"));
		auto CleanupBase = [&]()
		{
			if (PersistCustomDependency || PersistNestedExpression) { DefaultExpression->Pins[2]->BreakAllPinLinks(); NativeGraph->RemoveNode(DefaultExpression); }
			BaseRead->BreakAllPinLinks(); BaseMapOut->BreakAllPinLinks(); NativeInput->Pins[0]->BreakLinkTo(BaseMapIn);
			NativeInput->Pins[0]->MakeLinkTo(BoundMapIn); NativeGraph->RemoveNode(BaseSet); NativeGraph->RemoveNode(BaseGet);
		};
		if (!PersistExpression && !PersistDefaultDependency && !PersistCustomDependency && !PersistNestedBinding && !PersistNestedExpression) { BindingExpression->Pins[2]->BreakAllPinLinks(); NativeGraph->RemoveNode(BindingExpression); CleanupBase(); }
		if (PersistExpression || PersistDefaultDependency || PersistCustomDependency || PersistNestedBinding || PersistNestedExpression || FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistBindingLiteralFixture")))
		{
			FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
			if (!TestTrue(TEXT("Binding fixture marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
			Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
			if (!TestTrue(TEXT("Binding fixture marker binds exact trial"), Marker.Equals(Project, ESearchCase::IgnoreCase))) return false;
			const FString PackageName = FString(PersistNestedExpression ? TEXT("/Game/VFXForge/Tests/NestedBindingExpression_") : PersistNestedBinding ? TEXT("/Game/VFXForge/Tests/NestedBindingLiteral_") : PersistCustomDependency ? TEXT("/Game/VFXForge/Tests/BindingCustomDependency_") : PersistDefaultDependency ? TEXT("/Game/VFXForge/Tests/BindingDefaultDependency_") : PersistExpression ? TEXT("/Game/VFXForge/Tests/BindingExpression_") : TEXT("/Game/VFXForge/Tests/BindingLiteral_")) + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NScript_BindingLiteralProbe");
			const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
			if (!TestFalse(TEXT("Binding fixture never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
			auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
			auto* Persisted = Cast<UNiagaraScript>(StaticDuplicateObject(CallerStage, Package, TEXT("NScript_BindingLiteralProbe")));
			if (!TestNotNull(TEXT("Binding caller duplicated"), Persisted)) return false;
			auto* Embedded = Cast<UNiagaraScript>(StaticDuplicateObject(NativeStage, Persisted, TEXT("BindingModule")));
			if (!TestNotNull(TEXT("Binding module embedded"), Embedded)) return false;
			Persisted->ClearFlags(RF_Transient); Persisted->SetFlags(RF_Public | RF_Standalone);
			auto* PersistedSource = Cast<UNiagaraScriptSource>(Persisted->GetLatestSource());
			if (!TestNotNull(TEXT("Binding persisted source"), PersistedSource)) return false;
			TArray<UNiagaraNodeFunctionCall*> Calls; PersistedSource->NodeGraph->GetNodesOfClass(Calls);
			if (!TestEqual(TEXT("Exactly one persisted Binding module call"), Calls.Num(), 1)) return false;
			Calls[0]->FunctionScript = Embedded;
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
			FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
			if (!TestTrue(TEXT("Binding source fixture saved, not compiled"), UPackage::SavePackage(Package, Persisted, *Filename, Save))) return false;
			const FString Discovery = FString::Printf(TEXT("{\"script_path\":\"%s\",\"scope\":\"%s\"}"), *Persisted->GetPathName(), PersistNestedExpression ? TEXT("nested_binding_read_prior_expression_shared_traversal_not_runtime") : PersistNestedBinding ? TEXT("nested_binding_read_prior_literal_dependency_not_translator_or_runtime") : PersistCustomDependency ? TEXT("binding_native_custom_default_dependencies_not_translator_precedence_or_runtime") : PersistDefaultDependency ? TEXT("binding_native_value_default_dependencies_not_translator_precedence_or_runtime") : PersistExpression ? TEXT("binding_prior_expression_dependencies_not_selection_or_runtime_certificate") : TEXT("binding_prior_literal_source_fixture_not_translator_or_runtime_certificate"));
			if (!TestTrue(TEXT("Binding fixture discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(Project / (PersistNestedExpression ? TEXT("Saved/NestedBindingExpressionFixture.json") : PersistNestedBinding ? TEXT("Saved/NestedBindingLiteralFixture.json") : PersistCustomDependency ? TEXT("Saved/BindingCustomDependencyFixture.json") : PersistDefaultDependency ? TEXT("Saved/BindingDefaultDependencyFixture.json") : PersistExpression ? TEXT("Saved/BindingExpressionFixture.json") : TEXT("Saved/BindingLiteralFixture.json")))))) return false;
		}
		if (PersistExpression || PersistDefaultDependency || PersistCustomDependency || PersistNestedBinding || PersistNestedExpression) { BindingExpression->Pins[2]->BreakAllPinLinks(); NativeGraph->RemoveNode(BindingExpression); BaseValue->PinName = OriginalBaseName; CleanupBase(); }
		BoundValue->DefaultValue = TEXT("invalid-literal"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Invalid prior binding value receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Binding writer literal must pass strict typed adapter"), Prior->GetBoolField(TEXT("binding_prior_literal_write_verified")));
		TestFalse(TEXT("Invalid Binding literal has no resolved source dependencies"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BoundValue->DefaultValue = TEXT("5.0");
		BoundMapOut->BreakLinkTo(GetMapIn); NativeInput->Pins[0]->MakeLinkTo(GetMapIn);
		// Keep the writer observed through the module output, but NOT upstream
		// of the read. Its presence in final history is insufficient proof.
		auto* NativeMapSink = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*NativeOutput));
		NativeInput->Pins[0]->BreakLinkTo(NativeMapSink); BoundMapOut->MakeLinkTo(NativeMapSink);
		Prior = BindingPrior();
		if (!TestTrue(TEXT("Non-upstream binding writer receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Binding cannot borrow writer from another map branch"), Prior->GetBoolField(TEXT("binding_prior_literal_write_verified")));
		TestFalse(TEXT("Foreign map branch cannot resolve Binding dependencies"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BoundMapOut->BreakLinkTo(NativeMapSink); NativeInput->Pins[0]->MakeLinkTo(NativeMapSink);
		NativeGraph->RemoveNode(BoundSet);
		VariableMetadata->DefaultBinding.SetName(NAME_None);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Invalid Binding fixture metadata edit"));
		TestTrue(TEXT("Invalid Binding remains bounded"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
				TestFalse(TEXT("Invalid Binding never resolves target"), Value->AsObject()->GetObjectField(TEXT("binding_default"))->GetBoolField(TEXT("binding_target_verified")));
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Custom;
		auto* CustomAdd = NewObject<UNiagaraNodeOp>(NativeGraph); NativeGraph->AddNode(CustomAdd); CustomAdd->CreateNewGuid(); CustomAdd->OpName = TEXT("Numeric::Add"); CustomAdd->AllocateDefaultPins();
		for (auto* Pin : CustomAdd->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc)
			Pin->PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetFloatDef());
		CustomAdd->Pins[0]->DefaultValue = TEXT("2.5"); CustomAdd->Pins[1]->DefaultValue = TEXT("3.5"); CustomAdd->Pins[2]->MakeLinkTo(DefaultPin);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Custom dependency fixture edit"));
		TestTrue(TEXT("Native Custom default history inspectable"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		bool CustomResolved = false;
		for (const auto& Value : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
				CustomResolved |= Value->AsObject()->GetObjectField(TEXT("custom_default"))->GetBoolField(TEXT("custom_dependencies_verified"));
		TestTrue(TEXT("Custom dependency resolver reaches actual native read"), CustomResolved);
		// Custom defaults reuse the same contextual map-read resolver as Binding writers.
		auto* CustomSet = NewObject<UNiagaraNode>(NativeGraph, SetClass); NativeGraph->AddNode(CustomSet); CustomSet->CreateNewGuid(); CustomSet->AllocateDefaultPins();
		auto* CustomValue = CustomSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.CustomSource")); CustomValue->DefaultValue = TEXT("9.0");
		auto* CustomMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CustomSet));
		UEdGraphPin* CustomMapOut = nullptr;
		for (auto* Pin : CustomSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) CustomMapOut = Pin;
		auto* CustomGet = NewObject<UNiagaraNode>(NativeGraph, GetClass); NativeGraph->AddNode(CustomGet); CustomGet->CreateNewGuid(); CustomGet->AllocateDefaultPins();
		auto* CustomRead = CustomGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.CustomSource"));
		auto* CustomGetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CustomGet));
		if (!TestNotNull(TEXT("Custom writer map input"), CustomMapIn) || !TestNotNull(TEXT("Custom writer map output"), CustomMapOut)
			|| !TestNotNull(TEXT("Custom Get map input"), CustomGetMap)) return false;
		NativeInput->Pins[0]->BreakLinkTo(GetMapIn); NativeInput->Pins[0]->MakeLinkTo(CustomMapIn);
		CustomMapOut->MakeLinkTo(GetMapIn); CustomMapOut->MakeLinkTo(CustomGetMap); CustomRead->MakeLinkTo(CustomAdd->Pins[0]);
		auto CustomPrior = [&]() -> TSharedPtr<FJsonObject>
		{
			static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Custom map-read fixture"));
			const auto Revision = NativeGraph->GetChangeID(); const bool Dirty = NativeStage->GetOutermost()->IsDirty();
			if (!TestTrue(TEXT("Custom map-read native validation succeeds"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult))) return nullptr;
			TestEqual(TEXT("Custom map-read validation preserves source revision"), NativeGraph->GetChangeID(), Revision);
			TestEqual(TEXT("Custom map-read validation preserves source dirty state"), NativeStage->GetOutermost()->IsDirty(), Dirty);
			const auto History = NativeResult->GetObjectField(TEXT("parameter_map_history"));
			if (!TestTrue(TEXT("Custom map-read has native reads"), History->HasTypedField<EJson::Array>(TEXT("reads")))) return nullptr;
			for (const auto& Value : History->GetArrayField(TEXT("reads")))
				if (Value->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe")) return Value->AsObject()->GetObjectField(TEXT("custom_default"));
			return nullptr;
		};
		auto CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Custom map-read receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Custom default resolves exact native prior writer dependency"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		TestFalse(TEXT("Custom dependency does not certify translator precedence"), CustomReceipt->GetBoolField(TEXT("whole_source_chain_verified")));
		TestFalse(TEXT("Custom dependency does not certify runtime value"), CustomReceipt->GetBoolField(TEXT("runtime_value_verified")));
		const auto& CustomEdges = CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies"));
		if (!TestEqual(TEXT("Custom reports one exact map-read edge"), CustomEdges.Num(), 1)) return false;
		TestEqual(TEXT("Custom edge identifies writer node"), CustomEdges[0]->AsObject()->GetStringField(TEXT("writer_node_id")), CustomSet->NodeGuid.ToString());
		TestEqual(TEXT("Custom edge identifies read pin"), CustomEdges[0]->AsObject()->GetStringField(TEXT("read_pin_id")), CustomRead->PinId.ToString());
		CustomValue->DefaultValue = TEXT("invalid"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Custom invalid writer receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Custom invalid writer literal not certified"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		CustomValue->DefaultValue = TEXT("9.0"); CustomMapOut->BreakLinkTo(CustomGetMap); NativeInput->Pins[0]->MakeLinkTo(CustomGetMap);
		CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Custom sibling map receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Custom cannot borrow writer from sibling map branch"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		NativeInput->Pins[0]->BreakLinkTo(CustomGetMap); CustomMapOut->MakeLinkTo(CustomGetMap);
		CustomAdd->OpName = TEXT("Numeric::Div"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Custom unsupported op receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Custom unsupported operation not certified"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		CustomAdd->OpName = TEXT("Numeric::Add");
		// Keep a real selected function boundary in the persisted MCP fixture.
		auto* BoundaryScript = NewObject<UNiagaraScript>(NativeStage, TEXT("FloatDependencyFunction")); BoundaryScript->SetUsage(ENiagaraScriptUsage::Function);
		auto* BoundarySource = NewObject<UNiagaraScriptSource>(BoundaryScript); BoundaryScript->SetLatestSource(BoundarySource);
		auto* BoundaryGraph = NewObject<UNiagaraGraph>(BoundarySource); BoundarySource->NodeGraph = BoundaryGraph; BoundaryGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* BoundaryInput = NewObject<UNiagaraNodeInput>(BoundaryGraph); BoundaryGraph->AddNode(BoundaryInput); BoundaryInput->CreateNewGuid();
		BoundaryInput->Usage = ENiagaraInputNodeUsage::Parameter; BoundaryInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Value")); BoundaryInput->AllocateDefaultPins();
		auto* BoundaryOutput = NewObject<UNiagaraNodeOutput>(BoundaryGraph); BoundaryGraph->AddNode(BoundaryOutput); BoundaryOutput->CreateNewGuid(); BoundaryOutput->SetUsage(ENiagaraScriptUsage::Function);
		BoundaryOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Result"))); BoundaryOutput->AllocateDefaultPins(); BoundaryInput->Pins[0]->MakeLinkTo(BoundaryOutput->Pins[0]);
		auto* BoundaryCall = NewObject<UNiagaraNodeFunctionCall>(NativeGraph); NativeGraph->AddNode(BoundaryCall); BoundaryCall->CreateNewGuid(); BoundaryCall->FunctionScript = BoundaryScript; BoundaryCall->AllocateDefaultPins();
		if (!TestEqual(TEXT("Contextual function caller pins"), BoundaryCall->Pins.Num(), 2)) return false;
		CustomRead->BreakLinkTo(CustomAdd->Pins[0]); CustomRead->MakeLinkTo(BoundaryCall->Pins[0]); BoundaryCall->Pins[1]->MakeLinkTo(CustomAdd->Pins[0]);
		CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Contextual function Custom receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Function caller argument resolves exact upstream map read"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Native contextual function boundary reported"), CustomReceipt->GetArrayField(TEXT("function_dependencies")).Num(), 1);
		BoundaryCall->Pins[0]->BreakAllPinLinks(); BoundaryCall->Pins[0]->DefaultValue = TEXT("invalid");
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Disconnected function caller fixture"));
		TestTrue(TEXT("Disconnected caller graph returns explicit receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		const auto DisconnectedHistory = NativeResult->GetObjectField(TEXT("parameter_map_history"));
		TestFalse(TEXT("Disconnected caller graph never certifies dataflow"), DisconnectedHistory->GetBoolField(TEXT("complete_dataflow_certificate")));
		TestTrue(TEXT("Disconnected nodes are safety-preflighted without certifying sources"), DisconnectedHistory->GetBoolField(TEXT("preflight_passed")));
		CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Invalid disconnected caller source receipt remains available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Preflight of disconnected nodes cannot certify invalid function argument"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		auto* DisconnectedCycle = NewObject<UNiagaraNodeReroute>(BoundaryGraph);
		BoundaryGraph->AddNode(DisconnectedCycle); DisconnectedCycle->CreateNewGuid(); DisconnectedCycle->AllocateDefaultPins();
		for (auto* Pin : DisconnectedCycle->Pins) Pin->PinType = ReadPin->PinType;
		DisconnectedCycle->Pins[1]->MakeLinkTo(DisconnectedCycle->Pins[0]);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Disconnected function cycle fixture"));
		TestTrue(TEXT("Disconnected function cycle returns bounded receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		TestEqual(TEXT("Disconnected function cycle rejected before native history"), NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetStringField(TEXT("limitation")), FString(TEXT("graph_cycle")));
		DisconnectedCycle->Pins[0]->BreakAllPinLinks(); BoundaryGraph->RemoveNode(DisconnectedCycle);
		CustomRead->MakeLinkTo(BoundaryCall->Pins[0]);
		// Read a locally written float INSIDE the selected function context.
		// Its writer must not be confused with the caller's map or another call.
		auto* InnerMap = NewObject<UNiagaraNodeInput>(BoundaryGraph); BoundaryGraph->AddNode(InnerMap); InnerMap->CreateNewGuid();
		InnerMap->Usage = ENiagaraInputNodeUsage::Parameter; InnerMap->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); InnerMap->AllocateDefaultPins();
		auto* InnerSet = NewObject<UNiagaraNode>(BoundaryGraph, SetClass); BoundaryGraph->AddNode(InnerSet); InnerSet->CreateNewGuid(); InnerSet->AllocateDefaultPins();
		auto* InnerValue = InnerSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.FunctionSource")); InnerValue->DefaultValue = TEXT("7.0");
		auto* InnerMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*InnerSet));
		UEdGraphPin* InnerMapOut = nullptr;
		for (auto* Pin : InnerSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) InnerMapOut = Pin;
		auto* InnerGet = NewObject<UNiagaraNode>(BoundaryGraph, GetClass); BoundaryGraph->AddNode(InnerGet); InnerGet->CreateNewGuid(); InnerGet->AllocateDefaultPins();
		auto* InnerRead = InnerGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.FunctionSource"));
		auto* InnerGetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*InnerGet));
		if (!TestNotNull(TEXT("Function local writer map input"), InnerMapIn) || !TestNotNull(TEXT("Function local writer map output"), InnerMapOut) || !TestNotNull(TEXT("Function local read map input"), InnerGetMap)) return false;
		InnerMap->Pins[0]->MakeLinkTo(InnerMapIn); InnerMapOut->MakeLinkTo(InnerGetMap);
		auto* InnerAdd = NewObject<UNiagaraNodeOp>(BoundaryGraph); BoundaryGraph->AddNode(InnerAdd); InnerAdd->CreateNewGuid(); InnerAdd->OpName = TEXT("Numeric::Add"); InnerAdd->AllocateDefaultPins();
		for (auto* Pin : InnerAdd->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = ReadPin->PinType;
		BoundaryInput->Pins[0]->BreakAllPinLinks(); BoundaryInput->Pins[0]->MakeLinkTo(InnerAdd->Pins[0]); InnerRead->MakeLinkTo(InnerAdd->Pins[1]); InnerAdd->Pins[2]->MakeLinkTo(BoundaryOutput->Pins[0]);
		for (auto* Pin : BoundaryCall->Pins) Pin->BreakAllPinLinks(); NativeGraph->RemoveNode(BoundaryCall);
		BoundaryCall = NewObject<UNiagaraNodeFunctionCall>(NativeGraph); NativeGraph->AddNode(BoundaryCall); BoundaryCall->CreateNewGuid(); BoundaryCall->FunctionScript = BoundaryScript; BoundaryCall->AllocateDefaultPins();
		UEdGraphPin* CallerMap = nullptr; UEdGraphPin* CallerValue = nullptr; UEdGraphPin* CallerResult = nullptr;
		for (auto* Pin : BoundaryCall->Pins)
		{
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Map")) CallerMap = Pin;
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Value")) CallerValue = Pin;
			if (Pin->Direction == EGPD_Output && Pin->PinName == TEXT("Result")) CallerResult = Pin;
		}
		if (!TestNotNull(TEXT("Function caller map"), CallerMap) || !TestNotNull(TEXT("Function caller value"), CallerValue) || !TestNotNull(TEXT("Function caller result"), CallerResult)) return false;
		NativeInput->Pins[0]->MakeLinkTo(CallerMap); CustomRead->MakeLinkTo(CallerValue); CallerResult->MakeLinkTo(CustomAdd->Pins[0]);
		CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Nested function map-read receipt available"), CustomReceipt.IsValid())) return false;
		AddInfo(TEXT("Nested function map read: ") + CustomReceipt->GetStringField(TEXT("limitation")));
		TestTrue(TEXT("Exact function-local map writer resolves"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Outer and function-local map reads both recorded"), CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")).Num(), 2);
		InnerValue->DefaultValue = TEXT("invalid"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Nested invalid writer receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Invalid function-local writer not certified"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); InnerValue->DefaultValue = TEXT("7.0");
		auto* SecondBoundary = NewObject<UNiagaraNodeFunctionCall>(NativeGraph); NativeGraph->AddNode(SecondBoundary); SecondBoundary->CreateNewGuid(); SecondBoundary->FunctionScript = BoundaryScript; SecondBoundary->AllocateDefaultPins();
		auto* BoundaryName = FindFProperty<FStrProperty>(SecondBoundary->GetClass(), TEXT("FunctionDisplayName"));
		if (!TestNotNull(TEXT("Native function alias property"), BoundaryName)) return false;
		BoundaryName->SetPropertyValue_InContainer(SecondBoundary, TEXT("FunctionReadSecondary"));
		UEdGraphPin* SecondValue = nullptr; UEdGraphPin* SecondMapInput = nullptr; UEdGraphPin* SecondResult = nullptr;
		for (auto* Pin : SecondBoundary->Pins)
		{
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Value")) SecondValue = Pin;
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Map")) SecondMapInput = Pin;
			if (Pin->Direction == EGPD_Output && Pin->PinName == TEXT("Result")) SecondResult = Pin;
		}
		if (!TestNotNull(TEXT("Second function caller value"), SecondValue) || !TestNotNull(TEXT("Second function caller map"), SecondMapInput) || !TestNotNull(TEXT("Second function caller result"), SecondResult)) return false;
		SecondValue->DefaultValue = TEXT("4.0"); NativeInput->Pins[0]->MakeLinkTo(SecondMapInput); SecondResult->MakeLinkTo(CustomAdd->Pins[1]);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Repeated local function map receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Function-local reads resolved separately per native alias"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Two distinct function paths retained"), CustomReceipt->GetArrayField(TEXT("function_dependencies")).Num(), 2);
		TSet<FString> InnerPaths;
		for (const auto& Edge : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
			if (Edge->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.FunctionSource")) InnerPaths.Add(Edge->AsObject()->GetStringField(TEXT("relative_call_path_guids")));
		TestEqual(TEXT("Shared inner read pin has distinct caller GUID paths"), InnerPaths.Num(), 2);
		SecondValue->DefaultValue = TEXT("invalid"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Second invalid caller map receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Repeated function does not borrow first caller input"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); SecondValue->DefaultValue = TEXT("4.0");
		// A second function-local read imports a writer through the caller's map
		// argument. Native PreviousWritePin and the physical caller edge must agree.
		auto* ImportedRead = InnerGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.CustomSource"));
		auto* ImportedAdd = NewObject<UNiagaraNodeOp>(BoundaryGraph); BoundaryGraph->AddNode(ImportedAdd); ImportedAdd->CreateNewGuid(); ImportedAdd->OpName = TEXT("Numeric::Add"); ImportedAdd->AllocateDefaultPins();
		for (auto* Pin : ImportedAdd->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = ReadPin->PinType;
		InnerRead->BreakLinkTo(InnerAdd->Pins[1]); InnerRead->MakeLinkTo(ImportedAdd->Pins[0]); ImportedRead->MakeLinkTo(ImportedAdd->Pins[1]); ImportedAdd->Pins[2]->MakeLinkTo(InnerAdd->Pins[1]);
		NativeInput->Pins[0]->BreakLinkTo(CallerMap); NativeInput->Pins[0]->BreakLinkTo(SecondMapInput);
		CustomMapOut->MakeLinkTo(CallerMap); CustomMapOut->MakeLinkTo(SecondMapInput);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Imported map writer receipt available"), CustomReceipt.IsValid())) return false;
		AddInfo(TEXT("Imported map writer: ") + CustomReceipt->GetStringField(TEXT("limitation")));
		TestTrue(TEXT("Native writer reached through both exact caller map inputs"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		int32 ImportedEdges = 0;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
		{
			const auto Edge = Value->AsObject();
			if (Edge->GetNumberField(TEXT("map_argument_boundaries_crossed")) == 1)
			{
				++ImportedEdges;
				TestEqual(TEXT("Imported source is exact outer writer pin"), Edge->GetStringField(TEXT("writer_pin_id")), CustomValue->PinId.ToString());
				TestEqual(TEXT("Imported writer retains caller parent path"), Edge->GetStringField(TEXT("writer_relative_call_path_guids")), FString(TEXT("/")));
			}
		}
		TestEqual(TEXT("Two imported read occurrences proved separately"), ImportedEdges, 2);
		CustomMapOut->BreakLinkTo(SecondMapInput); NativeInput->Pins[0]->MakeLinkTo(SecondMapInput);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Wrong caller map receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Second caller cannot borrow a writer from first caller map branch"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		NativeInput->Pins[0]->BreakLinkTo(SecondMapInput); CustomMapOut->MakeLinkTo(SecondMapInput);
		CustomValue->DefaultValue = TEXT("invalid"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Imported invalid writer receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Imported writer literal must still be valid"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); CustomValue->DefaultValue = TEXT("9.0");
		// Forward the arguments through another selected function graph. The same
		// leaf read now crosses TWO exact map-input boundaries in each caller.
		auto* ForwardScript = NewObject<UNiagaraScript>(NativeStage, TEXT("MapArgumentForwarder")); ForwardScript->SetUsage(ENiagaraScriptUsage::Function);
		auto* ForwardSource = NewObject<UNiagaraScriptSource>(ForwardScript); ForwardScript->SetLatestSource(ForwardSource);
		auto* ForwardGraph = NewObject<UNiagaraGraph>(ForwardSource); ForwardSource->NodeGraph = ForwardGraph; ForwardGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto ForwardInput = [&](const FNiagaraTypeDefinition& Type, const TCHAR* Name)
		{
			auto* Node = NewObject<UNiagaraNodeInput>(ForwardGraph); ForwardGraph->AddNode(Node); Node->CreateNewGuid(); Node->Usage = ENiagaraInputNodeUsage::Parameter;
			Node->Input = FNiagaraVariable(Type, Name); Node->AllocateDefaultPins(); return Node;
		};
		auto* ForwardMap = ForwardInput(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"));
		auto* ForwardValue = ForwardInput(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Value"));
		auto* ForwardCall = NewObject<UNiagaraNodeFunctionCall>(ForwardGraph); ForwardGraph->AddNode(ForwardCall); ForwardCall->CreateNewGuid(); ForwardCall->FunctionScript = BoundaryScript; ForwardCall->AllocateDefaultPins();
		auto* ForwardOutput = NewObject<UNiagaraNodeOutput>(ForwardGraph); ForwardGraph->AddNode(ForwardOutput); ForwardOutput->CreateNewGuid(); ForwardOutput->SetUsage(ENiagaraScriptUsage::Function);
		ForwardOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Result"))); ForwardOutput->AllocateDefaultPins();
		for (auto* Pin : ForwardCall->Pins)
		{
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Map")) ForwardMap->Pins[0]->MakeLinkTo(Pin);
			if (Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Value")) ForwardValue->Pins[0]->MakeLinkTo(Pin);
			if (Pin->Direction == EGPD_Output && Pin->PinName == TEXT("Result")) Pin->MakeLinkTo(ForwardOutput->Pins[0]);
		}
		BoundaryCall->FunctionScript = ForwardScript; SecondBoundary->FunctionScript = ForwardScript;
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Two-boundary Custom receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Custom dependencies cross two native caller maps"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		TestEqual(TEXT("Both wrapper and leaf contexts retained per caller"), CustomReceipt->GetArrayField(TEXT("function_dependencies")).Num(), 4);
		int32 DoubleImports = 0;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
			if (Value->AsObject()->GetNumberField(TEXT("map_argument_boundaries_crossed")) == 2) ++DoubleImports;
		TestEqual(TEXT("Two imported reads cross two boundaries"), DoubleImports, 2);
		CustomMapOut->BreakLinkTo(SecondMapInput); NativeInput->Pins[0]->MakeLinkTo(SecondMapInput);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Two-boundary wrong map receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Two-boundary path still refuses wrong caller branch"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		NativeInput->Pins[0]->BreakLinkTo(SecondMapInput); CustomMapOut->MakeLinkTo(SecondMapInput);
		// Use the complete nested expression as a real Binding target writer.
		// An upstream function returns a map containing a typed writer. Its
		// context is a sibling provider, not an ancestor of the scalar reader.
		auto* ProviderScript = NewObject<UNiagaraScript>(NativeStage, TEXT("MapWriterProvider")); ProviderScript->SetUsage(ENiagaraScriptUsage::Function);
		auto* ProviderSource = NewObject<UNiagaraScriptSource>(ProviderScript); ProviderScript->SetLatestSource(ProviderSource);
		auto* ProviderGraph = NewObject<UNiagaraGraph>(ProviderSource); ProviderSource->NodeGraph = ProviderGraph; ProviderGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* ProviderInput = NewObject<UNiagaraNodeInput>(ProviderGraph); ProviderGraph->AddNode(ProviderInput); ProviderInput->CreateNewGuid(); ProviderInput->Usage = ENiagaraInputNodeUsage::Parameter;
		ProviderInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); ProviderInput->AllocateDefaultPins();
		auto* ProviderSet = NewObject<UNiagaraNode>(ProviderGraph, SetClass); ProviderGraph->AddNode(ProviderSet); ProviderSet->CreateNewGuid(); ProviderSet->AllocateDefaultPins();
		auto* ProviderValue = ProviderSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.FunctionOutputSource")); ProviderValue->DefaultValue = TEXT("11.0");
		auto* ProviderSetIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ProviderSet)); UEdGraphPin* ProviderSetOut = nullptr;
		for (auto* Pin : ProviderSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) ProviderSetOut = Pin;
		auto* ProviderOutput = NewObject<UNiagaraNodeOutput>(ProviderGraph); ProviderGraph->AddNode(ProviderOutput); ProviderOutput->CreateNewGuid(); ProviderOutput->SetUsage(ENiagaraScriptUsage::Function);
		ProviderOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); ProviderOutput->AllocateDefaultPins();
		if (!TestNotNull(TEXT("Provider map writer input"), ProviderSetIn) || !TestNotNull(TEXT("Provider map writer output"), ProviderSetOut)) return false;
		ProviderInput->Pins[0]->MakeLinkTo(ProviderSetIn); ProviderSetOut->MakeLinkTo(ProviderOutput->Pins[0]);
		auto* ProviderCall = NewObject<UNiagaraNodeFunctionCall>(NativeGraph); NativeGraph->AddNode(ProviderCall); ProviderCall->CreateNewGuid(); ProviderCall->FunctionScript = ProviderScript; ProviderCall->AllocateDefaultPins();
		if (!TestEqual(TEXT("Provider caller map input/output"), ProviderCall->Pins.Num(), 2)) return false;
		NativeInput->Pins[0]->BreakLinkTo(CustomMapIn); NativeInput->Pins[0]->MakeLinkTo(ProviderCall->Pins[0]); ProviderCall->Pins[1]->MakeLinkTo(CustomMapIn);
		auto* ProviderRead = CustomGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.FunctionOutputSource")); ProviderRead->MakeLinkTo(SecondValue);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Map-output writer receipt available"), CustomReceipt.IsValid())) return false;
		AddInfo(TEXT("Map-output dependency: ") + CustomReceipt->GetStringField(TEXT("limitation")));
		TestTrue(TEXT("Source writer inside upstream map function resolved"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		int32 ProviderEdges = 0;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
		{
			const auto Edge = Value->AsObject();
			if (Edge->GetNumberField(TEXT("map_output_boundaries_crossed")) == 1)
			{
				++ProviderEdges; TestEqual(TEXT("Provider exact writer pin retained"), Edge->GetStringField(TEXT("writer_pin_id")), ProviderValue->PinId.ToString());
				TestEqual(TEXT("Provider writer path identifies sibling caller"), Edge->GetStringField(TEXT("writer_relative_call_path_guids")), TEXT("/") + ProviderCall->NodeGuid.ToString() + TEXT("/"));
			}
		}
		TestEqual(TEXT("One scalar read proven through function map output"), ProviderEdges, 1);
		ProviderValue->DefaultValue = TEXT("invalid"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Provider invalid literal receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Provider writer literal still strictly validated"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); ProviderValue->DefaultValue = TEXT("11.0");
		ProviderCall->SetEnabledState(ENodeEnabledState::Disabled); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Disabled provider receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Disabled provider cannot certify writer source"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); ProviderCall->SetEnabledState(ENodeEnabledState::Enabled);
		// The outer provider forwards a selected function's map output. Preserve
		// both writer frames instead of treating the inner provider as an ancestor
		// of the scalar reader or borrowing another graph's final write.
		auto* OutputWrapper = NewObject<UNiagaraScript>(NativeStage, TEXT("MapOutputForwarder")); OutputWrapper->SetUsage(ENiagaraScriptUsage::Function);
		auto* OutputWrapperSource = NewObject<UNiagaraScriptSource>(OutputWrapper); OutputWrapper->SetLatestSource(OutputWrapperSource);
		auto* OutputWrapperGraph = NewObject<UNiagaraGraph>(OutputWrapperSource); OutputWrapperSource->NodeGraph = OutputWrapperGraph; OutputWrapperGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* WrapperInput = NewObject<UNiagaraNodeInput>(OutputWrapperGraph); OutputWrapperGraph->AddNode(WrapperInput); WrapperInput->CreateNewGuid(); WrapperInput->Usage = ENiagaraInputNodeUsage::Parameter;
		WrapperInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); WrapperInput->AllocateDefaultPins();
		auto* InnerProviderCall = NewObject<UNiagaraNodeFunctionCall>(OutputWrapperGraph); OutputWrapperGraph->AddNode(InnerProviderCall); InnerProviderCall->CreateNewGuid(); InnerProviderCall->FunctionScript = ProviderScript; InnerProviderCall->AllocateDefaultPins();
		auto* WrapperOutput = NewObject<UNiagaraNodeOutput>(OutputWrapperGraph); OutputWrapperGraph->AddNode(WrapperOutput); WrapperOutput->CreateNewGuid(); WrapperOutput->SetUsage(ENiagaraScriptUsage::Function);
		WrapperOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); WrapperOutput->AllocateDefaultPins();
		if (!TestEqual(TEXT("Inner provider exact map pins"), InnerProviderCall->Pins.Num(), 2)) return false;
		WrapperInput->Pins[0]->MakeLinkTo(InnerProviderCall->Pins[0]); InnerProviderCall->Pins[1]->MakeLinkTo(WrapperOutput->Pins[0]); ProviderCall->FunctionScript = OutputWrapper;
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Two map-output provider receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Nested map-output provider dependencies resolved"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		int32 NestedOutputs = 0;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
		{
			const auto Edge = Value->AsObject();
			if (Edge->GetNumberField(TEXT("map_output_boundaries_crossed")) == 2)
			{
				++NestedOutputs;
				TestEqual(TEXT("Nested provider retains both exact writer frames"), Edge->GetArrayField(TEXT("writer_function_contexts")).Num(), 2);
				TestEqual(TEXT("Nested provider writer path includes both caller GUIDs"), Edge->GetStringField(TEXT("writer_relative_call_path_guids")), TEXT("/") + ProviderCall->NodeGuid.ToString() + TEXT("/") + InnerProviderCall->NodeGuid.ToString() + TEXT("/"));
			}
		}
		TestEqual(TEXT("One source read crosses two map-output boundaries"), NestedOutputs, 1);
		InnerProviderCall->SetEnabledState(ENodeEnabledState::Disabled); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Disabled inner provider receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Disabled inner provider does not certify source"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); InnerProviderCall->SetEnabledState(ENodeEnabledState::Enabled);
		ProviderValue->DefaultValue = TEXT("nan"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Nested provider invalid literal receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Nested output path still checks strict literal"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); ProviderValue->DefaultValue = TEXT("11.0");
		ProviderScript->SetUsage(ENiagaraScriptUsage::Module); ProviderOutput->SetUsage(ENiagaraScriptUsage::Module);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Module provider map-output receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Selected Module provider source resolves through Function wrapper"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		bool ModuleFrameFound = false;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
			for (const auto& Frame : Value->AsObject()->GetArrayField(TEXT("writer_function_contexts")))
				ModuleFrameFound |= Frame->AsObject()->GetNumberField(TEXT("script_usage")) == static_cast<int32>(ENiagaraScriptUsage::Module);
		TestTrue(TEXT("Writer frame records native Module usage"), ModuleFrameFound);
		InnerProviderCall->SetEnabledState(ENodeEnabledState::Disabled); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Disabled Module provider receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Disabled Module provider cannot certify source"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); InnerProviderCall->SetEnabledState(ENodeEnabledState::Enabled);
		// Add an unused scalar output before the map output in both native output
		// declarations and caller pins. Selection must follow the linked map pin,
		// not index zero. This is a source-only fixture, not shader evaluation.
		ProviderOutput->Outputs.Insert(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Auxiliary")), 0);
		auto* AuxiliaryBodyPin = ProviderOutput->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Auxiliary")); AuxiliaryBodyPin->DefaultValue = TEXT("2.0");
		ProviderOutput->Pins.Remove(AuxiliaryBodyPin); ProviderOutput->Pins.Insert(AuxiliaryBodyPin, 0);
		auto* AuxiliaryCallPin = InnerProviderCall->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Auxiliary"));
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Multiple-output provider receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Map output selected by exact linked pin with scalar sibling"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		bool SelectedMapIndexOne = false;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
			for (const auto& Selection : Value->AsObject()->GetArrayField(TEXT("map_output_selections")))
				SelectedMapIndexOne |= Selection->AsObject()->GetNumberField(TEXT("output_count")) == 2
					&& Selection->AsObject()->GetNumberField(TEXT("output_index")) == 1 && Selection->AsObject()->GetStringField(TEXT("output_name")) == TEXT("Map");
		TestTrue(TEXT("Receipt proves map is output index one, not first scalar output"), SelectedMapIndexOne);
		AuxiliaryCallPin->PinName = TEXT("Map"); CustomReceipt = CustomPrior();
		if (!TestTrue(TEXT("Ambiguous caller output receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Duplicate caller output name does not select first match"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified"))); AuxiliaryCallPin->PinName = TEXT("Auxiliary");
		// A second map output bypasses the writer. The completed native history
		// can still contain the other branch's writer; the physical output path
		// must decide whether that writer is valid evidence for this read.
		ProviderOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("BypassMap")));
		auto* BypassBodyPin = ProviderOutput->CreatePin(EGPD_Input, GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(FNiagaraTypeDefinition::GetParameterMapDef()), TEXT("BypassMap"));
		ProviderInput->Pins[0]->MakeLinkTo(BypassBodyPin);
		auto* BypassCallPin = InnerProviderCall->CreatePin(EGPD_Output, BypassBodyPin->PinType, TEXT("BypassMap"));
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Two map-output branch receipt available"), CustomReceipt.IsValid())) return false;
		TestTrue(TEXT("Writer branch remains valid with a separate bypass output"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		bool ThreeOutputsSelected = false;
		for (const auto& Value : CustomReceipt->GetArrayField(TEXT("parameter_read_dependencies")))
			for (const auto& Selection : Value->AsObject()->GetArrayField(TEXT("map_output_selections")))
				ThreeOutputsSelected |= Selection->AsObject()->GetNumberField(TEXT("output_count")) == 3
					&& Selection->AsObject()->GetNumberField(TEXT("output_index")) == 1 && Selection->AsObject()->GetStringField(TEXT("output_name")) == TEXT("Map");
		TestTrue(TEXT("Three-output selection retains exact writer branch"), ThreeOutputsSelected);
		UEdGraphPin* WriterCallPin = nullptr;
		for (auto* Pin : InnerProviderCall->Pins) if (Pin->Direction == EGPD_Output && Pin->PinName == TEXT("Map")) WriterCallPin = Pin;
		if (!TestNotNull(TEXT("Exact provider writer map output"), WriterCallPin)) return false;
		WriterCallPin->BreakLinkTo(WrapperOutput->Pins[0]); BypassCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
		CustomReceipt = CustomPrior(); if (!TestTrue(TEXT("Bypass map-output receipt available"), CustomReceipt.IsValid())) return false;
		TestFalse(TEXT("Bypass cannot borrow writer from the other map output"), CustomReceipt->GetBoolField(TEXT("custom_dependencies_verified")));
		BypassCallPin->BreakLinkTo(WrapperOutput->Pins[0]); WriterCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
		// Direct Binding must resolve the selected map provider itself, not only
		// resolve that provider when hidden inside a Custom expression dependency.
		{
			const auto SavedVariable = VariableMetadata->Variable; const FName SavedReadName = ReadPin->PinName;
			const auto SavedMode = VariableMetadata->DefaultMode; const auto SavedBinding = VariableMetadata->DefaultBinding;
			NativeGraph->GetAllMetaData().Remove(SavedVariable); ReadPin->PinName = TEXT("Local.DirectFunctionBinding");
			VariableMetadata->Variable.SetName(ReadPin->PinName); NativeGraph->GetAllMetaData().Add(VariableMetadata->Variable, VariableMetadata);
			VariableMetadata->DefaultMode = ENiagaraDefaultMode::Binding; VariableMetadata->DefaultBinding.SetName(TEXT("Particles.FunctionOutputSource"));
			// Binding must not retain the former Custom default wire. Native
			// graph PostLoad reclassifies a linked default as Custom, so a saved
			// fixture with inconsistent metadata tests a different source on reopen.
			CustomAdd->Pins[2]->BreakLinkTo(DefaultPin);
			TestTrue(TEXT("Persisted function Binding default is physically unlinked"), DefaultPin->LinkedTo.IsEmpty());
			ON_SCOPE_EXIT
			{
				CustomAdd->Pins[2]->MakeLinkTo(DefaultPin);
				NativeGraph->GetAllMetaData().Remove(VariableMetadata->Variable); VariableMetadata->Variable = SavedVariable;
				NativeGraph->GetAllMetaData().Add(SavedVariable, VariableMetadata); ReadPin->PinName = SavedReadName;
				VariableMetadata->DefaultMode = SavedMode; VariableMetadata->DefaultBinding = SavedBinding;
			};
			auto DirectBinding = [&]() -> TSharedPtr<FJsonObject>
			{
				static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Direct Binding selected function map provider fixture"));
				const FGuid Revision = NativeGraph->GetChangeID(); const bool Dirty = NativeStage->GetOutermost()->IsDirty();
				if (!VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult)) return nullptr;
				TestEqual(TEXT("Direct function Binding validator preserves graph revision"), NativeGraph->GetChangeID(), Revision);
				TestEqual(TEXT("Direct function Binding validator preserves dirty state"), NativeStage->GetOutermost()->IsDirty(), Dirty);
				const auto DirectHistory = NativeResult->GetObjectField(TEXT("parameter_map_history"));
				const TArray<TSharedPtr<FJsonValue>>* DirectReads = nullptr;
				if (!DirectHistory->TryGetArrayField(TEXT("reads"), DirectReads))
				{
					FString Diagnostic; FJsonSerializer::Serialize(DirectHistory.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic));
					AddInfo(TEXT("Direct function Binding native history unavailable: ") + Diagnostic);
					return nullptr;
				}
				for (const auto& Value : *DirectReads)
					if (Value->AsObject()->GetStringField(TEXT("node_id")) == ReadPin->GetOwningNode()->NodeGuid.ToString()
						&& Value->AsObject()->GetStringField(TEXT("pin_id")) == ReadPin->PinId.ToString()) return Value->AsObject();
				return nullptr;
			};
			auto Direct = DirectBinding();
			if (!TestTrue(TEXT("Direct Binding through two selected map outputs has an actual read"), Direct.IsValid())) return false;
			const auto DirectSource = Direct->GetObjectField(TEXT("source_resolution"));
			const auto DirectWriter = Direct->GetObjectField(TEXT("binding_default"));
			if (!DirectSource->GetBoolField(TEXT("read_source_resolved")))
			{ FString Diagnostic; FJsonSerializer::Serialize(Direct.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); AddInfo(TEXT("Direct function Binding diagnostic: ") + Diagnostic); }
			TestTrue(TEXT("Direct function Binding resolves its selected source, not only candidate dependencies"), DirectSource->GetBoolField(TEXT("read_source_resolved")));
			TestTrue(TEXT("Direct function Binding verifies the native typed literal writer"), DirectWriter->GetBoolField(TEXT("binding_prior_literal_write_verified")));
			if (DirectWriter->HasField(TEXT("prior_writer_relative_call_path_guids")))
				TestEqual(TEXT("Direct Binding preserves both selected caller GUIDs"), DirectWriter->GetStringField(TEXT("prior_writer_relative_call_path_guids")), TEXT("/") + ProviderCall->NodeGuid.ToString() + TEXT("/") + InnerProviderCall->NodeGuid.ToString() + TEXT("/"));
			else AddError(TEXT("Direct Binding must provide selected writer call path evidence"));
			TestFalse(TEXT("Direct function Binding does not certify runtime values"), DirectSource->GetBoolField(TEXT("runtime_value_verified")));
			if (DirectSource->GetBoolField(TEXT("read_source_resolved")) && !PersistSourceAcceptanceFixture(*this, CallerStage, NativeGraph, TEXT("SelectedFunctionMapBinding"))) return false;
			WriterCallPin->BreakLinkTo(WrapperOutput->Pins[0]); BypassCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
			Direct = DirectBinding(); if (!TestTrue(TEXT("Direct Binding bypass read is observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Direct Binding cannot borrow another map output's writer"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			BypassCallPin->BreakLinkTo(WrapperOutput->Pins[0]); WriterCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
			ProviderValue->DefaultValue = TEXT("invalid"); Direct = DirectBinding();
			if (!TestTrue(TEXT("Direct Binding invalid provider read is observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Direct Binding rejects an invalid provider literal"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved"))); ProviderValue->DefaultValue = TEXT("11.0");
			InnerProviderCall->SetEnabledState(ENodeEnabledState::Disabled); Direct = DirectBinding();
			if (!TestTrue(TEXT("Direct Binding disabled provider read is observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Direct Binding rejects a disabled provider"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved"))); InnerProviderCall->SetEnabledState(ENodeEnabledState::Enabled);
			Direct = DirectBinding(); if (!TestTrue(TEXT("Restored direct Binding read is observed"), Direct.IsValid())) return false;
			TestTrue(TEXT("Direct function Binding resolves again after fixture restoration"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			// The writer lives two selected map-output frames below the Binding read.
			// Seed that exact context into expression traversal, including map reads
			// that return to the caller through those same map arguments.
			auto* ProviderAdd = NewObject<UNiagaraNodeOp>(ProviderGraph); ProviderGraph->AddNode(ProviderAdd); ProviderAdd->CreateNewGuid();
			ProviderAdd->OpName = TEXT("Numeric::Add"); ProviderAdd->AllocateDefaultPins();
			for (auto* Pin : ProviderAdd->Pins) if (Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pin->PinType = ReadPin->PinType;
			ProviderAdd->Pins[0]->DefaultValue = TEXT("3.0"); ProviderAdd->Pins[1]->DefaultValue = TEXT("4.0");
			ProviderAdd->Pins[2]->MakeLinkTo(ProviderValue);
			ON_SCOPE_EXIT { for (auto* Pin : ProviderAdd->Pins) Pin->BreakAllPinLinks(); ProviderGraph->RemoveNode(ProviderAdd); };
			Direct = DirectBinding(); if (!TestTrue(TEXT("Function expression Binding read observed"), Direct.IsValid())) return false;
			TestTrue(TEXT("Direct Binding resolves expression inside selected function context"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			TestFalse(TEXT("Expression writer is not reported as literal"), Direct->GetObjectField(TEXT("binding_default"))->GetBoolField(TEXT("binding_prior_literal_write_verified")));
			ProviderAdd->Pins[1]->DefaultValue = TEXT("invalid"); Direct = DirectBinding();
			if (!TestTrue(TEXT("Invalid function expression read observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Function expression still rejects invalid literal leaf"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved"))); ProviderAdd->Pins[1]->DefaultValue = TEXT("4.0");
			auto* ExpressionSet = NewObject<UNiagaraNode>(ProviderGraph, SetClass); ProviderGraph->AddNode(ExpressionSet); ExpressionSet->CreateNewGuid(); ExpressionSet->AllocateDefaultPins();
			auto* ExpressionValue = ExpressionSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.ProviderExpressionSource")); ExpressionValue->DefaultValue = TEXT("5.0");
			auto* ExpressionSetIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ExpressionSet)); UEdGraphPin* ExpressionSetOut = nullptr;
			for (auto* Pin : ExpressionSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) ExpressionSetOut = Pin;
			auto* ExpressionGet = NewObject<UNiagaraNode>(ProviderGraph, GetClass); ProviderGraph->AddNode(ExpressionGet); ExpressionGet->CreateNewGuid(); ExpressionGet->AllocateDefaultPins();
			auto* ExpressionRead = ExpressionGet->CreatePin(EGPD_Output, ReadPin->PinType, TEXT("Particles.ProviderExpressionSource"));
			auto* ExpressionGetMap = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ExpressionGet));
			if (!TestNotNull(TEXT("Expression source map input"), ExpressionSetIn) || !TestNotNull(TEXT("Expression source map output"), ExpressionSetOut) || !TestNotNull(TEXT("Expression read map input"), ExpressionGetMap)) return false;
			ProviderInput->Pins[0]->BreakLinkTo(ProviderSetIn); ProviderInput->Pins[0]->MakeLinkTo(ExpressionSetIn);
			ExpressionSetOut->MakeLinkTo(ProviderSetIn); ExpressionSetOut->MakeLinkTo(ExpressionGetMap); ExpressionRead->MakeLinkTo(ProviderAdd->Pins[0]);
			ON_SCOPE_EXIT
			{
				for (auto* Pin : ExpressionGet->Pins) Pin->BreakAllPinLinks(); ProviderGraph->RemoveNode(ExpressionGet);
				for (auto* Pin : ExpressionSet->Pins) Pin->BreakAllPinLinks(); ProviderGraph->RemoveNode(ExpressionSet);
				ProviderInput->Pins[0]->MakeLinkTo(ProviderSetIn);
			};
			Direct = DirectBinding(); if (!TestTrue(TEXT("Function expression local map source read observed"), Direct.IsValid())) return false;
			TestTrue(TEXT("Function expression resolves exact local native map writer"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			const auto LocalDependencies = Direct->GetObjectField(TEXT("binding_default"))->GetObjectField(TEXT("prior_writer_dependencies"));
			TestEqual(TEXT("Function expression observes one local read dependency"), LocalDependencies->GetArrayField(TEXT("parameter_read_dependencies")).Num(), 1);
			for (const auto& Edge : LocalDependencies->GetArrayField(TEXT("parameter_read_dependencies")))
				TestEqual(TEXT("Function expression local writer retains both provider frames"), Edge->AsObject()->GetStringField(TEXT("writer_relative_call_path_guids")), TEXT("/") + ProviderCall->NodeGuid.ToString() + TEXT("/") + InnerProviderCall->NodeGuid.ToString() + TEXT("/"));
			ExpressionValue->DefaultValue = TEXT("invalid"); Direct = DirectBinding();
			if (!TestTrue(TEXT("Function expression invalid map source read observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Function expression rejects invalid local writer"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved"))); ExpressionValue->DefaultValue = TEXT("5.0");
			// Move the existing source writer before the map provider; do not borrow
			// its former write AFTER the provider as source for the nested read.
			ExpressionRead->PinName = TEXT("Particles.CustomSource"); Direct = DirectBinding();
			if (!TestTrue(TEXT("Function expression later caller writer read observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Function expression cannot borrow a later caller write"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			NativeInput->Pins[0]->BreakLinkTo(ProviderCall->Pins[0]); ProviderCall->Pins[1]->BreakLinkTo(CustomMapIn); CustomMapOut->BreakLinkTo(GetMapIn);
			NativeInput->Pins[0]->MakeLinkTo(CustomMapIn); CustomMapOut->MakeLinkTo(ProviderCall->Pins[0]); ProviderCall->Pins[1]->MakeLinkTo(GetMapIn);
			ON_SCOPE_EXIT
			{
				NativeInput->Pins[0]->BreakLinkTo(CustomMapIn); CustomMapOut->BreakLinkTo(ProviderCall->Pins[0]); ProviderCall->Pins[1]->BreakLinkTo(GetMapIn);
				NativeInput->Pins[0]->MakeLinkTo(ProviderCall->Pins[0]); ProviderCall->Pins[1]->MakeLinkTo(CustomMapIn); CustomMapOut->MakeLinkTo(GetMapIn);
			};
			Direct = DirectBinding(); if (!TestTrue(TEXT("Function expression caller map source read observed"), Direct.IsValid())) return false;
			if (!Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")))
			{ FString Diagnostic; FJsonSerializer::Serialize(Direct.ToSharedRef(), TJsonWriterFactory<>::Create(&Diagnostic)); AddInfo(TEXT("Function expression caller source diagnostic: ") + Diagnostic); }
			TestTrue(TEXT("Function expression resolves exact caller source through two map inputs"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")));
			const auto CallerDependencies = Direct->GetObjectField(TEXT("binding_default"))->GetObjectField(TEXT("prior_writer_dependencies"));
			bool CallerSourceFound = false;
			for (const auto& Edge : CallerDependencies->GetArrayField(TEXT("parameter_read_dependencies")))
				CallerSourceFound |= Edge->AsObject()->GetNumberField(TEXT("map_argument_boundaries_crossed")) == 2
					&& Edge->AsObject()->GetStringField(TEXT("writer_relative_call_path_guids")) == TEXT("/")
					&& Edge->AsObject()->GetStringField(TEXT("writer_pin_id")) == CustomValue->PinId.ToString();
			TestTrue(TEXT("Caller source receipt proves exact writer and both input boundaries"), CallerSourceFound);
			if (Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved")) && !PersistSourceAcceptanceFixture(*this, CallerStage, NativeGraph, TEXT("SelectedFunctionExpressionBinding"))) return false;
			CustomValue->DefaultValue = TEXT("invalid"); Direct = DirectBinding();
			if (!TestTrue(TEXT("Function expression invalid caller source read observed"), Direct.IsValid())) return false;
			TestFalse(TEXT("Function expression rejects invalid caller writer"), Direct->GetObjectField(TEXT("source_resolution"))->GetBoolField(TEXT("read_source_resolved"))); CustomValue->DefaultValue = TEXT("9.0");
		}
		auto* NestedBoundSet = NewObject<UNiagaraNode>(NativeGraph, SetClass); NativeGraph->AddNode(NestedBoundSet); NestedBoundSet->CreateNewGuid(); NestedBoundSet->AllocateDefaultPins();
		auto* NestedBoundValue = NestedBoundSet->CreatePin(EGPD_Input, ReadPin->PinType, TEXT("Particles.FunctionBindingSource"));
		auto* NestedBoundMapIn = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*NestedBoundSet)); UEdGraphPin* NestedBoundMapOut = nullptr;
		for (auto* Pin : NestedBoundSet->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) NestedBoundMapOut = Pin;
		if (!TestNotNull(TEXT("Nested Binding writer map input"), NestedBoundMapIn) || !TestNotNull(TEXT("Nested Binding writer map output"), NestedBoundMapOut)) return false;
		CustomMapOut->BreakLinkTo(GetMapIn); CustomMapOut->MakeLinkTo(NestedBoundMapIn); NestedBoundMapOut->MakeLinkTo(GetMapIn);
		CustomAdd->Pins[2]->BreakLinkTo(DefaultPin); CustomAdd->Pins[2]->MakeLinkTo(NestedBoundValue);
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Binding; VariableMetadata->DefaultBinding.SetName(TEXT("Particles.FunctionBindingSource"));
		Prior = BindingPrior(); if (!TestTrue(TEXT("Nested Binding writer receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Binding nested writer dependencies resolved through native context"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		TestFalse(TEXT("Nested Binding expression is not a literal source"), Prior->GetBoolField(TEXT("binding_prior_literal_write_verified")));
		TestFalse(TEXT("Nested Binding does not certify default selection"), Prior->GetBoolField(TEXT("whole_source_chain_verified")));
		TestEqual(TEXT("Binding preserves all four function contexts"), Prior->GetObjectField(TEXT("prior_writer_dependencies"))->GetArrayField(TEXT("function_dependencies")).Num(), 4);
		WriterCallPin->BreakLinkTo(WrapperOutput->Pins[0]); BypassCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
		Prior = BindingPrior(); if (!TestTrue(TEXT("Binding bypass map-output receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Binding expression cannot borrow writer from unused map branch"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		BypassCallPin->BreakLinkTo(WrapperOutput->Pins[0]); WriterCallPin->MakeLinkTo(WrapperOutput->Pins[0]);
		ProviderValue->DefaultValue = TEXT("invalid"); Prior = BindingPrior();
		if (!TestTrue(TEXT("Nested Binding invalid caller receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Binding rejects nested invalid provider literal"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))); ProviderValue->DefaultValue = TEXT("11.0");
		// Two real version sources: exposed old version contains the valid writer,
		// while selected newer version deliberately has an invalid writer literal.
		ProviderScript->CheckVersionDataAvailable(); ProviderScript->EnableVersioning();
		const FGuid ProviderV1 = ProviderScript->GetExposedVersion().VersionGuid;
		InnerProviderCall->SelectedScriptVersion = ProviderV1;
		const FGuid ProviderV2 = ProviderScript->AddNewVersion(1, 1);
		auto* ProviderV2Source = Cast<UNiagaraScriptSource>(ProviderScript->GetSource(ProviderV2));
		if (!TestNotNull(TEXT("Second provider version has separate native source"), ProviderV2Source)) return false;
		UEdGraphPin* VersionWriter = nullptr;
		for (UEdGraphNode* Node : ProviderV2Source->NodeGraph->Nodes)
			for (auto* Pin : Node->Pins) if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == TEXT("Particles.FunctionOutputSource")) VersionWriter = Pin;
		if (!TestNotNull(TEXT("Second version exact source writer"), VersionWriter)) return false;
		VersionWriter->DefaultValue = TEXT("invalid");
		static_cast<UNiagaraScriptSourceBase*>(ProviderV2Source)->MarkNotSynchronized(TEXT("Isolated selected-version literal fixture"));
		InnerProviderCall->SelectedScriptVersion = ProviderV2; Prior = BindingPrior();
		if (!TestTrue(TEXT("Selected bad version Binding receipt available"), Prior.IsValid())) return false;
		TestFalse(TEXT("Selected bad version cannot borrow valid exposed version writer"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		InnerProviderCall->SelectedScriptVersion = ProviderV1; Prior = BindingPrior();
		if (!TestTrue(TEXT("Selected old valid version receipt available"), Prior.IsValid())) return false;
		TestTrue(TEXT("Explicit old version uses its own valid native source"), Prior->GetBoolField(TEXT("binding_prior_source_dependencies_verified")));
		InnerProviderCall->SelectedScriptVersion = FGuid::NewGuid();
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Isolated absent selected version fixture"));
		TestTrue(TEXT("Absent selected version returns safe validator receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		const auto MissingVersionHistory = NativeResult->GetObjectField(TEXT("parameter_map_history"));
		TestFalse(TEXT("Absent selected version cannot certify dataflow"), MissingVersionHistory->GetBoolField(TEXT("complete_dataflow_certificate")));
		TestEqual(TEXT("Absent selected version is explicit before native traversal"), MissingVersionHistory->GetStringField(TEXT("limitation")), FString(TEXT("selected_function_graph_unavailable")));
		InnerProviderCall->SelectedScriptVersion = ProviderV1;
		ProviderOutput->SetUsage(ENiagaraScriptUsage::Function);
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Isolated provider output usage mismatch"));
		TestTrue(TEXT("Wrong selected body output usage returns receipt"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		const auto WrongUsageHistory = NativeResult->GetObjectField(TEXT("parameter_map_history"));
		TestFalse(TEXT("Wrong output usage cannot certify dataflow"), WrongUsageHistory->GetBoolField(TEXT("complete_dataflow_certificate")));
		TestEqual(TEXT("Wrong usage stopped before native precompile"), WrongUsageHistory->GetStringField(TEXT("limitation")), FString(TEXT("selected_function_output_usage_missing_or_ambiguous")));
		ProviderOutput->SetUsage(ENiagaraScriptUsage::Module);
		if (FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistNestedBindingFixture")))
		{
			FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
			if (!TestTrue(TEXT("Nested Binding fixture marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
			Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
			if (!TestTrue(TEXT("Nested Binding marker binds exact trial"), Marker.Equals(Project, ESearchCase::IgnoreCase))) return false;
			const FString PackageName = TEXT("/Game/VFXForge/Tests/NestedBinding_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NScript_NestedBindingProbe");
			const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
			if (!TestFalse(TEXT("Nested Binding fixture never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
			auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
			auto* Persisted = Cast<UNiagaraScript>(StaticDuplicateObject(CallerStage, Package, TEXT("NScript_NestedBindingProbe")));
			auto* Embedded = Persisted ? Cast<UNiagaraScript>(StaticDuplicateObject(NativeStage, Persisted, TEXT("BindingModule"))) : nullptr;
			if (!TestNotNull(TEXT("Nested Binding caller duplicated"), Persisted) || !TestNotNull(TEXT("Nested Binding module embedded"), Embedded)) return false;
			Persisted->ClearFlags(RF_Transient); Persisted->SetFlags(RF_Public | RF_Standalone);
			auto* PersistedSource = Cast<UNiagaraScriptSource>(Persisted->GetLatestSource()); TArray<UNiagaraNodeFunctionCall*> SavedCalls; PersistedSource->NodeGraph->GetNodesOfClass(SavedCalls);
			if (!TestEqual(TEXT("One nested Binding module caller"), SavedCalls.Num(), 1)) return false; SavedCalls[0]->FunctionScript = Embedded;
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true); FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
			if (!TestTrue(TEXT("Nested Binding source fixture saved without compile"), UPackage::SavePackage(Package, Persisted, *Filename, Save))) return false;
			const FString Discovery = FString::Printf(TEXT("{\"script_path\":\"%s\",\"scope\":\"nested_binding_dependencies_not_source_precedence_or_runtime\"}"), *Persisted->GetPathName());
			if (!TestTrue(TEXT("Nested Binding fixture discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(Project / TEXT("Saved/NestedBindingFixture.json"))))) return false;
		}
		CustomAdd->Pins[2]->BreakLinkTo(NestedBoundValue); CustomAdd->Pins[2]->MakeLinkTo(DefaultPin);
		for (auto* Pin : NestedBoundSet->Pins) Pin->BreakAllPinLinks(); NativeGraph->RemoveNode(NestedBoundSet); CustomMapOut->MakeLinkTo(GetMapIn);
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Custom;
		if (FParse::Param(FCommandLine::Get(), TEXT("VFXForgePersistCustomDefaultFixture")))
		{
			FString Marker, Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(Project);
			if (!TestTrue(TEXT("Custom fixture marker exists"), FFileHelper::LoadFileToString(Marker, *(Project / TEXT(".vfxforge-isolated-upgrade"))))) return false;
			Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
			if (!TestTrue(TEXT("Custom fixture marker binds exact trial"), Marker.Equals(Project, ESearchCase::IgnoreCase))) return false;
			const FString PackageName = TEXT("/Game/VFXForge/Tests/CustomDefault_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/NScript_CustomDefaultProbe");
			const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
			if (!TestFalse(TEXT("Custom fixture never overwrites"), IFileManager::Get().FileExists(*Filename))) return false;
			auto* Package = CreatePackage(*PackageName); Package->MarkAsFullyLoaded();
			auto* Persisted = Cast<UNiagaraScript>(StaticDuplicateObject(CallerStage, Package, TEXT("NScript_CustomDefaultProbe")));
			auto* Embedded = Cast<UNiagaraScript>(StaticDuplicateObject(NativeStage, Persisted, TEXT("CustomModule")));
			if (!TestNotNull(TEXT("Custom caller duplicated"), Persisted) || !TestNotNull(TEXT("Custom module embedded"), Embedded)) return false;
			Persisted->ClearFlags(RF_Transient); Persisted->SetFlags(RF_Public | RF_Standalone);
			auto* PersistedSource = Cast<UNiagaraScriptSource>(Persisted->GetLatestSource());
			if (!TestNotNull(TEXT("Custom persisted source"), PersistedSource)) return false;
			TArray<UNiagaraNodeFunctionCall*> Calls; PersistedSource->NodeGraph->GetNodesOfClass(Calls);
			if (!TestEqual(TEXT("Exactly one persisted module call"), Calls.Num(), 1)) return false;
			Calls[0]->FunctionScript = Embedded;
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
			FSavePackageArgs Save; Save.TopLevelFlags = RF_Public | RF_Standalone; Save.SaveFlags = SAVE_NoError;
			if (!TestTrue(TEXT("Custom source fixture saved, not compiled"), UPackage::SavePackage(Package, Persisted, *Filename, Save))) return false;
			const FString Discovery = FString::Printf(TEXT("{\"script_path\":\"%s\",\"scope\":\"source_dependency_fixture_not_compile_or_runtime_certificate\"}"), *Persisted->GetPathName());
			if (!TestTrue(TEXT("Custom fixture discovery saved"), FFileHelper::SaveStringToFile(Discovery, *(Project / TEXT("Saved/CustomDefaultFixture.json"))))) return false;
		}
		CustomRead->BreakAllPinLinks(); CustomMapOut->BreakAllPinLinks(); NativeInput->Pins[0]->BreakLinkTo(CustomMapIn);
		NativeInput->Pins[0]->MakeLinkTo(GetMapIn); NativeGraph->RemoveNode(CustomSet); NativeGraph->RemoveNode(CustomGet);
		CustomAdd->Pins[2]->BreakAllPinLinks();
		NativeGraph->RemoveNode(CustomAdd);
		for (auto* Pin : BoundaryCall->Pins) Pin->BreakAllPinLinks(); NativeGraph->RemoveNode(BoundaryCall);
		for (auto* Pin : SecondBoundary->Pins) Pin->BreakAllPinLinks(); NativeGraph->RemoveNode(SecondBoundary);
		for (auto* Pin : ProviderCall->Pins) Pin->BreakAllPinLinks(); NativeGraph->RemoveNode(ProviderCall);
		VariableMetadata->DefaultMode = ENiagaraDefaultMode::Value;
		static_cast<UNiagaraScriptSourceBase*>(NativeSource)->MarkNotSynchronized(TEXT("Value fixture metadata edit"));
		const auto FinalFixtureChange = NativeGraph->GetChangeID();
		const bool FinalFixtureDirty = NativeStage->GetOutermost()->IsDirty();
		TestTrue(TEXT("Invalid literal remains a read-only result"), VFXForgeNiagaraStackAudit::Validate(NativeArgs, NativeResult));
		TestTrue(TEXT("Final Value receipt must contain reads, not silently skip assertions"), NativeResult->GetObjectField(TEXT("parameter_map_history"))->HasTypedField<EJson::Array>(TEXT("reads")));
		for (const auto& Row : NativeResult->GetObjectField(TEXT("parameter_map_history"))->GetArrayField(TEXT("reads")))
			if (Row->AsObject()->GetStringField(TEXT("variable")) == TEXT("Particles.Probe"))
				TestFalse(TEXT("Malformed float never verified"), Row->AsObject()->GetBoolField(TEXT("finite_float_value_default_verified")));
		TestFalse(TEXT("Native history observation is not a full source certificate"), History->GetBoolField(TEXT("complete_dataflow_certificate")));
		TestEqual(TEXT("Original source identity preserved"), NativeStage->GetLatestSource(), static_cast<UNiagaraScriptSourceBase*>(NativeSource));
		TestTrue(TEXT("Fixture explicitly invalidated graph after metadata edits"), BindingFixtureChange != NativeChange);
		TestEqual(TEXT("Validator preserves final edited fixture revision"), NativeGraph->GetChangeID(), FinalFixtureChange);
		// MarkNotSynchronized above is an explicit test mutation, not a validator write.
		TestEqual(TEXT("Validator preserves final fixture dirty state"), NativeStage->GetOutermost()->IsDirty(), FinalFixtureDirty);
	}
	{
		auto* ReusedStage = NewObject<UNiagaraScript>(GetTransientPackage()); ReusedStage->CheckVersionDataAvailable(); ReusedStage->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
		auto* StageSource = NewObject<UNiagaraScriptSource>(ReusedStage); ReusedStage->SetLatestSource(StageSource);
		auto* StageGraph = NewObject<UNiagaraGraph>(StageSource); StageSource->NodeGraph = StageGraph; StageGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto MakeMapInput = [](UNiagaraGraph* Target)
		{
			auto* Node = NewObject<UNiagaraNodeInput>(Target); Target->AddNode(Node); Node->CreateNewGuid();
			Node->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); Node->Usage = ENiagaraInputNodeUsage::Parameter; Node->AllocateDefaultPins(); return Node;
		};
		auto MakeMapOutput = [](UNiagaraGraph* Target, ENiagaraScriptUsage Usage)
		{
			auto* Node = NewObject<UNiagaraNodeOutput>(Target); Target->AddNode(Node); Node->CreateNewGuid(); Node->SetUsage(Usage);
			Node->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); Node->AllocateDefaultPins(); return Node;
		};
		auto* ReusedModule = NewObject<UNiagaraScript>(GetTransientPackage()); ReusedModule->CheckVersionDataAvailable(); ReusedModule->SetUsage(ENiagaraScriptUsage::Module);
		auto* ModuleSource = NewObject<UNiagaraScriptSource>(ReusedModule); ReusedModule->SetLatestSource(ModuleSource);
		auto* ModuleGraph = NewObject<UNiagaraGraph>(ModuleSource); ModuleSource->NodeGraph = ModuleGraph; ModuleGraph->Schema = UEdGraphSchema_Niagara::StaticClass();
		auto* ModuleInput = MakeMapInput(ModuleGraph); auto* ModuleOutput = MakeMapOutput(ModuleGraph, ENiagaraScriptUsage::Module);
		ModuleInput->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*ModuleOutput)));
		auto* StageInput = MakeMapInput(StageGraph); auto* StageOutput = MakeMapOutput(StageGraph, ENiagaraScriptUsage::ParticleUpdateScript);
		UEdGraphPin* Upstream = StageInput->Pins[0];
		for (int32 Index = 0; Index < 2; ++Index)
		{
			auto* Call = NewObject<UNiagaraNodeFunctionCall>(StageGraph); StageGraph->AddNode(Call); Call->CreateNewGuid(); Call->FunctionScript = ReusedModule;
			Call->AllocateDefaultPins();
			auto* In = const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Call));
			UEdGraphPin* Out = nullptr;
			for (auto* Pin : Call->Pins) if (Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) Out = Pin;
			if (!TestNotNull(TEXT("Repeated function input"), In) || !TestNotNull(TEXT("Repeated function output"), Out)) return false;
			Upstream->MakeLinkTo(In); Upstream = Out;
		}
		Upstream->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*StageOutput)));
		auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("script_path"), ReusedStage->GetPathName()); TSharedPtr<FJsonObject> Receipt;
		TestTrue(TEXT("Repeated function graph has distinct call contexts"), VFXForgeNiagaraStackAudit::Validate(Request, Receipt));
		auto History = Receipt->GetObjectField(TEXT("parameter_map_history"));
		TestTrue(TEXT("Repeated function preflight passes"), History->GetBoolField(TEXT("preflight_passed")));
		TestEqual(TEXT("Both function expansions accounted"), History->GetArrayField(TEXT("call_contexts")).Num(), 2);
		TestEqual(TEXT("Native history supports reused graph fixture"), History->GetStringField(TEXT("status")), FString(TEXT("native_history_observed_not_source_validated")));
	}
	UNiagaraScript* Stage = NewObject<UNiagaraScript>(GetTransientPackage()); Stage->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
	UNiagaraScriptSource* Source = NewObject<UNiagaraScriptSource>(Stage); Stage->SetLatestSource(Source);
	UNiagaraGraph* Graph = NewObject<UNiagaraGraph>(Source); Source->NodeGraph = Graph;
	Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
	UNiagaraNodeOutput* Output = NewObject<UNiagaraNodeOutput>(Graph); Graph->AddNode(Output); Output->CreateNewGuid();
	Output->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript); Output->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); Output->AllocateDefaultPins();
	auto Module = [&]()
	{
		auto* Node = NewObject<UNiagaraNodeFunctionCall>(Graph); Graph->AddNode(Node); Node->CreateNewGuid();
		Node->FunctionScript = NewObject<UNiagaraScript>(Node); Node->FunctionScript->SetUsage(ENiagaraScriptUsage::Module);
		Node->FunctionScript->CheckVersionDataAvailable();
		Node->CreatePin(EGPD_Input, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetParameterMapDef().GetScriptStruct(), TEXT("MapIn"));
		Node->CreatePin(EGPD_Output, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetParameterMapDef().GetScriptStruct(), TEXT("MapOut"));
		Node->SetEnabledState(ENodeEnabledState::Enabled);
		return Node;
	};
	auto* Provider = Module(); auto* Consumer = Module();
	if (!TestNotNull(TEXT("Provider version metadata exists"), Provider->GetScriptData()) || !TestNotNull(TEXT("Consumer version metadata exists"), Consumer->GetScriptData())) return false;
	auto* Input = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(Input); Input->CreateNewGuid();
	Input->CreatePin(EGPD_Output, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetParameterMapDef().GetScriptStruct(), TEXT("Map"));
	Input->Pins[0]->MakeLinkTo(Provider->Pins[0]); Provider->Pins[1]->MakeLinkTo(Consumer->Pins[0]);
	Consumer->Pins[1]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Output)));
	Provider->GetScriptData()->ProvidedDependencies.Add(TEXT("IntegratesMotion"));
	FNiagaraModuleDependency Dependency; Dependency.Id = TEXT("IntegratesMotion");
	Consumer->GetScriptData()->RequiredDependencies.Add(Dependency);
	TSharedRef<FJsonObject> Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("script_path"), Stage->GetPathName());
	TSharedPtr<FJsonObject> Result;
	FVFXForgeToolRegistry Registry; VFXForgeNiagaraStackAudit::Register(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return false; }));
	const bool Dirty = Stage->GetOutermost()->IsDirty();
	if (!TestTrue(TEXT("Registered audit bypasses authoring gate"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("validate_niagara_stack"), Args, Result))) return false;
	TestEqual(TEXT("Native dependency satisfied"), Result->GetStringField(TEXT("status")), FString(TEXT("satisfied_declared_dependencies")));
	TestFalse(TEXT("No false dataflow certificate"), Result->GetBoolField(TEXT("variable_dataflow_checked")));
	TestEqual(TEXT("Missing selected function graph is explicit"), Result->GetObjectField(TEXT("parameter_map_history"))->GetStringField(TEXT("limitation")), FString(TEXT("selected_function_graph_unavailable")));
	auto* CyclePin = Input->CreatePin(EGPD_Input, UEdGraphSchema_Niagara::PinCategoryType, FNiagaraTypeDefinition::GetFloatDef().GetScriptStruct(), TEXT("CycleProbe"));
	CyclePin->MakeLinkTo(Consumer->Pins[1]);
	TestTrue(TEXT("Data-edge cycle returns read-only limitation"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Preflight detects cycle outside stack map chain"), Result->GetObjectField(TEXT("parameter_map_history"))->GetStringField(TEXT("limitation")), FString(TEXT("graph_cycle")));
	CyclePin->BreakAllPinLinks(); Input->RemovePin(CyclePin);
	TestEqual(TEXT("Dirty state preserved"), Stage->GetOutermost()->IsDirty(), Dirty);
	Consumer->GetScriptData()->RequiredDependencies[0].RequiredVersion = TEXT("999.0");
	TestTrue(TEXT("Version mismatch read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Wrong provider version unmet"), Result->GetNumberField(TEXT("unmet_count")), 1.0);
	Consumer->GetScriptData()->RequiredDependencies[0].RequiredVersion.Empty();
	UNiagaraScript* StoredProviderScript = Provider->FunctionScript;
	Provider->FunctionScript = nullptr;
	TestTrue(TEXT("Missing provider metadata read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Missing metadata unknown, not false missing-provider proof"), Result->GetStringField(TEXT("status")), FString(TEXT("unknown")));
	Provider->FunctionScript = StoredProviderScript;
	Provider->SetEnabledState(ENodeEnabledState::Disabled);
	TestTrue(TEXT("Disabled provider produces receipt"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Disabled provider unmet"), Result->GetNumberField(TEXT("unmet_count")), 1.0);
	Provider->SetEnabledState(ENodeEnabledState::Enabled);
	Consumer->GetScriptData()->RequiredDependencies[0].Type = ENiagaraModuleDependencyType::PostDependency;
	TestTrue(TEXT("Wrong order read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Wrong order unmet"), Result->GetNumberField(TEXT("unmet_count")), 1.0);
	Consumer->GetScriptData()->RequiredDependencies[0].ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
	TestTrue(TEXT("Cross-stage dependency read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Cross-stage is unknown not failure/pass"), Result->GetStringField(TEXT("status")), FString(TEXT("unknown")));
	Consumer->GetScriptData()->RequiredDependencies[0].OnlyEvaluateInScriptUsage = 1 << static_cast<int32>(ENiagaraModuleDependencyUsage::Spawn);
	TestTrue(TEXT("Inapplicable phase read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("No applicable dependency is not a clean-dataflow claim"), Result->GetStringField(TEXT("status")), FString(TEXT("no_applicable_declared_dependencies")));
	Consumer->GetScriptData()->RequiredDependencies[0] = Dependency;
	Consumer->GetScriptData()->RequiredDependencies[0].ScriptConstraint=ENiagaraModuleDependencyScriptConstraint::AllScripts;
	TestTrue(TEXT("Ordered-stage audit produces receipt"),VFXForgeNiagaraStackAudit::ValidateStages({Stage},Result));
	TestEqual(TEXT("AllScripts includes same-stage ordered provider"),Result->GetStringField(TEXT("cross_stage_status")),FString(TEXT("satisfied_declared_dependencies")));
	auto* SpawnStage=NewObject<UNiagaraScript>(GetTransientPackage()); SpawnStage->SetUsage(ENiagaraScriptUsage::ParticleSpawnScript);
	auto* SpawnSource=NewObject<UNiagaraScriptSource>(SpawnStage); SpawnStage->SetLatestSource(SpawnSource);
	auto* UpdateGraph=Graph; Graph=NewObject<UNiagaraGraph>(SpawnSource); SpawnSource->NodeGraph=Graph; Graph->Schema=UEdGraphSchema_Niagara::StaticClass();
	auto* SpawnProvider=Module(); SpawnProvider->GetScriptData()->ProvidedDependencies.Add(Dependency.Id);
	auto* SpawnInput=NewObject<UNiagaraNodeInput>(Graph);Graph->AddNode(SpawnInput);SpawnInput->CreateNewGuid();
	SpawnInput->CreatePin(EGPD_Output,UEdGraphSchema_Niagara::PinCategoryType,FNiagaraTypeDefinition::GetParameterMapDef().GetScriptStruct(),TEXT("Map"));
	auto* SpawnOutput=NewObject<UNiagaraNodeOutput>(Graph);Graph->AddNode(SpawnOutput);SpawnOutput->CreateNewGuid();SpawnOutput->SetUsage(ENiagaraScriptUsage::ParticleSpawnScript);
	SpawnOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(),TEXT("Map")));SpawnOutput->AllocateDefaultPins();
	SpawnInput->Pins[0]->MakeLinkTo(SpawnProvider->Pins[0]);SpawnProvider->Pins[1]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*SpawnOutput)));
	Graph=UpdateGraph;Provider->SetEnabledState(ENodeEnabledState::Disabled);
	TestTrue(TEXT("Cross-stage dependency read"),VFXForgeNiagaraStackAudit::ValidateStages({SpawnStage,Stage},Result));
	TestEqual(TEXT("Native earlier stage provider satisfies AllScripts"),Result->GetStringField(TEXT("cross_stage_status")),FString(TEXT("satisfied_declared_dependencies")));
	SpawnStage->SetUsage(ENiagaraScriptUsage::ParticleSpawnScriptInterpolated);
	TestTrue(TEXT("Interpolated spawn script resolves equivalent spawn graph output"),VFXForgeNiagaraStackAudit::ValidateStages({SpawnStage,Stage},Result));
	TestEqual(TEXT("Interpolated spawn preserves cross-stage dependency"),Result->GetStringField(TEXT("cross_stage_status")),FString(TEXT("satisfied_declared_dependencies")));
	Consumer->GetScriptData()->RequiredDependencies[0].RequiredVersion=TEXT("999.0");
	TestTrue(TEXT("Cross-stage wrong version read"),VFXForgeNiagaraStackAudit::ValidateStages({SpawnStage,Stage},Result));
	TestEqual(TEXT("Cross-stage version mismatch unmet"),Result->GetNumberField(TEXT("cross_stage_unmet_count")),1.0);
	Consumer->GetScriptData()->RequiredDependencies[0].RequiredVersion.Empty();
	SpawnProvider->SetEnabledState(ENodeEnabledState::DevelopmentOnly);
	TestTrue(TEXT("Cross-stage development-only provider read"),VFXForgeNiagaraStackAudit::ValidateStages({SpawnStage,Stage},Result));
	TestEqual(TEXT("Development-only execution not guessed"),Result->GetStringField(TEXT("cross_stage_status")),FString(TEXT("unknown")));
	SpawnProvider->SetEnabledState(ENodeEnabledState::Enabled);
	SpawnProvider->SetEnabledState(ENodeEnabledState::Disabled);
	TestTrue(TEXT("Disabled cross-stage provider read"),VFXForgeNiagaraStackAudit::ValidateStages({SpawnStage,Stage},Result));
	TestEqual(TEXT("Disabled cross-stage provider unmet"),Result->GetNumberField(TEXT("cross_stage_unmet_count")),1.0);
	SpawnProvider->SetEnabledState(ENodeEnabledState::Enabled);
	TestTrue(TEXT("Reversed stage order read"),VFXForgeNiagaraStackAudit::ValidateStages({Stage,SpawnStage},Result));
	TestEqual(TEXT("Later stage cannot satisfy predependency"),Result->GetNumberField(TEXT("cross_stage_unmet_count")),1.0);
	TestFalse(TEXT("Duplicate stages refuse"),VFXForgeNiagaraStackAudit::ValidateStages({Stage,Stage},Result));
	Provider->SetEnabledState(ENodeEnabledState::Enabled);Consumer->GetScriptData()->RequiredDependencies[0]=Dependency;
	Provider->GetScriptData()->ProvidedDependencies.Empty();
	TestTrue(TEXT("Absent provider read"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Absent provider unmet"), Result->GetNumberField(TEXT("unmet_count")), 1.0);
	Provider->Pins[0]->BreakAllPinLinks(); Consumer->Pins[1]->MakeLinkTo(Provider->Pins[0]);
	TestFalse(TEXT("Cycle refuses, never hangs"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	TestEqual(TEXT("Cycle refusal code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STACK_CYCLE_OR_FOREIGN_NODE")));
	Args->SetNumberField(TEXT("script_path"), 1);
	TestFalse(TEXT("Wrong JSON type refuses"), VFXForgeNiagaraStackAudit::Validate(Args, Result));
	return true;
}
#endif
