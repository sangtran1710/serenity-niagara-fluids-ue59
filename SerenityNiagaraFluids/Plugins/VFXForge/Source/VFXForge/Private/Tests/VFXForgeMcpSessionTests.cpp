#include "VFXForgeMcpServer.h"
#include "VFXForgeToolRegistry.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "EdGraphSchema_Niagara.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeReviewLabBridge.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMcpSessionIsolationTest,
	"VFXForge.MCP.SessionIsolation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMcpSessionIsolationTest::RunTest(const FString& Parameters)
{
	FVFXForgeToolRegistry Registry;
	FVFXForgeMcpServer Server(Registry);
	bool bNotification = false;
	FString A, B, Unused;
	const FString Init = TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
	const TSharedRef<FJsonObject> InitResponse = Server.HandleJsonRpcRequest(Init, {}, bNotification, A);
	const TSharedPtr<FJsonObject>* InitResult = nullptr;
	FString Instructions;
	const bool bHasInstructions = InitResponse->TryGetObjectField(TEXT("result"), InitResult)
		&& InitResult && InitResult->IsValid()
		&& (*InitResult)->TryGetStringField(TEXT("instructions"), Instructions);
	TestTrue(TEXT("Initialize explains child dispatch contract"), bHasInstructions
		&& Instructions.Contains(TEXT("call_tool")) && Instructions.Contains(TEXT("describe_toolset")));
	Server.HandleJsonRpcRequest(Init, {}, bNotification, B);
	TestTrue(TEXT("Independent session IDs"), !A.IsEmpty() && A != B);
	TMap<FString, TArray<FString>> HeadersA, HeadersB;
	HeadersA.Add(TEXT("Mcp-Session-Id"), {A});
	HeadersB.Add(TEXT("Mcp-Session-Id"), {B});
	Server.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), HeadersA, bNotification, Unused);
	const FString List = TEXT(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
	TestTrue(TEXT("A survives B initialize"), Server.HandleJsonRpcRequest(List, HeadersA, bNotification, Unused)->HasField(TEXT("result")));
	TestTrue(TEXT("B has its own incomplete handshake"), Server.HandleJsonRpcRequest(List, HeadersB, bNotification, Unused)->HasField(TEXT("error")));
	Server.HandleJsonRpcRequest(TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"), HeadersB, bNotification, Unused);
	TestTrue(TEXT("B now works"), Server.HandleJsonRpcRequest(List, HeadersB, bNotification, Unused)->HasField(TEXT("result")));
	// Exercise registered production job polling through real A/B authenticated RPC dispatch.
	// Seed only job data: no HTTP transport, capture or Lab-write claim from this fixture.
	VFXForgeReviewLabBridge::RegisterTools(Registry);
	FVFXForgeToolDefinition Seed;Seed.ToolsetName=TEXT("ReviewOwnershipFixture");Seed.Name=TEXT("seed");Seed.InputSchema=MakeShared<FJsonObject>();Seed.InputSchema->SetStringField(TEXT("type"),TEXT("object"));
	Seed.Execute=FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>&,TSharedPtr<FJsonObject>& Out){Out=MakeShared<FJsonObject>();const FString Id=VFXForgeReviewLabBridge::SeedCompletedJobForTest();Out->SetBoolField(TEXT("success"),!Id.IsEmpty());Out->SetStringField(TEXT("job_id"),Id);return !Id.IsEmpty();});FString SeedError;TestTrue(TEXT("Local test-only seed registered"),Registry.RegisterTool(Seed,SeedError));
	auto JobCall=[&](const FString& Toolset,const FString& Tool,const FString& JobId,const TMap<FString,TArray<FString>>& Headers){auto Args=MakeShared<FJsonObject>();if(!JobId.IsEmpty())Args->SetStringField(TEXT("job_id"),JobId);auto Meta=MakeShared<FJsonObject>();Meta->SetStringField(TEXT("toolset_name"),Toolset);Meta->SetStringField(TEXT("tool_name"),Tool);Meta->SetObjectField(TEXT("arguments"),Args);auto Params=MakeShared<FJsonObject>();Params->SetStringField(TEXT("name"),TEXT("call_tool"));Params->SetObjectField(TEXT("arguments"),Meta);auto RPC=MakeShared<FJsonObject>();RPC->SetStringField(TEXT("jsonrpc"),TEXT("2.0"));RPC->SetNumberField(TEXT("id"),77);RPC->SetStringField(TEXT("method"),TEXT("tools/call"));RPC->SetObjectField(TEXT("params"),Params);FString Body;FJsonSerializer::Serialize(RPC,TJsonWriterFactory<>::Create(&Body));return Server.HandleJsonRpcRequest(Body,Headers,bNotification,Unused)->GetObjectField(TEXT("result"))->GetObjectField(TEXT("structuredContent"));};
	const auto Seeded=JobCall(TEXT("ReviewOwnershipFixture"),TEXT("seed"),TEXT(""),HeadersA);const FString OwnedJob=Seeded->GetStringField(TEXT("job_id"));TestFalse(TEXT("Seed receives real authenticated scope"),OwnedJob.IsEmpty());
	const auto Foreign=JobCall(TEXT("VFXReview"),TEXT("get_review_lab_job"),OwnedJob,HeadersB);TestEqual(TEXT("Actual B dispatcher cannot read A job"),Foreign->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_JOB_WRONG_SESSION")));TestFalse(TEXT("Foreign refusal does not disclose result"),Foreign->HasField(TEXT("result")));
	const auto Owner=JobCall(TEXT("VFXReview"),TEXT("get_review_lab_job"),OwnedJob,HeadersA);TestTrue(TEXT("Owner still reads after foreign attempt"),Owner->GetBoolField(TEXT("success")));TestEqual(TEXT("Only owner receives fixture result"),Owner->GetObjectField(TEXT("result"))->GetStringField(TEXT("fixture_secret")),FString(TEXT("owner-only synthetic result")));
	Server.RequestGeneration=FGuid::NewGuid();TestEqual(TEXT("New server generation cannot reuse retained old job"),JobCall(TEXT("VFXReview"),TEXT("get_review_lab_job"),OwnedJob,HeadersA)->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_JOB_WRONG_SESSION")));VFXForgeReviewLabBridge::Shutdown();
	const TSharedRef<FJsonObject> DirectCall = Server.HandleJsonRpcRequest(
		TEXT(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"execute_python","arguments":{"script":"must_not_execute = True"}}})"),
		HeadersA, bNotification, Unused);
	const TSharedPtr<FJsonObject>* DirectError = nullptr;
	if (TestTrue(TEXT("Direct child call refused"), DirectCall->TryGetObjectField(TEXT("error"), DirectError)
		&& DirectError && DirectError->IsValid()))
	{
		TestEqual(TEXT("Direct child call keeps invalid-params code"), (*DirectError)->GetIntegerField(TEXT("code")), -32602);
		TestTrue(TEXT("Direct child refusal explains wrapper"), (*DirectError)->GetStringField(TEXT("message")).Contains(TEXT("call_tool")));
		const TSharedPtr<FJsonObject>* ErrorData = nullptr;
		if (TestTrue(TEXT("Direct child refusal has stable diagnostic data"), (*DirectError)->TryGetObjectField(TEXT("data"), ErrorData)
			&& ErrorData && ErrorData->IsValid()))
		{
			TestEqual(TEXT("Direct child diagnostic code"), (*ErrorData)->GetStringField(TEXT("code")), FString(TEXT("UNSUPPORTED_META_TOOL")));
		}
	}
	TestEqual(TEXT("Direct child refusal preserves request ID"), DirectCall->GetIntegerField(TEXT("id")), 3);
	TestTrue(TEXT("Refusal leaves initialized session usable"), Server.HandleJsonRpcRequest(List, HeadersA, bNotification, Unused)->HasField(TEXT("result")));
	TestTrue(TEXT("Missing ID rejected"), Server.HandleJsonRpcRequest(List, {}, bNotification, Unused)->HasField(TEXT("error")));
	VFXForgeNiagaraStackAudit::Register(Registry);
	auto* Script = NewObject<UNiagaraScript>(GetTransientPackage()); Script->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript); Script->CheckVersionDataAvailable();
	auto* Source = NewObject<UNiagaraScriptSource>(Script); Script->SetLatestSource(Source);
	auto* Graph = NewObject<UNiagaraGraph>(Source); Source->NodeGraph = Graph; Graph->Schema = UEdGraphSchema_Niagara::StaticClass();
	auto* InputNode = NewObject<UNiagaraNodeInput>(Graph); Graph->AddNode(InputNode); InputNode->CreateNewGuid();
	InputNode->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map")); InputNode->Usage = ENiagaraInputNodeUsage::Parameter; InputNode->AllocateDefaultPins();
	auto* OutputNode = NewObject<UNiagaraNodeOutput>(Graph); Graph->AddNode(OutputNode); OutputNode->CreateNewGuid(); OutputNode->SetUsage(ENiagaraScriptUsage::ParticleUpdateScript);
	OutputNode->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Map"))); OutputNode->AllocateDefaultPins();
	InputNode->Pins[0]->MakeLinkTo(const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*OutputNode)));
	auto Request = [&](const TSharedPtr<FJsonObject>& Arguments, const TMap<FString, TArray<FString>>& Headers, bool SystemTool = false)
	{
		auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool"));
		auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("Niagara")); Meta->SetStringField(TEXT("tool_name"), SystemTool ? TEXT("validate_niagara_system_dependencies") : TEXT("validate_niagara_stack")); Meta->SetObjectField(TEXT("arguments"), Arguments); Params->SetObjectField(TEXT("arguments"), Meta);
		auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetNumberField(TEXT("id"), 99); Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetObjectField(TEXT("params"), Params);
		FString Body; auto Writer = TJsonWriterFactory<>::Create(&Body); FJsonSerializer::Serialize(Rpc, Writer);
		return Server.HandleJsonRpcRequest(Body, Headers, bNotification, Unused)->GetObjectField(TEXT("result"))->GetObjectField(TEXT("structuredContent"));
	};
	auto Arguments = MakeShared<FJsonObject>(); Arguments->SetStringField(TEXT("script_path"), Script->GetPathName()); Arguments->SetStringField(TEXT("report_mode"), TEXT("summary"));
	const FGuid ChangeBefore = Graph->GetChangeID(); const bool DirtyBefore = Script->GetOutermost()->IsDirty();
	const auto Summary = Request(Arguments, HeadersA);
	if (TestTrue(TEXT("Authenticated summary succeeds"), Summary->GetBoolField(TEXT("success"))))
	{
		const FString Token = Summary->GetStringField(TEXT("snapshot_token"));
		Arguments->SetStringField(TEXT("report_mode"), TEXT("details")); Arguments->SetStringField(TEXT("snapshot_token"), Token); Arguments->SetNumberField(TEXT("page_size"), 1);
		TSet<FString> Ids; FString Cursor; int32 Count = 0; bool PagesValid = true;
		do
		{
			if (!Cursor.IsEmpty()) Arguments->SetStringField(TEXT("cursor"), Cursor);
			const auto Page = Request(Arguments, HeadersA);
			if (!Page->GetBoolField(TEXT("success"))) { PagesValid = false; break; }
			for (const auto& Record : Page->GetArrayField(TEXT("records"))) { ++Count; Ids.Add(Record->AsObject()->GetStringField(TEXT("record_id"))); }
			Cursor = Page->GetStringField(TEXT("next_cursor"));
		} while (!Cursor.IsEmpty() && Count < 10000);
		TestTrue(TEXT("All authenticated pages succeed"), PagesValid);
		TestEqual(TEXT("No duplicate page records"), Ids.Num(), Count);
		TestEqual(TEXT("No missing page records"), Count, Summary->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")));
		Arguments->Values.Remove(TEXT("cursor"));
		TestEqual(TEXT("Foreign MCP session cannot read snapshot"), Request(Arguments, HeadersB)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		Arguments->SetStringField(TEXT("script_path"), Source->GetPathName());
		TestEqual(TEXT("Different object cannot consume stack snapshot"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		Arguments->SetStringField(TEXT("script_path"), Script->GetPathName());
		auto WrongTool = MakeShared<FJsonObject>(); WrongTool->SetStringField(TEXT("asset_path"), Script->GetPathName()); WrongTool->SetStringField(TEXT("report_mode"), TEXT("details")); WrongTool->SetStringField(TEXT("snapshot_token"), Token);
		TestEqual(TEXT("System validator cannot consume stack snapshot"), Request(WrongTool, HeadersA, true)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		Arguments->SetNumberField(TEXT("page_size"), 101);
		TestEqual(TEXT("Page size above 100 refused"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
		Arguments->SetNumberField(TEXT("page_size"), 32);
		Arguments->SetStringField(TEXT("filter_variable"), TEXT("Particles.Absent"));
		const auto Filtered = Request(Arguments, HeadersA);
		TestEqual(TEXT("Empty filter does not remove analyzed dependencies"), Filtered->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")), Count);
		TestEqual(TEXT("Unknown variable filter returns no records"), Filtered->GetArrayField(TEXT("records")).Num(), 0);
		Arguments->Values.Remove(TEXT("filter_variable"));
		VFXForgeNiagaraStackAudit::PopulateSnapshotForTest(Token, 120, 0, false);
		Arguments->Values.Remove(TEXT("page_size"));
		const auto DefaultPage = Request(Arguments, HeadersA);
		TestEqual(TEXT("Default page size is exactly32 when enough records exist"), DefaultPage->GetArrayField(TEXT("records")).Num(), 32);
		TestTrue(TEXT("Default page reports remaining output, not analysis limitation"), DefaultPage->GetBoolField(TEXT("has_more")));
		const FString FirstCursor = DefaultPage->GetStringField(TEXT("next_cursor"));
		Arguments->SetNumberField(TEXT("page_size"), 100);
		const auto MaximumPage = Request(Arguments, HeadersA);
		TestEqual(TEXT("Page size100 is accepted and not silently clamped"), MaximumPage->GetArrayField(TEXT("records")).Num(), 100);
		Arguments->SetStringField(TEXT("cursor"), MaximumPage->GetStringField(TEXT("next_cursor")));
		const auto LastPage = Request(Arguments, HeadersA);
		TestEqual(TEXT("Maximum-size last page retains all remaining20 records"), LastPage->GetArrayField(TEXT("records")).Num(), 20);
		TestFalse(TEXT("Terminal page has no more output"), LastPage->GetBoolField(TEXT("has_more")));
		TestTrue(TEXT("Terminal page cursor is empty"), LastPage->GetStringField(TEXT("next_cursor")).IsEmpty());
		Arguments->SetStringField(TEXT("cursor"), FirstCursor); Arguments->SetStringField(TEXT("filter_variable"), TEXT("Particles.Even"));
		TestEqual(TEXT("Changing filter rejects cursor from a different output projection"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		Arguments->Values.Remove(TEXT("cursor"));
		const auto EvenPage = Request(Arguments, HeadersA);
		TestEqual(TEXT("Filter limits output only"), EvenPage->GetArrayField(TEXT("records")).Num(), 60);
		TestEqual(TEXT("Filtered summary retains full snapshot count"), EvenPage->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")), 120);
		TestFalse(TEXT("Filter does not limit dependency analysis"), EvenPage->GetBoolField(TEXT("filters_affect_analysis")));
		Arguments->Values.Remove(TEXT("filter_variable"));
		for (double InvalidSize : {0.0, -1.0, 1.5, 101.0})
		{
			Arguments->SetNumberField(TEXT("page_size"), InvalidSize);
			TestEqual(TEXT("Invalid page-size boundaries preserve INVALID_ARGUMENT"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
		}
		Arguments->SetNumberField(TEXT("page_size"), 100);
		for (const FString& Tail : {FString(TEXT("-1")), FString(TEXT("1.0")), FString(TEXT("121")), FString(TEXT("9999999"))})
		{
			Arguments->SetStringField(TEXT("cursor"), FirstCursor.Left(FirstCursor.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromEnd) + 1) + Tail);
			TestEqual(TEXT("Invalid offset refused, not truncated or wrapped"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
		}
		Arguments->Values.Remove(TEXT("cursor"));
		VFXForgeNiagaraStackAudit::PopulateSnapshotForTest(Token, 5, 18000, true);
		TSet<FString> ByteIds; int32 ByteCount = 0, BytePages = 0; FString ByteCursor;
		do
		{
			if (!ByteCursor.IsEmpty()) Arguments->SetStringField(TEXT("cursor"), ByteCursor);
			const auto Page = Request(Arguments, HeadersA);
			if (!TestTrue(TEXT("Unicode byte-limited page succeeds"), Page->GetBoolField(TEXT("success")))) break;
			FString Json; FJsonSerializer::Serialize(Page.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
			TestTrue(TEXT("Detailed JSON is at most64KiB UTF8, not TCHAR count"), FTCHARToUTF8(*Json).Length() <= 65536);
			for (const auto& Record : Page->GetArrayField(TEXT("records"))) { ++ByteCount; ByteIds.Add(Record->AsObject()->GetStringField(TEXT("record_id"))); }
			++BytePages; ByteCursor = Page->GetStringField(TEXT("next_cursor"));
		} while (!ByteCursor.IsEmpty() && BytePages < 10);
		TestEqual(TEXT("Byte-boundary packing drops no record"), ByteCount, 5);
		TestEqual(TEXT("Byte-boundary packing duplicates no record"), ByteIds.Num(), 5);
		TestEqual(TEXT("Byte cap, not requested100, splits these records into5 pages"), BytePages, 5);
		Arguments->Values.Remove(TEXT("cursor"));
		InputNode->NodePosX += 1;
		TestEqual(TEXT("Source edit invalidates snapshot"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_STALE")));
		InputNode->NodePosX -= 1;
		Server.RequestGeneration = FGuid::NewGuid();
		TestEqual(TEXT("Server generation invalidates snapshot"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		Arguments->SetStringField(TEXT("report_mode"), TEXT("summary")); Arguments->Values.Remove(TEXT("snapshot_token")); Arguments->Values.Remove(TEXT("page_size"));
		const FString FirstToken = Request(Arguments, HeadersA)->GetStringField(TEXT("snapshot_token"));
		FString LastToken;
		for (int32 Index = 0; Index < 8; ++Index) LastToken = Request(Arguments, HeadersA)->GetStringField(TEXT("snapshot_token"));
		Arguments->SetStringField(TEXT("report_mode"), TEXT("details")); Arguments->SetStringField(TEXT("snapshot_token"), FirstToken);
		TestEqual(TEXT("Ninth snapshot evicts oldest"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_SNAPSHOT_EXPIRED_OR_UNKNOWN")));
		Arguments->SetStringField(TEXT("snapshot_token"), LastToken);
		VFXForgeNiagaraStackAudit::OversizeSnapshotForTest(LastToken);
		TestEqual(TEXT("Oversize single record explicitly refused"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_RECORD_EXCEEDS_PAGE_BYTES")));
		VFXForgeNiagaraStackAudit::ExpireSnapshotForTest(LastToken);
		TestEqual(TEXT("Expired snapshot refused without waiting ten minutes"), Request(Arguments, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_SNAPSHOT_EXPIRED_OR_UNKNOWN")));
	}
	TestEqual(TEXT("Pagination preserves native revision"), Graph->GetChangeID(), ChangeBefore);
	TestEqual(TEXT("Pagination preserves dirty state"), Script->GetOutermost()->IsDirty(), DirtyBefore);
	// Native initialized empty-system paging fixture, not emitter/dataflow certification.
	const FString SystemPackageName = TEXT("/Game/VFXForge/Tests/SystemPaging_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	auto* SystemPackage = CreatePackage(*SystemPackageName); SystemPackage->MarkAsFullyLoaded();
	auto* System = NewObject<UNiagaraSystem>(SystemPackage, TEXT("NS_PagingProbe")); UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	const bool SystemDirty = SystemPackage->IsDirty();
	auto* SystemSource = Cast<UNiagaraScriptSource>(System->GetSystemUpdateScript()->GetLatestSource());
	const FGuid SystemRevision = SystemSource->NodeGraph->GetChangeID();
	auto SystemArgs = MakeShared<FJsonObject>(); SystemArgs->SetStringField(TEXT("asset_path"), System->GetPathName()); SystemArgs->SetStringField(TEXT("report_mode"), TEXT("summary"));
	const auto SystemSummary = Request(SystemArgs, HeadersA, true);
	if (TestTrue(TEXT("Native initialized system summary succeeds"), SystemSummary->GetBoolField(TEXT("success"))))
	{
		const FString SystemToken = SystemSummary->GetStringField(TEXT("snapshot_token"));
		SystemArgs->SetStringField(TEXT("report_mode"), TEXT("details")); SystemArgs->SetStringField(TEXT("snapshot_token"), SystemToken); SystemArgs->SetNumberField(TEXT("page_size"), 1);
		int32 SystemCount = 0; TSet<FString> SystemIds; FString SystemCursor;
		do
		{
			if (!SystemCursor.IsEmpty()) SystemArgs->SetStringField(TEXT("cursor"), SystemCursor);
			const auto Page = Request(SystemArgs, HeadersA, true);
			if (!TestTrue(TEXT("Native system detail page succeeds"), Page->GetBoolField(TEXT("success")))) break;
			for (const auto& Record : Page->GetArrayField(TEXT("records"))) { ++SystemCount; SystemIds.Add(Record->AsObject()->GetStringField(TEXT("record_id"))); }
			SystemCursor = Page->GetStringField(TEXT("next_cursor"));
		} while (!SystemCursor.IsEmpty() && SystemCount < 10000);
		TestEqual(TEXT("System paging loses no native report records"), SystemCount, SystemSummary->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")));
		TestEqual(TEXT("System paging duplicates no record"), SystemCount, SystemIds.Num());
		SystemArgs->Values.Remove(TEXT("cursor"));
		TestEqual(TEXT("System snapshot is bound to its session"), Request(SystemArgs, HeadersB, true)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		SystemArgs->SetStringField(TEXT("asset_path"), Script->GetPathName());
		TestEqual(TEXT("System snapshot is bound to exact object identity"), Request(SystemArgs, HeadersA, true)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		SystemArgs->SetStringField(TEXT("asset_path"), System->GetPathName());
		auto StackArgs = MakeShared<FJsonObject>(); StackArgs->SetStringField(TEXT("script_path"), System->GetPathName()); StackArgs->SetStringField(TEXT("report_mode"), TEXT("details")); StackArgs->SetStringField(TEXT("snapshot_token"), SystemToken);
		TestEqual(TEXT("Stack validator cannot consume system snapshot"), Request(StackArgs, HeadersA)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH")));
		SystemArgs->SetStringField(TEXT("filter_variable"), TEXT("Particles.Absent"));
		const auto EmptySystemPage = Request(SystemArgs, HeadersA, true);
		TestEqual(TEXT("System output filtering retains full analysis count"), EmptySystemPage->GetObjectField(TEXT("summary"))->GetIntegerField(TEXT("record_count")), SystemCount);
		TestEqual(TEXT("System unknown-variable filter is empty output"), EmptySystemPage->GetArrayField(TEXT("records")).Num(), 0);
		SystemArgs->Values.Remove(TEXT("filter_variable"));
		VFXForgeNiagaraStackAudit::ExpireSnapshotForTest(SystemToken);
		TestEqual(TEXT("System expired token refused"), Request(SystemArgs, HeadersA, true)->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_SNAPSHOT_EXPIRED_OR_UNKNOWN")));
	}
	TestEqual(TEXT("System paging preserves dirty state"), SystemPackage->IsDirty(), SystemDirty);
	TestEqual(TEXT("System paging preserves graph revision"), SystemSource->NodeGraph->GetChangeID(), SystemRevision);
	TestTrue(TEXT("Request scope cleared outside authenticated call"), FVFXForgeMcpServer::GetCurrentRequestScope().IsEmpty());
	Server.Stop();
	TestTrue(TEXT("Stop revokes old sessions"), Server.HandleJsonRpcRequest(List, HeadersA, bNotification, Unused)->HasField(TEXT("error")));
	return true;
}
#endif
