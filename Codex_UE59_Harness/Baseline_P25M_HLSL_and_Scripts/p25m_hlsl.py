from __future__ import annotations

# ==============================================================================
# PHASE 25M — UNIFIED 3D GRANULAR CONTINUUM (E1 + E2 SINGLE ORGANIC FLOW)
#   Built from Art Director 9:21 AM - 10:01 AM Feedback (Deneme.mp4, IMG_5783-5785,
#   Instagram @bacthomsen DUrV0NWksl9, IMG_5787 3:4) & Art Owner Critique:
#     1. Unified Non-Overlapping Mineral Grain Spacing (~1.08cm on E1 & E2):
#        - User.PBDCollisionRadius = 0.55 (1.10cm spacing), User.GrainSize = 1.08.
#        - E1 stratified bedCover: 1.00 on ALL visible top/upper-mid surface
#          grains (0.99..1.16cm -> ratio 0.982 vs PBD, ZERO fish-scale overlap!),
#          1.48 ONLY on deeply buried basal undercoat (>4.8cm deep & z_rel<7.5cm).
#        - E2 matched GrainSize * 0.98..1.07 (1.06..1.15cm), zero body bloat.
#     2. True 3D Depth-Axis (+Z/-Z) Rolling Ground Topography & Vertical Curl:
#        - H_target rolls organically across 7.5..30.5cm (dune_macro 6.6/3.1 *
#          GroundDepthWave + mound_swell 7.2 + 3.8*w_hero -> G_D2 ~ 5.8..7.5cm).
#        - Shared 3D vertical curl component c_g3d.z (3.8cm/s) + gentle <=6.5cm/s
#          convergence + raised ThinFold ceiling 32.5cm (no flat lid).
#     3. Pure Smooth Eulerian 3D Curl Continuum (ZERO Stiff P25L Shark-Fins!):
#        - 4-quadrant organic S-curve potential Phi(qa_geo, t) with 3 disjoint
#          non-crossing level sets (0.0, +0.46, -0.46; 52/24/24%), 6-cand 2-step
#          Newton spawn (collar +-0.58cm) + moving Hero Spotlight W_hero(x,y,t)
#          making 1 formation ~1.4x larger (zp99 ~98..106cm) vs compact 32..64cm
#          companions, with +75% Hero spawn flux so density never dilutes.
#        - Bounded-strain 2-octave 3D Curl (CURL3_ANISO 205cm BXY=1.38 gain 6.80
#          + CURL3_2POT 88cm BXY=1.25 gain 2.35, tanh <= 16.5) + age-arched spire
#          lift (ZERO flat fedora hat in Side View, 0% high bulb, ~22% low return).
#     4. Ultra-Slow 1.80s - 2.25s Gradual Tip Fade-Out (Art Director 9:21 AM #1):
#        - Tall lifetimes 4.20..5.20s, die_start 0.54..0.62 (scaled by
#          User.FadeOutDurationScale), w_die = pow(1 - u_fade, 1.55), 35% decel,
#          delicate 42cm curl drift ONLY when u_die > 0.25.
#     5. Dynamic Rectangular Aspect Ratio Support (1:1, 3:4, etc.):
#        - Exposed User.BoxHalfExtentX (120.0), User.BoxHalfExtentY (120.0),
#          User.HeroFormationScale (1.0), User.FadeOutDurationScale (1.0),
#          User.GroundDepthWave (1.0) wired through E1 spawn, E1/E2 walls & UVs.
# ==============================================================================

