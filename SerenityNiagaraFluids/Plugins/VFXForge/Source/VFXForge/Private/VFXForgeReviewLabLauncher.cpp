#include "VFXForgeReviewLabLauncher.h"
#include "VFXForgeMcpSettings.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformMisc.h"
#include "HTTPModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace VFXForgeReviewLab
{
#if WITH_DEV_AUTOMATION_TESTS
static FTestResult TestResult;
FTestResult GetTestResult() { return TestResult; }
#endif
bool ResolveWorkspace(int32 Port, const FString& Directory, FString& OutDirectory, FString& Error)
{
	if (Port < 1024 || Port > 65535 || Port == 4319)
	{
		Error = TEXT("Review Lab port must be 1024..65535. Port 4319 is reserved; its reference workspace will not be selected.");
		return false;
	}
	if (Directory.Contains(TEXT("\"")) || Directory.Contains(TEXT("\n")) || Directory.Contains(TEXT("\r")))
	{
		Error = TEXT("Review Lab data directory contains unsupported quote or newline characters.");
		return false;
	}
	const FString Value = Directory.IsEmpty() ? TEXT("Saved/ReviewLab") : Directory;
	OutDirectory = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Value) ? FPaths::Combine(FPaths::ProjectDir(), Value) : Value);
	FPaths::NormalizeDirectoryName(OutDirectory);
	if (!FPaths::CollapseRelativeDirectories(OutDirectory))
	{
		Error = TEXT("Review Lab data directory could not be resolved.");
		return false;
	}
	return true;
}

bool ValidateConfig(const FString& Json, const FString& ExpectedDirectory, FString& Error)
{
	TSharedPtr<FJsonObject> Config;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Config) || !Config.IsValid())
	{
		Error = TEXT("The selected port did not return a Review Lab JSON configuration.");
		return false;
	}
	FString Actual, Token;
	if (!Config->TryGetStringField(TEXT("dataRoot"), Actual) || !Config->TryGetStringField(TEXT("token"), Token) || Token.IsEmpty())
	{
		Error = TEXT("The selected port did not identify a Review Lab workspace.");
		return false;
	}
	Actual = FPaths::ConvertRelativePathToFull(Actual);
	FPaths::NormalizeDirectoryName(Actual);
	FPaths::CollapseRelativeDirectories(Actual);
	if (!Actual.Equals(ExpectedDirectory, ESearchCase::IgnoreCase))
	{
		Error = FString::Printf(TEXT("Review Lab workspace mismatch. Expected: %s. Server uses: %s. No files changed."), *ExpectedDirectory, *Actual);
		return false;
	}
	return true;
}

namespace
{
class FLaunch : public TSharedFromThis<FLaunch>
{
public:
	FString Url, Directory, ErrorPath;
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request;
	FTSTicker::FDelegateHandle Retry;
	FProcHandle Process;
	int32 Attempts = 0;
	int32 Port = 4318;
	bool bStarted = false;
	bool bFinished = false;
	bool bCancelled = false;

