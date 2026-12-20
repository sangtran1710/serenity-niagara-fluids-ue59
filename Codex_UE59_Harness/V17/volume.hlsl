// Units: horizontal half extents and vertical min(HX,HY).
// Each bed twist is an area-preserving rotation with a compact radial profile.
// Its exact inverse at the instant of entrainment supplies the plume's pigment label.
struct Flow17
{
    float2 twist(float2 p, float2 center, float radius, float strength)
    {
        float2 d=p-center;
        float w=saturate(1.-dot(d,d)/(radius*radius));
        float a=strength*w*w;
        return center+cos(a)*d+sin(a)*float2(-d.y,d.x);
    }
    float2 bedMap(float2 p,float t,bool inverse)
    {
        float2 a=float2(-.16,.14), b=float2(.36,-.40), c=float2(-.44,-.58);
        float sa=.76*sin(.32*t-.9), sb=.82*sin(.41*t+.8), sc=-.91*cos(.38*t);
        if(inverse)
        {
            p=twist(p,c,.415,-sc);
            p=twist(p,b,.59,-sb);
            return twist(p,a,.81,-sa);
        }
        p=twist(p,a,.81,sa);
        p=twist(p,b,.59,sb);
        return twist(p,c,.415,sc);
    }
    float heave(float2 p,float t)
    {
        return .016*sin(4.1*p.x+6.8*p.y+.54*t)+.009*sin(9.4*p.x-3.2*p.y-.36*t)
              +.004*cos(15.*p.y+10.*p.x+.87*t);
    }
    // Orthonormal frames of the emitting ridges in bed coordinates.
    float2 normalAxis(int region)
    {
        if(region==1) return float2(.96,-.28);
        if(region==2) return float2(-.28,-.96);
        if(region==3) return float2(-.96,-.28);
        return float2(.6,.8);
    }
    // Streamfunction parameters: moving axis, horizontal radius, vertical radius, angular rate.
    float4 ridge(int region,float s,float t)
    {
        float c,rx,rz,omega;
        if(region==1)
        {
            float h=s-.15*sin(.64*t+.1);
            float energy=exp(-2.6*h*h);
            float hook=h-.12-.13*sin(.81*t);
            float taper=exp(-abs(hook)*13.);
            c=-.038+.274*sin(4.36*s+.78*sin(.49*t))+.061*sin(8.3*s-.68*t);
            rx=(.084+.215*energy)*(1.+.16*sin(6.3*s-.63*t));
            rz=.045+energy*(.237+.029*sin(5.2*s-.83*t))+.128*taper;
            omega=.83+.21*sin(5.1*s+.88*t)+.15*cos(8.1*s-.63*t);
        }
        else if(region==2)
        {
            float h=s+.19+.1*cos(.6*t);
            float energy=exp(-5.*h*h);
            c=.506+.14*sin(5.2*s+.65*t)+.069*cos(8.2*s-.55*t);
            rx=.062+.134*energy;
            rz=.051+energy*(.19+.047*sin(7.3*h+t));
            omega=1.17+.29*sin(7.6*s+.83*t);
        }
        else if(region==3)
        {
            float h=s+.19-.08*sin(.73*t);
            float energy=exp(-7.5*h*h);
            c=-.607+.09*cos(5.1*s-.64*t)+.04*sin(11.*s+.8*t);
            rx=.057+.101*energy;
            rz=.036+.158*energy;
            omega=1.43+.35*cos(6.2*s+.79*t);
        }
        else
        {
            float h=s-.075*sin(.68*t);
            float energy=exp(-12.*h*h);
            c=.642+.091*sin(7.4*s-.8*t);
            rx=.044+.089*energy;
            rz=.035+.11*energy;
            omega=1.7+.32*cos(7.6*s-t);
        }
        // End the injection bands in the bed. A hard finite line segment
        // leaves a vertical cut plane at each end of a lifted curtain.
        float2 span=(region==1)?float2(-.84,.84):((region==2)?float2(-.64,.63):((region==3)?float2(-.55,.24):float2(-.39,.39)));
        float distanceToEnd=min(s-span.x,span.y-s);
        float envelope=smoothstep(.0,.21+.044*sin(1.07*t+region),distanceToEnd);
        rz=lerp(.012,rz,envelope);
        rx=lerp(.036,rx,envelope);
        return float4(c,rx,rz,omega);
    }
    // An extensional coordinate flow near the camera-facing part of the tube.
    // H'=1+3*k*h^2, so transverse area scales by 1/H'. The determinant is 1.
    // The positive cubic has a unique inverse, evaluated using hyperbolic sine.
    float3 jet(float3 p, int region, float t, bool inverse)
    {
        float z=max(p.z,0.);
        if(region==1)
        {
            float h=max(0.,z-.35);
            float k=4.3;
            if(inverse)
            {
                float arg=1.5*sqrt(3.*k)*h;
                h=2.*sinh(log(arg+sqrt(1.+arg*arg))/3.)/sqrt(3.*k);
            }
            float high=k*h*h*h;
            float stretch=rsqrt(1.+3.*k*h*h);
            float2 origin=float2(-.018,.14+.08*sin(.56*t));
            float bend=.65*sin(.74*t+.36);
            float2 shift=float2(-.096*sin(6.*(h+.35))+.29*sin(5.1*h+bend)-.29*sin(bend),.59*h);
            shift*=smoothstep(.0,.15,h);
            p.xy=origin+(inverse?((p.xy-origin-shift)/stretch):((p.xy-origin)*stretch+shift));
            p.z+=inverse?-high:high;
        }
        else
        {
            float w=smoothstep(.025,.43,z);
            float2 shift=float2(.091*w,.125*w*sin(7.1*z+.71*t+float(region)));
            p.xy+=inverse?-shift:shift;
        }
        return p;
    }
    // Axial roll in a cross-section of a curved vortex tube. Coordinates are
    // (normal offset, distance along the ridge, height relative to the moving bed).
    // The angular speed depends on elliptical radius, so the core field is solenoidal.
    float3 field(float3 p,int region,float t,float hero,float turn)
    {
        float4 a=ridge(region,p.y,t);
        float rz=a.z*(region==1?hero:1.);
        float2 r=float2((p.x-a.x)/a.y,p.z/rz-.43);
        float rate=turn*a.w*(1.25-.26*dot(r,r));
        float2 v=float2(a.y*r.y,-rz*r.x)*max(.27,rate);
        // Localized camera-facing strain from a streamfunction -k*(n-n0)*z*mask.
        // The derivative terms of the cone are retained in both velocity components.
        if(region==1)
        {
            float2 u=float2(a.y*r.y,-rz*r.x);
            float inv=rsqrt(dot(u,u)+.0018);
            float cosa=u.y*inv;
            float f=saturate((cosa-.52)/.40);
            float gate=f*f*(3.-2.*f);
            float2 gradC=float2(-rz/a.y*inv*(1.-cosa*cosa),-a.y/rz*u.x*cosa*inv*inv);
            float2 gradGate=15.*f*(1.-f)*gradC;
            float core=p.y-.16-.12*sin(t*.78);
            float strain=.218*exp(-18.*core*core);
            float off=p.x-a.x+.91*a.y;
            v+=strain*float2(-off*(gate+p.z*gradGate.y),p.z*(gate+off*gradGate.x));
        }
        // Analytic curl of three Fourier vector potentials. For each octave k.b=0.
        float3 vel=float3(v.x,0.,v.y);
        vel+=float3(.018,.024,.006)*sin(dot(p,float3(4.,-4.,4.))+.57*t);
        vel+=float3(-.009,.003,.009)*cos(dot(p,float3(11.,-6.,13.))-.77*t);
        vel+=float3(.003,.0015,-.003)*sin(dot(p,float3(23.,14.,30.))+1.17*t);
        return vel;
    }
};
Flow17 F17;
