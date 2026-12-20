uint uid18=(uint)UID;
uint3 rnd=uint3(uid18,uid18+123441u,uid18+82531u)*747796405u+2891336453u;
rnd=((rnd>>((rnd>>28u)+4u))^rnd)*277803737u;
float3 jitter=float3(rnd^(rnd>>22u))*2.3283064365386963e-10;
float t=TimeIn-6.5;
float2 foot, label;
float z0;
int region=0;
float grainScale=min(HX,HY);
if(uid18<525696u)
{
    // Two interleaved strata. The top layer stays alive at full coverage.
    uint cell=uid18%262848u;
    float layer=(uid18>=262848u)?1.:0.;
    label=2.*(float2(cell%444u,cell/444u)+.25+.5*layer+.28*(jitter.xy-.5))/float2(444.,592.)-1.;
    foot=F18.flowMap(label,0.,t,false);
    z0=(-.82*layer+.23*(jitter.z-.5))*Grain/grainScale;
}
else
{
    // Stratified injection along moving ridges. No material is removed from the bed.
    float select18=jitter.z;
    region=select18<.414?1:(select18<.614?2:(select18<.752?3:(select18<.86?4:(select18<.943?5:6))));
    float2 n=F18.normalAxis(region);
    float2 tangent=float2(-n.y,n.x);
    float u=(float((uid18*557u)%1511u)+jitter.x)/1511.;
    float2 bounds=F18.span(region);
    float s=lerp(bounds.x,bounds.y,u);
    float4 a=F18.ridge(region,s,t);
    float lateral=(jitter.y-.5)*4.35*Grain/grainScale;
    float2 root=n*(a.x-.905*a.y+lateral)+tangent*s;
    foot=F18.bank(F18.flowMap(root,0.,t,false),0.,false);
    label=F18.flowMap(foot,0.,t,true);
    z0=Grain*(.34*frac(97.37*jitter.x)-.17)/grainScale;
}
float3 pos18=float3(foot*float2(HX,HY),FloorZ+grainScale*(Ground*F18.heave(foot,t)+z0));
OutPos=OwnerPos+pos18;
OutPrevPos=OutPos;
OutVel=float3(0.,0.,0.);
OutVeilData=float4(label,float(region),frac(87.37*jitter.y+31.6*jitter.z));
// Pigment strata are fixed in material space and sampled live via User.ColorTexture.
float2 mineral=F18.twist(label,float2(-.06,.01),.93,2.66);
mineral=F18.twist(mineral,float2(.36,.27),.61,-2.95);
mineral=F18.twist(mineral,float2(-.49,-.34),.5,3.23);
mineral=F18.twist(mineral,float2(-.52,.50),.45,2.45);
mineral=F18.twist(mineral,float2(.43,-.49),.50,-2.24);
float seam=sin(8.1*mineral.y+2.5*cos(4.3*mineral.x));
mineral.x+=.14*seam+.036*sin(19.*mineral.y+7.*mineral.x);
mineral.y+=.098*cos(8.7*mineral.x+2.3*seam)+.011*sin(31.*mineral.x);
mineral+=.005*(jitter.xy-.5);
OutSpawnUV=.999-abs(frac(.5*(.5+.5*mineral))*2.-1.)*.998;
OutLifetime=region==0?1.e8:6.2;
OutPhaseLife=region==0?1.:0.;
OutSpriteSize=float2(Grain,Grain)*(.95+.05*OutVeilData.w);
