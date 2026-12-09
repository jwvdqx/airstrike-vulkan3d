#ifndef V17_CAPTURE_FORMAT_H
#define V17_CAPTURE_FORMAT_H
/* Little-endian, fixed-width, no process pointers. */
typedef struct {
    char magic[8]; unsigned version,headerBytes,width,height,vertexCount,indexCount,modelCount,flags;
    float view[16],projection[16],sunDir[4],sunColor[4],fogColor[4],fogParams[4];
} V17Header;
typedef struct {
    unsigned queue,flags,blend,modelId,textureId;
    float transform[16]; char model[128],texture[128];
} V17Model;
typedef char v17_header_size[(sizeof(V17Header)==232)?1:-1];
typedef char v17_model_size[(sizeof(V17Model)==340)?1:-1];
#endif
