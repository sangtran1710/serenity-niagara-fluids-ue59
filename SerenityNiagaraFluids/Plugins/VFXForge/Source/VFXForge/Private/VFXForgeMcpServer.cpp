#include "VFXForgeMcpServer.h"
#include "VFXForgeQuickCapture.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpPath.h"
#include "HttpServerConstants.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/EngineVersion.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeToolRegistry.h"

namespace
{
constexpr TCHAR JsonRpcVersion[] = TEXT("2.0");
constexpr TCHAR SessionHeaderName[] = TEXT("Mcp-Session-Id");
constexpr TCHAR SupportedProtocolVersion[] = TEXT("2025-03-26");
constexpr int32 MaxRequestBodyBytes = 16 * 1024 * 1024;
FString CurrentRequestScope;

// Native tool results are shared object graphs, not necessarily JSON trees.
// Refuse cycles and excessive output before the recursive writer allocates.
bool IsBoundedJsonTree(const TSharedRef<FJsonObject>& Root)
{
    TSet<const FJsonObject*> Ancestors;
    int32 Nodes=0;int64 StringUnits=0;
    TFunction<bool(const TSharedPtr<FJsonValue>&,int32)> Visit;
    Visit=[&](const TSharedPtr<FJsonValue>& Value,int32 Depth)->bool
    {
        if(!Value||Depth>256||++Nodes>100000)return false;
        if(Value->Type==EJson::Object)
        {
            const auto Object=Value->AsObject();if(!Object||Ancestors.Contains(Object.Get()))return false;Ancestors.Add(Object.Get());
            for(const auto& Pair:Object->Values){StringUnits+=Pair.Key.Len();if(StringUnits>8*1024*1024||!Visit(Pair.Value,Depth+1))return false;}
            Ancestors.Remove(Object.Get());
        }
        else if(Value->Type==EJson::Array){for(const auto& Item:Value->AsArray())if(!Visit(Item,Depth+1))return false;}
        else if(Value->Type==EJson::String){StringUnits+=Value->AsString().Len();if(StringUnits>8*1024*1024)return false;}
        return true;
    };
    return Visit(MakeShared<FJsonValueObject>(Root),0);
}

FString SerializeJson(const TSharedRef<FJsonObject>& Object)
{
	FString Serialized;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
	FJsonSerializer::Serialize(Object, Writer);
	return Serialized;
}

TSharedRef<FJsonObject> MakeObjectSchema(const TArray<FString>& RequiredFields, const TMap<FString, FString>& PropertyTypes)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);

	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& Property : PropertyTypes)
	{
		TSharedRef<FJsonObject> PropertySchema = MakeShared<FJsonObject>();
		PropertySchema->SetStringField(TEXT("type"), Property.Value);
		Properties->SetObjectField(Property.Key, PropertySchema);
	}
	Schema->SetObjectField(TEXT("properties"), Properties);

	TArray<TSharedPtr<FJsonValue>> Required;
	for (const FString& Field : RequiredFields)
	{
		Required.Add(MakeShared<FJsonValueString>(Field));
	}
	Schema->SetArrayField(TEXT("required"), Required);
	return Schema;
}

bool IsLoopbackAddress(const FString& Address)
{
	return Address.IsEmpty()
		|| Address.Equals(TEXT("localhost"), ESearchCase::IgnoreCase)
		|| Address.Equals(TEXT("127.0.0.1"), ESearchCase::IgnoreCase)
		|| Address.Equals(TEXT("::1"), ESearchCase::IgnoreCase);
}

bool IsLocalOrigin(const FString& Origin)
{
	FString Normalized = Origin;
	Normalized.TrimStartAndEndInline();
	Normalized.ToLowerInline();

	const bool bHttp = Normalized.StartsWith(TEXT("http://"));
	const bool bHttps = Normalized.StartsWith(TEXT("https://"));
	if (!bHttp && !bHttps)
	{
		return false;
	}

	const int32 SchemeLength = bHttp ? 7 : 8;
	const FString HostPort = Normalized.Mid(SchemeLength);
	if (HostPort.IsEmpty() || HostPort.Contains(TEXT("/")))
	{
		return false;
	}

	FString Host = HostPort;
	if (const int32 ColonIndex = HostPort.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromEnd); ColonIndex != INDEX_NONE)
	{
		Host = HostPort.Left(ColonIndex);
		const FString Port = HostPort.Mid(ColonIndex + 1);
		if (Port.IsEmpty() || !Port.IsNumeric())
		{
			return false;
		}
	}

	return Host == TEXT("localhost") || Host == TEXT("127.0.0.1");
}
}

