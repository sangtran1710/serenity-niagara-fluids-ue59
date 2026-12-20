uint uid17=(uint)UID;
uint3 rnd=uint3(uid17,uid17+123441u,uid17+82531u)*747796405u+2891336453u;
rnd=((rnd>>((rnd>>28u)+4u))^rnd)*277803737u;
float3 jitter=float3(rnd^(rnd>>22u))*2.3283064365386963e-10;
float t=TimeIn-6.5;
float2 foot, label;
float z0;
int region=0;
float grainScale=min(HX,HY);
if(uid17<525696u)
{
    // Two interleaved strata. The top layer stays alive at full coverage.
    uint cell=uid17%262848u;
    float layer=(uid17>=262848u)?1.:0.;
    label=2.*(float2(cell%444u,cell/444u)+.25+.5*layer+.28*(jitter.xy-.5))/float2(444.,592.)-1.;
    foot=F17.bedMap(label,t,false);
    z0=(-.82*layer+.23*(jitter.z-.5))*Grain/grainScale;
}
else
{
    // Stratified injection along moving ridges. No material is removed from the bed.
    float select17=jitter.z;
    region=(select17<.525)?1:((select17<.765)?2:((select17<.91)?3:4));
    float2 n=F17.normalAxis(region);
    float2 tangent=float2(-n.y,n.x);
    float u=(float((uid17*557u)%1511u)+jitter.x)/1511.;
    float s=(region==1)?lerp(-.84,.84,u):((region==2)?lerp(-.64,.63,u):((region==3)?lerp(-.55,.24,u):lerp(-.39,.39,u)));
    float4 a=F17.ridge(region,s,t);
    float lateral=(jitter.y-.5)*5.4*Grain/grainScale;
    foot=n*(a.x-.905*a.y+lateral)+tangent*s;
    label=F17.bedMap(foot,t,true);
    z0=Grain*(.34*frac(97.37*jitter.x)-.17)/grainScale;
}
float3 pos17=float3(foot*float2(HX,HY),FloorZ+grainScale*(Ground*F17.heave(foot,t)+z0));
OutPos=OwnerPos+pos17;
OutPrevPos=OutPos;
OutVel=float3(0.,0.,0.);
OutVeilData=float4(label,float(region),frac(87.37*jitter.y+31.6*jitter.z));
// Pigment strata are fixed in material space and sampled live via User.ColorTexture.
float2 mineral=F17.twist(label,float2(-.08,-.08),.94,2.48);
mineral=F17.twist(mineral,float2(.37,.24),.55,-1.49);
mineral=F17.twist(mineral,float2(-.44,-.39),.49,2.26);
mineral+=.026*float2(sin(12.*label.y+5.*label.x),cos(11.*label.x-4.*label.y));
OutSpawnUV=clamp(.5+.5*mineral,.002,.998);
OutLifetime=region==0?1.e8:6.2;
OutPhaseLife=region==0?1.:0.;
OutSpriteSize=float2(Grain,Grain)*(.95+.05*OutVeilData.w);
