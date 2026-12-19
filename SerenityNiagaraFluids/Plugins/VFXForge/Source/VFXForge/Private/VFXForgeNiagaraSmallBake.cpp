#include "VFXForgeNiagaraBaker.h"
#include "VFXForgeCaptureNaming.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraBakerSettings.h"
#include "NiagaraBakerOutputTexture2D.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraComputeExecutionContext.h"
#include "NiagaraWorldManager.h"
#include "NiagaraDataInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "VFXForgeNiagaraModuleTarget.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraSettings.h"
#include "NiagaraPlatformSet.h"
#include "Modules/ModuleManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "PreviewScene.h"
#include "CanvasTypes.h"
#include "TextureResource.h"
#include "IImageWrapperModule.h"
#include "IImageWrapper.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "UObject/Package.h"
#include "Misc/PackagePath.h"
#include "Containers/Ticker.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Misc/CoreDelegates.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

// A deliberately bounded adapter to the installed engine's public simulation/render APIs.
// FNiagaraBakerRenderer/RenderBaker have no DLL exports. This does not impersonate that private class.
// Timing, camera transform and DI lookup follow UE5.8 NiagaraBakerRenderer.cpp; unsupported bindings fail closed.
namespace VFXForgeNiagaraBaker
{
namespace
{
bool Error(TSharedPtr<FJsonObject>& Out,const TCHAR* Code,const FString& Detail)
{
 Out=MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"),false); Out->SetStringField(TEXT("error_code"),Code); Out->SetStringField(TEXT("error_message"),Detail); return false;
}
bool ExclusiveBytes(const FString& Path,const uint8* Data,int64 Num)
{
#if PLATFORM_WINDOWS
 // IFileManager::CreateFileWriter does not implement FILEWRITE_NoReplaceExisting on this engine path.
 // CREATE_NEW is the actual atomic no-replace operation, independently exercised by the sentinel test.
 const FString Absolute=FPaths::ConvertRelativePathToFull(Path);
 HANDLE File=CreateFileW(*Absolute,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(File==INVALID_HANDLE_VALUE) return false;
 bool Good=true; int64 Offset=0;
 while(Offset<Num)
 {
  const DWORD Request=DWORD(FMath::Min<int64>(Num-Offset,1024*1024)); DWORD Written=0;
  if(!WriteFile(File,Data+Offset,Request,&Written,nullptr)||Written!=Request) {Good=false;break;} Offset+=Written;
 }
 Good=FlushFileBuffers(File)&&Good; CloseHandle(File); return Good;
#else
 return false; // No unverified overwrite-prone fallback on other platforms.
#endif
}
struct FJob
{
 FString Id,Folder,AtlasPackage,Binding; TSharedPtr<FJsonObject> Receipt;
 TUniquePtr<FPreviewScene> Scene; UNiagaraSystem* Copy=nullptr; UNiagaraComponent* Component=nullptr;
 USceneCaptureComponent2D* Capture=nullptr; UTextureRenderTarget2D* Target=nullptr;
 UNiagaraBakerSettings* Settings=nullptr; int32 FrameSize=0,Index=0,Phase=0,Count=0,CapturePasses=0; double Started=0;
 bool IsDI=false,HasSpatialVariation=false,NormalOutput=false,WrapOutput=false; TArray<FFloat16Color> Atlas; TArray<TSharedPtr<FJsonValue>> Frames;
 void ReleaseRuntime()
 {
  if(Component) { Component->DeactivateImmediate(); if(Scene) Scene->RemoveComponent(Component); Component->DestroyComponent(); Component=nullptr; }
  if(Capture) { Capture->RemoveFromRoot(); Capture->DestroyComponent(); Capture=nullptr; } Scene.Reset();
  if(Target) { Target->RemoveFromRoot(); Target=nullptr; } if(Copy) { Copy->RemoveFromRoot(); Copy=nullptr; }
  Settings=nullptr;
 }
 ~FJob() { ReleaseRuntime(); }
};
// Purpose-built, version-scoped Fluids adapter, NOT a generic static-input writer.
// Operates only on the job's transient duplicate. Original source and generic writer gates remain unchanged.
bool ConfigureFluidMode(UNiagaraSystem& Copy,const FString& Emitter,const FString& Mode,TSharedPtr<FJsonObject>& Proof)
{
 const int32 Value=Mode==TEXT("occlusion")?1:Mode==TEXT("normals")?2:Mode==TEXT("emissive")?3:-1;
 if(Value<0||Copy.GetOutermost()!=GetTransientPackage()) return false;
 VFXForgeNiagaraModuleTarget::FResolvedModule Target; TSharedPtr<FJsonObject> ErrorResult;
 if(!VFXForgeNiagaraModuleTarget::ResolveModule(Copy,Emitter,TEXT("EmitterSpawn"),TEXT("Grid3D_Gas_InitializeBakerTools"),Target,ErrorResult)
 || !Target.ModuleNode->FunctionScript || Target.ModuleNode->FunctionScript->GetPathName()!=TEXT("/NiagaraFluids/Modules/Grid3D/Grid3D_Gas_InitializeBakerTools.Grid3D_Gas_InitializeBakerTools")) return false;
 const FName Name(*(TEXT("Constants.")+Target.EmitterUniqueName+TEXT(".Grid3D_Gas_InitializeBakerTools.Baker Mode")));
 if(VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*Target.ModuleNode,FName(TEXT("Grid3D_Gas_InitializeBakerTools.Baker Mode")))) return false;
 TArray<UNiagaraScript*> Scripts; Target.Emitter.GetEmitterData()->GetScripts(Scripts,false,false); int32 Found=0; TArray<TSharedPtr<FJsonValue>> Changes;
 for(auto* Script:Scripts) if(Script) for(const auto& Variable:Script->RapidIterationParameters.ReadParameterVariables()) if(Variable.GetName()==Name)
 {
  if(Variable.GetType()!=FNiagaraTypeDefinition::GetIntDef().ToStaticDef() || Variable.GetSizeInBytes()!=sizeof(int32))return false;
  int32 Before=0;FMemory::Memcpy(&Before,Script->RapidIterationParameters.GetParameterData(Variable),sizeof(int32));
  Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value),Variable.Offset,sizeof(int32));Script->RapidIterationParameters.PostGenericEditChange();++Found;
  auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("script"),Script->GetPathName());Row->SetNumberField(TEXT("before"),Before);Row->SetNumberField(TEXT("after"),Value);Changes.Add(MakeShared<FJsonValueObject>(Row));
 }
 if(!Found)return false;
 Proof=MakeShared<FJsonObject>();Proof->SetStringField(TEXT("mode"),Mode);Proof->SetStringField(TEXT("emitter"),Emitter);Proof->SetArrayField(TEXT("transient_static_changes"),Changes);
 Copy.SetCompileForEdit(true);Copy.RequestCompile(true);Copy.WaitForCompilationComplete(true,false);
 TArray<UNiagaraScript*> Compilable={Copy.GetSystemSpawnScript(),Copy.GetSystemUpdateScript()};for(const auto& H:Copy.GetEmitterHandles())if(H.GetIsEnabled())if(const auto* D=H.GetInstance().GetEmitterData())D->GetScripts(Compilable,true,true);
 TArray<TSharedPtr<FJsonValue>> Health;bool Healthy=true;
 for(const auto* Script:Compilable)if(Script){const auto Status=Script->GetLastCompileStatus();auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("script"),Script->GetPathName());Row->SetStringField(TEXT("status"),StaticEnum<ENiagaraScriptCompileStatus>()->GetNameStringByValue(int64(Status)));Health.Add(MakeShared<FJsonValueObject>(Row));Healthy&=Status==ENiagaraScriptCompileStatus::NCS_UpToDate||Status==ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings||Status==ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings;}
 Proof->SetArrayField(TEXT("compiled_scripts"),Health);if(!Healthy)return false;
 return true;
}
TUniquePtr<FJob> Active;
TMap<FString,TSharedPtr<FJsonObject>> Results;
FTSTicker::FDelegateHandle Ticker;
FDelegateHandle ExitHook;

