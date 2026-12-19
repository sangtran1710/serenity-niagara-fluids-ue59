#pragma once

#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace VFXForgeTestProjectGuard
{
inline bool Matches(FString Actual, FString Expected)
{
	if (Expected.IsEmpty() || FPaths::IsRelative(Expected)) return false;
	Actual = FPaths::ConvertRelativePathToFull(Actual);
	Expected = FPaths::ConvertRelativePathToFull(Expected);
	FPaths::NormalizeDirectoryName(Actual);
	FPaths::NormalizeDirectoryName(Expected);
	return Actual.Equals(Expected, ESearchCase::IgnoreCase);
}

inline bool RequireApprovedSandbox(FAutomationTestBase& Test)
{
	FString Expected;
	if (!FParse::Param(FCommandLine::Get(), TEXT("ForgeAllowTestAssets"))
		|| !FParse::Value(FCommandLine::Get(), TEXT("ForgeTestProject="), Expected)
		|| !Matches(FPaths::ProjectDir(), Expected))
	{
		Test.AddError(TEXT("Asset-writing fixtures require -ForgeAllowTestAssets and -ForgeTestProject=<absolute approved sandbox root> matching the running project. No write attempted."));
		return false;
	}
	return true;
}
}
