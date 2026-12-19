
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

// Smooth 0.00%-folding broad Suminagashi Color Warp (3.20/0.35 @ 148/76cm, tap=40cm + wandering orbital meander 0.42*orb @ ot=72cm)
#define EVAL_P25N_COLOR_WARP(_QX, _QY, _QZREL, _QT, _QISSER, _HX, _HY, ev_D, ev_qa, ev_uv) \
{ \
    float _wpx = clamp((_QX), -((_HX) - 1.0), (_HX) - 1.0); \
    float _wpy = clamp((_QY), -((_HY) - 1.0), (_HY) - 1.0); \
    float _wdw = min((_HX) - abs(_wpx), (_HY) - abs(_wpy)); \
    float _wwtap = smoothstep(0.0, 40.0, _wdw - 1.5); \
    float _otap  = smoothstep(0.0, 72.0, _wdw - 1.5); \
    float2 _orb  = float2(28.0 * sin(0.17 * (_QT)), 26.0 * cos(0.14 * (_QT) - 0.5)); \
    float2 _vd1, _vd2; \
    CURL2_SIMPLEX((_wpx - 0.50 * _orb.x) / 148.0 - 11.2, (_wpy - 0.50 * _orb.y) / 148.0 + 5.7, 0.165 * (_QT) + 1.7, _vd1); \
    CURL2_SIMPLEX((_wpx - 0.50 * _orb.x) / 76.0  + 4.9,  (_wpy - 0.50 * _orb.y) / 76.0  - 8.3, 0.245 * (_QT) + 5.1, _vd2); \
    ev_D = (_vd1 * 3.20 + _vd2 * 0.35) * _wwtap + (0.42 * _otap) * _orb; \
    float _wzstr = clamp((_QZREL), 0.0, 30.0); \
    float _wwstr = (1.0 - smoothstep(1.5, 7.0, _wdw)) * (1.0 - smoothstep(24.0, 34.0, (_QZREL))) * (_QISSER); \
    float _wsdx  = ((_wzstr - 11.0) * 0.55 + 2.4 * sin(_wzstr * 0.22 + _wpy * 0.028)) * _wwstr; \
    float _wsdy  = ((_wzstr - 11.0) * 0.45 + 2.4 * cos(_wzstr * 0.20 - _wpx * 0.028)) * _wwstr; \
    ev_qa = float2(_wpx + _wsdx, _wpy + _wsdy) - ev_D * (_QISSER); \
    ev_uv = clamp((ev_qa + float2(_HX, _HY)) / float2(2.0 * (_HX), 2.0 * (_HY)), float2(0.015, 0.015), float2(0.985, 0.985)); \
}

// Smooth 0.00%-folding geometric warp (2.40/0.22 @ 132/68cm, tap=36cm)
#define EVAL_P25N_GEO_WARP(_QX, _QY, _QT, _HX, _HY, ev_D_geo, ev_qa_geo) \
{ \
    float _wpx = clamp((_QX), -((_HX) - 1.0), (_HX) - 1.0); \
    float _wpy = clamp((_QY), -((_HY) - 1.0), (_HY) - 1.0); \
    float _wdw = min((_HX) - abs(_wpx), (_HY) - abs(_wpy)); \
    float _wwtap = smoothstep(0.0, 36.0, _wdw - 1.5); \
    float2 _vdg1, _vdg2; \
    CURL2_SIMPLEX(_wpx / 132.0 - 11.2, _wpy / 132.0 + 5.7, 0.185 * (_QT) + 1.7, _vdg1); \
    CURL2_SIMPLEX(_wpx / 68.0  + 4.9,  _wpy / 68.0  - 8.3, 0.260 * (_QT) + 5.1, _vdg2); \
    ev_D_geo = (_vdg1 * 2.40 + _vdg2 * 0.22) * _wwtap; \
    ev_qa_geo = float2(_wpx, _wpy) - ev_D_geo; \
}

// Moving Hero Spotlight W_hero(x, y, t) -> makes 1 formation ~1.6x larger while keeping companions compact
#define EVAL_P25N_HERO_SPOT(_QA_GEO, _QT, _HX, _HY, _HSCALE, out_wHero) \
{ \
    float2 _hctr = float2(0.38 * (_HX) * sin(0.11 * (_QT) + 0.5), 0.38 * (_HY) * cos(0.09 * (_QT) - 0.7)); \
    float2 _hd = (_QA_GEO) - _hctr; \
    out_wHero = exp(-0.5 * dot(_hd, _hd) / (52.0 * 52.0)) * max((_HSCALE), 0.0); \
}

