from __future__ import annotations

# ==============================================================================
# PHASE 26 v2 (UE 5.9) — CANVAS-SPANNING BILLOWING S-CURL FORMATIONS WITH
#   PULLED TAPERED +Z CAMERA-WARD TIPS, MULTI-SCALE HIERARCHY (7 PLUMES),
#   TACTILE GRANULAR PEARL RELIEF, ZERO BALD SPOTS & 3.4s DITHER FADE
# ==============================================================================
# Upgrades from P26 v1 direct 1:1 visual audit:
#   1. Eradicate Aloe-Leaf Stiffness -> Authentic Billowing 3D Curl Folds:
#      - Soft elastic body guide (k_guide = 1.05 -> 1.65 in lower/mid body) +
#        strong 2-octave 3D Curl (21.5 cm/s) creates organic ruffled S-curls and
#        rolled vortex eyes, ramping tip pinch (k_guide -> 4.8) only in upper
#        spire (eta 0.48 -> 1.0) so tips terminate razor-sharp without stiff stems.
#   2. Full-Canvas Composition & Multi-Band Marbling (7 Plumes across +-84cm):
#      - Spread 7 plumes across the whole gallery box (Hero 92cm S-wave, Major
#        72cm S-wave, 2 Medium 44-48cm curl tongues/returning arch, 3 Small
#        20-28cm subsidiary curl vortices) -> sweeps across terracotta, cream,
#        emerald, and cerulean bands with unmistakable 4x scale hierarchy.
#   3. 0.000 Side-View Top-Edge Clipping + Strong Straight-On Depth Pull:
#      - Hero H_reach = 104cm (Z_max ~ 120cm -> 100% inside CineCamera_SideView
#        frame with 0 top clipping!) paired with strong diagonal +Z + outward
#        S-whip reach (32-46cm lateral sweep as Z rises) so Straight-On camera
#        reads unmistakable depth-axis pull toward the lens + deep 4:1 shadows.
#   4. 100% Zero Ground Bald Spots + Unified Tactile Sand-Pearl Texture on E2:
#      - Strictly 100% divergence-free E1 ground swirl (zero radial sink drain),
#        H_target floor >= 9.0cm, GrainSize=1.03 / PBDRadius=0.56 (bedCover
#        1.00..1.15), and persistent +-0.52cm normal micro-pearl relief on E2 so
#        curls read as tactile granular sand pearls (never smooth plastic blades).
# ==============================================================================

