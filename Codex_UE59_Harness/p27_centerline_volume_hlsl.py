from __future__ import annotations

"""P27 scratch-only centerline volume design for UE 5.9 Niagara.

This file deliberately contains no live MCP calls. It is an implementation payload
that can be injected once a UE 5.9 Forge MCP endpoint is available.
"""

P27_CENTERLINE_UPDATE_HLSL = r'''
float u = clamp(ArcU, -1.0, 1.0);
float s = saturate(0.5 * (u + 1.0));
float phase = PlumeId * 1.6180339 + SystemAge * 0.23;
float scale = (PlumeId < 1.0) ? 1.45 : ((PlumeId < 3.0) ? 1.0 : 0.62);
float length = (PlumeId < 1.0) ? 94.0 : ((PlumeId < 3.0) ? 66.0 : 34.0);
float height = (PlumeId < 1.0) ? 92.0 : ((PlumeId < 3.0) ? 68.0 : 40.0);
float2 root = BaseXY;
float bend = (0.18 * length) * sin(2.4 * u + phase) + 0.08 * length * u * u;
float2 xy = root + TangentXY * (u * length) + NormalXY * bend;
float z = FloorZ + 4.0 + height * smoothstep(0.0, 1.0, s);
float tip = smoothstep(0.70, 1.0, s);
float cameraPull = (18.0 + 26.0 * scale) * tip * tip;
z += cameraPull;
float du = 0.015;
float up = min(1.0, u + du);
float um = max(-1.0, u - du);
float2 xyp = root + TangentXY * (up * length) + NormalXY * ((0.18 * length) * sin(2.4 * up + phase) + 0.08 * length * up * up);
float2 xym = root + TangentXY * (um * length) + NormalXY * ((0.18 * length) * sin(2.4 * um + phase) + 0.08 * length * um * um);
float zp = FloorZ + 4.0 + height * smoothstep(0.0, 1.0, saturate(0.5 * (up + 1.0)));
float zm = FloorZ + 4.0 + height * smoothstep(0.0, 1.0, saturate(0.5 * (um + 1.0)));
float3 cp = float3(xyp, zp);
float3 cm = float3(xym, zm);
float3 center = float3(xy, z);
float3 T = normalize(cp - cm);
float3 upRef = (abs(T.z) > 0.92) ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
float3 R = normalize(upRef - T * dot(T, upRef));
float3 B = normalize(cross(T, R));
float radial = sqrt(saturate(CrossX * CrossX + CrossY * CrossY));
float width = lerp(10.0 * scale, 2.0 * scale, tip);
float depth = lerp(7.0 * scale, 1.4 * scale, tip);
float3 target = center + R * (CrossX * width) + B * (CrossY * depth);
float rootBlend = smoothstep(-1.0, -0.72, u);
target.z = lerp(FloorZ + 5.0 + 3.0 * radial, target.z, rootBlend);
float ageN = saturate(Age / max(Lifetime, 0.05));
float fade = 1.0 - smoothstep(0.56, 1.0, ageN);
OutPosition = OwnerPos + target;
OutPreviousPosition = OwnerPos + lerp(target, PreviousLocal, 0.72);
OutSpriteSize = float2(GrainSize * lerp(1.0, 0.62, tip) * fade, GrainSize * lerp(1.0, 0.62, tip) * fade);
OutColor = float4(1.0, 1.0, 1.0, fade);
OutAlive = (ageN < 0.995) || (ageN < 0.85 && fade > 0.004);
'''

P27_3X4_DEFAULTS = {
    "User.AspectWidth": 3.0,
    "User.AspectHeight": 4.0,
    "User.BoxHalfExtentX": 90.0,
    "User.BoxHalfExtentY": 120.0,
    "User.BlackFrame": 1.0,
}


def validate_payload() -> dict[str, object]:
    required = ["ArcU", "CrossX", "CrossY", "PlumeId", "OutPosition", "OutPreviousPosition", "OutAlive"]
    return {"required_symbols_present": all(x in P27_CENTERLINE_UPDATE_HLSL for x in required), "default_parameters": P27_3X4_DEFAULTS}


if __name__ == "__main__":
    print(validate_payload())
