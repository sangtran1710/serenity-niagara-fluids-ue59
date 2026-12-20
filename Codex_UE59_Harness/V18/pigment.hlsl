float3 raw18=max(SampledColor.rgb,0.);
float y18=dot(raw18,float3(.2126,.7152,.0722));
float gate18=smoothstep(.002,.006,y18);
float variation=1.+.42*Contrast*(DataIn.w-.5);
float gain=max(1.,.122/max(.000001,y18*variation));
// Bring the darkest forest colors toward a mineral green without lifting black.
float3 pig=raw18*gain*variation;
pig=lerp(pig,dot(pig,float3(.2126,.7152,.0722)).xxx,.16);
float seam=smoothstep(.01,.15,raw18.r-raw18.g);
pig*=lerp(float3(1.05,.96,1.),float3(1.40,.54,.65),seam);
float3 response=pig/(1.+.78*max(pig.r,max(pig.g,pig.b)));
OutColor=float4((Mode<.5)?float3(.22,.22,.22)*variation:response*gate18,Fade);
