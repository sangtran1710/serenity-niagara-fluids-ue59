#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelFunctionLibrary.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraModule.h"
#include "NiagaraTypes.h"
#include "NiagaraWorldManager.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraAssetTools.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraDataChannelGamePayloadTest,
	"VFXForge.Niagara.DataChannelGamePayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DEFINE_LOG_CATEGORY_STATIC(LogVFXForgeDataChannelPayload, Log, All)

namespace
{
constexpr double PayloadTolerance = 1.0e-9;
constexpr float FixedTickDt = 1.0f / 60.0f;
const FVector Point0(10.0, 20.0, 30.0);
const FVector Point1(-2.0, 0.0, 8.0);

struct FPayloadRow
{
	double Width = 0.0;
	FVector Point = FVector::ZeroVector;
	bool bWidthValid = false;
	bool bPointValid = false;
};

struct FPayloadSnapshot
{
	bool bAcquired = false;
	int32 Count = -1;
	FPayloadRow Rows[2];
};

bool Near(double Actual, double Expected)
{
	return FMath::IsFinite(Actual) && FMath::Abs(Actual - Expected) <= PayloadTolerance;
}

bool NearPoint(const FVector& Actual, const FVector& Expected)
{
	return Near(Actual.X, Expected.X) && Near(Actual.Y, Expected.Y) && Near(Actual.Z, Expected.Z);
}

FString FormatSnapshot(const TCHAR* Label, const FPayloadSnapshot& Snapshot)
{
	return FString::Printf(
		TEXT("%s acquired=%s count=%d row0 valid=%s/%s width=%.17g point=(%.17g,%.17g,%.17g) row1 valid=%s/%s width=%.17g point=(%.17g,%.17g,%.17g)"),
		Label,
		Snapshot.bAcquired ? TEXT("true") : TEXT("false"),
		Snapshot.Count,
		Snapshot.Rows[0].bWidthValid ? TEXT("true") : TEXT("false"),
		Snapshot.Rows[0].bPointValid ? TEXT("true") : TEXT("false"),
		Snapshot.Rows[0].Width,
		Snapshot.Rows[0].Point.X,
		Snapshot.Rows[0].Point.Y,
		Snapshot.Rows[0].Point.Z,
		Snapshot.Rows[1].bWidthValid ? TEXT("true") : TEXT("false"),
		Snapshot.Rows[1].bPointValid ? TEXT("true") : TEXT("false"),
		Snapshot.Rows[1].Width,
		Snapshot.Rows[1].Point.X,
		Snapshot.Rows[1].Point.Y,
		Snapshot.Rows[1].Point.Z);
}
}

