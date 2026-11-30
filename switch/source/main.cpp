#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

#include <cstdio>
#include <cstring>

static void report(const char* label, const char* value) {
    console printf("%s: %s\n", label, value ? value : "(null)");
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
            console printf("Shader compile error: %s\n", log);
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
        console printf("Program link error: %s\n", log);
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

int main(int, char**) {
    consoleInit(nullptr);
    console printf("Gradius ReBirth - Switch graphics probe\n");
    console printf("----------------------------------------\n");

    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) {
        console printf("FAIL: eglInitialize (0x%04x)\n", eglGetError());
        goto wait_exit;
    }
    console printf("EGL: %d.%d\n", major, minor);

    if (!eglBindAPI(EGL_OPENGL_API)) {
        console printf("FAIL: eglBindAPI OpenGL (0x%04x)\n", eglGetError());
        eglTerminate(display);
        goto wait_exit;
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
        console printf("FAIL: eglChooseConfig (0x%04x)\n", eglGetError());
        eglTerminate(display);
        goto wait_exit;
    }

    const EGLint surface_attrs[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(display, config, surface_attrs);
    if (surface == EGL_NO_SURFACE) {
        console printf("FAIL: eglCreatePbufferSurface (0x%04x)\n", eglGetError());
        eglTerminate(display);
        goto wait_exit;
    }

    const EGLint context_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION_KHR, 3,
        EGL_CONTEXT_MINOR_VERSION_KHR, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
        EGL_NONE
    };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)) {
        console printf("FAIL: OpenGL 3.3 context (0x%04x)\n", eglGetError());
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        eglDestroySurface(display, surface);
        eglTerminate(display);
        goto wait_exit;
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
    console printf("OpenGL 3.3+: %s\n", version_ok ? "PASS" : "FAIL");
    console printf("GLSL 330 compile/link: %s\n", shader_ok ? "PASS" : "FAIL");
    console printf("RGBA8 FBO + GL sync: %s\n", fbo_sync_ok ? "PASS" : "FAIL");
    console printf("\nThis probe does not run the game yet.\n");

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);

wait_exit:
    console printf("\nPress + to exit.\n");
    while (appletMainLoop()) {
        hidScanInput();
        if (hidKeysDown(CONTROLLER_P1_AUTO) & KEY_PLUS) break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
    return 0;
}
