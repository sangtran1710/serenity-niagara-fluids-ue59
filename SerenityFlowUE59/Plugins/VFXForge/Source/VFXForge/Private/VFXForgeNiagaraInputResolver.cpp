#include "VFXForgeNiagaraInputResolver.h"
#include "VFXForgeNiagaraCurveChannels.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraEditorModule.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
using FObject=TSharedPtr<FJsonObject>;
FString Str(const FObject& O,const TCHAR* K){FString S;if(O)O->TryGetStringField(K,S);return S;}
bool Flag(const FObject& O,const TCHAR* K){bool B=false;if(O)O->TryGetBoolField(K,B);return B;}
FObject Obj(const FObject& O,const TCHAR* K){const FObject* P=nullptr;return O&&O->TryGetObjectField(K,P)?*P:nullptr;}
FObject Unresolved(const FString& Reason){auto O=MakeShared<FJsonObject>();O->SetStringField(TEXT("kind"),TEXT("unresolved"));O->SetStringField(TEXT("reason"),Reason);return O;}
FObject Constant(const TSharedPtr<FJsonValue>& V,const FString& Scope){auto O=MakeShared<FJsonObject>();O->SetStringField(TEXT("kind"),TEXT("constant"));O->SetField(TEXT("value"),V);O->SetStringField(TEXT("scope"),Scope);return O;}
bool ResolverError(FObject& Out,const FString& Code,const FString& Message){Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("error_message"),Message);return false;}
FString JsonText(const TSharedPtr<FJsonValue>& Value){FString S;auto W=TJsonWriterFactory<>::Create(&S);FJsonSerializer::Serialize(Value,TEXT(""),W);return S;}