bool FVFXForgeNiagaraDataChannelGamePayloadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!INiagaraModule::DataChannelsEnabled())
	{
		AddError(TEXT("Prerequisite failed: INiagaraModule::DataChannelsEnabled is false."));
		return false;
	}
	if (!GDynamicRHI || FString(GDynamicRHI->GetName()) != TEXT("D3D12"))
	{
		AddError(TEXT("Prerequisite failed: this payload tick requires the D3D12 RHI. NullRHI is not a substitute."));
		return false;
	}

	struct FOwnedPayload
	{
		TUniquePtr<FPreviewScene> Scene;
		UNiagaraDataChannelAsset* Asset = nullptr;

		~FOwnedPayload()
		{
			Scene.Reset();
			if (!Asset)
			{
				return;
			}
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->GetOutermost()->SetDirtyFlag(false);
			Asset->MarkAsGarbage();
			Asset = nullptr;
		}
	};

	FOwnedPayload Owned;
	Owned.Scene = MakeUnique<FPreviewScene>();
	UWorld* World = Owned.Scene->GetWorld();
	if (!TestNotNull(TEXT("Preview world"), World) || !TestNotNull(TEXT("Niagara world manager"), FNiagaraWorldManager::Get(World)))
	{
		AddError(TEXT("Owned preview world has no Niagara world manager. No payload was written."));
		return false;
	}

	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	VFXForgeNiagaraAssetTools::Register(Registry);
	const FString PackagePath = TEXT("/Game/VFXForge/Tests/DataChannelPayload_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString ExpectedObjectPath = PackagePath + TEXT(".") + FPackageName::GetLongPackageAssetName(PackagePath);
	auto Width = MakeShared<FJsonObject>();
	Width->SetStringField(TEXT("name"), TEXT("Width"));
	Width->SetStringField(TEXT("type"), TEXT("float"));
	auto Point = MakeShared<FJsonObject>();
	Point->SetStringField(TEXT("name"), TEXT("Point"));
	Point->SetStringField(TEXT("type"), TEXT("position"));
	auto Config = MakeShared<FJsonObject>();
	Config->SetStringField(TEXT("implementation"), TEXT("Global"));
	Config->SetArrayField(TEXT("variables"), { MakeShared<FJsonValueObject>(Width), MakeShared<FJsonValueObject>(Point) });
	auto Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("kind"), TEXT("data_channel"));
	Input->SetStringField(TEXT("asset_path"), PackagePath);
	Input->SetBoolField(TEXT("save_asset"), false);
	Input->SetObjectField(TEXT("channel_config"), Config);
	TSharedPtr<FJsonObject> Created;
	if (!TestTrue(TEXT("Create game payload channel"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), Input, Created)))
	{
		FString Message;
		if (Created.IsValid() && Created->TryGetStringField(TEXT("error_message"), Message))
		{
			AddError(Message);
		}
		return false;
	}
	Owned.Asset = FindObject<UNiagaraDataChannelAsset>(nullptr, *ExpectedObjectPath);
	FString AssetPath;
	if (!TestTrue(
		TEXT("Create receipt path"),
		Created.IsValid() && Created->TryGetStringField(TEXT("asset_path"), AssetPath) && AssetPath == ExpectedObjectPath))
	{
		return false;
	}
	UNiagaraDataChannel* Channel = Owned.Asset ? Owned.Asset->Get() : nullptr;
	if (!TestNotNull(TEXT("Channel asset"), Owned.Asset) || !TestNotNull(TEXT("Owned Global channel"), Channel))
	{
		return false;
	}
	const TConstArrayView<FNiagaraDataChannelVariable> Variables = Channel->GetVariables();
	const bool bClass = TestTrue(TEXT("Implementation class"), Channel->GetClass() == UNiagaraDataChannel_Global::StaticClass());
	const bool bOuter = TestTrue(TEXT("Channel outer is the new asset"), Channel->GetOuter() == Owned.Asset);
	const bool bLayout = TestTrue(TEXT("Layout is valid"), Channel->IsValid());
	const bool bKeepPrevious = TestTrue(TEXT("Previous frame is kept by default"), Channel->KeepPreviousFrameData());
	const bool bCount = TestEqual(TEXT("Two variables"), Variables.Num(), 2);
	bool bWidthName = false;
	bool bWidthType = false;
	bool bPointName = false;
	bool bPointType = false;
	if (Variables.Num() == 2)
	{
		bWidthName = TestEqual(TEXT("Width name"), Variables[0].GetName(), FName(TEXT("Width")));
		bWidthType = TestTrue(TEXT("Width stored type"), Variables[0].GetType() == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()));
		bPointName = TestEqual(TEXT("Point name"), Variables[1].GetName(), FName(TEXT("Point")));
		bPointType = TestTrue(TEXT("Point stored type"), Variables[1].GetType() == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetPositionDef()));
	}
	if (!bClass || !bOuter || !bLayout || !bKeepPrevious || !bCount || !bWidthName || !bWidthType || !bPointName || !bPointType)
	{
		return false;
	}
	bool bSaved = true;
	if (!TestTrue(TEXT("Create receipt reports saved"), Created->TryGetBoolField(TEXT("saved"), bSaved)) || !TestFalse(TEXT("Create did not save"), bSaved))
	{
		return false;
	}
	if (!TestFalse(
		TEXT("No payload file was written"),
		IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(
			PackagePath,
			FPackageName::GetAssetPackageExtension()))))
	{
		return false;
	}

	// GetDataChannelReader returns one object. Finish this snapshot before the next BeginRead.
	auto Snapshot = [&](bool bPreviousFrame, FPayloadSnapshot& Out)
	{
		FNDCAccessContextInst& Context = Channel->GetTransientAccessContext();
		UNiagaraDataChannelReader* Reader = UNiagaraDataChannelLibrary::ReadFromNiagaraDataChannel_WithContext(World, Owned.Asset, Context, bPreviousFrame);
		Out.bAcquired = Reader != nullptr;
		if (!Reader)
		{
			return;
		}
		Out.Count = Reader->Num();
		if (Out.Count > 0)
		{
			Out.Rows[0].Width = Reader->ReadFloat(TEXT("Width"), 0, Out.Rows[0].bWidthValid);
			Out.Rows[0].Point = Reader->ReadPosition(TEXT("Point"), 0, Out.Rows[0].bPointValid);
		}
		if (Out.Count > 1)
		{
			Out.Rows[1].Width = Reader->ReadFloat(TEXT("Width"), 1, Out.Rows[1].bWidthValid);
			Out.Rows[1].Point = Reader->ReadPosition(TEXT("Point"), 1, Out.Rows[1].bPointValid);
		}
	};
	auto Report = [&](const TCHAR* Label, const FPayloadSnapshot& SnapshotValue)
	{
		const FString Line = FormatSnapshot(Label, SnapshotValue);
		AddInfo(Line);
		UE_LOG(LogVFXForgeDataChannelPayload, Display, TEXT("DataChannelGamePayload %s"), *Line);
	};
	auto ExpectEmpty = [&](const TCHAR* Label, const FPayloadSnapshot& SnapshotValue) -> bool
	{
		Report(Label, SnapshotValue);
		return TestTrue(FString(Label) + TEXT(" reader"), SnapshotValue.bAcquired)
			&& TestEqual(FString(Label) + TEXT(" count"), SnapshotValue.Count, 0);
	};
	auto ExpectRows = [&](const TCHAR* Label, const FPayloadSnapshot& SnapshotValue) -> bool
	{
		Report(Label, SnapshotValue);
		if (!TestTrue(FString(Label) + TEXT(" reader"), SnapshotValue.bAcquired)
			|| !TestEqual(FString(Label) + TEXT(" count"), SnapshotValue.Count, 2))
		{
			return false;
		}
		const bool bFlags = TestTrue(FString(Label) + TEXT(" row0 width flag"), SnapshotValue.Rows[0].bWidthValid)
			&& TestTrue(FString(Label) + TEXT(" row0 point flag"), SnapshotValue.Rows[0].bPointValid)
			&& TestTrue(FString(Label) + TEXT(" row1 width flag"), SnapshotValue.Rows[1].bWidthValid)
			&& TestTrue(FString(Label) + TEXT(" row1 point flag"), SnapshotValue.Rows[1].bPointValid);
		const bool bValues = TestTrue(FString(Label) + TEXT(" row0 width"), Near(SnapshotValue.Rows[0].Width, 1.25))
			&& TestTrue(FString(Label) + TEXT(" row0 point"), NearPoint(SnapshotValue.Rows[0].Point, Point0))
			&& TestTrue(FString(Label) + TEXT(" row1 width"), Near(SnapshotValue.Rows[1].Width, 4.5))
			&& TestTrue(FString(Label) + TEXT(" row1 point"), NearPoint(SnapshotValue.Rows[1].Point, Point1));
		return bFlags && bValues;
	};

	FNDCAccessContextInst& WriteContext = Channel->GetTransientAccessContext();
	UNiagaraDataChannelWriter* Writer = UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel_WithContext(
		World, Owned.Asset, WriteContext, 2, true, false, false, TEXT("VFXForge.DataChannelGamePayload"));
	if (!TestNotNull(TEXT("Game-visible writer"), Writer))
	{
		AddError(TEXT("WriteToNiagaraDataChannel_WithContext returned null. The world tick was not used to force publication."));
		return false;
	}
	const int32 WriterCount = Writer->Num();
	AddInfo(FString::Printf(TEXT("Writer pending precondition count=%d"), WriterCount));
	UE_LOG(LogVFXForgeDataChannelPayload, Display, TEXT("DataChannelGamePayload writer pending precondition count=%d"), WriterCount);
	if (!TestEqual(TEXT("Writer allocation precondition"), WriterCount, 2))
	{
		return false;
	}
	Writer->WriteFloat(TEXT("Width"), 0, 1.25);
	Writer->WritePosition(TEXT("Point"), 0, Point0);
	Writer->WriteFloat(TEXT("Width"), 1, 4.5);
	Writer->WritePosition(TEXT("Point"), 1, Point1);

	FPayloadSnapshot PrePublish;
	Snapshot(false, PrePublish);
	if (!ExpectEmpty(TEXT("Pre-publish current"), PrePublish))
	{
		return false;
	}

	World->Tick(LEVELTICK_All, FixedTickDt);
	FPayloadSnapshot PublishedCurrent;
	Snapshot(false, PublishedCurrent);
	if (!ExpectRows(TEXT("After tick 1 current"), PublishedCurrent))
	{
		return false;
	}
	FPayloadSnapshot PublishedPrevious;
	Snapshot(true, PublishedPrevious);
	if (!ExpectEmpty(TEXT("After tick 1 previous"), PublishedPrevious))
	{
		return false;
	}

	World->Tick(LEVELTICK_All, FixedTickDt);
	FPayloadSnapshot NextCurrent;
	Snapshot(false, NextCurrent);
	if (!ExpectEmpty(TEXT("After tick 2 current"), NextCurrent))
	{
		return false;
	}
	FPayloadSnapshot NextPrevious;
	Snapshot(true, NextPrevious);
	if (!ExpectRows(TEXT("After tick 2 previous"), NextPrevious))
	{
		return false;
	}
	return true;
}
#endif