// Broad traveling & rotating macro ridge field (148cm + 230cm) with orbital + curl meander
#define EVAL_P25N_RIDGE_FIELD(_QA_GEO, _QT, out_phi, out_gmag, out_nDir, out_tDir, out_act, out_spire) \
{ \
    float2 _r_orb = float2(38.0 * sin(0.165 * (_QT) + 0.3), 36.0 * cos(0.135 * (_QT) - 0.6)); \
    float2 _r_meand; \
    CURL2_SIMPLEX((_QA_GEO).x / 195.0 + 3.1, (_QA_GEO).y / 195.0 - 4.7, 0.115 * (_QT), _r_meand); \
    float2 _rq = (_QA_GEO) - _r_orb - _r_meand * 18.0; \
    float _rf1 = 0.0, _rf2 = 0.0; float3 _grf1 = float3(0.0, 0.0, 0.0), _grf2 = float3(0.0, 0.0, 0.0); \
    SNOISE3_GRAD(float3(_rq.x / 148.0, _rq.y / 148.0, 0.105 * (_QT)), _rf1, _grf1); \
    SNOISE3_GRAD(float3(_rq.x / 230.0 + 5.3, _rq.y / 230.0 - 3.7, 0.075 * (_QT) + 2.1), _rf2, _grf2); \
    out_phi = _rf1 + 0.36 * _rf2; \
    float2 _gphi = _grf1.xy / 148.0 + (0.36 / 230.0) * _grf2.xy; \
    out_gmag = max(length(_gphi), 0.0045); \
    out_nDir = _gphi / out_gmag; \
    out_tDir = float2(-out_nDir.y, out_nDir.x); \
    float _na = 0.0; float3 _gna = float3(0.0, 0.0, 0.0); \
    SNOISE3_GRAD(float3(_rq.x / 160.0 - 7.1, _rq.y / 160.0 + 9.4, 0.125 * (_QT) + 4.3), _na, _gna); \
    out_act = _na; \
    out_spire = smoothstep(0.32, 0.76, 0.5 + 0.5 * _na); \
}

// 2 broad non-crossing S-fold level sets (-0.16, +0.38; 68/32%), wider mound support (14.5cm), tight rootSync (5.4cm)
#define EVAL_P25N_BANDS(_QA_GEO, _PX, _PY, _QT, _HX, _HY, out_s0, out_s1, out_s2, out_nDir, out_tDir, out_act, out_spire, out_wRim, out_bandAll, out_moundAll, out_rootSync) \
{ \
    float _b_phi, _b_gmag; \
    EVAL_P25N_RIDGE_FIELD((_QA_GEO), (_QT), _b_phi, _b_gmag, out_nDir, out_tDir, out_act, out_spire); \
    out_s0 = (_b_phi + 0.16) / _b_gmag; \
    out_s1 = (_b_phi - 0.38) / _b_gmag; \
    out_s2 = out_s1; \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    out_wRim = smoothstep(2.0, 22.0, _dw); \
    float _b0 = exp(-0.5 * (out_s0 * out_s0) / (2.8 * 2.8)) * out_wRim; \
    float _b1 = exp(-0.5 * (out_s1 * out_s1) / (2.6 * 2.6)) * out_wRim; \
    out_bandAll = max(_b0, 0.90 * _b1); \
    float _m0 = exp(-0.5 * (out_s0 * out_s0) / (14.5 * 14.5)) * out_wRim; \
    float _m1 = exp(-0.5 * (out_s1 * out_s1) / (14.0 * 14.0)) * out_wRim; \
    out_moundAll = max(_m0, 0.90 * _m1); \
    float _sy0 = exp(-0.5 * (out_s0 * out_s0) / (5.4 * 5.4)) * out_wRim; \
    float _sy1 = exp(-0.5 * (out_s1 * out_s1) / (5.4 * 5.4)) * out_wRim; \
    out_rootSync = max(_sy0, _sy1); \
}

// Higher Volumetric Wave Pedestal H_target (7.0..34.5cm rising solidly into the belly of every wave!)
#define EVAL_P25N_GROUND_HTARGET(_PX, _PY, _QT, _HX, _HY, _moundAll, _wHero, _gDepthWave, out_Htarget) \
{ \
    float _nb1, _nb2; float3 _gnb1, _gnb2; \
    SNOISE3_GRAD(float3((_PX) / 86.0 + 17.3, (_PY) / 86.0 - 9.1,  0.240 * (_QT)),       _nb1, _gnb1); \
    SNOISE3_GRAD(float3((_PX) / 38.0 - 8.4,  (_PY) / 38.0 + 13.7, 0.360 * (_QT) + 2.5), _nb2, _gnb2); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_edge = smoothstep(1.0, 14.0, _dw); \
    float _dune_macro  = (22.0 * _nb1 + 6.4 * _nb2) * max((_gDepthWave), 0.0); \
    float _mound_swell = (16.5 + 4.5 * (_wHero)) * ((_moundAll) - 0.28); \
    out_Htarget = clamp(17.50 + (_dune_macro + _mound_swell) * _w_edge, 7.0, 34.5); \
}

