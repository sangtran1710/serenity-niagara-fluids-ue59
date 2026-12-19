#include "VFXForgeCameraShakeTools.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/CameraShakeBase.h"
#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeCameraShakeTools
{
namespace
{
using FObject = TSharedPtr<FJsonObject>;
const TArray<FString> Scalars = { TEXT("Duration"), TEXT("BlendInTime"), TEXT("BlendOutTime"),
	TEXT("LocationAmplitudeMultiplier"), TEXT("LocationFrequencyMultiplier"), TEXT("RotationAmplitudeMultiplier"), TEXT("RotationFrequencyMultiplier") };
const TArray<FString> Axes = { TEXT("X"), TEXT("Y"), TEXT("Z"), TEXT("Pitch"), TEXT("Yaw"), TEXT("Roll"), TEXT("FOV") };

bool Fail(FObject& Out, const TCHAR* Code, const FString& Message)
{
	Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), false);
	Out->SetStringField(TEXT("error_code"), Code);
	Out->SetStringField(TEXT("error_message"), Message);
	return false;
}

bool Keys(const FObject& Object, const TArray<FString>& Allowed, FString& Error)
{
	if (!Object) { Error = TEXT("Expected object."); return false; }
	for (const auto& Pair : Object->Values)
		if (!Allowed.Contains(FString(*Pair.Key))) { Error = TEXT("Unsupported field: ") + FString(*Pair.Key); return false; }
	return true;
}

FString PatternKind(const UCameraShakePattern* Pattern)
{
	if (!Pattern) return TEXT("none");
	const FString Class = Pattern->GetClass()->GetPathName();
	if (Class == TEXT("/Script/EngineCameras.PerlinNoiseCameraShakePattern")) return TEXT("perlin");
	if (Class == TEXT("/Script/EngineCameras.WaveOscillatorCameraShakePattern")) return TEXT("wave");
	return TEXT("unsupported");
}

UClass* PatternClass(const FString& Kind)
{
	const TCHAR* Path = Kind == TEXT("perlin") ? TEXT("/Script/EngineCameras.PerlinNoiseCameraShakePattern")
		: Kind == TEXT("wave") ? TEXT("/Script/EngineCameras.WaveOscillatorCameraShakePattern") : nullptr;
	return Path ? LoadClass<UCameraShakePattern>(nullptr, Path) : nullptr;
}

FObject ReadFields(UStruct* Struct, void* Data, const TArray<FString>& Names)
{
	FObject Out = MakeShared<FJsonObject>();
	for (const FString& Name : Names)
	{
		FProperty* Property = Struct->FindPropertyByName(*Name);
		if (!Property) continue;
		if (FFloatProperty* Float = CastField<FFloatProperty>(Property))
			Out->SetNumberField(Name, Float->GetPropertyValue_InContainer(Data));
		else if (FEnumProperty* Enum = CastField<FEnumProperty>(Property))
		{
			const int64 Value = Enum->GetUnderlyingProperty()->GetSignedIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Data));
			Out->SetStringField(Name, Enum->GetEnum()->GetNameStringByValue(Value));
		}
	}
	return Out;
}

bool WriteFields(UStruct* Struct, void* Data, const FObject& Values, const TArray<FString>& Names, FString& Error)
{
	if (!Keys(Values, Names, Error)) return false;
	for (const auto& Pair : Values->Values)
	{
		FProperty* Property = Struct->FindPropertyByName(*Pair.Key);
		if (!Property) { Error = TEXT("Property unavailable: ") + FString(*Pair.Key); return false; }
		if (FFloatProperty* Float = CastField<FFloatProperty>(Property))
		{
			double Value = 0;
			if (Pair.Value->Type != EJson::Number || !Pair.Value->TryGetNumber(Value) || !FMath::IsFinite(Value) || Value < 0 || Value > MAX_flt)
			{ Error = FString(*Pair.Key) + TEXT(" must be a finite nonnegative number."); return false; }
			Float->SetPropertyValue_InContainer(Data, static_cast<float>(Value));
		}
		else if (FEnumProperty* Enum = CastField<FEnumProperty>(Property))
		{
			FString Name;
			if (!Pair.Value->TryGetString(Name) || (Name != TEXT("Random") && Name != TEXT("Zero")))
			{ Error = TEXT("InitialOffsetType must be Random or Zero."); return false; }
			Enum->GetUnderlyingProperty()->SetIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Data), Enum->GetEnum()->GetValueByNameString(Name));
		}
		else { Error = TEXT("Unsupported property type."); return false; }
	}
	return true;
}