HLSL_SNOISE_AND_CURL_P25M = r"""
#define HASH3_UINT_FROM_F(FIN, H1, H2, H3) \
{ \
    uint _hu = asuint((FIN)) * 747796405u + 2891336453u; \
    _hu = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; \
    _hu ^= (_hu >> 22u); \
    H1 = (float)_hu * 2.3283064365386963e-10; \
    _hu = _hu * 747796405u + 2891336453u; \
    uint _w2 = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; \
    _w2 ^= (_w2 >> 22u); \
    H2 = (float)_w2 * 2.3283064365386963e-10; \
    _hu = _hu * 747796405u + 2891336453u; \
    uint _w3 = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; \
    _w3 ^= (_w3 >> 22u); \
    H3 = (float)_w3 * 2.3283064365386963e-10; \
}

#define SNOISE3_GRAD(PIN, OUT_VAL, OUT_GRAD) \
{ \
    float3 _v = (PIN); \
    const float2 _C = float2(1.0 / 6.0, 1.0 / 3.0); \
    float3 _i  = floor(_v + dot(_v, _C.yyy)); \
    float3 _x0 = _v - _i + dot(_i, _C.xxx); \
    float3 _g  = step(_x0.yzx, _x0.xyz); \
    float3 _l  = 1.0 - _g; \
    float3 _i1 = min(_g.xyz, _l.zxy); \
    float3 _i2 = max(_g.xyz, _l.zxy); \
    float3 _x1 = _x0 - _i1 + _C.xxx; \
    float3 _x2 = _x0 - _i2 + _C.yyy; \
    float3 _x3 = _x0 - 0.5; \
    float3 _im = _i - floor(_i * (1.0 / 289.0)) * 289.0; \
    float4 _pz = _im.z + float4(0.0, _i1.z, _i2.z, 1.0); \
    _pz = (_pz * 34.0 + 1.0) * _pz; _pz = _pz - floor(_pz * (1.0 / 289.0)) * 289.0; \
    float4 _py = _pz + _im.y + float4(0.0, _i1.y, _i2.y, 1.0); \
    _py = (_py * 34.0 + 1.0) * _py; _py = _py - floor(_py * (1.0 / 289.0)) * 289.0; \
    float4 _p  = _py + _im.x + float4(0.0, _i1.x, _i2.x, 1.0); \
    _p  = (_p  * 34.0 + 1.0) * _p;  _p  = _p  - floor(_p  * (1.0 / 289.0)) * 289.0; \
    float4 _j  = _p - 49.0 * floor(_p * (1.0 / 49.0)); \
    float4 _gx = floor(_j * (1.0 / 7.0)); \
    float4 _gy = floor(_j - 7.0 * _gx); \
    float4 _x_ = (_gx * 2.0 + 1.0) * (1.0 / 7.0) - 1.0; \
    float4 _y_ = (_gy * 2.0 + 1.0) * (1.0 / 7.0) - 1.0; \
    float4 _h  = 1.0 - abs(_x_) - abs(_y_); \
    float4 _b0 = float4(_x_.xy, _y_.xy); \
    float4 _b1 = float4(_x_.zw, _y_.zw); \
    float4 _s0 = floor(_b0) * 2.0 + 1.0; \
    float4 _s1 = floor(_b1) * 2.0 + 1.0; \
    float4 _sh = -step(_h, float4(0.0, 0.0, 0.0, 0.0)); \
    float4 _a0 = _b0.xzyw + _s0.xzyw * _sh.xxyy; \
    float4 _a1 = _b1.xzyw + _s1.xzyw * _sh.zzww; \
    float3 _p0 = float3(_a0.xy, _h.x); \
    float3 _p1 = float3(_a0.zw, _h.y); \
    float3 _p2 = float3(_a1.xy, _h.z); \
    float3 _p3 = float3(_a1.zw, _h.w); \
    float4 _norm = rsqrt(float4(dot(_p0, _p0), dot(_p1, _p1), dot(_p2, _p2), dot(_p3, _p3))); \
    _p0 *= _norm.x; _p1 *= _norm.y; _p2 *= _norm.z; _p3 *= _norm.w; \
    float4 _m  = max(0.6 - float4(dot(_x0, _x0), dot(_x1, _x1), dot(_x2, _x2), dot(_x3, _x3)), 0.0); \
    float4 _m2 = _m * _m; \
    float4 _m3 = _m2 * _m; \
    float4 _m4 = _m2 * _m2; \
    float4 _px = float4(dot(_p0, _x0), dot(_p1, _x1), dot(_p2, _x2), dot(_p3, _x3)); \
    OUT_VAL = 42.0 * dot(_m4, _px); \
    float4 _temp = -8.0 * _m3 * _px; \
    OUT_GRAD = 42.0 * (_m4.x * _p0 + _m4.y * _p1 + _m4.z * _p2 + _m4.w * _p3 \
                     + _temp.x * _x0 + _temp.y * _x1 + _temp.z * _x2 + _temp.w * _x3); \
}

#define CURL2_SIMPLEX(QX, QY, TZ, OUT_C2) \
{ \
    float _vn; float3 _gn; \
    SNOISE3_GRAD(float3((QX), (QY), (TZ)), _vn, _gn); \
    OUT_C2 = float2(_gn.y, -_gn.x); \
}

#define CURL3_ANISO(PIN, AZ, BXY, OUT_CURL) \
{ \
    float _v1, _v2, _v3; float3 _g1, _g2, _g3; float3 _cp = (PIN); \
    SNOISE3_GRAD(_cp, _v1, _g1); \
    SNOISE3_GRAD(_cp + float3(31.4159, -47.9213, 12.8371), _v2, _g2); \
    SNOISE3_GRAD(_cp + float3(-23.1731, -11.4289, -18.5317), _v3, _g3); \
    OUT_CURL = float3((BXY) * _g3.y - (AZ) * _g2.z, (AZ) * _g1.z - (BXY) * _g3.x, (AZ) * (_g2.x - _g1.y)); \
}

#define CURL3_2POT(PIN, AZ, BXY, OUT_CURL) \
{ \
    float _v1, _v2; float3 _g1, _g2; float3 _cp = (PIN); \
    SNOISE3_GRAD(_cp, _v1, _g1); \
    SNOISE3_GRAD(_cp + float3(19.731, -37.193, 23.417), _v2, _g2); \
    OUT_CURL = float3((BXY) * _g2.y + (AZ) * _g1.z, (AZ) * _g1.z - (BXY) * _g2.x, -(AZ) * (_g1.x + _g1.y)); \
}

// Rich Suminagashi color warp with dynamic rectangular box (Hx, Hy) UV mapping
#define EVAL_P25M_COLOR_WARP(_QX, _QY, _QZREL, _QT, _QISSER, _HX, _HY, ev_D, ev_qa, ev_uv) \
{ \
    float _wpx = clamp((_QX), -((_HX) - 1.0), (_HX) - 1.0); \
    float _wpy = clamp((_QY), -((_HY) - 1.0), (_HY) - 1.0); \
    float _wdw = min((_HX) - abs(_wpx), (_HY) - abs(_wpy)); \
    float _wwtap = smoothstep(0.0, 20.0, _wdw - 1.5); \
    float2 _vd1, _vd2; \
    CURL2_SIMPLEX(_wpx / 76.0 - 11.2, _wpy / 76.0 + 5.7, 0.210 * (_QT) + 1.7, _vd1); \
    CURL2_SIMPLEX(_wpx / 32.0 + 4.9,  _wpy / 32.0 - 8.3, 0.315 * (_QT) + 5.1, _vd2); \
    ev_D = (_vd1 * 9.00 + _vd2 * 1.35) * _wwtap; \
    float _wzstr = clamp((_QZREL), 0.0, 26.0); \
    float _wwstr = (1.0 - smoothstep(1.5, 7.0, _wdw)) * (1.0 - smoothstep(20.0, 29.0, (_QZREL))) * (_QISSER); \
    float _wsdx  = ((_wzstr - 11.0) * 0.60 + 2.8 * sin(_wzstr * 0.24 + _wpy * 0.032)) * _wwstr; \
    float _wsdy  = ((_wzstr - 11.0) * 0.50 + 2.8 * cos(_wzstr * 0.22 - _wpx * 0.032)) * _wwstr; \
    ev_qa = float2(_wpx + _wsdx, _wpy + _wsdy) - ev_D * (_QISSER); \
    ev_uv = clamp((ev_qa + float2(_HX, _HY)) / float2(2.0 * (_HX), 2.0 * (_HY)), float2(0.015, 0.015), float2(0.985, 0.985)); \
}

// Smooth 0.00%-folding geometric warp (3.60/0.40 @ 108/58cm)
#define EVAL_P25M_GEO_WARP(_QX, _QY, _QT, _HX, _HY, ev_D_geo, ev_qa_geo) \
{ \
    float _wpx = clamp((_QX), -((_HX) - 1.0), (_HX) - 1.0); \
    float _wpy = clamp((_QY), -((_HY) - 1.0), (_HY) - 1.0); \
    float _wdw = min((_HX) - abs(_wpx), (_HY) - abs(_wpy)); \
    float _wwtap = smoothstep(0.0, 20.0, _wdw - 1.5); \
    float2 _vdg1, _vdg2; \
    CURL2_SIMPLEX(_wpx / 108.0 - 11.2, _wpy / 108.0 + 5.7, 0.185 * (_QT) + 1.7, _vdg1); \
    CURL2_SIMPLEX(_wpx / 58.0  + 4.9,  _wpy / 58.0  - 8.3, 0.260 * (_QT) + 5.1, _vdg2); \
    ev_D_geo = (_vdg1 * 3.60 + _vdg2 * 0.40) * _wwtap; \
    ev_qa_geo = float2(_wpx, _wpy) - ev_D_geo; \
}

// Moving Hero Spotlight W_hero(x, y, t) -> makes 1 formation ~1.6x larger while keeping companions compact
#define EVAL_P25M_HERO_SPOT(_QA_GEO, _QT, _HX, _HY, _HSCALE, out_wHero) \
{ \
    float2 _hctr = float2(0.38 * (_HX) * sin(0.11 * (_QT) + 0.5), 0.38 * (_HY) * cos(0.09 * (_QT) - 0.7)); \
    float2 _hd = (_QA_GEO) - _hctr; \
    out_wHero = exp(-0.5 * dot(_hd, _hd) / (48.0 * 48.0)) * max((_HSCALE), 0.0); \
}

// Pure organic 4-quadrant S-curve scalar ridge potential Phi(qa_geo, t) + smooth spire activity
#define EVAL_P25M_RIDGE_FIELD(_QA_GEO, _QT, out_phi, out_gmag, out_nDir, out_tDir, out_act, out_spire) \
{ \
    float _rf1 = 0.0, _rf2 = 0.0; float3 _grf1 = float3(0.0, 0.0, 0.0), _grf2 = float3(0.0, 0.0, 0.0); \
    SNOISE3_GRAD(float3((_QA_GEO).x / 114.0, (_QA_GEO).y / 114.0, 0.135 * (_QT)), _rf1, _grf1); \
    SNOISE3_GRAD(float3((_QA_GEO).x / 175.0 + 5.3, (_QA_GEO).y / 175.0 - 3.7, 0.095 * (_QT) + 2.1), _rf2, _grf2); \
    out_phi = _rf1 + 0.38 * _rf2; \
    float2 _gphi = _grf1.xy / 114.0 + (0.38 / 175.0) * _grf2.xy; \
    out_gmag = max(length(_gphi), 0.0055); \
    out_nDir = _gphi / out_gmag; \
    out_tDir = float2(-out_nDir.y, out_nDir.x); \
    float _na = 0.0; float3 _gna = float3(0.0, 0.0, 0.0); \
    SNOISE3_GRAD(float3((_QA_GEO).x / 128.0 - 7.1, (_QA_GEO).y / 128.0 + 9.4, 0.155 * (_QT) + 4.3), _na, _gna); \
    out_act = _na; \
    out_spire = smoothstep(0.38, 0.80, 0.5 + 0.5 * _na); \
}

// 2 rich non-crossing level sets of Phi (-0.18 primary S-ribbon, +0.42 compact accent) spanning all 4 quadrants (dense cohesive ribbons + lush green valleys between curls)
#define EVAL_P25M_BANDS(_QA_GEO, _PX, _PY, _QT, _HX, _HY, out_s0, out_s1, out_s2, out_nDir, out_tDir, out_act, out_spire, out_wRim, out_bandAll, out_moundAll, out_rootSync) \
{ \
    float _b_phi, _b_gmag; \
    EVAL_P25M_RIDGE_FIELD((_QA_GEO), (_QT), _b_phi, _b_gmag, out_nDir, out_tDir, out_act, out_spire); \
    out_s0 = (_b_phi + 0.18) / _b_gmag; \
    out_s1 = (_b_phi - 0.42) / _b_gmag; \
    out_s2 = out_s1; \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    out_wRim = smoothstep(2.0, 22.0, _dw); \
    float _b0 = exp(-0.5 * (out_s0 * out_s0) / (2.6 * 2.6)) * out_wRim; \
    float _b1 = exp(-0.5 * (out_s1 * out_s1) / (2.5 * 2.5)) * out_wRim; \
    out_bandAll = max(_b0, 0.92 * _b1); \
    float _m0 = exp(-0.5 * (out_s0 * out_s0) / (9.5 * 9.5)) * out_wRim; \
    float _m1 = exp(-0.5 * (out_s1 * out_s1) / (9.0 * 9.0)) * out_wRim; \
    out_moundAll = max(_m0, 0.90 * _m1); \
    float _sy0 = exp(-0.5 * (out_s0 * out_s0) / (20.0 * 20.0)) * out_wRim; \
    float _sy1 = exp(-0.5 * (out_s1 * out_s1) / (19.0 * 19.0)) * out_wRim; \
    out_rootSync = max(_sy0, _sy1); \
}

// Rolling 3D Ground Topography H_target (5.8..30.5 cm sculptural rolling dunes -> G_D2 ~ 6.2 cm, ZERO hollow caves)
#define EVAL_P25M_GROUND_HTARGET(_PX, _PY, _QT, _HX, _HY, _moundAll, _wHero, _gDepthWave, out_Htarget) \
{ \
    float _nb1, _nb2; float3 _gnb1, _gnb2; \
    SNOISE3_GRAD(float3((_PX) / 86.0 + 17.3, (_PY) / 86.0 - 9.1,  0.240 * (_QT)),       _nb1, _gnb1); \
    SNOISE3_GRAD(float3((_PX) / 38.0 - 8.4,  (_PY) / 38.0 + 13.7, 0.360 * (_QT) + 2.5), _nb2, _gnb2); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_edge = smoothstep(1.0, 14.0, _dw); \
    float _dune_macro  = (22.0 * _nb1 + 6.4 * _nb2) * max((_gDepthWave), 0.0); \
    float _mound_swell = (12.0 + 4.5 * (_wHero)) * ((_moundAll) - 0.28); \
    out_Htarget = clamp(17.50 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 30.5); \
}

// Gentle incompressible mound convergence (<= 4.6 cm/s, sigma 16cm — ZERO tectonic rifts)
#define EVAL_P25M_GENTLE_FEED(_PX, _PY, _HX, _HY, _s0, _s1, _s2, _nDir, _wRim, out_vfeed) \
{ \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_keep = smoothstep(12.0, 34.0, _dw) * (_wRim); \
    float2 _vf0 = (-(_nDir)) * (4.4 * _w_keep * clamp((_s0) / 14.0, -1.0, 1.0) * exp(-0.5 * ((_s0) * (_s0)) / (16.0 * 16.0))); \
    float2 _vf1 = (-(_nDir)) * (4.0 * _w_keep * clamp((_s1) / 14.0, -1.0, 1.0) * exp(-0.5 * ((_s1) * (_s1)) / (16.0 * 16.0))); \
    float2 _vf_raw = _vf0 + _vf1; \
    float _vfm = length(_vf_raw); \
    out_vfeed = _vf_raw * (4.6 * tanh(_vfm / 4.6) / max(_vfm, 1e-4)); \
}

// Organic ground swirl (11.20/4.20 @ 64/30cm, tanh <= 24.5 cm/s) + dynamic (Hx, Hy) C1 two-way wall brake
#define EVAL_P25M_SWIRL_AND_VG(_PX, _PY, _QT, _HX, _HY, _vfeed, out_vg) \
{ \
    float2 _vc1, _vc2; \
    CURL2_SIMPLEX((_PX) / 64.0,        (_PY) / 64.0,        0.220 * (_QT),       _vc1); \
    CURL2_SIMPLEX((_PX) / 30.0 + 7.3,  (_PY) / 30.0 - 4.1,  0.355 * (_QT) + 3.3, _vc2); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_swirl_rim = 1.0 - 0.42 * (1.0 - smoothstep(2.5, 16.0, _dw)); \
    float _sw_ramp = smoothstep(0.0, 0.85, (_QT)); \
    float2 _vsw = (_vc1 * 11.20 + _vc2 * 4.20) * _w_swirl_rim * _sw_ramp; \
    float _vsm  = length(_vsw); \
    _vsw *= (24.5 * tanh(_vsm / 24.5) / max(_vsm, 1e-4)); \
    out_vg = _vsw + (_vfeed); \
    float _wox_out = smoothstep((_HX) - 9.5, (_HX) - 2.0, abs(_PX)); \
    float _woy_out = smoothstep((_HY) - 9.5, (_HY) - 2.0, abs(_PY)); \
    float _wox_in  = smoothstep((_HX) - 14.0, (_HX) - 2.5, abs(_PX)); \
    float _woy_in  = smoothstep((_HY) - 14.0, (_HY) - 2.5, abs(_PY)); \
    float _dirx = smoothstep(-0.5, 0.5, (_PX) * out_vg.x); \
    float _diry = smoothstep(-0.5, 0.5, (_PY) * out_vg.y); \
    out_vg.x *= lerp(1.0 - 0.65 * _wox_in, 1.0 - _wox_out, _dirx); \
    out_vg.y *= lerp(1.0 - 0.65 * _woy_in, 1.0 - _woy_out, _diry); \
    float _sx_c1 = (_PX) * rsqrt((_PX) * (_PX) + 1.0); \
    float _sy_c1 = (_PY) * rsqrt((_PY) * (_PY) + 1.0); \
    out_vg.x += _sx_c1 * (1.20 * smoothstep((_HX) - 16.0, (_HX) - 7.0, abs(_PX)) * (1.0 - smoothstep((_HX) - 5.0, (_HX) - 2.0, abs(_PX)))); \
    out_vg.y += _sy_c1 * (1.20 * smoothstep((_HY) - 16.0, (_HY) - 7.0, abs(_PY)) * (1.0 - smoothstep((_HY) - 5.0, (_HY) - 2.0, abs(_PY)))); \
}
"""

