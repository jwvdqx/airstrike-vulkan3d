#version 150 compatibility
out vec2 uv;
out vec4 tint;
void main(){gl_Position=gl_ModelViewProjectionMatrix*gl_Vertex;uv=(gl_TextureMatrix[0]*gl_MultiTexCoord0).xy;tint=gl_Color;}
