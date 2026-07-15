/*
 * GLES2 triangle for Weston (Wayland + Mali EGL) with GL_OES_get_program_binary.
 *
 * Saves linked program binary via glGetProgramBinaryOES after linking.
 * Optionally loads a previously saved binary with glProgramBinaryOES (--load).
 *
 * Requires a running compositor (weston). Typical on ATK:
 *   export XDG_RUNTIME_DIR=/run/user/0
 *   export WAYLAND_DISPLAY=wayland-0
 */

#define _GNU_SOURCE
#define WL_EGL_PLATFORM 1

#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef GL_PROGRAM_BINARY_LENGTH_OES
#define GL_PROGRAM_BINARY_LENGTH_OES 0x8741
#endif

typedef void (*PFNGLGETPROGRAMBINARYOESPROC)(GLuint program, GLsizei bufSize,
                                             GLsizei *length, GLenum *binaryFormat,
                                             void *binary);
typedef void (*PFNGLPROGRAMBINARYOESPROC)(GLuint program, GLenum binaryFormat,
                                          const void *binary, GLint length);

static const char *DEFAULT_BIN = "triangle_program.bin";
static const char *DEFAULT_FMT = "triangle_program.format";

static const char *VERT_SRC =
    "attribute vec4 a_position;\n"
    "attribute vec4 a_color;\n"
    "varying vec4 v_color;\n"
    "void main() {\n"
    "  gl_Position = a_position;\n"
    "  v_color = a_color;\n"
    "}\n";

static const char *FRAG_SRC =
    "precision mediump float;\n"
    "varying vec4 v_color;\n"
    "void main() {\n"
    "  gl_FragColor = v_color;\n"
    "}\n";

struct app {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shell *shell;
    struct wl_surface *surface;
    struct wl_shell_surface *shell_surface;
    struct wl_egl_window *egl_window;
    EGLDisplay egl_dpy;
    EGLConfig egl_cfg;
    EGLContext egl_ctx;
    EGLSurface egl_surf;
    int width;
    int height;
    int configured;
};

static void die(const char *msg)
{
    fprintf(stderr, "error: %s\n", msg);
    exit(1);
}

static void check_gl(const char *where)
{
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "GL error 0x%x at %s\n", err, where);
        exit(1);
    }
}

static int has_ext(const char *haystack, const char *needle)
{
    const char *p = haystack;
    size_t nlen;

    if (!haystack || !needle)
        return 0;
    nlen = strlen(needle);
    while ((p = strstr(p, needle)) != NULL) {
        char after = p[nlen];
        if ((p == haystack || p[-1] == ' ') &&
            (after == '\0' || after == ' '))
            return 1;
        p += nlen;
    }
    return 0;
}

static GLuint compile_shader(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;
    GLint len = 0;
    char *log;

    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
        log = (char *)malloc((size_t)len);
        glGetShaderInfoLog(sh, len, NULL, log);
        fprintf(stderr, "shader compile failed:\n%s\n", log);
        free(log);
        exit(1);
    }
    return sh;
}

static GLuint link_from_source(void)
{
    GLuint vs = compile_shader(GL_VERTEX_SHADER, VERT_SRC);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, FRAG_SRC);
    GLuint prog = glCreateProgram();
    GLint ok = 0;
    GLint len = 0;
    char *log;

    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_position");
    glBindAttribLocation(prog, 1, "a_color");
    glLinkProgram(prog);
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        log = (char *)malloc((size_t)len);
        glGetProgramInfoLog(prog, len, NULL, log);
        fprintf(stderr, "program link failed:\n%s\n", log);
        free(log);
        exit(1);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