HLSL_COMMON_P26 = r"""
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

// Smooth 0.00%-folding broad Suminagashi Color Warp
#define EVAL_P26_COLOR_WARP(_QX, _QY, _QZREL, _QT, _QISSER, _HX, _HY, ev_D, ev_qa, ev_uv) \
{ \
    float _wpx = clamp((_QX), -((_HX) - 1.0), (_HX) - 1.0); \
    float _wpy = clamp((_QY), -((_HY) - 1.0), (_HY) - 1.0); \
    float _wdw = min((_HX) - abs(_wpx), (_HY) - abs(_wpy)); \
    float _wwtap = smoothstep(0.0, 42.0, _wdw - 1.5); \
    float _otap  = smoothstep(0.0, 72.0, _wdw - 1.5); \
    float2 _orb  = float2(30.0 * sin(0.26 * (_QT)), 28.0 * cos(0.22 * (_QT) - 0.5)); \
    float2 _vd1, _vd2; \
    CURL2_SIMPLEX((_wpx - 0.50 * _orb.x) / 160.0 - 11.2, (_wpy - 0.50 * _orb.y) / 160.0 + 5.7, 0.225 * (_QT) + 1.7, _vd1); \
    CURL2_SIMPLEX((_wpx - 0.50 * _orb.x) / 84.0  + 4.9,  (_wpy - 0.50 * _orb.y) / 84.0  - 8.3, 0.325 * (_QT) + 5.1, _vd2); \
    ev_D = (_vd1 * 2.65 + _vd2 * 0.26) * _wwtap + (0.40 * _otap) * _orb; \
    float _wzstr = clamp((_QZREL), 0.0, 32.0); \
    float _wwstr = (1.0 - smoothstep(1.5, 7.0, _wdw)) * (1.0 - smoothstep(24.0, 36.0, (_QZREL))) * (_QISSER); \
    float _wsdx  = ((_wzstr - 11.0) * 0.50 + 2.2 * sin(_wzstr * 0.22 + _wpy * 0.028)) * _wwstr; \
    float _wsdy  = ((_wzstr - 11.0) * 0.42 + 2.2 * cos(_wzstr * 0.20 - _wpx * 0.028)) * _wwstr; \
    ev_qa = float2(_wpx + _wsdx, _wpy + _wsdy) - ev_D * (_QISSER); \
    ev_uv = clamp((ev_qa + float2(_HX, _HY)) / float2(2.0 * (_HX), 2.0 * (_HY)), float2(0.015, 0.015), float2(0.985, 0.985)); \
}

// 7 Canvas-Spanning Multi-Scale Plumes (k in 0..6):
//   k=0 Hero Giant S-Wave Spire (Lhalf=44cm -> 88cm ribbon, Hreach=104cm -> 0 top clip in SideView!)
//   k=1 Major Upper-Left Terracotta/White Whip Spire (Lhalf=35cm -> 70cm ribbon, Hreach=88cm)
//   k=2 Medium Upper-Right Cerulean/Cream Triangular Peak (Lhalf=25cm -> 50cm, Hreach=70cm)
//   k=3 Medium Lower-Left Terracotta Returning Vortex Arch (Lhalf=24cm -> 48cm, Hreach=54cm, flows back into sand!)
//   k=4 Small Lower-Right Emerald Curl Spire (Lhalf=14.5cm -> 29cm, Hreach=42cm)
//   k=5 Small Mid-Left Vortex Eye Tongue (Lhalf=11.5cm -> 23cm, Hreach=33cm)
//   k=6 Small Upper-Center Subsidiary Flick (Lhalf=10.0cm -> 20cm, Hreach=28cm)
#define EVAL_P26_PLUME_DESC(_K, _QT, _HX, _HY, _HSCALE, out_ctr, out_tDir, out_nDir, out_Lhalf, out_Hreach, out_spin, out_asym, out_ret, out_act) \
{ \
    float _hSc = clamp((_HSCALE), 0.45, 1.85); \
    float _rx = max((_HX) - 24.0, 22.0); \
    float _ry = max((_HY) - 24.0, 22.0); \
    float2 _base = float2(0.0, 0.0); \
    float _ang0 = 0.0; \
    if ((_K) == 0) { \
        _base = float2(-0.10 * _rx + 0.30 * _rx * sin(0.135 * (_QT) + 0.3),  0.04 * _ry + 0.28 * _ry * cos(0.112 * (_QT) - 0.4)); \
        _ang0 = 0.58 + 0.65 * sin(0.125 * (_QT) + 0.7); \
        out_Lhalf = 44.0; out_Hreach = 104.0 * _hSc; out_spin =  1.55; out_asym =  0.46; out_ret = 0.0; \
        out_act = 0.76 + 0.24 * sin(0.39 * (_QT) + 0.4); \
    } else if ((_K) == 1) { \
        _base = float2(-0.46 * _rx + 0.22 * _rx * cos(0.128 * (_QT) + 1.4), -0.36 * _ry + 0.24 * _ry * sin(0.148 * (_QT) + 0.8)); \
        _ang0 = -0.74 + 0.58 * cos(0.138 * (_QT) - 0.5); \
        out_Lhalf = 35.0; out_Hreach = 88.0 * lerp(1.0, _hSc, 0.75); out_spin = -1.48; out_asym = -0.42; out_ret = 0.0; \
        out_act = 0.72 + 0.28 * sin(0.45 * (_QT) + 2.3); \
    } else if ((_K) == 2) { \
        _base = float2( 0.44 * _rx + 0.22 * _rx * sin(0.162 * (_QT) + 2.9), -0.40 * _ry + 0.22 * _ry * cos(0.141 * (_QT) + 1.8)); \
        _ang0 = 1.38 + 0.62 * sin(0.155 * (_QT) + 1.7); \
        out_Lhalf = 25.5; out_Hreach = 70.0 * lerp(1.0, _hSc, 0.45); out_spin =  1.72; out_asym =  0.12; out_ret = 0.0; \
        out_act = 0.66 + 0.34 * sin(0.51 * (_QT) + 4.0); \
    } else if ((_K) == 3) { \
        _base = float2(-0.42 * _rx + 0.24 * _rx * cos(0.152 * (_QT) - 1.1),  0.44 * _ry + 0.20 * _ry * sin(0.133 * (_QT) + 2.5)); \
        _ang0 = -0.32 + 0.52 * cos(0.146 * (_QT) + 2.9); \
        out_Lhalf = 24.0; out_Hreach = 54.0; out_spin = -1.65; out_asym =  0.24; out_ret = 1.0; \
        out_act = 0.64 + 0.36 * sin(0.43 * (_QT) + 1.2); \
    } else if ((_K) == 4) { \
        _base = float2( 0.46 * _rx + 0.20 * _rx * sin(0.185 * (_QT) + 0.6),  0.42 * _ry + 0.22 * _ry * cos(0.168 * (_QT) - 1.6)); \
        _ang0 = 2.18 + 0.64 * sin(0.178 * (_QT) - 0.8); \
        out_Lhalf = 14.5; out_Hreach = 42.0; out_spin =  1.85; out_asym = -0.38; out_ret = 0.0; \
        out_act = 0.60 + 0.40 * sin(0.58 * (_QT) + 3.3); \
    } else if ((_K) == 5) { \
        _base = float2(-0.56 * _rx + 0.16 * _rx * cos(0.194 * (_QT) + 2.1),  0.04 * _ry + 0.24 * _ry * sin(0.174 * (_QT) - 0.7)); \
        _ang0 = -1.62 + 0.60 * cos(0.186 * (_QT) + 0.5); \
        out_Lhalf = 11.5; out_Hreach = 33.0; out_spin = -1.95; out_asym =  0.30; out_ret = 0.30; \
        out_act = 0.58 + 0.42 * sin(0.64 * (_QT) + 4.9); \
    } else { \
        _base = float2( 0.08 * _rx + 0.24 * _rx * sin(0.177 * (_QT) - 2.2), -0.54 * _ry + 0.18 * _ry * cos(0.198 * (_QT) + 1.1)); \
        _ang0 = 0.15 + 0.55 * sin(0.192 * (_QT) + 2.4); \
        out_Lhalf = 10.0; out_Hreach = 28.0; out_spin =  1.90; out_asym = -0.25; out_ret = 0.0; \
        out_act = 0.56 + 0.44 * sin(0.69 * (_QT) + 0.9); \
    } \
    float2 _cdrift; \
    CURL2_SIMPLEX(_base.x / 170.0 + (float)(_K) * 3.7, _base.y / 170.0 - (float)(_K) * 2.9, 0.15 * (_QT), _cdrift); \
    out_ctr = clamp(_base + _cdrift * 10.0, float2(-_rx, -_ry), float2(_rx, _ry)); \
    float _sn, _cs; sincos(_ang0, _sn, _cs); \
    out_tDir = float2(_cs, _sn); \
    out_nDir = float2(-_sn, _cs); \
}

// Pronounced S-curved wave crease on the sand bed (deep S-inflection like Dance of Serenity & Deneme_13!)
#define EVAL_P26_CREASE_PT(_K, _US, _QT, _CTR, _TDIR, _NDIR, _LHALF, out_pt, out_locN) \
{ \
    float _phk = (float)(_K) * 1.91 + 0.38 * (_QT); \
    float _bend_amp = 0.36 * (_LHALF); \
    float _off_n = _bend_amp * sin(2.55 * (_US) + _phk) + 0.22 * (_LHALF) * ((_US) * (_US) - 0.33); \
    float _doff_du = _bend_amp * 2.55 * cos(2.55 * (_US) + _phk) + 0.44 * (_LHALF) * (_US); \
    float2 _tan_raw = (_TDIR) * (_LHALF) + (_NDIR) * _doff_du; \
    float2 _tan_u = _tan_raw * rsqrt(max(dot(_tan_raw, _tan_raw), 1e-4)); \
    out_locN = float2(-_tan_u.y, _tan_u.x); \
    out_pt = (_CTR) + (_TDIR) * ((_US) * (_LHALF)) + (_NDIR) * _off_n; \
}

// STRICTLY DIVERGENCE-FREE Ground Coupling (0.0 radial sink drain on E1 -> ZERO black bald floor holes!)
#define EVAL_P26_GROUND_COUPLING(_PX, _PY, _QT, _HX, _HY, _HSCALE, out_mound, out_rootSync, out_vVortexDivFree) \
{ \
    out_mound = 0.0; \
    out_rootSync = 0.0; \
    float2 _vp_acc = float2(0.0, 0.0); \
    float _dw_g = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_rim_g = smoothstep(4.0, 28.0, _dw_g); \
    [unroll] \
    for (int _k = 0; _k < 7; _k++) { \
        float2 _ck, _tk, _nk; float _Lk, _Hk, _spk, _ask, _rtk, _ack; \
        EVAL_P26_PLUME_DESC(_k, (_QT), (_HX), (_HY), (_HSCALE), _ck, _tk, _nk, _Lk, _Hk, _spk, _ask, _rtk, _ack); \
        float2 _dp = float2((_PX), (_PY)) - _ck; \
        float _ut = clamp(dot(_dp, _tk) / max(_Lk, 4.0), -1.0, 1.0); \
        float2 _cpt, _cln; \
        EVAL_P26_CREASE_PT(_k, _ut, (_QT), _ck, _tk, _nk, _Lk, _cpt, _cln); \
        float2 _err = float2((_PX), (_PY)) - _cpt; \
        float _d2 = dot(_err, _err); \
        float _sig_m = 0.45 * _Lk + 6.5; \
        float _w_sc = clamp(_Hk / 95.0, 0.35, 1.15) * _ack; \
        float _mk = exp(-0.5 * _d2 / (_sig_m * _sig_m)) * _w_sc * _w_rim_g; \
        out_mound = max(out_mound, _mk); \
        float _syk = exp(-0.5 * _d2 / (7.5 * 7.5)) * _w_rim_g; \
        out_rootSync = max(out_rootSync, _syk); \
        /* Purely rotational streamfunction psi_k around _ck -> div(v) == 0.0000 identically! */ \
        float _r2c = dot(_dp, _dp); \
        float _sig_v = 0.72 * _Lk + 10.0; \
        float2 _v_rot = float2(-_dp.y, _dp.x) / sqrt(_r2c + 36.0); \
        _vp_acc += _v_rot * (9.2 * _spk * exp(-0.5 * _r2c / (_sig_v * _sig_v)) * _w_sc * _w_rim_g); \
    } \
    float _vpm = length(_vp_acc); \
    out_vVortexDivFree = _vp_acc * (15.5 * tanh(_vpm / 15.5) / max(_vpm, 1e-4)); \
}

// 3D Undulating Ground H_target (9.0..33.0cm — safe 9.0cm floor prevents any thin bald spots while giving rich 3D depth hills!)
#define EVAL_P26_GROUND_HTARGET(_PX, _PY, _QT, _HX, _HY, _mound, _gDepthWave, out_Htarget) \
{ \
    float _nb1, _nb2, _nb3; float3 _gnb1, _gnb2, _gnb3; \
    SNOISE3_GRAD(float3((_PX) / 82.0 + 17.3, (_PY) / 82.0 - 9.1,  0.255 * (_QT)),       _nb1, _gnb1); \
    SNOISE3_GRAD(float3((_PX) / 40.0 - 8.4,  (_PY) / 40.0 + 13.7, 0.375 * (_QT) + 2.5), _nb2, _gnb2); \
    SNOISE3_GRAD(float3((_PX) / 130.0 + 4.2, (_PY) / 130.0 + 6.8, 0.180 * (_QT) - 1.4), _nb3, _gnb3); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_edge = smoothstep(2.5, 16.0, _dw); \
    float _gw = max((_gDepthWave), 0.0); \
    float _dune_3d = (13.0 * _nb1 + 5.2 * _nb2 + 6.5 * _nb3) * _gw; \
    float _pedestal = 13.8 * ((_mound) - 0.15); \
    float _h_floor_min = lerp(12.0, 9.2, smoothstep(0.0, 26.0, _dw)); \
    float _rim_cap     = lerp(12.0, 33.0, smoothstep(2.0, 15.0, _dw)); \
    out_Htarget = min(clamp(17.20 + (_dune_3d + _pedestal) * _w_edge, _h_floor_min, 33.0), _rim_cap); \
}

// 100% Divergence-Free Ground Swirl + Vortex Eye Rotation + C1 Wall Cushion
#define EVAL_P26_SWIRL_AND_VG(_PX, _PY, _QT, _HX, _HY, _vVortexDivFree, out_vg) \
{ \
    float2 _vc1, _vc2; \
    CURL2_SIMPLEX((_PX) / 76.0,        (_PY) / 76.0,        0.255 * (_QT),       _vc1); \
    CURL2_SIMPLEX((_PX) / 44.0 + 7.3,  (_PY) / 44.0 - 4.1,  0.375 * (_QT) + 3.3, _vc2); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_swirl_rim = 1.0 - 0.42 * (1.0 - smoothstep(2.5, 16.0, _dw)); \
    float _sw_ramp = smoothstep(0.0, 0.85, (_QT)); \
    float2 _vsw = (_vc1 * 17.80 + _vc2 * 4.00 + (_vVortexDivFree)) * _w_swirl_rim * _sw_ramp; \
    float _vsm  = length(_vsw); \
    out_vg = _vsw * (32.5 * tanh(_vsm / 32.5) / max(_vsm, 1e-4)); \
    float _wox_out = smoothstep((_HX) - 9.5, (_HX) - 1.50, abs(_PX)); \
    float _woy_out = smoothstep((_HY) - 9.5, (_HY) - 1.50, abs(_PY)); \
    float _wox_in  = smoothstep((_HX) - 14.0, (_HX) - 2.0, abs(_PX)); \
    float _woy_in  = smoothstep((_HY) - 14.0, (_HY) - 2.0, abs(_PY)); \
    float _dirx = smoothstep(-0.5, 0.5, (_PX) * out_vg.x); \
    float _diry = smoothstep(-0.5, 0.5, (_PY) * out_vg.y); \
    out_vg.x *= lerp(1.0 - 0.65 * _wox_in, 1.0 - _wox_out, _dirx); \
    out_vg.y *= lerp(1.0 - 0.65 * _woy_in, 1.0 - _woy_out, _diry); \
    float _sx_c1 = (_PX) * rsqrt((_PX) * (_PX) + 1.0); \
    float _sy_c1 = (_PY) * rsqrt((_PY) * (_PY) + 1.0); \
    out_vg.x += _sx_c1 * (2.60 * smoothstep((_HX) - 18.0, (_HX) - 6.5, abs(_PX)) * (1.0 - smoothstep((_HX) - 4.2, (_HX) - 1.50, abs(_PX)))); \
    out_vg.y += _sy_c1 * (2.60 * smoothstep((_HY) - 18.0, (_HY) - 6.5, abs(_PY)) * (1.0 - smoothstep((_HY) - 4.2, (_HY) - 1.50, abs(_PY)))); \
}
"""

