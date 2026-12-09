#version 150 compatibility
// Separable bloom: extract, horizontal blur, vertical blur.
in vec2 uv;
uniform sampler2D sceneColor;
uniform vec4 bloomParams;
vec3 decodeSRGB(vec3 c){c=max(c,vec3(0));return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));}
vec3 source(vec2 st){vec3 c=texture(sceneColor,st).rgb;return bloomParams.w>.5&&bloomParams.z<.5?decodeSRGB(c):max(c,vec3(0));}
void main(){
    vec3 c=source(uv);
    if(bloomParams.z<.5){
        float peak=max(c.r,max(c.g,c.b)),threshold=max(0.,bloomParams.x),knee=max(.0001,bloomParams.y);
        float soft=clamp(peak-threshold+knee,0.,2.*knee);soft=soft*soft/(4.*knee);
        c*=max(soft,peak-threshold)/max(peak,.0001);
    }else{
        vec2 texel=1./vec2(textureSize(sceneColor,0));vec2 d=bloomParams.z<1.5?vec2(texel.x,0):vec2(0,texel.y);
        c=c*.227027027+(.316216216)*(source(uv+d*1.384615)+source(uv-d*1.384615))
          +(.070270270)*(source(uv+d*3.230769)+source(uv-d*3.230769));
    }
    gl_FragColor=vec4(c,1.);
}