	void CloseHandles()
	{
		if (Retry.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Retry);
		Retry.Reset();
		if (Request.IsValid()) { Request->OnProcessRequestComplete().Unbind(); Request->CancelRequest(); Request.Reset(); }
		// The shared server must outlive the Editor. Closing a handle is not termination.
		if (Process.IsValid()) FPlatformProcess::CloseProc(Process);
	}
	void Finish(const FString& Error)
	{
		if (bFinished || bCancelled) return;
		bFinished = true;
#if WITH_DEV_AUTOMATION_TESTS
		TestResult.Finished = true;
		TestResult.StartedServer = bStarted;
		TestResult.Error = Error;
#endif
		CloseHandles();
		FNotificationInfo Info(FText::FromString(Error.IsEmpty() ? TEXT("Review Lab is ready.") : Error));
		Info.ExpireDuration = Error.IsEmpty() ? 4.0f : 12.0f;
		auto Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification.IsValid()) Notification->SetCompletionState(Error.IsEmpty() ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		if (Error.IsEmpty())
		{
			FString LaunchError;
			FPlatformProcess::LaunchURL(*Url, nullptr, &LaunchError);
#if WITH_DEV_AUTOMATION_TESTS
			TestResult.OpenedBrowser = LaunchError.IsEmpty();
#endif
			if (!LaunchError.IsEmpty())
			{
				FNotificationInfo BrowserInfo(FText::FromString(TEXT("Review Lab is ready, but the browser could not open: ") + LaunchError));
				BrowserInfo.ExpireDuration = 12.0f;
				FSlateNotificationManager::Get().AddNotification(BrowserInfo);
			}
		}
	}
	void StartServer()
	{
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("VFXForge"));
		const FString Script = Plugin.IsValid() ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Tools/ReviewLab/Start-ReviewLab.ps1")) : FString();
		if (!FPaths::FileExists(Script)) { Finish(TEXT("Review Lab startup script is missing: ") + Script); return; }
		const FString Shell = FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot")) / TEXT("System32/WindowsPowerShell/v1.0/powershell.exe");
		ErrorPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ReviewLabLauncher") / (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".log")));
		const FString Arguments = FString::Printf(TEXT("-NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \"%s\" -Port %d -DataDirectory \"%s\" -ErrorPath \"%s\""),
			*Script, Port, *Directory, *ErrorPath);
		const FString WorkingDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		Process = FPlatformProcess::CreateProc(*Shell, *Arguments, true, true, true, nullptr, 0, *WorkingDirectory, nullptr);
		if (!Process.IsValid()) { Finish(TEXT("Review Lab could not start PowerShell. Check the installed application and script path.")); return; }
		bStarted = true;
		ScheduleProbe();
	}
	void ScheduleProbe()
	{
		if (bCancelled || bFinished) return;
		if (++Attempts > 8) { Finish(TEXT("Review Lab did not become ready within the bounded startup window. Check Node.js and the selected port.")); return; }
		int32 Exit = 0;
		if (Process.IsValid() && FPlatformProcess::GetProcReturnCode(Process, &Exit))
		{
			FString Detail;
			FFileHelper::LoadFileToString(Detail, *ErrorPath);
			Finish(FString::Printf(TEXT("Review Lab startup exited (%d): %s"), Exit, Detail.IsEmpty() ? TEXT("No startup log available; check Node.js (22+) and port availability.") : *Detail.Left(1200)));
			return;
		}
		TWeakPtr<FLaunch> Weak = AsShared();
		Retry = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak](float)
		{
			if (auto Self = Weak.Pin()) { Self->Retry.Reset(); Self->Probe(); }
			return false;
		}), 0.5f);
	}
	void Probe()
	{
		if (bCancelled || bFinished) return;
		Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(Url + TEXT("/api/config"));
		Request->SetVerb(TEXT("GET"));
		Request->SetTimeout(2.0f);
		TWeakPtr<FLaunch> Weak = AsShared();
		Request->OnProcessRequestComplete().BindLambda([Weak](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			auto Self = Weak.Pin();
			if (!Self.IsValid() || Self->bCancelled || Self->bFinished) return;
			Self->Request.Reset();
			if (bConnected && Response.IsValid())
			{
				FString Error;
				if (Response->GetResponseCode() != 200) Error = FString::Printf(TEXT("Review Lab probe returned HTTP %d; the existing service was not replaced."), Response->GetResponseCode());
				else ValidateConfig(Response->GetContentAsString(), Self->Directory, Error);
				Self->Finish(Error);
			}
			else if (!Self->bStarted) Self->StartServer();
			else Self->ScheduleProbe();
		});
		if (!Request->ProcessRequest())
		{
			Request.Reset();
			if (!bStarted) StartServer(); else ScheduleProbe();
		}
	}
};
TSharedPtr<FLaunch> Active;
}

void Open()
{
	if (Active.IsValid() && !Active->bFinished) return;
#if WITH_DEV_AUTOMATION_TESTS
	TestResult = FTestResult();
#endif
	const auto Settings = GetDefault<UVFXForgeMcpSettings>();
	FString Directory, Error;
	if (!ResolveWorkspace(Settings->ReviewLabPort, Settings->ReviewLabDataDirectory, Directory, Error))
	{
		FNotificationInfo Info(FText::FromString(Error)); Info.ExpireDuration = 12.0f;
		FSlateNotificationManager::Get().AddNotification(Info);
		return;
	}
	Active = MakeShared<FLaunch>();
	Active->Url = FString::Printf(TEXT("http://127.0.0.1:%d"), Settings->ReviewLabPort);
	Active->Directory = Directory;
	Active->Port = Settings->ReviewLabPort;
	Active->Probe();
}
void Shutdown()
{
	if (Active.IsValid()) { Active->bCancelled = true; Active->CloseHandles(); Active.Reset(); }
}
}