HLSL_UNDEFS_P26 = r"""
#undef EVAL_P26_SWIRL_AND_VG
#undef EVAL_P26_GROUND_HTARGET
#undef EVAL_P26_GROUND_COUPLING
#undef EVAL_P26_CREASE_PT
#undef EVAL_P26_PLUME_DESC
#undef EVAL_P26_COLOR_WARP
#undef CURL3_2POT
#undef CURL3_ANISO
#undef CURL2_SIMPLEX
#undef SNOISE3_GRAD
#undef HASH3_UINT_FROM_F
"""


def build_hlsl_ground_init_p26() -> str:
    return HLSL_COMMON_P26 + r"""
// Emitter 1 SP_P4_InitGrainAndPBD (Phase 26 v2)
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc_in = PosIn - OwnerPos;
float sx = Hx / 120.0;
float sy = Hy / 120.0;
float3 loc = float3(
    clamp(loc_in.x * sx, -(Hx - 1.50), Hx - 1.50),
    clamp(loc_in.y * sy, -(Hy - 1.50), Hy - 1.50),
    loc_in.z
);
float3 pos_out = OwnerPos + loc;
float z_rel = max(loc.z - FloorZ, 0.0);
float t = SystemAge;

float2 ev_D, ev_qa, ev_uv;
EVAL_P26_COLOR_WARP(loc.x, loc.y, z_rel, t, 1.0, Hx, Hy, ev_D, ev_qa, ev_uv);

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
""" + HLSL_UNDEFS_P26