struct FVFXForgeMcpServer::FPendingRequest
{
	FString Body;
	TMap<FString, TArray<FString>> Headers;
	TFunction<void(TUniquePtr<FHttpServerResponse>&&)> OnComplete;
};

FVFXForgeMcpServer::FVFXForgeMcpServer(FVFXForgeToolRegistry& InToolRegistry)
	: ToolRegistry(InToolRegistry)
	, CachedProjectName(FApp::GetProjectName())
	, CachedProjectDir(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))
	, CachedEngineVersion(FEngineVersion::Current().ToString())
	, CachedProcessId(static_cast<int32>(FPlatformProcess::GetCurrentProcessId()))
{
}

FVFXForgeMcpServer::~FVFXForgeMcpServer()
{
	Stop();
}

const FString& FVFXForgeMcpServer::GetServerInstanceId()
{
	static const FString ServerInstanceId = FGuid::NewGuid().ToString();
	return ServerInstanceId;
}

TSharedRef<FJsonObject> FVFXForgeMcpServer::BuildHealthPayload() const
{
	const int32 QueueDepth = FMath::Max(0, PendingQueueDepth.Load());
	const bool bBusy = bGameThreadExecutingTool.Load() || QueueDepth > 0;
	TSharedRef<FJsonObject> Health = MakeShared<FJsonObject>();
	Health->SetBoolField(TEXT("ok"), true);
	Health->SetBoolField(TEXT("success"), true);
	Health->SetStringField(TEXT("product"), TEXT("VFX Forge"));
	Health->SetStringField(TEXT("plugin_version"), TEXT("0.2.1"));
	Health->SetStringField(TEXT("server_instance_id"), GetServerInstanceId());
	Health->SetStringField(TEXT("project_name"), CachedProjectName);
	Health->SetStringField(TEXT("project_dir"), CachedProjectDir);
	Health->SetStringField(TEXT("engine_version"), CachedEngineVersion);
	Health->SetNumberField(TEXT("pid"), CachedProcessId);
	Health->SetNumberField(TEXT("process_id"), CachedProcessId);
	Health->SetNumberField(TEXT("mcp_port"), BoundPort.Load());
	Health->SetStringField(TEXT("mcp_endpoint"), CachedEndpointPath);
	Health->SetBoolField(TEXT("busy"), bBusy);
	Health->SetNumberField(TEXT("queue_depth"), QueueDepth);
	return Health;
}

FString FVFXForgeMcpServer::GetCurrentRequestScope()
{
	return IsInGameThread() ? CurrentRequestScope : FString();
}