static int save_program_binary(GLuint prog, const char *bin_path, const char *fmt_path)
{
    const char *exts = (const char *)glGetString(GL_EXTENSIONS);
    PFNGLGETPROGRAMBINARYOESPROC getBinary;
    GLint bin_len = 0;
    GLsizei written = 0;
    GLenum format = 0;
    void *buf;
    FILE *fp;

    if (!has_ext(exts, "GL_OES_get_program_binary")) {
        fprintf(stderr, "GL_OES_get_program_binary not supported\n");
        fprintf(stderr, "GL_EXTENSIONS: %s\n", exts ? exts : "(null)");
        return -1;
    }

    getBinary = (PFNGLGETPROGRAMBINARYOESPROC)eglGetProcAddress("glGetProgramBinaryOES");
    if (!getBinary)
        die("eglGetProcAddress(glGetProgramBinaryOES) failed");

    glGetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH_OES, &bin_len);
    check_gl("GL_PROGRAM_BINARY_LENGTH_OES");
    if (bin_len <= 0) {
        fprintf(stderr, "program binary length is %d\n", bin_len);
        return -1;
    }

    buf = malloc((size_t)bin_len);
    if (!buf)
        die("oom");

    getBinary(prog, bin_len, &written, &format, buf);
    check_gl("glGetProgramBinaryOES");

    fp = fopen(bin_path, "wb");
    if (!fp) {
        perror(bin_path);
        free(buf);
        return -1;
    }
    if (fwrite(buf, 1, (size_t)written, fp) != (size_t)written) {
        fprintf(stderr, "failed writing %s\n", bin_path);
        fclose(fp);
        free(buf);
        return -1;
    }
    fclose(fp);

    fp = fopen(fmt_path, "w");
    if (!fp) {
        perror(fmt_path);
        free(buf);
        return -1;
    }
    fprintf(fp, "0x%08X\n", (unsigned)format);
    fclose(fp);

    printf("saved program binary: %s (%d bytes), format=0x%08X -> %s\n",
           bin_path, (int)written, (unsigned)format, fmt_path);
    free(buf);
    return 0;
}

static GLuint load_program_binary(const char *bin_path, const char *fmt_path)
{
    const char *exts = (const char *)glGetString(GL_EXTENSIONS);
    PFNGLPROGRAMBINARYOESPROC programBinary;
    FILE *fp;
    long sz;
    void *buf;
    unsigned format_u = 0;
    GLenum format;
    GLuint prog;
    GLint ok = 0;

    if (!has_ext(exts, "GL_OES_get_program_binary"))
        die("GL_OES_get_program_binary not supported");

    programBinary = (PFNGLPROGRAMBINARYOESPROC)eglGetProcAddress("glProgramBinaryOES");
    if (!programBinary)
        die("eglGetProcAddress(glProgramBinaryOES) failed");

    fp = fopen(fmt_path, "r");
    if (!fp) {
        perror(fmt_path);
        exit(1);
    }
    if (fscanf(fp, "%x", &format_u) != 1) {
        fprintf(stderr, "bad format file: %s\n", fmt_path);
        exit(1);
    }
    fclose(fp);
    format = (GLenum)format_u;

    fp = fopen(bin_path, "rb");
    if (!fp) {
        perror(bin_path);
        exit(1);
    }
    if (fseek(fp, 0, SEEK_END) != 0)
        die("fseek");
    sz = ftell(fp);
    if (sz <= 0)
        die("empty binary");
    rewind(fp);

    buf = malloc((size_t)sz);
    if (!buf)
        die("oom");
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz)
        die("fread binary");
    fclose(fp);

    prog = glCreateProgram();
    glBindAttribLocation(prog, 0, "a_position");
    glBindAttribLocation(prog, 1, "a_color");
    programBinary(prog, format, buf, (GLint)sz);
    free(buf);
    check_gl("glProgramBinaryOES");

    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        char *log;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        log = (char *)malloc((size_t)len);
        glGetProgramInfoLog(prog, len, NULL, log);
        fprintf(stderr, "glProgramBinaryOES link failed:\n%s\n", log);
        free(log);
        exit(1);
    }

    printf("loaded program binary: %s (%ld bytes), format=0x%08X\n",
           bin_path, sz, (unsigned)format);
    return prog;
}

static void setup_triangle(GLuint prog)
{
    static const GLfloat verts[] = {
        0.0f,  0.6f, 0.0f,
       -0.6f, -0.5f, 0.0f,
        0.6f, -0.5f, 0.0f,
    };
    static const GLfloat colors[] = {
        1.0f, 0.2f, 0.2f, 1.0f,
        0.2f, 1.0f, 0.2f, 1.0f,
        0.2f, 0.4f, 1.0f, 1.0f,
    };

    glUseProgram(prog);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, verts);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, colors);
}