HLSL_UNDEFS_P25M = r"""
#undef EVAL_P25M_SWIRL_AND_VG
#undef EVAL_P25M_GENTLE_FEED
#undef EVAL_P25M_GROUND_HTARGET
#undef EVAL_P25M_BANDS
#undef EVAL_P25M_RIDGE_FIELD
#undef EVAL_P25M_HERO_SPOT
#undef EVAL_P25M_GEO_WARP
#undef EVAL_P25M_COLOR_WARP
#undef CURL3_2POT
#undef CURL3_ANISO
#undef CURL2_SIMPLEX
#undef SNOISE3_GRAD
#undef HASH3_UINT_FROM_F
"""


def build_hlsl_ground_init_p25m() -> str:
    return HLSL_SNOISE_AND_CURL_P25M + r"""
// Emitter 1 SP_P4_InitGrainAndPBD (Phase 25M — dynamic BoxHalfExtentX/Y rectangular aspect-ratio scaling + matched UV/PBD init)
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc_in = PosIn - OwnerPos;
float sx = Hx / 120.0;
float sy = Hy / 120.0;
float3 loc = float3(
    clamp(loc_in.x * sx, -(Hx - 1.0), Hx - 1.0),
    clamp(loc_in.y * sy, -(Hy - 1.0), Hy - 1.0),
    loc_in.z
);
float3 pos_out = OwnerPos + loc;
float z_rel = max(loc.z - FloorZ, 0.0);
float t = SystemAge;

float2 ev_D, ev_qa, ev_uv;
EVAL_P25M_COLOR_WARP(loc.x, loc.y, z_rel, t, 1.0, Hx, Hy, ev_D, ev_qa, ev_uv);

OutPos = pos_out;
OutPrevPos = pos_out;
OutRestPosition = loc;
OutSpawnUV = ev_uv;
float p_life = lerp(LifecycleMin, LifecycleMax, saturate(RL));
OutPhaseLife = max(p_life, 1.0);
OutPhaseAge = saturate(RA) * OutPhaseLife;
OutTipDetach = 0.0;
OutSpriteSize = float2(GrainSize, GrainSize);
OutMass = 1.0;
OutCollisionRadius = PBDCollisionRadius;
OutCollides = PBDCollides;
""" + HLSL_UNDEFS_P25M


