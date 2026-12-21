
// ApplyColorMode / CurlVeilApplyColor (Phase 25O — unbleached Palette V17 v2 watercolor mineral tones, pow 1.15 * 1.06, min_luma 0.096, micro_luma 0.095, soft knee 0.82, strict Pure Black 0,0,0 zero-lift)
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
        float Yband        = max(raw_luma, clamp(0.088 + 0.82 * raw_luma, 0.088, 0.46));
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
    float micro_luma   = 1.0 + 0.095 * (g_m1 - 0.5) * smoothstep(0.001, 0.05, mgc) * smoothstep(0.008, 0.035, peak_sig);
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
        c_lit = pow(max(c_lit, 0.0), 1.15) * 1.06;
        float pb_floor = smoothstep(0.0005, 0.0045, raw_luma);
        float luma_cur = dot(c_lit, float3(0.2126, 0.7152, 0.0722));
        float min_luma = 0.096 * pb_floor;
        if (luma_cur > 1e-5 && luma_cur < min_luma)
        {
            c_lit *= min(min_luma / luma_cur, 4.5);
        }
        c_lit = max(c_lit, float3(0.026, 0.028, 0.026) * pb_floor);
    }
    float pk_end = max(c_lit.r, max(c_lit.g, c_lit.b));
    if (pk_end > 0.82)
    {
        float pk_new = 0.82 + 0.10 * (pk_end - 0.82) / (0.10 + (pk_end - 0.82));
        c_lit *= (pk_new / pk_end);
    }
}

float4 c_serenity = float4(c_lit, SampledColor.a);
OutColor = lerp(c_gs, c_serenity, a_tex);
