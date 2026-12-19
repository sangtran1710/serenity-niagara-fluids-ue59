# Volumetric 3D Curl Curtains, Leeward Buttress & Cohesive Crest Dissolve (UE 5.8 - 5.9)

## 1. Organic Arched Calla-Lily Profiles (Preventing Flat-Topped Mesa Roofs)
- **Anti-Pattern (Horizontal Glass-Ceiling Clamping):** Setting a high uniform floor on `h_local_ceil` (e.g., `38 + 12 * spire_r`) while clamping `u.z -> 0` and multiplying `v_curl.z *= h_ceil_taper -> 0` parks rising curtain particles along an invisible horizontal plane for `> 1.5s` (`~40%` of lifetime), extruding rectangular flat-topped "toaster/mesa" blocks overhanging hollow dark caves in `Side View`.
- **Verified Technique:** Modulate `h_local_ceil` organically along the ridge via `sp_arch = pow(saturate(spire_r), 1.30)` (e.g., `lerp(14.0 + 40.0 * sp_arch, 48.0 + 42.0 * sp_arch, w_h)`) so ridge tails taper smoothly down into `~32 cm` sand dunes while companion and hero spires arch into rounded Calla-lily crests. Preserve `>= 48%` of `v_curl.z` at the crest (`lerp(1.0, 0.48, smoothstep(...))`) so crests keep lush 3D curvature.

## 2. Closing Leeward Overhang Tunnels (Asymmetric Mound + Volumetric Under-Buttress)
- Thin `1 cm` outer curling mantles leaning `+8..14 cm` along `+nDir` create hollow dark railway tunnels underneath when viewed from a low-angle horizontal `Side View` camera (`CineCamera_SideView` at `[-455, 0, 62]`, `pitch = -2.2`, `focal_length = 45 mm`).
- **Two-Part Continuum Fill:**
  1. Widen the `E1` sand pedestal asymmetrically on the leeward `+nDir` side (`sigma_pos = 23.0 cm` vs `sigma_neg = 13.5 cm`, swelling `H_target` up to `33.5 cm` under active curls).
  2. Split `E2` finite-lifetime spawn (`~454k - 460k/s`, `~1.88M` total live grains) into `~63%` crisp outer curling mantle (`s in [-0.30, +0.30 cm]`) and `~37%` continuous leeward under-buttress (`s_spawn = lerp(0.22, 13.5, pow(1.0 - u_b, 1.15))`, `h_butt_ceil = lerp(0.34, 0.94, u_b^0.72) * h_local_ceil`), forming a solid 3D sand-cloth ramp down into the `E1` dune slope (`<= 2.0%` enclosed tunnel void).

## 3. Cohesive Subducting Crest Dissolve & Upper Canopy Stretch Compensation
- Never fade particles in mid-air via early linear shrink (`1 - u_die`), which exposes isolated shrinking polka-dot clusters suspended over black voids.
- Hold grain diameter `>= 90%` across the first `62%` of the `~1.95 - 2.10s` fade window (`w_die = pow(max(1.0 - pow(u_die, 5.2), 0.0), 1.15)`), add upper-mantle stretch compensation (`1.0 + 0.18 * smoothstep(0.18, 0.65, nAge)`), and curl dying tips downward and inward (`-nDir`) onto the leeward buttress slope (`high_canopy_gap <= 1.2%`).

## 4. Studio Gallery Orthogonal Side Bounce (`SLS_CAPTURED_SCENE` Black-Void Fix)
- In a pure-black gallery map where `SkyLight` uses `SLS_CAPTURED_SCENE` with `lower_hemisphere_is_black = True` and `FrontBellyFill` shines from `yaw = 180 deg` (`+X -> -X`), shadowed `-X` sand faces receive `0.000` photons.
- Adding a gentle horizontal non-shadow-casting `DirectionalLight` (`pitch = -2.0 deg, yaw = 10.0 deg, intensity = 2.05, cast_shadows = False`) gives `N_floor . L = sin(2 deg) ~ 0` (`0` exterior floor lift and `0` top-down contrast washout) while illuminating `-X` vertical wave folds cleanly (`cos(2 deg) ~ 1.0`).
