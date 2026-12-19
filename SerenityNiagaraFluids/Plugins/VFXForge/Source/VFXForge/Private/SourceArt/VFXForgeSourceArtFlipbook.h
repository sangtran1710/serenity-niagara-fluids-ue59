#pragma once
#include "SourceArt/VFXForgeSourceArtGate.h"
class FJsonObject;

namespace VFXForgeSourceArt
{
/** Candidate v2 contract. Parsing alone never enables export or import. */
struct FFlipbookContract
{
 int32 Frames=0,Columns=0,Rows=0,FrameWidth=0,FrameHeight=0,BitDepth=0,Padding=0;
 FString Graph,Parameter,Sampling,Playback=TEXT("animated");
 double Start=0,End=0,Power=1;
 bool LastBlack=false;
 int32 CellWidth() const {return FrameWidth+2*Padding;}
 int32 CellHeight() const {return FrameHeight+2*Padding;}
 int32 AtlasWidth() const {return Columns*CellWidth();}
 int32 AtlasHeight() const {return Rows*CellHeight();}
 double Sample(int32 Index) const;
};
bool ReadFlipbookContract(const FJsonObject& Output,FFlipbookContract& Contract,FFailure& Error);
/** Reads one exact graph's exposed scalar parameter; never edits the SBS. */
bool ValidateFlipbookParameter(const FString& Source,const FFlipbookContract& Contract,FFailure& Error);
/** Packs exact G8/G16 frame files into an exclusively created PNG. No import. */
bool PackFlipbookFrames(const TArray<FString>& Frames,const FFlipbookContract& Contract,const FString& NewAtlas,FFailure& Error);
struct FFlipbookExport
{
 FExportReceipt Cook;
 TArray<FExportReceipt> Frames;
 TArray<double> Samples;
 FString Atlas,AtlasSHA256;
 bool Validated=false;
};
/** Worker-only, new staging directory, same resolver/diagnostics policy as texture. */
bool StageFlipbookExport(const FString& Source,const FString& Root,const FProfile& Profile,const FString& Allowlist,const FString& NewStage,const FFlipbookContract& Contract,double Timeout,FFlipbookExport& Result,FFailure& Error);
}