static void draw_frame(int frame, int frames)
{
    float t = (float)frame / (float)(frames > 1 ? frames - 1 : 1);
    glClearColor(0.08f + 0.05f * t, 0.10f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    check_gl("draw");
}

static void registry_global(void *data, struct wl_registry *registry,
                            uint32_t id, const char *interface, uint32_t version)
{
    struct app *app = data;
    (void)version;

    if (!strcmp(interface, "wl_compositor")) {
        app->compositor = wl_registry_bind(registry, id, &wl_compositor_interface, 1);
    } else if (!strcmp(interface, "wl_shell")) {
        app->shell = wl_registry_bind(registry, id, &wl_shell_interface, 1);
    }
}

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t id)
{
    (void)data;
    (void)registry;
    (void)id;
}

static const struct wl_registry_listener registry_listener = {
    registry_global,
    registry_global_remove,
};

static void shell_surface_ping(void *data, struct wl_shell_surface *shell_surface,
                               uint32_t serial)
{
    (void)data;
    wl_shell_surface_pong(shell_surface, serial);
}

static void shell_surface_configure(void *data, struct wl_shell_surface *shell_surface,
                                    uint32_t edges, int32_t width, int32_t height)
{
    struct app *app = data;
    (void)shell_surface;
    (void)edges;

    if (width > 0 && height > 0) {
        app->width = width;
        app->height = height;
        if (app->egl_window)
            wl_egl_window_resize(app->egl_window, width, height, 0, 0);
        app->configured = 1;
    }
}

static void shell_surface_popup_done(void *data, struct wl_shell_surface *shell_surface)
{
    (void)data;
    (void)shell_surface;
}

static const struct wl_shell_surface_listener shell_surface_listener = {
    shell_surface_ping,
    shell_surface_configure,
    shell_surface_popup_done,
};

static void init_wayland(struct app *app)
{
    app->display = wl_display_connect(NULL);
    if (!app->display)
        die("wl_display_connect failed (is weston running? set XDG_RUNTIME_DIR/WAYLAND_DISPLAY)");

    app->registry = wl_display_get_registry(app->display);
    wl_registry_add_listener(app->registry, &registry_listener, app);
    wl_display_roundtrip(app->display);

    if (!app->compositor)
        die("wl_compositor missing");
    if (!app->shell)
        die("wl_shell missing (need weston with wl_shell)");

    app->surface = wl_compositor_create_surface(app->compositor);
    app->shell_surface = wl_shell_get_shell_surface(app->shell, app->surface);
    wl_shell_surface_add_listener(app->shell_surface, &shell_surface_listener, app);
    wl_shell_surface_set_toplevel(app->shell_surface);
    wl_shell_surface_set_title(app->shell_surface, "triangle");
}

static void init_egl(struct app *app)
{
    static const EGLint cfg_attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };
    static const EGLint ctx_attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };
    EGLint major = 0, minor = 0, ncfg = 0;

    app->egl_dpy = eglGetDisplay((EGLNativeDisplayType)app->display);
    if (app->egl_dpy == EGL_NO_DISPLAY)
        die("eglGetDisplay failed");

    if (!eglInitialize(app->egl_dpy, &major, &minor))
        die("eglInitialize failed");
    printf("EGL %d.%d vendor=%s version=%s\n",
           major, minor,
           eglQueryString(app->egl_dpy, EGL_VENDOR),
           eglQueryString(app->egl_dpy, EGL_VERSION));

    if (!eglBindAPI(EGL_OPENGL_ES_API))
        die("eglBindAPI failed");

    if (!eglChooseConfig(app->egl_dpy, cfg_attribs, &app->egl_cfg, 1, &ncfg) || ncfg < 1)
        die("eglChooseConfig failed");

    app->egl_window = wl_egl_window_create(app->surface, app->width, app->height);
    if (!app->egl_window)
        die("wl_egl_window_create failed");

    app->egl_surf = eglCreateWindowSurface(app->egl_dpy, app->egl_cfg,
                                           (EGLNativeWindowType)app->egl_window, NULL);
    if (app->egl_surf == EGL_NO_SURFACE)
        die("eglCreateWindowSurface failed");

    app->egl_ctx = eglCreateContext(app->egl_dpy, app->egl_cfg, EGL_NO_CONTEXT, ctx_attribs);
    if (app->egl_ctx == EGL_NO_CONTEXT)
        die("eglCreateContext failed");

    if (!eglMakeCurrent(app->egl_dpy, app->egl_surf, app->egl_surf, app->egl_ctx))
        die("eglMakeCurrent failed");

    printf("GL_VENDOR=%s\nGL_RENDERER=%s\nGL_VERSION=%s\nviewport=%dx%d\n",
           glGetString(GL_VENDOR),
           glGetString(GL_RENDERER),
           glGetString(GL_VERSION),
           app->width, app->height);
}

