#pragma once

#include "Dom/JsonObject.h"

namespace VFXForgeTextureArtifactReview
{
struct FCheck
{
    const TCHAR* Id;
    const TCHAR* Probe;
    bool bTemporal;
    bool bDifferentProjection;
};

inline constexpr FCheck Checks[] = {
    {TEXT("visible_texture_repetition"), TEXT("View the full footprint or several tiles at gameplay scale. Look for repeated motifs and uniform placement."), false, false},
    {TEXT("uv_stretching"), TEXT("Compare neutral mapping or aspect at the expected scale, pose and grazing view."), false, false},
    {TEXT("texture_swimming"), TEXT("Track a texture landmark against the moving carrier across a continuous capture."), true, false},
    {TEXT("texture_seams"), TEXT("Inspect UV islands, wrap boundaries, atlas cells and projection blends."), false, false},
    {TEXT("texture_aliasing"), TEXT("Inspect thin details at target pixel size and through motion when applicable."), false, false},
    {TEXT("mipmap_shimmering"), TEXT("Compare near/far projection and inspect a continuous sequence for unstable texture detail."), true, true},
    {TEXT("banding"), TEXT("Check smooth ramps on representative backgrounds and isolate encoding, compression and display."), false, false},
    {TEXT("overly_sharp_alpha"), TEXT("Check the silhouette and scene intersection separately on contrasting backgrounds."), false, false},
    {TEXT("uv_distortion_artifacts"), TEXT("Inspect the undistorted control, extrema, edge anchoring and any wrap or loop boundary."), false, false},
    {TEXT("normal_map_artifacts"), TEXT("Sweep light or view direction and compare against a flat normal to verify shading."), false, false},
};

inline TSharedRef<FJsonObject> MakeContract()
{
    auto Contract = MakeShared<FJsonObject>();
    Contract->SetStringField(TEXT("status"), TEXT("unreviewed"));
    Contract->SetStringField(TEXT("scope"), TEXT("Visual handoff checklist for new or changed texture, mapping, sampling, opacity, distortion and normal work. Reuse relevant evidence. Save and compile are separate."));
    TArray<TSharedPtr<FJsonValue>> Rows;
    for (const FCheck& Check : Checks)
    {
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("id"), Check.Id);
        Row->SetStringField(TEXT("probe"), Check.Probe);
        Row->SetBoolField(TEXT("requires_temporal_samples"), Check.bTemporal);
        Row->SetBoolField(TEXT("requires_different_projection"), Check.bDifferentProjection);
        Rows.Add(MakeShared<FJsonValueObject>(Row));
    }
    Contract->SetArrayField(TEXT("checks"), MoveTemp(Rows));
    return Contract;
}
}
