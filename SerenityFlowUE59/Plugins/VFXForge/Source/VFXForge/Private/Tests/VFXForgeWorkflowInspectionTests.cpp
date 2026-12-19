#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionInstance.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "UObject/Package.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraParameterStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeNiagaraValueCodec.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeFunctionInspectionTest, "VFXForge.WorkflowUpgrade.FunctionInspection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeFunctionInspectionTest::RunTest(const FString&)
{
	UPackage* Package = CreatePackage(*(TEXT("/Temp/ForgeInspect_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	auto* Function = NewObject<UMaterialFunction>(Package, TEXT("MF_Probe"), RF_Public | RF_Transient);
	auto* Parameter = NewObject<UMaterialExpressionScalarParameter>(Function);
	Parameter->ParameterName = TEXT("Amount"); Parameter->DefaultValue = 0.5f;
	Parameter->MaterialExpressionGuid = FGuid::NewGuid();
	auto* Output = NewObject<UMaterialExpressionFunctionOutput>(Function);
	Output->MaterialExpressionGuid = FGuid::NewGuid(); Output->Id = FGuid::NewGuid(); Output->A.Connect(0, Parameter);
	Function->GetExpressionCollection().AddExpression(Parameter);
	Function->GetExpressionCollection().AddExpression(Output);
	auto* Instance = NewObject<UMaterialFunctionInstance>(Package, TEXT("MFI_Probe"), RF_Public | RF_Transient);
	Instance->SetParent(Function);
	Package->SetDirtyFlag(false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Reads MF without editor"), FVFXForgeMaterialInspection::Inspect(Function->GetPathName(), 100, Result))) return false;
	TestEqual(TEXT("Two function expressions"), Result->GetIntegerField(TEXT("expression_count")), 2);
	TestFalse(TEXT("Function has no material blend mode"), Result->HasField(TEXT("blend_mode")));
	TestEqual(TEXT("Function connection preserved"), Result->GetArrayField(TEXT("expressions"))[1]->AsObject()->GetArrayField(TEXT("input_connections")).Num(), 1);
	TestTrue(TEXT("Reads instance base graph"), FVFXForgeMaterialInspection::Inspect(Instance->GetPathName(), 100, Result));
	TestEqual(TEXT("Reports actual graph owner"), Result->GetStringField(TEXT("graph_owner_path")), Function->GetPathName());
	TestEqual(TEXT("Preserves requested asset identity"), Result->GetStringField(TEXT("asset_path")), Instance->GetPathName());
	TestFalse(TEXT("Does not claim instance overrides baked in"), Result->GetBoolField(TEXT("instance_overrides_applied_to_graph")));
	TestTrue(TEXT("Honors node limit"), FVFXForgeMaterialInspection::Inspect(Function->GetPathName(), 1, Result));
	TestTrue(TEXT("Truncation explicit"), Result->GetBoolField(TEXT("truncated")));
	FString Code, Message;
	TestNull(TEXT("Mutation loader still rejects MF"), FVFXForgeMaterialInspection::LoadMaterial(Function->GetPathName(), Code, Message));
	TestFalse(TEXT("Read did not dirty package"), Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeAssetDefaultTest, "VFXForge.WorkflowUpgrade.AssetDefaults", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeAssetDefaultTest::RunTest(const FString&)
{
	FNiagaraParameterStore Store;
	FNiagaraVariable Speed(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Speed"));
	Speed.SetValue(300.0f); Store.AddParameter(Speed);
	Store.SetParameterData(Speed.GetData(), Speed);
	bool bSupported = false;
	auto Value = VFXForgeNiagaraValueCodec::ReadAssetDefault(Store, Speed, bSupported);
	TestTrue(TEXT("Float supported"), bSupported);
	TestEqual(TEXT("Reads current stored default"), Value->AsNumber(), 300.0);
	FNiagaraVariable Vector(FNiagaraTypeDefinition::GetVec3Def(), TEXT("User.Direction"));
	Vector.SetValue(FVector3f(1,2,3)); Store.AddParameter(Vector); Store.SetParameterData(Vector.GetData(), Vector);
	Value = VFXForgeNiagaraValueCodec::ReadAssetDefault(Store, Vector, bSupported);
	TestTrue(TEXT("Vector supported"), bSupported);
	TestEqual(TEXT("Vector component preserved"), Value->AsObject()->GetNumberField(TEXT("z")), 3.0);
	Value = VFXForgeNiagaraValueCodec::ReadAssetDefault(Store, FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Missing")), bSupported);
	TestFalse(TEXT("Missing default not invented"), bSupported);
	TestTrue(TEXT("Missing default is null"), Value->IsNull());
	Value = VFXForgeNiagaraValueCodec::ReadAssetDefault(Store, FNiagaraVariableBase(FNiagaraTypeDefinition::GetIntDef(), TEXT("User.Speed")), bSupported);
	TestFalse(TEXT("Wrong type is not reinterpreted"), bSupported);
	return true;
}
#endif
