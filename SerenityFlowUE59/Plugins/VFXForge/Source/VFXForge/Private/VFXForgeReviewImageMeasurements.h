#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace VFXForgeReviewImageMeasurements
{
constexpr int64 MaximumPixels=16*1024*1024;
struct FRoi { int32 X=0,Y=0,Width=0,Height=0; };
inline TSharedRef<FJsonObject> RoiSchema()
{
 auto Schema=MakeShared<FJsonObject>();Schema->SetStringField(TEXT("type"),TEXT("object"));Schema->SetBoolField(TEXT("additionalProperties"),false);
 Schema->SetStringField(TEXT("description"),TEXT("Optional integer pixel ROI with top-left origin. All x/y/width/height required, within decoded image; no clipping."));
 auto Properties=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Required;
 for(const TCHAR* Name:{TEXT("x"),TEXT("y"),TEXT("width"),TEXT("height")}){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("integer"));P->SetNumberField(TEXT("minimum"),FString(Name)==TEXT("x")||FString(Name)==TEXT("y")?0:1);Properties->SetObjectField(Name,P);Required.Add(MakeShared<FJsonValueString>(Name));}
 Schema->SetObjectField(TEXT("properties"),Properties);Schema->SetArrayField(TEXT("required"),Required);return Schema;
}
inline bool Parse(const TSharedPtr<FJsonObject>& Input,int32 Width,int32 Height,FRoi& Roi,int32& Threshold,FString& Error)
{
 Roi={0,0,Width,Height};Threshold=8;Error.Reset();
 if(Width<=0||Height<=0||int64(Width)*Height>MaximumPixels){Error=TEXT("Image dimensions exceed the positive16-Mpixel measurement contract.");return false;}
 if(Input&&Input->HasField(TEXT("mask_difference_threshold_8bit")))
 {double T=0;if(!Input->TryGetNumberField(TEXT("mask_difference_threshold_8bit"),T)||!FMath::IsFinite(T)||T!=FMath::FloorToDouble(T)||T<1||T>255){Error=TEXT("mask_difference_threshold_8bit must be an integer1..255.");return false;}Threshold=int32(T);}
 if(Input&&Input->HasField(TEXT("measurement_roi")))
 {
  const TSharedPtr<FJsonObject>* Object=nullptr;if(!Input->TryGetObjectField(TEXT("measurement_roi"),Object)||!Object){Error=TEXT("measurement_roi must be an object.");return false;}
  for(const auto& Entry:(*Object)->Values)if(Entry.Key!=TEXT("x")&&Entry.Key!=TEXT("y")&&Entry.Key!=TEXT("width")&&Entry.Key!=TEXT("height")){Error=TEXT("measurement_roi contains an undeclared field.");return false;}
  int32* Targets[]={&Roi.X,&Roi.Y,&Roi.Width,&Roi.Height};const TCHAR* Names[]={TEXT("x"),TEXT("y"),TEXT("width"),TEXT("height")};
  for(int32 I=0;I<4;++I){double V=0;if(!(*Object)->TryGetNumberField(Names[I],V)||!FMath::IsFinite(V)||V!=FMath::FloorToDouble(V)||V<(I<2?0:1)||V>MAX_int32){Error=TEXT("ROI requires integer x/y>=0 and width/height>=1.");return false;}*Targets[I]=int32(V);}
 }
 if(int64(Roi.X)+Roi.Width>Width||int64(Roi.Y)+Roi.Height>Height){Error=TEXT("ROI is outside the image; no automatic clipping performed.");return false;}return true;
}
inline bool Measure(const TArray64<uint8>& Image,const TArray64<uint8>& Background,int32 Width,int32 Height,const FRoi& Roi,int32 Threshold,TSharedPtr<FJsonObject>& Out,FString& Error)
{
 Out.Reset();Error.Reset();
 auto Check=MakeShared<FJsonObject>();Check->SetNumberField(TEXT("mask_difference_threshold_8bit"),Threshold);auto Rect=MakeShared<FJsonObject>();Rect->SetNumberField(TEXT("x"),Roi.X);Rect->SetNumberField(TEXT("y"),Roi.Y);Rect->SetNumberField(TEXT("width"),Roi.Width);Rect->SetNumberField(TEXT("height"),Roi.Height);Check->SetObjectField(TEXT("measurement_roi"),Rect);FRoi Valid;int32 T=0;
 if(!Parse(Check,Width,Height,Valid,T,Error)||Image.Num()!=int64(Width)*Height*4||Background.Num()!=Image.Num()){if(Error.IsEmpty())Error=TEXT("Exact decoded BGRA8 buffer dimensions required.");return false;}
 int64 Count=0;int32 MinX=Width,MinY=Height,MaxX=-1,MaxY=-1;double SumX=0,SumY=0,Luma=0;
 for(int32 Y=Roi.Y;Y<Roi.Y+Roi.Height;++Y)for(int32 X=Roi.X;X<Roi.X+Roi.Width;++X)
 {
  const int64 I=(int64(Y)*Width+X)*4;const int32 D=FMath::Max3(FMath::Abs(int32(Image[I])-Background[I]),FMath::Abs(int32(Image[I+1])-Background[I+1]),FMath::Abs(int32(Image[I+2])-Background[I+2]));
  if(D<Threshold)continue;++Count;MinX=FMath::Min(MinX,X);MinY=FMath::Min(MinY,Y);MaxX=FMath::Max(MaxX,X);MaxY=FMath::Max(MaxY,Y);SumX+=X+0.5;SumY+=Y+0.5;Luma+=0.2126*Image[I+2]+0.7152*Image[I+1]+0.0722*Image[I];
 }
 Out=MakeShared<FJsonObject>();Out->SetNumberField(TEXT("selected_pixel_count"),Count);Out->SetNumberField(TEXT("roi_area_px2"),int64(Roi.Width)*Roi.Height);Out->SetNumberField(TEXT("coverage_fraction_of_roi"),double(Count)/(int64(Roi.Width)*Roi.Height));Out->SetNumberField(TEXT("threshold_max_rgb_difference_8bit"),Threshold);Out->SetBoolField(TEXT("has_selected_pixels"),Count>0);
 Out->SetStringField(TEXT("method"),TEXT("Max absolute8-bit RGB channel difference >= threshold inside pixel ROI; alpha ignored."));Out->SetStringField(TEXT("scope"),TEXT("Composited pixel difference region including bloom/shadows/background drift, not particles or physical silhouette."));
 const bool Touches=Count>0&&(MinX==Roi.X||MinY==Roi.Y||MaxX==Roi.X+Roi.Width-1||MaxY==Roi.Y+Roi.Height-1);
 const bool Fills=Count==int64(Roi.Width)*Roi.Height;
 Out->SetBoolField(TEXT("touches_roi_border"),Touches);Out->SetBoolField(TEXT("fills_entire_roi"),Fills);Out->SetBoolField(TEXT("bounds_may_be_roi_limited"),Touches);Out->SetBoolField(TEXT("region_isolated"),false);
 Out->SetStringField(TEXT("boundary_observation"),Fills?TEXT("Entire ROI selected. Bbox equals ROI, not an independently isolated form; inspect background/exposure/glow and threshold."):Touches?TEXT("Selected region reaches ROI boundary; bbox may be limited by the chosen ROI."):TEXT("No selected pixel at ROI boundary; this still does not certify semantic foreground isolation."));
 if(Count)
 {
  auto Box=MakeShared<FJsonObject>();Box->SetNumberField(TEXT("x"),MinX);Box->SetNumberField(TEXT("y"),MinY);Box->SetNumberField(TEXT("width"),MaxX-MinX+1);Box->SetNumberField(TEXT("height"),MaxY-MinY+1);Box->SetNumberField(TEXT("x_max_exclusive"),MaxX+1);Box->SetNumberField(TEXT("y_max_exclusive"),MaxY+1);Out->SetObjectField(TEXT("bbox_pixels"),Box);
  auto Center=MakeShared<FJsonObject>();Center->SetNumberField(TEXT("x"),SumX/Count);Center->SetNumberField(TEXT("y"),SumY/Count);Out->SetObjectField(TEXT("centroid_pixel_centers"),Center);Out->SetNumberField(TEXT("mean_selected_display_rgb_luma"),Luma/(Count*255.0));
 }
 else for(const TCHAR* Field:{TEXT("bbox_pixels"),TEXT("centroid_pixel_centers"),TEXT("mean_selected_display_rgb_luma")})Out->SetField(Field,MakeShared<FJsonValueNull>());
 return true;
}
}