FObject Describe(UBlueprint& Blueprint)
{
	UCameraShakeBase* CDO = Blueprint.GeneratedClass ? Cast<UCameraShakeBase>(Blueprint.GeneratedClass->GetDefaultObject()) : nullptr;
	FObject Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), Blueprint.GetPathName());
	Out->SetStringField(TEXT("parent_class"), Blueprint.ParentClass ? Blueprint.ParentClass->GetPathName() : TEXT(""));
	Out->SetBoolField(TEXT("data_only"), FBlueprintEditorUtils::IsDataOnlyBlueprint(&Blueprint));
	Out->SetBoolField(TEXT("package_dirty"), Blueprint.GetOutermost()->IsDirty());
	Out->SetStringField(TEXT("compile_status"), StaticEnum<EBlueprintStatus>()->GetNameStringByValue(Blueprint.Status));
	if (!CDO) { Out->SetBoolField(TEXT("defaults_available"), false); return Out; }
	Out->SetBoolField(TEXT("defaults_available"), true);
	Out->SetBoolField(TEXT("single_instance"), CDO->bSingleInstance);
	UCameraShakePattern* Pattern = CDO->GetRootShakePattern();
	const FString Kind = PatternKind(Pattern);
	Out->SetStringField(TEXT("pattern_type"), Kind);
	Out->SetStringField(TEXT("pattern_class"), Pattern ? Pattern->GetClass()->GetPathName() : TEXT(""));
	Out->SetBoolField(TEXT("supported_for_update"), Blueprint.ParentClass == UCameraShakeBase::StaticClass()
		&& FBlueprintEditorUtils::IsDataOnlyBlueprint(&Blueprint) && (Kind == TEXT("perlin") || Kind == TEXT("wave")));
	if (Kind == TEXT("perlin") || Kind == TEXT("wave"))
	{
		FObject Settings = ReadFields(Pattern->GetClass(), Pattern, Scalars);
		for (const FString& Axis : Axes)
		{
			FStructProperty* Property = FindFProperty<FStructProperty>(Pattern->GetClass(), *Axis);
			Settings->SetObjectField(Axis, ReadFields(Property->Struct, Property->ContainerPtrToValuePtr<void>(Pattern),
				{ TEXT("Amplitude"), TEXT("Frequency"), TEXT("InitialOffsetType") }));
		}
		Out->SetObjectField(TEXT("pattern_settings"), Settings);
	}
	else Out->SetStringField(TEXT("limitation"), TEXT("Custom, composite, sequence and legacy patterns are identity-only; no mutation supported."));
	return Out;
}

bool Compile(UBlueprint& Blueprint, FObject& Out)
{
	FCompilerResultsLog Log;
	FKismetEditorUtilities::CompileBlueprint(&Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Log);
	if (Log.NumErrors == 0 && Blueprint.Status != BS_Error) return true;
	return Fail(Out, TEXT("COMPILE_FAILED"), FString::Printf(TEXT("Blueprint compilation reported %d error(s). Check compiler log."), Log.NumErrors));
}

void Discard(UBlueprint& Blueprint)
{
	FAssetRegistryModule::AssetDeleted(&Blueprint);
	UPackage* Package = Blueprint.GetOutermost();
	Blueprint.ClearFlags(RF_Public | RF_Standalone);
	Blueprint.Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Blueprint.MarkAsGarbage();
	Package->SetDirtyFlag(false);
}

