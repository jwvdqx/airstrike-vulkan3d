#version 150 compatibility
in vec2 uv;
uniform sampler2D sceneColor,bloomTex;
uniform vec4 displayParams;
uniform vec4 gradeParams;
vec3 decodeSRGB(vec3 c){c=max(c,vec3(0));return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));}
vec3 encodeSRGB(vec3 c){c=max(c,vec3(0));return mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c));}
vec3 filmic(vec3 c){return clamp((c*(2.51*c+.03))/(c*(2.43*c+.59)+.14),0.,1.);}
void main(){
    vec4 src=texture(sceneColor,uv);vec3 c=displayParams.w>.5?decodeSRGB(src.rgb):max(src.rgb,vec3(0));
    if(gradeParams.w>.5){
        c=(c+max(texture(bloomTex,uv).rgb,vec3(0))*clamp(displayParams.y,0.,2.))*exp2(clamp(displayParams.x,-8.,8.));
        float l=dot(c,vec3(.2126,.7152,.0722));c=max(mix(vec3(l),c,clamp(gradeParams.x,0.,2.)),vec3(0));
        c=max((c-.18)*clamp(gradeParams.y,.25,2.)+.18,vec3(0));
        c=mix(c,filmic(c),clamp(displayParams.z,0.,1.));
    }
    gl_FragColor=vec4(clamp(gradeParams.z>.5?encodeSRGB(c):c,0.,1.),src.a);
}
