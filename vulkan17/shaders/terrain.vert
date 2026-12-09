#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec4 material;
layout(location=0) out vec3 worldNormal;
layout(location=1) out float eyeDepth;
layout(location=2) out vec2 materialUV;
layout(location=3) flat out vec4 materialFlags;
layout(push_constant) uniform Draw {mat4 mvp; vec4 eyeZ; vec4 sun; vec4 sunColor; vec4 fogColorStart;} pc;
void main(){gl_Position=pc.mvp*vec4(position,1);worldNormal=normal;materialUV=uv;materialFlags=material;eyeDepth=abs(dot(pc.eyeZ,vec4(position,1)));}
