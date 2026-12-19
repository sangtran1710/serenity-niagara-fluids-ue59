#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeTestProjectGuard.h"
#include "VFXForgeCaptureNaming.h"
#include "Engine/Texture2D.h"
#include "UObject/Package.h"
#include "ImageCore.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "VFXForgeNiagaraFluids.h"

// Explicit lab integration proof: read source pixels, never GPU/compression-inferred alpha.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsSourceChannels,"VFXForge.FluidsFixture.SourceChannels",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsSourceChannels::RunTest(const FString&)
{
 if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this)) return false;
 const FString Root=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/FluidsPipeline/04_EpicPixels");
 IFileManager::Get().MakeDirectory(*Root,true);
 const TArray<FString> Paths={
 TEXT("/Game/NiagaraExamples/Textures/Sprites/T_ExplosionRoil_EOO_Loop"),
 TEXT("/Game/NiagaraExamples/Textures/Sprites/T_ExplosionRoil_Normals_Loop"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/T_ExplosionRoil_EOO_Loop"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/T_ExplosionRoil_Normals_Loop"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/NS_ExplosionRoil_BakedAtlas_Emissive"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/NS_ExplosionRoil_BakedAtlas_Occlusion"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/NS_ExplosionRoil_BakedAtlas_Alpha"),
 TEXT("/Game/NiagaraExamples/Utilities/SpriteGeneration/ExplosionRoil/NS_ExplosionRoil_BakedAtlas_Normals")};
 TArray<TSharedPtr<FJsonValue>> Records; auto& Wrapper=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 for(int32 Index=0;Index<Paths.Num();++Index)
 {
  auto* T=LoadObject<UTexture2D>(nullptr,*Paths[Index]); if(!TestNotNull(*Paths[Index],T)) return false;
  FImage Image; if(!TestTrue(TEXT("Native source mip decode"),T->Source.GetMipImage(Image,0))) return false;
  auto R=MakeShared<FJsonObject>(); R->SetStringField(TEXT("asset"),Paths[Index]); R->SetNumberField(TEXT("width"),Image.SizeX); R->SetNumberField(TEXT("height"),Image.SizeY);
  R->SetNumberField(TEXT("source_format"),T->Source.GetFormat()); R->SetNumberField(TEXT("gamma_space"),int32(Image.GammaSpace)); R->SetBoolField(TEXT("srgb"),T->SRGB); R->SetNumberField(TEXT("compression"),T->CompressionSettings); R->SetBoolField(TEXT("compression_no_alpha"),T->CompressionNoAlpha);
  const int32 Step=FMath::Max(1,FMath::Max(Image.SizeX,Image.SizeY)/512); double Sum[4]={},Square[4]={}; float Min[4]={FLT_MAX,FLT_MAX,FLT_MAX,FLT_MAX},Max[4]={-FLT_MAX,-FLT_MAX,-FLT_MAX,-FLT_MAX}; int64 N=0;
  for(int32 Y=0;Y<Image.SizeY;Y+=Step) for(int32 X=0;X<Image.SizeX;X+=Step)
  {const auto C=Image.GetOnePixelLinear(X,Y); const float V[4]={C.R,C.G,C.B,C.A}; ++N; for(int32 K=0;K<4;++K){Sum[K]+=V[K];Square[K]+=double(V[K])*V[K];Min[K]=FMath::Min(Min[K],V[K]);Max[K]=FMath::Max(Max[K],V[K]);}}
  TArray<TSharedPtr<FJsonValue>> Channels;
  for(int32 K=0;K<4;++K)
  {
   auto C=MakeShared<FJsonObject>(); C->SetNumberField(TEXT("channel"),K); C->SetNumberField(TEXT("min"),Min[K]); C->SetNumberField(TEXT("max"),Max[K]); C->SetNumberField(TEXT("mean"),Sum[K]/N); C->SetNumberField(TEXT("variance"),Square[K]/N-FMath::Square(Sum[K]/N)); Channels.Add(MakeShared<FJsonValueObject>(C));
   FImage Preview(256,256,ERawImageFormat::BGRA8,EGammaSpace::Linear); auto* Pixels=reinterpret_cast<FColor*>(Preview.RawData.GetData());
   for(int32 Y=0;Y<256;++Y)for(int32 X=0;X<256;++X){const auto V=Image.GetOnePixelLinear(X*Image.SizeX/256,Y*Image.SizeY/256);const float A[4]={V.R,V.G,V.B,V.A};const uint8 B=uint8(FMath::Clamp(FMath::RoundToInt(A[K]*255),0,255)); Pixels[Y*256+X]=FColor(B,B,B,255);}
   TArray64<uint8> PNG; if(!Wrapper.CompressImage(PNG,EImageFormat::PNG,Preview))return false;
   const FString File=Root/FString::Printf(TEXT("%02d_%s_%c.png"),Index+1,*FPackageName::GetLongPackageAssetName(Paths[Index]),TEXT("RGBA")[K]);
   if(IFileManager::Get().FileExists(*File)){AddError(TEXT("Evidence already exists; refuse overwrite"));return false;}
   if(!FFileHelper::SaveArrayToFile(PNG,*File))return false;
  }
  R->SetNumberField(TEXT("sample_count"),N); R->SetNumberField(TEXT("sample_stride"),Step); R->SetArrayField(TEXT("channels"),Channels); Records.Add(MakeShared<FJsonValueObject>(R));
 }
 auto Out=MakeShared<FJsonObject>();Out->SetArrayField(TEXT("textures"),Records);Out->SetStringField(TEXT("scope"),TEXT("Native source decode; regular sample grid, statistics linear; preview clipped to [0,1]. Not source provenance proof."));
 return TestTrue(TEXT("Source channel receipt"),VFXForgeCaptureNaming::SaveJson(Root/TEXT("channels.receipt.json"),Out));
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeFluidsRoundtrip,"VFXForge.FluidsFixture.PackedRoundtrip",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeFluidsRoundtrip::RunTest(const FString&)
{
 if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this))return false;FString Path,Text;TSharedPtr<FJsonObject> Receipt;
 if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeFluidsReceipt="),Path)||!FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Path),FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Effects")))||!FFileHelper::LoadFileToString(Text,*Path)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Receipt)||!Receipt.IsValid()||!Receipt->GetBoolField(TEXT("success"))){AddError(TEXT("Explicit successful lab-local fluids receipt required"));return false;}
 auto Read=[](const TSharedPtr<FJsonObject>& R,const TCHAR* Role,FImage& Image,UTexture2D*& Texture){const auto A=R->GetObjectField(Role);Texture=LoadObject<UTexture2D>(nullptr,*A->GetStringField(TEXT("atlas_asset")));return Texture&&Texture->Source.GetMipImage(Image,0);};
 FImage EOO,Normals;UTexture2D* ETexture=nullptr;UTexture2D* NTexture=nullptr;
 if(!TestTrue(TEXT("Both saved atlases reopen"),Read(Receipt,TEXT("eoo"),EOO,ETexture)&&Read(Receipt,TEXT("normals"),Normals,NTexture)))return false;
 TestFalse(TEXT("EOO linear"),ETexture->SRGB);TestFalse(TEXT("Normals linear"),NTexture->SRGB);TestEqual(TEXT("EOO uncompressed"),int32(ETexture->CompressionSettings),int32(TC_HDR));TestEqual(TEXT("Normal sampler compression"),int32(NTexture->CompressionSettings),int32(TC_Normalmap));TestFalse(TEXT("Saved package state EOO"),ETexture->GetPackage()->HasAnyPackageFlags(PKG_NewlyCreated));TestFalse(TEXT("Saved package state normals"),NTexture->GetPackage()->HasAnyPackageFlags(PKG_NewlyCreated));
 TestEqual(TEXT("Native sprite loop wraps last-to-first EOO"),int32(ETexture->AddressY),int32(TA_Wrap));TestEqual(TEXT("Native sprite loop wraps last-to-first normals"),int32(NTexture->AddressY),int32(TA_Wrap));
 const int32 Size=int32(Receipt->GetNumberField(TEXT("frame_size"))),Grid=int32(Receipt->GetNumberField(TEXT("frames_x"))),Count=Grid*Grid,W=EOO.SizeX;TestEqual(TEXT("64 cells"),Count,64);TestEqual(TEXT("Atlas square"),EOO.SizeY,W);TestEqual(TEXT("Normals width"),Normals.SizeX,W);
 auto& Wrapper=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));int64 Mismatch=0,BadBlue=0,BadUnit=0;float AMin=1,AMax=0;TArray<TSharedPtr<FJsonValue>> Deltas;
 const auto& Frames=Receipt->GetArrayField(TEXT("frames"));if(!TestEqual(TEXT("Full frame export"),Frames.Num(),Count))return false;
 for(int32 I=0;I<Count;++I)
 {
  TArray<uint8> Bytes;FImage PNG;const auto F=Frames[I]->AsObject();if(!FFileHelper::LoadFileToArray(Bytes,*F->GetStringField(TEXT("file")))||!Wrapper.DecompressImage(Bytes.GetData(),Bytes.Num(),PNG)||PNG.Format!=ERawImageFormat::BGRA8){AddError(TEXT("PNG decode"));return false;}
  const auto* P=reinterpret_cast<const FColor*>(PNG.RawData.GetData());double Seam=0;
  for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X){const int32 AX=I%Grid*Size+X,AY=I/Grid*Size+Y;const auto C=EOO.GetOnePixelLinear(AX,AY),N=Normals.GetOnePixelLinear(AX,AY);Mismatch+=C.ToFColor(false)!=P[Y*Size+X];BadBlue+=C.B!=0;AMin=FMath::Min(AMin,C.A);AMax=FMath::Max(AMax,C.A);const FVector Normal((N.R-.5f)*2,(N.G-.5f)*2,(N.B-.5f)*2);BadUnit+=FMath::Abs(Normal.Length()-1)>.002;const int32 Next=(I+1)%Count;const auto Other=EOO.GetOnePixelLinear(Next%Grid*Size+X,Next/Grid*Size+Y);Seam+=FMath::Abs(C.A-Other.A);}
  auto D=MakeShared<FJsonObject>();D->SetNumberField(TEXT("index"),I);D->SetNumberField(TEXT("alpha_mae_to_next"),Seam/(Size*Size));Deltas.Add(MakeShared<FJsonValueObject>(D));
 }
 TestEqual(TEXT("All RGBA packed preview bytes match native linear conversion"),Mismatch,int64(0));TestEqual(TEXT("B exactly unused"),BadBlue,int64(0));TestEqual(TEXT("Encoded normals unit length after half precision"),BadUnit,int64(0));TestTrue(TEXT("Opacity has spatial signal"),AMax-AMin>.01f);
 auto Out=MakeShared<FJsonObject>();Out->SetNumberField(TEXT("rgba_mismatches"),Mismatch);Out->SetNumberField(TEXT("nonzero_blue_pixels"),BadBlue);Out->SetNumberField(TEXT("bad_unit_normals"),BadUnit);Out->SetNumberField(TEXT("alpha_min"),AMin);Out->SetNumberField(TEXT("alpha_max"),AMax);Out->SetArrayField(TEXT("frame_deltas"),Deltas);Out->SetStringField(TEXT("scope"),TEXT("Native fresh-process source and PNG decode; adjacent alpha differences including last-to-first, not art/performance approval."));return TestTrue(TEXT("Verification receipt"),VFXForgeCaptureNaming::SaveJson(FPaths::GetPath(Path)/TEXT("fluids.verification.json"),Out));
}
#endif
