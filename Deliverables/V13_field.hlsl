// V13 Scratch HLSL field. This is a structural diagnostic, not a final art pass.
float uid=(float)UID;
float u=frac(uid*0.7548776662466927);
float v=frac(uid*0.5698402909980532);
float w=frac(uid*0.43828927498834);
float q=frac(uid*0.31830988618379);
float family=step(0.18,u);
if(family<0.5)
{
    // Dense ground carrier with independent XY sampling and shallow Z relief.
    float x=(v-0.5)*330.0;
    float y=(w-0.5)*250.0;
    float z=3.0+12.0*sin(x*0.025+w*5.0)+8.0*cos(y*0.031+v*7.0)+(q-0.5)*26.0;
    OutPosition=float3(x,y,z);
    float s=2.2+1.2*frac(uid*0.2718281828);
    OutSpriteSize=float2(s,s);
    OutColor=float4(0.62,0.68,0.74,1.0);
    OutLife=3.0+1.5*frac(uid*0.193); 
}
else
{
    // Filled hero curl: centerline lies in XY, cross-section occupies depth Z and normal width.
    float t=saturate((u-0.18)/0.82);
    float ang=-0.35+3.15*t;
    float cx=-125.0+250.0*t;
    float cy=-50.0+105.0*sin(ang);
    float cz=25.0+105.0*sin(3.14159265*t);
    float rad=30.0-15.0*t;
    float phi=6.2831853*v;
    float rho=sqrt(w)*rad;
    float px=cx+(w-0.5)*rad*0.55;
    float py=cy+cos(phi)*rho;
    float pz=cz+sin(phi)*rho;
    float tip=smoothstep(0.80,1.0,t);
    px+=55.0*tip;
    py+=28.0*tip;
    pz+=20.0*tip;
    OutPosition=float3(px,py,pz);
    float s=2.4+1.5*(1.0-t);
    OutSpriteSize=float2(s,s);
    OutColor=float4(0.82,0.74,0.62,1.0);
    OutLife=4.0+1.2*frac(uid*0.127);
}
