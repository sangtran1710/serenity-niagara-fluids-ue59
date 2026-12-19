#include "VFXForgeFrameFeedback.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeReviewPng.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/FileHelper.h"
#include "Framework/Application/SlateApplication.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
bool Validate(const TSharedPtr<FJsonObject>& Capture,FString& Path,FString& Error)
{
    bool Written=false;FString Hash,Root;
    if(!Capture||!Capture->TryGetBoolField(TEXT("file_written"),Written)||!Written
        ||!Capture->TryGetStringField(TEXT("capture_path"),Path)||!Capture->TryGetStringField(TEXT("image_sha256"),Hash))
    {Error=TEXT("Capture a Frame Review image first.");return false;}
    FString Canonical;
    if(!VFXForgeSourceArt::CanonicalPath(Path,Canonical)||!VFXForgeSourceArt::CanonicalPath(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Root)
        ||!FPaths::IsUnderDirectory(Canonical,Root)||(FPaths::GetCleanFilename(Canonical)!=TEXT("frame.png")&&FPaths::GetCleanFilename(Canonical)!=TEXT("annotated.png")&&FPaths::GetCleanFilename(Canonical)!=TEXT("contact_sheet.png")))
    {Error=TEXT("Capture is outside the project capture root.");return false;}
    const int64 Size=IFileManager::Get().FileSize(*Canonical);
    FString Actual;VFXForgeSourceArt::FFailure Failure;
    if(Size<=0||Size>64*1024*1024||!VFXForgeSourceArt::HashFile(Canonical,Actual,Failure)||Actual!=Hash)
    {Error=TEXT("Captured PNG is missing, changed or exceeds the clipboard size limit. Capture again.");return false;}
    Path=Canonical;return true;
}
}

bool VFXForgeFrameFeedback::BuildText(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Text,FString& Error)
{
    Text.Reset();FString Path;if(!Validate(Capture,Path,Error))return false;
    if(!Capture->HasTypedField<EJson::Object>(TEXT("frame_review"))){Error=TEXT("Frame Review receipt required for feedback text.");return false;}
    if(Note.Len()>8192){Error=TEXT("Note is limited to 8192 characters.");return false;}
    const auto Frame=Capture->GetObjectField(TEXT("frame_review"));
    double Index=0,Age=0,Step=0;FString Asset,Component,World;
    if(!Frame->TryGetNumberField(TEXT("frame"),Index)||!Frame->TryGetNumberField(TEXT("observed_age_seconds"),Age)
        ||!Frame->TryGetNumberField(TEXT("simulation_step_seconds"),Step)||!FMath::IsFinite(Index)||!FMath::IsFinite(Age)||!FMath::IsFinite(Step)
        ||!Capture->TryGetStringField(TEXT("asset_path"),Asset)||!Capture->TryGetStringField(TEXT("component_path"),Component)||!Capture->TryGetStringField(TEXT("world_package"),World))
    {Error=TEXT("Capture receipt is incomplete; current playback state will not be substituted.");return false;}
    Text=FString::Printf(TEXT("Niagara Frame Review feedback\nAsset: %s\nComponent: %s\nWorld: %s\nCaptured frame: %.0f | system age: %.6fs | step: %.6fs\nImage: %s\nManifest: %s\nImage SHA256: %s\n\nNote:\n%s\n\nContext: last captured frame, not current playhead. Replay/temporal fidelity is unverified. Local image path is not an uploaded attachment; paste the image separately for an agent without file access.\n"),
        *Asset,*Component,*World,Index,Age,Step,*Path,*(FPaths::GetPath(Path)/TEXT("capture.json")),*Capture->GetStringField(TEXT("image_sha256")),*Note);
    return true;
}

