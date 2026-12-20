// Canonical coordinates are normalized to the bed half extents. Height is
// measured along the camera axis in units of the shorter half extent.
struct Currents
{
    float2 twist(float2 p, float2 c, float radius, float strength)
    {
        float2 d=p-c;
        float u=saturate(1.-dot(d,d)/(radius*radius));
        float a=strength*u*u;
        return c+cos(a)*d+sin(a)*float2(-d.y,d.x);
    }
    // Every layer moves through these recirculating cells, also used in reverse
    // to recover the root material coordinates. At each height det(Jxy)=1.
    float2 flowMap(float2 p,float z,float t,bool inverse)
    {
        float2 a=float2(-.09,.02), b=float2(.40,-.38), c=float2(-.415,-.49);
        float2 d=float2(-.44,.47), e=float2(.48,.43);
        float high=smoothstep(.0,.54,z);
        float mid=smoothstep(.0,.285,z);
        float sa=.73*sin(.43*t-.68)+high*(1.33+.42*cos(.89*t));
        float sb=.69*sin(.51*t+.35)-mid*(1.45+.55*sin(.57*t));
        float sc=-.79*cos(.42*t)+mid*(1.69+.57*cos(.68*t));
        float sd=.83*sin(.51*t+1.8)-mid*(2.26+.68*sin(.63*t));
        float se=-.68*sin(.37*t+.86)+mid*(1.72+.58*cos(.53*t));
        if(inverse)
        {
            p=twist(p,e,.5,-se);
            p=twist(p,d,.5,-sd);
            p=twist(p,c,.49,-sc);
            p=twist(p,b,.59,-sb);
            return twist(p,a,.87,-sa);
        }
        p=twist(p,a,.87,sa);
        p=twist(p,b,.59,sb);
        p=twist(p,c,.49,sc);
        p=twist(p,d,.5,sd);
        return twist(p,e,.5,se);
    }
    // Slow the outermost horizontal motion as streamlines approach the tray.
    // An invertible compression, with continuous derivative at the inner radius,
    // keeps the next RK step in the same coordinates and avoids a hard clip.
    float2 bank(float2 p,float z,bool inverse)
    {
        float limit=.946-.12*smoothstep(.0,.60,z);
        float start=limit-.202;
        float2 u=max(abs(p)-start,0.)/.202;
        float2 v=inverse?u*rsqrt(max(.000001,1.-u*u)):u*rsqrt(1.+u*u);
        return sign(p)*(min(abs(p),start)+.202*v);
    }
    float heave(float2 p,float t)
    {
        float ripple=.017*sin(4.1*p.x+6.8*p.y+.54*t)+.011*sin(9.4*p.x-3.2*p.y-.36*t);
        return ripple+.005*cos(16.*p.y+8.*p.x+.87*t)+.003*sin(17.*p.x+8.*ripple-.6*t);
    }
    float2 normalAxis(int r)
    {
        if(r==1) return float2(.96,-.28);
        if(r==2) return float2(-.28,-.96);
        if(r==3) return float2(-.96,-.28);
        if(r==4) return float2(.6,.8);
        if(r==5) return float2(-.8,.6);
        return float2(-.6,-.8);
    }
    float2 span(int r)
    {
        if(r==1) return float2(-.87,.85);
        if(r==2) return float2(-.63,.66);
        if(r==3) return float2(-.57,.42);
        if(r==4) return float2(-.49,.44);
        if(r==5) return float2(-.42,.46);
        return float2(-.35,.27);
    }
    // Fold axis, half width, lift radius and rate along the six sources.
    float4 ridge(int r,float s,float t)
    {
        float c,rx,rz,w;
        if(r==1)
        {
            float h=s-.085*sin(.7*t);
            float f=exp(-3.*h*h);
            float hook=s-.075-.105*sin(.68*t);
            c=-.028+.271*sin(4.62*s+.78*sin(.56*t))+.069*sin(9.1*s-.63*t);
            rx=.069+.086*f+.018*sin(7.65*s-.63*t);
            rz=.049+f*(.239+.035*sin(5.2*s-.76*t))+.135*exp(-abs(hook)*10.);
            w=.78+.17*sin(5.1*s+.88*t)+.108*cos(9.1*s-.6*t);
        }
        else if(r==2)
        {
            float h=s-.14+.15*cos(.69*t);
            float f=exp(-5.*h*h);
            c=.50+.119*sin(5.2*s+.65*t)+.052*cos(9.2*s-.55*t);
            rx=.055+.06*f;
            rz=.061+f*(.176+.05*sin(9.3*h+t));
            w=1.12+.23*sin(7.6*s+.83*t);
        }
        else if(r==3)
        {
            float h=s+.15-.13*sin(.69*t);
            float f=exp(-6.9*h*h);
            c=-.635+.109*cos(5.1*s-.64*t)+.05*sin(11.*s+.8*t);
            rx=.048+.049*f;
            rz=.045+.169*f;
            w=1.21+.34*cos(6.2*s+.79*t);
        }
        else if(r==4)
        {
            float h=s-.124*sin(.78*t);
            c=.61+.123*sin(6.4*s-.75*t);
            rx=.088+.023*cos(5.*s+t);
            rz=.061+.122*exp(-13.*h*h);
            w=1.43+.29*cos(7.6*s-t);
        }
        else
        {
            float phase=r==5?.78:-1.21;
            c=(r==5?.53:.656)+.108*sin(9.4*s+.73*t+phase);
            rx=.071+.016*sin(6.*s-.51*t);
            rz=.045+.127*exp(-19.*pow(abs(s+.087*sin(.57*t+phase)),2.));
            w=1.34+.36*sin(10.*s+.81*t+phase);
        }
        float2 bounds=span(r);
        float edge=smoothstep(.0,.19+.034*sin(t+r),min(s-bounds.x,bounds.y-s));
        return float4(c,lerp(.032,rx,edge),lerp(.013,rz,edge),w);
    }
    // The horizontal shear bends the lip back over its own rise. Its
    // dependence on height AND position along the fold breaks the tube profile.
    float3 lip(float3 p,int r,float t,bool inverse)
    {
        float h=max(p.z,0.);
        float s=p.y;
        float level=(r==1?.46:(r==2?.30:.23));
        float a=smoothstep(0.,level,h);
        float phase=(r==1?1.33:float(r)*1.53)+s*5.73+.61*t;
        float signR=(r==1 || r==4 || r==5)?1.:-1.;
        float shear=signR*a*(.91+.34*sin(phase))*(r==1?.19:.124)
                   -signR*(r==1?.117:.059)*sin(4.85*a)
                   +.042*a*sin(13.5*s-.8*t-4.2*a);
        p.x+=inverse?-shear:shear;
        return p;
    }
    // Axial stretch with an analytic inverse. H'=1+3*k*h^2. A narrower
    // transverse profile is balanced by the increase in axial length.
    float3 jet(float3 p,int r,float t,bool inverse)
    {
        if(r!=1) return p;
        float h=max(0.,p.z-.305);
        float k=5.1;
        if(inverse)
        {
            float a=1.5*sqrt(3.*k)*h;
            h=2.*sinh(log(a+sqrt(1.+a*a))/3.)/sqrt(3.*k);
        }
        float high=k*h*h*h;
        float stretch=rsqrt(1.+3.*k*h*h);
        float2 core=float2(.09,.09+.13*sin(.68*t));
        float2 shift=float2(.21*sin(7.*h-.65*t),-.34+.105*sin(.73*t))*smoothstep(.0,.355,h);
        p.xy=core+(inverse?((p.xy-core-shift)/stretch):((p.xy-core)*stretch+shift));
        p.z+=inverse?-high:high;
        return p;
    }
    float3 field(float3 p,int region,float t,float hero,float turn)
    {
        float4 a=ridge(region,p.y,t);
        float rz=a.z*(region==1?hero:1.);
        float2 r=float2((p.x-a.x)/a.y,p.z/rz-.43);
        // Advect more slowly on the steepest part of the return lip. The
        // peripheral current would otherwise skip several grain widths per frame.
        float mobility=(region==1)?.74:.535;
        float rate=mobility*turn*a.w*(1.04-.04*dot(r,r));
        float2 v=float2(a.y*r.y,-rz*r.x)*max(.25,rate);
        // Streamfunction -k*(n-n0)*z*mask, differentiated before integration.
        if(region==1)
        {
            float2 u=float2(a.y*r.y,-rz*r.x);
            float inv=rsqrt(dot(u,u)+.002);
            float cosa=u.y*inv;
            float f=saturate((cosa-.52)/.40);
            float gate=f*f*(3.-2.*f);
            float2 gradC=float2(-rz/a.y*inv*(1.-cosa*cosa),-a.y/rz*u.x*cosa*inv*inv);
            float2 gradGate=15.*f*(1.-f)*gradC;
            float core=p.y-.09-.105*sin(t*.76);
            float strain=.102*exp(-24.*core*core);
            float off=p.x-a.x+.91*a.y;
            v+=strain*float2(-off*(gate+p.z*gradGate.y),p.z*(gate+off*gradGate.x));
        }
        // Three transverse curl modes with k dot amplitude = 0.
        float3 vel=float3(v.x,0.,v.y);
        vel+=float3(.009,.013,.004)*sin(dot(p,float3(4.,-4.,4.))+.57*t);
        vel+=float3(-.004,.002,.004)*cos(dot(p,float3(11.,-4.,13.))-.77*t);
        vel+=float3(.003,.0015,-.003)*sin(dot(p,float3(23.,14.,30.))+1.17*t);
        return vel;
    }
};
Currents F18;
