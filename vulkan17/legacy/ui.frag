#version 150 compatibility
in vec2 uv;
in vec4 tint;
uniform sampler2D baseTex;
uniform vec4 uiParams;
void main(){
    vec4 art=texture(baseTex,uv);float a=art.a;
    if(uiParams.x>.5){float d=art.r;float width=max(fwidth(d),.0001);a=smoothstep(uiParams.y-width,uiParams.y+width,d);art.rgb=vec3(1.);}
    vec3 rgb=art.rgb*tint.rgb;float opacity=clamp(a*tint.a,0.,1.);
    rgb*=uiParams.z>.5&&uiParams.x<.5?tint.a:opacity;
    gl_FragColor=vec4(rgb,opacity);
}
