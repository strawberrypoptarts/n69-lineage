// SPDX-License-Identifier: MIT
// Tests the system EGL/ANGLE stack with the isolated Vulkan HAL redirect.
#include <dlfcn.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>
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
    if (getenv("N69_TEST_VULKAN_HAL")) {
        int (*selected)(void) = (int (*)(void))dlsym(RTLD_DEFAULT, "n69_test_hal_selected");
        if (!selected || !selected() || !renderer || !strstr(renderer, "PowerVR")) {
            fprintf(stderr, "Requested test HAL was not selected\n"); return 1;
        }
    }
    GLuint vs = shader(GL_VERTEX_SHADER, "attribute vec2 pos; void main(){gl_Position=vec4(pos,0.0,1.0);}");
    GLuint fs = shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 color; void main(){gl_FragColor=color;}");
    if (!vs || !fs) return 1;
    GLuint program = glCreateProgram();
    glAttachShader(program, vs); glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "pos"); glLinkProgram(program);
    GLint linked = 0; glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) { char log[2048]; glGetProgramInfoLog(program, sizeof(log), NULL, log); fprintf(stderr, "%s\n",log); return 1; }
    glUseProgram(program);
    GLint color = glGetUniformLocation(program, "color");
    glUniform4f(color, 1, 0.25f, 0, 1);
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
    if (getenv("N69_TEST_AHB")) {
        const char *ext = eglQueryString(dpy, EGL_EXTENSIONS);
        printf("EGL_EXTENSIONS: %s\n", ext ? ext : "(none)");
        PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC get_native =
            (PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)eglGetProcAddress("eglGetNativeClientBufferANDROID");
        PFNEGLCREATEIMAGEKHRPROC create_image =
            (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
        PFNEGLDESTROYIMAGEKHRPROC destroy_image =
            (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
        PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_texture =
            (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
        if (!get_native || !create_image || !destroy_image || !image_texture) {
            fprintf(stderr, "AHardwareBuffer EGL entrypoints unavailable\n"); return 1;
        }
        // Match the Launcher3 icon size (and minigbm's padded stride).
        AHardwareBuffer_Desc desc = { .width = 120, .height = 120, .layers = 1,
            .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
            .usage = AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT |
                     AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                     AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN };
        AHardwareBuffer *ahb = NULL;
        int r = AHardwareBuffer_allocate(&desc, &ahb);
        if (r || !ahb) { fprintf(stderr, "AHardwareBuffer_allocate: %d\n", r); return 1; }
        printf("Allocated Android shared graphics buffer\n");
        EGLClientBuffer client = get_native(ahb);
        EGL_CHECK(client != NULL);
        const EGLint attrs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
        EGLImageKHR image = create_image(dpy, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client, attrs);
        EGL_CHECK(image != EGL_NO_IMAGE_KHR);
        GLuint tex = 0, fbo = 0;
        glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
        image_texture(GL_TEXTURE_2D, image);
        if (glGetError() != GL_NO_ERROR) { fprintf(stderr, "EGLImage texture import failed\n"); return 1; }
        // Icon generation uploads pixels into an imported gralloc texture.
        // Verify the CPU transfer really reached the same backing memory;
        // otherwise a successful GL call can still produce invisible icons.
        unsigned char *icon = malloc((size_t)desc.width * desc.height * 4);
        if (!icon) return 1;
        for (unsigned y = 0; y < desc.height; ++y) {
            for (unsigned x = 0; x < desc.width; ++x) {
                unsigned char *q = icon + ((size_t)y * desc.width + x) * 4;
                q[0] = x < desc.width / 2 ? 255 : 0;
                q[1] = y < desc.height / 2 ? 0 : 255;
                q[2] = 64; q[3] = 255;
            }
        }
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, desc.width, desc.height,
                       GL_RGBA, GL_UNSIGNED_BYTE, icon);
        glFinish();
        GLenum upload_error = glGetError();
        void *upload_mapping = NULL;
        r = AHardwareBuffer_lock(ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                                 -1, NULL, &upload_mapping);
        if (r || !upload_mapping) { fprintf(stderr, "Icon CPU lock: %d\n", r); free(icon); return 1; }
        AHardwareBuffer_describe(ahb, &desc);
        const unsigned char *upload = upload_mapping;
        unsigned mismatched = 0;
        for (unsigned y = 0; y < desc.height; ++y)
            for (unsigned x = 0; x < desc.width; ++x)
                mismatched += memcmp(upload + ((size_t)y * desc.stride + x) * 4,
                                    icon + ((size_t)y * desc.width + x) * 4, 4) != 0;
        AHardwareBuffer_unlock(ahb, NULL);
        free(icon);
        const int upload_verified = !upload_error && !mismatched;
        printf("AHB icon upload: %u mismatched pixels, GL error 0x%x, stride %u\n",
               mismatched, upload_error, desc.stride);
        if (upload_verified) printf("PASS: CPU transfer writes every icon pixel into shared graphics buffer\n");
        else fprintf(stderr, "FAIL: imported icon upload did not reach shared memory\n");
        glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, desc.width, desc.height);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        GLenum fbstatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (fbstatus != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "AHB framebuffer incomplete: 0x%x\n", fbstatus); return 1; }
        glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
        glUniform4f(color, 0, 1, 0, 1);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        GLenum clear_error = glGetError();
        glFinish();
        GLenum finish_error = glGetError();
        memset(pixel, 0xcd, sizeof(pixel));
        glReadPixels(desc.width / 2, desc.height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        GLenum read_error = glGetError();
        printf("AHB GL readback: %u %u %u %u; clear=0x%x finish=0x%x read=0x%x\n",
            pixel[0], pixel[1], pixel[2], pixel[3], clear_error, finish_error, read_error);
        const int gl_verified = !clear_error && !finish_error && !read_error &&
            pixel[0] < 6 && pixel[1] > 249 && pixel[2] < 6 && pixel[3] > 249;
        void *mapping = NULL;
        r = AHardwareBuffer_lock(ahb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, NULL, &mapping);
        if (r || !mapping) { fprintf(stderr, "AHB CPU lock: %d\n", r); return 1; }
        AHardwareBuffer_describe(ahb, &desc);
        const unsigned char *p = (const unsigned char *)mapping + ((desc.height / 2) * desc.stride + desc.width / 2) * 4;
        const unsigned char *corner = (const unsigned char *)mapping + ((desc.height - 2) * desc.stride + desc.width - 2) * 4;
        const int verified = p[0] < 6 && p[1] > 249 && p[2] < 6 && p[3] > 249 &&
            corner[0] < 6 && corner[1] < 6 && corner[2] > 249 && corner[3] > 249;
        printf("AHB corner CPU readback: %u %u %u %u\n", corner[0], corner[1], corner[2], corner[3]);
        printf("AHB CPU readback: %u %u %u %u (stride %u)\n", p[0], p[1], p[2], p[3], desc.stride);
        AHardwareBuffer_unlock(ahb, NULL);
        if (!verified) { fprintf(stderr, "Shared buffer CPU verification failed\n"); return 1; }
        printf("PASS: ANGLE renders actual shader output into Android shared graphics buffer\n");
        if (!gl_verified) fprintf(stderr, "WARNING: direct GL readback of imported framebuffer is incorrect\n");
        // Composition reads another process's buffer as a texture, draws it
        // into its own surface and eventually posts that surface to the HWC.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, 32, 32);
        GLuint sample_vs = shader(GL_VERTEX_SHADER,
            "attribute vec2 pos; varying vec2 uv; void main(){gl_Position=vec4(pos,0,1);uv=pos*0.5+0.5;}");
        GLuint sample_fs = shader(GL_FRAGMENT_SHADER,
            "precision mediump float; varying vec2 uv; uniform sampler2D src; void main(){gl_FragColor=texture2D(src,uv);}");
        if (!sample_vs || !sample_fs) return 1;
        GLuint sample_program = glCreateProgram();
        glAttachShader(sample_program, sample_vs); glAttachShader(sample_program, sample_fs);
        glBindAttribLocation(sample_program, 0, "pos"); glLinkProgram(sample_program);
        glGetProgramiv(sample_program, GL_LINK_STATUS, &linked);
        if (!linked) return 1;
        glUseProgram(sample_program);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glUniform1i(glGetUniformLocation(sample_program, "src"), 0);
        const float quad[] = {-1,-1, 1,-1, -1,1, 1,1};
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glFinish();
        glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        GLenum sample_err = glGetError();
        printf("Sampled shared buffer RGBA: %u %u %u %u, GL error=0x%x\n",
            pixel[0], pixel[1], pixel[2], pixel[3], sample_err);
        const int sampled = !sample_err && pixel[0] < 6 && pixel[1] > 249 && pixel[2] < 6 && pixel[3] > 249;
        glDeleteFramebuffers(1, &fbo); glDeleteTextures(1, &tex);
        destroy_image(dpy, image); AHardwareBuffer_release(ahb);
        if (!sampled) { fprintf(stderr, "Shared buffer sampling failed\n"); return 1; }
        printf("PASS: ANGLE samples Android shared graphics buffer for composition\n");
        if (!upload_verified || !gl_verified) return 1;
        // Sample-only CPU-written Android buffers model the non-render-target
        // image imports used by animated media. Exercise the sizes from the
        // Discord RenderThread crash, without requiring Discord or an account.
        if (getenv("N69_TEST_MEDIA_AHB")) {
            const unsigned sizes[][2] = {{512, 270}, {384, 374}};
            for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
                AHardwareBuffer_Desc media = {
                    .width = sizes[i][0], .height = sizes[i][1], .layers = 1,
                    .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
                    .usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
                             AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
                };
                AHardwareBuffer *buffer = NULL;
                r = AHardwareBuffer_allocate(&media, &buffer);
                if (r || !buffer) {
                    fprintf(stderr, "Media AHB allocation %ux%u: %d\n",
                            media.width, media.height, r); return 1;
                }
                AHardwareBuffer_describe(buffer, &media);
                void *pixels = NULL;
                r = AHardwareBuffer_lock(buffer, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,
                                         -1, NULL, &pixels);
                if (r || !pixels) { fprintf(stderr, "Media AHB lock: %d\n", r); return 1; }
                for (unsigned y = 0; y < media.height; ++y) {
                    for (unsigned x = 0; x < media.width; ++x) {
                        unsigned char *q = (unsigned char *)pixels +
                            ((size_t)y * media.stride + x) * 4;
                        q[0] = 32; q[1] = 192; q[2] = 96; q[3] = 255;
                    }
                }
                if (AHardwareBuffer_unlock(buffer, NULL)) return 1;
                EGLClientBuffer media_client = get_native(buffer);
                EGL_CHECK(media_client != NULL);
                EGLImageKHR media_image = create_image(dpy, EGL_NO_CONTEXT,
                    EGL_NATIVE_BUFFER_ANDROID, media_client, attrs);
                EGL_CHECK(media_image != EGL_NO_IMAGE_KHR);
                GLuint media_tex;
                glGenTextures(1, &media_tex); glBindTexture(GL_TEXTURE_2D, media_tex);
                image_texture(GL_TEXTURE_2D, media_image);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glFinish();
                glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
                GLenum media_err = glGetError();
                printf("Media AHB %ux%u stride %u: RGBA %u %u %u %u, GL error 0x%x\n",
                       media.width, media.height, media.stride, pixel[0], pixel[1],
                       pixel[2], pixel[3], media_err);
                glDeleteTextures(1, &media_tex);
                destroy_image(dpy, media_image); AHardwareBuffer_release(buffer);
                if (media_err || abs((int)pixel[0] - 32) > 2 ||
                    abs((int)pixel[1] - 192) > 2 || abs((int)pixel[2] - 96) > 2 ||
                    pixel[3] < 253) return 1;
            }
            printf("PASS: media-sized CPU-written Android shared textures\n");
        }
    }

    // Verify the CPU-accessible YUV path used by the HWUI compatibility patch.
    // This does not claim that PowerVR itself can sample a multiplanar buffer.
    if (getenv("N69_TEST_YUV_MAP")) {
        AHardwareBuffer_Desc yuv = {
            .width = 512, .height = 498, .layers = 1,
            .format = AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
            .usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
                     AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
                     AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
        };
        AHardwareBuffer *buffer = NULL;
        int result = AHardwareBuffer_allocate(&yuv, &buffer);
        if (result || !buffer) {
            fprintf(stderr, "YUV allocation failed: %d\n", result); return 1;
        }
        AHardwareBuffer_Planes planes = {0};
        result = AHardwareBuffer_lockPlanes(buffer, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,
                                            -1, NULL, &planes);
        if (result || planes.planeCount != 3) {
            fprintf(stderr, "YUV write map failed: %d, planes %u\n", result, planes.planeCount);
            if (!result) AHardwareBuffer_unlock(buffer, NULL);
            AHardwareBuffer_release(buffer); return 1;
        }
        const unsigned char sample[] = {100, 80, 160};
        for (unsigned i = 0; i < 3; ++i) {
            unsigned w = i ? yuv.width / 2 : yuv.width;
            unsigned h = i ? yuv.height / 2 : yuv.height;
            unsigned char *base = planes.planes[i].data;
            if (!base || !planes.planes[i].pixelStride ||
                (size_t)(w - 1) * planes.planes[i].pixelStride + 1 > planes.planes[i].rowStride) {
                AHardwareBuffer_unlock(buffer, NULL); AHardwareBuffer_release(buffer); return 1;
            }
            for (unsigned v = 0; v < h; ++v)
                for (unsigned u = 0; u < w; ++u)
                    base[(size_t)v * planes.planes[i].rowStride + (size_t)u * planes.planes[i].pixelStride] = sample[i];
        }
        if (AHardwareBuffer_unlock(buffer, NULL)) { AHardwareBuffer_release(buffer); return 1; }
        result = AHardwareBuffer_lockPlanes(buffer, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                                            -1, NULL, &planes);
        if (result || planes.planeCount != 3) {
            fprintf(stderr, "YUV read map failed: %d, planes %u\n", result, planes.planeCount);
            if (!result) AHardwareBuffer_unlock(buffer, NULL);
            AHardwareBuffer_release(buffer); return 1;
        }
        unsigned mismatched = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const unsigned w = i ? yuv.width / 2 : yuv.width;
            const unsigned h = i ? yuv.height / 2 : yuv.height;
            const unsigned char *base = planes.planes[i].data;
            printf("YUV plane %u: rowStride=%u pixelStride=%u\n", i,
                   planes.planes[i].rowStride, planes.planes[i].pixelStride);
            if (!base || !planes.planes[i].pixelStride ||
                (size_t)(w - 1) * planes.planes[i].pixelStride + 1 > planes.planes[i].rowStride) {
                ++mismatched; continue;
            }
            for (unsigned v = 0; v < h; ++v)
                for (unsigned u = 0; u < w; ++u)
                    mismatched += base[(size_t)v * planes.planes[i].rowStride +
                                       (size_t)u * planes.planes[i].pixelStride] != sample[i];
        }
        if (AHardwareBuffer_unlock(buffer, NULL)) { AHardwareBuffer_release(buffer); return 1; }
        AHardwareBuffer_release(buffer);
        if (mismatched) { fprintf(stderr, "YUV map mismatch: %u\n", mismatched); return 1; }
        printf("PASS: CPU-written YUV420 planes can be read back\n");
    }

    // Minimal compressed-texture sampling diagnostic for black game materials.
    // ETC1 individual mode, both subblocks RGB=(8,4,2), modifier table 0,
    // all indices zero: expected RGB=(138,70,36) for every texel.
    if (getenv("N69_TEST_ETC1")) {
        const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
        if (!extensions || !strstr(extensions, "GL_OES_compressed_ETC1_RGB8_texture")) {
            fprintf(stderr, "ETC1 extension unavailable\n"); return 1;
        }
        GLuint tex, testProgram = glCreateProgram();
        GLuint testVs = shader(GL_VERTEX_SHADER,
            "attribute vec2 pos; void main(){gl_Position=vec4(pos,0.,1.);}");
        GLuint testFs = shader(GL_FRAGMENT_SHADER,
            "precision mediump float; uniform sampler2D tex; void main(){gl_FragColor=texture2D(tex,vec2(0.375));}");
        if (!testVs || !testFs) return 1;
        glAttachShader(testProgram, testVs); glAttachShader(testProgram, testFs);
        glBindAttribLocation(testProgram, 0, "pos"); glLinkProgram(testProgram);
        glGetProgramiv(testProgram, GL_LINK_STATUS, &linked);
        if (!linked) return 1;
        glUseProgram(testProgram);
        glUniform1i(glGetUniformLocation(testProgram, "tex"), 0);
        glActiveTexture(GL_TEXTURE0);
        glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
        const unsigned char block[8] = {0x88, 0x44, 0x22, 0, 0, 0, 0, 0};
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, 4, 4,
                               0, sizeof(block), block);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, 32, 32);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, triangle);
        glDrawArrays(GL_TRIANGLES, 0, 3); glFinish();
        glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        GLenum etcErr = glGetError();
        printf("ETC1 sampling: %u %u %u %u, GL error 0x%x\n",
               pixel[0], pixel[1], pixel[2], pixel[3], etcErr);
        glDeleteTextures(1, &tex); glDeleteProgram(testProgram);
        glDeleteShader(testVs); glDeleteShader(testFs);
        if (etcErr || abs((int)pixel[0] - 138) > 2 ||
            abs((int)pixel[1] - 70) > 2 || abs((int)pixel[2] - 36) > 2 ||
            pixel[3] < 253) return 1;
        printf("PASS: ETC1 compressed texture sampling\n");
    }

    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx); eglDestroySurface(dpy, surface); eglTerminate(dpy);
    return 0;
}