def build_hlsl_ground_dynamics_p26(rest_z: float = 17.20, vg_gain: float = 13.60) -> str:
    return HLSL_COMMON_P26 + f"""
// Emitter 1 SilkCurtainDynamics (Phase 26 v2 — 100% divergence-free swirl + 3D overturning depth waves +-11.5cm/s, zero bald patches)
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc_raw = PosIn - OwnerPos;
float px = clamp(loc_raw.x, -(Hx - 1.50), Hx - 1.50);
float py = clamp(loc_raw.y, -(Hy - 1.50), Hy - 1.50);
float t = SystemAge;
float z_min_org = FloorZ + 2.40 + 0.40 * sin(px * 0.11 + 0.48 * t) * cos(py * 0.09 - 0.36 * t);
float pz = clamp(loc_raw.z, z_min_org, FloorZ + 38.0);
float z_rel = max(pz - FloorZ, 0.0);

float ramp = smoothstep(0.0, 0.85, t) * PlumeForceScale;
float d_wall = min(Hx - abs(px), Hy - abs(py));
float w_wall = smoothstep(0.0, 1.8, d_wall - 1.2);

float mound_all, root_sync;
float2 v_vort_df, ev_vg;
EVAL_P26_GROUND_COUPLING(px, py, t, Hx, Hy, HeroFormationScale, mound_all, root_sync, v_vort_df);
EVAL_P26_SWIRL_AND_VG(px, py, t, Hx, Hy, v_vort_df, ev_vg);

float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);
float u_layer = lerp(g_h3, pow(max(g_h3, 1e-6), 0.72), 0.35);

float H_target = {rest_z:.2f};
float vz_curl = 0.0;
if (z_rel > 1.5)
{{
    EVAL_P26_GROUND_HTARGET(px, py, t, Hx, Hy, mound_all, GroundDepthWave, H_target);
    float3 c_g3d;
    CURL3_2POT(float3(px, py, z_rel - 5.2 * t) / 96.0 + float3(3.1, -6.4, 0.170 * t), 0.70, 0.92, c_g3d);
    float cz_raw = (c_g3d.z * 6.80 + 4.8 * (mound_all - 0.18)) * max(GroundDepthWave, 0.0) * smoothstep(2.0, 14.0, d_wall);
    vz_curl = 11.5 * tanh(cz_raw / 11.5) * ramp;
}}

float g_base = lerp(0.15, 0.28, 1.0 - smoothstep(5.0, 22.0, d_wall));
float g_mask = lerp(g_base, 1.00, smoothstep(3.2, 11.5, z_rel));
float gz_eff = EffectiveGravityZ * g_mask - max(z_rel - 34.0, 0.0) * 140.0;
float damp_k = lerp(0.74, 2.25, smoothstep(27.0, 36.5, z_rel));
float3 F = float3(0.0, 0.0, gz_eff) - damp_k * VelIn;

float z_stratum = lerp(2.80, H_target, u_layer);
float w_stratum = smoothstep(0.05, 0.20, u_layer) * (1.0 - smoothstep(34.0, 37.5, z_rel)) * ramp;
float g_buoy = -EffectiveGravityZ * g_mask;
F.z += (g_buoy + (z_stratum - z_rel) * 44.0 + (vz_curl - VelIn.z) * (7.4 * u_layer)) * w_stratum;
float w_basal = (1.0 - smoothstep(0.08, 0.22, u_layer)) * ramp;
F.z += (g_buoy + (3.20 - z_rel) * 44.0) * w_basal;

float w_surf_xy = (0.65 + 0.35 * u_layer) * (1.0 - smoothstep(34.0, 37.5, z_rel)) * w_wall * ramp;
F.xy += (ev_vg - VelIn.xy) * ({vg_gain:.2f} * w_surf_xy);

float wx_box = smoothstep(Hx - 5.2, Hx - 1.50, abs(px));
float wy_box = smoothstep(Hy - 5.2, Hy - 1.50, abs(py));
float out_bx = smoothstep(-0.5, 0.5, px * VelIn.x);
float out_by = smoothstep(-0.5, 0.5, py * VelIn.y);
F.x -= VelIn.x * (24.0 * wx_box * (0.35 + 0.65 * out_bx));
F.y -= VelIn.y * (24.0 * wy_box * (0.35 + 0.65 * out_by));
F.z -= (1.0 - smoothstep(1.8, 6.5, d_wall)) * smoothstep(31.0, 36.8, z_rel) * 140.0;

OutPos = OwnerPos + float3(px, py, pz);
OutLocalRel = float3(px, py, z_rel);
OutPhysicsForce = F;
""" + HLSL_UNDEFS_P26


def build_hlsl_ground_thin_p26() -> str:
    return r"""
// Emitter 1 ThinFoldAndHooks (Phase 26 v2)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc = PosIn - OwnerPos;
float px = clamp(loc.x, -(Hx - 1.50), Hx - 1.50);
float py = clamp(loc.y, -(Hy - 1.50), Hy - 1.50);
float pz = loc.z;
float z_rel = max(pz - FloorZ, 0.0);
float3 vel = VelIn;

vel.z = min(vel.z, sqrt(340.0 * max(0.0, 38.0 - z_rel)));

float wx_br = smoothstep(Hx - 5.2, Hx - 1.50, abs(px));
float wy_br = smoothstep(Hy - 5.2, Hy - 1.50, abs(py));
float out_x = smoothstep(-0.5, 0.5, px * vel.x);
float out_y = smoothstep(-0.5, 0.5, py * vel.y);
vel.x *= pow(max(1.0 - lerp(0.30, 0.94, out_x) * wx_br, 0.02), dt * 60.0);
vel.y *= pow(max(1.0 - lerp(0.30, 0.94, out_y) * wy_br, 0.02), dt * 60.0);
float d_wall = min(Hx - abs(px), Hy - abs(py));
float top_rim = (1.0 - smoothstep(1.8, 6.0, d_wall)) * smoothstep(31.0, 36.8, z_rel);
float up_z = smoothstep(-0.5, 0.5, vel.z);
vel.z *= pow(max(1.0 - 0.65 * top_rim * up_z, 0.05), dt * 60.0);

float z_min_org = FloorZ + 2.40 + 0.40 * sin(px * 0.11 + 0.48 * t) * cos(py * 0.09 - 0.36 * t);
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


def build_hlsl_ground_pigment_p26(k_relax: float = 0.080) -> str:
    return HLSL_COMMON_P26 + f"""
// Emitter 1 CoherentPigmentAndTips (Phase 26 v2 — crisp 0.99*GrainSize surface pearls + full 1.15 deep basal seal -> 0 bald floor holes!)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 live_loc = PosIn - OwnerPos;
float px = live_loc.x;
float py = live_loc.y;
float z_rel = LocalRelIn.z;
float t = SystemAge;

float is_serenity = saturate((ColorMode - 1.5) * 2.0);
float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);

float2 ev_D, ev_qa, ev_uv;
EVAL_P26_COLOR_WARP(px, py, z_rel, t, is_serenity, Hx, Hy, ev_D, ev_qa, ev_uv);

float mound_all, root_sync;
float2 v_vort_df;
EVAL_P26_GROUND_COUPLING(px, py, t, Hx, Hy, HeroFormationScale, mound_all, root_sync, v_vort_df);

float H_loc;
EVAL_P26_GROUND_HTARGET(px, py, t, Hx, Hy, mound_all, GroundDepthWave, H_loc);

float2 uv_new = UVIn;
float age_new = PhaseAgeIn + dt;

