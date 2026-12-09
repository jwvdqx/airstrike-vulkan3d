#version 450
layout(location=0) in vec3 worldNormal;
layout(location=1) in float eyeDepth;
layout(location=2) in vec2 materialUV;
layout(location=3) flat in vec4 materialFlags;
layout(set=0,binding=0) uniform sampler2DArray materials;
layout(location=0) out vec4 outColor;
layout(push_constant) uniform Draw {mat4 mvp; vec4 eyeZ; vec4 sun; vec4 sunColor; vec4 fogColorStart;} pc;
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
    outColor=vec4(mix(pc.fogColorStart.rgb,clamp(c,0.,1.),fog),alpha);
}