struct FResolver
{
    UNiagaraSystem* System=nullptr;
    UNiagaraComponent* Component=nullptr;
    FString Scope=TEXT("asset");
    TArray<float> Samples;
    TMap<FString,FObject> Aliases;
    int32 Nodes=0;
    bool Complete=true;
    FObject Parameter(const FString& Name,const FString& Type,TSet<FString>& Seen,int32 Depth)
    {
        if(++Nodes>10000||Depth>32){Complete=false;return Unresolved(TEXT("budget_exceeded"));}
        if(Seen.Contains(Name))return Unresolved(TEXT("binding_cycle"));
        Seen.Add(Name);ON_SCOPE_EXIT{Seen.Remove(Name);};
        if(Name.StartsWith(TEXT("User.")))
        {
            const FNiagaraParameterStore& AssetStore=System->GetExposedParameters();
            auto Lookup=[&](const FNiagaraParameterStore& Store)->FObject
            {
                for(const auto& V:Store.ReadParameterVariables())if(V.GetName().ToString()==Name)
                {
                    if(!Type.IsEmpty()&&V.GetType().GetName()!=Type)return Unresolved(TEXT("parameter_type_mismatch"));
                    if(V.GetType().IsDataInterface())
                    {
                        auto* Curve=Cast<UNiagaraDataInterfaceCurveBase>(Store.GetDataInterface(V));
                        if(!Curve)return Unresolved(TEXT("parameter_data_interface_not_evaluated"));
                        auto R=VFXForgeNiagaraCurveChannels::Summarize(*Curve,Samples);R->SetStringField(TEXT("parameter"),Name);R->SetStringField(TEXT("scope"),Component?TEXT("component_parameter_store"):TEXT("asset_default"));return R;
                    }
                    bool Supported=false;auto Value=VFXForgeNiagaraValueCodec::ReadAssetDefault(Store,V,Supported);
                    if(!Supported)return Unresolved(TEXT("parameter_type_unsupported"));
                    auto R=Constant(Value,Component?TEXT("component_parameter_store"):TEXT("asset_default"));
                    R->SetStringField(TEXT("parameter"),Name);R->SetStringField(TEXT("provenance"),TEXT("observed_parameter_store"));
                    R->SetStringField(TEXT("explicit_override"),TEXT("unknown"));return R;
                }
                return nullptr;
            };
            if(Component)
            {
                if(auto R=Lookup(Component->GetOverrideParameters()))return R;
                // Only a missing entry may use the typed asset fallback. A bad
                // or unsupported component entry must never become a default.
                if(auto R=Lookup(AssetStore)){R->SetStringField(TEXT("scope"),TEXT("asset_default_fallback_missing_component_entry"));return R;}
            }
            else if(auto R=Lookup(AssetStore))return R;
            return Unresolved(TEXT("user_parameter_missing"));
        }
        if(Name.StartsWith(TEXT("Particles."))||Name.StartsWith(TEXT("Emitter."))||Name.StartsWith(TEXT("System."))||Name.StartsWith(TEXT("Engine.")))return Unresolved(TEXT("runtime_parameter_context_required"));
        if(auto* Alias=Aliases.Find(Name))
        {if(!Type.IsEmpty()&&Str(*Alias,TEXT("type"))!=Type)return Unresolved(TEXT("parameter_type_mismatch"));return InputValue(*Alias,Seen,Depth+1);}
        return Unresolved(Name.StartsWith(TEXT("Particles."))?TEXT("particle_attribute_required"):TEXT("runtime_parameter_context_required"));
    }
    FObject InputValue(const FObject& Input,TSet<FString>& Seen,int32 Depth)
    {
        const FString Source=Str(Input,TEXT("source"));
        if(Input->HasField(TEXT("is_module_input"))&&!Flag(Input,TEXT("is_module_input"))&&!Flag(Input,TEXT("is_static_switch_input")))return Unresolved(TEXT("graph_dependency_not_a_stored_module_control"));
        if(auto Tree=Obj(Input,TEXT("source_tree")))return TreeValue(Tree,Str(Input,TEXT("type")),Seen,Depth+1);
        if((Source==TEXT("script_default")||Source==TEXT("script_default_binding"))&&!Str(Input,TEXT("script_default_binding")).IsEmpty())
            return Parameter(Str(Input,TEXT("script_default_binding")),Str(Input,TEXT("type")),Seen,Depth+1);
        if(Flag(Input,TEXT("value_supported")))return Constant(Input->TryGetField(TEXT("value")),Source);
        return Unresolved(TEXT("source_value_unavailable"));
    }
    FObject TreeValue(const FObject& Tree,const FString& Type,TSet<FString>& Seen,int32 Depth)
    {
        if(!Tree)return Unresolved(TEXT("source_missing"));
        if(++Nodes>10000||Depth>32||Flag(Tree,TEXT("truncated"))){Complete=false;return Unresolved(TEXT("budget_exceeded"));}
        const FString Kind=Str(Tree,TEXT("kind"));
        if(Kind==TEXT("linked_parameter"))return Parameter(Str(Tree,TEXT("parameter_name")),Type,Seen,Depth+1);
        if(Kind==TEXT("script_default")&&!Str(Tree,TEXT("default_binding")).IsEmpty())return Parameter(Str(Tree,TEXT("default_binding")),Type,Seen,Depth+1);
        if(Flag(Tree,TEXT("value_supported")))return Constant(Tree->TryGetField(TEXT("value")),Kind);
        if(Kind==TEXT("data_interface")||Kind==TEXT("data_interface_default"))
        {
            auto D=Obj(Tree,TEXT("data_interface"));const FString Path=Str(Tree,TEXT("object_path")).IsEmpty()?Str(D,TEXT("object_path")):Str(Tree,TEXT("object_path"));
            auto* Curve=FindObject<UNiagaraDataInterfaceCurveBase>(nullptr,*Path);
            if(!Curve)return Unresolved(TEXT("unsupported_or_unavailable_data_interface"));
            return VFXForgeNiagaraCurveChannels::Summarize(*Curve,Samples);
        }
        if(Kind!=TEXT("dynamic_input"))return Unresolved(Kind==TEXT("custom_expression")?TEXT("custom_hlsl_not_evaluated"):TEXT("source_value_unavailable"));
        const FString Path=Str(Tree,TEXT("script_path"));
        auto Expression=MakeShared<FJsonObject>();Expression->SetStringField(TEXT("kind"),TEXT("expression"));Expression->SetStringField(TEXT("script_path"),Path);
        Expression->SetStringField(TEXT("script_version"),Str(Tree,TEXT("script_version")));
        if(!Flag(Tree,TEXT("script_version_current"))){Expression->SetStringField(TEXT("reason"),TEXT("unsupported_script_version"));return Expression;}
        TMap<FString,FObject> Children;
        TArray<TSharedPtr<FJsonValue>> Dependencies;
        for(const TCHAR* Field:{TEXT("inputs"),TEXT("default_inputs")})
        {
            const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
            if(!Tree->TryGetArrayField(Field,Values))continue;
            for(const auto& Value:*Values)
            {
                const auto Child=Value->AsObject();const FString Name=Str(Child,TEXT("input_name"));
                if(!Name.StartsWith(TEXT("Module."))||Children.Contains(Name))continue;
                auto R=TreeValue(Obj(Child,TEXT("source")),Str(Child,TEXT("input_type")),Seen,Depth+1);
                Children.Add(Name,R);auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("name"),Name);Row->SetObjectField(TEXT("resolution"),R);Dependencies.Add(MakeShared<FJsonValueObject>(Row));
            }
        }
        Expression->SetArrayField(TEXT("dependencies"),Dependencies);
        auto Child=[&](const TCHAR* Name)->FObject{auto* R=Children.Find(Name);return R?*R:Unresolved(TEXT("input_contract_mismatch"));};
        static const TSet<FString> RandomPaths={
            TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"),
            TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector2D.RandomRangeVector2D"),
            TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector"),
            TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeInt.RandomRangeInt")};
        if(RandomPaths.Contains(Path))
        {
            const auto Min=Child(TEXT("Module.Minimum")),Max=Child(TEXT("Module.Maximum"));
            if(Str(Min,TEXT("kind"))==TEXT("constant")&&Str(Max,TEXT("kind"))==TEXT("constant"))
            {
                Expression->SetStringField(TEXT("kind"),TEXT("range"));Expression->SetField(TEXT("min"),Min->TryGetField(TEXT("value")));Expression->SetField(TEXT("max"),Max->TryGetField(TEXT("value")));
                Expression->SetStringField(TEXT("scope"),TEXT("configured_random_bounds_not_observed_particles"));
                Expression->SetStringField(TEXT("distribution"),TEXT("native_uniform_range"));Expression->SetStringField(TEXT("correlation"),TEXT("not_evaluated"));
                return Expression;
            }
        }
        static const TSet<FString> CurvePaths={TEXT("/Niagara/DynamicInputs/ValueFromCurve/FloatFromCurve.FloatFromCurve"),TEXT("/Niagara/DynamicInputs/ValueFromCurve/Vector2DFromCurve.Vector2DFromCurve"),TEXT("/Niagara/DynamicInputs/ValueFromCurve/VectorFromCurve.VectorFromCurve"),TEXT("/Niagara/DynamicInputs/ValueFromCurve/Vector4FromCurve.Vector4FromCurve"),TEXT("/Niagara/DynamicInputs/ValueFromCurve/ColorFromCurve.ColorFromCurve")};
        if(CurvePaths.Contains(Path))
        {
            FObject Curve;
            for(const auto& Pair:Children)if(Str(Pair.Value,TEXT("kind"))==TEXT("curve")){if(Curve){Curve.Reset();break;}Curve=Pair.Value;}
            if(Curve)
            {
                Curve->SetStringField(TEXT("script_path"),Path);Curve->SetStringField(TEXT("script_version"),Str(Tree,TEXT("script_version")));
                // The DI summary is already the result. Including its own
                // dependency row would create a cyclic FJsonObject graph.
                TArray<TSharedPtr<FJsonValue>> SamplingDependencies;
                for(const auto& D:Dependencies)if(Obj(D->AsObject(),TEXT("resolution"))!=Curve)SamplingDependencies.Add(D);
                Curve->SetArrayField(TEXT("sampling_dependencies"),SamplingDependencies);Curve->SetStringField(TEXT("sampling_note"),TEXT("samples use curve-domain coordinates, not automatically seconds"));
                return Curve;
            }
        }
        // Explicit contracts for scalar arithmetic; unknown scripts remain symbolic.
        FString Op;
        if(Path==TEXT("/Niagara/DynamicInputs/Multiply/Multiply_Float.Multiply_Float"))Op=TEXT("multiply");
        if(Path==TEXT("/Niagara/DynamicInputs/Add/Add_Float.Add_Float"))Op=TEXT("add");
        if(Path==TEXT("/Niagara/DynamicInputs/Subtract/Subtract_Float.Subtract_Float"))Op=TEXT("subtract");
        if(Path==TEXT("/Niagara/DynamicInputs/Divide/Divide_Float.Divide_Float"))Op=TEXT("divide");
        auto A=Child(TEXT("Module.A")),B=Child(TEXT("Module.B"));double AV=0,BV=0;
        if(Path==TEXT("/Niagara/DynamicInputs/Lerp/Lerp_Float.Lerp_Float"))
        {
            auto Alpha=Child(TEXT("Module.Alpha"));double T=0;
            if(Str(A,TEXT("kind"))==TEXT("constant")&&Str(B,TEXT("kind"))==TEXT("constant")&&Str(Alpha,TEXT("kind"))==TEXT("constant")&&A->TryGetNumberField(TEXT("value"),AV)&&B->TryGetNumberField(TEXT("value"),BV)&&Alpha->TryGetNumberField(TEXT("value"),T))
            {const double V=AV+(BV-AV)*T;if(FMath::IsFinite(V)){auto R=Constant(MakeShared<FJsonValueNumber>(V),TEXT("supported_native_lerp"));R->SetArrayField(TEXT("dependencies"),Dependencies);return R;}}
        }
        if(!Op.IsEmpty()&&Str(A,TEXT("kind"))==TEXT("constant")&&Str(B,TEXT("kind"))==TEXT("constant")&&A->TryGetNumberField(TEXT("value"),AV)&&B->TryGetNumberField(TEXT("value"),BV))
        {
            if(Op==TEXT("divide")&&BV==0)return Unresolved(TEXT("division_by_zero"));
            const double V=Op==TEXT("multiply")?AV*BV:Op==TEXT("add")?AV+BV:Op==TEXT("subtract")?AV-BV:AV/BV;
            if(!FMath::IsFinite(V))return Unresolved(TEXT("nonfinite_expression"));
            auto R=Constant(MakeShared<FJsonValueNumber>(V),TEXT("supported_native_expression"));R->SetArrayField(TEXT("dependencies"),Dependencies);return R;
        }
        Expression->SetStringField(TEXT("reason"),Op.IsEmpty()?TEXT("unsupported_dynamic_input_or_runtime_dependencies"):TEXT("input_contract_or_nonconstant_dependencies"));return Expression;
    }
};
}