bool FVFXForgeMcpServer::Start(const int32 InPort, const FString& InEndpointPath)
{
	if (bRunning.Load())
	{
		return true;
	}

	if (InPort < 1 || InPort > 65535)
	{
		UE_LOG(LogTemp, Error, TEXT("Forge MCP port %d is invalid."), InPort);
		return false;
	}

	if (!HasLoopbackBinding(InPort))
	{
		UE_LOG(LogTemp, Error, TEXT("Forge MCP refused to start: HTTPServer port %d is not configured for loopback binding."), InPort);
		return false;
	}

	// Binding is only checked by GetHttpRouter after listeners are enabled.
	FHttpServerModule::Get().StartAllListeners();
	TArray<int32> CandidatePorts = {InPort};
	for (int32 Port = 19090; Port <= 19100; ++Port)
	{
		CandidatePorts.AddUnique(Port);
	}
	for (const int32 CandidatePort : CandidatePorts)
	{
		if (!HasLoopbackBinding(CandidatePort)) continue;
		Router = FHttpServerModule::Get().GetHttpRouter(CandidatePort, true);
		if (!Router.IsValid()) continue;

		const FString EndpointPath = NormalizeEndpointPath(InEndpointPath);
		CachedEndpointPath = EndpointPath;
		const TWeakPtr<FVFXForgeMcpServer> WeakServer = AsShared();
		RouteHandle = Router->BindRoute(
			FHttpPath(EndpointPath),
			EHttpServerRequestVerbs::VERB_GET | EHttpServerRequestVerbs::VERB_POST,
			FHttpRequestHandler::CreateLambda([WeakServer](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
			{
				const TSharedPtr<FVFXForgeMcpServer> Server = WeakServer.Pin();
				if (!Server.IsValid())
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Forge MCP is unavailable."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::ServiceUnavail;
					OnComplete(MoveTemp(Response));
					return true;
				}

				if (!Server->ValidateHttpOrigin(Request.Headers))
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Origin is not allowed."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::Forbidden;
					OnComplete(MoveTemp(Response));
					return true;
				}

				if (Request.Verb == EHttpServerRequestVerbs::VERB_GET)
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("This server does not provide an SSE stream."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::BadMethod;
					Response->Headers.FindOrAdd(TEXT("Allow")).Add(TEXT("POST"));
					OnComplete(MoveTemp(Response));
					return true;
				}

				return Server->HandleHttpRequest(Request, OnComplete);
			}));
		if (!RouteHandle.IsValid())
		{
			Router.Reset();
			continue;
		}

		const FString HealthEndpointPath = EndpointPath == TEXT("/")
			? TEXT("/health")
			: (EndpointPath + TEXT("/health"));
		HealthRouteHandle = Router->BindRoute(
			FHttpPath(HealthEndpointPath),
			EHttpServerRequestVerbs::VERB_GET,
			FHttpRequestHandler::CreateLambda([WeakServer](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
			{
				const TSharedPtr<FVFXForgeMcpServer> Server = WeakServer.Pin();
				if (!Server.IsValid() || !Server->IsRunning())
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Forge MCP is unavailable."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::ServiceUnavail;
					OnComplete(MoveTemp(Response));
					return true;
				}

				if (!Server->ValidateHttpOrigin(Request.Headers))
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Origin is not allowed."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::Forbidden;
					OnComplete(MoveTemp(Response));
					return true;
				}

				// Answered immediately on the HTTP listener thread without queueing onto CoreTicker / GameThread.
				TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(
					SerializeJson(Server->BuildHealthPayload()),
					TEXT("application/json"));
				Response->Code = EHttpServerResponseCodes::Ok;
				OnComplete(MoveTemp(Response));
				return true;
			}));
		if (!HealthRouteHandle.IsValid())
		{
			Router->UnbindRoute(RouteHandle);
			RouteHandle.Reset();
			Router.Reset();
			continue;
		}

		BoundPort.Store(CandidatePort);
		RequestGeneration = FGuid::NewGuid();
		bRunning.Store(true);
		UE_LOG(LogTemp, Log, TEXT("Forge MCP listening at http://127.0.0.1:%d%s (preferred %d)"), BoundPort.Load(), *EndpointPath, InPort);
		return true;
	}
	UE_LOG(LogTemp, Error, TEXT("Forge MCP could not bind preferred port %d or discovery range 19090-19100."), InPort);
	return false;
}

void FVFXForgeMcpServer::Stop()
{
	bRunning.Store(false);

	if (Router.IsValid())
	{
		if (HealthRouteHandle.IsValid())
		{
			Router->UnbindRoute(HealthRouteHandle);
		}
		if (RouteHandle.IsValid())
		{
			Router->UnbindRoute(RouteHandle);
		}
	}

	HealthRouteHandle.Reset();
	RouteHandle.Reset();
	Router.Reset();
	BoundPort.Store(0);

	TArray<FPendingRequest> AbortedRequests;
	{
		FScopeLock Lock(&PendingRequestsMutex);
		FPendingRequest PendingRequest;
		while (PendingRequests.Dequeue(PendingRequest))
		{
			AbortedRequests.Add(MoveTemp(PendingRequest));
		}
		PendingQueueDepth.Store(0);
		bRequestProcessingScheduled.Store(false);
	}
	for (FPendingRequest& AbortedRequest : AbortedRequests)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Forge MCP stopped before the request completed."), TEXT("text/plain"));
		Response->Code = EHttpServerResponseCodes::ServiceUnavail;
		AbortedRequest.OnComplete(MoveTemp(Response));
	}

	ClientSessions.Reset();
}

bool FVFXForgeMcpServer::IsRunning() const
{
	return bRunning.Load();
}

