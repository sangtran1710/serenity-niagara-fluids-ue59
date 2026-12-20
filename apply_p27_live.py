from __future__ import annotations
import json, time, urllib.request
from pathlib import Path

MCP_URL = "http://127.0.0.1:19090/mcp"
ASSET = "/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster"
MODULE = "SP_P23_CurlVeilUpdate"
NODE = "P23CurlVeilUpdate"

HLSL = r'''
float id = (float)UniqueID;
float h0 = frac(id * 0.6180339887);
float h1 = frac(id * 0.4142135623);
float h2 = frac(id * 0.7320508076);
float plume = floor(h0 * 7.0);
float arc = clamp(VeilDataIn.x * 2.0 - 1.0, -1.0, 1.0);
float s = saturate(0.5 * (arc + 1.0));
float scale = (plume < 1.0) ? 1.45 : ((plume < 3.0) ? 1.0 : 0.62);
float L = (plume < 1.0) ? 94.0 : ((plume < 3.0) ? 66.0 : 34.0);
float H = (plume < 1.0) ? 92.0 : ((plume < 3.0) ? 68.0 : 40.0);
float angle0 = plume * 0.8975979;
float2 tangent = float2(cos(angle0), sin(angle0));
float2 normal = float2(-tangent.y, tangent.x);
float2 base = float2((plume < 3.0 ? -0.30 : 0.34) * BoxHalfExtentX,
                     ((plume % 2.0) * 2.0 - 1.0) * 0.32 * BoxHalfExtentY);
float bend = 0.18 * L * sin(2.4 * arc + plume * 1.618 + SystemAge * 0.23) + 0.08 * L * arc * arc;
float2 xy = base + tangent * (arc * L) + normal * bend;
float z = FloorZ + 4.0 + H * smoothstep(0.0, 1.0, s);
float tip = smoothstep(0.70, 1.0, s);
z += (18.0 + 26.0 * scale) * tip * tip;
float du = 0.015;
float ap = min(1.0, arc + du); float am = max(-1.0, arc - du);
float bp = 0.18 * L * sin(2.4 * ap + plume * 1.618 + SystemAge * 0.23) + 0.08 * L * ap * ap;
float bm = 0.18 * L * sin(2.4 * am + plume * 1.618 + SystemAge * 0.23) + 0.08 * L * am * am;
float2 xyp = base + tangent * (ap * L) + normal * bp;
float2 xym = base + tangent * (am * L) + normal * bm;
float zp = FloorZ + 4.0 + H * smoothstep(0.0, 1.0, saturate(0.5 * (ap + 1.0)));
float zm = FloorZ + 4.0 + H * smoothstep(0.0, 1.0, saturate(0.5 * (am + 1.0)));
float3 T = normalize(float3(xyp, zp) - float3(xym, zm));
float3 ref = (abs(T.z) > 0.92) ? float3(0,1,0) : float3(0,0,1);
float3 R = normalize(ref - T * dot(T, ref));
float3 B = normalize(cross(T, R));
float rr = sqrt(h1);
float aa = 6.2831853 * h2;
float cx = cos(aa) * rr;
float cy = sin(aa) * rr;
float width = lerp(10.0 * scale, 2.0 * scale, tip);
float depth = lerp(7.0 * scale, 1.4 * scale, tip);
float3 target = float3(xy, z) + R * (cx * width) + B * (cy * depth);
float root = smoothstep(-1.0, -0.72, arc);
target.z = lerp(FloorZ + 5.0 + 3.0 * rr, target.z, root);
float ageN = saturate(AgeIn / max(LifetimeIn, 0.05));
float fade = 1.0 - smoothstep(0.56, 1.0, ageN);
OutPos = OwnerPos + target;
OutPrevPos = OwnerPos + lerp(target, PosIn - OwnerPos, 0.72);
OutVel = (OutPos - OutPrevPos) / max(DeltaTime, 0.0001);
OutSpawnUV = UVIn;
OutSampleUV = UVIn;
OutSpriteSize = float2(GrainSize * lerp(1.0, 0.62, tip) * fade, GrainSize * lerp(1.0, 0.62, tip) * fade);
OutVeilData = float4(saturate(0.5 * (arc + 1.0)), tip, plume / 7.0, fade);
OutAlive = (ageN < 0.995) || (ageN < 0.85 && fade > 0.004);
'''

