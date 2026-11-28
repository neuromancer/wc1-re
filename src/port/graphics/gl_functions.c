/* The OpenGL function table and the shader and texture helpers. */
#include "graphics/gl_functions.h"

#include <stdio.h>
#include <string.h>

GlFunctions g_gl;

static void *LoadGlFunction(const char *name, int *functionsAvailable)
{
    void *function;

    if (!*functionsAvailable)
        return 0;
    function = SDL_GL_GetProcAddress(name);
    if (function == 0) {
        fprintf(stderr, "OpenGL function %s is unavailable.\n", name);
        *functionsAvailable = 0;
    }
    return function;
}

int SdlLoadGlFunctions(void)
{
    int functionsAvailable;

    functionsAvailable = 1;
#define SDL_PORT_GL_LOAD(name, result, parameters) \
    g_gl.name = (result (APIENTRY *) parameters)LoadGlFunction( \
        "gl" #name, &functionsAvailable);
    SDL_PORT_GL_FUNCTIONS(SDL_PORT_GL_LOAD)
#undef SDL_PORT_GL_LOAD
    if (!functionsAvailable)
        SdlForgetGlFunctions();
    return functionsAvailable;
}

void SdlForgetGlFunctions(void)
{
    memset(&g_gl, 0, sizeof(g_gl));
}

static void TerminateGlInfoLog(GLchar *log, size_t logSize, GLsizei length)
{
    size_t end;

    if (length <= 0)
        end = 0;
    else if ((size_t)length < logSize)
        end = length;
    else
        end = logSize - 1;
    log[end] = 0;
}

static GLuint CompileGlShader(GLenum type, const GLchar *source)
{
    GLchar log[1024];
    GLsizei length;
    GLint status;
    GLuint shader;

    shader = g_gl.CreateShader(type);
    if (shader == 0)
        return 0;
    g_gl.ShaderSource(shader, 1, &source, 0);
    g_gl.CompileShader(shader);
    g_gl.GetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        length = 0;
        g_gl.GetShaderInfoLog(shader, sizeof(log) - 1, &length, log);
        TerminateGlInfoLog(log, sizeof(log), length);
        fprintf(stderr, "OpenGL shader compilation failed: %s\n", log);
        g_gl.DeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint SdlLinkGlProgram(const GLchar *vertexSource,
                        const GLchar *fragmentSource,
                        const char *const *attributeNames, int attributeCount)
{
    GLchar log[1024];
    GLsizei length;
    GLint status;
    GLuint vertexShader;
    GLuint fragmentShader;
    GLuint program;
    int attribute;

    vertexShader = CompileGlShader(GL_VERTEX_SHADER, vertexSource);
    if (vertexShader == 0)
        return 0;
    fragmentShader = CompileGlShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (fragmentShader == 0) {
        g_gl.DeleteShader(vertexShader);
        return 0;
    }
    program = g_gl.CreateProgram();
    if (program != 0) {
        g_gl.AttachShader(program, vertexShader);
        g_gl.AttachShader(program, fragmentShader);
        for (attribute = 0; attribute < attributeCount; attribute++)
            g_gl.BindAttribLocation(program, attribute,
                                    attributeNames[attribute]);
        g_gl.LinkProgram(program);
        g_gl.GetProgramiv(program, GL_LINK_STATUS, &status);
        if (status == GL_FALSE) {
            length = 0;
            g_gl.GetProgramInfoLog(program, sizeof(log) - 1, &length, log);
            TerminateGlInfoLog(log, sizeof(log), length);
            fprintf(stderr, "OpenGL shader link failed: %s\n", log);
            g_gl.DeleteProgram(program);
            program = 0;
        }
    }
    g_gl.DeleteShader(fragmentShader);
    g_gl.DeleteShader(vertexShader);
    return program;
}

void SdlConfigureGlTexture(GLenum target, GLuint texture)
{
    g_gl.BindTexture(target, texture);
    g_gl.TexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    g_gl.TexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    g_gl.TexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g_gl.TexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