bool FVFXForgeMcpServer::HandleHttpRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	if (Request.Body.Num() > MaxRequestBodyBytes)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Request body is too large."), TEXT("text/plain"));
		Response->Code = EHttpServerResponseCodes::RequestTooLarge;
		OnComplete(MoveTemp(Response));
		return true;
	}

	FUTF8ToTCHAR BodyConverter(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
	FString BodyString(BodyConverter.Length(), BodyConverter.Get());

	// Fast off-GameThread health probe: answer JSON-RPC "forge/health" directly on the HTTP listener thread
	// without queueing onto CoreTicker, so shader/Niagara compilation never blocks session discovery.
	if (Request.Body.Num() <= 4096 && BodyString.Contains(TEXT("forge/health"), ESearchCase::CaseSensitive))
	{
		TSharedPtr<FJsonObject> FastRequest;
		const TSharedRef<TJsonReader<>> FastReader = TJsonReaderFactory<>::Create(BodyString);
		if (FJsonSerializer::Deserialize(FastReader, FastRequest) && FastRequest.IsValid())
		{
			const TSharedPtr<FJsonValue> Id = FastRequest->TryGetField(TEXT("id"));
			FString RpcVersion, RpcMethod;
			if (FastRequest->TryGetStringField(TEXT("jsonrpc"), RpcVersion)
				&& RpcVersion == JsonRpcVersion
				&& FastRequest->TryGetStringField(TEXT("method"), RpcMethod)
				&& RpcMethod == TEXT("forge/health"))
			{
				if (!bRunning.Load())
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Forge MCP is stopping."), TEXT("text/plain"));
					Response->Code = EHttpServerResponseCodes::ServiceUnavail;
					OnComplete(MoveTemp(Response));
					return true;
				}
				if (!Id.IsValid())
				{
					TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Ok();
					Response->Code = EHttpServerResponseCodes::Accepted;
					OnComplete(MoveTemp(Response));
					return true;
				}
				const TSharedRef<FJsonObject> HealthResponse = MakeJsonRpcResult(Id, BuildHealthPayload());
				TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(SerializeJson(HealthResponse), TEXT("application/json"));
				Response->Code = EHttpServerResponseCodes::Ok;
				OnComplete(MoveTemp(Response));
				return true;
			}
		}
	}

	FPendingRequest PendingRequest;
	PendingRequest.Body = MoveTemp(BodyString);
	PendingRequest.Headers = Request.Headers;
	PendingRequest.OnComplete = OnComplete;
	{
		FScopeLock Lock(&PendingRequestsMutex);
		if (!bRunning.Load())
		{
			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(TEXT("Forge MCP is stopping."), TEXT("text/plain"));
			Response->Code = EHttpServerResponseCodes::ServiceUnavail;
			OnComplete(MoveTemp(Response));
			return true;
		}
		PendingRequests.Enqueue(MoveTemp(PendingRequest));
		++PendingQueueDepth;
	}
	ScheduleRequestProcessing();
	return true;
}

void FVFXForgeMcpServer::ScheduleRequestProcessing()
{
	if (!bRequestProcessingScheduled.Exchange(true))
	{
		const TWeakPtr<FVFXForgeMcpServer> WeakServer = AsShared();
		// Dispatch on CoreTicker (outside TaskGraph ProcessThreadUntilIdle) so UE 5.8 Interchange/AssetTools never trip TaskGraph RecursionGuard == 1.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakServer](float) -> bool
		{
			if (const TSharedPtr<FVFXForgeMcpServer> Server = WeakServer.Pin())
			{
				Server->ProcessNextRequest();
			}
			return false;
		}), 0.0f);
	}
}

void FVFXForgeMcpServer::ProcessNextRequest()
{
	FPendingRequest PendingRequest;
	bool bHasRequest = false;
	{
		FScopeLock Lock(&PendingRequestsMutex);
		bHasRequest = PendingRequests.Dequeue(PendingRequest);
		if (bHasRequest)
		{
			--PendingQueueDepth;
		}
	}
	if (bHasRequest)
	{
		ProcessRequest(MoveTemp(PendingRequest));

		const TWeakPtr<FVFXForgeMcpServer> WeakServer = AsShared();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakServer](float) -> bool
		{
			if (const TSharedPtr<FVFXForgeMcpServer> Server = WeakServer.Pin())
			{
				Server->ProcessNextRequest();
			}
			return false;
		}), 0.0f);
		return;
	}

	bRequestProcessingScheduled.Store(false);
	bool bHasMoreRequests = false;
	{
		FScopeLock Lock(&PendingRequestsMutex);
		bHasMoreRequests = !PendingRequests.IsEmpty();
	}
	if (bHasMoreRequests)
	{
		ScheduleRequestProcessing();
	}
}

