/*
 * Showing the GPU's display area with OpenGL: the area as an RGBA8 texture,
 * drawn 4:3 into the window (letterboxed) or into an offscreen framebuffer.
 * The functions are loaded through SDL; GL 3.3 core, or GLES 3.0 where that is
 * what the context gives (the shaders' first line differs).
 *
 * The texture comes from the M1 reference renderer (port/gpu, TEMPORARY); the
 * M2 renderer will draw into this same context.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../gpu/gpu.h"
#include "present_gl.h"
#include "osd.h"

typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLubyte;
#ifdef _WIN32
#define GLCALL __stdcall
#else
#define GLCALL
#endif

#define GL_TRIANGLES 0x0004
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_NEAREST 0x2600
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_RGBA8 0x8058
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE0 0x84C0
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER 0x8D40

#define GL_FUNCTIONS(X)                                                                            \
    X(const GLubyte *, GetString, (GLenum name))                                                   \
    X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h))                                    \
    X(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a))                              \
    X(void, Clear, (GLbitfield mask))                                                              \
    X(void, GenTextures, (GLsizei n, GLuint * textures))                                           \
    X(void, BindTexture, (GLenum target, GLuint texture))                                          \
    X(void, ActiveTexture, (GLenum unit))                                                          \
    X(void, TexParameteri, (GLenum target, GLenum pname, GLint param))                             \
    X(void, PixelStorei, (GLenum pname, GLint param))                                              \
    X(void, TexImage2D, (GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, \
                            GLenum format, GLenum type, const void *data))                         \
    X(void, TexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,    \
                               GLenum format, GLenum type, const void *data))                      \
    X(GLuint, CreateShader, (GLenum type))                                                         \
    X(void, ShaderSource, (GLuint shader, GLsizei count, const GLchar *const *source, const GLint *length)) \
    X(void, CompileShader, (GLuint shader))                                                        \
    X(void, GetShaderiv, (GLuint shader, GLenum pname, GLint * params))                            \
    X(void, GetShaderInfoLog, (GLuint shader, GLsizei size, GLsizei * length, GLchar * log))       \
    X(GLuint, CreateProgram, (void))                                                               \
    X(void, AttachShader, (GLuint program, GLuint shader))                                         \
    X(void, LinkProgram, (GLuint program))                                                         \
    X(void, GetProgramiv, (GLuint program, GLenum pname, GLint * params))                          \
    X(void, UseProgram, (GLuint program))                                                          \
    X(GLint, GetUniformLocation, (GLuint program, const GLchar *name))                             \
    X(void, Uniform1i, (GLint location, GLint value))                                              \
    X(void, Uniform2f, (GLint location, GLfloat a, GLfloat b))                                     \
    X(void, GenVertexArrays, (GLsizei n, GLuint * arrays))                                         \
    X(void, BindVertexArray, (GLuint array))                                                       \
    X(void, DrawArrays, (GLenum mode, GLint first, GLsizei count))                                 \
    X(void, GenFramebuffers, (GLsizei n, GLuint * framebuffers))                                   \
    X(void, BindFramebuffer, (GLenum target, GLuint framebuffer))                                  \
    X(void, FramebufferTexture2D, (GLenum target, GLenum attachment, GLenum textarget, GLuint texture, \
                                      GLint level))                                                \
    X(GLenum, CheckFramebufferStatus, (GLenum target))

#define DECLARE(ret, name, args) static ret(GLCALL *gl##name) args;
GL_FUNCTIONS(DECLARE)
#undef DECLARE

static GLuint program, vao, texture, fbo, fbo_texture;
static GLint u_scale;
static int tex_w, tex_h;
static int fbo_w = 640, fbo_h = 480;
static unsigned char rgba[GPU_VRAM_W * GPU_VRAM_H * 4];

static const char *vertex_src =
    "out vec2 uv;\n"
    "uniform vec2 scale;\n"
    "void main() {\n"
    "    /* one triangle over the viewport: (0,0) (2,0) (0,2); texture row 0 is the top */\n"
    "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    uv = vec2(p.x, 1.0 - p.y);\n"
    "    gl_Position = vec4((p * 2.0 - 1.0) * scale, 0.0, 1.0);\n"
    "}\n";

static const char *fragment_src =
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "uniform sampler2D image;\n"
    "void main() { color = vec4(texture(image, uv).rgb, 1.0); }\n";

static GLuint compile(GLenum type, const char *header, const char *src) {
    const char *parts[2] = { header, src };
    GLuint s = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(s, 2, parts, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];

        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "[platform] GL shader: %s\n", log);
        return 0;
    }
    return s;
}

int present_gl_init(int es) {
    const char *header = es ? "#version 300 es\nprecision mediump float;\n" : "#version 330 core\n";
    GLuint vs, fs;
    GLint ok = 0;

#define LOAD(ret, name, args)                                                                      \
    gl##name = (ret(GLCALL *) args)SDL_GL_GetProcAddress("gl" #name);                              \
    if (gl##name == NULL) {                                                                        \
        fprintf(stderr, "[platform] GL: no gl" #name "\n");                                        \
        return -1;                                                                                 \
    }
    GL_FUNCTIONS(LOAD)
#undef LOAD

    vs = compile(GL_VERTEX_SHADER, header, vertex_src);
    fs = compile(GL_FRAGMENT_SHADER, header, fragment_src);
    if (vs == 0 || fs == 0) {
        return -1;
    }
    program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        fprintf(stderr, "[platform] GL: the program does not link\n");
        return -1;
    }
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "image"), 0);
    u_scale = glGetUniformLocation(program, "scale");
    glGenVertexArrays(1, &vao);
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    fprintf(stderr, "[platform] GL %s (%s)\n", (const char *)glGetString(GL_VERSION),
        (const char *)glGetString(GL_RENDERER));
    return 0;
}

int present_gl_offscreen(int w, int h) {
    fbo_w = w > 0 ? w : 640;
    fbo_h = h > 0 ? h : 480;
    glGenTextures(1, &fbo_texture);
    glBindTexture(GL_TEXTURE_2D, fbo_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fbo_w, fbo_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[platform] GL: the offscreen framebuffer is incomplete\n");
        return -1;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    return 0;
}

unsigned int present_gl_target(int *w, int *h) {
    if (fbo != 0) {
        *w = fbo_w;
        *h = fbo_h;
    }
    return fbo;
}

void present_gl_draw(int target_w, int target_h) {
    int w, h, vw, vh;

    if (fbo != 0) {
        target_w = fbo_w;
        target_h = fbo_h;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); /* (the native renderer binds its own targets) */
    glViewport(0, 0, target_w, target_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!gpu_display_rgba(rgba, &w, &h)) {
        return;
    }
    port_osd_draw(rgba, w, h); /* a save state's message (port/platform/osd.c) */
    glBindTexture(GL_TEXTURE_2D, texture);
    if (w != tex_w || h != tex_h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        tex_w = w;
        tex_h = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }
    /* the PS1's picture is 4:3 whatever its resolution */
    if (target_w * 3 > target_h * 4) {
        vh = target_h;
        vw = target_h * 4 / 3;
    } else {
        vw = target_w;
        vh = target_w * 3 / 4;
    }
    glViewport((target_w - vw) / 2, (target_h - vh) / 2, vw, vh);
    glUseProgram(program);
    glUniform2f(u_scale, 1.0f, 1.0f);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
