#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "VFXForgeTestProjectGuard.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
/** Scoped RAII cleanup ensuring all in-memory created test assets are torn down fail-closed. */
struct FScopedWorkflowFixture
{
	TArray<TWeakObjectPtr<UObject>> TrackedAssets;

	~FScopedWorkflowFixture()
	{
		for (int32 Idx = TrackedAssets.Num() - 1; Idx >= 0; --Idx)
		{
			if (UObject* Asset = TrackedAssets[Idx].Get())
			{
				if (UPackage* Pkg = Asset->GetOutermost())
				{
					Pkg->SetDirtyFlag(false);
				}
				FAssetRegistryModule::AssetDeleted(Asset);
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
				Asset->MarkAsGarbage();
			}
		}
		TrackedAssets.Reset();
	}
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMcpNiagaraWorkflowTest,
	"VFXForge.MCP.NiagaraWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMcpNiagaraWorkflowTest::RunTest(const FString& Parameters)
{
	// 1. Runner identity check: require actual project directory matches intended root
	if (!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this)) return false;

	// Scoped RAII fixture cleanup covers all early returns
	FScopedWorkflowFixture FixtureCleanup;

	// 2. Local toolset, registry, and server initialization
	// NiagaraToolset is kept alive on stack longer than Server
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset NiagaraToolset;
	NiagaraToolset.RegisterTools(Registry);
	FVFXForgeMcpServer Server(Registry);

	// JSON-RPC helper lambdas
	auto SerializeJson = [](const TSharedRef<FJsonObject>& Object) -> FString
	{
		FString Output;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
		FJsonSerializer::Serialize(Object, Writer);
		return Output;
	};

	auto SendJsonRpc = [&](const FString& Body, const FString& InSessionId, FString& OutNewSessionId, bool& bOutIsNotification) -> TSharedPtr<FJsonObject>
	{
		bOutIsNotification = false;
		TMap<FString, TArray<FString>> Headers;
		if (!InSessionId.IsEmpty())
		{
			Headers.Add(TEXT("Mcp-Session-Id"), { InSessionId });
		}
		return Server.HandleJsonRpcRequest(Body, Headers, bOutIsNotification, OutNewSessionId);
	};

	auto SendRequest = [&](int32 Id, const FString& Method, const TSharedPtr<FJsonObject>& Params, const FString& InSessionId, FString& OutNewSessionId) -> TSharedPtr<FJsonObject>
	{
		TSharedRef<FJsonObject> ReqObj = MakeShared<FJsonObject>();
		ReqObj->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
		ReqObj->SetNumberField(TEXT("id"), Id);
		ReqObj->SetStringField(TEXT("method"), Method);
		if (Params.IsValid())
		{
			ReqObj->SetObjectField(TEXT("params"), Params.ToSharedRef());
		}
		bool bIsNotif = false;
		return SendJsonRpc(SerializeJson(ReqObj), InSessionId, OutNewSessionId, bIsNotif);
	};

	auto ExtractCallResult = [&](const TSharedPtr<FJsonObject>& Resp, int32 ExpectedId, TSharedPtr<FJsonObject>& OutStructured) -> bool
	{
		if (!Resp.IsValid())
		{
			AddError(TEXT("JSON-RPC response is null"));
			return false;
		}
		if (!TestEqual(TEXT("jsonrpc version is 2.0"), Resp->GetStringField(TEXT("jsonrpc")), TEXT("2.0")))
		{
			return false;
		}
		if (!TestEqual(TEXT("Response id correlates with request id"), Resp->GetIntegerField(TEXT("id")), ExpectedId))
		{
			return false;
		}
		if (Resp->HasField(TEXT("error")))
		{
			const TSharedPtr<FJsonObject>* ErrObj = nullptr;
			Resp->TryGetObjectField(TEXT("error"), ErrObj);
			AddError(FString::Printf(TEXT("Unexpected JSON-RPC error: code=%d message=%s"),
				ErrObj && (*ErrObj).IsValid() ? (*ErrObj)->GetIntegerField(TEXT("code")) : 0,
				ErrObj && (*ErrObj).IsValid() ? *(*ErrObj)->GetStringField(TEXT("message")) : TEXT("")));
			return false;
		}
		const TSharedPtr<FJsonObject>* ResultObj = nullptr;
		if (!TestTrue(TEXT("Response has result object"), Resp->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj && (*ResultObj).IsValid()))
		{
			return false;
		}
		if (!TestFalse(TEXT("call_tool result isError is false"), (*ResultObj)->GetBoolField(TEXT("isError"))))
		{
			const TSharedPtr<FJsonObject>* ErrStruct = nullptr;
			FString ErrMsg;
			if ((*ResultObj)->TryGetObjectField(TEXT("structuredContent"), ErrStruct) && ErrStruct && (*ErrStruct).IsValid())
			{
				ErrMsg = FString::Printf(TEXT("code=%s message=%s"),
					*(*ErrStruct)->GetStringField(TEXT("error_code")),
					*(*ErrStruct)->GetStringField(TEXT("error_message")));
			}
			AddError(FString::Printf(TEXT("Tool execution failed with isError=true (%s)"), *ErrMsg));
			return false;
		}
		const TSharedPtr<FJsonObject>* StructuredObj = nullptr;
		if (!TestTrue(TEXT("Result has structuredContent"), (*ResultObj)->TryGetObjectField(TEXT("structuredContent"), StructuredObj) && StructuredObj && (*StructuredObj).IsValid()))
		{
			return false;
		}
		OutStructured = *StructuredObj;
		return TestTrue(TEXT("structuredContent reports success is true"), OutStructured->GetBoolField(TEXT("success")));
	};

	auto SendCallMetaTool = [&](int32 Id, const FString& MetaToolName, const TSharedRef<FJsonObject>& Arguments, const FString& InSessionId, TSharedPtr<FJsonObject>& OutStructured) -> bool
	{
		TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
		CallParams->SetStringField(TEXT("name"), MetaToolName);
		CallParams->SetObjectField(TEXT("arguments"), Arguments);

		FString UnusedSession;
		TSharedPtr<FJsonObject> Resp = SendRequest(Id, TEXT("tools/call"), CallParams, InSessionId, UnusedSession);
		return ExtractCallResult(Resp, Id, OutStructured);
	};