void FVFXForgeMcpServer::ProcessRequest(FPendingRequest&& Request)
{
	bGameThreadExecutingTool.Store(true);
	ON_SCOPE_EXIT { bGameThreadExecutingTool.Store(false); };

	bool bIsNotification = false;
	FString NewSessionId;
	const TSharedRef<FJsonObject> ResponseObject = HandleJsonRpcRequest(Request.Body, Request.Headers, bIsNotification, NewSessionId);

	if (bIsNotification)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Ok();
		Response->Code = EHttpServerResponseCodes::Accepted;
		Request.OnComplete(MoveTemp(Response));
		return;
	}

	TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(SerializeJson(ResponseObject), TEXT("application/json"));
	Response->Code = EHttpServerResponseCodes::Ok;
	if (!NewSessionId.IsEmpty())
	{
		Response->Headers.FindOrAdd(SessionHeaderName).Add(NewSessionId);
	}
	Request.OnComplete(MoveTemp(Response));
}

TSharedRef<FJsonObject> FVFXForgeMcpServer::HandleJsonRpcRequest(
	const FString& Body,
	const TMap<FString, TArray<FString>>& Headers,
	bool& bOutIsNotification,
	FString& OutSessionId)
{
	bOutIsNotification = false;
	OutSessionId.Reset();

	TSharedPtr<FJsonObject> Request;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, Request) || !Request.IsValid())
	{
		return MakeJsonRpcError(nullptr, -32700, TEXT("Request body is not valid JSON."));
	}

	const TSharedPtr<FJsonValue> Id = Request->TryGetField(TEXT("id"));
	const TSharedPtr<FJsonValue> JsonRpc = Request->TryGetField(TEXT("jsonrpc"));
	const TSharedPtr<FJsonValue> MethodValue = Request->TryGetField(TEXT("method"));
	if (!JsonRpc.IsValid() || JsonRpc->Type != EJson::String || JsonRpc->AsString() != JsonRpcVersion
		|| !MethodValue.IsValid() || MethodValue->Type != EJson::String)
	{
		return MakeJsonRpcError(Id, -32600, TEXT("A JSON-RPC 2.0 request requires string jsonrpc and method fields."));
	}

	const FString Method = MethodValue->AsString();
	const TSharedPtr<FJsonValue> ParamsValue = Request->TryGetField(TEXT("params"));
	if (ParamsValue.IsValid() && ParamsValue->Type != EJson::Object)
	{
		return MakeJsonRpcError(Id, -32602, TEXT("params must be a JSON object when provided."));
	}
	const TSharedPtr<FJsonObject> Params = ParamsValue.IsValid() ? ParamsValue->AsObject() : nullptr;

	if (Method == TEXT("forge/health"))
	{
		if (!Id.IsValid())
		{
			bOutIsNotification = true;
			return MakeShared<FJsonObject>();
		}
		return MakeJsonRpcResult(Id, BuildHealthPayload());
	}

	if (Method == TEXT("initialize"))
	{
		if (!Id.IsValid() || !Params.IsValid())
		{
			return MakeJsonRpcError(Id, -32600, TEXT("initialize requires an id and object params."));
		}

		FString ProtocolVersion;
		if (!Params->TryGetStringField(TEXT("protocolVersion"), ProtocolVersion) || ProtocolVersion.IsEmpty())
		{
			return MakeJsonRpcError(Id, -32602, TEXT("initialize.params.protocolVersion must be a non-empty string."));
		}

		if (ClientSessions.Num() >= 1024)
		{
			return MakeJsonRpcError(Id, -32003, TEXT("MCP session limit reached. Reconnect the Forge server to clear sessions."), TEXT("SESSION_LIMIT"));
		}
		OutSessionId = FGuid::NewGuid().ToString();
		ClientSessions.Add(OutSessionId, false);

		TSharedRef<FJsonObject> Capabilities = MakeShared<FJsonObject>();
		Capabilities->SetObjectField(TEXT("tools"), MakeShared<FJsonObject>());
		TSharedRef<FJsonObject> ServerInfo = MakeShared<FJsonObject>();
		ServerInfo->SetStringField(TEXT("name"), TEXT("VFX Forge"));
		ServerInfo->SetStringField(TEXT("version"), TEXT("0.2.1"));
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(
			TEXT("protocolVersion"),
			ProtocolVersion == SupportedProtocolVersion ? ProtocolVersion : FString(SupportedProtocolVersion));
		Result->SetObjectField(TEXT("capabilities"), Capabilities);
		Result->SetObjectField(TEXT("serverInfo"), ServerInfo);
		Result->SetStringField(TEXT("instructions"), TEXT("Discover tools with list_toolsets and describe_toolset. Invoke child tools through call_tool with toolset_name, tool_name, and nested arguments; child names are not root meta-tools. Use the discovered input_schema and satisfy Knowledge and MaterialAnalysis gates before mutation."));
		return MakeJsonRpcResult(Id, Result);
	}

	FString SessionError;
	if (!ValidateSession(Headers, SessionError))
	{
		return MakeJsonRpcError(Id, -32001, SessionError, TEXT("INVALID_SESSION"));
	}

	if (Method == TEXT("notifications/initialized"))
	{
		if (Id.IsValid())
		{
			return MakeJsonRpcError(Id, -32600, TEXT("notifications/initialized must not include an id."));
		}
		ClientSessions.FindChecked(GetHeaderValue(Headers, SessionHeaderName)) = true;
		bOutIsNotification = true;
		return MakeShared<FJsonObject>();
	}

	if (Method == TEXT("ping"))
	{
		if (!Id.IsValid())
		{
			bOutIsNotification = true;
			return MakeShared<FJsonObject>();
		}
		return MakeJsonRpcResult(Id, MakeShared<FJsonObject>());
	}

	if (!Id.IsValid())
	{
		bOutIsNotification = true;
		return MakeShared<FJsonObject>();
	}

	if (!ClientSessions.FindChecked(GetHeaderValue(Headers, SessionHeaderName)))
	{
		return MakeJsonRpcError(Id, -32002, TEXT("Client must send notifications/initialized before calling tools."), TEXT("CLIENT_NOT_INITIALIZED"));
	}

	if (Method == TEXT("tools/list"))
	{
		if (!Id.IsValid())
		{
			bOutIsNotification = true;
			return MakeShared<FJsonObject>();
		}

		TArray<TSharedPtr<FJsonValue>> Tools;
		auto AddMetaTool = [&Tools](const FString& Name, const FString& Description, const TSharedRef<FJsonObject>& InputSchema)
		{
			TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), Name);
			Tool->SetStringField(TEXT("description"), Description);
			Tool->SetObjectField(TEXT("inputSchema"), InputSchema);
			Tools.Add(MakeShared<FJsonValueObject>(Tool));
		};

		AddMetaTool(TEXT("list_toolsets"), TEXT("Lists Forge toolsets."), MakeObjectSchema({}, {}));
		AddMetaTool(TEXT("describe_toolset"), TEXT("Describes the tools in one Forge toolset (supports optional whitespace-separated keyword filter)."), MakeObjectSchema({ TEXT("toolset_name") }, { { TEXT("toolset_name"), TEXT("string") }, { TEXT("filter"), TEXT("string") } }));
		AddMetaTool(TEXT("call_tool"), TEXT("Calls one Forge tool by toolset and tool name."), MakeObjectSchema({ TEXT("toolset_name"), TEXT("tool_name"), TEXT("arguments") }, { { TEXT("toolset_name"), TEXT("string") }, { TEXT("tool_name"), TEXT("string") }, { TEXT("arguments"), TEXT("object") } }));
		AddMetaTool(TEXT("get_full_manifest"), TEXT("Returns all toolsets with their full tool schemas in a single call. Call this once at session start to discover the complete API surface."), MakeObjectSchema({}, {}));

		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetArrayField(TEXT("tools"), Tools);
		return MakeJsonRpcResult(Id, Result);
	}

	if (Method != TEXT("tools/call"))
	{
		return MakeJsonRpcError(Id, -32601, FString::Printf(TEXT("Unsupported method: %s"), *Method));
	}
	if (!Id.IsValid())
	{
		bOutIsNotification = true;
		return MakeShared<FJsonObject>();
	}
	if (!Params.IsValid())
	{
		return MakeJsonRpcError(Id, -32602, TEXT("tools/call requires object params."));
	}

	FString MetaToolName;
	if (!Params->TryGetStringField(TEXT("name"), MetaToolName))
	{
		return MakeJsonRpcError(Id, -32602, TEXT("tools/call.params.name must be a string."));
	}
	TSharedPtr<FJsonObject> MetaArguments = MakeShared<FJsonObject>();
	if (Params->HasField(TEXT("arguments")))
	{
		const TSharedPtr<FJsonObject>* ProvidedArguments = nullptr;
		if (!Params->TryGetObjectField(TEXT("arguments"), ProvidedArguments) || !ProvidedArguments || !ProvidedArguments->IsValid())
		{
			return MakeJsonRpcError(Id, -32602, TEXT("tools/call.params.arguments must be an object when provided."));
		}
		MetaArguments = *ProvidedArguments;
	}
	if (!MetaArguments.IsValid())
	{
		return MakeJsonRpcError(Id, -32602, TEXT("tools/call.params.arguments must be an object."));
	}

	TSharedPtr<FJsonObject> ToolResult;
    bool QuickCapture=false;
	const FString PreviousScope = CurrentRequestScope;
	CurrentRequestScope = RequestGeneration.ToString() + TEXT(":") + GetHeaderValue(Headers, SessionHeaderName);
	ON_SCOPE_EXIT { CurrentRequestScope = PreviousScope; };
	bool bToolSucceeded = true;
	if (MetaToolName == TEXT("list_toolsets"))
	{
		ToolResult = ToolRegistry.ListToolsets();
	}
	else if (MetaToolName == TEXT("describe_toolset"))
	{
		FString ToolsetName;
		if (!MetaArguments->TryGetStringField(TEXT("toolset_name"), ToolsetName) || ToolsetName.IsEmpty())
		{
			return MakeJsonRpcError(Id, -32602, TEXT("describe_toolset requires non-empty string toolset_name."));
		}
		FString FilterQuery;
		if (MetaArguments->HasField(TEXT("filter"))
			&& !MetaArguments->HasTypedField<EJson::Null>(TEXT("filter"))
			&& !MetaArguments->TryGetStringField(TEXT("filter"), FilterQuery))
		{
			return MakeJsonRpcError(Id, -32602, TEXT("describe_toolset optional filter must be a string when provided."));
		}
		ToolResult = ToolRegistry.DescribeToolset(ToolsetName, FilterQuery);
		bToolSucceeded = ToolResult->GetBoolField(TEXT("success"));
	}
	else if (MetaToolName == TEXT("get_full_manifest"))
	{
		ToolResult = ToolRegistry.GetFullManifest();
	}
	else if (MetaToolName == TEXT("call_tool"))
	{
		FString ToolsetName;
		FString ToolName;
		const TSharedPtr<FJsonObject>* Arguments = nullptr;
		if (!MetaArguments->TryGetStringField(TEXT("toolset_name"), ToolsetName) || ToolsetName.IsEmpty()
			|| !MetaArguments->TryGetStringField(TEXT("tool_name"), ToolName) || ToolName.IsEmpty()
			|| !MetaArguments->TryGetObjectField(TEXT("arguments"), Arguments) || !Arguments || !Arguments->IsValid())
		{
			return MakeJsonRpcError(Id, -32602, TEXT("call_tool requires non-empty toolset_name, tool_name, and object arguments."));
		}
		bToolSucceeded = ToolRegistry.ExecuteTool(ToolsetName, ToolName, *Arguments, ToolResult);
        QuickCapture=ToolsetName==TEXT("VFXReview")&&(ToolName==TEXT("capture_vfx_frame")||ToolName==TEXT("poll_vfx_review_sweep")||ToolName==TEXT("frame_review"));
	}
	else
	{
		return MakeJsonRpcError(Id, -32602, FString::Printf(TEXT("Unsupported Forge meta-tool: %s. Discover the owning toolset with list_toolsets and describe_toolset, then use call_tool with toolset_name, tool_name, and nested arguments. Child tools cannot be called directly at the root."), *MetaToolName), TEXT("UNSUPPORTED_META_TOOL"));
	}

	if (!ToolResult.IsValid())
	{
		return MakeJsonRpcError(Id, -32000, TEXT("The Forge tool did not return a result."), TEXT("TOOL_RESULT_MISSING"));
	}

    if(!IsBoundedJsonTree(ToolResult.ToSharedRef()))
        return MakeJsonRpcError(Id,-32603,TEXT("Tool result contains a cycle or exceeds serialization limits. Narrow the request; no result was serialized."),TEXT("TOOL_RESULT_NOT_SERIALIZABLE"));

	TSharedRef<FJsonObject> CallResult = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
	Content->SetStringField(TEXT("type"), TEXT("text"));
	Content->SetStringField(TEXT("text"), SerializeJson(ToolResult.ToSharedRef()));
	TArray<TSharedPtr<FJsonValue>> Contents{MakeShared<FJsonValueObject>(Content)};
    if(QuickCapture&&bToolSucceeded)
    {
        FString ImageError;
        if(!VFXForgeQuickCapture::AppendImage(ToolResult,Contents,ImageError))
        {ToolResult->SetStringField(TEXT("image_content_error"),ImageError);ToolResult->SetBoolField(TEXT("image_content_attached"),false);}
        else ToolResult->SetBoolField(TEXT("image_content_attached"),Contents.Num()>1);
        Content->SetStringField(TEXT("text"),SerializeJson(ToolResult.ToSharedRef()));
    }
    CallResult->SetArrayField(TEXT("content"),Contents);
	CallResult->SetObjectField(TEXT("structuredContent"), ToolResult);
	CallResult->SetBoolField(TEXT("isError"), !bToolSucceeded);
	return MakeJsonRpcResult(Id, CallResult);
}

