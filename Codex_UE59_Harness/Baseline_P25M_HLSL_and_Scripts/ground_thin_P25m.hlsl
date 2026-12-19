
// Emitter 1 ThinFoldAndHooks (Phase 25N — dynamic Hx/Hy dt-invariant C1 two-way wall braking + raised 38.0cm 3D wave pedestal ceiling)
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

vel.z = min(vel.z, sqrt(320.0 * max(0.0, 38.0 - z_rel)));

float wx_br = smoothstep(Hx - 4.8, Hx - 1.6, abs(px));
float wy_br = smoothstep(Hy - 4.8, Hy - 1.6, abs(py));
float out_x = smoothstep(-0.5, 0.5, px * vel.x);
float out_y = smoothstep(-0.5, 0.5, py * vel.y);
vel.x *= pow(max(1.0 - lerp(0.20, 0.85, out_x) * wx_br, 0.02), dt * 60.0);
vel.y *= pow(max(1.0 - lerp(0.20, 0.85, out_y) * wy_br, 0.02), dt * 60.0);
float d_wall = min(Hx - abs(px), Hy - abs(py));
float top_rim = (1.0 - smoothstep(1.5, 5.5, d_wall)) * smoothstep(32.5, 37.5, z_rel);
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
