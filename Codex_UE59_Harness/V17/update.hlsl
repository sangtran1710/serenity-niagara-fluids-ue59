int region=int(DataIn.z+.5);
float t=TimeIn-6.5;
float2 ext=float2(HX,HY);
float unit=min(HX,HY);
float3 oldPos=PosIn-OwnerPos;
float3 next17;
float alpha=1.;
if(region==0)
{
    float2 foot=F17.bedMap(DataIn.xy,t,false);
    float z0=(-.82*step(262848.,float(UID))+.23*(frac(DataIn.w*23.1)-.5))*Grain;
    next17=float3(foot*ext,FloorZ+unit*Ground*F17.heave(foot,t)+z0);
}
else
{
    float2 n=F17.normalAxis(region);
    float2 tangent=float2(-n.y,n.x);
    float2 q=oldPos.xy/ext;
    float height=(oldPos.z-FloorZ)/unit-Ground*F17.heave(q,t-Dt);
    float3 p=float3(dot(q,n),dot(q,tangent),height);
    // Midpoint integration in local coordinates. The previous 3D position,
    // including depth, is the initial state of each step.
    p=F17.jet(p,region,t-Dt,true);
    float3 k1=F17.field(p,region,t-Dt,max(.15,Hero),Curl);
    float3 k2=F17.field(p+.5*Dt*k1,region,t-.5*Dt,max(.15,Hero),Curl);
    // Carry the vortex core with the source ridge. This shear translates
    // each cross-section without broadening it as the source meanders.
    float oldAxis=F17.ridge(region,p.y,t-Dt).x;
    p+=Dt*k2;
    p.x+=F17.ridge(region,p.y,t).x-oldAxis;
    p=F17.jet(p,region,t,false);
    float2 stepXY=n*p.x+tangent*p.y;
    // Returning grains settle into the persistent stratum.
    p.z=max(-Grain/unit,p.z);
    next17=float3(stepXY*ext,FloorZ+unit*(p.z+Ground*F17.heave(stepXY,t)));
    alpha=smoothstep(0.,.14,AgeIn)*smoothstep(0.,max(.1,3.2*FadeScale),LifeIn-AgeIn);
}
OutPos=OwnerPos+next17;
OutPrevPos=PosIn;
OutVel=(next17-oldPos)/max(.00001,Dt);
OutVeilData=DataIn;
OutSpawnUV=UVIn;
OutSampleUV=UVIn;
OutPhaseLife=alpha;
OutSpriteSize=float2(Grain,Grain)*(.95+.05*DataIn.w);
OutAlive=AliveIn;
