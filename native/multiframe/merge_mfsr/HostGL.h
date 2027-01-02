#pragma once
// Linux test runner with Mesa runtime libraries and no development headers.
#include <cstddef>
#include <cstdint>
using GLsync=struct __GLsync*;
extern "C" {
unsigned glCreateShader(unsigned);
void glGetProgramInfoLog(unsigned,int,int*,char*);
void glShaderSource(unsigned,int,const char* const*,const int*);
void glCompileShader(unsigned);
void glGetShaderiv(unsigned,unsigned,int*);
void glGetShaderInfoLog(unsigned,int,int*,char*);
void glDeleteShader(unsigned);
unsigned glCreateProgram();
void glAttachShader(unsigned,unsigned);
void glLinkProgram(unsigned);
void glGetProgramiv(unsigned,unsigned,int*);
void glUseProgram(unsigned);
void glDeleteProgram(unsigned);
void glGenBuffers(int,unsigned*);
void glDeleteBuffers(int,const unsigned*);
void glBindBuffer(unsigned,unsigned);
void glBindBufferBase(unsigned,unsigned,unsigned);
void glBufferData(unsigned,ptrdiff_t,const void*,unsigned);
void glBufferSubData(unsigned,ptrdiff_t,ptrdiff_t,const void*);
void glUniform4i(int,int,int,int,int);
void glUniform1i(int,int);
void glDispatchCompute(unsigned,unsigned,unsigned);
void glMemoryBarrier(unsigned);
void* glMapBufferRange(unsigned,ptrdiff_t,ptrdiff_t,unsigned);
unsigned char glUnmapBuffer(unsigned);
GLsync glFenceSync(unsigned,unsigned);
unsigned glClientWaitSync(GLsync,unsigned,uint64_t);
void glDeleteSync(GLsync);
void glFlush();
void glFinish();
void glGetIntegerv(unsigned,int*);
unsigned glGetError();
const unsigned char* glGetString(unsigned);
}
