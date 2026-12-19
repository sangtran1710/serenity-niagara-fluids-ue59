#pragma once
#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "IPlatformCrypto.h"
namespace VFXForgeReviewPng
{
struct FDecoded { int32 Width=0,Height=0,InputBitDepth=0;int64 EncodedBytes=0;TArray64<uint8> Bgra;FString EncodedSHA256; };
inline bool Decode(const FString& Path,FDecoded& Out,bool& LimitExceeded,int64 RemainingPixels=16777216)
{
 Out={};TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));if(!Reader)return false;
 const int64 Size=Reader->TotalSize();if(Size>64*1024*1024){LimitExceeded=true;return false;}if(Size<=0)return false;
 Out.EncodedBytes=Size;TArray<uint8> Compressed;Compressed.SetNumUninitialized(int32(Size));Reader->Serialize(Compressed.GetData(),Size);if(Reader->IsError())return false;
 TArray<uint8> Digest;auto Crypto=IPlatformCrypto::Get().CreateContext();if(!Crypto||!Crypto->CalcSHA256(MakeArrayView(Compressed),Digest)||Digest.Num()!=32)return false;Out.EncodedSHA256=BytesToHex(Digest.GetData(),Digest.Num()).ToLower();
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));auto Image=Module.CreateImageWrapper(EImageFormat::PNG);if(!Image||!Image->SetCompressed(Compressed.GetData(),Compressed.Num()))return false;
 const int64 Width=Image->GetWidth(),Height=Image->GetHeight();if(Width<=0||Height<=0||Width>16777216||Height>16777216||Width*Height>16777216||Width*Height>RemainingPixels){LimitExceeded=true;return false;}
 Out.Width=int32(Width);Out.Height=int32(Height);Out.InputBitDepth=Image->GetBitDepth();
 return Image->GetRaw(ERGBFormat::BGRA,8,Out.Bgra)&&Out.Bgra.Num()==int64(Out.Width)*Out.Height*4;
}
}
