#include "VFXForgeFrameReviewBook.h"
#include "VFXForgeFrameFeedback.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeReviewPng.h"
#include "VFXForgeViewportImageUtils.h"
#include "Misc/FileHelper.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace VFXForgeFrameReviewBook
{
namespace
{
bool Check(const FEntry& E,FString& Error)
{
    FString Text;if(!VFXForgeFrameFeedback::BuildText(E.Capture,E.Note,Text,Error))return false;
    if(E.Marks.Num()>32){Error=TEXT("Maximum 32 annotations per bookmark.");return false;}
    for(const auto& M:E.Marks)if(uint8(M.Shape)>2||!FMath::IsFinite(M.A.X)||!FMath::IsFinite(M.A.Y)||!FMath::IsFinite(M.B.X)||!FMath::IsFinite(M.B.Y)
        ||M.A.X<0||M.A.X>1||M.A.Y<0||M.A.Y>1||M.B.X<0||M.B.X>1||M.B.Y<0||M.B.Y>1)
    {Error=TEXT("Invalid normalized annotation coordinates/type.");return false;}return true;
}
bool Owned(const FString& Path)
{
    if(FPaths::GetCleanFilename(Path)!=TEXT("review.json"))return false;
    FString P,R;if(!VFXForgeSourceArt::CanonicalPath(Path,P))
    {
        // A new manifest has no file handle yet: validate its existing canonical parent.
        FString Parent;if(IFileManager::Get().FileExists(*Path)||!VFXForgeSourceArt::CanonicalPath(FPaths::GetPath(Path),Parent))return false;P=Parent/TEXT("review.json");
    }
    return VFXForgeSourceArt::CanonicalPath(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),R)&&FPaths::IsUnderDirectory(P,R);
}
TSharedRef<FJsonObject> Json(const FBook& Book)
{
    auto O=MakeShared<FJsonObject>();O->SetNumberField(TEXT("schema_version"),1);TArray<TSharedPtr<FJsonValue>> Entries;
    for(const auto& E:Book.Entries)
    {
        auto J=MakeShared<FJsonObject>();J->SetObjectField(TEXT("capture"),E.Capture);J->SetStringField(TEXT("note"),E.Note);TArray<TSharedPtr<FJsonValue>> Marks;
        for(const auto& M:E.Marks){auto A=MakeShared<FJsonObject>();A->SetNumberField(TEXT("shape"),uint8(M.Shape));A->SetNumberField(TEXT("ax"),M.A.X);A->SetNumberField(TEXT("ay"),M.A.Y);A->SetNumberField(TEXT("bx"),M.B.X);A->SetNumberField(TEXT("by"),M.B.Y);Marks.Add(MakeShared<FJsonValueObject>(A));}
        J->SetArrayField(TEXT("annotations"),Marks);Entries.Add(MakeShared<FJsonValueObject>(J));
    }
    O->SetArrayField(TEXT("bookmarks"),Entries);O->SetStringField(TEXT("annotation_coordinates"),TEXT("normalized original image, top-left origin; labels are 1-based per bookmark"));return O;
}
void Digit(TArray<FColor>& Pixels,int32 W,int32 H,int32 X,int32 Y,const FString& Text,int32 Scale=2)
{
    static const char* G[]={"111101101101111","010110010010111","111001111100111","111001111001111","101101111001001","111100111001111","111100111101111","111001010010010","111101111101111","111101111001111","111100110100100"};
    for(TCHAR C:Text){int32 Glyph=C=='F'?10:int32(C-'0');if(Glyph>=0&&Glyph<=10)for(int32 y=0;y<5;++y)for(int32 x=0;x<3;++x)for(int32 sy=0;sy<Scale;++sy)for(int32 sx=0;sx<Scale;++sx)
    {int32 px=X+x*Scale+sx,py=Y+y*Scale+sy;if(px>=0&&px<W&&py>=0&&py<H)Pixels[py*W+px]=G[Glyph][y*3+x]=='1'?FColor::White:FColor::Black;}X+=4*Scale;}
}
void Line(TArray<FColor>& P,int32 W,int32 H,FVector2D A,FVector2D B)
{
    const int32 Steps=FMath::Max(1,FMath::CeilToInt(FMath::Max(FMath::Abs(B.X-A.X),FMath::Abs(B.Y-A.Y))));
    for(int32 i=0;i<=Steps;++i){auto Q=FMath::Lerp(A,B,double(i)/Steps);int32 X=FMath::RoundToInt(Q.X),Y=FMath::RoundToInt(Q.Y);
        for(int32 dy=-1;dy<=1;++dy)for(int32 dx=-1;dx<=1;++dx)if(X+dx>=0&&X+dx<W&&Y+dy>=0&&Y+dy<H)P[(Y+dy)*W+X+dx]=FColor(0,220,255);}
}
bool Hash(const FString& P,FString& Out,FString& Error){VFXForgeSourceArt::FFailure F;if(VFXForgeSourceArt::HashFile(P,Out,F))return true;Error=TEXT("Could not hash written review artifact.");return false;}
bool ReserveExport(const FString& Effect,FString& Directory,FString& Error)
{
    if(!VFXForgeCaptureNaming::ValidName(Effect)){Error=TEXT("Invalid effect review directory.");return false;}
    const auto Root=FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Reviews=Root/Effect/TEXT("Reviews");
    if(!IFileManager::Get().MakeDirectory(*Reviews,true)){Error=TEXT("Cannot create effect review folder.");return false;}
    FString CanonicalRoot,CanonicalReviews;if(!VFXForgeSourceArt::CanonicalPath(Root,CanonicalRoot)||!VFXForgeSourceArt::CanonicalPath(Reviews,CanonicalReviews)||!FPaths::IsUnderDirectory(CanonicalReviews,CanonicalRoot)){Error=TEXT("Review output escapes project effects root.");return false;}
#if PLATFORM_WINDOWS
    for(int32 n=1;n<=99;++n){const auto Candidate=CanonicalReviews/FString::Printf(TEXT("%02d_FrameReview"),n);
        if(CreateDirectoryW(*Candidate,nullptr)){Directory=Candidate;return true;}if(GetLastError()!=ERROR_ALREADY_EXISTS){Error=TEXT("Cannot reserve numbered review folder.");return false;}}
#endif
    Error=TEXT("Review export capacity reached or platform unsupported; no existing review overwritten.");return false;
}
void Blit(const VFXForgeReviewPng::FDecoded& I,TArray<FColor>& P,int32 W,int32 X,int32 Y,int32 TW,int32 TH)
{
    const double S=FMath::Min(double(TW)/I.Width,double(TH)/I.Height);const int32 RW=FMath::Max(1,int32(I.Width*S)),RH=FMath::Max(1,int32(I.Height*S));X+=(TW-RW)/2;Y+=(TH-RH)/2;
    for(int32 y=0;y<RH;++y)for(int32 x=0;x<RW;++x){int64 At=(int64(FMath::Min(I.Height-1,int32(y/S)))*I.Width+FMath::Min(I.Width-1,int32(x/S)))*4;P[(Y+y)*W+X+x]=FColor(I.Bgra[At+2],I.Bgra[At+1],I.Bgra[At],255);}
}
}
void Lines(const FMark& M,const FVector2D& Size,TArray<FVector2D>& Out)
{
    Out.Reset();const FVector2D A=M.A*(Size-FVector2D(1,1)),B=M.B*(Size-FVector2D(1,1));
    auto L=[&](FVector2D X,FVector2D Y){Out.Add(X);Out.Add(Y);};
    if(M.Shape==EShape::Arrow){L(A,B);const FVector2D D=(B-A).GetSafeNormal(),N(-D.Y,D.X);const double Length=FMath::Min(22.0,(B-A).Size()*.3);L(B,B-D*Length+N*Length*.45);L(B,B-D*Length-N*Length*.45);}
    else if(M.Shape==EShape::Box){L(A,FVector2D(B.X,A.Y));L(FVector2D(B.X,A.Y),B);L(B,FVector2D(A.X,B.Y));L(FVector2D(A.X,B.Y),A);}
    else{auto C=(A+B)*.5,R=(B-A)*.5;for(int32 i=0;i<96;++i){double T=i*2*PI/96,U=(i+1)*2*PI/96;L(C+FVector2D(FMath::Cos(T)*R.X,FMath::Sin(T)*R.Y),C+FVector2D(FMath::Cos(U)*R.X,FMath::Sin(U)*R.Y));}}
}
bool Save(const FBook& Book,FString& Error)
{
    if(!Owned(Book.Path)||Book.Entries.Num()>12){Error=TEXT("Review must contain 0..12 bookmarks in the project capture root.");return false;}
    FString Asset,Component;TSet<FString> Paths;
    for(const auto& E:Book.Entries){if(!Check(E,Error))return false;auto A=E.Capture->GetStringField(TEXT("asset_path")),C=E.Capture->GetStringField(TEXT("component_path"));
        if(Asset.IsEmpty()){Asset=A;Component=C;}if(Asset!=A||Component!=C){Error=TEXT("Start a new review for another asset/component.");return false;}
        const auto Path=E.Capture->GetStringField(TEXT("capture_path")).ToLower();if(Paths.Contains(Path)){Error=TEXT("Duplicate capture in review; Mark Frame creates a fresh capture.");return false;}Paths.Add(Path);}
    FString Serialized;FJsonSerializer::Serialize(Json(Book),TJsonWriterFactory<>::Create(&Serialized));if(Serialized.Len()>3*1024*1024){Error=TEXT("Review receipt budget exceeded; start a smaller review.");return false;}
    if(!VFXForgeCaptureNaming::SaveJson(Book.Path,Json(Book))){Error=TEXT("Could not save review.json.");return false;}return true;
}
bool Remove(FBook& Book,int32 Index,FString& Error)
{
    if(!Book.Entries.IsValidIndex(Index)){Error=TEXT("Select an image to remove.");return false;}
    const FEntry Entry=Book.Entries[Index];Book.Entries.RemoveAt(Index);
    if(!Save(Book,Error)){Book.Entries.Insert(Entry,Index);return false;}return true;
}
bool Add(FBook& Book,const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error)
{
    FEntry Entry;Entry.Capture=Capture;Entry.Note=Note;if(!Check(Entry,Error))return false;
    if(Book.Entries.Num()>=12){Error=TEXT("Review full (12 images). Delete an image from the list before capturing again.");return false;}
    if(!Book.Entries.IsEmpty()&&(Book.Entries[0].Capture->GetStringField(TEXT("asset_path"))!=Capture->GetStringField(TEXT("asset_path"))||Book.Entries[0].Capture->GetStringField(TEXT("component_path"))!=Capture->GetStringField(TEXT("component_path"))))
    {Error=TEXT("Start a new review for another asset/component.");return false;}
    VFXForgeCaptureNaming::FReservation Reservation;
    if(Book.Path.IsEmpty())
    {
        FString Effect=FPaths::GetBaseFilename(Capture->GetStringField(TEXT("asset_path")));Effect=Effect.Left(Effect.Find(TEXT("."))<0?Effect.Len():Effect.Find(TEXT(".")));Effect.RemoveFromStart(TEXT("NS_"));if(!VFXForgeCaptureNaming::ValidName(Effect))Effect=TEXT("FrameReview");
        if(!Reservation.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Effect,TEXT("FrameReviewBook"))){Error=Reservation.Error;return false;}Book.Path=Reservation.Directory/TEXT("review.json");
    }
    Book.Entries.Add(Entry);if(!Save(Book,Error)){Book.Entries.Pop();return false;}
    if(!Reservation.Directory.IsEmpty()&&!Reservation.Finish(TEXT("review_saved"),TEXT("review.json"))){Error=TEXT("Review saved, but capture index update failed.");return false;}return true;
}
bool Load(const FString& Path,FBook& Book,FString& Error)
{
    if(!Owned(Path)||IFileManager::Get().FileSize(*Path)>4*1024*1024){Error=TEXT("Select a project review.json under Saved/Forge/Effects (max4MB).");return false;}
    FString Text;TSharedPtr<FJsonObject> J;const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;double Version=0;
    if(!FFileHelper::LoadFileToString(Text,*Path)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),J)||!J||!J->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1||!J->TryGetArrayField(TEXT("bookmarks"),Rows)||Rows->Num()>12){Error=TEXT("Invalid review manifest.");return false;}
    FBook Candidate;Candidate.Path=Path;
    for(const auto& V:*Rows)
    {
        auto Row=V&&V->Type==EJson::Object?V->AsObject():nullptr;const TSharedPtr<FJsonObject>* C=nullptr;const TArray<TSharedPtr<FJsonValue>>* Marks=nullptr;FEntry E;
        if(!Row||!Row->TryGetObjectField(TEXT("capture"),C)||!Row->TryGetStringField(TEXT("note"),E.Note)||!Row->TryGetArrayField(TEXT("annotations"),Marks)||Marks->Num()>32){Error=TEXT("Invalid bookmark.");return false;}E.Capture=*C;
        for(const auto& M:*Marks){auto O=M&&M->Type==EJson::Object?M->AsObject():nullptr;FMark A;double Shape=0;if(!O||!O->TryGetNumberField(TEXT("shape"),Shape)||Shape<0||Shape>2||Shape!=FMath::FloorToDouble(Shape)||!O->TryGetNumberField(TEXT("ax"),A.A.X)||!O->TryGetNumberField(TEXT("ay"),A.A.Y)||!O->TryGetNumberField(TEXT("bx"),A.B.X)||!O->TryGetNumberField(TEXT("by"),A.B.Y)){Error=TEXT("Invalid annotation.");return false;}A.Shape=EShape(int32(Shape));E.Marks.Add(A);}
        if(!Check(E,Error))return false;Candidate.Entries.Add(E);
    }
    // Check context without rewriting the loaded manifest.
    for(const auto& E:Candidate.Entries)if(E.Capture->GetStringField(TEXT("component_path"))!=Candidate.Entries[0].Capture->GetStringField(TEXT("component_path"))||E.Capture->GetStringField(TEXT("asset_path"))!=Candidate.Entries[0].Capture->GetStringField(TEXT("asset_path"))){Error=TEXT("Mixed review contexts.");return false;}
    TSet<FString> Paths;for(const auto& E:Candidate.Entries){auto P=E.Capture->GetStringField(TEXT("capture_path")).ToLower();if(Paths.Contains(P)){Error=TEXT("Duplicate capture references in review.");return false;}Paths.Add(P);}
    if(J->HasTypedField<EJson::Array>(TEXT("exported_images")))
    {
        // Editing a loaded export creates a working review; the exported snapshot stays immutable.
        const auto Effect=FPaths::GetCleanFilename(FPaths::GetPath(FPaths::GetPath(FPaths::GetPath(Path))));VFXForgeCaptureNaming::FReservation R;
        if(!R.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Effect,TEXT("FrameReviewBook"))){Error=R.Error;return false;}
        Candidate.Path=R.Directory/TEXT("review.json");if(!Save(Candidate,Error)||!R.Finish(TEXT("review_saved"),TEXT("review.json")))return false;
    }
    Book=MoveTemp(Candidate);return true;
}
bool Annotate(const FEntry& Entry,FString& Path,FString& Digest,FString& Error)
{
    if(!Check(Entry,Error))return false;VFXForgeReviewPng::FDecoded I;bool Limit=false;
    if(!VFXForgeReviewPng::Decode(Entry.Capture->GetStringField(TEXT("capture_path")),I,Limit)||I.EncodedSHA256!=Entry.Capture->GetStringField(TEXT("image_sha256"))){Error=TEXT("Could not read unchanged source image.");return false;}
    TArray<FColor> P;P.SetNumUninitialized(I.Width*I.Height);FMemory::Memcpy(P.GetData(),I.Bgra.GetData(),I.Bgra.Num());
    for(int32 n=0;n<Entry.Marks.Num();++n){TArray<FVector2D> Segments;Lines(Entry.Marks[n],FVector2D(I.Width,I.Height),Segments);for(int32 s=0;s<Segments.Num();s+=2)Line(P,I.Width,I.Height,Segments[s],Segments[s+1]);
        Digit(P,I.Width,I.Height,FMath::Clamp(int32(Entry.Marks[n].A.X*(I.Width-1)),0,FMath::Max(0,I.Width-20)),FMath::Clamp(int32(Entry.Marks[n].A.Y*(I.Height-1)),0,FMath::Max(0,I.Height-12)),FString::FromInt(n+1));}
    Path=FPaths::GetPath(Entry.Capture->GetStringField(TEXT("capture_path")))/TEXT("annotated.png");int64 Bytes=0;
    return VFXForgeViewportImage::WriteOpaquePng(P,FIntPoint(I.Width,I.Height),Path,Bytes,Error)&&Hash(Path,Digest,Error);
}
bool Export(const FBook& Book,FExport& Out,FString& Error)
{
    Out={};if(Book.Entries.IsEmpty()){Error=TEXT("Capture an image before exporting review notes.");return false;}if(!Save(Book,Error))return false;
    // Render/verify every input before reserving an export; no empty placeholder tiles.
    TArray<FString> Images,Hashes;for(const auto& E:Book.Entries){FString P,H;if(!Annotate(E,P,H,Error))return false;Images.Add(P);Hashes.Add(H);}
    const FString Effect=FPaths::GetCleanFilename(FPaths::GetPath(FPaths::GetPath(FPaths::GetPath(Book.Path))));
    // Exported human feedback is kept outside the generated Captures cache.
    struct {FString Directory;} R;if(!ReserveExport(Effect,R.Directory,Error))return false;
    auto Pending=MakeShared<FJsonObject>();Pending->SetNumberField(TEXT("schema_version"),1);Pending->SetStringField(TEXT("export_status"),TEXT("writing"));Pending->SetArrayField(TEXT("bookmarks"),{});
    if(!VFXForgeCaptureNaming::SaveJson(R.Directory/TEXT("review.json"),Pending)){Error=TEXT("Could not initialize review export receipt.");return false;}
    constexpr int32 TW=480,TH=270,Header=30,Gap=8;const int32 Cols=FMath::Min(3,Book.Entries.Num()),Rows=FMath::DivideAndRoundUp(Book.Entries.Num(),Cols),W=Cols*(TW+Gap)+Gap,H=Rows*(TH+Header+Gap)+Gap;
    TArray<FColor> P;P.Init(FColor(18,20,24),W*H);auto Manifest=Json(Book);TArray<TSharedPtr<FJsonValue>> Artifacts;
    FString Text=TEXT("Niagara Frame Review — numbered contact sheet and bookmark notes\nSource review: ")+Book.Path+TEXT("\nReplay/world/temporal fidelity unverified. Entry IDs are sheet positions, not system frames.\n\n");
    for(int32 i=0;i<Book.Entries.Num();++i)
    {
        const auto& E=Book.Entries[i];VFXForgeReviewPng::FDecoded Image;bool Limit=false;if(!VFXForgeReviewPng::Decode(Images[i],Image,Limit)||Image.EncodedSHA256!=Hashes[i]){Error=TEXT("Annotated image changed during export.");return false;}
        const int32 X=Gap+(i%Cols)*(TW+Gap),Y=Gap+(i/Cols)*(TH+Header+Gap);Blit(Image,P,W,X,Y+Header,TW,TH);Digit(P,W,H,X+4,Y+6,FString::Printf(TEXT("%02d"),i+1),3);
        FString Label=FString::Printf(TEXT("F%.0f"),E.Capture->GetObjectField(TEXT("frame_review"))->GetNumberField(TEXT("frame")));Digit(P,W,H,X+80,Y+6,Label,3);
        const FString EntryFolder=FString::Printf(TEXT("%02d_Frame"),i+1);if(!IFileManager::Get().MakeDirectory(*(R.Directory/EntryFolder),true)){Error=TEXT("Could not create exported frame folder.");return false;}
        const FString Original=R.Directory/EntryFolder/TEXT("frame.png"),Annotated=R.Directory/EntryFolder/TEXT("annotated.png");
        if(IFileManager::Get().Copy(*Original,*E.Capture->GetStringField(TEXT("capture_path")),false,false)!=COPY_OK||IFileManager::Get().Copy(*Annotated,*Images[i],false,false)!=COPY_OK){Error=TEXT("Could not copy review images.");return false;}
        FString OH,AH;if(!Hash(Original,OH,Error)||!Hash(Annotated,AH,Error)||OH!=E.Capture->GetStringField(TEXT("image_sha256"))||AH!=Hashes[i]){Error=TEXT("Export image hash mismatch.");return false;}
        Out.FileHashes.Add(Original,OH);Out.FileHashes.Add(Annotated,AH);
        auto A=MakeShared<FJsonObject>();A->SetNumberField(TEXT("entry"),i+1);A->SetStringField(TEXT("original"),EntryFolder/TEXT("frame.png"));A->SetStringField(TEXT("original_sha256"),OH);A->SetStringField(TEXT("annotated"),EntryFolder/TEXT("annotated.png"));A->SetStringField(TEXT("annotated_sha256"),AH);Artifacts.Add(MakeShared<FJsonValueObject>(A));
        auto CopiedCapture=MakeShared<FJsonObject>();CopiedCapture->Values=E.Capture->Values;CopiedCapture->SetStringField(TEXT("source_capture_path"),E.Capture->GetStringField(TEXT("capture_path")));CopiedCapture->SetStringField(TEXT("capture_path"),Original);
        Manifest->GetArrayField(TEXT("bookmarks"))[i]->AsObject()->SetObjectField(TEXT("capture"),CopiedCapture);
        if(!VFXForgeCaptureNaming::SaveJson(R.Directory/EntryFolder/TEXT("capture.json"),CopiedCapture)){Error=TEXT("Could not save packaged capture receipt.");return false;}
        FString CaptureHash;if(!Hash(R.Directory/EntryFolder/TEXT("capture.json"),CaptureHash,Error))return false;Out.FileHashes.Add(R.Directory/EntryFolder/TEXT("capture.json"),CaptureHash);
        FString Detail;if(!VFXForgeFrameFeedback::BuildText(CopiedCapture,E.Note,Detail,Error))return false;Text+=FString::Printf(TEXT("=== BOOKMARK %02d | annotation labels 1..%d ===\n"),i+1,E.Marks.Num())+Detail+TEXT("Exported annotated image: ")+Annotated+TEXT("\n\n");
    }
    Out.Directory=R.Directory;Out.Sheet=R.Directory/TEXT("contact_sheet.png");int64 Bytes=0;
    if(!VFXForgeViewportImage::WriteOpaquePng(P,FIntPoint(W,H),Out.Sheet,Bytes,Error)||!Hash(Out.Sheet,Out.SheetHash,Error))return false;
    Text=TEXT("Contact sheet: ")+Out.Sheet+TEXT("\nPackage: ")+R.Directory+TEXT("\n\n")+Text;Out.Text=Text;Manifest->SetArrayField(TEXT("exported_images"),Artifacts);Manifest->SetStringField(TEXT("contact_sheet_sha256"),Out.SheetHash);
    Manifest->SetStringField(TEXT("export_status"),TEXT("complete"));
    if(!FFileHelper::SaveStringToFile(Text,*(R.Directory/TEXT("feedback.txt")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)||!VFXForgeCaptureNaming::SaveJson(R.Directory/TEXT("review.json"),Manifest)){Error=TEXT("Could not finalize review export.");return false;}
    for(const TCHAR* File:{TEXT("review.json"),TEXT("feedback.txt"),TEXT("contact_sheet.png")}){FString Digest;if(!Hash(R.Directory/File,Digest,Error))return false;Out.FileHashes.Add(R.Directory/File,Digest);}return true;
}
}