void Finish(bool Success,const FString& Detail)
{
 auto& J=*Active; J.ReleaseRuntime(); // Completion is reported only after successful native teardown.
 J.Receipt->SetBoolField(TEXT("success"),Success); J.Receipt->SetStringField(TEXT("state"),Success?TEXT("finished"):TEXT("failed"));
 J.Receipt->SetStringField(TEXT("detail"),Detail); J.Receipt->SetNumberField(TEXT("elapsed_seconds"),FPlatformTime::Seconds()-J.Started);
 J.Receipt->SetArrayField(TEXT("frames"),J.Frames); J.Receipt->SetStringField(TEXT("recovery"),TEXT("Only this reserved bake folder/new atlas may be partial. Existing source/assets/files are never overwritten; inspect receipt before manual cleanup."));
 if(!VFXForgeCaptureNaming::SaveJson(J.Folder/TEXT("bake.receipt.json"),J.Receipt.ToSharedRef())) { J.Receipt->SetBoolField(TEXT("success"),false); J.Receipt->SetStringField(TEXT("state"),TEXT("failed_receipt_save")); }
 Results.Add(J.Id,J.Receipt); Active.Reset();
}
bool RenderDI(FJob& J)
{
 const FString Source=J.Binding.Mid(10); int32 Dot=INDEX_NONE; if(!Source.FindLastChar('.',Dot)) return false;
 const FName DIName(*Source.Left(Dot)), VariableName(*Source.Mid(Dot+1));
 auto Controller=J.Component->GetSystemInstanceController(); if(!Controller.IsValid()) return false;
 auto* Instance=Controller->GetSoloSystemInstance(); if(!Instance) return false;
 for(auto& E:Instance->GetEmitters()) if(auto* Context=E->GetGPUContext())
  for(const auto& V:Context->CombinedParamStore.ReadParameterVariables()) if(V.IsDataInterface() && V.GetName()==DIName)
   if(auto* DI=Context->CombinedParamStore.GetDataInterface(V.Offset))
   {
    FCanvas Canvas(J.Target->GameThread_GetRenderTargetResource(),nullptr,FGameTime::CreateUndilated(J.Component->GetDesiredAge(),0),J.Scene->GetWorld()->GetFeatureLevel());
    Canvas.Clear(FLinearColor::Black); const bool Rendered=DI->RenderVariableToCanvas(Instance->GetId(),VariableName,&Canvas,FIntRect(0,0,J.FrameSize,J.FrameSize)); Canvas.Flush_GameThread(); return Rendered;
   }
 return false;
}
void MarkPublishedPackage(UPackage& Package,const FString& Filename)
{
 Package.SetLoadedPath(FPackagePath::FromLocalPath(FPaths::ConvertRelativePathToFull(Filename)));
 Package.MarkAsFullyLoaded(); Package.ClearPackageFlags(PKG_NewlyCreated); Package.SetCanBeImportedFlag(true); Package.SetDirtyFlag(false);
}
bool Publish(FJob& J)
{
 // Serialize the new package to staging, then CREATE_NEW its destination. SavePackage never sees an existing destination file.
 const FString Filename=FPackageName::LongPackageNameToFilename(J.AtlasPackage,FPackageName::GetAssetPackageExtension());
 if(FindPackage(nullptr,*J.AtlasPackage) || FPackageName::DoesPackageExist(J.AtlasPackage) || IFileManager::Get().FileExists(*Filename)) return false;
 auto* Package=CreatePackage(*J.AtlasPackage); auto* Texture=NewObject<UTexture2D>(Package,*FPackageName::GetLongPackageAssetName(J.AtlasPackage),RF_Public|RF_Standalone);
 const FIntPoint Grid=J.Settings->FramesPerDimension; const int32 W=Grid.X*J.FrameSize,H=Grid.Y*J.FrameSize;
 Texture->Source.Init(W,H,1,1,TSF_RGBA16F,reinterpret_cast<const uint8*>(J.Atlas.GetData()));
 Texture->SRGB=false; Texture->CompressionSettings=J.NormalOutput?TC_Normalmap:TC_HDR; Texture->MipGenSettings=TMGS_NoMipmaps; Texture->AddressX=J.WrapOutput?TA_Wrap:TA_Clamp; Texture->AddressY=J.WrapOutput?TA_Wrap:TA_Clamp;
 Texture->PostEditChange(); Package->MarkPackageDirty();
 // Staging is deliberately outside mounted Content. Its SavePackage path does not clear the new-package flag.
 // Serialize normal saved-package flags, then register the real mounted path only after CREATE_NEW succeeds.
 Package->MarkAsFullyLoaded(); Package->ClearPackageFlags(PKG_NewlyCreated);
 FSavePackageArgs Args; Args.TopLevelFlags=RF_Public|RF_Standalone; Args.SaveFlags=SAVE_NoError;
 const FString Stage=J.Folder/TEXT("Atlas.pending.uasset");
 bool Good=UPackage::SavePackage(Package,Texture,*Stage,Args);
 TArray<uint8> Bytes; Good=Good && FFileHelper::LoadFileToArray(Bytes,*Stage) && IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename),true) && ExclusiveBytes(Filename,Bytes.GetData(),Bytes.Num());
 if(!Good) { Texture->ClearFlags(RF_Public|RF_Standalone); Package->SetDirtyFlag(false); Texture->MarkAsGarbage(); return false; }
 FAssetRegistryModule::AssetCreated(Texture); // AssetCreated itself marks the package newly-created.
 MarkPublishedPackage(*Package,Filename); // Finalize after that notification, like a normal subsequent save.
 IFileManager::Get().Delete(*Stage);
 J.Receipt->SetStringField(TEXT("atlas_asset"),Texture->GetPathName()); J.Receipt->SetStringField(TEXT("atlas_file"),Filename);
 J.Receipt->SetStringField(TEXT("atlas_loaded_path"),Package->GetLoadedPath().GetLocalFullPath()); J.Receipt->SetBoolField(TEXT("package_newly_created"),Package->HasAnyPackageFlags(PKG_NewlyCreated));
 J.Receipt->SetStringField(TEXT("address_mode"),J.WrapOutput?TEXT("Wrap"):TEXT("Clamp"));
 J.Receipt->SetNumberField(TEXT("atlas_width"),W); J.Receipt->SetNumberField(TEXT("atlas_height"),H);
 J.Receipt->SetStringField(TEXT("atlas_contract"),J.NormalOutput?TEXT("RGBA16F encoded normal source, sRGB false, TC_Normalmap, no mips, clamp; runtime normal sampler reconstructs Z from RG."):TEXT("RGBA16F source, linear/sRGB false, HDR compression, no mips, clamp, row-major. PNG frames use native Baker ToFColor(true): sRGB8 RGB, linear8 alpha; HDR values may clip in PNG only."));
 FString Hash;VFXForgeSourceArt::FFailure HashError;if(!VFXForgeSourceArt::HashFile(Filename,Hash,HashError))return false;J.Receipt->SetStringField(TEXT("atlas_sha256"),Hash);
 return true;
}
bool Tick(float)
{
 if(!Active) { Ticker.Reset(); return false; } auto& J=*Active;
 if(FPlatformTime::Seconds()-J.Started>300) { Finish(false,TEXT("BAKE_TIMEOUT (300s)")); Ticker.Reset(); return false; }
 if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return true;
 if(J.Phase==0)
 {
  const float Age=J.Settings->StartSeconds+float(J.Index)*(J.Settings->DurationSeconds/float(J.Count));
  J.Component->SetSeekDelta(J.Settings->GetSeekDelta()); J.Component->SeekToDesiredAge(Age);
  auto* W=J.Scene->GetWorld(); W->TimeSeconds=Age; W->UnpausedTimeSeconds=Age; W->RealTimeSeconds=Age; W->DeltaRealTimeSeconds=J.Settings->GetSeekDelta(); W->DeltaTimeSeconds=J.Settings->GetSeekDelta();
  W->Tick(LEVELTICK_PauseTick,0); J.Component->TickComponent(J.Settings->GetSeekDelta(),LEVELTICK_All,nullptr); W->SendAllEndOfFrameUpdates();
  if(auto* Manager=FNiagaraWorldManager::Get(W)) Manager->FlushComputeAndDeferredQueues(false);
  const auto Controller=J.Component->GetSystemInstanceController();
  if(!Controller.IsValid() || !Controller->GetSoloSystemInstance() || Controller->GetSoloSystemInstance()->GetAge()<Age-J.Settings->GetSeekDelta()-0.0001f) return true;
  J.Phase=1; return true; // Yield a real engine frame before drawing/readback.
 }
 if(J.Phase==1)
 {
  if(J.IsDI ? !RenderDI(J) : false) { Finish(false,TEXT("DI_BINDING_NOT_RESOLVED_AT_RUNTIME")); Ticker.Reset(); return false; }
  if(!J.IsDI)
  {
   if(J.Settings->bRenderComponentOnly)
   {
    J.Capture->ShowOnlyComponents.Empty(); J.Capture->ShowOnlyComponents.Add(J.Component);
    for(const auto& Child:J.Component->GetAttachChildren()) if(auto* Primitive=Cast<UPrimitiveComponent>(Child.Get())) J.Capture->ShowOnlyComponents.Add(Primitive);
   }
   J.Capture->CaptureScene();
  }
  // First use must settle the volume child render state at the same requested age, not consume atlas cells as warmup.
  if(J.Index==0 && ++J.CapturePasses<4) return true;
  J.Phase=2; return true;
 }
 TArray<FFloat16Color> Pixels;
 if(!J.Target->GameThread_GetRenderTargetResource()->ReadFloat16Pixels(Pixels) || Pixels.Num()!=J.FrameSize*J.FrameSize) { Finish(false,TEXT("READBACK_FAILED")); Ticker.Reset(); return false; }
 TArray<FColor> PNG; PNG.Reserve(Pixels.Num()); double Sum=0; float Min=FLT_MAX,Max=-FLT_MAX;
 for(auto& C:Pixels)
 {
  auto V=C.GetFloats(); if(!J.IsDI) { V.A=1.f-V.A; C=FFloat16Color(V); }
  if(!FMath::IsFinite(V.R)||!FMath::IsFinite(V.G)||!FMath::IsFinite(V.B)||!FMath::IsFinite(V.A)) { Finish(false,TEXT("NONFINITE_PIXELS")); Ticker.Reset(); return false; }
  Min=FMath::Min(Min,V.R); Max=FMath::Max(Max,V.R); Sum+=V.R+V.G+V.B;
  // Inverting alpha can produce a value not exactly representable in half precision.
  // Encode the same quantized value stored in the atlas, not the pre-quantized intermediate.
  PNG.Add(C.GetFloats().ToFColor(true));
 }
 J.HasSpatialVariation |= HasSpatialSignal(Pixels); // Smoke may legitimately have zero emissive RGB and a varying opacity mask.
 const int32 W=J.FrameSize*J.Settings->FramesPerDimension.X;
 for(int32 Y=0;Y<J.FrameSize;++Y) FMemory::Memcpy(J.Atlas.GetData()+(J.Index/J.Settings->FramesPerDimension.X*J.FrameSize+Y)*W+(J.Index%J.Settings->FramesPerDimension.X)*J.FrameSize,Pixels.GetData()+Y*J.FrameSize,J.FrameSize*sizeof(FFloat16Color));
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")); auto Wrapper=Module.CreateImageWrapper(EImageFormat::PNG);
 const FString File=J.Folder/FString::Printf(TEXT("%02d_Frame.png"),J.Index+1);
 if(!Wrapper->SetRaw(PNG.GetData(),PNG.Num()*sizeof(FColor),J.FrameSize,J.FrameSize,ERGBFormat::BGRA,8)) { Finish(false,TEXT("PNG_ENCODE_FAILED")); Ticker.Reset(); return false; }
 const auto& Bytes=Wrapper->GetCompressed();
 if(!ExclusiveBytes(File,Bytes.GetData(),Bytes.Num())) { Finish(false,TEXT("EXPORT_COLLISION_OR_WRITE_FAILED")); Ticker.Reset(); return false; }
 auto Row=MakeShared<FJsonObject>(); Row->SetNumberField(TEXT("index"),J.Index); Row->SetStringField(TEXT("file"),File);
 Row->SetNumberField(TEXT("requested_age"),J.Settings->StartSeconds+float(J.Index)*(J.Settings->DurationSeconds/float(J.Count)));
 if(auto C=J.Component->GetSystemInstanceController()) if(auto* SI=C->GetSoloSystemInstance()) Row->SetNumberField(TEXT("measured_simulation_age"),SI->GetAge());
 Row->SetNumberField(TEXT("red_min"),Min); Row->SetNumberField(TEXT("red_max"),Max); Row->SetNumberField(TEXT("rgb_sum"),Sum);
 J.Frames.Add(MakeShared<FJsonValueObject>(Row)); ++J.Index; J.Phase=0;
 if(J.Index==J.Count)
 {
  if(!J.HasSpatialVariation) { Finish(false,TEXT("EMPTY_OR_CONSTANT_BAKE: no atlas published; inspect capture, not art")); Ticker.Reset(); return false; }
  const bool Good=Publish(J); Finish(Good,Good?TEXT("Published create-only atlas and frames"):TEXT("ASSET_COLLISION_OR_PUBLISH_FAILED")); Ticker.Reset(); return false;
 }
 return true;
}
}