bool VFXForgeFrameFeedback::Save(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error)
{
    FString Text;if(!BuildText(Capture,Note,Text,Error))return false;
    const FString Directory=FPaths::GetPath(Capture->GetStringField(TEXT("capture_path")));
    auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);Json->SetStringField(TEXT("note"),Note);
    Json->SetStringField(TEXT("updated_at_utc"),FDateTime::UtcNow().ToIso8601());Json->SetObjectField(TEXT("capture"),Capture);
    if(!VFXForgeCaptureNaming::SaveJson(Directory/TEXT("feedback.json"),Json)
        ||!FFileHelper::SaveStringToFile(Text,*(Directory/TEXT("feedback.txt.pending")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        ||!IFileManager::Get().Move(*(Directory/TEXT("feedback.txt")),*(Directory/TEXT("feedback.txt.pending")),true,true))
    {Error=TEXT("Could not save feedback sidecars; note remains in the panel. Check disk/write access.");return false;}
    return true;
}

bool VFXForgeFrameFeedback::BuildImagePayload(const TSharedPtr<FJsonObject>& Capture,TArray<uint8>& Png,TArray<uint8>& Dib,FString& Error)
{
    Png.Reset();Dib.Reset();FString Path;if(!Validate(Capture,Path,Error))return false;
    VFXForgeReviewPng::FDecoded Image;bool Limit=false;
    if(!VFXForgeReviewPng::Decode(Path,Image,Limit)||!FFileHelper::LoadFileToArray(Png,*Path))
    {Error=TEXT("PNG could not be decoded within clipboard limits.");return false;}
    if(Image.EncodedSHA256!=Capture->GetStringField(TEXT("image_sha256")))
    {Error=TEXT("PNG changed during clipboard read.");return false;}
    TArray<uint8> Digest;auto Crypto=IPlatformCrypto::Get().CreateContext();
    if(!Crypto||!Crypto->CalcSHA256(MakeArrayView(Png),Digest)||BytesToHex(Digest.GetData(),Digest.Num()).ToLower()!=Image.EncodedSHA256)
    {Error=TEXT("Encoded PNG changed during clipboard read.");return false;}
#if PLATFORM_WINDOWS
    // CF_DIB uses a BITMAPINFOHEADER followed by top-down BGRA pixels, without a BMP file header.
    BITMAPINFOHEADER Header={};Header.biSize=sizeof(Header);Header.biWidth=Image.Width;Header.biHeight=-Image.Height;
    Header.biPlanes=1;Header.biBitCount=32;Header.biCompression=BI_RGB;Header.biSizeImage=uint32(Image.Bgra.Num());
    Dib.SetNumUninitialized(sizeof(Header)+Image.Bgra.Num());FMemory::Memcpy(Dib.GetData(),&Header,sizeof(Header));
    FMemory::Memcpy(Dib.GetData()+sizeof(Header),Image.Bgra.GetData(),Image.Bgra.Num());
    for(int64 Offset=sizeof(Header)+3;Offset<Dib.Num();Offset+=4)Dib[Offset]=255;
    return true;
#else
    Error=TEXT("Image clipboard is currently supported on Windows only. Use the saved PNG.");return false;
#endif
}

bool VFXForgeFrameFeedback::CopyImage(const TSharedPtr<FJsonObject>& Capture,FString& Error)
{
    TArray<uint8> Png,Dib;if(!BuildImagePayload(Capture,Png,Dib,Error))return false;
#if PLATFORM_WINDOWS
    const UINT PngFormat=RegisterClipboardFormatW(L"PNG");
    if(!PngFormat){Error=TEXT("Could not register PNG clipboard format.");return false;}
    HGLOBAL PngMemory=GlobalAlloc(GMEM_MOVEABLE,Png.Num()),DibMemory=GlobalAlloc(GMEM_MOVEABLE,Dib.Num());
    auto Free=[&]{if(PngMemory)GlobalFree(PngMemory);if(DibMemory)GlobalFree(DibMemory);};
    if(!PngMemory||!DibMemory){Free();Error=TEXT("Could not allocate image clipboard memory.");return false;}
    void* PngData=GlobalLock(PngMemory);void* DibData=GlobalLock(DibMemory);
    if(!PngData||!DibData){if(PngData)GlobalUnlock(PngMemory);if(DibData)GlobalUnlock(DibMemory);Free();Error=TEXT("Could not lock clipboard memory.");return false;}
    FMemory::Memcpy(PngData,Png.GetData(),Png.Num());FMemory::Memcpy(DibData,Dib.GetData(),Dib.Num());GlobalUnlock(PngMemory);GlobalUnlock(DibMemory);
    HWND Owner=FSlateApplication::IsInitialized()?static_cast<HWND>(const_cast<void*>(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr))):nullptr;
    if(!Owner||!OpenClipboard(Owner)){Free();Error=TEXT("PNG saved, but clipboard is busy/unavailable. Retry Copy Image.");return false;}
    if(!EmptyClipboard()){CloseClipboard();Free();Error=TEXT("Could not replace clipboard; PNG is still saved.");return false;}
    bool Copied=false;
    if(SetClipboardData(PngFormat,PngMemory)){PngMemory=nullptr;Copied=true;}
    if(SetClipboardData(CF_DIB,DibMemory)){DibMemory=nullptr;Copied=true;}
    CloseClipboard();Free();
    if(!Copied)Error=TEXT("PNG saved, but image clipboard write failed. Retry Copy Image.");return Copied;
#else
    return false;
#endif
}

bool VFXForgeFrameFeedback::CopyFeedback(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error)
{
    FString Text;if(!BuildText(Capture,Note,Text,Error)||!Save(Capture,Note,Error))return false;
    FPlatformApplicationMisc::ClipboardCopy(*Text);FString Readback;FPlatformApplicationMisc::ClipboardPaste(Readback);
    if(Readback!=Text){Error=TEXT("Note saved, but text clipboard readback did not match. Retry Copy Feedback.");return false;}return true;
}
bool VFXForgeFrameFeedback::CopyPng(const FString& Path,const FString& Hash,FString& Error)
{
    auto Image=MakeShared<FJsonObject>();Image->SetBoolField(TEXT("file_written"),true);Image->SetStringField(TEXT("capture_path"),Path);Image->SetStringField(TEXT("image_sha256"),Hash);
    return CopyImage(Image,Error);
}