INPUTS = [
    {"name":"DeltaTime","type":"float","source_parameter":"Engine.DeltaTime"},
    {"name":"SystemAge","type":"float","source_parameter":"System.Age"},
    {"name":"OwnerPos","type":"position","source_parameter":"Engine.Owner.Position"},
    {"name":"PosIn","type":"position","source_parameter":"Particles.Position"},
    {"name":"UVIn","type":"vec2","source_parameter":"Particles.SpawnUV"},
    {"name":"AgeIn","type":"float","source_parameter":"Particles.Age"},
    {"name":"LifetimeIn","type":"float","source_parameter":"Particles.Lifetime"},
    {"name":"VeilDataIn","type":"vec4","source_parameter":"Particles.P23VeilData"},
    {"name":"FloorZ","type":"float","source_parameter":"User.FloorZ"},
    {"name":"GrainSize","type":"float","source_parameter":"User.GrainSize"},
    {"name":"BoxHalfExtentX","type":"float","source_parameter":"User.BoxHalfExtentX"},
    {"name":"BoxHalfExtentY","type":"float","source_parameter":"User.BoxHalfExtentY"},
]
OUTPUTS = [
    {"name":"OutPos","type":"position","target_parameter":"Particles.Position"},
    {"name":"OutPrevPos","type":"position","target_parameter":"Particles.Previous.Position"},
    {"name":"OutVel","type":"vec3","target_parameter":"Particles.Velocity"},
    {"name":"OutSpawnUV","type":"vec2","target_parameter":"Particles.SpawnUV"},
    {"name":"OutSampleUV","type":"vec2","target_parameter":"SampleTexture.UV"},
    {"name":"OutSpriteSize","type":"vec2","target_parameter":"Particles.SpriteSize"},
    {"name":"OutVeilData","type":"vec4","target_parameter":"Particles.P23VeilData"},
    {"name":"OutAlive","type":"bool","target_parameter":"DataInstance.Alive"},
]

def call_tool(session: str, request_id: int, tool: str, args: dict) -> dict:
    body = {"jsonrpc":"2.0","id":request_id,"method":"tools/call","params":{"name":"call_tool","arguments":{"toolset_name":"Niagara","tool_name":tool,"arguments":args}}}
    req = urllib.request.Request(MCP_URL, data=json.dumps(body).encode(), headers={"Content-Type":"application/json","Accept":"application/json","Mcp-Session-Id":session}, method="POST")
    with urllib.request.urlopen(req, timeout=300) as r: return json.loads(r.read().decode())

def main():
    init = {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"p27-centerline","version":"1.0"}}}
    req = urllib.request.Request(MCP_URL,data=json.dumps(init).encode(),headers={"Content-Type":"application/json","Accept":"application/json"},method="POST")
    with urllib.request.urlopen(req,timeout=30) as r: session=r.headers.get("Mcp-Session-Id","")
    nreq = urllib.request.Request(MCP_URL, data=json.dumps({"jsonrpc":"2.0","method":"notifications/initialized"}).encode(), headers={"Content-Type":"application/json","Accept":"application/json","Mcp-Session-Id":session}, method="POST")
    with urllib.request.urlopen(nreq,timeout=30): pass
    payload={"asset_path":ASSET,"module_name":MODULE,"node_name":NODE,"hlsl_code":HLSL,"inputs":INPUTS,"outputs":OUTPUTS,"save_asset":False,"analysis_id":"analysis-C2767D4E42CA671BE94BC9B960A028F0"}
    print(json.dumps(call_tool(session,2,"set_niagara_scratch_pad_custom_hlsl",payload),indent=2))

if __name__ == '__main__': main()





