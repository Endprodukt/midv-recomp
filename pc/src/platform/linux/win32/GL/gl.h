// OpenGL 1.1 as Windows' header has it: what the system's header declares beyond that (1.2, 1.3) is out of the way of the
// functions the programs fetch for themselves.
#pragma once
#define GL_GLEXT_LEGACY 1
#define glActiveTexture midv_sys_glActiveTexture
#define glCompressedTexSubImage3D midv_sys_glCompressedTexSubImage3D
#define glCompressedTexImage2D midv_sys_glCompressedTexImage2D
#define glCompressedTexSubImage2D midv_sys_glCompressedTexSubImage2D
#define glTexSubImage3D midv_sys_glTexSubImage3D
#define glTexImage3D midv_sys_glTexImage3D
#define glCopyTexSubImage3D midv_sys_glCopyTexSubImage3D
#define glDrawRangeElements midv_sys_glDrawRangeElements
#define glBlendColor midv_sys_glBlendColor
#define glBlendEquation midv_sys_glBlendEquation
#include_next <GL/gl.h>
#undef glActiveTexture
#undef glCompressedTexSubImage3D
#undef glCompressedTexImage2D
#undef glCompressedTexSubImage2D
#undef glTexSubImage3D
#undef glTexImage3D
#undef glCopyTexSubImage3D
#undef glDrawRangeElements
#undef glBlendColor
#undef glBlendEquation