bool VFXForgeNiagaraInputResolver::Read(const TSharedPtr<FJsonObject>& Input,FVFXForgeNiagaraInspection::FModuleInputQuery Query,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread())return ResolverError(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Resolved reads run on the game thread."));
    FResolver Resolver;FString Code,Message;
    Resolver.System=FVFXForgeNiagaraInspection::LoadSystem(Query.AssetPath,Code,Message);
    if(!Resolver.System)return ResolverError(Out,Code,Message);
    const auto Context=Obj(Input,TEXT("resolution_context"));
    if(Input->HasField(TEXT("resolution_context"))&&!Context)return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("resolution_context must be an object."));
    if(Context)for(const TCHAR* K:{TEXT("component_path"),TEXT("expected_world_package")}){FString Value;if(Context->HasField(K)&&!Context->TryGetStringField(K,Value))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),FString(K)+TEXT(" must be a string."));}
    if(Context&&Context->HasField(TEXT("scope"))&&!Context->TryGetStringField(TEXT("scope"),Resolver.Scope))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("resolution_context.scope must be a string."));
    if(Context&&Context->HasField(TEXT("component_path"))&&Resolver.Scope!=TEXT("component"))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("component_path requires scope=component; it cannot be ignored in asset or preview context."));
    if(Resolver.Scope==TEXT("component"))
    {
        const FString Path=Str(Context,TEXT("component_path"));
        Resolver.Component=Path.IsEmpty()?nullptr:FindObject<UNiagaraComponent>(nullptr,*Path);
        auto* World=Resolver.Component?Resolver.Component->GetWorld():nullptr;
        if(!Resolver.Component||!World||(World->WorldType!=EWorldType::Editor&&World->WorldType!=EWorldType::PIE))return ResolverError(Out,TEXT("COMPONENT_CONTEXT_NOT_FOUND"),TEXT("Exact loaded editor/PIE component_path is required; no asset fallback was selected."));
        const FString Expected=Str(Context,TEXT("expected_world_package"));
        if(!Expected.IsEmpty()&&World->GetOutermost()->GetName()!=Expected)return ResolverError(Out,TEXT("WORLD_PACKAGE_MISMATCH"),TEXT("Component world does not match."));
    }
    else if(Resolver.Scope==TEXT("niagara_preview"))
    {
        // A preview context is meaningful only for the exact System asset.  Opening
        // an arbitrary Niagara tab (or accepting a component from another system)
        // would make subsequent parameter reads nondeterministic.  If the native
        // view model is not registered yet, make one bounded editor acquisition
        // attempt, then re-query the view model and component.
        auto& NiagaraEditor = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor"));
        auto VM=NiagaraEditor.GetExistingViewModelForSystem(Resolver.System);
        Resolver.Component=VM?VM->GetPreviewComponent():nullptr;
        if (!Resolver.Component && GEditor)
        {
            if (UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
            {
                Editors->OpenEditorForAsset(Resolver.System);
                VM=NiagaraEditor.GetExistingViewModelForSystem(Resolver.System);
                Resolver.Component=VM?VM->GetPreviewComponent():nullptr;
            }
        }
        if(!Resolver.Component)return ResolverError(Out,TEXT("NIAGARA_PREVIEW_NOT_FOUND"),TEXT("No exact native preview ViewModel is available."));
    }
    else if(Resolver.Scope!=TEXT("asset"))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("resolution_context.scope must be asset, component or niagara_preview."));
    if(Resolver.Component&&Resolver.Component->GetAsset()!=Resolver.System)return ResolverError(Out,TEXT("COMPONENT_ASSET_MISMATCH"),TEXT("The selected component belongs to another system."));
    const FString ExpectedWorld=Str(Context,TEXT("expected_world_package"));
    if(!ExpectedWorld.IsEmpty()&&(!Resolver.Component||Resolver.Component->GetWorld()->GetOutermost()->GetName()!=ExpectedWorld))return ResolverError(Out,TEXT("WORLD_PACKAGE_MISMATCH"),TEXT("Requested context does not establish the expected world package."));
    bool IncludeTrees=false,IncludeRenderers=false;
    for(const TCHAR* K:{TEXT("include_source_tree"),TEXT("include_renderers")})if(Input->HasField(K))
    {bool B;if(!Input->TryGetBoolField(K,B))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("include_* options must be booleans."));if(FString(K)==TEXT("include_source_tree"))IncludeTrees=B;else IncludeRenderers=B;}
    if(Input->HasField(TEXT("curve_samples")))
    {
        const TArray<TSharedPtr<FJsonValue>>* Samples=nullptr;
        if(!Input->TryGetArrayField(TEXT("curve_samples"),Samples)||Samples->Num()>32)return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("curve_samples must have at most 32 finite coordinates."));
        for(const auto& V:*Samples){double X;if(!V->TryGetNumber(X)||!FMath::IsFinite(X)||!FMath::IsFinite(static_cast<float>(X)))return ResolverError(Out,TEXT("INVALID_ARGUMENT"),TEXT("curve_samples must be finite float coordinates."));Resolver.Samples.Add(static_cast<float>(X));}
    }
    const bool Dirty=Resolver.System->GetOutermost()->IsDirty();
    Query.bResolutionMetadata=true;
    if(!FVFXForgeNiagaraInspection::ReadModuleInputs(Query,Out))return false;
    int32 Count=0,UnresolvedCount=0;
    auto Stage=[&](const FObject& S)
    {
        Resolver.Aliases.Reset();
        for(const auto& MV:S->GetArrayField(TEXT("modules")))for(const auto& IV:MV->AsObject()->GetArrayField(TEXT("inputs")))
        {auto I=IV->AsObject();Resolver.Aliases.Add(Str(I,TEXT("aliased_name")),I);}
        for(const auto& MV:S->GetArrayField(TEXT("modules")))
        {
            auto M=MV->AsObject();
            for(const auto& IV:M->GetArrayField(TEXT("inputs"))){auto I=IV->AsObject();Resolver.Aliases.Add(Str(I,TEXT("name")),I);}
            TArray<TSharedPtr<FJsonValue>> Values;
            for(const auto& IV:M->GetArrayField(TEXT("inputs")))
            {
                auto I=IV->AsObject();TSet<FString> Seen;auto R=Resolver.InputValue(I,Seen,0);++Count;
                const FString Kind=Str(R,TEXT("kind"));if(Kind==TEXT("unresolved")||Kind==TEXT("expression"))++UnresolvedCount;
                auto J=MakeShared<FJsonObject>();
                for(const TCHAR* K:{TEXT("name"),TEXT("display_name"),TEXT("type"),TEXT("is_hidden_in_stack"),TEXT("is_collapsed_in_stack")})if(auto V=I->TryGetField(K))J->SetField(K,V);
                J->SetObjectField(TEXT("resolution"),R);
                FString Summary=Kind==TEXT("constant")?JsonText(R->TryGetField(TEXT("value"))):Kind==TEXT("range")?JsonText(R->TryGetField(TEXT("min")))+TEXT(" .. ")+JsonText(R->TryGetField(TEXT("max"))):Kind==TEXT("curve")?TEXT("Independent curve channels; inspect sampling_dependencies"):Str(R,TEXT("reason"));
                J->SetStringField(TEXT("summary"),Summary);
                if(IncludeTrees)if(auto T=I->TryGetField(TEXT("source_tree")))J->SetField(TEXT("source_tree"),T);
                Values.Add(MakeShared<FJsonValueObject>(J));
            }
            M->SetArrayField(TEXT("inputs"),Values);
            for(const auto& IV:Values)Resolver.Aliases.Remove(Str(IV->AsObject(),TEXT("name")));
        }
    };
    for(const auto& E:Out->GetArrayField(TEXT("emitters")))for(const auto& S:E->AsObject()->GetArrayField(TEXT("stages")))Stage(S->AsObject());
    for(const auto& S:Out->GetArrayField(TEXT("system_stages")))Stage(S->AsObject());
    Out->SetStringField(TEXT("view"),TEXT("resolved"));auto C=MakeShared<FJsonObject>();C->SetStringField(TEXT("scope"),Resolver.Scope);
    C->SetStringField(TEXT("asset_path"),Resolver.System->GetPathName());C->SetStringField(TEXT("observed_at_utc"),FDateTime::UtcNow().ToIso8601());
    if(Resolver.Component){C->SetStringField(TEXT("component_path"),Resolver.Component->GetPathName());C->SetStringField(TEXT("world_package"),Resolver.Component->GetWorld()->GetOutermost()->GetName());}
    Out->SetObjectField(TEXT("resolution_context"),C);Out->SetNumberField(TEXT("resolved_input_count"),Count-UnresolvedCount);Out->SetNumberField(TEXT("symbolic_or_unresolved_input_count"),UnresolvedCount);
    Out->SetBoolField(TEXT("resolution_budget_complete"),Resolver.Complete);
    if(IncludeRenderers)
    {
        FVFXForgeNiagaraInspection::FRendererQuery R;R.AssetPath=Query.AssetPath;R.EmitterName=Query.EmitterName;
        FObject Renderers;if(!FVFXForgeNiagaraInspection::ReadRendererProperties(R,Renderers))return ResolverError(Out,TEXT("RENDERER_INSPECTION_FAILED"),TEXT("Renderer inspection failed."));
        // Keep identity/materials and the controls most useful beside a module
        // read. The full reflected property inventory remains in its own tool.
        const TSet<FString> Keep={TEXT("Material"),TEXT("Alignment"),TEXT("FacingMode"),TEXT("SubImageSize"),TEXT("bSubImageBlend"),TEXT("SortMode"),TEXT("SpriteSizeBinding"),TEXT("VelocityBinding"),TEXT("ColorBinding")};
        for(auto E:Renderers->GetArrayField(TEXT("emitters")))for(auto V:E->AsObject()->GetArrayField(TEXT("renderers")))
        {auto Renderer=V->AsObject();TArray<TSharedPtr<FJsonValue>> Compact;for(auto P:Renderer->GetArrayField(TEXT("properties")))if(Keep.Contains(Str(P->AsObject(),TEXT("name"))))Compact.Add(P);Renderer->SetArrayField(TEXT("properties"),Compact);Renderer->SetNumberField(TEXT("returned_property_count"),Compact.Num());}
        Renderers->SetStringField(TEXT("view"),TEXT("compact_renderer_context_not_final_rendered_output"));Out->SetObjectField(TEXT("renderers"),Renderers);
    }
    if(Dirty!=Resolver.System->GetOutermost()->IsDirty())return ResolverError(Out,TEXT("READ_DIRTY_STATE_CHANGED"),TEXT("Read did not preserve the package dirty state."));
    return true;
}
