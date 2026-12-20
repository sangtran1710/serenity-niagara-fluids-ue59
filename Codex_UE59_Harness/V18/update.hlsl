int region=int(DataIn.z+.5);
float t=TimeIn-6.5;
float2 ext=float2(HX,HY);
float unit=min(HX,HY);
float3 oldPos=PosIn-OwnerPos;
float3 next18;
float alpha=1.;
if(region==0)
{
    float2 foot=F18.flowMap(DataIn.xy,0.,t,false);
    float z0=(-.82*step(262848.,float(UID))+.23*(frac(DataIn.w*23.1)-.5))*Grain;
    next18=float3(foot*ext,FloorZ+unit*Ground*F18.heave(foot,t)+z0);
}
else
{
    float2 n=F18.normalAxis(region);
    float2 tangent=float2(-n.y,n.x);
    float2 q=oldPos.xy/ext;
    float height=(oldPos.z-FloorZ)/unit-Ground*F18.heave(q,t-Dt);
    float2 localXY=F18.flowMap(F18.bank(q,height,true),height,t-Dt,true);
    float3 p=float3(dot(localXY,n),dot(localXY,tangent),height);
    // Midpoint integration in local coordinates. The previous 3D position,
    // including depth, is the initial state of each step.
    p=F18.jet(p,region,t-Dt,true);
    p=F18.lip(p,region,t-Dt,true);
    float3 k1=F18.field(p,region,t-Dt,max(.15,Hero),Curl);
    float3 k2=F18.field(p+.5*Dt*k1,region,t-.5*Dt,max(.15,Hero),Curl);
    // Integrate the roll in a translating and dilating vortex frame.
    // The local length scale follows the same material trajectory as the parcel.
    float4 prev=F18.ridge(region,p.y,t-Dt);
    float3 advected=p+Dt*k2;
    float4 curr=F18.ridge(region,advected.y,t);
    float2 rel=float2((advected.x-prev.x)/prev.y,advected.z/prev.z);
    p=float3(curr.x+rel.x*lerp(prev.y,curr.y,.74),advected.y,rel.y*lerp(prev.z,curr.z,.64));
    p=F18.lip(p,region,t,false);
    p=F18.jet(p,region,t,false);
    float2 stepXY=F18.bank(F18.flowMap(n*p.x+tangent*p.y,p.z,t,false),p.z,false);
    // Returning grains settle into the persistent stratum.
    p.z=max(-Grain/unit,p.z);
    next18=float3(stepXY*ext,FloorZ+unit*(p.z+Ground*F18.heave(stepXY,t)));
    alpha=smoothstep(0.,.14,AgeIn)*smoothstep(0.,max(.1,3.2*FadeScale),LifeIn-AgeIn);
}
OutPos=OwnerPos+next18;
OutPrevPos=PosIn;
OutVel=(next18-oldPos)/max(.00001,Dt);
OutVeilData=DataIn;
OutSpawnUV=UVIn;
OutSampleUV=UVIn;
OutPhaseLife=alpha;
OutSpriteSize=float2(Grain,Grain)*(.95+.05*DataIn.w);
OutAlive=AliveIn;
