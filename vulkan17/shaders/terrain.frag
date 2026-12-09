#version 450
layout(location=0) in vec3 worldNormal;
layout(location=1) in float eyeDepth;
layout(location=2) in vec2 materialUV;
layout(location=3) flat in vec4 materialFlags;
layout(set=0,binding=0) uniform sampler2DArray materials;
layout(location=0) out vec4 outColor;
layout(push_constant) uniform Draw {mat4 mvp; vec4 eyeZ; vec4 sun; vec4 sunColor; vec4 fogColorStart;} pc;
// Captured textures and fog colors are display encoded; light in linear RGB.
vec3 toLinear(vec3 c){c=clamp(c,0.,1.);return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));}
vec3 toSRGB(vec3 c){c=max(c,vec3(0.));return mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c));}
void main(){
    vec3 n=normalize(worldNormal+vec3(0,0,.00001));
    vec3 base=mix(vec3(.23,.35,.18),vec3(.47,.38,.25),smoothstep(.12,.75,1.-n.z));
    float alpha=1.;
    vec2 dx=dFdx(materialUV),dy=dFdy(materialUV);
    if(materialFlags.x>=0.){
        vec2 halfTexel=.5/vec2(textureSize(materials,0).xy);
        vec2 q=mix(clamp(materialUV,halfTexel,1.-halfTexel),materialUV,materialFlags.zw);
        vec4 art=textureGrad(materials,vec3(q,materialFlags.x),dx,dy);
        if(materialFlags.y==1.&&art.a<.5)discard;
        if(materialFlags.y>=2.)alpha=art.a;
        base=art.rgb;
    }
    float diffuse=max(dot(n,normalize(pc.sun.xyz+vec3(0,0,.00001))),0.);
    vec3 c=base*(.38+diffuse*clamp(pc.sunColor.rgb,0.,1.3));
    float fog=pc.sun.w>pc.fogColorStart.w?clamp((pc.sun.w-eyeDepth)/(pc.sun.w-pc.fogColorStart.w),0.,1.):1.;
    if(materialFlags.y==3.){outColor=vec4(clamp(base*alpha*fog,0.,1.),0.);return;}
    if(pc.sunColor.w>.5){
        // Modest directional sky/ground fill, not simulated global illumination.
        // No fake glow, broad screen wash or invented occlusion.
        float sky=clamp(n.z*.5+.5,0.,1.);
        vec3 fill=mix(vec3(.065,.058,.050),vec3(.19,.21,.24),sky);
        vec3 direct=diffuse*clamp(pc.sunColor.rgb,0.,1.3)*.85;
        vec3 lit=toLinear(base)*(fill+direct);
        vec3 aerial=mix(toLinear(pc.fogColorStart.rgb),lit,fog);
        outColor=vec4(clamp(toSRGB(aerial),0.,1.),alpha);
    }else{
        outColor=vec4(mix(pc.fogColorStart.rgb,clamp(c,0.,1.),fog),alpha);
    }
}