	auto SendCallTool = [&](int32 Id, const FString& ToolsetName, const FString& ToolName, const TSharedRef<FJsonObject>& Arguments, const FString& InSessionId, TSharedPtr<FJsonObject>& OutStructured) -> bool
	{
		TSharedRef<FJsonObject> MetaArgs = MakeShared<FJsonObject>();
		MetaArgs->SetStringField(TEXT("toolset_name"), ToolsetName);
		MetaArgs->SetStringField(TEXT("tool_name"), ToolName);
		MetaArgs->SetObjectField(TEXT("arguments"), Arguments);
		return SendCallMetaTool(Id, TEXT("call_tool"), MetaArgs, InSessionId, OutStructured);
	};

	// 3. Handshake phase
	// 3a. Initialize request
	FString SessionId;
	TSharedRef<FJsonObject> InitParams = MakeShared<FJsonObject>();
	InitParams->SetStringField(TEXT("protocolVersion"), TEXT("2025-03-26"));
	TSharedPtr<FJsonObject> InitResp = SendRequest(1, TEXT("initialize"), InitParams, TEXT(""), SessionId);
	if (!TestNotNull(TEXT("Initialize response received"), InitResp.Get())) return false;
	if (!TestEqual(TEXT("Initialize jsonrpc is 2.0"), InitResp->GetStringField(TEXT("jsonrpc")), TEXT("2.0"))) return false;
	if (!TestEqual(TEXT("Initialize id correlates with 1"), InitResp->GetIntegerField(TEXT("id")), 1)) return false;
	if (!TestTrue(TEXT("Initialize yields non-empty session ID"), !SessionId.IsEmpty())) return false;
	const TSharedPtr<FJsonObject>* InitResult = nullptr;
	if (!TestTrue(TEXT("Initialize returns result"), InitResp->TryGetObjectField(TEXT("result"), InitResult) && InitResult && (*InitResult).IsValid())) return false;
	TestEqual(TEXT("Protocol version matches 2025-03-26"), (*InitResult)->GetStringField(TEXT("protocolVersion")), TEXT("2025-03-26"));

	// 3b. Missing/invalid-session refusal check
	FString UnusedSession;
	TSharedPtr<FJsonObject> MissingSessionResp = SendRequest(2, TEXT("tools/list"), nullptr, TEXT(""), UnusedSession);
	if (!TestNotNull(TEXT("Missing session response received"), MissingSessionResp.Get())) return false;
	if (!TestEqual(TEXT("Missing session jsonrpc is 2.0"), MissingSessionResp->GetStringField(TEXT("jsonrpc")), TEXT("2.0"))) return false;
	if (!TestEqual(TEXT("Missing session id is 2"), MissingSessionResp->GetIntegerField(TEXT("id")), 2)) return false;
	const TSharedPtr<FJsonObject>* MissingErrObj = nullptr;
	if (!TestTrue(TEXT("Missing session rejected with error"), MissingSessionResp->TryGetObjectField(TEXT("error"), MissingErrObj) && MissingErrObj && (*MissingErrObj).IsValid())) return false;
	TestEqual(TEXT("Missing session error code is -32001"), (*MissingErrObj)->GetIntegerField(TEXT("code")), -32001);