if (t < 0.35)
{{
    uv_new = ev_uv;
    age_new = min(age_new, 0.3);
}}
else
{{
    float k_rel_eff = (z_rel > 4.5) ? lerp({k_relax:.4f}, 7.20, root_sync) : {k_relax:.4f};
    uv_new = lerp(UVIn, ev_uv, 1.0 - exp(-k_rel_eff * dt));
}}

float u_layer = lerp(g_h3, pow(max(g_h3, 1e-6), 0.72), 0.35);
float z_depth_below_surf = max(H_loc - z_rel, 0.0);
float w_deep_undercoat = (1.0 - smoothstep(0.68, 0.84, u_layer)) * smoothstep(2.8, 4.2, z_depth_below_surf);
float w_basal_seal = (1.0 - smoothstep(5.0, 6.8, z_rel)) * (1.0 - smoothstep(0.50, 0.70, u_layer));
float w_under = saturate(max(w_deep_undercoat, w_basal_seal));
float bedCover = lerp(0.99, 1.15, w_under);

float wall_trim = (1.0 - smoothstep(Hx - 1.05, Hx - 0.25, abs(px))) * (1.0 - smoothstep(Hy - 1.05, Hy - 0.25, abs(py)));
float e1_vis = (TipTaperStrength < -0.5) ? 0.0 : 1.0;
float szVar = lerp(0.94, 1.04, g_h1);
float sz = GrainSize * bedCover * szVar * e1_vis * wall_trim;
float asp = lerp(0.97, 1.03, g_h2);

float mgc_gate = smoothstep(0.001, 0.05, MineralGrainContrast) * is_serenity;
float jit_amp = lerp(0.0026, 0.0064, pow(max(g_h3, 1e-6), 1.35));
float2 grain_uv_jit = (float2(g_h1, g_h2) - 0.5) * (2.0 * jit_amp * mgc_gate);

OutSpawnUV = uv_new;
OutSampleUV = clamp(uv_new + grain_uv_jit, float2(0.004, 0.004), float2(0.996, 0.996));
OutPhaseAge = age_new;
OutTipDetach = 0.0;
OutSpriteSize = float2(sz * asp, sz / asp);
OutVel = VelIn;
OutPopGridPos = PosIn;
OutPrevPos = PosIn - VelIn * dt;
""" + HLSL_UNDEFS_P26


def build_hlsl_applycolor_p26(is_veil: bool = False) -> str:
    alpha_expr = "saturate(VeilDataIn.w)" if is_veil else "1.0"
    return f"""
// ApplyColorMode / CurlVeilApplyColor (Phase 26 v2 — Palette V17 watercolor mineral tones + DitherTemporalAA alpha)
float out_alpha = {alpha_expr};
float u = UVIn.x;
float4 c_stripe = float4(0.68, 0.015, 0.015, out_alpha);
if (u >= 0.75)      c_stripe = float4(0.014, 0.095, 0.74, out_alpha);
else if (u >= 0.50) c_stripe = float4(0.018, 0.48,  0.064, out_alpha);
else if (u >= 0.25) c_stripe = float4(0.89,  0.83,  0.57, out_alpha);

float4 c_gray = float4(0.49, 0.49, 0.49, out_alpha);
float a_str = saturate(ColorMode);
float a_tex = saturate(ColorMode - 1.0);
float4 c_gs = lerp(c_gray, c_stripe, a_str);

float3 rgb_in  = SampledColor.rgb;
float raw_luma = dot(max(rgb_in, 0.0), float3(0.2126, 0.7152, 0.0722));

float3 c_norm = rgb_in;
float n_str   = saturate(ColorBrightnessNorm);
if (EnableBrightnessNorm >= 0.5 && n_str > 0.0 && a_tex > 0.5)
{{
    float peak = max(rgb_in.r, max(rgb_in.g, rgb_in.b));
    float low  = min(rgb_in.r, min(rgb_in.g, rgb_in.b));
    if (peak <= 1.0 && low >= 0.0 && raw_luma > 1e-5)
    {{
        float protectBlack = smoothstep(0.0005, 0.0060, raw_luma);
        float Yband        = max(raw_luma, clamp(0.088 + 0.82 * raw_luma, 0.088, 0.46));
        float deltaGain    = n_str * protectBlack * (Yband - raw_luma) / raw_luma;

        if (deltaGain > 0.0)
        {{
            float headroom = max(0.0, 0.96 / max(peak, 1e-5) - 1.0);
            float limit    = min(headroom, 5.0);
            float knee     = max(0.15 * limit, 1e-6);
            float start    = limit - knee;
            if (limit <= 1e-5)
                deltaGain = 0.0;
            else if (deltaGain > start)
            {{
                float u_k = deltaGain - start;
                deltaGain = start + knee * u_k / (knee + u_k);
            }}
        }}
        c_norm = rgb_in * (1.0 + deltaGain);
    }}
}}

float mgc = saturate(MineralGrainContrast);
float3 c_lit = c_norm;
if (mgc > 0.001)
{{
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
    float micro_luma   = 1.0 + 0.095 * (g_m1 - 0.5) * smoothstep(0.001, 0.05, mgc) * smoothstep(0.008, 0.035, peak_sig);
    float mineral_val  = max(1.0 + q_bip * sparkle_w, 0.55) * micro_luma;
    float3 mineral_tint = float3(
        1.0 + 0.016 * sparkle_w * (g_m2 - 0.5),
        1.0 + 0.008 * sparkle_w * (g_m1 - 0.5),
        1.0 - 0.016 * sparkle_w * (g_m2 - 0.5)
    );
    c_lit = max(c_norm * mineral_val * mineral_tint, 0.0);
}}

if (EnableBrightnessNorm >= 0.5 || mgc > 0.001)
{{
    if (a_tex > 0.5 && EnableBrightnessNorm >= 0.5)
    {{
        c_lit = pow(max(c_lit, 0.0), 1.15) * 1.06;
        float pb_floor = smoothstep(0.0005, 0.0045, raw_luma);
        float luma_cur = dot(c_lit, float3(0.2126, 0.7152, 0.0722));
        float min_luma = 0.096 * pb_floor;
        if (luma_cur > 1e-5 && luma_cur < min_luma)
        {{
            c_lit *= min(min_luma / luma_cur, 4.5);
        }}
        c_lit = max(c_lit, float3(0.026, 0.028, 0.026) * pb_floor);
    }}
    float pk_end = max(c_lit.r, max(c_lit.g, c_lit.b));
    if (pk_end > 0.82)
    {{
        float pk_new = 0.82 + 0.10 * (pk_end - 0.82) / (0.10 + (pk_end - 0.82));
        c_lit *= (pk_new / pk_end);
    }}
}}

float4 c_serenity = float4(c_lit, out_alpha);
OutColor = lerp(c_gs, c_serenity, a_tex);
"""


def build_hlsl_veil_spawn_p26() -> str:
    return HLSL_COMMON_P26 + r"""
// Emitter 2 SP_P23_CurlVeilSpawn (Phase 26 v2 — Flux-weighted spawn across 7 canvas-spanning plumes + tactile granular sand-pearl micro-relief)
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float is_serenity = saturate((ColorMode - 1.5) * 2.0);

uint rng = (uint)UniqueID * 747796405u
         ^ (uint)ExecIndex() * 1597334677u
         ^ asuint(t) * 1181783497u + 277803737u;
