#include "VFXForgeNiagaraFluids.h"
#include "VFXForgeNiagaraBaker.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

namespace VFXForgeNiagaraBaker
{
namespace
{
bool Refuse(TSharedPtr<FJsonObject>& Out,const TCHAR* Code,const FString& Detail)
{Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("detail"),Detail);return false;}
struct FInputAtlas { TSharedPtr<FJsonObject> Receipt;FImage Image;FString ReceiptHash; };
bool ReadInput(const FString& Path,const FString& Mode,FInputAtlas& Out)
{
 FString Canonical,Text;VFXForgeSourceArt::FFailure Failure;
 if(!VFXForgeSourceArt::CanonicalPath(Path,Canonical)||!FPaths::IsUnderDirectory(Canonical,FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Effects")))||!FFileHelper::LoadFileToString(Text,*Canonical)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Out.Receipt)||!Out.Receipt.IsValid())return false;
 bool Success=false;FString State,Asset,Hash;
 if(!Out.Receipt->TryGetBoolField(TEXT("success"),Success)||!Success||!Out.Receipt->TryGetStringField(TEXT("state"),State)||State!=TEXT("finished")||!Out.Receipt->TryGetStringField(TEXT("atlas_asset"),Asset)||!Out.Receipt->TryGetStringField(TEXT("atlas_sha256"),Hash))return false;
 double Size=0;FString SourceHash;const TSharedPtr<FJsonObject>* Settings=nullptr;const TArray<TSharedPtr<FJsonValue>>* Seeds=nullptr;
 if(!Out.Receipt->TryGetNumberField(TEXT("frame_size"),Size)||!FMath::IsFinite(Size)||Size<16||Size>128||Size!=FMath::FloorToDouble(Size)||!Out.Receipt->TryGetStringField(TEXT("source_package_sha256"),SourceHash)||SourceHash.Len()!=64||!Out.Receipt->TryGetObjectField(TEXT("source_settings"),Settings)||!Out.Receipt->TryGetArrayField(TEXT("emitter_randomness"),Seeds))return false;
 double X=0,Y=0,Duration=0;if(!(*Settings)->TryGetNumberField(TEXT("frames_x"),X)||!(*Settings)->TryGetNumberField(TEXT("frames_y"),Y)||!(*Settings)->TryGetNumberField(TEXT("duration_seconds"),Duration)||!FMath::IsFinite(Duration)||Duration<=0||X<2||Y<2||X*Y>64)return false;
 const TSharedPtr<FJsonObject>* ModeProof=nullptr;FString ActualMode;
 if(!Out.Receipt->TryGetObjectField(TEXT("fluid_mode"),ModeProof)||!(*ModeProof)->TryGetStringField(TEXT("mode"),ActualMode)||ActualMode!=Mode)return false;
 auto* Texture=LoadObject<UTexture2D>(nullptr,*Asset);if(!Texture||Texture->GetOutermost()->IsDirty()||!Texture->Source.GetMipImage(Out.Image,0))return false;
 if(Out.Image.SizeX!=int32(X)*int32(Size)||Out.Image.SizeY!=int32(Y)*int32(Size))return false;
 FString ActualHash;const FString File=FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
 return VFXForgeSourceArt::HashFile(File,ActualHash,Failure)&&Hash==ActualHash&&VFXForgeSourceArt::HashFile(Canonical,Out.ReceiptHash,Failure);
}
bool PackLoop(const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
{
 if(!IsInGameThread())return Refuse(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Game thread required"));
 const double Started=FPlatformTime::Seconds();FString EPath,OPath,NPath,EOO,Normals,Effect,Name;
 if(!In||!In->TryGetStringField(TEXT("emissive_receipt_path"),EPath)||!In->TryGetStringField(TEXT("occlusion_receipt_path"),OPath)||!In->TryGetStringField(TEXT("normals_receipt_path"),NPath)||!In->TryGetStringField(TEXT("eoo_asset_path"),EOO)||!In->TryGetStringField(TEXT("normals_asset_path"),Normals)||!In->TryGetStringField(TEXT("effect_name"),Effect)||!In->TryGetStringField(TEXT("bake_name"),Name)||EOO==Normals)return Refuse(Out,TEXT("INVALID_ARGUMENT"),TEXT("Three successful native Fluids receipts and two distinct new packages required"));
 for(const auto& Package:{EOO,Normals})if(!Package.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Package)||FindPackage(nullptr,*Package)||FPackageName::DoesPackageExist(Package)||IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension())))return Refuse(Out,TEXT("INVALID_OR_EXISTING_ASSET"),Package);
 FInputAtlas E,O,N;if(!ReadInput(EPath,TEXT("emissive"),E)||!ReadInput(OPath,TEXT("occlusion"),O)||!ReadInput(NPath,TEXT("normals"),N))return Refuse(Out,TEXT("FLUID_RECEIPT_OR_ATLAS_INVALID"),TEXT("Finished matching-mode receipts, clean saved textures, exact atlas SHA256 and lab-local canonical receipt paths required"));
 const int32 Size=int32(E.Receipt->GetNumberField(TEXT("frame_size"))),W=E.Image.SizeX,H=E.Image.SizeY;
 if(Size<16||Size>128||W!=H||W>1024||W%Size||O.Image.SizeX!=W||O.Image.SizeY!=H||N.Image.SizeX!=W||N.Image.SizeY!=H)return Refuse(Out,TEXT("ATLAS_CONTRACT_MISMATCH"),TEXT("Equal square small atlases required"));
 const int32 Grid=W/Size,Count=Grid*Grid;if(Count<4||Count>64||Count%2)return Refuse(Out,TEXT("GRID_CONTRACT_MISMATCH"),TEXT("Even square atlas, 4..64 cells"));
 auto Serialize=[](const TSharedPtr<FJsonObject>& R,const TCHAR* Field){FString Text;auto Writer=TJsonWriterFactory<>::Create(&Text);FJsonSerializer::Serialize(R->GetObjectField(Field).ToSharedRef(),Writer);return Text;};
 for(const auto* Other:{&O,&N})if(E.Receipt->GetStringField(TEXT("source_package_sha256"))!=Other->Receipt->GetStringField(TEXT("source_package_sha256"))||Serialize(E.Receipt,TEXT("source_settings"))!=Serialize(Other->Receipt,TEXT("source_settings"))||Other->Receipt->GetNumberField(TEXT("frame_size"))!=Size)return Refuse(Out,TEXT("BAKE_SOURCE_MISMATCH"),TEXT("Same saved source SHA, camera/timing/output settings and cell size required across modes"));
 const TArray<TSharedPtr<FJsonValue>>* Excluded=nullptr;if(!E.Receipt->TryGetArrayField(TEXT("excluded_emitter_names"),Excluded)||Excluded->Num()==0)return Refuse(Out,TEXT("OPACITY_BACKGROUND_UNPROVEN"),TEXT("Emissive bake must explicitly exclude its opaque background; alpha supplies opacity"));
 TArray<FFloat16Color> RawEOO,RawNormals,LoopEOO,LoopNormals;RawEOO.SetNum(W*H);RawNormals.SetNum(W*H);LoopEOO.SetNum(W*H);LoopNormals.SetNum(W*H);
 float AMin=1,AMax=0;
 for(int32 Y=0;Y<H;++Y)for(int32 X=0;X<W;++X){const auto A=E.Image.GetOnePixelLinear(X,Y),B=O.Image.GetOnePixelLinear(X,Y),C=N.Image.GetOnePixelLinear(X,Y);if(!FMath::IsFinite(A.R)||!FMath::IsFinite(A.A)||!FMath::IsFinite(B.R)||!FMath::IsFinite(C.R)||!FMath::IsFinite(C.G)||!FMath::IsFinite(C.B))return Refuse(Out,TEXT("NONFINITE_SOURCE"),TEXT("Invalid source pixels"));RawEOO[Y*W+X]=FFloat16Color(VFXForgeNiagaraFluids::Pack(A.R,B.R,A.A));RawNormals[Y*W+X]=FFloat16Color(C);AMin=FMath::Min(AMin,A.A);AMax=FMath::Max(AMax,A.A);}
 if(AMax-AMin<.001f)return Refuse(Out,TEXT("OPACITY_CONSTANT"),TEXT("No publish: source alpha is constant"));
 for(int32 I=0;I<Count;++I){const int32 Shift=(I+Count/2)%Count;const float Weight=VFXForgeNiagaraFluids::LoopWeight(I,Count);for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X){const int32 A=(Shift/Grid*Size+Y)*W+Shift%Grid*Size+X,B=(I/Grid*Size+Y)*W+I%Grid*Size+X;LoopEOO[B]=FFloat16Color(FMath::Lerp(RawEOO[A].GetFloats(),RawEOO[B].GetFloats(),Weight));LoopNormals[B]=FFloat16Color(VFXForgeNiagaraFluids::NormalizeEncoded(FMath::Lerp(RawNormals[A].GetFloats(),RawNormals[B].GetFloats(),Weight)));}}
 FString Folder;if(!AllocateBakeFolder(Effect,Name,Folder))return Refuse(Out,TEXT("OUTPUT_ALLOCATION_FAILED"),Effect);
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("folder"),Folder);Out->SetStringField(TEXT("state"),TEXT("publishing"));Out->SetStringField(TEXT("recovery"),TEXT("Create-only: if partial, keep receipt and manually remove only its newly-created assets/files after review. Existing assets never overwritten."));
 Out->SetStringField(TEXT("emissive_receipt_sha256"),E.ReceiptHash);Out->SetStringField(TEXT("occlusion_receipt_sha256"),O.ReceiptHash);Out->SetStringField(TEXT("normals_receipt_sha256"),N.ReceiptHash);Out->SetObjectField(TEXT("source_settings"),E.Receipt->GetObjectField(TEXT("source_settings")));Out->SetArrayField(TEXT("emitter_randomness"),E.Receipt->GetArrayField(TEXT("emitter_randomness")));Out->SetStringField(TEXT("source_package_sha256"),E.Receipt->GetStringField(TEXT("source_package_sha256")));
 Out->SetStringField(TEXT("emissive_receipt_path"),EPath);Out->SetStringField(TEXT("occlusion_receipt_path"),OPath);Out->SetStringField(TEXT("normals_receipt_path"),NPath);Out->SetStringField(TEXT("png_encoding"),TEXT("Packed mask previews: RGBA8 linear, ToFColor(false); not the sRGB RGB encoding of native raw Baker frame previews."));
 const FString Receipt=Folder/TEXT("fluids.receipt.json");if(!VFXForgeCaptureNaming::SaveJson(Receipt,Out.ToSharedRef()))return false;
 TSharedPtr<FJsonObject> EProof,NProof;bool Good=PublishTextureCreateOnly(EOO,Folder,W,H,LoopEOO,false,true,EProof);if(EProof.IsValid())Out->SetObjectField(TEXT("eoo"),EProof);
 if(Good)Good=PublishTextureCreateOnly(Normals,Folder,W,H,LoopNormals,true,true,NProof);if(NProof.IsValid())Out->SetObjectField(TEXT("normals"),NProof);
 auto& Wrapper=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));TArray<TSharedPtr<FJsonValue>> Frames;
 for(int32 I=0;Good&&I<Count;++I){FImage Frame(Size,Size,ERawImageFormat::BGRA8,EGammaSpace::Linear);auto* P=reinterpret_cast<FColor*>(Frame.RawData.GetData());for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X)P[Y*Size+X]=LoopEOO[(I/Grid*Size+Y)*W+I%Grid*Size+X].GetFloats().ToFColor(false);TArray64<uint8> Bytes;const FString File=Folder/FString::Printf(TEXT("%02d_PackedEOO.png"),I+1);Good=Wrapper.CompressImage(Bytes,EImageFormat::PNG,Frame)&&WriteBakeFileCreateOnly(File,Bytes);auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("file"),File);Row->SetNumberField(TEXT("index"),I);Row->SetNumberField(TEXT("crossfade_weight"),VFXForgeNiagaraFluids::LoopWeight(I,Count));Frames.Add(MakeShared<FJsonValueObject>(Row));}
 Out->SetArrayField(TEXT("frames"),Frames);Out->SetNumberField(TEXT("frames_x"),Grid);Out->SetNumberField(TEXT("frames_y"),Grid);Out->SetNumberField(TEXT("frame_size"),Size);Out->SetNumberField(TEXT("duration_seconds"),E.Receipt->GetObjectField(TEXT("source_settings"))->GetNumberField(TEXT("duration_seconds")));Out->SetStringField(TEXT("packing"),TEXT("R=clamp(emissive.R), G=clamp(occlusion.R), B=0, A=clamp(emissive capture alpha); linear RGBA16F EOO; separate encoded unit normals TC_Normalmap."));Out->SetStringField(TEXT("loop"),TEXT("Epic inspected half-count offset + cell-constant smoothstep crossfade; normalized signed RGB for normals. No invented endpoint duplication."));Out->SetNumberField(TEXT("elapsed_seconds"),FPlatformTime::Seconds()-Started);Out->SetBoolField(TEXT("success"),Good);Out->SetStringField(TEXT("state"),Good?TEXT("finished"):TEXT("partial_publish_failed"));Out->SetStringField(TEXT("receipt"),Receipt);
 const bool Saved=VFXForgeCaptureNaming::SaveJson(Receipt,Out.ToSharedRef());if(!Saved){Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("state"),TEXT("receipt_save_failed"));}return Good&&Saved;
}
}
void RegisterFluids(FVFXForgeToolRegistry& Registry)
{
 FVFXForgeToolDefinition D;D.ToolsetName=TEXT("Niagara");D.Name=TEXT("pack_niagara_fluids_loop");D.Description=TEXT("Create-only small EOO + encoded normal loop from three verified same-source native Fluids bake receipts. R/G/A contract follows inspected Epic material, half-count smoothstep follows inspected utility. No source edits, no manifest flipbook implementation, no ReviewLab publish.");D.InputSchema=MakeShared<FJsonObject>();D.InputSchema->SetStringField(TEXT("type"),TEXT("object"));D.InputSchema->SetBoolField(TEXT("additionalProperties"),false);auto Properties=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Required;
 for(const TCHAR* K:{TEXT("emissive_receipt_path"),TEXT("occlusion_receipt_path"),TEXT("normals_receipt_path"),TEXT("eoo_asset_path"),TEXT("normals_asset_path"),TEXT("effect_name"),TEXT("bake_name")}){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("string"));Properties->SetObjectField(K,P);Required.Add(MakeShared<FJsonValueString>(K));}
 D.InputSchema->SetObjectField(TEXT("properties"),Properties);D.InputSchema->SetArrayField(TEXT("required"),Required);D.Execute=FVFXForgeToolExecute::CreateStatic(&PackLoop);FString Error;Registry.RegisterTool(D,Error);
}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakeSignal,"VFXForge.Niagara.Baker.ChannelSignal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakeSignal::RunTest(const FString&){TArray<FFloat16Color> Pixels={FFloat16Color(FLinearColor(0,0,0,0)),FFloat16Color(FLinearColor(0,0,0,1))};TestTrue(TEXT("Alpha-only smoke is valid spatial data"),VFXForgeNiagaraBaker::HasSpatialSignal(Pixels));Pixels[1]=Pixels[0];TestFalse(TEXT("Fully constant data still refused"),VFXForgeNiagaraBaker::HasSpatialSignal(Pixels));return true;}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsPack,"VFXForge.Niagara.Fluids.ChannelPacking",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsPack::RunTest(const FString&){const auto C=VFXForgeNiagaraFluids::Pack(.25f,.75f,.5f);TestEqual(TEXT("R emission"),C.R,.25f);TestEqual(TEXT("G occlusion"),C.G,.75f);TestEqual(TEXT("B unused, not opacity"),C.B,0.f);TestEqual(TEXT("A opacity"),C.A,.5f);const auto D=VFXForgeNiagaraFluids::Pack(-1,2,-1);TestEqual(TEXT("Saturate"),D,FLinearColor(0,1,0,0));return true;}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsLoop,"VFXForge.Niagara.Fluids.LoopWeights",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsLoop::RunTest(const FString&){TestEqual(TEXT("First uses shifted half"),VFXForgeNiagaraFluids::LoopWeight(0,64),0.f);TestEqual(TEXT("Quarter blends half"),VFXForgeNiagaraFluids::LoopWeight(16,64),.5f);TestEqual(TEXT("Last uses shifted previous cell"),VFXForgeNiagaraFluids::LoopWeight(63,64),0.f);TestTrue(TEXT("Middle near original"),VFXForgeNiagaraFluids::LoopWeight(32,64)>.99f);return true;}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsNormals,"VFXForge.Niagara.Fluids.NormalNormalization",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsNormals::RunTest(const FString&){const auto C=VFXForgeNiagaraFluids::NormalizeEncoded(FLinearColor(.75f,.75f,.75f,0));const FVector N((C.R-.5f)*2,(C.G-.5f)*2,(C.B-.5f)*2);TestTrue(TEXT("Signed normal unit length"),FMath::IsNearlyEqual(N.Length(),1.,.00001));TestEqual(TEXT("Neutral zero fallback"),VFXForgeNiagaraFluids::NormalizeEncoded(FLinearColor(.5,.5,.5,0)),FLinearColor(.5,.5,1,1));return true;}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsReject,"VFXForge.Niagara.Fluids.InvalidInput",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsReject::RunTest(const FString&){TSharedPtr<FJsonObject> Out;TestFalse(TEXT("Missing inputs refuse before mutation"),VFXForgeNiagaraBaker::PackLoop(MakeShared<FJsonObject>(),Out));TestEqual(TEXT("Reason"),Out->GetStringField(TEXT("error_code")),FString(TEXT("INVALID_ARGUMENT")));return true;}
#endif