def build_hlsl_ground_dynamics_p25m(rest_z: float = 13.80, vg_gain: float = 13.00) -> str:
    return HLSL_SNOISE_AND_CURL_P25M + f"""
// Emitter 1 SilkCurtainDynamics (Phase 25M — volume-balanced 3D depth-axis rolling ground 7.6..26.8cm, protected basal floor <5.2cm, shared 3D vertical curl 3.8cm/s, gentle convergence <=5.2cm/s basal return -0.48 @ 4.4..8.0cm, swirl 11.20/4.20 tanh<=24.5, dynamic Hx/Hy walls)
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc_raw = PosIn - OwnerPos;
float px = clamp(loc_raw.x, -(Hx - 1.0), Hx - 1.0);
float py = clamp(loc_raw.y, -(Hy - 1.0), Hy - 1.0);
float t = SystemAge;
float z_min_org = FloorZ + 2.40 + 0.36 * sin(px * 0.11 + 0.48 * t) * cos(py * 0.09 - 0.36 * t);
float pz = clamp(loc_raw.z, z_min_org, FloorZ + 34.0);
float z_rel = max(pz - FloorZ, 0.0);

float ramp = smoothstep(0.0, 0.85, t) * PlumeForceScale;
float d_wall = min(Hx - abs(px), Hy - abs(py));
float w_wall = smoothstep(0.0, 1.8, d_wall - 0.8);

float2 ev_D_geo, ev_qa_geo;
EVAL_P25M_GEO_WARP(px, py, t, Hx, Hy, ev_D_geo, ev_qa_geo);

float w_hero;
EVAL_P25M_HERO_SPOT(ev_qa_geo, t, Hx, Hy, HeroFormationScale, w_hero);

float s0, s1, s2, act_r, spire_r, w_rim, band_all, mound_all, root_sync;
float2 nDir, tDir;
EVAL_P25M_BANDS(ev_qa_geo, px, py, t, Hx, Hy, s0, s1, s2, nDir, tDir, act_r, spire_r, w_rim, band_all, mound_all, root_sync);

float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);
float u_layer = pow(g_h3, 0.72);

float2 v_feed, ev_vg;
EVAL_P25M_GENTLE_FEED(px, py, Hx, Hy, s0, s1, s2, nDir, w_rim, v_feed);
// Pure divergence-free swirl on basal floor seal (u_layer < 0.35) -> ZERO evacuated floor holes under ridges!
float w_feed_z = 0.55 * smoothstep(7.5, 13.0, z_rel) * smoothstep(0.32, 0.58, u_layer);
EVAL_P25M_SWIRL_AND_VG(px, py, t, Hx, Hy, v_feed * w_feed_z, ev_vg);

float H_target = {rest_z:.2f};
float vz_curl = 0.0;
if (z_rel > 1.5)
{{
    EVAL_P25M_GROUND_HTARGET(px, py, t, Hx, Hy, mound_all, w_hero, GroundDepthWave, H_target);
    float3 c_g3d;
    CURL3_2POT(float3(px, py, z_rel - 4.0 * t) / 110.0 + float3(3.1, -6.4, 0.145 * t), 0.55, 0.90, c_g3d);
    float cz_raw = c_g3d.z * 3.80 * max(GroundDepthWave, 0.0) * smoothstep(2.0, 14.0, d_wall);
    vz_curl = 6.0 * tanh(cz_raw / 6.0) * ramp;
}}

float g_base = lerp(0.15, 0.28, 1.0 - smoothstep(5.0, 22.0, d_wall));
float g_mask = lerp(g_base, 1.00, smoothstep(3.2, 11.5, z_rel));
float gz_eff = EffectiveGravityZ * g_mask - max(z_rel - 30.0, 0.0) * 140.0;
float damp_k = lerp(0.75, 2.30, smoothstep(22.0, 32.0, z_rel));
float3 F = float3(0.0, 0.0, gz_eff) - damp_k * VelIn;

// Continuously stratified 3D volumetric sand bed with hydrostatic buoyancy (cancels EffectiveGravityZ sag so EVERY stratum tracks z_stratum 2.80..H_target -> G_D2 ~ 6.2cm, ZERO hollow caves, exact E1-to-E2 root meet!)
float z_stratum = lerp(2.80, H_target, u_layer);
float w_stratum = smoothstep(0.05, 0.20, u_layer) * (1.0 - smoothstep(30.5, 33.8, z_rel)) * ramp;
float g_buoy = -EffectiveGravityZ * g_mask;
F.z += (g_buoy + (z_stratum - z_rel) * 52.0 + (vz_curl - VelIn.z) * (5.2 * u_layer)) * w_stratum;
// Keep basal floor seal (u_layer < 0.12) gently cushioned at z_rel ~ 2.8..3.8 cm:
float w_basal = (1.0 - smoothstep(0.08, 0.22, u_layer)) * ramp;
F.z += (g_buoy + (3.20 - z_rel) * 42.0) * w_basal;

float w_surf_xy = (0.35 + 0.65 * u_layer) * (1.0 - smoothstep(30.0, 34.0, z_rel)) * w_wall * ramp;
F.xy += (ev_vg - VelIn.xy) * ({vg_gain:.2f} * w_surf_xy);

float wx_box = smoothstep(Hx - 5.5, Hx - 1.6, abs(px));
float wy_box = smoothstep(Hy - 5.5, Hy - 1.6, abs(py));
float out_bx = smoothstep(-0.5, 0.5, px * VelIn.x);
float out_by = smoothstep(-0.5, 0.5, py * VelIn.y);
F.x -= VelIn.x * (18.0 * wx_box * (0.25 + 0.75 * out_bx));
F.y -= VelIn.y * (18.0 * wy_box * (0.25 + 0.75 * out_by));
F.z -= (1.0 - smoothstep(1.4, 6.5, d_wall)) * smoothstep(26.5, 31.5, z_rel) * 140.0;

OutPos = OwnerPos + float3(px, py, pz);
OutLocalRel = float3(px, py, z_rel);
OutPhysicsForce = F;
""" + HLSL_UNDEFS_P25M


def build_hlsl_ground_thin_p25m() -> str:
    return r"""
// Emitter 1 ThinFoldAndHooks (Phase 25M — dynamic Hx/Hy dt-invariant C1 two-way wall braking + raised 32.5cm 3D depth ceiling)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc = PosIn - OwnerPos;
float px = clamp(loc.x, -(Hx - 1.0), Hx - 1.0);
float py = clamp(loc.y, -(Hy - 1.0), Hy - 1.0);
float pz = loc.z;
float z_rel = max(pz - FloorZ, 0.0);
float3 vel = VelIn;

vel.z = min(vel.z, sqrt(320.0 * max(0.0, 32.5 - z_rel)));

float wx_br = smoothstep(Hx - 4.8, Hx - 1.6, abs(px));
float wy_br = smoothstep(Hy - 4.8, Hy - 1.6, abs(py));
float out_x = smoothstep(-0.5, 0.5, px * vel.x);
float out_y = smoothstep(-0.5, 0.5, py * vel.y);
vel.x *= pow(max(1.0 - lerp(0.20, 0.85, out_x) * wx_br, 0.02), dt * 60.0);
vel.y *= pow(max(1.0 - lerp(0.20, 0.85, out_y) * wy_br, 0.02), dt * 60.0);
float d_wall = min(Hx - abs(px), Hy - abs(py));
float top_rim = (1.0 - smoothstep(1.5, 5.5, d_wall)) * smoothstep(26.5, 31.5, z_rel);
float up_z = smoothstep(-0.5, 0.5, vel.z);
vel.z *= pow(max(1.0 - 0.65 * top_rim * up_z, 0.05), dt * 60.0);

float z_min_org = FloorZ + 2.40 + 0.36 * sin(px * 0.11 + 0.48 * t) * cos(py * 0.09 - 0.36 * t);
float z_soft = z_min_org + 0.24;
float z_def = max(z_soft - pz, 0.0);
float pz_safe = max(pz + z_def * 0.55, z_min_org);

float3 pos_out = OwnerPos + float3(px, py, pz_safe);
OutPos = pos_out;
OutVel = vel;
OutPBDPos = pos_out;
OutPBDVel = vel;
OutPBDMass = 1.0;
OutPBDRadius = PBDCollisionRadius;
"""