static void cleanup(struct app *app)
{
    if (app->egl_dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(app->egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (app->egl_ctx != EGL_NO_CONTEXT)
            eglDestroyContext(app->egl_dpy, app->egl_ctx);
        if (app->egl_surf != EGL_NO_SURFACE)
            eglDestroySurface(app->egl_dpy, app->egl_surf);
        eglTerminate(app->egl_dpy);
    }
    if (app->egl_window)
        wl_egl_window_destroy(app->egl_window);
    if (app->shell_surface)
        wl_shell_surface_destroy(app->shell_surface);
    if (app->surface)
        wl_surface_destroy(app->surface);
    if (app->shell)
        wl_shell_destroy(app->shell);
    if (app->compositor)
        wl_compositor_destroy(app->compositor);
    if (app->registry)
        wl_registry_destroy(app->registry);
    if (app->display)
        wl_display_disconnect(app->display);
}

static void usage(const char *argv0)
{
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  --load              load binary instead of compiling from source\n"
            "  --bin PATH          program binary path (default: %s)\n"
            "  --fmt PATH          binary format path (default: %s)\n"
            "  --frames N          present N frames (default: 120)\n"
            "  --width W           window width (default: 800)\n"
            "  --height H          window height (default: 480)\n"
            "  --no-save           do not write program binary after compile\n",
            argv0, DEFAULT_BIN, DEFAULT_FMT);
}

int main(int argc, char **argv)
{
    struct app app;
    GLuint prog;
    int load = 0;
    int do_save = 1;
    int frames = 120;
    const char *bin_path = DEFAULT_BIN;
    const char *fmt_path = DEFAULT_FMT;
    int i;

    memset(&app, 0, sizeof(app));
    app.width = 800;
    app.height = 480;
    app.egl_dpy = EGL_NO_DISPLAY;
    app.egl_ctx = EGL_NO_CONTEXT;
    app.egl_surf = EGL_NO_SURFACE;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--load")) {
            load = 1;
        } else if (!strcmp(argv[i], "--no-save")) {
            do_save = 0;
        } else if (!strcmp(argv[i], "--bin") && i + 1 < argc) {
            bin_path = argv[++i];
        } else if (!strcmp(argv[i], "--fmt") && i + 1 < argc) {
            fmt_path = argv[++i];
        } else if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
            frames = atoi(argv[++i]);
            if (frames < 1)
                frames = 1;
        } else if (!strcmp(argv[i], "--width") && i + 1 < argc) {
            app.width = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--height") && i + 1 < argc) {
            app.height = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        } else {
            usage(argv[0]);
            return 1;
        }
    }

    init_wayland(&app);
    init_egl(&app);
    glViewport(0, 0, app.width, app.height);

    if (load) {
        prog = load_program_binary(bin_path, fmt_path);
    } else {
        prog = link_from_source();
        if (do_save) {
            if (save_program_binary(prog, bin_path, fmt_path) != 0)
                fprintf(stderr, "warning: program binary not saved\n");
        }
    }

    setup_triangle(prog);
    for (i = 0; i < frames; i++) {
        while (wl_display_prepare_read(app.display) != 0)
            wl_display_dispatch_pending(app.display);
        wl_display_flush(app.display);
        wl_display_read_events(app.display);
        wl_display_dispatch_pending(app.display);

        draw_frame(i, frames);
        if (!eglSwapBuffers(app.egl_dpy, app.egl_surf)) {
            fprintf(stderr, "eglSwapBuffers failed at frame %d (0x%x)\n",
                    i, eglGetError());
            break;
        }
    }

    printf("done (%d frames)\n", frames);
    glDeleteProgram(prog);
    cleanup(&app);
    return 0;
}