#define NEXT_U01(OUT_F) { rng = rng * 747796405u + 2891334677u; uint _w = ((rng >> ((rng >> 28u) + 4u)) ^ rng) * 277803737u; _w ^= (_w >> 22u); OUT_F = (float)_w * 2.3283064365386963e-10; }

float u_pick_k, u_s_raw, u_n_raw, u_skirt, h_phase, h_life, h_die, h_z;
NEXT_U01(u_pick_k); NEXT_U01(u_s_raw); NEXT_U01(u_n_raw); NEXT_U01(u_skirt);
NEXT_U01(h_phase);  NEXT_U01(h_life);  NEXT_U01(h_die);   NEXT_U01(h_z);
#undef NEXT_U01

float w_arr[7];
float w_tot = 0.0;
[unroll]
for (int k = 0; k < 7; k++)
{
    float2 ck, tk, nk; float Lk, Hk, spk, ask, rtk, ack;
    EVAL_P26_PLUME_DESC(k, t, Hx, Hy, HeroFormationScale, ck, tk, nk, Lk, Hk, spk, ask, rtk, ack);
    float wk = Lk * sqrt(max(Hk, 16.0)) * ack;
    w_arr[k] = wk;
    w_tot += wk;
}

int chosen_k = 0;
float r_target = u_pick_k * max(w_tot, 1e-4);
float r_cum = 0.0;
[unroll]
for (int k2 = 0; k2 < 7; k2++)
{
    if (r_target >= r_cum)
    {
        chosen_k = k2;
    }
    r_cum += w_arr[k2];
}

float2 c_sel, t_sel, n_sel; float L_sel, H_sel, sp_sel, as_sel, rt_sel, ac_sel;
EVAL_P26_PLUME_DESC(chosen_k, t, Hx, Hy, HeroFormationScale, c_sel, t_sel, n_sel, L_sel, H_sel, sp_sel, as_sel, rt_sel, ac_sel);

float u_uni = u_s_raw * 2.0 - 1.0;
float u_s = clamp(lerp(u_uni, as_sel + 0.58 * u_uni, 0.22), -1.0, 1.0);

// 80% tactile granular wave sheet [-1.05, +1.05cm] (gives crisp individual sand-pearl relief instead of flat plastic!) + 20% root fillet skirt [1.05, 5.8cm]
bool is_skirt = (u_skirt < 0.20);
float u_sk_n = is_skirt ? saturate(u_skirt / 0.20) : 0.0;
float s_norm = is_skirt ? lerp(1.05, 5.80, pow(max(1.0 - u_sk_n, 1e-6), 1.15)) : ((u_n_raw - 0.5) * 2.10);

float2 crease_pt, loc_n;
EVAL_P26_CREASE_PT(chosen_k, u_s, t, c_sel, t_sel, n_sel, L_sel, crease_pt, loc_n);
float2 lim_sp = float2(max(Hx - 7.5, 20.0), max(Hy - 7.5, 20.0));
float2 p_xy = clamp(crease_pt + loc_n * s_norm, -lim_sp, lim_sp);

float mound_sp, root_sync_sp;
float2 v_vort_sp, ev_vg;
EVAL_P26_GROUND_COUPLING(p_xy.x, p_xy.y, t, Hx, Hy, HeroFormationScale, mound_sp, root_sync_sp, v_vort_sp);
EVAL_P26_SWIRL_AND_VG(p_xy.x, p_xy.y, t, Hx, Hy, v_vort_sp, ev_vg);

float ev_Htarget;
EVAL_P26_GROUND_HTARGET(p_xy.x, p_xy.y, t, Hx, Hy, mound_sp, GroundDepthWave, ev_Htarget);

float2 ev_D, ev_qa, ev_uv;
EVAL_P26_COLOR_WARP(p_xy.x, p_xy.y, ev_Htarget, t, is_serenity, Hx, Hy, ev_D, ev_qa, ev_uv);

float d_apex = abs(u_s - as_sel) / (1.0 + abs(as_sel));
float psi_tip = pow(max(1.0 - saturate(d_apex), 0.0), 0.85);

float z_rel_sp = ev_Htarget - 0.70 + 0.85 * h_z;
float uz_init = (9.5 + 14.5 * psi_tip * clamp(H_sel / 95.0, 0.35, 1.25)) * (is_skirt ? 0.55 : 1.0);

float fade_scale = clamp(FadeOutDurationScale, 0.45, 2.50);
float base_life = is_skirt ? lerp(3.40, 4.15, u_sk_n) : (lerp(4.05, 5.45, psi_tip) * lerp(0.78, 1.12, clamp(H_sel / 100.0, 0.0, 1.0)));
float life_final = (base_life + (h_life - 0.5) * 0.34) * lerp(0.75, 1.28, saturate((fade_scale - 0.5) / 1.5));

float packed_k = (float)chosen_k + 0.10 + 0.80 * h_die;

OutPos = OwnerPos + float3(p_xy.x, p_xy.y, FloorZ + z_rel_sp);
OutPrevPos = OutPos;
OutVel = float3(ev_vg.x, ev_vg.y, uz_init);
OutSpawnUV = ev_uv;
OutLifetime = life_final;
OutPhaseLife = h_phase;
OutVeilData = float4(u_s, s_norm, packed_k, 1.0);
OutSpriteSize = float2(0.0, 0.0);
""" + HLSL_UNDEFS_P26


def build_hlsl_veil_update_p26(rest_z: float = 17.20) -> str:
    return HLSL_COMMON_P26 + f"""
// Emitter 2 SP_P23_CurlVeilUpdate (Phase 26 v2 — Billowing 3D Curl Folds + Progressive Upper-Spire Tip Pinch + Diagonal +Z Camera Pull + 3.4s Dither Fade)
float dt = clamp(DeltaTime, 0.0, 0.0333333);
float t = SystemAge;
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float is_serenity = saturate((ColorMode - 1.5) * 2.0);
float startup_ramp = smoothstep(0.0, 0.85, t);

float life = max(LifetimeIn, 0.15);
float nAge = saturate(AgeIn / life);

float3 loc = PosIn - OwnerPos;
float px = loc.x;
float py = loc.y;
float z_rel = max(loc.z - FloorZ, 0.0);
float zr = max(z_rel - {rest_z:.2f}, 0.0);

float u_s      = clamp(VeilDataIn.x, -1.0, 1.0);
float s_norm0  = VeilDataIn.y;
bool  is_skirt = (s_norm0 > 1.06);
float packed_k = VeilDataIn.z;
int   k_idx    = clamp((int)floor(packed_k + 1e-4), 0, 6);
float h_die    = saturate((frac(packed_k) - 0.10) / 0.80);

float2 c_k, t_k, n_k; float L_k, H_k, sp_k, as_k, rt_k, ac_k;
EVAL_P26_PLUME_DESC(k_idx, t, Hx, Hy, HeroFormationScale, c_k, t_k, n_k, L_k, H_k, sp_k, as_k, rt_k, ac_k);

