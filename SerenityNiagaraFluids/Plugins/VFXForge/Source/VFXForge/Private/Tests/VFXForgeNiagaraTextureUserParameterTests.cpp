#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ObjectTools.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeNiagaraTextureUserParameterOperations.h"

namespace VFXForgeTextureUserParameterTest
{
FString MakeScratchFolder()
{
	return FString::Printf(TEXT("/Game/VFXForge/Tests/TextureUserParamScratch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
}

FString ObjectPathFor(const FString& Folder, const FString& Name)
{
	return FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name);
}

UNiagaraSystem* CreateScratchSystem(const FString& Folder, const FString& Name)
{
	UPackage* Package = CreatePackage(*(Folder / Name));
	UNiagaraSystem* System = Package
		? NewObject<UNiagaraSystem>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional)
		: nullptr;
	if (System)
	{
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	}
	return System;
}

struct FScratchSystemScope
{
	UNiagaraSystem* System = nullptr;

	~FScratchSystemScope()
	{
		if (IsValid(System))
		{
			TArray<UObject*> Objects;
			Objects.Add(System);
			ObjectTools::ForceDeleteObjects(Objects, /*ShowConfirmation=*/false);
		}
	}
};

TSharedRef<FJsonObject> MakeInput(const FString& SystemPath, const FString& ParameterName, const UTexture* Texture = nullptr)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("system_path"), SystemPath);
	Input->SetStringField(TEXT("parameter_name"), ParameterName);
	Input->SetBoolField(TEXT("save_asset"), false);
	if (Texture)
	{
		Input->SetStringField(TEXT("default_texture_path"), Texture->GetPathName());
	}
	return Input;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