// Gentle incompressible mound convergence (<= 4.6 cm/s, sigma 18cm)
#define EVAL_P25N_GENTLE_FEED(_PX, _PY, _HX, _HY, _s0, _s1, _s2, _nDir, _wRim, out_vfeed) \
{ \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_keep = smoothstep(12.0, 34.0, _dw) * (_wRim); \
    float2 _vf0 = (-(_nDir)) * (4.4 * _w_keep * clamp((_s0) / 16.0, -1.0, 1.0) * exp(-0.5 * ((_s0) * (_s0)) / (18.0 * 18.0))); \
    float2 _vf1 = (-(_nDir)) * (4.0 * _w_keep * clamp((_s1) / 16.0, -1.0, 1.0) * exp(-0.5 * ((_s1) * (_s1)) / (18.0 * 18.0))); \
    float2 _vf_raw = _vf0 + _vf1; \
    float _vfm = length(_vf_raw); \
    out_vfeed = _vf_raw * (4.6 * tanh(_vfm / 4.6) / max(_vfm, 1e-4)); \
}

// Purely divergence-free ground swirl boosted (17.80/5.20 @ 82/38cm, tanh <= 33.5 cm/s) + C1 two-way wall brake
#define EVAL_P25N_SWIRL_AND_VG(_PX, _PY, _QT, _HX, _HY, _vfeed, out_vg) \
{ \
    float2 _vc1, _vc2; \
    CURL2_SIMPLEX((_PX) / 82.0,        (_PY) / 82.0,        0.220 * (_QT),       _vc1); \
    CURL2_SIMPLEX((_PX) / 38.0 + 7.3,  (_PY) / 38.0 - 4.1,  0.355 * (_QT) + 3.3, _vc2); \
    float _dw = min((_HX) - abs(_PX), (_HY) - abs(_PY)); \
    float _w_swirl_rim = 1.0 - 0.42 * (1.0 - smoothstep(2.5, 16.0, _dw)); \
    float _sw_ramp = smoothstep(0.0, 0.85, (_QT)); \
    float2 _vsw = (_vc1 * 17.80 + _vc2 * 5.20) * _w_swirl_rim * _sw_ramp; \
    float _vsm  = length(_vsw); \
    _vsw *= (33.5 * tanh(_vsm / 33.5) / max(_vsm, 1e-4)); \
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

// Emitter 1 SilkCurtainDynamics (Phase 25N — volumetric wave pedestal 7.0..34.5cm, Z-ceiling 38.0cm, divergence-free swirl 17.80/5.20 tanh<=33.5, protected basal floor u_layer<0.34, dynamic Hx/Hy C1 walls)
float Hx = max(BoxHalfExtentX, 40.0);
float Hy = max(BoxHalfExtentY, 40.0);
float3 loc_raw = PosIn - OwnerPos;
float px = clamp(loc_raw.x, -(Hx - 1.0), Hx - 1.0);
float py = clamp(loc_raw.y, -(Hy - 1.0), Hy - 1.0);
float t = SystemAge;
float z_min_org = FloorZ + 2.40 + 0.36 * sin(px * 0.11 + 0.48 * t) * cos(py * 0.09 - 0.36 * t);
float pz = clamp(loc_raw.z, z_min_org, FloorZ + 39.5);
float z_rel = max(pz - FloorZ, 0.0);

float ramp = smoothstep(0.0, 0.85, t) * PlumeForceScale;
float d_wall = min(Hx - abs(px), Hy - abs(py));
float w_wall = smoothstep(0.0, 1.8, d_wall - 0.8);

float2 ev_D_geo, ev_qa_geo;
EVAL_P25N_GEO_WARP(px, py, t, Hx, Hy, ev_D_geo, ev_qa_geo);

float w_hero;
EVAL_P25N_HERO_SPOT(ev_qa_geo, t, Hx, Hy, HeroFormationScale, w_hero);

float s0, s1, s2, act_r, spire_r, w_rim, band_all, mound_all, root_sync;
float2 nDir, tDir;
EVAL_P25N_BANDS(ev_qa_geo, px, py, t, Hx, Hy, s0, s1, s2, nDir, tDir, act_r, spire_r, w_rim, band_all, mound_all, root_sync);

float g_h1, g_h2, g_h3;
HASH3_UINT_FROM_F(PhaseLifeIn, g_h1, g_h2, g_h3);
float u_layer = pow(max(g_h3, 1e-6), 0.72);

float2 v_feed, ev_vg;
EVAL_P25N_GENTLE_FEED(px, py, Hx, Hy, s0, s1, s2, nDir, w_rim, v_feed);
// Pure divergence-free swirl on basal floor seal (u_layer < 0.34) -> ZERO evacuated holes under ridges!
float w_feed_z = 0.50 * smoothstep(8.0, 13.5, z_rel) * smoothstep(0.34, 0.60, u_layer);
EVAL_P25N_SWIRL_AND_VG(px, py, t, Hx, Hy, v_feed * w_feed_z, ev_vg);

float H_target = 17.50;
float vz_curl = 0.0;
if (z_rel > 1.5)
{
    EVAL_P25N_GROUND_HTARGET(px, py, t, Hx, Hy, mound_all, w_hero, GroundDepthWave, H_target);
    float3 c_g3d;
    CURL3_2POT(float3(px, py, z_rel - 4.0 * t) / 110.0 + float3(3.1, -6.4, 0.145 * t), 0.55, 0.90, c_g3d);
    float cz_raw = c_g3d.z * 3.80 * max(GroundDepthWave, 0.0) * smoothstep(2.0, 14.0, d_wall);
    vz_curl = 6.0 * tanh(cz_raw / 6.0) * ramp;
}

float g_base = lerp(0.15, 0.28, 1.0 - smoothstep(5.0, 22.0, d_wall));
float g_mask = lerp(g_base, 1.00, smoothstep(3.2, 11.5, z_rel));
float gz_eff = EffectiveGravityZ * g_mask - max(z_rel - 35.5, 0.0) * 140.0;
float damp_k = lerp(0.75, 2.30, smoothstep(27.5, 37.5, z_rel));
float3 F = float3(0.0, 0.0, gz_eff) - damp_k * VelIn;

// Continuously stratified 3D volumetric sand bed rising cleanly into active wave pedestals (z_stratum 2.80..34.5cm)
float z_stratum = lerp(2.80, H_target, u_layer);
float w_stratum = smoothstep(0.05, 0.20, u_layer) * (1.0 - smoothstep(35.8, 39.2, z_rel)) * ramp;
float g_buoy = -EffectiveGravityZ * g_mask;
F.z += (g_buoy + (z_stratum - z_rel) * 56.0 + (vz_curl - VelIn.z) * (5.4 * u_layer)) * w_stratum;
float w_basal = (1.0 - smoothstep(0.08, 0.22, u_layer)) * ramp;
F.z += (g_buoy + (3.20 - z_rel) * 42.0) * w_basal;

float w_surf_xy = (0.35 + 0.65 * u_layer) * (1.0 - smoothstep(35.5, 39.5, z_rel)) * w_wall * ramp;
F.xy += (ev_vg - VelIn.xy) * (13.50 * w_surf_xy);

float wx_box = smoothstep(Hx - 5.5, Hx - 1.6, abs(px));
float wy_box = smoothstep(Hy - 5.5, Hy - 1.6, abs(py));
float out_bx = smoothstep(-0.5, 0.5, px * VelIn.x);
float out_by = smoothstep(-0.5, 0.5, py * VelIn.y);
F.x -= VelIn.x * (18.0 * wx_box * (0.25 + 0.75 * out_bx));
F.y -= VelIn.y * (18.0 * wy_box * (0.25 + 0.75 * out_by));
F.z -= (1.0 - smoothstep(1.4, 6.5, d_wall)) * smoothstep(32.0, 37.0, z_rel) * 140.0;

OutPos = OwnerPos + float3(px, py, pz);
OutLocalRel = float3(px, py, z_rel);
OutPhysicsForce = F;

#undef EVAL_P25N_SWIRL_AND_VG
#undef EVAL_P25N_GENTLE_FEED
#undef EVAL_P25N_GROUND_HTARGET
#undef EVAL_P25N_BANDS
#undef EVAL_P25N_RIDGE_FIELD
#undef EVAL_P25N_HERO_SPOT
#undef EVAL_P25N_GEO_WARP
#undef EVAL_P25N_COLOR_WARP
#undef CURL3_2POT
#undef CURL3_ANISO
#undef CURL2_SIMPLEX
#undef SNOISE3_GRAD
#undef HASH3_UINT_FROM_F