bool Execute(const FObject& Input, FObject& Out, int32 Mode)
{
	if (!IsInGameThread()) return Fail(Out, TEXT("GAME_THREAD_REQUIRED"), TEXT("Camera Shake tools require the game thread."));
	FString Error, Path;
	TArray<FString> Allowed = { TEXT("asset_path"), TEXT("analysis_id") };
	if (Mode) Allowed.Append({ TEXT("settings"), TEXT("save_asset") });
	if (Mode == 1) Allowed.Add(TEXT("pattern_type"));
	if (!Keys(Input, Allowed, Error) || !Input->TryGetStringField(TEXT("asset_path"), Path))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("asset_path required.") : Error);
	const FString PackageName = FPackageName::ObjectPathToPackageName(Path);
	const FString Name = FPackageName::GetLongPackageAssetName(PackageName);
	const FString ObjectPath = PackageName + TEXT(".") + Name;
	if (!FPackageName::IsValidLongPackageName(PackageName) || (Path.Contains(TEXT(".")) && Path != ObjectPath)
		|| !FName::IsValidXName(Name, FString(INVALID_OBJECTNAME_CHARACTERS)))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Use a canonical asset package/object path."));
	if (Mode && !PackageName.StartsWith(TEXT("/Game/"))) return Fail(Out, TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Writes only /Game/."));
	UBlueprint* Blueprint = Mode == 1 ? nullptr : LoadObject<UBlueprint>(nullptr, *ObjectPath);
	if (Mode != 1 && (!Blueprint || !Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(UCameraShakeBase::StaticClass())))
		return Fail(Out, TEXT("NOT_CAMERA_SHAKE_BLUEPRINT"), TEXT("Expected a CameraShakeBase Blueprint asset."));
	if (!Mode) { Out = Describe(*Blueprint); return true; }
	bool bSave = false;
	const FObject* Settings = nullptr;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSave) || !Input->TryGetObjectField(TEXT("settings"), Settings)
		|| (*Settings)->Values.IsEmpty() || !Keys(*Settings, { TEXT("single_instance"), TEXT("pattern_settings") }, Error))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("Nonempty settings and explicit save_asset required.") : Error);
	FString Kind;
	UCameraShakeBase* CDO = nullptr;
	if (Mode == 1)
	{
		if (FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName))
			return Fail(Out, TEXT("ASSET_ALREADY_EXISTS"), TEXT("Creation never overwrites a package."));
		if (!Input->TryGetStringField(TEXT("pattern_type"), Kind) || (Kind != TEXT("perlin") && Kind != TEXT("wave")))
			return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("pattern_type must be perlin or wave."));
	}
	else
	{
		if (Blueprint->ParentClass != UCameraShakeBase::StaticClass() || !FBlueprintEditorUtils::IsDataOnlyBlueprint(Blueprint)
			|| !Blueprint->GeneratedClass || Blueprint->Status == BS_Error)
			return Fail(Out, TEXT("UNSUPPORTED_BLUEPRINT"), TEXT("Updates require a valid data-only Blueprint directly derived from CameraShakeBase."));
		CDO = Cast<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject());
		Kind = PatternKind(CDO->GetRootShakePattern());
		if (Kind != TEXT("perlin") && Kind != TEXT("wave"))
			return Fail(Out, TEXT("UNSUPPORTED_PATTERN"), TEXT("Only existing exact Perlin and Wave roots can be updated. Pattern replacement is not allowed."));
	}
	UClass* Class = PatternClass(Kind);
	if (!Class) return Fail(Out, TEXT("PATTERN_CLASS_UNAVAILABLE"), TEXT("EngineCameras plugin must be enabled."));
	TStrongObjectPtr<UCameraShakePattern> Draft(CDO ? DuplicateObject<UCameraShakePattern>(CDO->GetRootShakePattern(), GetTransientPackage())
		: NewObject<UCameraShakePattern>(GetTransientPackage(), Class));
	bool bSingle = CDO ? CDO->bSingleInstance : false;
	if ((*Settings)->HasField(TEXT("single_instance")) && !(*Settings)->TryGetBoolField(TEXT("single_instance"), bSingle))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("single_instance must be boolean."));
	if ((*Settings)->HasField(TEXT("pattern_settings")))
	{
		const FObject* PatternSettings = nullptr;
		TArray<FString> Fields = Scalars;
		Fields.Append(Axes);
		if (!(*Settings)->TryGetObjectField(TEXT("pattern_settings"), PatternSettings) || !Keys(*PatternSettings, Fields, Error) || (*PatternSettings)->Values.IsEmpty())
			return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("pattern_settings must be a nonempty object.") : Error);
		for (const auto& Pair : (*PatternSettings)->Values)
		{
			if (Axes.Contains(FString(*Pair.Key)))
			{
				const FObject* AxisSettings = nullptr;
				FStructProperty* Property = FindFProperty<FStructProperty>(Class, *Pair.Key);
				TArray<FString> AxisFields = { TEXT("Amplitude"), TEXT("Frequency") };
				if (Kind == TEXT("wave")) AxisFields.Add(TEXT("InitialOffsetType"));
				if (!Pair.Value->TryGetObject(AxisSettings) || (*AxisSettings)->Values.IsEmpty()
					|| !WriteFields(Property->Struct, Property->ContainerPtrToValuePtr<void>(Draft.Get()), *AxisSettings, AxisFields, Error))
					return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("Axis settings must be a nonempty object.") : Error);
			}
			else
			{
				FObject Single = MakeShared<FJsonObject>(); Single->SetField(Pair.Key, Pair.Value);
				if (!WriteFields(Class, Draft.Get(), Single, Scalars, Error)) return Fail(Out, TEXT("INVALID_ARGUMENT"), Error);
			}
		}
	}
	// Snapshot before touching the existing Blueprint; strong references survive compiler reinstancing.
	const bool bOldSingle = CDO ? CDO->bSingleInstance : false;
	const bool bOldDirty = Blueprint ? Blueprint->GetOutermost()->IsDirty() : false;
	TStrongObjectPtr<UCameraShakePattern> Backup(CDO ? DuplicateObject<UCameraShakePattern>(CDO->GetRootShakePattern(), GetTransientPackage()) : nullptr);
	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "CameraShakeDefaults", "Forge Camera Shake Defaults"));
	if (Mode == 1)
	{
		Blueprint = FKismetEditorUtilities::CreateBlueprint(UCameraShakeBase::StaticClass(), CreatePackage(*PackageName), *Name, BPTYPE_Normal, TEXT("VFXForge"));
		if (!Blueprint) { Transaction.Cancel(); return Fail(Out, TEXT("CREATE_FAILED"), TEXT("Blueprint factory failed.")); }
		Blueprint->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Blueprint);
		if (!Compile(*Blueprint, Out)) { Transaction.Cancel(); Discard(*Blueprint); return false; }
		CDO = Cast<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject());
	}
	Blueprint->Modify();
	CDO->Modify();
	if (CDO->GetRootShakePattern()) CDO->GetRootShakePattern()->Modify();
	CDO->bSingleInstance = bSingle;
	UCameraShakePattern* NewPattern = DuplicateObject<UCameraShakePattern>(Draft.Get(), CDO,
		MakeUniqueObjectName(CDO, Class, TEXT("ForgeShakePattern")));
	NewPattern->ClearFlags(RF_Transient | RF_Public | RF_Standalone);
	NewPattern->SetFlags(RF_Transactional);
	CDO->SetRootShakePattern(NewPattern);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	bool bSuccess = Compile(*Blueprint, Out);
	if (bSuccess)
	{
		const FObject Readback = Describe(*Blueprint);
		bSuccess = Readback->GetStringField(TEXT("pattern_type")) == Kind && Readback->GetBoolField(TEXT("single_instance")) == bSingle;
		UCameraShakeBase* CompiledCDO = Cast<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject());
		TArray<FString> Fields = Scalars; Fields.Append(Axes);
		for (const FString& Field : Fields)
		{
			FProperty* Property = Class->FindPropertyByName(*Field);
			bSuccess = bSuccess && Property && CompiledCDO->GetRootShakePattern()
				&& Property->Identical_InContainer(Draft.Get(), CompiledCDO->GetRootShakePattern());
		}
		if (!bSuccess) Fail(Out, TEXT("READBACK_FAILED"), TEXT("Compiled defaults did not retain the requested pattern."));
	}
	if (bSuccess && bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false))
		bSuccess = Fail(Out, TEXT("SAVE_FAILED"), TEXT("Save failed; restoring in-memory defaults. Check disk/log before retry."));
	if (!bSuccess)
	{
		Transaction.Cancel();
		if (Mode == 1) Discard(*Blueprint);
		else
		{
			CDO = Cast<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject());
			CDO->bSingleInstance = bOldSingle;
			CDO->SetRootShakePattern(DuplicateObject<UCameraShakePattern>(Backup.Get(), CDO, MakeUniqueObjectName(CDO, Class, TEXT("RestoredShakePattern"))));
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
			FObject RollbackResult;
			const bool bRestored = Compile(*Blueprint, RollbackResult);
			Out->SetBoolField(TEXT("rollback_compiled"), bRestored);
			Blueprint->GetOutermost()->SetDirtyFlag(bOldDirty || !bRestored);
		}
		return false;
	}
	Out = Describe(*Blueprint);
	Out->SetBoolField(TEXT("saved"), bSave);
	Out->SetBoolField(TEXT("created"), Mode == 1);
	Out->SetStringField(TEXT("validation_scope"), TEXT("Class-default authoring and compilation only; no camera playback or visual/comfort validation."));
	return true;
}