bool AllocateBakeFolder(const FString& Effect,const FString& Name,FString& Folder)
{
 if(!VFXForgeCaptureNaming::ValidName(Effect)||!VFXForgeCaptureNaming::ValidName(Name))return false;
 FString Root,Canonical;const FString Expected=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"));
 if(!IFileManager::Get().MakeDirectory(*Expected,true)||!VFXForgeSourceArt::CanonicalPath(Expected,Root)||!Root.Equals(Expected,ESearchCase::IgnoreCase))return false;
 const FString Base=Root/Effect/TEXT("Bakes");if(!IFileManager::Get().MakeDirectory(*Base,true)||!VFXForgeSourceArt::CanonicalPath(Base,Canonical)||!FPaths::IsUnderDirectory(Canonical,Root))return false;
 TArray<FString> Existing;IFileManager::Get().FindFiles(Existing,*(Base/TEXT("*")),false,true);int32 Next=1;
 for(const auto& Entry:Existing)if(Entry.Len()>3&&FChar::IsDigit(Entry[0])&&FChar::IsDigit(Entry[1])&&Entry[2]=='_')Next=FMath::Max(Next,FCString::Atoi(*Entry.Left(2))+1);
 for(int32 I=Next;I<=99;++I){const FString Candidate=Base/FString::Printf(TEXT("%02d_%s"),I,*Name);if(IFileManager::Get().DirectoryExists(*Candidate)||!IFileManager::Get().MakeDirectory(*Candidate,true))continue;const uint8 Byte=1;if(ExclusiveBytes(Candidate/TEXT(".reservation"),&Byte,1)){Folder=Candidate;return true;}}
 return false;
}
bool WriteBakeFileCreateOnly(const FString& File,const TArray64<uint8>& Bytes){return ExclusiveBytes(File,Bytes.GetData(),Bytes.Num());}
bool PublishTextureCreateOnly(const FString& Package,const FString& Folder,int32 Width,int32 Height,const TArray<FFloat16Color>& Pixels,bool NormalMap,bool Wrap,TSharedPtr<FJsonObject>& Out)
{
 if(!Package.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Package)||Width<1||Height<1||Width>1024||Height>1024||Pixels.Num()!=Width*Height)return false;
 FJob J;J.Settings=NewObject<UNiagaraBakerSettings>();J.Settings->FramesPerDimension=FIntPoint(1,1);J.FrameSize=Width;
 if(Width!=Height)return false;J.Atlas=Pixels;J.AtlasPackage=Package;J.Folder=Folder;J.NormalOutput=NormalMap;J.WrapOutput=Wrap;J.Receipt=MakeShared<FJsonObject>();const bool Good=Publish(J);Out=J.Receipt;
 Out->SetStringField(TEXT("atlas_contract"),FString::Printf(TEXT("RGBA16F source, sRGB false, %s, no mips, %s. Native source data, not PNG preview bytes; normal sampler reconstructs runtime Z from RG when using Normalmap."),NormalMap?TEXT("TC_Normalmap encoded vector"):TEXT("TC_HDR linear mask"),Wrap?TEXT("Wrap for native Sprite SubUV last-to-first blending"):TEXT("Clamp")));return Good;
}
bool BeginSmallBake(const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
{
 if(!IsInGameThread()) return Error(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Game thread required"));
 if(Active) return Error(Out,TEXT("BAKE_SLOT_BUSY"),Active->Id);
 if(Results.Num()>=16) return Error(Out,TEXT("BAKE_SESSION_CAPACITY"),TEXT("Results retained, no silent eviction"));
 FString Path,Atlas,Effect,Name,FluidMode,FluidEmitter; double Size=0,Output=0;
 if(In){In->TryGetStringField(TEXT("fluid_bake_mode"),FluidMode);In->TryGetStringField(TEXT("fluid_emitter_name"),FluidEmitter);}
 if((FluidMode.IsEmpty()!=FluidEmitter.IsEmpty()) || (!FluidMode.IsEmpty()&&FluidMode!=TEXT("emissive")&&FluidMode!=TEXT("occlusion")&&FluidMode!=TEXT("normals")))return Error(Out,TEXT("INVALID_FLUID_MODE"),TEXT("Optional fluid_bake_mode emissive|occlusion|normals requires exact fluid_emitter_name; both omitted preserves original Small Bake behavior."));
 if(In&&In->HasField(TEXT("excluded_emitter_names"))&&FluidMode.IsEmpty())return Error(Out,TEXT("INVALID_FLUID_MODE"),TEXT("Emitter exclusion is only supported with verified fluid mode compilation."));
 if(!In || !In->TryGetStringField(TEXT("asset_path"),Path)||!In->TryGetStringField(TEXT("atlas_asset_path"),Atlas)||!In->TryGetStringField(TEXT("effect_name"),Effect)||!In->TryGetStringField(TEXT("bake_name"),Name)||!In->TryGetNumberField(TEXT("frame_size"),Size)||!In->TryGetNumberField(TEXT("output_index"),Output)
 || !FMath::IsFinite(Size)||!FMath::IsFinite(Output)||Size<16 || Size>128 || Size!=FMath::FloorToDouble(Size)||Output<0||Output>63||Output!=FMath::FloorToDouble(Output)||!VFXForgeCaptureNaming::ValidName(Effect)||!VFXForgeCaptureNaming::ValidName(Name)||!Atlas.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Atlas)) return Error(Out,TEXT("INVALID_ARGUMENT"),TEXT("Small bake: 16..128 square pixels, explicit output index, valid new /Game package, effect/bake names."));
 if(FindPackage(nullptr,*Atlas)||FPackageName::DoesPackageExist(Atlas)||IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(Atlas,FPackageName::GetAssetPackageExtension()))) return Error(Out,TEXT("ASSET_EXISTS"),Atlas);
 auto* Source=LoadObject<UNiagaraSystem>(nullptr,*Path); TSharedPtr<FJsonObject> Authored;
 if(!Source || !ReadSettings(*Source,Authored)) return Error(Out,TEXT("SOURCE_SETTINGS_REQUIRED"),Path);
 if(Source->HasOutstandingCompilationRequests(true)) return Error(Out,TEXT("COMPILE_PENDING"),Path);
 TArray<UNiagaraScript*> Scripts={Source->GetSystemSpawnScript(),Source->GetSystemUpdateScript()};
 for(const auto& H:Source->GetEmitterHandles()) if(const auto* Data=H.GetInstance().GetEmitterData()) Data->GetScripts(Scripts,true,false);
 for(const auto* Script:Scripts) if(Script)
 {
  const auto Status=Script->GetLastCompileStatus();
  if(Status!=ENiagaraScriptCompileStatus::NCS_UpToDate && Status!=ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings && Status!=ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings) return Error(Out,TEXT("COMPILE_NOT_CURRENT"),Script->GetPathName());
 }
 auto* S=Source->GetBakerSettings(); if(!Timing(*S)->GetBoolField(TEXT("valid")) || !S->CameraSettings.IsValidIndex(S->CurrentCameraIndex)||!S->Outputs.IsValidIndex(int32(Output))||S->FramesPerDimension.X*S->FramesPerDimension.Y>64) return Error(Out,TEXT("SMALL_BAKE_LIMIT"),TEXT("Valid camera/timing, <=64 frames and authored output required"));
 const int32 Quality=FNiagaraPlatformSet::GetQualityLevel(); const auto* NiagaraSettings=GetDefault<UNiagaraSettings>();
 if(!S->BakeQualityLevel.IsNone() && (!NiagaraSettings->QualityLevels.IsValidIndex(Quality)||FName(NiagaraSettings->QualityLevels[Quality].ToString())!=S->BakeQualityLevel)) return Error(Out,TEXT("BAKE_QUALITY_MISMATCH"),TEXT("Configure the lab runtime Niagara quality to the authored BakeQualityLevel. Adapter will not mutate a global quality override."));
 auto* O=Cast<UNiagaraBakerOutputTexture2D>(S->Outputs[int32(Output)]); if(!O) return Error(Out,TEXT("UNSUPPORTED_OUTPUT"),TEXT("Only Texture2D"));
 const FString Binding=O->SourceBinding.SourceName.ToString(); const bool IsDI=Binding.StartsWith(TEXT("EmitterDI."));
 if(!IsDI && !O->SourceBinding.SourceName.IsNone() && Binding!=TEXT("SceneCaptureSource.SCS_SceneColorHDR")) return Error(Out,TEXT("UNSUPPORTED_BINDING"),Binding);
 FString Root,Canonical; const FString Expected=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"));
 if(!IFileManager::Get().MakeDirectory(*Expected,true)||!VFXForgeSourceArt::CanonicalPath(Expected,Root)||!Root.Equals(Expected,ESearchCase::IgnoreCase)) return Error(Out,TEXT("UNSAFE_ROOT"),Expected);
 const FString Base=Root/Effect/TEXT("Bakes"); if(!IFileManager::Get().MakeDirectory(*Base,true)||!VFXForgeSourceArt::CanonicalPath(Base,Canonical)||!FPaths::IsUnderDirectory(Canonical,Root)) return Error(Out,TEXT("UNSAFE_ROOT"),Base);
 FString Folder; TArray<FString> Existing; IFileManager::Get().FindFiles(Existing,*(Base/TEXT("*")),false,true); int32 Next=1;
 for(const auto& Entry:Existing) if(Entry.Len()>3 && FChar::IsDigit(Entry[0]) && FChar::IsDigit(Entry[1]) && Entry[2]=='_') Next=FMath::Max(Next,FCString::Atoi(*Entry.Left(2))+1);
 for(int32 I=Next;I<=99;++I) { const FString Candidate=Base/FString::Printf(TEXT("%02d_%s"),I,*Name); if(IFileManager::Get().DirectoryExists(*Candidate)) continue; if(!IFileManager::Get().MakeDirectory(*Candidate,true)) continue; const FString Lock=Candidate/TEXT(".reservation"); const uint8 Byte=1; if(ExclusiveBytes(Lock,&Byte,1)) {Folder=Candidate;break;} }
 if(Folder.IsEmpty()) return Error(Out,TEXT("BAKE_ALLOCATION_FAILED"),Base);
 Active=MakeUnique<FJob>(); auto& J=*Active; J.Id=FGuid::NewGuid().ToString(EGuidFormats::Digits); J.Folder=Folder; J.AtlasPackage=Atlas; J.FrameSize=int32(Size); J.Count=S->FramesPerDimension.X*S->FramesPerDimension.Y; J.Binding=Binding; J.IsDI=IsDI; J.Started=FPlatformTime::Seconds();
 J.Copy=DuplicateObject<UNiagaraSystem>(Source,GetTransientPackage()); J.Copy->AddToRoot(); J.Settings=J.Copy->GetBakerSettings();
 const TArray<TSharedPtr<FJsonValue>>* Excluded=nullptr;
 if(In->TryGetArrayField(TEXT("excluded_emitter_names"),Excluded))for(const auto& Item:*Excluded){const FString Exclude=Item->AsString();int32 Matches=0;for(auto& H:J.Copy->GetEmitterHandles())if(H.GetName().ToString()==Exclude){H.SetIsEnabled(false,*J.Copy,false);++Matches;}if(Matches!=1){Active.Reset();return Error(Out,TEXT("EXCLUDED_EMITTER_NOT_UNIQUE"),Exclude);}}
 TSharedPtr<FJsonObject> FluidProof;
 if(!FluidMode.IsEmpty()&&!ConfigureFluidMode(*J.Copy,FluidEmitter,FluidMode,FluidProof)){Active.Reset();Error(Out,TEXT("FLUID_STATIC_CONTRACT_REFUSED"),TEXT("Verified stock Fluids module/static RI contract or compile health not met. Source unchanged; reserved output folder retained."));if(FluidProof.IsValid())Out->SetObjectField(TEXT("diagnostic"),FluidProof);return false;}
 J.Scene=MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetEditor(true).SetCreatePhysicsScene(false));
 J.Component=NewObject<UNiagaraComponent>(); J.Component->SetAllowScalability(false); J.Component->SetAsset(J.Copy); J.Component->SetForceSolo(true); J.Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge); J.Component->SetCanRenderWhileSeeking(true); J.Component->SetMaxSimTime(0); J.Scene->AddComponent(J.Component,FTransform::Identity); J.Component->Activate(true);
 J.Target=NewObject<UTextureRenderTarget2D>(); J.Target->AddToRoot(); J.Target->ClearColor=FLinearColor::Transparent; J.Target->TargetGamma=1; J.Target->InitCustomFormat(J.FrameSize,J.FrameSize,PF_FloatRGBA,false); J.Target->UpdateResourceImmediate(true);
 if(!IsDI)
 {
  J.Capture=NewObject<USceneCaptureComponent2D>(); J.Capture->AddToRoot(); J.Capture->bCaptureEveryFrame=false; J.Capture->bCaptureOnMovement=false; J.Capture->TextureTarget=J.Target; J.Capture->CaptureSource=SCS_SceneColorHDR;
  const auto& Camera=S->GetCurrentCamera(); J.Capture->ProjectionType=Camera.IsOrthographic()?ECameraProjectionMode::Orthographic:ECameraProjectionMode::Perspective; J.Capture->FOVAngle=Camera.FOV; J.Capture->OrthoWidth=Camera.OrthoWidth;
  const FMatrix Axis(FPlane(0,0,1,0),FPlane(1,0,0,0),FPlane(0,1,0,0),FPlane(0,0,0,1)); const FMatrix M=Axis*S->GetViewportMatrix().Inverse()*FRotationTranslationMatrix(S->GetCameraRotation(),S->GetCameraLocation());
  J.Capture->SetWorldLocationAndRotation(M.GetOrigin(),M.Rotator()); J.Capture->bUseCustomProjectionMatrix=true; J.Capture->CustomProjectionMatrix=S->GetProjectionMatrix();
  if(S->bRenderComponentOnly) {J.Capture->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList; J.Capture->ShowOnlyComponents.Add(J.Component);}
  J.Capture->RegisterComponentWithWorld(J.Scene->GetWorld());
 }
 J.Atlas.SetNumZeroed(J.Count*J.FrameSize*J.FrameSize); J.Receipt=MakeShared<FJsonObject>(); J.Receipt->SetStringField(TEXT("job_id"),J.Id); J.Receipt->SetStringField(TEXT("state"),TEXT("running")); J.Receipt->SetBoolField(TEXT("success"),true); J.Receipt->SetStringField(TEXT("folder"),Folder); J.Receipt->SetObjectField(TEXT("source_settings"),Authored); J.Receipt->SetStringField(TEXT("adapter"),TEXT("Forge bounded public native simulation/render APIs; not private RenderBaker")); J.Receipt->SetNumberField(TEXT("frame_size"),Size);
 if(FluidProof.IsValid())J.Receipt->SetObjectField(TEXT("fluid_mode"),FluidProof);
 if(Excluded)J.Receipt->SetArrayField(TEXT("excluded_emitter_names"),*Excluded);
 FString SourceFile=FPackageName::LongPackageNameToFilename(Source->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension()),SourceHash;VFXForgeSourceArt::FFailure HashError;
 if(VFXForgeSourceArt::HashFile(SourceFile,SourceHash,HashError))J.Receipt->SetStringField(TEXT("source_package_sha256"),SourceHash);
 TArray<TSharedPtr<FJsonValue>> Seeds;for(const auto& H:Source->GetEmitterHandles())if(const auto* D=H.GetInstance().GetEmitterData()){auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("emitter"),H.GetName().ToString());Row->SetBoolField(TEXT("determinism"),D->bDeterminism);Row->SetNumberField(TEXT("seed"),D->RandomSeed);Seeds.Add(MakeShared<FJsonValueObject>(Row));}J.Receipt->SetArrayField(TEXT("emitter_randomness"),Seeds);
 if(!VFXForgeCaptureNaming::SaveJson(Folder/TEXT("bake.receipt.json"),J.Receipt.ToSharedRef())) {Active.Reset();return Error(Out,TEXT("INITIAL_RECEIPT_SAVE_FAILED"),Folder);}
 Out=J.Receipt; if(!ExitHook.IsValid()) ExitHook=FCoreDelegates::OnEnginePreExit.AddLambda([](){ if(Active) Finish(false,TEXT("EDITOR_EXIT")); if(Ticker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Ticker); Ticker.Reset(); });
 Ticker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick)); return true;
}
bool PollSmallBake(const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
{
 FString Id; if(!In||!In->TryGetStringField(TEXT("job_id"),Id)) return Error(Out,TEXT("INVALID_ARGUMENT"),TEXT("job_id required"));
 if(Active && Active->Id==Id) { Out=MakeShared<FJsonObject>(*Active->Receipt); Out->SetNumberField(TEXT("completed_frames"),Active->Index); return true; }
 if(auto* R=Results.Find(Id)) {Out=*R;return true;} return Error(Out,TEXT("BAKE_JOB_NOT_FOUND"),Id);
}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ObjectTools.h"
#include "Tests/VFXForgeTestProjectGuard.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakeFileProtection,"VFXForge.Niagara.Baker.ExportCreateOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakeFileProtection::RunTest(const FString&)
{
 const FString Dir=FPaths::ProjectSavedDir()/TEXT("Automation/ForgeBaker")/FGuid::NewGuid().ToString(EGuidFormats::Digits);
 IFileManager::Get().MakeDirectory(*Dir,true); const FString File=Dir/TEXT("Sentinel.bin"); const uint8 First=17,Second=99;
 TestTrue(TEXT("Initial create"),VFXForgeNiagaraBaker::ExclusiveBytes(File,&First,1));
 TestFalse(TEXT("Overwrite refused"),VFXForgeNiagaraBaker::ExclusiveBytes(File,&Second,1));
 TArray<uint8> Data; TestTrue(TEXT("Read preserved"),FFileHelper::LoadFileToArray(Data,*File)); TestTrue(TEXT("Byte untouched"),Data.Num()==1&&Data[0]==First);
 IFileManager::Get().Delete(*File); IFileManager::Get().DeleteDirectory(*Dir,false,false); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakeAssetProtection,"VFXForge.Niagara.Baker.AssetCreateOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakeAssetProtection::RunTest(const FString&)
{
 const FString Package=TEXT("/Game/ForgeBakerTests/InMemory/")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 auto* P=CreatePackage(*Package); P->SetDirtyFlag(false);
 auto In=MakeShared<FJsonObject>(); In->SetStringField(TEXT("asset_path"),TEXT("/Missing/NoLoad")); In->SetStringField(TEXT("atlas_asset_path"),Package);
 In->SetStringField(TEXT("effect_name"),TEXT("Unit")); In->SetStringField(TEXT("bake_name"),TEXT("Unit")); In->SetNumberField(TEXT("frame_size"),64); In->SetNumberField(TEXT("output_index"),0);
 TSharedPtr<FJsonObject> Out; TestFalse(TEXT("Existing memory package refused before loading source"),VFXForgeNiagaraBaker::BeginSmallBake(In,Out));
 TestEqual(TEXT("Explicit collision"),Out->GetStringField(TEXT("error_code")),FString(TEXT("ASSET_EXISTS"))); TestFalse(TEXT("Package clean"),P->IsDirty()); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakeCleanup,"VFXForge.Niagara.Baker.CaptureCleanup",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakeCleanup::RunTest(const FString&)
{
 VFXForgeNiagaraBaker::FJob Job; Job.Capture=NewObject<USceneCaptureComponent2D>(); Job.Capture->AddToRoot();
 TWeakObjectPtr<USceneCaptureComponent2D> Capture=Job.Capture;
 Job.ReleaseRuntime(); Job.ReleaseRuntime();
 TestNull(TEXT("Capture pointer cleared after unroot-before-destroy"),Job.Capture);
 TestFalse(TEXT("Destroyed capture is not retained"),Capture.IsValid()); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakePublicationMetadata,"VFXForge.Niagara.Baker.PublicationMetadata",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakePublicationMetadata::RunTest(const FString&)
{
 const FString Name=TEXT("/Game/ForgeBakerTests/InMemory/T_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 auto* P=CreatePackage(*Name); P->SetPackageFlags(PKG_NewlyCreated); P->MarkPackageDirty();
 const FString File=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Name,FPackageName::GetAssetPackageExtension()));
 VFXForgeNiagaraBaker::MarkPublishedPackage(*P,File);
 TestFalse(TEXT("Not an unsaved new package"),P->HasAnyPackageFlags(PKG_NewlyCreated)); TestTrue(TEXT("Mounted actual content path"),P->GetLoadedPath().IsMountedPath());
 TestEqual(TEXT("Real destination, not staging"),FPaths::ConvertRelativePathToFull(P->GetLoadedPath().GetLocalFullPath()),File); TestFalse(TEXT("Clean after publish"),P->IsDirty()); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakePublicationLifecycle,"VFXForge.BakerFixture.PublicationLifecycle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakePublicationLifecycle::RunTest(const FString&)
{
 if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this)) return false;
 const FString Name=TEXT("/Game/ForgeBakerTests/PublicationProbe/T_PublicationProbe");
 const FString File=FPackageName::LongPackageNameToFilename(Name,FPackageName::GetAssetPackageExtension());
 if(FindPackage(nullptr,*Name)||IFileManager::Get().FileExists(*File)) {AddError(TEXT("Publication probe already exists; no overwrite"));return false;}
 VFXForgeNiagaraBaker::FJob Job; Job.AtlasPackage=Name; Job.FrameSize=16; Job.Settings=NewObject<UNiagaraBakerSettings>(); Job.Settings->FramesPerDimension=FIntPoint(1,1);
 Job.Folder=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/SmallBake/PublicationProbe"); IFileManager::Get().MakeDirectory(*Job.Folder,true);
 Job.Atlas.Init(FFloat16Color(FLinearColor(.125f,.5f,.875f,.5f)),256); Job.Receipt=MakeShared<FJsonObject>();
 if(!TestTrue(TEXT("Actual staged create-only publication"),VFXForgeNiagaraBaker::Publish(Job))) return false;
 auto* T=FindObject<UTexture2D>(nullptr,*(Name+TEXT(".T_PublicationProbe"))); if(!TestNotNull(TEXT("Published texture"),T)) return false;
 TestTrue(TEXT("Actual file exists"),IFileManager::Get().FileExists(*File)); TestFalse(TEXT("Normal saved package flag"),T->GetPackage()->HasAnyPackageFlags(PKG_NewlyCreated));
 TArray64<uint8> Bytes; if(TestTrue(TEXT("Colored source decodes"),T->Source.GetMipData(Bytes,0))&&Bytes.Num()>=sizeof(FFloat16Color))
 {
  const auto C=reinterpret_cast<const FFloat16Color*>(Bytes.GetData())->GetFloats(); TestEqual(TEXT("R"),C.R,.125f); TestEqual(TEXT("G"),C.G,.5f); TestEqual(TEXT("B"),C.B,.875f); TestEqual(TEXT("Alpha"),C.A,.5f);
 }
 const int32 Deleted=ObjectTools::ForceDeleteObjects({T},false);
 TestEqual(TEXT("Native delete reports one"),Deleted,1); TestFalse(TEXT("Native delete actually removes its file"),IFileManager::Get().FileExists(*File)); return true;
}
#endif
