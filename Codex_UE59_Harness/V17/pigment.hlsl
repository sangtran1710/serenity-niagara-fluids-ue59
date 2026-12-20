float3 raw17=max(SampledColor.rgb,0.);
float y17=dot(raw17,float3(.2126,.7152,.0722));
float gate17=smoothstep(.002,.006,y17);
float variation=1.+.46*Contrast*(DataIn.w-.5);
float gain=max(1.,.122/max(.000001,y17*variation));
float3 pig=raw17*gain*variation;
float3 response=pig/(1.+.78*max(pig.r,max(pig.g,pig.b)));
OutColor=float4((Mode<.5)?float3(.22,.22,.22)*variation:response*gate17,Fade);
