#include "SourceArt/VFXForgeSourceArtFlipbook.h"
#include "Dom/JsonObject.h"
#include "XmlFile.h"
#include "HAL/FileManager.h"
#include <limits>
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace VFXForgeSourceArt
{
static bool RejectFlipbook(FFailure& Error,const TCHAR* Code,const FString& Detail)
{
 Error={Code,Detail};return false;
}
static bool ReadInteger(const FJsonObject& Json,const TCHAR* Key,int32 Min,int32 Max,int32& Out)
{
 double Value=0;
 if(!Json.TryGetNumberField(Key,Value)||!FMath::IsFinite(Value)||Value<Min||Value>Max||Value!=FMath::FloorToDouble(Value))return false;
 Out=int32(Value);return true;
}
static bool Identifier(const FString& Value)
{
 if(Value.IsEmpty()||Value.Len()>128)return false;
 for(TCHAR C:Value)if(!FChar::IsAlnum(C)&&C!=TEXT('_'))return false;
 return true;
}
double FFlipbookContract::Sample(int32 Index) const
{
 const int32 Samples=Frames-(LastBlack?1:0);
 if(Index<0||Index>=Samples||Samples<2)return std::numeric_limits<double>::quiet_NaN();
 const double T=double(Index)/double(Samples-1);
 // p>1 places more samples close to the beginning, including both endpoints.
 return Start+(End-Start)*FMath::Pow(T,Power);
}
bool ReadFlipbookContract(const FJsonObject& Json,FFlipbookContract& C,FFailure& Error)
{
 Error={};C={};FString Kind,Space,Channels,Order;
 if(Json.HasField(TEXT("playback"))&&(!Json.TryGetStringField(TEXT("playback"),C.Playback)||(C.Playback!=TEXT("animated")&&C.Playback!=TEXT("random_static"))))return RejectFlipbook(Error,TEXT("FLIPBOOK_PLAYBACK_INVALID"),TEXT("animated or random_static"));
 const TSharedPtr<FJsonObject>* Layout=nullptr;const TSharedPtr<FJsonObject>* Timing=nullptr;
 const TSharedPtr<FJsonObject>* Frame=nullptr;
 if(!Json.TryGetStringField(TEXT("kind"),Kind)||Kind!=TEXT("flipbook")
  ||!Json.TryGetStringField(TEXT("graph"),C.Graph)||!Identifier(C.Graph)
  ||!Json.TryGetStringField(TEXT("color_space"),Space)||Space!=TEXT("linear")
  ||!Json.TryGetStringField(TEXT("channels"),Channels)||Channels!=TEXT("R=mask")
  ||!Json.TryGetObjectField(TEXT("layout"),Layout)||!Json.TryGetObjectField(TEXT("timing"),Timing)
  ||!Json.TryGetObjectField(TEXT("frame"),Frame))return RejectFlipbook(Error,TEXT("FLIPBOOK_CONTRACT_INVALID"),TEXT("Explicit graph, linear R=mask, layout, timing and frame required"));
 if(!ReadInteger(**Layout,TEXT("frame_count"),2,256,C.Frames)
  ||!ReadInteger(**Layout,TEXT("columns"),1,256,C.Columns)||!ReadInteger(**Layout,TEXT("rows"),1,256,C.Rows)
  ||C.Columns*C.Rows!=C.Frames||!(*Layout)->TryGetStringField(TEXT("order"),Order)||Order!=TEXT("row_major_top_left")
  ||!ReadInteger(**Layout,TEXT("padding_pixels"),0,64,C.Padding)
  ||!(*Layout)->TryGetBoolField(TEXT("last_frame_black"),C.LastBlack))return RejectFlipbook(Error,TEXT("FLIPBOOK_LAYOUT_INVALID"),TEXT("Exact full row-major grid, explicit padding and last_frame_black required"));
 if(!ReadInteger(**Frame,TEXT("width"),1,8192,C.FrameWidth)||!ReadInteger(**Frame,TEXT("height"),1,8192,C.FrameHeight)
  ||!ReadInteger(**Frame,TEXT("bit_depth"),8,16,C.BitDepth)||(C.BitDepth!=8&&C.BitDepth!=16)
  ||C.AtlasWidth()>8192||C.AtlasHeight()>8192
  ||int64(C.AtlasWidth())*C.AtlasHeight()*(C.BitDepth/8)>128ll*1024*1024)return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_INVALID"),TEXT("G8/G16 frames; padded atlas <=8192 per axis and128MiB decoded"));
 if(!(*Timing)->TryGetStringField(TEXT("parameter"),C.Parameter)||!Identifier(C.Parameter)
  ||!(*Timing)->TryGetNumberField(TEXT("start"),C.Start)||!FMath::IsFinite(C.Start)
  ||!(*Timing)->TryGetNumberField(TEXT("end"),C.End)||!FMath::IsFinite(C.End)||C.End<=C.Start||!FMath::IsFinite(C.End-C.Start)
  ||!(*Timing)->TryGetStringField(TEXT("sampling"),C.Sampling)
  ||!(*Timing)->TryGetNumberField(TEXT("power"),C.Power)||!FMath::IsFinite(C.Power)
  ||(C.Sampling!=TEXT("linear")&&C.Sampling!=TEXT("front_loaded"))
  ||(C.Sampling==TEXT("linear")&&C.Power!=1)
  ||(C.Sampling==TEXT("front_loaded")&&(C.Power<=1||C.Power>8))
  ||C.Frames-(C.LastBlack?1:0)<2)return RejectFlipbook(Error,TEXT("FLIPBOOK_TIMING_INVALID"),TEXT("Inclusive endpoints; linear power1 or front_loaded power(1,8]; at least2 sampled frames"));
 return true;
}
static FString XmlValue(const FXmlNode* Node,const TCHAR* Name)
{
 const auto* Child=Node?Node->FindChildNode(Name):nullptr;
 return Child?Child->GetAttribute(TEXT("v")):FString();
}
bool ValidateFlipbookParameter(const FString& Source,const FFlipbookContract& C,FFailure& Error)
{
 Error={};
 if(IFileManager::Get().FileSize(*Source)<0||IFileManager::Get().FileSize(*Source)>16*1024*1024)return RejectFlipbook(Error,TEXT("FLIPBOOK_SOURCE_LIMIT"),Source);
 FXmlFile Xml(Source);
 if(!Xml.IsValid())return RejectFlipbook(Error,TEXT("FLIPBOOK_SOURCE_INVALID"),Xml.GetLastError());
 TArray<const FXmlNode*> Pending={Xml.GetRootNode()};const FXmlNode* Graph=nullptr;
 int32 Count=0;
 while(Pending.Num())
 {
  const auto* Node=Pending.Pop(EAllowShrinking::No);
  if(!Node||++Count>200000)return RejectFlipbook(Error,TEXT("FLIPBOOK_SOURCE_LIMIT"),TEXT("XML node budget"));
  if(Node->GetTag()==TEXT("graph")&&XmlValue(Node,TEXT("identifier"))==C.Graph)
  {
   if(Graph)return RejectFlipbook(Error,TEXT("FLIPBOOK_GRAPH_AMBIGUOUS"),C.Graph);
   Graph=Node;
  }
  for(const auto* Child:Node->GetChildrenNodes())Pending.Add(Child);
 }
 if(!Graph)return RejectFlipbook(Error,TEXT("FLIPBOOK_GRAPH_MISSING"),C.Graph);
 const auto* Inputs=Graph->FindChildNode(TEXT("paraminputs"));int32 Matches=0;
 if(Inputs)for(const auto* Input:Inputs->GetChildrenNodes())if(Input->GetTag()==TEXT("paraminput")&&XmlValue(Input,TEXT("identifier"))==C.Parameter)
 {
  ++Matches;
  if(XmlValue(Input,TEXT("type"))!=TEXT("256"))return RejectFlipbook(Error,TEXT("FLIPBOOK_PARAMETER_TYPE"),TEXT("Time sweep requires exposed float1"));
 }
 if(Matches!=1)return RejectFlipbook(Error,TEXT("FLIPBOOK_PARAMETER_NOT_EXPOSED"),C.Graph+TEXT(".")+C.Parameter);
 return true;
}
bool PackFlipbookFrames(const TArray<FString>& Frames,const FFlipbookContract& C,const FString& Atlas,FFailure& Error)
{
 Error={};
 if(C.Frames<2||C.Frames>256||C.Columns<1||C.Columns>256||C.Rows<1||C.Rows>256||C.Columns*C.Rows!=C.Frames||C.FrameWidth<1||C.FrameWidth>8192||C.FrameHeight<1||C.FrameHeight>8192||C.Padding<0||C.Padding>64||(C.BitDepth!=8&&C.BitDepth!=16)||C.AtlasWidth()>8192||C.AtlasHeight()>8192)
  return RejectFlipbook(Error,TEXT("FLIPBOOK_CONTRACT_INVALID"),TEXT("Invalid pack geometry"));
 const int64 PixelBytes=C.BitDepth/8,Total=int64(C.AtlasWidth())*C.AtlasHeight()*PixelBytes;
 if(Total<=0||Total>128ll*1024*1024)return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_INVALID"),TEXT("Decoded atlas budget"));
 if(Frames.Num()!=C.Frames-(C.LastBlack?1:0))return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_COUNT"),TEXT("Exact frame file count required"));
 if(IFileManager::Get().FileExists(*Atlas))return RejectFlipbook(Error,TEXT("FLIPBOOK_ATLAS_EXISTS"),Atlas);
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 TArray64<uint8> Pixels;Pixels.SetNumZeroed(Total);
 for(int32 I=0;I<Frames.Num();++I)
 {
  const int64 Size=IFileManager::Get().FileSize(*Frames[I]);
  if(Size<33||Size>128ll*1024*1024)return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_MISSING"),Frames[I]);
  TArray<uint8> Encoded;if(!FFileHelper::LoadFileToArray(Encoded,*Frames[I]))return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_MISSING"),Frames[I]);
  static const uint8 Magic[]={137,80,78,71,13,10,26,10};
  if(FMemory::Memcmp(Encoded.GetData(),Magic,8)||Encoded[24]!=C.BitDepth||Encoded[25]!=0)return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_FORMAT"),Frames[I]);
  auto Image=Module.CreateImageWrapper(EImageFormat::PNG);TArray64<uint8> Raw;
  if(!Image->SetCompressed(Encoded.GetData(),Encoded.Num())||Image->GetWidth()!=C.FrameWidth||Image->GetHeight()!=C.FrameHeight||!Image->GetRaw(ERGBFormat::Gray,C.BitDepth,Raw)||Raw.Num()!=int64(C.FrameWidth)*C.FrameHeight*PixelBytes)
   return RejectFlipbook(Error,TEXT("FLIPBOOK_FRAME_SIZE"),Frames[I]);
  const int32 X=(I%C.Columns)*C.CellWidth()+C.Padding,Y=(I/C.Columns)*C.CellHeight()+C.Padding;
  // Edge extrusion: the consumer must map each cell to its inner frame rect.
  for(int32 DY=-C.Padding;DY<C.FrameHeight+C.Padding;++DY)for(int32 DX=-C.Padding;DX<C.FrameWidth+C.Padding;++DX)
  {
   const int64 Src=(int64(FMath::Clamp(DY,0,C.FrameHeight-1))*C.FrameWidth+FMath::Clamp(DX,0,C.FrameWidth-1))*PixelBytes;
   const int64 Dst=(int64(Y+DY)*C.AtlasWidth()+X+DX)*PixelBytes;
   FMemory::Memcpy(Pixels.GetData()+Dst,Raw.GetData()+Src,PixelBytes);
  }
 }
 auto Output=Module.CreateImageWrapper(EImageFormat::PNG);
 if(!Output->SetRaw(Pixels.GetData(),Pixels.Num(),C.AtlasWidth(),C.AtlasHeight(),ERGBFormat::Gray,C.BitDepth))return RejectFlipbook(Error,TEXT("FLIPBOOK_ENCODE_FAILED"),Atlas);
 // Exclusive writer refuses races; no replacement of an approved bake.
 TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*Atlas,FILEWRITE_NoReplaceExisting));
 if(!Writer)return RejectFlipbook(Error,TEXT("FLIPBOOK_ATLAS_CREATE_FAILED"),Atlas);
 const auto& Bytes=Output->GetCompressed();Writer->Serialize(const_cast<uint8*>(Bytes.GetData()),Bytes.Num());Writer->Close();
 if(Writer->IsError())return RejectFlipbook(Error,TEXT("FLIPBOOK_ATLAS_WRITE_FAILED"),Atlas);
 return true;
}
bool StageFlipbookExport(const FString& Source,const FString& Root,const FProfile& Profile,const FString& Allowlist,const FString& Stage,const FFlipbookContract& C,double Timeout,FFlipbookExport& R,FFailure& Error)
{
 R={};Error={};
 if(IsInGameThread())return RejectFlipbook(Error,TEXT("EXPORT_WORKER_REQUIRED"),TEXT("Headless sweep belongs on worker"));
 if(!Identifier(C.Graph)||!Identifier(C.Parameter)||C.Frames<2||C.Frames>256||C.Columns<1||C.Columns>256||C.Rows<1||C.Rows>256||C.Columns*C.Rows!=C.Frames||C.FrameWidth<1||C.FrameWidth>8192||C.FrameHeight<1||C.FrameHeight>8192||C.Padding<0||C.Padding>64||(C.BitDepth!=8&&C.BitDepth!=16)||C.AtlasWidth()>8192||C.AtlasHeight()>8192||int64(C.AtlasWidth())*C.AtlasHeight()*(C.BitDepth/8)>128ll*1024*1024||!FMath::IsFinite(C.Sample(0))||!FMath::IsFinite(C.Sample(C.Frames-(C.LastBlack?2:1))))return RejectFlipbook(Error,TEXT("FLIPBOOK_CONTRACT_INVALID"),TEXT("Validated contract required"));
 for(const FString* Path:{&Source,&Stage,&Profile.StandardPackages})if(Path->Contains(TEXT("\""))||Path->Contains(TEXT("\r"))||Path->Contains(TEXT("\n")))return RejectFlipbook(Error,TEXT("EXPORT_PATH_INVALID"),*Path);
 if(!ValidateFlipbookParameter(Source,C,Error)||!Snapshot(Source,Root,Profile,R.Cook.Dependencies,Error))return false;
 TArray<FWarningApproval> Rules;if(!ReadAllowlist(Allowlist,Rules,Error))return false;
 FString ActualRoot,Parent,ActualStage;
 if(!CanonicalPath(Root,ActualRoot)||!CanonicalPath(FPaths::GetPath(Stage),Parent)||!Parent.StartsWith(ActualRoot+TEXT("/"),ESearchCase::IgnoreCase))return RejectFlipbook(Error,TEXT("STAGING_OUTSIDE_ROOT"),Stage);
 if(IFileManager::Get().DirectoryExists(*Stage)||IFileManager::Get().FileExists(*Stage))return RejectFlipbook(Error,TEXT("STAGING_EXISTS"),Stage);
 if(!IFileManager::Get().MakeDirectory(*Stage,false)||!CanonicalPath(Stage,ActualStage)||!ActualStage.StartsWith(ActualRoot+TEXT("/"),ESearchCase::IgnoreCase))return RejectFlipbook(Error,TEXT("STAGING_CREATE_FAILED"),Stage);
 auto Receipt=[&](const FString& Name,FExportReceipt& Item)
 {
  FFailure SaveError;
  if(!SaveExportReceipt(ActualStage/Name,Item,SaveError)){Error=SaveError;return false;}return true;
 };
 auto& Cook=R.Cook;Cook.Source=Source;Cook.StartedUtc=FDateTime::UtcNow().ToIso8601();Cook.RunId=TEXT("01_Cook");
 const FString Args=TEXT("--inputs \"")+Source+TEXT("\" --alias \"sbs://")+Profile.StandardPackages+TEXT("\" --output-path \"")+ActualStage+TEXT("\" --size-limit ")+LexToString(FMath::CeilLogTwo(FMath::Max(C.FrameWidth,C.FrameHeight)));
 bool CookOK=RunCLI(Profile.Cooker,Args,ActualStage,Timeout,Cook.Cooker,Error)&&AcceptDiagnostics(TEXT("cooker"),Cook.Cooker,Rules,Cook.Rejected,Error)&&VerifySnapshot(Cook.Dependencies,Error);
 Cook.Validated=CookOK;Cook.Failure=Error;if(!Receipt(TEXT("01_Cook.receipt.json"),Cook)||!CookOK)return false;
 const FString Archive=ActualStage/(FPaths::GetBaseFilename(Source)+TEXT(".sbsar"));
 if(!IFileManager::Get().FileExists(*Archive))return RejectFlipbook(Error,TEXT("COOK_OUTPUT_MISSING"),Archive);
 TArray<FString> Files;
 for(int32 I=0;I<C.Frames-(C.LastBlack?1:0);++I)
 {
  FExportReceipt Frame;Frame.Source=Source;Frame.Dependencies=Cook.Dependencies;Frame.StartedUtc=FDateTime::UtcNow().ToIso8601();
  Frame.RunId=FString::Printf(TEXT("%02d_Frame"),I+2);const double Sample=C.Sample(I);R.Samples.Add(Sample);
  const FString Render=TEXT("render --inputs \"")+Archive+TEXT("\" --input-graph \"")+C.Graph+TEXT("\" --set-value \"")+C.Parameter+TEXT("@")+FString::Printf(TEXT("%.17g"),Sample)+TEXT("\" --output-path \"")+ActualStage+TEXT("\" --output-name ")+Frame.RunId+TEXT(" --output-format png --output-bit-depth ")+LexToString(C.BitDepth)+TEXT(" --no-report");
  Frame.StagedImage=ActualStage/(Frame.RunId+TEXT(".png"));
  bool OK=RunCLI(Profile.Renderer,Render,ActualStage,Timeout,Frame.Renderer,Error)&&AcceptDiagnostics(TEXT("renderer"),Frame.Renderer,Rules,Frame.Rejected,Error)&&VerifySnapshot(Cook.Dependencies,Error)&&HashFile(Frame.StagedImage,Frame.PublishedSHA256,Error);
  if(OK)
  {
   TArray<uint8> Bytes;TArray64<uint8> Raw;auto PNG=FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
   const int64 Size=IFileManager::Get().FileSize(*Frame.StagedImage);
   OK=Size>=33&&Size<=128ll*1024*1024&&FFileHelper::LoadFileToArray(Bytes,*Frame.StagedImage)&&Bytes[24]==C.BitDepth&&Bytes[25]==0&&PNG->SetCompressed(Bytes.GetData(),Bytes.Num())&&PNG->GetWidth()==C.FrameWidth&&PNG->GetHeight()==C.FrameHeight&&PNG->GetRaw(ERGBFormat::Gray,C.BitDepth,Raw)&&Raw.Num()==int64(C.FrameWidth)*C.FrameHeight*(C.BitDepth/8);
   if(!OK)Error={TEXT("FLIPBOOK_FRAME_CONTRACT"),Frame.StagedImage};
  }
  Frame.Validated=OK;Frame.Failure=Error;R.Frames.Add(Frame);
  if(!Receipt(Frame.RunId+TEXT(".receipt.json"),R.Frames.Last())||!OK)return false;
  Files.Add(Frame.StagedImage);
 }
 R.Atlas=ActualStage/TEXT("01_Atlas.png");
 if(!PackFlipbookFrames(Files,C,R.Atlas,Error)||!VerifySnapshot(Cook.Dependencies,Error)||!HashFile(R.Atlas,R.AtlasSHA256,Error))return false;
 auto Summary=MakeShared<FJsonObject>();Summary->SetBoolField(TEXT("validated"),true);Summary->SetStringField(TEXT("atlas"),R.Atlas);Summary->SetStringField(TEXT("atlas_sha256"),R.AtlasSHA256);Summary->SetStringField(TEXT("playback"),C.Playback);
 Summary->SetNumberField(TEXT("columns"),C.Columns);Summary->SetNumberField(TEXT("rows"),C.Rows);Summary->SetNumberField(TEXT("bit_depth"),C.BitDepth);Summary->SetNumberField(TEXT("padding_pixels"),C.Padding);
 TArray<TSharedPtr<FJsonValue>> Values;for(double Value:R.Samples)Values.Add(MakeShared<FJsonValueNumber>(Value));Summary->SetArrayField(TEXT("parameter_samples"),Values);
 FString Text;if(!FJsonSerializer::Serialize(Summary,TJsonWriterFactory<>::Create(&Text))||!FFileHelper::SaveStringToFile(Text,*(ActualStage/TEXT("01_Atlas.receipt.json")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_NoReplaceExisting))return RejectFlipbook(Error,TEXT("RECEIPT_SAVE_FAILED"),ActualStage);
 R.Validated=true;return true;
}
}
