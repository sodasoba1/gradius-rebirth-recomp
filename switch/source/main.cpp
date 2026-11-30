#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

#include <cstdio>
#include "guest_memory.h"

static void report(const char* label, const char* value) {
    printf("%s: %s\n", label, value ? value : "(null)");
}

static bool check_shader() {
    static const char* vs =
        "#version 330 core\n"
        "void main(){ gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }";
    static const char* fs =
        "#version 330 core\n"
        "out vec4 colour; void main(){ colour = vec4(1.0); }";
    auto compile = [](GLenum type, const char* source) -> GLuint {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = GL_FALSE;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024] = {};
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            printf("Shader compile error: %s\n", log);
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    };

    GLuint vert = compile(GL_VERTEX_SHADER, vs);
    GLuint frag = compile(GL_FRAGMENT_SHADER, fs);
    if (!vert || !frag) return false;

    GLuint program = glCreateProgram();
    glAttachShader(program, vert);
    glAttachShader(program, frag);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024] = {};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        printf("Program link error: %s\n", log);
    }
    glDeleteProgram(program);
    glDeleteShader(vert);
    glDeleteShader(frag);
    return linked == GL_TRUE;
}

static bool check_fbo_and_sync() {
    GLuint texture = 0, fbo = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    const GLenum wait = fence ? glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull) : GL_WAIT_FAILED;
    if (fence) glDeleteSync(fence);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &texture);
    return complete && wait != GL_WAIT_FAILED && wait != GL_TIMEOUT_EXPIRED;
}

static bool run_gl_probe() {
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    EGLint major = 0, minor = 0;

    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
        printf("FAIL: eglInitialize (0x%04x)\n", eglGetError());
        return false;
    }
    printf("EGL: %d.%d\n", major, minor);

    if (!eglBindAPI(EGL_OPENGL_API)) {
        printf("FAIL: eglBindAPI OpenGL (0x%04x)\n", eglGetError());
        eglTerminate(display);
        return false;
    }

    const EGLint config_attrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint config_count = 0;
    if (!eglChooseConfig(display, config_attrs, &config, 1, &config_count) || !config_count) {
        printf("FAIL: eglChooseConfig (0x%04x)\n", eglGetError());
        eglTerminate(display);
        return false;
    }

    const EGLint surface_attrs[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
    surface = eglCreatePbufferSurface(display, config, surface_attrs);
    if (surface == EGL_NO_SURFACE) {
        printf("FAIL: eglCreatePbufferSurface (0x%04x)\n", eglGetError());
        eglTerminate(display);
        return false;
    }

    const EGLint context_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION_KHR, 3,
        EGL_CONTEXT_MINOR_VERSION_KHR, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
        EGL_NONE
    };
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)) {
        printf("FAIL: OpenGL 3.3 context (0x%04x)\n", eglGetError());
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        eglDestroySurface(display, surface);
        eglTerminate(display);
        return false;
    }

    report("GL vendor", reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
    report("GL renderer", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    report("GL version", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    report("GLSL", reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION)));

    GLint gl_major = 0, gl_minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &gl_major);
    glGetIntegerv(GL_MINOR_VERSION, &gl_minor);
    const bool version_ok = gl_major > 3 || (gl_major == 3 && gl_minor >= 3);
    const bool shader_ok = check_shader();
    const bool fbo_sync_ok = check_fbo_and_sync();
    printf("OpenGL 3.3+: %s\n", version_ok ? "PASS" : "FAIL");
    printf("GLSL 330 compile/link: %s\n", shader_ok ? "PASS" : "FAIL");
    printf("RGBA8 FBO + GL sync: %s\n", fbo_sync_ok ? "PASS" : "FAIL");

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    return version_ok && shader_ok && fbo_sync_ok;
}

int main(int, char**) {
    consoleInit(nullptr);
    printf("Gradius ReBirth - Switch memory + graphics probe\n");
    printf("----------------------------------------\n");
    const bool memory_ready = guest_memory_init();
    if (memory_ready) {
        g_guest_mem[0x80000000u] = 0xA5;
        g_guest_mem[0x90000000u] = 0x5A;
        g_guest_mem[0xE0000000u] = 0xC3;
    }
    const bool memory_ok = memory_ready &&
        g_guest_mem[0x80000000u] == 0xA5 &&
        g_guest_mem[0x90000000u] == 0x5A &&
        g_guest_mem[0xE0000000u] == 0xC3;
    printf("Wii guest memory backing: %s\n", memory_ok ? "PASS" : "FAIL");
    guest_memory_release();

    const bool passed = run_gl_probe();
    printf("\nProbe result: %s\n", passed && memory_ok ? "PASS" : "FAIL");
    printf("This does not run the game yet.\n");
    printf("\nPress + to exit.\n");
    while (appletMainLoop()) {
        hidScanInput();
        if (hidKeysDown(CONTROLLER_P1_AUTO) & KEY_PLUS) break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
    return (passed && memory_ok) ? 0 : 1;
}