TSharedRef<FJsonObject> FVFXForgeMcpServer::MakeJsonRpcError(const TSharedPtr<FJsonValue>& Id, const int32 Code, const FString& Message, const FString& DataCode) const
{
	TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetNumberField(TEXT("code"), Code);
	Error->SetStringField(TEXT("message"), Message);
	if (!DataCode.IsEmpty())
	{
		TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
		Data->SetStringField(TEXT("code"), DataCode);
		Error->SetObjectField(TEXT("data"), Data);
	}

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
	Response->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());
	Response->SetObjectField(TEXT("error"), Error);
	return Response;
}

TSharedRef<FJsonObject> FVFXForgeMcpServer::MakeJsonRpcResult(const TSharedPtr<FJsonValue>& Id, const TSharedRef<FJsonObject>& Result) const
{
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
	Response->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());
	Response->SetObjectField(TEXT("result"), Result);
	return Response;
}

bool FVFXForgeMcpServer::ValidateSession(const TMap<FString, TArray<FString>>& Headers, FString& OutError) const
{
	const FString RequestSessionId = GetHeaderValue(Headers, SessionHeaderName);
	if (RequestSessionId.IsEmpty() || !ClientSessions.Contains(RequestSessionId))
	{
		OutError = TEXT("Request is missing a valid Mcp-Session-Id header. Call initialize first.");
		return false;
	}
	return true;
}