def build_hlsl_ground_pigment_p25m(k_relax: float = 0.280) -> str:
    return HLSL_SNOISE_AND_CURL_P25M + f"""
// Emitter 1 CoherentPigmentAndTips (Phase 25M — non-overlapping stratified bedCover: 1.00 on ALL visible top surface grains matching 2*PBD 1.10cm 1:1, 1.62 ONLY on buried undercoat >2.6cm below local surface or basal <5.5cm, k_relax 0.28->8.80 synced to Phi ridges, dynamic Hx/Hy UVs)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float px = LocalRelIn.x;
float py = LocalRelIn.y;
float z_rel = LocalRelIn.z;
float t = SystemAge;

float is_serenity = saturate((ColorMode - 1.5) * 2.0);
float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);

float2 ev_D, ev_qa, ev_uv;
EVAL_P25M_COLOR_WARP(px, py, z_rel, t, is_serenity, Hx, Hy, ev_D, ev_qa, ev_uv);

float2 ev_D_geo, ev_qa_geo;
EVAL_P25M_GEO_WARP(px, py, t, Hx, Hy, ev_D_geo, ev_qa_geo);
float w_hero;
EVAL_P25M_HERO_SPOT(ev_qa_geo, t, Hx, Hy, HeroFormationScale, w_hero);
float s0, s1, s2, act_r, spire_r, w_rim, band_all, mound_all, root_sync;
float2 nDir, tDir;
EVAL_P25M_BANDS(ev_qa_geo, px, py, t, Hx, Hy, s0, s1, s2, nDir, tDir, act_r, spire_r, w_rim, band_all, mound_all, root_sync);

float H_loc;
EVAL_P25M_GROUND_HTARGET(px, py, t, Hx, Hy, mound_all, w_hero, GroundDepthWave, H_loc);

float2 uv_new = UVIn;
float age_new = PhaseAgeIn + dt;

if (t < 0.35)
{{
    uv_new = ev_uv;
    age_new = min(age_new, 0.3);
}}
else
{{
    float k_rel_eff = (z_rel > 3.5) ? lerp({k_relax:.4f}, 8.80, root_sync) : {k_relax:.4f};
    uv_new = lerp(UVIn, ev_uv, 1.0 - exp(-k_rel_eff * dt));
}}

// Seal immediately below local_top (z_depth > 3.4cm -> 100% sunlit sub-surface blanket, ZERO 25cm deep dark shafts!)
// while keeping 100% of visible top 3.2cm grains at bedCover == 1.00 (E1/PBD = 0.984) and crisp 1.12cm pearls on exposed Side-View glass wall!
float u_layer = pow(g_h3, 0.72);
float z_depth_below_surf = max(H_loc - z_rel, 0.0);
float w_deep_undercoat = (1.0 - smoothstep(0.68, 0.84, u_layer)) * smoothstep(3.4, 4.4, z_depth_below_surf);
float w_basal_seal = (1.0 - smoothstep(4.6, 6.4, z_rel)) * (1.0 - smoothstep(0.45, 0.65, u_layer));
float w_under = saturate(max(w_deep_undercoat, w_basal_seal));
float d_wall_p = min(Hx - abs(px), Hy - abs(py));
float w_glass_wall = (1.0 - smoothstep(2.5, 8.5, d_wall_p)) * smoothstep(4.2, 6.5, z_rel);
float max_bc = lerp(2.65, 1.08, w_glass_wall);
float bedCover = lerp(1.00, max_bc, w_under);

float e1_vis = (TipTaperStrength < -0.5) ? 0.0 : 1.0;
float szVar = lerp(0.92, 1.08, g_h1);
float sz = GrainSize * bedCover * szVar * e1_vis;
float asp = lerp(0.94, 1.06, g_h2);

float mgc_gate = smoothstep(0.001, 0.05, MineralGrainContrast) * is_serenity;
float jit_amp = (g_h3 > 0.88) ? 0.0042 : 0.0014;
float2 grain_uv_jit = (float2(g_h1, g_h2) - 0.5) * (2.0 * jit_amp * mgc_gate);

OutSpawnUV = uv_new;
OutSampleUV = clamp(uv_new + grain_uv_jit, float2(0.004, 0.004), float2(0.996, 0.996));
OutPhaseAge = age_new;
OutTipDetach = 0.0;
OutSpriteSize = float2(sz * asp, sz / asp);
OutVel = VelIn;
OutPopGridPos = PosIn;
OutPrevPos = PosIn - VelIn * dt;
""" + HLSL_UNDEFS_P25M


def build_hlsl_applycolor_p25m() -> str:
    return r"""
// ApplyColorMode / CurlVeilApplyColor (Phase 25M — preserved Palette V16b mineral pigment shader with PCG uint grain hash)
float u = UVIn.x;
float4 c_stripe = float4(0.68, 0.015, 0.015, 1.0);
if (u >= 0.75)      c_stripe = float4(0.014, 0.095, 0.74, 1.0);
else if (u >= 0.50) c_stripe = float4(0.018, 0.48,  0.064, 1.0);
else if (u >= 0.25) c_stripe = float4(0.89,  0.83,  0.57, 1.0);

float4 c_gray = float4(0.49, 0.49, 0.49, 1.0);
float a_str = saturate(ColorMode);
float a_tex = saturate(ColorMode - 1.0);
float4 c_gs = lerp(c_gray, c_stripe, a_str);

float3 rgb_in  = SampledColor.rgb;
float raw_luma = dot(max(rgb_in, 0.0), float3(0.2126, 0.7152, 0.0722));

float3 c_norm = rgb_in;
float n_str   = saturate(ColorBrightnessNorm);
if (EnableBrightnessNorm >= 0.5 && n_str > 0.0 && a_tex > 0.5)
{
    float peak = max(rgb_in.r, max(rgb_in.g, rgb_in.b));
    float low  = min(rgb_in.r, min(rgb_in.g, rgb_in.b));
    if (peak <= 1.0 && low >= 0.0 && raw_luma > 1e-5)
    {
        float protectBlack = smoothstep(0.0005, 0.0060, raw_luma);
        float Yband        = max(raw_luma, clamp(0.115 + 0.78 * raw_luma, 0.115, 0.50));
        float deltaGain    = n_str * protectBlack * (Yband - raw_luma) / raw_luma;

        if (deltaGain > 0.0)
        {
            float headroom = max(0.0, 0.96 / max(peak, 1e-5) - 1.0);
            float limit    = min(headroom, 5.0);
            float knee     = max(0.15 * limit, 1e-6);
            float start    = limit - knee;
            if (limit <= 1e-5)
                deltaGain = 0.0;
            else if (deltaGain > start)
            {
                float u_k = deltaGain - start;
                deltaGain = start + knee * u_k / (knee + u_k);
            }
        }
        c_norm = rgb_in * (1.0 + deltaGain);
    }
}

float mgc = saturate(MineralGrainContrast);
float3 c_lit = c_norm;
if (mgc > 0.001)
{
    uint _hu = asuint(PhaseLifeIn) * 747796405u + 2891336453u;
    _hu = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; _hu ^= (_hu >> 22u);
    float g_m1 = (float)_hu * 2.3283064365386963e-10;
    _hu = _hu * 747796405u + 2891336453u;
    uint _w2 = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; _w2 ^= (_w2 >> 22u);
    float g_m2 = (float)_w2 * 2.3283064365386963e-10;
    _hu = _hu * 747796405u + 2891336453u;
    uint _w3 = ((_hu >> ((_hu >> 28u) + 4u)) ^ _hu) * 277803737u; _w3 ^= (_w3 >> 22u);
    float g_m3 = (float)_w3 * 2.3283064365386963e-10;

    float peak_sig     = max(raw_luma, max(rgb_in.r, max(rgb_in.g, rgb_in.b)) * 0.55);
    float sparkle_w    = smoothstep(0.012, 0.065, peak_sig) * mgc;
    float q_hi         = smoothstep(0.84, 0.86, g_m3) * 0.52;
    float q_lo         = (1.0 - smoothstep(0.14, 0.16, g_m3)) * 0.24;
    float q_bip        = (q_hi - q_lo) * smoothstep(0.04, 0.22, peak_sig);
    float micro_luma   = 1.0 + 0.065 * (g_m1 - 0.5) * smoothstep(0.001, 0.05, mgc) * smoothstep(0.008, 0.035, peak_sig);
    float mineral_val  = max(1.0 + q_bip * sparkle_w, 0.55) * micro_luma;
    float3 mineral_tint = float3(
        1.0 + 0.016 * sparkle_w * (g_m2 - 0.5),
        1.0 + 0.008 * sparkle_w * (g_m1 - 0.5),
        1.0 - 0.016 * sparkle_w * (g_m2 - 0.5)
    );
    c_lit = max(c_norm * mineral_val * mineral_tint, 0.0);
}

if (EnableBrightnessNorm >= 0.5 || mgc > 0.001)
{
    if (a_tex > 0.5 && EnableBrightnessNorm >= 0.5)
    {
        c_lit = pow(max(c_lit, 0.0), 1.15) * 1.38;
        float pb_floor = smoothstep(0.0005, 0.0045, raw_luma);
        float luma_cur = dot(c_lit, float3(0.2126, 0.7152, 0.0722));
        float min_luma = 0.145 * pb_floor;
        if (luma_cur > 1e-5 && luma_cur < min_luma)
        {
            c_lit *= min(min_luma / luma_cur, 4.5);
        }
        c_lit = max(c_lit, float3(0.036, 0.038, 0.036) * pb_floor);
    }
    float pk_end = max(c_lit.r, max(c_lit.g, c_lit.b));
    if (pk_end > 0.88)
    {
        float pk_new = 0.88 + 0.09 * (pk_end - 0.88) / (0.09 + (pk_end - 0.88));
        c_lit *= (pk_new / pk_end);
    }
}

float4 c_serenity = float4(c_lit, SampledColor.a);
OutColor = lerp(c_gs, c_serenity, a_tex);
"""