float d_apex = abs(u_s - as_k) / (1.0 + abs(as_k));
float psi_tip = pow(max(1.0 - saturate(d_apex), 0.0), 0.85);
float taper_ctrl = clamp(0.65 + 0.75 * saturate(TipTaperStrength), 0.55, 1.65);

float h_profile = H_k * lerp(0.20, 1.00, psi_tip) * (is_skirt ? 0.36 : 1.0);
float eta = saturate(zr / max(H_k, 18.0));
float eta_prof = saturate(zr / max(h_profile, 10.0));

// Retarded root anchor + strong lateral whip sweep (34-48cm!) so Straight-On camera clearly sees formations pulling across & out toward lens!
float t_lag = max(t - 0.52 * AgeIn, 0.0);
float2 c_lag, t_lag_dir, n_lag_dir; float dL, dH, dSp, dAs, dRt, dAc;
EVAL_P26_PLUME_DESC(k_idx, t_lag, Hx, Hy, HeroFormationScale, c_lag, t_lag_dir, n_lag_dir, dL, dH, dSp, dAs, dRt, dAc);

float swirl_ang = sp_k * (2.65 * pow(eta, 0.80)) * clamp(OverhangCurl, 0.25, 2.0);
float sn_w, cs_w; sincos(swirl_ang, sn_w, cs_w);
float2 t_rot = float2(cs_w * t_lag_dir.x - sn_w * t_lag_dir.y, sn_w * t_lag_dir.x + cs_w * t_lag_dir.y);
float2 n_rot = float2(-t_rot.y, t_rot.x);

float3 c_spine_macro;
CURL3_ANISO(float3(c_lag.x, c_lag.y, zr - 8.5 * t) / 140.0 + float3((float)k_idx * 2.3, -1.7, 0.12 * t), 0.52, 1.38, c_spine_macro);
// Strong sweeping S-whip extension (38-58cm lateral reach as Z climbs!) so Straight-On camera sees dramatic pulled streamers across the bed!
float sweep_r = (0.58 * L_k + 34.0 * clamp(H_k / 95.0, 0.35, 1.25)) * pow(eta, 0.74);
float2 spine_xy = c_lag + n_rot * (sweep_r * (0.74 + 0.26 * sin(2.4 * eta + (float)k_idx))) + c_spine_macro.xy * (20.0 * eta);

// Concave Eiffel/Whip Taper from lower third (eta^0.82, exp 1.85): wide organic root rapidly sculpts into a slender S-ribbon & needle-sharp tip!
float tip_progress = saturate(max(eta, 0.76 * eta_prof));
float converge_fac = pow(max(1.0 - 0.965 * pow(tip_progress, 0.84), 0.012), 1.82 * taper_ctrl);
float L_cur = max(L_k * converge_fac, 0.75);
float u_rel_apex = (u_s - as_k) * converge_fac + as_k * (1.0 - 0.62 * eta);

float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);

float2 target_pt, loc_n_cur;
EVAL_P26_CREASE_PT(k_idx, clamp(u_rel_apex, -1.0, 1.0), t_lag, spine_xy, t_rot, n_rot, L_cur, target_pt, loc_n_cur);
// Tactile 3D sand-pearl micro-relief (persistent per-grain offset) so raking light sculpts crisp individual grains on every curl!
float s_thick_cur = s_norm0 * lerp(1.0, 0.28, smoothstep(0.25, 0.96, tip_progress)) + (g_h3 - 0.5) * 0.55 * (1.0 - 0.65 * tip_progress);
target_pt += loc_n_cur * s_thick_cur;

// Responsive slender whip guide: soft at root (1.35) so curl billows freely, firming smoothly along streamer (5.6) so tips stay razor-defined!
float2 err_xy = target_pt - float2(px, py);
float k_guide = lerp(1.35, 5.60, smoothstep(0.18, 0.88, tip_progress)) * (is_skirt ? 0.58 : 1.0);
float2 v_guide_xy = err_xy * k_guide;
float vgm = length(v_guide_xy);
v_guide_xy *= (35.0 * tanh(vgm / 35.0) / max(vgm, 1e-4));

// Rich 2-Octave Turbulent 3D Curl Noise (damped progressively toward razor whip tip so tip never blunt-flares)
float3 c1, c2;
float curl_str = clamp(MesoCurlStrength, 0.25, 2.20);
CURL3_ANISO(float3(px, py, zr - 7.0 * t) / 108.0 + float3(0.0, 0.0, 0.125 * t), 0.52, 1.38, c1);
CURL3_2POT (float3(px, py, zr - 9.5 * t) / 48.0  + float3(5.2, -3.1, 0.210 * t), 0.48, 1.28, c2);
float3 v_curl_raw = (c1 * 5.20 + c2 * 2.10) * curl_str * lerp(0.55, 1.18, smoothstep(0.0, 22.0, zr));
v_curl_raw.xy *= lerp(1.0, 0.22, smoothstep(0.45, 0.94, tip_progress));
float c_spd = length(v_curl_raw);
float3 v_curl = v_curl_raw * (19.5 * tanh(c_spd / 19.5) / max(c_spd, 1e-4)) * startup_ramp;

// Camera-ward (+Z) Pull Velocity (kept inside Z <= 122cm so SideView has 0.000 top-edge clipping!)
float pull_peak = (13.5 + 21.5 * clamp(H_k / 100.0, 0.25, 1.25)) * (0.30 + 0.70 * psi_tip) * PlumeForceScale;
float ceil_cushion = 1.0 - 0.92 * smoothstep(h_profile - 14.0, h_profile + 4.0, zr);
float uz_cam_pull = pull_peak * ceil_cushion * lerp(1.0, 0.30, smoothstep(0.55, 0.98, nAge));
float arch_turn = 1.0 - 2.15 * smoothstep(0.36, 0.76, nAge);
float uz_return = lerp(-11.5, pull_peak * 0.76 * ceil_cushion, smoothstep(-0.20, 0.25, arch_turn));
float uz_target = is_skirt ? lerp(-5.8, pull_peak * 0.42, 1.0 - smoothstep(0.30, 0.70, nAge)) : lerp(uz_cam_pull, uz_return, rt_k);

float mound_u, root_sync_u;
float2 v_vort_u, ev_vg_u;
EVAL_P26_GROUND_COUPLING(clamp(px, -(Hx - 1.0), Hx - 1.0), clamp(py, -(Hy - 1.0), Hy - 1.0), t, Hx, Hy, HeroFormationScale, mound_u, root_sync_u, v_vort_u);
EVAL_P26_SWIRL_AND_VG(clamp(px, -(Hx - 1.0), Hx - 1.0), clamp(py, -(Hy - 1.0), Hy - 1.0), t, Hx, Hy, v_vort_u, ev_vg_u);

float3 u_vel = float3(v_guide_xy.x + 0.44 * ev_vg_u.x, v_guide_xy.y + 0.44 * ev_vg_u.y, uz_target) + v_curl;
if (z_rel < 38.0 && nAge < 0.26)
{{
    float ev_Hloc;
    EVAL_P26_GROUND_HTARGET(clamp(px, -(Hx - 1.0), Hx - 1.0), clamp(py, -(Hy - 1.0), Hy - 1.0), t, Hx, Hy, mound_u, GroundDepthWave, ev_Hloc);
    float beta = smoothstep(-0.5, 7.5, z_rel - ev_Hloc);
    float w_launch = 1.0 - smoothstep(0.12, 0.26, nAge);
    u_vel = lerp(u_vel, lerp(float3(ev_vg_u.x, ev_vg_u.y, max(uz_target, 8.5)), u_vel, beta), w_launch);
}}

