// SPDX-License-Identifier: MIT
// Tests the system EGL/ANGLE stack with the isolated Vulkan HAL redirect.
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define EGL_CHECK(x) do { if (!(x)) { fprintf(stderr, "%s: EGL error 0x%x\n", #x, eglGetError()); return 1; } } while (0)
static GLuint shader(GLenum type, const char *source) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &source, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "GL shader compile failed: %s\n", log);
        return 0;
    }
    return s;
}
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGL_CHECK(dpy != EGL_NO_DISPLAY);
    EGLint major, minor;
    EGL_CHECK(eglInitialize(dpy, &major, &minor));
    printf("EGL %d.%d: %s\n", major, minor, eglQueryString(dpy, EGL_VENDOR));
    EGL_CHECK(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint config_attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count;
    EGL_CHECK(eglChooseConfig(dpy, config_attrs, &config, 1, &count) && count > 0);
    const EGLint pbuffer_attrs[] = {EGL_WIDTH, 32, EGL_HEIGHT, 32, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(dpy, config, pbuffer_attrs);
    EGL_CHECK(surface != EGL_NO_SURFACE);
    const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, config, EGL_NO_CONTEXT, ctx_attrs);
    EGL_CHECK(ctx != EGL_NO_CONTEXT);
    EGL_CHECK(eglMakeCurrent(dpy, surface, surface, ctx));
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    printf("GL_VENDOR: %s\nGL_RENDERER: %s\nGL_VERSION: %s\n",
        glGetString(GL_VENDOR), renderer, glGetString(GL_VERSION));
    if (getenv("N69_TEST_VULKAN_HAL") && (!renderer || !strstr(renderer, "PowerVR"))) {
        fprintf(stderr, "Hardware renderer not selected\n"); return 1;
    }
    GLuint vs = shader(GL_VERTEX_SHADER, "attribute vec2 pos; void main(){gl_Position=vec4(pos,0.0,1.0);}");
    GLuint fs = shader(GL_FRAGMENT_SHADER, "precision mediump float; void main(){gl_FragColor=vec4(1.0,0.25,0.0,1.0);}");
    if (!vs || !fs) return 1;
    GLuint program = glCreateProgram();
    glAttachShader(program, vs); glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos"); glLinkProgram(program);
    GLint linked = 0; glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) { char log[2048]; glGetProgramInfoLog(program, sizeof(log), NULL, log); fprintf(stderr, "%s\n",log); return 1; }
    glUseProgram(program);
    glViewport(0, 0, 32, 32);
    glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
    const float triangle[] = {-1,-1, 1,-1, 0,1};
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, triangle);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFinish();
    unsigned char pixel[4] = {0};
    glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    GLenum err = glGetError();
    printf("Rendered center RGBA: %u %u %u %u, GL error 0x%x\n", pixel[0], pixel[1], pixel[2], pixel[3], err);
    if (err != GL_NO_ERROR || pixel[0] < 250 || pixel[1] < 60 || pixel[1] > 68 || pixel[2] > 5 || pixel[3] < 250) {
        fprintf(stderr, "Triangle pixel verification failed\n"); return 1;
    }
    printf("PASS: ANGLE OpenGL ES triangle rendering\n");
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx); eglDestroySurface(dpy, surface); eglTerminate(dpy);
    return 0;
}