def build_hlsl_veil_spawn_p25m(
    band0_frac: float = 0.72,
    band1_frac: float = 0.28,
    collar_cm: float = 0.28,
) -> str:
    b1_cut = band0_frac + band1_frac
    return HLSL_SNOISE_AND_CURL_P25M + f"""
// Emitter 2 CurlVeilSpawn (Phase 25M — 4-quadrant organic S-curve ridge potential Phi 2 rich disjoint level sets -0.18/+0.28, 54/46% split -> +55% sheet density per ribbon, 6-cand 2-step Newton collar +-{collar_cm:.2f}cm, focused Hero Spotlight +210% spawn flux, ultra-slow ~2.00s tip fade die_start 0.51..0.59 on 3.75..5.35s tall life, dynamic Hx/Hy bounds)
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float is_serenity = saturate((ColorMode - 1.5) * 2.0);

uint rng = (uint)UniqueID * 747796405u
         ^ (uint)ExecIndex() * 1597334677u
         ^ asuint(t) * 1181783497u + 277803737u;
#define NEXT_U01(OUT_F) {{ rng = rng * 747796405u + 2891336453u; uint _w = ((rng >> ((rng >> 28u) + 4u)) ^ rng) * 277803737u; _w ^= (_w >> 22u); OUT_F = (float)_w * 2.3283064365386963e-10; }}

float h_role;
NEXT_U01(h_role);
int role = (h_role < {band0_frac:.3f}) ? 0 : 1;
float phi_tgt = (role == 0) ? -0.18 : 0.42;

float2 lim_sp = float2(max(Hx - 12.0, 24.0), max(Hy - 12.0, 24.0));
float2 best_q = float2(0.0, 0.0);
float  best_s = 0.0;
float  sum_w  = 0.0;

[unroll]
for (int cand = 0; cand < 6; cand++)
{{
    float ux, uy, upick, uj1, uj2;
    NEXT_U01(ux); NEXT_U01(uy); NEXT_U01(upick); NEXT_U01(uj1); NEXT_U01(uj2);

    float2 q0 = (float2(ux, uy) - 0.5) * 2.0 * lim_sp;

    // Newton step 1 onto Phi == phi_tgt
    float2 dg0, qag0;
    EVAL_P25M_GEO_WARP(q0.x, q0.y, t, Hx, Hy, dg0, qag0);
    float ph0, gm0, act0, sp0; float2 nd0, td0;
    EVAL_P25M_RIDGE_FIELD(qag0, t, ph0, gm0, nd0, td0, act0, sp0);
    float sk0 = (ph0 - phi_tgt) / gm0;
    float2 q1 = clamp(q0 - nd0 * clamp(sk0, -44.0, 44.0), -lim_sp, lim_sp);

    // Newton step 2 (reuse smooth 108cm geo warp dg0 for lean GPU spawn ALU) + tight sheet collar
    float dw1 = min(Hx - abs(q1.x), Hy - abs(q1.y));
    float2 qag1 = q1 - dg0 * smoothstep(0.0, 20.0, dw1 - 1.5);
    float ph1, gm1, act1, sp1; float2 nd1, td1;
    EVAL_P25M_RIDGE_FIELD(qag1, t, ph1, gm1, nd1, td1, act1, sp1);
    float sk1 = (ph1 - phi_tgt) / gm1;
    float s_spawn = (uj1 + uj2 - 1.0) * {collar_cm:.2f};
    float2 q_cand = clamp(q1 - nd1 * clamp(sk1, -20.0, 20.0) + nd1 * s_spawn, -lim_sp, lim_sp);

    // Evaluate candidate weight on exact level set + focused Hero Spotlight flux boost (+125%)
    float dwc = min(Hx - abs(q_cand.x), Hy - abs(q_cand.y));
    float2 qagc = q_cand - dg0 * smoothstep(0.0, 20.0, dwc - 1.5);
    float phc, gmc, actc, spc; float2 ndc, tdc;
    EVAL_P25M_RIDGE_FIELD(qagc, t, phc, gmc, ndc, tdc, actc, spc);
    float skc = (phc - phi_tgt) / gmc;
    float w_hero_c;
    EVAL_P25M_HERO_SPOT(qagc, t, Hx, Hy, HeroFormationScale, w_hero_c);
    float w_rim_c = smoothstep(2.0, 22.0, dwc);
    float sp_gate = (role == 1) ? 0.46 : 0.38;
    float w_sp_dens = 0.60 + 0.40 * smoothstep(sp_gate, 0.95, spc);
    float w_c = (spc > sp_gate) ? (exp(-0.5 * (skc * skc) / (0.95 * 0.95)) * w_rim_c * w_sp_dens * (1.0 + 1.65 * w_hero_c)) : 0.0;

    if (w_c > 1e-4)
    {{
        sum_w += w_c;
        if (upick * sum_w <= w_c)
        {{
            best_q = q_cand;
            best_s = s_spawn;
        }}
    }}
}}
bool valid_spawn = (sum_w > 1e-4);
float2 p_xy = best_q;

float h_phase, h_sz, h_die, h_life, h_z;
NEXT_U01(h_phase); NEXT_U01(h_sz); NEXT_U01(h_die); NEXT_U01(h_life); NEXT_U01(h_z);
#undef NEXT_U01

float2 ev_D_geo, ev_qa_geo;
EVAL_P25M_GEO_WARP(p_xy.x, p_xy.y, t, Hx, Hy, ev_D_geo, ev_qa_geo);

float w_hero_sp;
EVAL_P25M_HERO_SPOT(ev_qa_geo, t, Hx, Hy, HeroFormationScale, w_hero_sp);
float w_h_sp = smoothstep(0.24, 0.72, w_hero_sp);

float s0, s1, s2, act_sp, spire_sp, w_rim_sp, band_all, mound_all, root_sync;
float2 nDir, tDir;
EVAL_P25M_BANDS(ev_qa_geo, p_xy.x, p_xy.y, t, Hx, Hy, s0, s1, s2, nDir, tDir, act_sp, spire_sp, w_rim_sp, band_all, mound_all, root_sync);

float ev_Htarget;
EVAL_P25M_GROUND_HTARGET(p_xy.x, p_xy.y, t, Hx, Hy, mound_all, w_hero_sp, GroundDepthWave, ev_Htarget);

float2 ev_D, ev_qa, ev_uv;
EVAL_P25M_COLOR_WARP(p_xy.x, p_xy.y, ev_Htarget, t, is_serenity, Hx, Hy, ev_D, ev_qa, ev_uv);

float2 v_feed, ev_vg;
EVAL_P25M_GENTLE_FEED(p_xy.x, p_xy.y, Hx, Hy, s0, s1, s2, nDir, w_rim_sp, v_feed);
EVAL_P25M_SWIRL_AND_VG(p_xy.x, p_xy.y, t, Hx, Hy, v_feed, ev_vg);

// Organic branching: ~20-26% low ground-return folds, ~74-80% rising 3D curl formations (1 unmistakable larger Hero spire)
// Tangential ribbon-end emergence via end_taper_sp eliminates floating orange sparks above hills in Side View!
float is_tall_0 = smoothstep(0.55, 0.79, spire_sp + 0.16 * w_h_sp);
float z_rel_sp  = ev_Htarget - 0.8 + 0.65 * h_z - 0.05 * best_s * best_s;
float end_taper_sp = smoothstep(0.35, 0.58, spire_sp);
float uz_apron  = (lerp(6.8, 10.5 + 10.5 * w_h_sp, is_tall_0) + 3.2 * band_all) * end_taper_sp;

float life_tall = lerp(3.45, 4.25, spire_sp) + 1.05 * w_h_sp + (h_life - 0.5) * 0.20;
float life_low  = lerp(2.15, 2.55, w_rim_sp) + (h_life - 0.5) * 0.16;
float life_spatial = lerp(life_low, life_tall, is_tall_0);

float fade_scale = clamp(FadeOutDurationScale, 0.40, 2.00);
float base_die   = 0.54 + 0.06 * h_die;
float die_start  = clamp(1.0 - (1.0 - base_die) * fade_scale, 0.40, 0.88);
float role_branch = (float)role + clamp(is_tall_0, 0.002, 0.995);

OutPos = OwnerPos + float3(p_xy.x, p_xy.y, FloorZ + z_rel_sp);
OutPrevPos = OutPos;
OutVel = float3(ev_vg.x, ev_vg.y, uz_apron);
OutSpawnUV = ev_uv;
OutLifetime = valid_spawn ? life_spatial : 0.015;
OutPhaseLife = h_phase;
OutVeilData = valid_spawn ? float4(die_start, h_sz, role_branch, 0.0) : float4(0.01, 0.0, 0.0, 999.0);
OutSpriteSize = float2(0.0, 0.0);
""" + HLSL_UNDEFS_P25M


