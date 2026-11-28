/* The OpenGL functions the renderer uses, loaded through SDL, and the shader
 * and texture helpers built on them (gl_functions.c). */
#ifndef SDL_PORT_GL_FUNCTIONS_H
#define SDL_PORT_GL_FUNCTIONS_H

#include <SDL.h>
#if defined(_WIN32) && !defined(APIENTRY)
#define APIENTRY __stdcall
#endif
#include <SDL_opengl.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Each function by its name after "gl", its result and its parameters. */
#define SDL_PORT_GL_FUNCTIONS(F) \
    F(ActiveTexture, void, (GLenum texture)) \
    F(AttachShader, void, (GLuint program, GLuint shader)) \
    F(BindAttribLocation, void, (GLuint program, GLuint index, \
                                 const GLchar *name)) \
    F(BindBuffer, void, (GLenum target, GLuint buffer)) \
    F(BindTexture, void, (GLenum target, GLuint texture)) \
    F(BindVertexArray, void, (GLuint array)) \
    F(BlendFunc, void, (GLenum source, GLenum destination)) \
    F(BufferData, void, (GLenum target, GLsizeiptr size, const void *data, \
                         GLenum usage)) \
    F(Clear, void, (GLbitfield mask)) \
    F(ClearColor, void, (GLfloat red, GLfloat green, GLfloat blue, \
                         GLfloat alpha)) \
    F(CompileShader, void, (GLuint shader)) \
    F(CreateProgram, GLuint, (void)) \
    F(CreateShader, GLuint, (GLenum type)) \
    F(DeleteBuffers, void, (GLsizei count, const GLuint *buffers)) \
    F(DeleteProgram, void, (GLuint program)) \
    F(DeleteShader, void, (GLuint shader)) \
    F(DeleteTextures, void, (GLsizei count, const GLuint *textures)) \
    F(DeleteVertexArrays, void, (GLsizei count, const GLuint *arrays)) \
    F(Disable, void, (GLenum capability)) \
    F(DrawArrays, void, (GLenum mode, GLint first, GLsizei count)) \
    F(Enable, void, (GLenum capability)) \
    F(EnableVertexAttribArray, void, (GLuint index)) \
    F(GenBuffers, void, (GLsizei count, GLuint *buffers)) \
    F(GenTextures, void, (GLsizei count, GLuint *textures)) \
    F(GenVertexArrays, void, (GLsizei count, GLuint *arrays)) \
    F(GetIntegerv, void, (GLenum name, GLint *value)) \
    F(GetProgramInfoLog, void, (GLuint program, GLsizei bufferSize, \
                                GLsizei *length, GLchar *log)) \
    F(GetProgramiv, void, (GLuint program, GLenum name, GLint *value)) \
    F(GetShaderInfoLog, void, (GLuint shader, GLsizei bufferSize, \
                               GLsizei *length, GLchar *log)) \
    F(GetShaderiv, void, (GLuint shader, GLenum name, GLint *value)) \
    F(GetUniformLocation, GLint, (GLuint program, const GLchar *name)) \
    F(LinkProgram, void, (GLuint program)) \
    F(PixelStorei, void, (GLenum name, GLint value)) \
    F(ReadPixels, void, (GLint x, GLint y, GLsizei width, GLsizei height, \
                         GLenum format, GLenum type, void *pixels)) \
    F(ShaderSource, void, (GLuint shader, GLsizei count, \
                           const GLchar *const *source, const GLint *length)) \
    F(TexImage2D, void, (GLenum target, GLint level, GLint internalFormat, \
                         GLsizei width, GLsizei height, GLint border, \
                         GLenum format, GLenum type, const void *pixels)) \
    F(TexImage3D, void, (GLenum target, GLint level, GLint internalFormat, \
                         GLsizei width, GLsizei height, GLsizei depth, \
                         GLint border, GLenum format, GLenum type, \
                         const void *pixels)) \
    F(TexParameteri, void, (GLenum target, GLenum name, GLint value)) \
    F(TexSubImage3D, void, (GLenum target, GLint level, GLint xOffset, \
                            GLint yOffset, GLint zOffset, GLsizei width, \
                            GLsizei height, GLsizei depth, GLenum format, \
                            GLenum type, const void *pixels)) \
    F(Uniform1i, void, (GLint location, GLint value)) \
    F(UseProgram, void, (GLuint program)) \
    F(VertexAttribPointer, void, (GLuint index, GLint size, GLenum type, \
                                  GLboolean normalized, GLsizei stride, \
                                  const void *pointer)) \
    F(Viewport, void, (GLint x, GLint y, GLsizei width, GLsizei height))

typedef struct GlFunctions {
#define SDL_PORT_GL_MEMBER(name, result, parameters) \
    result (APIENTRY *name) parameters;
    SDL_PORT_GL_FUNCTIONS(SDL_PORT_GL_MEMBER)
#undef SDL_PORT_GL_MEMBER
} GlFunctions;

extern GlFunctions g_gl;

/* Loads every function of the list into g_gl, or none: 0 when one is
   missing. */
int SdlLoadGlFunctions(void);
/* Forgets the functions, as when the context goes. */
void SdlForgetGlFunctions(void);
/* Compiles and links a program, binding the vertex attributes in the order of
 * attributeNames; 0 on failure, with the log on stderr. */
GLuint SdlLinkGlProgram(const GLchar *vertexSource,
                        const GLchar *fragmentSource,
                        const char *const *attributeNames, int attributeCount);
/* Binds a texture and sets it to nearest sampling, clamped at its edges. */
void SdlConfigureGlTexture(GLenum target, GLuint texture);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_GL_FUNCTIONS_H */
