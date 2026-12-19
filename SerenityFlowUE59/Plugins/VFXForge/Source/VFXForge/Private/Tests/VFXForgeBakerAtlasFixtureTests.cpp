#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Engine/Texture2D.h"
#include "UObject/Package.h"
#include "ImageCore.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeTestProjectGuard.h"

// Explicit integration fixture, not included in the generic regression prefix.
// Reopens the actual saved atlas in a fresh process and checks every PNG against every RGBA16F cell.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakerAtlasFixture,"VFXForge.BakerFixture.AtlasRoundtrip",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeBakerAtlasFixture::RunTest(const FString&)
{
 if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this)) return false;
 FString ReceiptPath;
 if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeBakeReceipt="),ReceiptPath)) { AddError(TEXT("Explicit -ForgeBakeReceipt required")); return false; }
 FString Text; TSharedPtr<FJsonObject> R;
 if(!FFileHelper::LoadFileToString(Text,*ReceiptPath)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),R)||!R.IsValid()||!R->GetBoolField(TEXT("success"))) { AddError(TEXT("Successful bake receipt required"));return false; }
 auto* T=LoadObject<UTexture2D>(nullptr,*R->GetStringField(TEXT("atlas_asset")));
 if(!TestNotNull(TEXT("Saved atlas reopens"),T)) return false;
 TestFalse(TEXT("Persisted atlas is not an unsaved new package"),T->GetPackage()->HasAnyPackageFlags(PKG_NewlyCreated));
 const int32 Size=int32(R->GetNumberField(TEXT("frame_size"))),W=int32(R->GetNumberField(TEXT("atlas_width"))),H=int32(R->GetNumberField(TEXT("atlas_height")));
 TestEqual(TEXT("Width"),T->Source.GetSizeX(),int64(W)); TestEqual(TEXT("Height"),T->Source.GetSizeY(),int64(H));
 TestEqual(TEXT("Native half-float source"),T->Source.GetFormat(),TSF_RGBA16F); TestFalse(TEXT("Linear"),T->SRGB);
 TestEqual(TEXT("Uncompressed HDR preserves channels"),int32(T->CompressionSettings),int32(TC_HDR)); TestEqual(TEXT("No cell bleed mips"),int32(T->MipGenSettings),int32(TMGS_NoMipmaps));
 TArray64<uint8> Source; if(!T->Source.GetMipData(Source,0)||Source.Num()!=int64(W)*H*sizeof(FFloat16Color)) {AddError(TEXT("Source decode failed"));return false;}
 const auto* Pixels=reinterpret_cast<const FFloat16Color*>(Source.GetData());
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 int64 Mismatches=0,ChannelMismatches[4]={0,0,0,0}; int32 ByteError[4]={0,0,0,0}; int32 Nonconstant=0,ZeroFrames=0; TArray<TSharedPtr<FJsonValue>> Stats;
 const auto& Frames=R->GetArrayField(TEXT("frames")); TestEqual(TEXT("Full 64-cell contract"),Frames.Num(),64);
 float Min[4]={FLT_MAX,FLT_MAX,FLT_MAX,FLT_MAX},Max[4]={-FLT_MAX,-FLT_MAX,-FLT_MAX,-FLT_MAX};
 for(int32 I=0;I<Frames.Num();++I)
 {
  TArray<uint8> Encoded; FImage Image; const auto F=Frames[I]->AsObject();
  if(!FFileHelper::LoadFileToArray(Encoded,*F->GetStringField(TEXT("file")))||!Module.DecompressImage(Encoded.GetData(),Encoded.Num(),Image)) {AddError(TEXT("PNG decode failed"));return false;}
  TestEqual(TEXT("Frame width"),Image.SizeX,Size); TestEqual(TEXT("Frame height"),Image.SizeY,Size); TestEqual(TEXT("RGBA8 PNG"),Image.Format,ERawImageFormat::BGRA8);
  if(Image.SizeX!=Size||Image.SizeY!=Size||Image.Format!=ERawImageFormat::BGRA8) return false;
  const auto* PNG=reinterpret_cast<const FColor*>(Image.RawData.GetData()); float RedMin=FLT_MAX,RedMax=-FLT_MAX; double Energy=0;
  for(int32 Y=0;Y<Size;++Y) for(int32 X=0;X<Size;++X)
  {
   const int32 AX=I%(W/Size)*Size+X, AY=I/(W/Size)*Size+Y;
   const FLinearColor C=Pixels[AY*W+AX].GetFloats(); const FColor Expected=C.ToFColor(true);
   const FColor Actual=PNG[Y*Size+X]; Mismatches += Expected!=Actual;
   const int32 E[4]={Expected.R,Expected.G,Expected.B,Expected.A},A[4]={Actual.R,Actual.G,Actual.B,Actual.A};
   for(int32 Channel=0;Channel<4;++Channel) {ChannelMismatches[Channel]+=E[Channel]!=A[Channel];ByteError[Channel]=FMath::Max(ByteError[Channel],FMath::Abs(E[Channel]-A[Channel]));}
   const float Values[4]={C.R,C.G,C.B,C.A}; for(int32 Channel=0;Channel<4;++Channel) {Min[Channel]=FMath::Min(Min[Channel],Values[Channel]);Max[Channel]=FMath::Max(Max[Channel],Values[Channel]);}
   RedMin=FMath::Min(RedMin,C.R); RedMax=FMath::Max(RedMax,C.R); Energy+=C.R+C.G+C.B;
  }
  Nonconstant+=RedMax-RedMin>0.00001f; ZeroFrames+=Energy==0;
  auto S=MakeShared<FJsonObject>(); S->SetNumberField(TEXT("index"),I); S->SetNumberField(TEXT("red_min"),RedMin); S->SetNumberField(TEXT("red_max"),RedMax); S->SetNumberField(TEXT("rgb_sum"),Energy); Stats.Add(MakeShared<FJsonValueObject>(S));
 }
 TestEqual(TEXT("All 64 cells and RGBA bytes match exported native sRGB8 conversion"),Mismatches,int64(0));
 TestEqual(TEXT("No blank first-frame transport leak"),ZeroFrames,0); TestEqual(TEXT("Every authored volume frame has spatial content"),Nonconstant,64);
 auto Proof=MakeShared<FJsonObject>(); Proof->SetNumberField(TEXT("pixel_mismatches"),Mismatches); Proof->SetNumberField(TEXT("nonconstant_frames"),Nonconstant); Proof->SetNumberField(TEXT("zero_frames"),ZeroFrames); Proof->SetArrayField(TEXT("frames"),Stats);
 TArray<TSharedPtr<FJsonValue>> Channels;
 for(int32 I=0;I<4;++I) {auto C=MakeShared<FJsonObject>(); C->SetNumberField(TEXT("channel"),I); C->SetNumberField(TEXT("min"),Min[I]); C->SetNumberField(TEXT("max"),Max[I]); C->SetNumberField(TEXT("mismatch_count"),ChannelMismatches[I]); C->SetNumberField(TEXT("max_byte_error"),ByteError[I]); Channels.Add(MakeShared<FJsonValueObject>(C));}
 Proof->SetArrayField(TEXT("rgba_source_range"),Channels); Proof->SetStringField(TEXT("source_format"),TEXT("RGBA16F linear; PNG ToFColor(true), RGB sRGB8/alpha linear8"));
 TestTrue(TEXT("Verification receipt"),VFXForgeCaptureNaming::SaveJson(FPaths::GetPath(ReceiptPath)/TEXT("atlas.verification.json"),Proof));
 return true;
}
#endif
