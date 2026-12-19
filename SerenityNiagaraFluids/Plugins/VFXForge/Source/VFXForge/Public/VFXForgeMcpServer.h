#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "HAL/CriticalSection.h"
#include "HttpRouteHandle.h"
#include "Templates/SharedPointer.h"

class IHttpRouter;
class FVFXForgeToolRegistry;
struct FHttpServerRequest;
class FJsonObject;

class VFXFORGE_API FVFXForgeMcpServer final : public TSharedFromThis<FVFXForgeMcpServer>
{
public:
	explicit FVFXForgeMcpServer(FVFXForgeToolRegistry& InToolRegistry);
	~FVFXForgeMcpServer();

	bool Start(int32 InPort, const FString& InEndpointPath);
	void Stop();
	bool IsRunning() const;
	int32 GetBoundPort() const { return BoundPort.Load(); }
	static const FString& GetServerInstanceId();
	TSharedRef<FJsonObject> BuildHealthPayload() const;
	// Available only while executing an authenticated MCP request on the game thread.
	static FString GetCurrentRequestScope();

private:
	struct FPendingRequest;

	bool HandleHttpRequest(const FHttpServerRequest& Request, const TFunction<void(TUniquePtr<struct FHttpServerResponse>&&)>& OnComplete);
	void ScheduleRequestProcessing();
	void ProcessNextRequest();
	void ProcessRequest(FPendingRequest&& Request);

	TSharedRef<FJsonObject> HandleJsonRpcRequest(const FString& Body, const TMap<FString, TArray<FString>>& Headers, bool& bOutIsNotification, FString& OutSessionId);
	TSharedRef<FJsonObject> MakeJsonRpcError(const TSharedPtr<class FJsonValue>& Id, int32 Code, const FString& Message, const FString& DataCode = FString()) const;
	TSharedRef<FJsonObject> MakeJsonRpcResult(const TSharedPtr<class FJsonValue>& Id, const TSharedRef<FJsonObject>& Result) const;
	bool ValidateSession(const TMap<FString, TArray<FString>>& Headers, FString& OutError) const;
	bool ValidateHttpOrigin(const TMap<FString, TArray<FString>>& Headers) const;
	bool HasLoopbackBinding(int32 InPort) const;
	static FString GetHeaderValue(const TMap<FString, TArray<FString>>& Headers, const FString& HeaderName);
	static FString NormalizeEndpointPath(const FString& InPath);

	FVFXForgeToolRegistry& ToolRegistry;
	TSharedPtr<IHttpRouter> Router;
	FHttpRouteHandle RouteHandle;
	FHttpRouteHandle HealthRouteHandle;
	TQueue<FPendingRequest, EQueueMode::Mpsc> PendingRequests;
	mutable FCriticalSection PendingRequestsMutex;
	TAtomic<int32> PendingQueueDepth = 0;
	TAtomic<bool> bGameThreadExecutingTool = false;
	TAtomic<bool> bRequestProcessingScheduled = false;
	TAtomic<bool> bRunning = false;
	TAtomic<int32> BoundPort = 0;
	FString CachedProjectName;
	FString CachedProjectDir;
	FString CachedEngineVersion;
	FString CachedEndpointPath = TEXT("/mcp");
	int32 CachedProcessId = 0;
	// Each MCP client owns its handshake; initializing another client must not revoke it.
	TMap<FString, bool> ClientSessions;
	FGuid RequestGeneration = FGuid::NewGuid();
#if WITH_DEV_AUTOMATION_TESTS
	friend class FForgePersistentIdWriterProbe;
	friend class FVFXForgeMcpSessionIsolationTest;
    friend class FForgeQuickCaptureApiTest;
	friend class FVFXForgeNiagaraInputBatchTest;
	friend class FVFXForgeBudgetApiTest;
	friend class FVFXForgeNiagaraStackAuditTest;
	friend class FVFXForgeMcpNiagaraWorkflowTest;
#endif
};
