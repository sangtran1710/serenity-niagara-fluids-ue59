# V12 stock mesh representation gate

## Required inspections
- Mesh inspected: `/Engine/BasicShapes/Sphere.Sphere`
- Geometry metadata: StaticMesh, one LOD, 960 triangles, 559 vertices, Nanite invalid. It is a closed spherical silhouette with no flat bottom or square cut edge, so its shape is physically suitable as an individual rounded granular voxel.
- CPU sampling note: `allow_cpu_access=false`, so CPU triangle sampling is blocked. This does not invalidate static mesh rendering, but it limits runtime sampling guarantees.
- Material inspected: `/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial`
- Material graph: 2 parameter expressions, opaque blend, `MSM_DefaultLit`, color `(0.9,0.9,0.9,1)`, roughness `0.6407`, two-sided false.
- Niagara compatibility: `bUsedWithNiagaraMeshParticles=false` and `bUsedWithNiagaraSprites=false`. The material is lit and opaque, but it is not compiled for Niagara mesh particles.

## Decision
Rejected for V12 assignment. Enabling the usage flag would mutate engine content and still would not provide a project-owned validated material. Assigning it as-is risks an incompatible renderer/material path. No V12 Niagara scratch system, mesh renderer, capture, compile, master edit, commit, or push was performed.
Evidence from UE5.9 ProceduralMeshLibrary LOD0 section 0 in V12verts.json and orthographic convex hulls in V12projection.png shows round front and side silhouettes. This projection does not test manifold closure. No textures in graph, mip/compression checks inapplicable. Automatic editor usage is enabled, so the false usage flag means compatibility remains unverified. A project scratch duplicate could enable usage independently.