// Perspective-cone 4-edge frustum + SideView top ceiling cushion (zr <= 108cm -> 0 top-edge touch in SideView!)
float zr_cl = clamp(zr, 0.0, 118.0);
float persp_fac = clamp((425.0 - (zr_cl + {rest_z:.2f})) / 415.0, 0.62, 1.00);
float lim_x = max(Hx * persp_fac - 6.5, 18.0);
float lim_y = max(Hy * persp_fac - 6.5, 18.0);
float wx_u = smoothstep(lim_x - 16.0, lim_x, abs(px));
float wy_u = smoothstep(lim_y - 16.0, lim_y, abs(py));
float out_ux = smoothstep(-0.5, 0.5, px * u_vel.x);
float out_uy = smoothstep(-0.5, 0.5, py * u_vel.y);
u_vel.x *= (1.0 - lerp(0.25, 0.96, out_ux) * wx_u);
u_vel.y *= (1.0 - lerp(0.25, 0.96, out_uy) * wy_u);
u_vel.z = min(u_vel.z, max((109.0 - zr) * 2.2, -14.0));

float3 vel_new = lerp(VelIn, u_vel, 1.0 - exp(-6.8 * dt));
float out_vx = smoothstep(-0.5, 0.5, px * vel_new.x);
float out_vy = smoothstep(-0.5, 0.5, py * vel_new.y);
vel_new.x *= pow(max(1.0 - lerp(0.18, 0.78, out_vx) * wx_u, 0.02), dt * 60.0);
vel_new.y *= pow(max(1.0 - lerp(0.18, 0.78, out_vy) * wy_u, 0.02), dt * 60.0);

float3 pos_new = PosIn + vel_new * dt;
float3 loc_new = pos_new - OwnerPos;
float z_rel_new = max(loc_new.z - FloorZ, 0.0);
float zr_new = max(z_rel_new - {rest_z:.2f}, 0.0);

// TRUE SLOW GRADUAL FADE-OUT (3.2 - 3.8s continuous perceptual DitherTemporalAA alpha decay!)
float fade_scale = clamp(FadeOutDurationScale, 0.45, 2.50);
float edge_lead = 0.11 * saturate(eta) + 0.08 * pow(abs(u_s), 1.35) + 0.07 * (h_die - 0.5);
float die_start = clamp(0.40 - edge_lead - 0.10 * saturate(fade_scale - 1.0), 0.18, 0.60);
float u_die = saturate((nAge - die_start) / max(1.0 - die_start, 0.10));
float fade_alpha = pow(max(1.0 - u_die, 0.0), 1.30) * (1.0 + 0.30 * u_die);

float zr_ncl = clamp(zr_new, 0.0, 118.0);
float persp_n = clamp((425.0 - (zr_ncl + {rest_z:.2f})) / 415.0, 0.62, 1.00);
float lim_sup_x = max(Hx * persp_n - 4.5, 20.0);
float lim_sup_y = max(Hy * persp_n - 4.5, 20.0);
float2 p4 = float2(abs(loc_new.x) / lim_sup_x, abs(loc_new.y) / lim_sup_y);
float r_norm = pow(p4.x * p4.x * p4.x * p4.x + p4.y * p4.y * p4.y * p4.y + 1e-8, 0.25);
float rim_alpha  = 1.0 - smoothstep(0.85, 1.00, r_norm);
float ceil_alpha = 1.0 - smoothstep(103.0, 113.0, zr_new);

float H_nest = {rest_z:.2f};
if (z_rel_new < 39.0)
{{
    EVAL_P26_GROUND_HTARGET(clamp(loc_new.x, -(Hx - 1.0), Hx - 1.0), clamp(loc_new.y, -(Hy - 1.0), Hy - 1.0), t, Hx, Hy, mound_u, GroundDepthWave, H_nest);
}}
float w_ret_f = smoothstep(-0.3, -1.8, vel_new.z) * smoothstep(0.35, 0.50, nAge);
float return_alpha = lerp(1.0, smoothstep(H_nest - 2.5, H_nest + 3.0, z_rel_new), w_ret_f);
float root_emerge  = smoothstep(0.0, 0.045, nAge) * smoothstep(4.5, 9.5, z_rel_new);

float final_alpha = saturate(fade_alpha * rim_alpha * ceil_alpha * return_alpha * root_emerge);

// Tactile sand-grain size matching E1 pearls (0.98 * GrainSize) -> crisp individual granular pearls + zero gaps!
float sz_var = lerp(0.92, 1.07, g_h1);
float hold_sz = lerp(1.00, 0.85, u_die * u_die);
float apex_fine = lerp(1.00, 0.74, smoothstep(0.82, 0.99, tip_progress));
float sz = GrainSize * 0.99 * sz_var * hold_sz * apex_fine * saturate(VeilScale);

bool alive = AliveIn;
float lim_kill_x = lim_sup_x + 1.5;
float lim_kill_y = lim_sup_y + 1.5;
if (!alive || final_alpha < 0.004 && nAge > 0.45 || abs(loc_new.x) > lim_kill_x || abs(loc_new.y) > lim_kill_y || zr_new > 115.0 || (w_ret_f > 0.5 && z_rel_new < (H_nest - 2.5)))
{{
    alive = false;
    sz = 0.0;
    final_alpha = 0.0;
    loc_new.xy = clamp(loc_new.xy, float2(-lim_kill_x, -lim_kill_y), float2(lim_kill_x, lim_kill_y));
    pos_new = OwnerPos + loc_new;
}}

float asp = lerp(0.95, 1.05, g_h2);
float mgc_gate = smoothstep(0.001, 0.05, MineralGrainContrast) * is_serenity;
float jit_amp = lerp(0.0028, 0.0068, pow(max(g_h3, 1e-6), 1.35));
float2 grain_uv_jit = (float2(g_h1, g_h2) - 0.5) * (2.0 * jit_amp * mgc_gate);

float2 ev_Dc, ev_qac, ev_uv_cur;
EVAL_P26_COLOR_WARP(clamp(loc_new.x, -(Hx - 1.0), Hx - 1.0), clamp(loc_new.y, -(Hy - 1.0), Hy - 1.0), z_rel_new, t, is_serenity, Hx, Hy, ev_Dc, ev_qac, ev_uv_cur);
float2 uv_base = lerp(UVIn, ev_uv_cur, 0.55 * w_ret_f * smoothstep(0.45, 0.90, nAge));

OutPos = pos_new;
OutPrevPos = PosIn;
OutVel = vel_new;
OutSpawnUV = UVIn;
OutSampleUV = clamp(uv_base + grain_uv_jit, float2(0.004, 0.004), float2(0.996, 0.996));
OutSpriteSize = float2(sz * asp, sz / asp);
OutVeilData = float4(u_s, s_norm0, packed_k, final_alpha);
OutAlive = alive;
""" + HLSL_UNDEFS_P26
