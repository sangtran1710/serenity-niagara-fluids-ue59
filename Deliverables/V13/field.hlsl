float idf=(float)UID;
float u=frac(idf*0.7548776662);
float v=frac(idf*0.5698402910);
float w=frac(idf*0.4382892750);
float d=frac(idf*0.3183098862);
float x=(v-0.5)*330.0;
float y=(w-0.5)*250.0;
float z=3.0+12.0*sin(x*0.025+w*5.0)+8.0*cos(y*0.031+v*7.0)+(d-0.5)*26.0;
float hero=step(0.78,u);
if(hero<0.5)
{
    OutPosition=float3(x,y,z);
    float s=2.2+1.2*frac(idf*0.2718281828);
    OutSpriteSize=float2(s,s);
    OutColor=float4(0.52,0.60,0.68,1.0);
}
else
{
    float t=saturate((u-0.78)/0.22);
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
    float tip=saturate((t-0.80)/0.20);
    px+=55.0*tip;
    py+=28.0*tip;
    pz+=20.0*tip;
    OutPosition=float3(px,py,pz);
    float s=2.4+1.5*(1.0-t);
    OutSpriteSize=float2(s,s);
    OutColor=float4(0.86,0.64,0.40,1.0);
}