FObject Prop(const TCHAR* Type, const FString& Description)
{
	FObject P = MakeShared<FJsonObject>(); P->SetStringField(TEXT("type"), Type); P->SetStringField(TEXT("description"), Description); return P;
}
FObject Schema(const FObject& Props, const TArray<FString>& Required = {})
{
	FObject S = Prop(TEXT("object"), TEXT("")); S->SetObjectField(TEXT("properties"), Props); S->SetBoolField(TEXT("additionalProperties"), false);
	TArray<TSharedPtr<FJsonValue>> R; for (const FString& Name : Required) R.Add(MakeShared<FJsonValueString>(Name)); S->SetArrayField(TEXT("required"), R); return S;
}
}

void Register(FVFXForgeToolRegistry& Registry)
{
	for (int32 Mode = 0; Mode < 3; ++Mode)
	{
		FObject Props = MakeShared<FJsonObject>();
		Props->SetObjectField(TEXT("asset_path"), Prop(TEXT("string"), TEXT("CameraShakeBase Blueprint package/object path; writes only /Game/.")));
		TArray<FString> Required = { TEXT("asset_path") };
		if (Mode)
		{
			FObject Settings = MakeShared<FJsonObject>(), Pattern = MakeShared<FJsonObject>();
			FObject Number = Prop(TEXT("number"), TEXT("Finite nonnegative float. Timing in seconds; Duration=0 means infinite. Values are not comfort-tested presets."));
			Number->SetNumberField(TEXT("minimum"), 0); Number->SetNumberField(TEXT("maximum"), static_cast<double>(MAX_flt));
			for (const FString& Scalar : Scalars) Pattern->SetObjectField(Scalar, Number);
			for (const FString& Axis : Axes)
			{
				FObject AxisProps = MakeShared<FJsonObject>();
				AxisProps->SetObjectField(TEXT("Amplitude"), Number); AxisProps->SetObjectField(TEXT("Frequency"), Number);
				AxisProps->SetObjectField(TEXT("InitialOffsetType"), Prop(TEXT("string"), TEXT("Wave only: Random or Zero. Rejected for Perlin.")));
				Pattern->SetObjectField(Axis, Schema(AxisProps));
			}
			Settings->SetObjectField(TEXT("single_instance"), Prop(TEXT("boolean"), TEXT("Allow only one instance of this shake at a time.")));
			Settings->SetObjectField(TEXT("pattern_settings"), Schema(Pattern));
			Props->SetObjectField(TEXT("settings"), Schema(Settings));
			Props->SetObjectField(TEXT("save_asset"), Prop(TEXT("boolean"), TEXT("Required: true saves, false keeps compiled changes unsaved.")));
			Required.Append({ TEXT("settings"), TEXT("save_asset") });
			if (Mode == 1) { Props->SetObjectField(TEXT("pattern_type"), Prop(TEXT("string"), TEXT("perlin or wave. Engine defaults plus explicit settings; no source asset copy."))); Required.Add(TEXT("pattern_type")); }
		}
		FVFXForgeToolDefinition Tool;
		Tool.ToolsetName = TEXT("Blueprint");
		Tool.Name = Mode == 0 ? TEXT("inspect_camera_shake_blueprint") : Mode == 1 ? TEXT("create_camera_shake_blueprint") : TEXT("update_camera_shake_blueprint");
		Tool.Description = Mode == 0 ? TEXT("Read CameraShakeBase Blueprint identity and Perlin/Wave class defaults, without compiling/saving. Other patterns are identity-only.")
			: TEXT("Create or partially update a data-only, direct CameraShakeBase Blueprint with exact Perlin/Wave root. Validates numeric settings, compiles, optionally saves; no graph mutation, pattern replacement, playback or level assignment.");
		Tool.InputSchema = Schema(Props, Required);
		Tool.Execute.BindLambda([Mode](const FObject& Input, FObject& Out) { return Execute(Input, Out, Mode); });
		FString Error; if (!Registry.RegisterTool(Tool, Error)) UE_LOG(LogTemp, Error, TEXT("Forge Camera Shake: %s"), *Error);
	}
}
}