	// 3c. notifications/initialized handshake completion (no id)
	bool bIsInitializedNotif = false;
	SendJsonRpc(TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), SessionId, UnusedSession, bIsInitializedNotif);
	TestTrue(TEXT("notifications/initialized recognized as notification"), bIsInitializedNotif);

	// 4. Canonical Discovery phase
	// 4a. tools/list verification
	TSharedPtr<FJsonObject> ToolsListResp = SendRequest(3, TEXT("tools/list"), nullptr, SessionId, UnusedSession);
	if (!TestNotNull(TEXT("tools/list response received"), ToolsListResp.Get())) return false;
	if (!TestEqual(TEXT("tools/list jsonrpc is 2.0"), ToolsListResp->GetStringField(TEXT("jsonrpc")), TEXT("2.0"))) return false;
	if (!TestEqual(TEXT("tools/list id is 3"), ToolsListResp->GetIntegerField(TEXT("id")), 3)) return false;
	const TSharedPtr<FJsonObject>* ToolsListResult = nullptr;
	if (!TestTrue(TEXT("tools/list returns result"), ToolsListResp->TryGetObjectField(TEXT("result"), ToolsListResult) && ToolsListResult && (*ToolsListResult).IsValid())) return false;
	const TArray<TSharedPtr<FJsonValue>>* ToolsArray = nullptr;
	TestTrue(TEXT("tools/list result has tools array"), (*ToolsListResult)->TryGetArrayField(TEXT("tools"), ToolsArray) && ToolsArray != nullptr);

	// 4b. describe_toolset for Niagara and exact schema assertions for the 4 used tools
	TSharedRef<FJsonObject> DescribeArgs = MakeShared<FJsonObject>();
	DescribeArgs->SetStringField(TEXT("toolset_name"), TEXT("Niagara"));
	TSharedPtr<FJsonObject> DescribeStructured;
	if (!SendCallMetaTool(4, TEXT("describe_toolset"), DescribeArgs, SessionId, DescribeStructured))
	{
		return false;
	}
	TestEqual(TEXT("describe_toolset reports Niagara toolset_name"), DescribeStructured->GetStringField(TEXT("toolset_name")), TEXT("Niagara"));

	const TArray<TSharedPtr<FJsonValue>>* NiagaraTools = nullptr;
	if (!TestTrue(TEXT("describe_toolset returns tools array"), DescribeStructured->TryGetArrayField(TEXT("tools"), NiagaraTools) && NiagaraTools))
	{
		return false;
	}

	// Verify exact presence and declared input_schema properties/required for the 4 used tools:
	// set_niagara_module_input, get_niagara_module_inputs, move_niagara_module, compile_niagara_system
	bool bFoundSetInput = false;
	bool bFoundGetInputs = false;
	bool bFoundMoveModule = false;
	bool bFoundCompileSystem = false;

	for (const TSharedPtr<FJsonValue>& ToolVal : *NiagaraTools)
	{
		const TSharedPtr<FJsonObject>* ToolObj = nullptr;
		if (!ToolVal.IsValid() || !ToolVal->TryGetObject(ToolObj) || !ToolObj) continue;

		FString ToolName = (*ToolObj)->GetStringField(TEXT("name"));
		const TSharedPtr<FJsonObject>* SchemaObj = nullptr;
		if (!(*ToolObj)->TryGetObjectField(TEXT("input_schema"), SchemaObj) || !SchemaObj || !(*SchemaObj).IsValid()) continue;

		const TSharedPtr<FJsonObject>* PropsObj = nullptr;
		(*SchemaObj)->TryGetObjectField(TEXT("properties"), PropsObj);

		const TArray<TSharedPtr<FJsonValue>>* ReqArr = nullptr;
		(*SchemaObj)->TryGetArrayField(TEXT("required"), ReqArr);

		auto HasProp = [&](const FString& PropName) -> bool
		{
			return PropsObj && (*PropsObj).IsValid() && (*PropsObj)->HasField(PropName);
		};

		auto HasReq = [&](const FString& ReqName) -> bool
		{
			if (!ReqArr) return false;
			for (const TSharedPtr<FJsonValue>& R : *ReqArr)
			{
				if (R.IsValid() && R->AsString() == ReqName) return true;
			}
			return false;
		};

		if (ToolName == TEXT("set_niagara_module_input"))
		{
			bFoundSetInput = true;
			TestTrue(TEXT("set_niagara_module_input has asset_path prop"), HasProp(TEXT("asset_path")));
			TestTrue(TEXT("set_niagara_module_input has emitter_name prop"), HasProp(TEXT("emitter_name")));
			TestTrue(TEXT("set_niagara_module_input has stage prop"), HasProp(TEXT("stage")));
			TestTrue(TEXT("set_niagara_module_input has module_name prop"), HasProp(TEXT("module_name")));
			TestTrue(TEXT("set_niagara_module_input has input_name prop"), HasProp(TEXT("input_name")));
			TestTrue(TEXT("set_niagara_module_input has input_type prop"), HasProp(TEXT("input_type")));
			TestTrue(TEXT("set_niagara_module_input has value prop"), HasProp(TEXT("value")));
			TestTrue(TEXT("set_niagara_module_input has save_asset prop"), HasProp(TEXT("save_asset")));
			TestTrue(TEXT("set_niagara_module_input requires emitter_name"), HasReq(TEXT("emitter_name")));
			TestTrue(TEXT("set_niagara_module_input requires input_name"), HasReq(TEXT("input_name")));
			TestTrue(TEXT("set_niagara_module_input requires save_asset"), HasReq(TEXT("save_asset")));
		}
		else if (ToolName == TEXT("get_niagara_module_inputs"))
		{
			bFoundGetInputs = true;
			TestTrue(TEXT("get_niagara_module_inputs has asset_path prop"), HasProp(TEXT("asset_path")));
			TestTrue(TEXT("get_niagara_module_inputs has emitter_name prop"), HasProp(TEXT("emitter_name")));
			TestTrue(TEXT("get_niagara_module_inputs has stage_label prop"), HasProp(TEXT("stage_label")));
			TestTrue(TEXT("get_niagara_module_inputs has module_name prop"), HasProp(TEXT("module_name")));
		}
		else if (ToolName == TEXT("move_niagara_module"))
		{
			bFoundMoveModule = true;
			TestTrue(TEXT("move_niagara_module has asset_path prop"), HasProp(TEXT("asset_path")));
			TestTrue(TEXT("move_niagara_module has emitter_name prop"), HasProp(TEXT("emitter_name")));
			TestTrue(TEXT("move_niagara_module has stage prop"), HasProp(TEXT("stage")));
			TestTrue(TEXT("move_niagara_module has module_index prop"), HasProp(TEXT("module_index")));
			TestTrue(TEXT("move_niagara_module has target_index prop"), HasProp(TEXT("target_index")));
			TestTrue(TEXT("move_niagara_module has expected_module_script_path prop"), HasProp(TEXT("expected_module_script_path")));
			TestTrue(TEXT("move_niagara_module has save_asset prop"), HasProp(TEXT("save_asset")));
			TestTrue(TEXT("move_niagara_module requires module_index"), HasReq(TEXT("module_index")));
			TestTrue(TEXT("move_niagara_module requires target_index"), HasReq(TEXT("target_index")));
		}
		else if (ToolName == TEXT("compile_niagara_system"))
		{
			bFoundCompileSystem = true;
			TestTrue(TEXT("compile_niagara_system has asset_path prop"), HasProp(TEXT("asset_path")));
			TestTrue(TEXT("compile_niagara_system has system_path prop"), HasProp(TEXT("system_path")));
			TestTrue(TEXT("compile_niagara_system has force prop"), HasProp(TEXT("force")));
		}
	}

	TestTrue(TEXT("describe_toolset contains set_niagara_module_input"), bFoundSetInput);
	TestTrue(TEXT("describe_toolset contains get_niagara_module_inputs"), bFoundGetInputs);
	TestTrue(TEXT("describe_toolset contains move_niagara_module"), bFoundMoveModule);
	TestTrue(TEXT("describe_toolset contains compile_niagara_system"), bFoundCompileSystem);

	// 5. Deterministic Unknown tool refusal check
	TSharedRef<FJsonObject> BadToolCallParams = MakeShared<FJsonObject>();
	BadToolCallParams->SetStringField(TEXT("name"), TEXT("call_tool"));
	TSharedRef<FJsonObject> BadToolMetaArgs = MakeShared<FJsonObject>();
	BadToolMetaArgs->SetStringField(TEXT("toolset_name"), TEXT("Niagara"));
	BadToolMetaArgs->SetStringField(TEXT("tool_name"), TEXT("non_existent_tool_probe"));
	BadToolMetaArgs->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
	BadToolCallParams->SetObjectField(TEXT("arguments"), BadToolMetaArgs);

	TSharedPtr<FJsonObject> BadToolResp = SendRequest(5, TEXT("tools/call"), BadToolCallParams, SessionId, UnusedSession);
	if (!TestNotNull(TEXT("Unknown tool response received"), BadToolResp.Get())) return false;
	if (!TestEqual(TEXT("Unknown tool jsonrpc is 2.0"), BadToolResp->GetStringField(TEXT("jsonrpc")), TEXT("2.0"))) return false;
	if (!TestEqual(TEXT("Unknown tool id is 5"), BadToolResp->GetIntegerField(TEXT("id")), 5)) return false;
	const TSharedPtr<FJsonObject>* BadResultObj = nullptr;
	if (TestTrue(TEXT("Unknown tool returns result envelope"), BadToolResp->TryGetObjectField(TEXT("result"), BadResultObj) && BadResultObj && (*BadResultObj).IsValid()))
	{
		TestTrue(TEXT("Unknown tool marks isError == true"), (*BadResultObj)->GetBoolField(TEXT("isError")));
		const TSharedPtr<FJsonObject>* BadStructuredObj = nullptr;
		if (TestTrue(TEXT("Unknown tool has structuredContent"), (*BadResultObj)->TryGetObjectField(TEXT("structuredContent"), BadStructuredObj) && BadStructuredObj && (*BadStructuredObj).IsValid()))
		{
			TestFalse(TEXT("Unknown tool structured success is false"), (*BadStructuredObj)->GetBoolField(TEXT("success")));
			TestEqual(TEXT("Unknown tool error_code is TOOL_NOT_FOUND"), (*BadStructuredObj)->GetStringField(TEXT("error_code")), TEXT("TOOL_NOT_FOUND"));
		}
	}

	// 6. Fail-closed Minimal CPU Fixture Setup (Native Factories, In-Memory Only, No Saving)
	const FString UniqueGuid = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/BridgeWorkflow_%s"), *UniqueGuid);
	const FString SysPackageName = ScratchFolder / TEXT("NS_BridgeWorkflow");
	const FString SysAssetPath = SysPackageName + TEXT(".NS_BridgeWorkflow");
	const FString EmitterPackageName = ScratchFolder / TEXT("NE_Source");
	const FString EmitterAssetPath = EmitterPackageName + TEXT(".NE_Source");
	const FString EmitterHandleName = TEXT("CPUChain");

	TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
	CreateSysReq->SetStringField(TEXT("asset_path"), SysPackageName);
	CreateSysReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!TestTrue(TEXT("CreateSystem in-memory succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, SysResult))
		|| !TestTrue(TEXT("CreateSystem reports success"), SysResult.IsValid() && SysResult->GetBoolField(TEXT("success"))))
	{
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SysAssetPath);
	if (!TestNotNull(TEXT("System loaded successfully"), System))
	{
		return false;
	}
	FixtureCleanup.TrackedAssets.Add(System);

	TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
	CreateEmitReq->SetStringField(TEXT("asset_path"), EmitterPackageName);
	CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!TestTrue(TEXT("CreateEmitter in-memory succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, EmitResult))
		|| !TestTrue(TEXT("CreateEmitter reports success"), EmitResult.IsValid() && EmitResult->GetBoolField(TEXT("success"))))
	{
		return false;
	}

	UNiagaraEmitter* Emitter = LoadObject<UNiagaraEmitter>(nullptr, *EmitterAssetPath);
	if (!TestNotNull(TEXT("Emitter loaded successfully"), Emitter))
	{
		return false;
	}
	FixtureCleanup.TrackedAssets.Add(Emitter);

	// Add blank emitter to system
	TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
	AddEmitReq->SetStringField(TEXT("asset_path"), SysAssetPath);
	AddEmitReq->SetStringField(TEXT("source_emitter_path"), EmitterAssetPath);
	AddEmitReq->SetStringField(TEXT("emitter_name"), EmitterHandleName);
	AddEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddEmitResult;
	if (!TestTrue(TEXT("AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, AddEmitResult))
		|| !TestTrue(TEXT("AddEmitter reports success"), AddEmitResult.IsValid() && AddEmitResult->GetBoolField(TEXT("success"))))
	{
		return false;
	}

	if (!TestTrue(TEXT("System has at least one emitter handle"), System->GetEmitterHandles().Num() >= 1))
	{
		return false;
	}
	if (!TestNotNull(TEXT("Emitter data is valid"), System->GetEmitterHandles()[0].GetInstance().GetEmitterData()))
	{
		return false;
	}

	// Canonical Module Script Paths
	const TCHAR* const ModEmitterState = TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState");
	const TCHAR* const ModSpawnRate = TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate");
	const TCHAR* const ModInitializeParticle = TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle");
	const TCHAR* const ModParticleState = TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState");
	const TCHAR* const ModGravityForce = TEXT("/Niagara/Modules/Update/Forces/GravityForce.GravityForce");
	const TCHAR* const ModDrag = TEXT("/Niagara/Modules/Update/Forces/Drag.Drag");
	const TCHAR* const ModSolveForces = TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity");
	const TCHAR* const ModColor = TEXT("/Niagara/Modules/Update/Color/Color.Color");
	const TCHAR* const ModScaleColor = TEXT("/Niagara/Modules/Update/Color/ScaleColor.ScaleColor");

	auto AddModuleHelper = [&](const FString& Stage, const TCHAR* ScriptPath, int32 TargetIdx = INDEX_NONE) -> bool
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), SysAssetPath);
		Req->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		Req->SetStringField(TEXT("stage"), Stage);
		Req->SetStringField(TEXT("module_script_path"), ScriptPath);
		if (TargetIdx != INDEX_NONE)
		{
			Req->SetNumberField(TEXT("target_index"), TargetIdx);
		}
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		const bool bSuccess = FVFXForgeNiagaraStructureOperations::AddModule(Req, Res);
		return bSuccess && Res.IsValid() && Res->GetBoolField(TEXT("success"));
	};

	// Construct minimal CPU fixture stack fail-closed
	if (!TestTrue(TEXT("Add EmitterState succeeds"), AddModuleHelper(TEXT("EmitterUpdate"), ModEmitterState))
		|| !TestTrue(TEXT("Add SpawnRate succeeds"), AddModuleHelper(TEXT("EmitterUpdate"), ModSpawnRate))
		|| !TestTrue(TEXT("Add ParticleState succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModParticleState))
		|| !TestTrue(TEXT("Add SolveForces succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModSolveForces))
		|| !TestTrue(TEXT("Add Color succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModColor))
		|| !TestTrue(TEXT("Add ScaleColor succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModScaleColor))
		|| !TestTrue(TEXT("Add GravityForce succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModGravityForce, 1))
		|| !TestTrue(TEXT("Add Drag succeeds"), AddModuleHelper(TEXT("ParticleUpdate"), ModDrag, 2))
		|| !TestTrue(TEXT("Add InitializeParticle succeeds"), AddModuleHelper(TEXT("ParticleSpawn"), ModInitializeParticle)))
	{
		return false;
	}

	// Add Sprite Renderer
	TSharedRef<FJsonObject> AddRendReq = MakeShared<FJsonObject>();
	AddRendReq->SetStringField(TEXT("asset_path"), SysAssetPath);
	AddRendReq->SetStringField(TEXT("emitter_name"), EmitterHandleName);
	AddRendReq->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	AddRendReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RendRes;
	if (!TestTrue(TEXT("AddRenderer succeeds"), FVFXForgeNiagaraRendererOperations::AddRenderer(AddRendReq, RendRes))
		|| !TestTrue(TEXT("AddRenderer reports success"), RendRes.IsValid() && RendRes->GetBoolField(TEXT("success"))))
	{
		return false;
	}

	// Explicit helper boundary: bounded native CPU load-flush establishes clean fixture setup state
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	// Verify initial ParticleUpdate module count = 6 in Order A:
	// [ParticleState(0), GravityForce(1), Drag(2), SolveForces(3), Color(4), ScaleColor(5)]
	FGuid ColorModuleGuidBeforeMove;
	FGuid ScaleColorModuleGuidBeforeMove;
	{
		const FVersionedNiagaraEmitter Instance = System->GetEmitterHandles()[0].GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
		UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
		UNiagaraNodeOutput* OutputNode = Source && Source->NodeGraph
			? Source->NodeGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid())
			: nullptr;
		TArray<UNiagaraNodeFunctionCall*> Modules = OutputNode
			? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutputNode)
			: TArray<UNiagaraNodeFunctionCall*>();
		if (!TestEqual(TEXT("ParticleUpdate initial module count is 6"), Modules.Num(), 6))
		{
			return false;
		}
		if (!TestEqual(TEXT("Initial Module 4 is Color"), Modules[4]->GetFunctionName(), TEXT("Color"))
			|| !TestEqual(TEXT("Initial Module 5 is ScaleColor"), Modules[5]->GetFunctionName(), TEXT("ScaleColor")))
		{
			return false;
		}
		ColorModuleGuidBeforeMove = Modules[4]->NodeGuid;
		ScaleColorModuleGuidBeforeMove = Modules[5]->NodeGuid;
	}

	// 7. Initial parameter/input discovery through JSON drives subsequent authoring requests (ID=6)
	FString DiscoveredInputName;
	FString DiscoveredWriteType;
	{
		TSharedRef<FJsonObject> DiscoverArgs = MakeShared<FJsonObject>();
		DiscoverArgs->SetStringField(TEXT("asset_path"), SysAssetPath);
		DiscoverArgs->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		DiscoverArgs->SetStringField(TEXT("stage_label"), TEXT("ParticleUpdate"));
		DiscoverArgs->SetStringField(TEXT("module_name"), TEXT("Color"));

		TSharedPtr<FJsonObject> DiscoverStructured;
		if (!SendCallTool(6, TEXT("Niagara"), TEXT("get_niagara_module_inputs"), DiscoverArgs, SessionId, DiscoverStructured))
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* EmittersArr = nullptr;
		if (!TestTrue(TEXT("Discovery has emitters array"), DiscoverStructured->TryGetArrayField(TEXT("emitters"), EmittersArr) && EmittersArr)) return false;
		if (!TestEqual(TEXT("Discovery reports exactly 1 filtered emitter"), EmittersArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (!TestTrue(TEXT("Discovery emitter is object"), (*EmittersArr)[0]->TryGetObject(EmitterObj) && EmitterObj && (*EmitterObj).IsValid())) return false;
		TestEqual(TEXT("Discovery emitter name is CPUChain"), (*EmitterObj)->GetStringField(TEXT("name")), EmitterHandleName);

		const TArray<TSharedPtr<FJsonValue>>* StagesArr = nullptr;
		if (!TestTrue(TEXT("Discovery has stages array"), (*EmitterObj)->TryGetArrayField(TEXT("stages"), StagesArr) && StagesArr)) return false;
		if (!TestEqual(TEXT("Discovery reports exactly 1 filtered stage"), StagesArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* StageObj = nullptr;
		if (!TestTrue(TEXT("Discovery stage is object"), (*StagesArr)[0]->TryGetObject(StageObj) && StageObj && (*StageObj).IsValid())) return false;
		TestEqual(TEXT("Discovery stage is ParticleUpdate"), (*StageObj)->GetStringField(TEXT("stage")), TEXT("ParticleUpdate"));

		const TArray<TSharedPtr<FJsonValue>>* ModulesArr = nullptr;
		if (!TestTrue(TEXT("Discovery has modules array"), (*StageObj)->TryGetArrayField(TEXT("modules"), ModulesArr) && ModulesArr)) return false;
		if (!TestEqual(TEXT("Discovery reports exactly 1 filtered module"), ModulesArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* ModObj = nullptr;
		if (!TestTrue(TEXT("Discovery module is object"), (*ModulesArr)[0]->TryGetObject(ModObj) && ModObj && (*ModObj).IsValid())) return false;
		TestEqual(TEXT("Discovery module function_name is Color"), (*ModObj)->GetStringField(TEXT("function_name")), TEXT("Color"));

		const TArray<TSharedPtr<FJsonValue>>* InputsArr = nullptr;
		if (!TestTrue(TEXT("Discovery has inputs array"), (*ModObj)->TryGetArrayField(TEXT("inputs"), InputsArr) && InputsArr)) return false;

		for (const TSharedPtr<FJsonValue>& InpVal : *InputsArr)
		{
			const TSharedPtr<FJsonObject>* InpObj = nullptr;
			if (!InpVal.IsValid() || !InpVal->TryGetObject(InpObj) || !InpObj) continue;

			FString DisplayName = (*InpObj)->GetStringField(TEXT("display_name"));
			FString FullName = (*InpObj)->GetStringField(TEXT("name"));
			if (DisplayName == TEXT("Color") || FullName == TEXT("Module.Color"))
			{
				DiscoveredInputName = FullName;
				DiscoveredWriteType = (*InpObj)->GetStringField(TEXT("write_type"));
				break;
			}
		}

		TestEqual(TEXT("Discovered canonical input name is Module.Color"), DiscoveredInputName, TEXT("Module.Color"));
		TestEqual(TEXT("Discovered write_type is color"), DiscoveredWriteType, TEXT("color"));
	}

	if (DiscoveredInputName.IsEmpty() || DiscoveredWriteType.IsEmpty())
	{
		AddError(TEXT("Failed to discover required Color module input via JSON"));
		return false;
	}

	// Helper for authoring linear color on Color module
	auto AuthorColorInput = [&](int32 CallId, float InR, float InG, float InB, float InA) -> bool
	{
		TSharedRef<FJsonObject> SetInputArgs = MakeShared<FJsonObject>();
		SetInputArgs->SetStringField(TEXT("asset_path"), SysAssetPath);
		SetInputArgs->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		SetInputArgs->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		SetInputArgs->SetStringField(TEXT("module_name"), TEXT("Color"));
		SetInputArgs->SetStringField(TEXT("input_name"), DiscoveredInputName);
		SetInputArgs->SetStringField(TEXT("input_type"), DiscoveredWriteType);
		TSharedRef<FJsonObject> ColorVal = MakeShared<FJsonObject>();
		ColorVal->SetNumberField(TEXT("r"), InR);
		ColorVal->SetNumberField(TEXT("g"), InG);
		ColorVal->SetNumberField(TEXT("b"), InB);
		ColorVal->SetNumberField(TEXT("a"), InA);
		SetInputArgs->SetObjectField(TEXT("value"), ColorVal);
		SetInputArgs->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> SetInputStructured;
		return SendCallTool(CallId, TEXT("Niagara"), TEXT("set_niagara_module_input"), SetInputArgs, SessionId, SetInputStructured);
	};

	// Helper for scoped readback of linear color
	auto VerifyAuthoredColorReadback = [&](int32 CallId, const FString& StepLabel, float ExpR, float ExpG, float ExpB, float ExpA) -> bool
	{
		TSharedRef<FJsonObject> GetInputsArgs = MakeShared<FJsonObject>();
		GetInputsArgs->SetStringField(TEXT("asset_path"), SysAssetPath);
		GetInputsArgs->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		GetInputsArgs->SetStringField(TEXT("stage_label"), TEXT("ParticleUpdate"));
		GetInputsArgs->SetStringField(TEXT("module_name"), TEXT("Color"));

		TSharedPtr<FJsonObject> GetInputsStructured;
		if (!SendCallTool(CallId, TEXT("Niagara"), TEXT("get_niagara_module_inputs"), GetInputsArgs, SessionId, GetInputsStructured))
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* EmittersArr = nullptr;
		if (!TestTrue(StepLabel + TEXT(": has emitters array"), GetInputsStructured->TryGetArrayField(TEXT("emitters"), EmittersArr) && EmittersArr)) return false;
		if (!TestEqual(StepLabel + TEXT(": exactly 1 emitter"), EmittersArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (!TestTrue(StepLabel + TEXT(": emitter is object"), (*EmittersArr)[0]->TryGetObject(EmitterObj) && EmitterObj && (*EmitterObj).IsValid())) return false;
		TestEqual(StepLabel + TEXT(": emitter is CPUChain"), (*EmitterObj)->GetStringField(TEXT("name")), EmitterHandleName);

		const TArray<TSharedPtr<FJsonValue>>* StagesArr = nullptr;
		if (!TestTrue(StepLabel + TEXT(": has stages array"), (*EmitterObj)->TryGetArrayField(TEXT("stages"), StagesArr) && StagesArr)) return false;
		if (!TestEqual(StepLabel + TEXT(": exactly 1 stage"), StagesArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* StageObj = nullptr;
		if (!TestTrue(StepLabel + TEXT(": stage is object"), (*StagesArr)[0]->TryGetObject(StageObj) && StageObj && (*StageObj).IsValid())) return false;
		TestEqual(StepLabel + TEXT(": stage is ParticleUpdate"), (*StageObj)->GetStringField(TEXT("stage")), TEXT("ParticleUpdate"));

		const TArray<TSharedPtr<FJsonValue>>* ModulesArr = nullptr;
		if (!TestTrue(StepLabel + TEXT(": has modules array"), (*StageObj)->TryGetArrayField(TEXT("modules"), ModulesArr) && ModulesArr)) return false;
		if (!TestEqual(StepLabel + TEXT(": exactly 1 module"), ModulesArr->Num(), 1)) return false;

		const TSharedPtr<FJsonObject>* ModObj = nullptr;
		if (!TestTrue(StepLabel + TEXT(": module is object"), (*ModulesArr)[0]->TryGetObject(ModObj) && ModObj && (*ModObj).IsValid())) return false;
		TestEqual(StepLabel + TEXT(": module is Color"), (*ModObj)->GetStringField(TEXT("function_name")), TEXT("Color"));

		const TArray<TSharedPtr<FJsonValue>>* InputsArr = nullptr;
		if (!TestTrue(StepLabel + TEXT(": has inputs array"), (*ModObj)->TryGetArrayField(TEXT("inputs"), InputsArr) && InputsArr)) return false;

		bool bFoundTargetInput = false;
		for (const TSharedPtr<FJsonValue>& InpVal : *InputsArr)
		{
			const TSharedPtr<FJsonObject>* InpObj = nullptr;
			if (!InpVal.IsValid() || !InpVal->TryGetObject(InpObj) || !InpObj) continue;

			FString InputName = (*InpObj)->GetStringField(TEXT("name"));
			if (InputName == DiscoveredInputName)
			{
				bFoundTargetInput = true;
				TestEqual(StepLabel + TEXT(": source is rapid_iteration"), (*InpObj)->GetStringField(TEXT("source")), TEXT("rapid_iteration"));
				TestEqual(StepLabel + TEXT(": write_type is color"), (*InpObj)->GetStringField(TEXT("write_type")), TEXT("color"));

				const TSharedPtr<FJsonObject>* ValObj = nullptr;
				if (!TestTrue(StepLabel + TEXT(": has value object"), (*InpObj)->TryGetObjectField(TEXT("value"), ValObj) && ValObj && (*ValObj).IsValid()))
				{
					return false;
				}
				double R = 0.0, G = 0.0, B = 0.0, A = 0.0;
				(*ValObj)->TryGetNumberField(TEXT("r"), R);
				(*ValObj)->TryGetNumberField(TEXT("g"), G);
				(*ValObj)->TryGetNumberField(TEXT("b"), B);
				(*ValObj)->TryGetNumberField(TEXT("a"), A);
				TestNearlyEqual(StepLabel + TEXT(": Color R matches expected"), static_cast<float>(R), ExpR, 0.01f);
				TestNearlyEqual(StepLabel + TEXT(": Color G matches expected"), static_cast<float>(G), ExpG, 0.01f);
				TestNearlyEqual(StepLabel + TEXT(": Color B matches expected"), static_cast<float>(B), ExpB, 0.01f);
				TestNearlyEqual(StepLabel + TEXT(": Color A matches expected"), static_cast<float>(A), ExpA, 0.01f);
				break;
			}
		}
		return TestTrue(StepLabel + TEXT(": found targeted Color input"), bFoundTargetInput);
	};

	// 8. Author Valid-Session Baseline Color and Verify Established State (ID=7, ID=8)
	// Author baseline linear color (0.2, 0.4, 0.6, 1.0)
	if (!AuthorColorInput(7, 0.2f, 0.4f, 0.6f, 1.0f))
	{
		return false;
	}
	if (!VerifyAuthoredColorReadback(8, TEXT("Baseline Readback Before Refusal"), 0.2f, 0.4f, 0.6f, 1.0f))
	{
		return false;
	}

	// 9. Mutation missing-session refusal against created fixture with DIFFERENT Color (ID=9)
	// Attempt different color (0.9, 0.1, 0.1, 1.0) with empty session
	{
		TSharedRef<FJsonObject> SetInputArgsNoSession = MakeShared<FJsonObject>();
		SetInputArgsNoSession->SetStringField(TEXT("asset_path"), SysAssetPath);
		SetInputArgsNoSession->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		SetInputArgsNoSession->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		SetInputArgsNoSession->SetStringField(TEXT("module_name"), TEXT("Color"));
		SetInputArgsNoSession->SetStringField(TEXT("input_name"), DiscoveredInputName);
		SetInputArgsNoSession->SetStringField(TEXT("input_type"), DiscoveredWriteType);
		TSharedRef<FJsonObject> DummyColorVal = MakeShared<FJsonObject>();
		DummyColorVal->SetNumberField(TEXT("r"), 0.9);
		DummyColorVal->SetNumberField(TEXT("g"), 0.1);
		DummyColorVal->SetNumberField(TEXT("b"), 0.1);
		DummyColorVal->SetNumberField(TEXT("a"), 1.0);
		SetInputArgsNoSession->SetObjectField(TEXT("value"), DummyColorVal);
		SetInputArgsNoSession->SetBoolField(TEXT("save_asset"), false);

		TSharedRef<FJsonObject> CallParamsNoSession = MakeShared<FJsonObject>();
		CallParamsNoSession->SetStringField(TEXT("name"), TEXT("call_tool"));
		TSharedRef<FJsonObject> MetaArgsNoSession = MakeShared<FJsonObject>();
		MetaArgsNoSession->SetStringField(TEXT("toolset_name"), TEXT("Niagara"));
		MetaArgsNoSession->SetStringField(TEXT("tool_name"), TEXT("set_niagara_module_input"));
		MetaArgsNoSession->SetObjectField(TEXT("arguments"), SetInputArgsNoSession);
		CallParamsNoSession->SetObjectField(TEXT("arguments"), MetaArgsNoSession);

		TSharedPtr<FJsonObject> RefusalResp = SendRequest(9, TEXT("tools/call"), CallParamsNoSession, TEXT(""), UnusedSession);
		if (!TestNotNull(TEXT("Refusal response received"), RefusalResp.Get())) return false;
		if (!TestEqual(TEXT("Refusal jsonrpc is 2.0"), RefusalResp->GetStringField(TEXT("jsonrpc")), TEXT("2.0"))) return false;
		if (!TestEqual(TEXT("Refusal id is 9"), RefusalResp->GetIntegerField(TEXT("id")), 9)) return false;
		const TSharedPtr<FJsonObject>* RefusalErrObj = nullptr;
		if (!TestTrue(TEXT("Missing-session mutation rejected with error"), RefusalResp->TryGetObjectField(TEXT("error"), RefusalErrObj) && RefusalErrObj && (*RefusalErrObj).IsValid())) return false;
		TestEqual(TEXT("Missing-session mutation error code is -32001"), (*RefusalErrObj)->GetIntegerField(TEXT("code")), -32001);

		// Assert baseline stack structure unchanged
		const FVersionedNiagaraEmitter Instance = System->GetEmitterHandles()[0].GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
		UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
		UNiagaraNodeOutput* OutputNode = Source && Source->NodeGraph
			? Source->NodeGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid())
			: nullptr;
		TArray<UNiagaraNodeFunctionCall*> Modules = OutputNode
			? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutputNode)
			: TArray<UNiagaraNodeFunctionCall*>();
		TestEqual(TEXT("Baseline stack module count unchanged"), Modules.Num(), 6);
		if (Modules.Num() == 6)
		{
			TestEqual(TEXT("Baseline Module 4 is still Color"), Modules[4]->GetFunctionName(), TEXT("Color"));
			TestEqual(TEXT("Baseline Module 4 GUID unchanged"), Modules[4]->NodeGuid, ColorModuleGuidBeforeMove);
			TestEqual(TEXT("Baseline Module 5 is still ScaleColor"), Modules[5]->GetFunctionName(), TEXT("ScaleColor"));
			TestEqual(TEXT("Baseline Module 5 GUID unchanged"), Modules[5]->NodeGuid, ScaleColorModuleGuidBeforeMove);
		}
	}

	// 10. Fresh Unchanged Readback After Refusal - Verify Refused Color was NOT applied (ID=10)
	if (!VerifyAuthoredColorReadback(10, TEXT("Post-Refusal Baseline Unchanged Readback"), 0.2f, 0.4f, 0.6f, 1.0f))
	{
		return false;
	}

	// 11. Author Workflow Target Color (0.85, 0.35, 0.15, 1.0) with Valid Session (ID=11)
	if (!AuthorColorInput(11, 0.85f, 0.35f, 0.15f, 1.0f))
	{
		return false;
	}

	// 12. Stored Parameter Readback via JSON Dispatch BEFORE move (ID=12)
	if (!VerifyAuthoredColorReadback(12, TEXT("Pre-Move Target Readback"), 0.85f, 0.35f, 0.15f, 1.0f))
	{
		return false;
	}

	// 13. Public Structural Move Operation via JSON Dispatch (move_niagara_module, ID=13)
	// Move Color from index 4 to index 5
	{
		TSharedRef<FJsonObject> MoveArgs = MakeShared<FJsonObject>();
		MoveArgs->SetStringField(TEXT("asset_path"), SysAssetPath);
		MoveArgs->SetStringField(TEXT("emitter_name"), EmitterHandleName);
		MoveArgs->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		MoveArgs->SetNumberField(TEXT("module_index"), 4);
		MoveArgs->SetNumberField(TEXT("target_index"), 5);
		MoveArgs->SetStringField(TEXT("expected_module_script_path"), ModColor);
		MoveArgs->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> MoveStructured;
		if (!SendCallTool(13, TEXT("Niagara"), TEXT("move_niagara_module"), MoveArgs, SessionId, MoveStructured))
		{
			return false;
		}
		TestEqual(TEXT("move_niagara_module operation is move"), MoveStructured->GetStringField(TEXT("operation")), TEXT("move"));
		TestEqual(TEXT("move_niagara_module target module_index is 5"), MoveStructured->GetIntegerField(TEXT("module_index")), 5);
	}

	// 14. Compile Request and Status Readback via JSON Dispatch (compile_niagara_system, ID=14)
	{
		TSharedRef<FJsonObject> CompileArgs = MakeShared<FJsonObject>();
		CompileArgs->SetStringField(TEXT("asset_path"), SysAssetPath);
		CompileArgs->SetBoolField(TEXT("force"), false);

		TSharedPtr<FJsonObject> CompileStructured;
		if (!SendCallTool(14, TEXT("Niagara"), TEXT("compile_niagara_system"), CompileArgs, SessionId, CompileStructured))
		{
			return false;
		}
		TestTrue(TEXT("compile_niagara_system compile_healthy is true"), CompileStructured->GetBoolField(TEXT("compile_healthy")));
	}

	// 15. Retained Value Verification AFTER move and compile (fresh JSON response, NO reauthor, ID=15)
	if (!VerifyAuthoredColorReadback(15, TEXT("Post-Move Retained Readback"), 0.85f, 0.35f, 0.15f, 1.0f))
	{
		return false;
	}

	// 14. Independent Verification of Moved Order and GUID Stability via Niagara C++ Graph
	{
		const FVersionedNiagaraEmitter Instance = System->GetEmitterHandles()[0].GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
		UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
		UNiagaraNodeOutput* OutputNode = Source && Source->NodeGraph
			? Source->NodeGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid())
			: nullptr;
		TArray<UNiagaraNodeFunctionCall*> Modules = OutputNode
			? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutputNode)
			: TArray<UNiagaraNodeFunctionCall*>();
		if (!TestEqual(TEXT("ParticleUpdate module count remains 6 after move"), Modules.Num(), 6))
		{
			return false;
		}
		if (Modules.Num() == 6)
		{
			TestEqual(TEXT("Moved Module 4 is ScaleColor"), Modules[4]->GetFunctionName(), TEXT("ScaleColor"));
			TestEqual(TEXT("Moved Module 5 is Color"), Modules[5]->GetFunctionName(), TEXT("Color"));
			TestEqual(TEXT("ScaleColor GUID preserved across move"), Modules[4]->NodeGuid, ScaleColorModuleGuidBeforeMove);
			TestEqual(TEXT("Color GUID preserved across move"), Modules[5]->NodeGuid, ColorModuleGuidBeforeMove);
		}
	}

	// Scoped RAII FixtureCleanup automatically cleans up System and Emitter upon function exit
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