bool HasUserParameter(UNiagaraSystem& System, const FString& Name)
{
	FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*Name));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);
	TArray<FNiagaraVariable> Parameters;
	System.GetExposedParameters().GetUserParameters(Parameters);
	for (FNiagaraVariable Candidate : Parameters)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == Wanted.GetName())
		{
			return true;
		}
	}
	return false;
}
} // namespace VFXForgeTextureUserParameterTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraTextureUserParameterTest,
	"VFXForge.Niagara.TextureUserParameter.Add",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraTextureUserParameterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeTextureUserParameterTest;

	const FString Folder = MakeScratchFolder();
	UNiagaraSystem* System = CreateScratchSystem(Folder, TEXT("NS_TextureUserParameter"));
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FScratchSystemScope Scope { System };
	const FString SystemPath = ObjectPathFor(Folder, TEXT("NS_TextureUserParameter"));
	UTexture2D* WhiteTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	if (!WhiteTexture)
	{
		AddError(TEXT("Could not load the engine test texture."));
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Adding a Texture-DI user parameter succeeds"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
		MakeInput(SystemPath, TEXT("GroundMask"), WhiteTexture), Result));
	bool Created = false;
	if (Result.IsValid())
	{
		Result->TryGetBoolField(TEXT("created"), Created);
	}
	TestTrue(TEXT("The first call reports creation"), Created);
	TestTrue(TEXT("The newly exposed parameter exists"), HasUserParameter(*System, TEXT("GroundMask")));

	FNiagaraVariable TextureVariable{FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()), FName(TEXT("GroundMask"))};
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(TextureVariable);
	UNiagaraDataInterfaceTexture* DataInterface = Cast<UNiagaraDataInterfaceTexture>(System->GetExposedParameters().GetDataInterface(TextureVariable));
	TestNotNull(TEXT("The stored data interface has the Texture-DI class"), DataInterface);
	if (DataInterface)
	{
		TestEqual(TEXT("The stored texture equals the requested default"), DataInterface->Texture.Get(), static_cast<UTexture*>(WhiteTexture));
	}

	Result.Reset();
	TestTrue(TEXT("Repeating the same Texture-DI request is idempotent"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
		MakeInput(SystemPath, TEXT("User.GroundMask"), WhiteTexture), Result));
	bool Idempotent = false;
	if (Result.IsValid())
	{
		Result->TryGetBoolField(TEXT("idempotent"), Idempotent);
	}
	TestTrue(TEXT("The repeat reports idempotency"), Idempotent);

	TArray<FNiagaraVariable> ParametersAfterRepeat;
	System->GetExposedParameters().GetUserParameters(ParametersAfterRepeat);
	TestEqual(TEXT("The repeat does not duplicate the exposed parameter"), ParametersAfterRepeat.Num(), 1);

	// Reject unsafe names before mutation and prove the package and parameter list stay untouched.
	System->GetOutermost()->SetDirtyFlag(false);
	Result.Reset();
	TestFalse(TEXT("An unsafe name is rejected"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
		MakeInput(SystemPath, TEXT("bad.name"), WhiteTexture), Result));
	TestEqual(TEXT("Unsafe names return INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	TestFalse(TEXT("Rejected input creates no parameter"), HasUserParameter(*System, TEXT("bad.name")));
	TestFalse(TEXT("Rejected input leaves the package clean"), System->GetOutermost()->IsDirty());

	// A real non-texture parameter with the same friendly name must be preserved exactly.
	FNiagaraVariable FloatVariable(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("ConflictingName")));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(FloatVariable);
	FloatVariable.SetValue(1.0f);
	System->GetExposedParameters().FNiagaraParameterStore::AddParameter(FloatVariable);
	System->GetExposedParameters().RecreateRedirections();
	System->GetOutermost()->SetDirtyFlag(false);
	Result.Reset();
	TestFalse(TEXT("A non-texture conflict is rejected"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
		MakeInput(SystemPath, TEXT("ConflictingName"), WhiteTexture), Result));
	TestEqual(TEXT("Conflicts return PARAMETER_TYPE_MISMATCH"), ErrorCode(Result), FString(TEXT("PARAMETER_TYPE_MISMATCH")));
	TestTrue(TEXT("The original non-texture parameter remains"), HasUserParameter(*System, TEXT("ConflictingName")));
	TestFalse(TEXT("Conflict rejection leaves the package clean"), System->GetOutermost()->IsDirty());

	// The earliest rollback/preflight path: a missing default texture must change neither DI nor dirty state.
	System->GetOutermost()->SetDirtyFlag(false);
	TSharedRef<FJsonObject> MissingTextureInput = MakeInput(SystemPath, TEXT("MissingTexture"));
	MissingTextureInput->SetStringField(TEXT("default_texture_path"), TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"));
	Result.Reset();
	TestFalse(TEXT("A missing default texture is rejected"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(MissingTextureInput, Result));
	TestEqual(TEXT("Missing textures return TEXTURE_NOT_FOUND"), ErrorCode(Result), FString(TEXT("TEXTURE_NOT_FOUND")));
	TestFalse(TEXT("The failed request leaves no new parameter"), HasUserParameter(*System, TEXT("MissingTexture")));
	TestFalse(TEXT("The failed request leaves the package clean"), System->GetOutermost()->IsDirty());

	// Target policy is enforced before a system can be loaded or touched.
	Result.Reset();
	TestFalse(TEXT("A non-/Game target is rejected"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(
		MakeInput(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"), TEXT("Nope"), WhiteTexture), Result));
	TestEqual(TEXT("Non-project targets return TARGET_NOT_PROJECT_ASSET"), ErrorCode(Result), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));

	TSharedRef<FJsonObject> MissingSystemPath = MakeShared<FJsonObject>();
	MissingSystemPath->SetStringField(TEXT("parameter_name"), TEXT("MissingPath"));
	Result.Reset();
	TestFalse(TEXT("A missing system_path is rejected"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(MissingSystemPath, Result));
	TestEqual(TEXT("Missing system_path returns INVALID_ARGUMENT"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraTextureUserParameterPathContractTest,
	"VFXForge.Niagara.TextureUserParameter.PathContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraTextureUserParameterPathContractTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeTextureUserParameterTest;

	const FString Folder = MakeScratchFolder();
	UNiagaraSystem* System = CreateScratchSystem(Folder, TEXT("NS_TexturePathContract"));
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FScratchSystemScope Scope { System };
	const FString SystemPath = ObjectPathFor(Folder, TEXT("NS_TexturePathContract"));
	UTexture2D* WhiteTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	if (!WhiteTexture)
	{
		AddError(TEXT("Could not load the engine test texture."));
		return false;
	}

	auto AddWithPaths = [&](const FString& ParameterName, bool bAssetPath, bool bSystemPath, const FString& SystemPathValue) -> TSharedPtr<FJsonObject>
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		if (bAssetPath)
		{
			Input->SetStringField(TEXT("asset_path"), SystemPath);
		}
		if (bSystemPath)
		{
			Input->SetStringField(TEXT("system_path"), SystemPathValue);
		}
		Input->SetStringField(TEXT("parameter_name"), ParameterName);
		Input->SetBoolField(TEXT("save_asset"), false);
		Input->SetStringField(TEXT("default_texture_path"), WhiteTexture->GetPathName());
		TSharedPtr<FJsonObject> Result;
		const bool bSucceeded = FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(Input, Result);
		TestEqual(
			*FString::Printf(TEXT("%s success matches the operation result"), *ParameterName),
			bSucceeded,
			Result.IsValid() && Result->GetBoolField(TEXT("success")));
		return Result;
	};

	auto ExpectStored = [&](const FString& ParameterName, const TSharedPtr<FJsonObject>& Result)
	{
		TestTrue(*FString::Printf(TEXT("%s add succeeded"), *ParameterName), Result.IsValid() && Result->GetBoolField(TEXT("success")));
		if (!Result.IsValid())
		{
			return;
		}
		bool bCreated = false;
		bool bSaved = true;
		Result->TryGetBoolField(TEXT("created"), bCreated);
		Result->TryGetBoolField(TEXT("saved"), bSaved);
		TestTrue(*FString::Printf(TEXT("%s reports created"), *ParameterName), bCreated);
		TestFalse(*FString::Printf(TEXT("%s receipt is unsaved"), *ParameterName), bSaved);
		TestEqual(*FString::Printf(TEXT("%s output system_path"), *ParameterName), Result->GetStringField(TEXT("system_path")), System->GetPathName());
		TestEqual(*FString::Printf(TEXT("%s parameter type"), *ParameterName), Result->GetStringField(TEXT("parameter_type")), FString(TEXT("NiagaraDataInterfaceTexture")));
		TestEqual(
			*FString::Printf(TEXT("%s data interface class"), *ParameterName),
			Result->GetStringField(TEXT("data_interface_class")),
			UNiagaraDataInterfaceTexture::StaticClass()->GetPathName());
		TestEqual(*FString::Printf(TEXT("%s texture path"), *ParameterName), Result->GetStringField(TEXT("default_texture_path")), WhiteTexture->GetPathName());

		FNiagaraVariable TextureVariable{FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()), FName(*ParameterName)};
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(TextureVariable);
		UNiagaraDataInterfaceTexture* DataInterface = Cast<UNiagaraDataInterfaceTexture>(System->GetExposedParameters().GetDataInterface(TextureVariable));
		TestNotNull(*FString::Printf(TEXT("%s stored class"), *ParameterName), DataInterface);
		if (DataInterface)
		{
			TestEqual(*FString::Printf(TEXT("%s stored texture"), *ParameterName), DataInterface->Texture.Get(), static_cast<UTexture*>(WhiteTexture));
		}
	};

	// asset_path only is the object Niagara ExecuteTool produces. This calls the operation, not HTTP.
	ExpectStored(TEXT("PathAssetOnly"), AddWithPaths(TEXT("PathAssetOnly"), true, false, FString()));
	ExpectStored(TEXT("PathLegacyOnly"), AddWithPaths(TEXT("PathLegacyOnly"), false, true, SystemPath));
	ExpectStored(TEXT("PathDual"), AddWithPaths(TEXT("PathDual"), true, true, SystemPath));

	TArray<FNiagaraVariable> ParametersBeforeRefusal;
	System->GetExposedParameters().GetUserParameters(ParametersBeforeRefusal);
	const int32 ParameterCount = ParametersBeforeRefusal.Num();
	UTexture* StoredAssetTexture = nullptr;
	{
		FNiagaraVariable TextureVariable{FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()), FName(TEXT("PathAssetOnly"))};
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(TextureVariable);
		if (UNiagaraDataInterfaceTexture* DataInterface = Cast<UNiagaraDataInterfaceTexture>(System->GetExposedParameters().GetDataInterface(TextureVariable)))
		{
			StoredAssetTexture = DataInterface->Texture;
		}
	}
	System->GetOutermost()->SetDirtyFlag(false);
	TSharedPtr<FJsonObject> Refused = AddWithPaths(TEXT("PathMismatch"), true, true, SystemPath + TEXT("_Other"));
	TestFalse(TEXT("Mismatched paths are refused"), Refused.IsValid() && Refused->GetBoolField(TEXT("success")));
	TestEqual(TEXT("Mismatched paths return INVALID_ARGUMENT"), ErrorCode(Refused), FString(TEXT("INVALID_ARGUMENT")));
	TestFalse(TEXT("Mismatched paths add no parameter"), HasUserParameter(*System, TEXT("PathMismatch")));
	TArray<FNiagaraVariable> ParametersAfterRefusal;
	System->GetExposedParameters().GetUserParameters(ParametersAfterRefusal);
	TestEqual(TEXT("Mismatched paths leave the parameter count unchanged"), ParametersAfterRefusal.Num(), ParameterCount);
	TestFalse(TEXT("Mismatched paths leave the package clean"), System->GetOutermost()->IsDirty());
	{
		FNiagaraVariable TextureVariable{FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()), FName(TEXT("PathAssetOnly"))};
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(TextureVariable);
		UNiagaraDataInterfaceTexture* DataInterface = Cast<UNiagaraDataInterfaceTexture>(System->GetExposedParameters().GetDataInterface(TextureVariable));
		TestNotNull(TEXT("The earlier texture parameter remains"), DataInterface);
		if (DataInterface)
		{
			TestEqual(TEXT("Mismatched paths do not replace the stored texture"), DataInterface->Texture.Get(), StoredAssetTexture);
		}
	}

	System->GetOutermost()->SetDirtyFlag(false);
	TSharedRef<FJsonObject> Missing = MakeShared<FJsonObject>();
	Missing->SetStringField(TEXT("parameter_name"), TEXT("PathMissing"));
	Missing->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> MissingResult;
	TestFalse(TEXT("Missing both paths is refused"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(Missing, MissingResult));
	TestEqual(TEXT("Missing paths return INVALID_ARGUMENT"), ErrorCode(MissingResult), FString(TEXT("INVALID_ARGUMENT")));
	TestFalse(TEXT("Missing paths add no parameter"), HasUserParameter(*System, TEXT("PathMissing")));
	TestFalse(TEXT("Missing paths leave the package clean"), System->GetOutermost()->IsDirty());

	System->GetOutermost()->SetDirtyFlag(false);
	TSharedRef<FJsonObject> EmptyPath = MakeShared<FJsonObject>();
	EmptyPath->SetStringField(TEXT("asset_path"), TEXT(""));
	EmptyPath->SetStringField(TEXT("system_path"), SystemPath);
	EmptyPath->SetStringField(TEXT("parameter_name"), TEXT("PathEmpty"));
	EmptyPath->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmptyResult;
	TestFalse(TEXT("An empty path field is refused"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(EmptyPath, EmptyResult));
	TestEqual(TEXT("An empty path returns INVALID_ARGUMENT"), ErrorCode(EmptyResult), FString(TEXT("INVALID_ARGUMENT")));
	TestFalse(TEXT("An empty path adds no parameter"), HasUserParameter(*System, TEXT("PathEmpty")));
	TestFalse(TEXT("An empty path leaves the package clean"), System->GetOutermost()->IsDirty());

	System->GetOutermost()->SetDirtyFlag(false);
	TSharedRef<FJsonObject> Malformed = MakeShared<FJsonObject>();
	Malformed->SetNumberField(TEXT("asset_path"), 1.0);
	Malformed->SetStringField(TEXT("parameter_name"), TEXT("PathMalformed"));
	Malformed->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> MalformedResult;
	TestFalse(TEXT("A non-string path is refused"), FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(Malformed, MalformedResult));
	TestEqual(TEXT("A non-string path returns INVALID_ARGUMENT"), ErrorCode(MalformedResult), FString(TEXT("INVALID_ARGUMENT")));
	TestFalse(TEXT("A non-string path adds no parameter"), HasUserParameter(*System, TEXT("PathMalformed")));
	TestFalse(TEXT("A non-string path leaves the package clean"), System->GetOutermost()->IsDirty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