bool FVFXForgeMcpServer::ValidateHttpOrigin(const TMap<FString, TArray<FString>>& Headers) const
{
	const FString Origin = GetHeaderValue(Headers, TEXT("Origin"));
	return Origin.IsEmpty() || IsLocalOrigin(Origin);
}

bool FVFXForgeMcpServer::HasLoopbackBinding(const int32 InPort) const
{
	FString BindAddress;
	GConfig->GetString(TEXT("HTTPServer.Listeners"), TEXT("DefaultBindAddress"), BindAddress, GEngineIni);

	TArray<FString> ListenerOverrides;
	if (GConfig->GetArray(TEXT("HTTPServer.Listeners"), TEXT("ListenerOverrides"), ListenerOverrides, GEngineIni))
	{
		for (FString Override : ListenerOverrides)
		{
			Override.TrimStartAndEndInline();
			Override.ReplaceInline(TEXT("("), TEXT(""));
			Override.ReplaceInline(TEXT(")"), TEXT(""));
			uint32 ConfiguredPort = 0;
			if (FParse::Value(*Override, TEXT("Port="), ConfiguredPort) && ConfiguredPort == static_cast<uint32>(InPort))
			{
				FParse::Value(*Override, TEXT("BindAddress="), BindAddress);
				break;
			}
		}
	}

	return IsLoopbackAddress(BindAddress);
}

FString FVFXForgeMcpServer::GetHeaderValue(const TMap<FString, TArray<FString>>& Headers, const FString& HeaderName)
{
	for (const TPair<FString, TArray<FString>>& Header : Headers)
	{
		if (Header.Key.Equals(HeaderName, ESearchCase::IgnoreCase) && !Header.Value.IsEmpty())
		{
			return Header.Value[0];
		}
	}
	return FString();
}

FString FVFXForgeMcpServer::NormalizeEndpointPath(const FString& InPath)
{
	FString Path = InPath;
	Path.TrimStartAndEndInline();
	if (Path.IsEmpty())
	{
		return TEXT("/mcp");
	}
	return Path.StartsWith(TEXT("/")) ? Path : FString(TEXT("/")) + Path;
}