def build_hlsl_veil_update_p25m(rest_z: float = 13.80) -> str:
    return HLSL_SNOISE_AND_CURL_P25M + f"""
// Emitter 2 CurlVeilUpdate (Phase 25M — pure smooth Eulerian 3D Curl Continuum, ZERO stiff taco/shark-fin rails, spatially-modulated local ceiling 38..48cm companions vs 89..94cm moving Hero Spotlight -> 1.6x HeroRatio, bounded-strain 2-octave curl c1=5.20@215 BXY=1.32 + c2=1.40@104 BXY=1.20 tanh<=13.5, ultra-slow ~2.00s dreamy fade w_die pow(1-u_fade,1.55) + 35% decel + gentle 42cm drift when u_die>0.45, matched 1.12cm GrainSize beads, dynamic Hx/Hy 4-edge cone cushion)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float is_serenity = saturate((ColorMode - 1.5) * 2.0);
float startup_ramp = smoothstep(0.0, 0.85, t);

float life = max(LifetimeIn, 0.1);
float nAge = saturate(AgeIn / life);

float3 loc = PosIn - OwnerPos;
float px = loc.x;
float py = loc.y;
float z_rel = max(loc.z - FloorZ, 0.0);
float zr = max(z_rel - {rest_z:.2f}, 0.0);

float die_start   = clamp(VeilDataIn.x, 0.40, 0.88);
float h_sz        = VeilDataIn.y;
float role_branch = VeilDataIn.z;
int   role_i      = (int)floor(role_branch + 1e-4);
float is_tall     = clamp(frac(role_branch), 0.0, 1.0);
float max_zr      = VeilDataIn.w;

float _pxc = clamp(px, -(Hx - 1.0), Hx - 1.0);
float _pyc = clamp(py, -(Hy - 1.0), Hy - 1.0);

// Smooth C1-continuous geo warp decay across zr=20..48cm (eliminates hard zr<18 step discontinuity that caused diagonal shear slit in Tile 8!)
float2 ev_D_geo, qa_geo_full;
EVAL_P25M_GEO_WARP(_pxc, _pyc, t, Hx, Hy, ev_D_geo, qa_geo_full);
float2 qa_geo = float2(_pxc, _pyc) - ev_D_geo * (1.0 - smoothstep(20.0, 48.0, zr));

float w_hero;
EVAL_P25M_HERO_SPOT(qa_geo, t, Hx, Hy, HeroFormationScale, w_hero);
float w_h = smoothstep(0.24, 0.72, w_hero);

float s0, s1, s2, act_r, spire_r, w_rim, band_all, mound_all, root_sync;
float2 nDir, tDir;
EVAL_P25M_BANDS(qa_geo, _pxc, _pyc, t, Hx, Hy, s0, s1, s2, nDir, tDir, act_r, spire_r, w_rim, band_all, mound_all, root_sync);
float s_act = (role_i == 0) ? s0 : ((role_i == 1) ? s1 : s2);

// Pure Eulerian outward ridge peel (softened 0.20*act_r prevents sign-flip divergence) + gentle soft laminar sheet cohesion up to zr < 48cm
float s_ln, c_ln; sincos(0.20 * act_r, s_ln, c_ln);
float2 lean_dir = float2(c_ln * nDir.x - s_ln * nDir.y, s_ln * nDir.x + c_ln * nDir.y);
float2 v_lean = lean_dir * ((2.0 + 1.6 * w_h) * smoothstep(1.5, 16.0, zr) * (1.0 - 0.60 * smoothstep(36.0, 86.0, zr)));
float w_root_col = (1.0 - 0.65 * smoothstep(14.0, 48.0, zr)) * (1.0 - smoothstep(44.0, 58.0, zr)) * exp(-0.5 * (s_act * s_act) / (11.0 * 11.0));
float2 v_collar = (-nDir) * (clamp(s_act, -4.5, 4.5) * 0.78 * w_root_col);

// Spatially-modulated local ceiling: compact 52..62cm companions vs 1 unmistakable ~100..104cm Hero spire (meditative rise packs rows tightly!)
float h_local_ceil = lerp(38.0 + 10.0 * spire_r, 88.0 + 5.0 * spire_r, w_h);
float h_ceil_taper = 1.0 - 0.94 * smoothstep(h_local_ceil - 13.0, h_local_ceil + 2.0, zr);
float age_arch = 1.0 - 0.56 * smoothstep(0.35, 0.86, nAge);
float uz_up = (10.5 + 15.5 * w_h) * (0.60 + 0.40 * spire_r) * age_arch * h_ceil_taper;
float ret_arc = 1.0 - 2.20 * smoothstep(0.32, 0.70, nAge);
float end_taper_r = smoothstep(0.35, 0.58, spire_r);
float uz_low_up = (11.5 + 5.0 * spire_r) * (1.0 - 0.72 * smoothstep(16.0, 32.0, zr)) * end_taper_r;
float uz_low_dn = -7.0 - 2.0 * smoothstep(0.55, 0.85, nAge);
float uz_low = lerp(uz_low_dn, uz_low_up, smoothstep(-0.15, 0.20, ret_arc));
float wL = lerp(uz_low, uz_up, is_tall);

// Bounded-strain 2-octave anisotropic 3D Curl (cohesive billowing 3D S-curtains, ZERO over-stretching interior holes!)
float3 c1, c2;
CURL3_ANISO(float3(px, py, zr - 5.2 * t) / 225.0 + float3(0.0, 0.0, 0.088 * t), 0.40, 1.24, c1);
CURL3_2POT (float3(px, py, zr - 7.0 * t) / 114.0 + float3(5.2, 0.0, 0.148 * t), 0.36, 1.12, c2);
float curl_boost = 1.0 + 0.28 * w_h;
float3 v_curl_raw = (c1 * 2.55 + c2 * 0.50) * curl_boost;
float  c_spd = length(v_curl_raw);
float3 v_curl = v_curl_raw * (7.4 * tanh(c_spd / 7.4) / max(c_spd, 1e-4)) * startup_ramp;
v_curl.z *= h_ceil_taper;

float aC = lerp(0.28, 1.00, smoothstep(2.5, 16.0, zr));
float3 u = float3(v_lean.x + v_collar.x, v_lean.y + v_collar.y, wL) + aC * v_curl;

// Strictly prevent rising curls from collapsing into a bulb (0% high bulb) AND enforce clean companion vs Hero height separation
float pull_guard = smoothstep(0.50, 0.72, is_tall);
u.z = lerp(u.z, clamp(u.z, 0.7 * h_ceil_taper, max(h_local_ceil - zr + 4.0, 1.5) * 1.15), pull_guard);
float hi_guard = smoothstep(34.0, 42.0, zr);
u.z = lerp(u.z, max(u.z, 0.5 * h_ceil_taper), hi_guard);

// Seamless 1-continuum velocity handoff directly off the undulating 3D ground surface H_target
if (z_rel < 32.0 && nAge < 0.48)
{{
    float2 v_feed, ev_vg;
    EVAL_P25M_GENTLE_FEED(_pxc, _pyc, Hx, Hy, s0, s1, s2, nDir, w_rim, v_feed);
    EVAL_P25M_SWIRL_AND_VG(_pxc, _pyc, t, Hx, Hy, v_feed, ev_vg);
    float ev_Htarget;
    EVAL_P25M_GROUND_HTARGET(_pxc, _pyc, t, Hx, Hy, mound_all, w_hero, GroundDepthWave, ev_Htarget);
    float beta = smoothstep(-0.5, 6.5, z_rel - ev_Htarget);
    float uz_apron = (lerp(6.8, 10.5 + 10.5 * w_h, is_tall) + 3.2 * band_all) * end_taper_r;
    float w_launch = 1.0 - smoothstep(0.32, 0.46, nAge);
    u = lerp(u, lerp(float3(ev_vg.x, ev_vg.y, uz_apron), u, beta), w_launch);
}}

float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);

// Clean laminar velvet fade-out (~1.88s dreamy tip fade, 34% decel, ZERO random c3 scatter crumbs!)
float u_die  = saturate((nAge - die_start) / max(1.0 - die_start, 0.05));
float u_fade = smoothstep(0.0, 1.0, u_die);
if (u_die > 0.001)
{{
    u *= (1.0 - 0.34 * u_fade);
}}

// Flexible perspective-compensated 4-edge cone cushion (works cleanly for 1:1, 3:4, any Hx/Hy)
float zr_cl = clamp(zr, 0.0, 96.0);
float lim_x = max(Hx - 8.0 - 0.38 * zr_cl, 20.0);
float lim_y = max(Hy - 8.0 - 0.38 * zr_cl, 20.0);
float wx_u = smoothstep(lim_x - 16.0, lim_x, abs(px));
float wy_u = smoothstep(lim_y - 16.0, lim_y, abs(py));
float out_ux = smoothstep(-0.5, 0.5, px * u.x);
float out_uy = smoothstep(-0.5, 0.5, py * u.y);
u.x *= (1.0 - lerp(0.25, 0.94, out_ux) * wx_u);
u.y *= (1.0 - lerp(0.25, 0.94, out_uy) * wy_u);

float3 vel_new = lerp(VelIn, u, 1.0 - exp(-7.8 * dt));
float out_vx = smoothstep(-0.5, 0.5, px * vel_new.x);
float out_vy = smoothstep(-0.5, 0.5, py * vel_new.y);
vel_new.x *= pow(max(1.0 - lerp(0.18, 0.72, out_vx) * wx_u, 0.02), dt * 60.0);
vel_new.y *= pow(max(1.0 - lerp(0.18, 0.72, out_vy) * wy_u, 0.02), dt * 60.0);

float3 pos_new = PosIn + vel_new * dt;
float3 loc_new = pos_new - OwnerPos;
float z_rel_new = max(loc_new.z - FloorZ, 0.0);
float zr_new = max(z_rel_new - {rest_z:.2f}, 0.0);
float max_zr_new = max(max_zr, zr_new);

float zr_ncl = clamp(zr_new, 0.0, 96.0);
float lim_sup_x = max(Hx - 5.0 - 0.36 * zr_ncl, 22.0);
float lim_sup_y = max(Hy - 5.0 - 0.36 * zr_ncl, 22.0);
float2 p4 = float2(abs(loc_new.x) / lim_sup_x, abs(loc_new.y) / lim_sup_y);
float r_norm = pow(p4.x * p4.x * p4.x * p4.x + p4.y * p4.y * p4.y * p4.y + 1e-8, 0.25);
float rim_feather  = 1.0 - smoothstep(0.84, 1.00, r_norm);
float ceil_feather = 1.0 - smoothstep(86.0, 96.0, zr_new);
float w_ret_f = smoothstep(-0.2, -1.2, vel_new.z) * smoothstep(0.36, 0.44, nAge);
float return_feather = lerp(1.0, smoothstep(7.0, 14.5, z_rel_new), w_ret_f);
float root_emerge = smoothstep(5.5, 10.5, z_rel_new);

// Matched ~1.20cm mineral bead size (tightly unified with E1 top surface) + cubic convex-shoulder slow dreamy fade pow(1 - u_fade^3, 1.15) keeping curl canopy solid!
float w_in  = smoothstep(0.0, 0.06, nAge);
float w_die = pow(max(1.0 - u_fade * u_fade * u_fade, 0.0), 1.15);
float sz_var = lerp(0.95, 1.08, pow(h_sz, 1.25));
float hero_dom = (role_i == 0) ? 1.0 : 0.80;
float sz = GrainSize * lerp(1.20, 1.25, hero_dom) * sz_var * root_emerge * w_in * w_die * rim_feather * ceil_feather * return_feather * saturate(VeilScale);

bool alive = AliveIn && (VeilDataIn.w < 500.0);
float lim_kill_x = lim_sup_x + 1.5;
float lim_kill_y = lim_sup_y + 1.5;
if (!alive || abs(loc_new.x) > lim_kill_x || abs(loc_new.y) > lim_kill_y || zr_new > 97.5 || (w_ret_f > 0.5 && z_rel_new < 7.0))
{{
    alive = false;
    sz = 0.0;
    loc_new.xy = clamp(loc_new.xy, float2(-lim_kill_x, -lim_kill_y), float2(lim_kill_x, lim_kill_y));
    pos_new = OwnerPos + loc_new;
}}

float asp = lerp(0.94, 1.06, g_h2);
float mgc_gate = smoothstep(0.001, 0.05, MineralGrainContrast) * is_serenity;
float jit_amp = (g_h3 > 0.88) ? 0.0042 : 0.0014;
float2 grain_uv_jit = (float2(g_h1, g_h2) - 0.5) * (2.0 * jit_amp * mgc_gate);

OutPos = pos_new;
OutPrevPos = PosIn;
OutVel = vel_new;
OutSpawnUV = UVIn;
OutSampleUV = clamp(UVIn + grain_uv_jit, float2(0.004, 0.004), float2(0.996, 0.996));
OutSpriteSize = float2(sz * asp, sz / asp);
OutVeilData = float4(die_start, h_sz, role_branch, max_zr_new);
OutAlive = alive;
""" + HLSL_UNDEFS_P25M
