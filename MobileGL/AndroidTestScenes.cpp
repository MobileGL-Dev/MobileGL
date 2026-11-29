// MobileGL - MobileGL/AndroidTestScenes.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#ifdef __ANDROID__

#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <initializer_list>
#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <Includes.h>
#include <MG_Impl/EGLImpl/EGLImpl.h>
#include <MG_Impl/GLImpl/Buffer/GL_Buffer.h>
#include <MG_Impl/GLImpl/Drawing/GL_Drawing.h>
#include <MG_Impl/GLImpl/Framebuffer/GL_Framebuffer.h>
#include <MG_Impl/GLImpl/Getter/GL_Getter.h>
#include <MG_Impl/GLImpl/Program/GL_Program.h>
#include <MG_Impl/GLImpl/RenderState/GL_RenderState.h>
#include <MG_Impl/GLImpl/Texture/GL_Texture.h>
#include <MG_Impl/GLImpl/VertexArray/GL_VertexArray.h>

namespace {
    namespace Egl = MobileGL::MG_Impl::EGLImpl;
    namespace Gl = MobileGL::MG_Impl::GLImpl;
    using Clock = std::chrono::steady_clock;

#include "MG_Util/SelfTest/AndroidTestLandscapeScenes.inc"
#include "MG_Util/SelfTest/AndroidTestGeometricScenes.inc"
#include "MG_Util/SelfTest/AndroidTestOceanSunrise.inc"
#include "MG_Util/SelfTest/AndroidTestOceanHdr.inc"

#include "MG_Util/SelfTest/AndroidTestApiChurn.inc"

    enum class SceneKind {
        Fragment,
        ApiChurn,
        OceanHdr
    };

    struct Scene {
        const char* title;
        const char* fragment;
        SceneKind kind = SceneKind::Fragment;
    };

    constexpr Scene kScenes[] = {{"Aurora", kAurora},
                                 {"Ocean Sunset", kOcean},
                                 {"Wind-Swept Dunes", kDunes},
                                 {"Neon Skyline", kCity},
                                 {"Orbital Dawn", kOrbit},
                                 {"Light Tunnel", kTunnel},
                                 {"Kaleidoscope", kKaleidoscope},
                                 {"Starfield", kParticles},
                                 {"Liquid Metaballs", kMetaballs},
                                 {"Rotating Prism", kPrism},
                                 {"API Churn", kApiChurn, SceneKind::ApiChurn},
                                 {"Ocean Sunrise (Stress)", kOceanSunrise},
                                 {"Ocean Sunrise (GL 4.5)", kOceanSunrise, SceneKind::OceanHdr}};

    constexpr const char* kVertex = R"glsl(
        in vec2 aPosition;
        void main() { gl_Position = vec4(aPosition, 0.0, 1.0); }
    )glsl";

    constexpr const char* kFragmentInputs = R"glsl(
        uniform vec2 uExtent;
        uniform float uTime;
        out vec4 outColor;
    )glsl";

    constexpr const char* kFragmentMain = R"glsl(
        void main() {
            vec2 uv = gl_FragCoord.xy / uExtent;
            vec2 p = (2.0 * gl_FragCoord.xy - uExtent) / uExtent.y;
            outColor = vec4(clamp(scene(p, uv, uTime), 0.0, 1.0), 1.0);
        }
    )glsl";

    std::string JsonString(std::string_view text) {
        std::string result = "\"";
        for (const unsigned char ch : text) {
            if (ch == '"' || ch == '\\') result += '\\';
            result += ch < 32 ? ' ' : static_cast<char>(ch);
        }
        return result + '"';
    }

    std::string Error(std::string_view message) {
        return "{\"error\":" + JsonString(message) + "}";
    }

    struct SceneWindow {
        EGLDisplay display = EGL_NO_DISPLAY;
        EGLSurface surface = EGL_NO_SURFACE;
        EGLContext context = EGL_NO_CONTEXT;
        EGLint width = 0;
        EGLint height = 0;

        ~SceneWindow() {
            if (display == EGL_NO_DISPLAY) return;
            Egl::MakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (context != EGL_NO_CONTEXT) Egl::DestroyContext(display, context);
            if (surface != EGL_NO_SURFACE) Egl::DestroySurface(display, surface);
            Egl::Terminate(display);
        }

        void Open(ANativeWindow* window, bool vsync) {
            display = Egl::GetDisplay(EGL_DEFAULT_DISPLAY);
            if (display == EGL_NO_DISPLAY || !Egl::Initialize(display, nullptr, nullptr)) {
                throw MobileGL::RuntimeError("eglInitialize failed");
            }
            const EGLint configAttributes[] = {
                EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
            EGLConfig config = nullptr;
            EGLint count = 0;
            if (!Egl::ChooseConfig(display, configAttributes, &config, 1, &count) || count == 0) {
                throw MobileGL::RuntimeError("No EGL window config");
            }
            const EGLint contextAttributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
            context = Egl::CreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
            surface = Egl::CreateWindowSurface(display, config, window, nullptr);
            if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE ||
                !Egl::MakeCurrent(display, surface, surface, context)) {
                throw MobileGL::RuntimeError("Could not bind EGL window context");
            }
            width = ANativeWindow_getWidth(window);
            height = ANativeWindow_getHeight(window);
            if (width < 1 || height < 1) throw MobileGL::RuntimeError("Surface has no size");
            if (!Egl::SwapInterval(display, vsync ? 1 : 0)) {
                throw MobileGL::RuntimeError("eglSwapInterval failed");
            }
        }
    };

    GLuint CompileShader(GLenum kind, const std::string& source) {
        const GLuint shader = Gl::CreateShader(kind);
        const char* sources[] = {source.c_str()};
        Gl::ShaderSource(shader, 1, sources, nullptr);
        Gl::CompileShader(shader);
        GLint compiled = GL_FALSE;
        Gl::GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (!compiled) {
            char log[512]{};
            Gl::GetShaderInfoLog(shader, sizeof log, nullptr, log);
            throw MobileGL::RuntimeError(std::string("Shader compile failed: ") + log);
        }
        return shader;
    }

    GLuint LinkProgram(std::initializer_list<GLuint> shaders) {
        const GLuint program = Gl::CreateProgram();
        for (const auto shader : shaders)
            Gl::AttachShader(program, shader);
        Gl::BindAttribLocation(program, 0, "aPosition");
        Gl::LinkProgram(program);
        for (const auto shader : shaders)
            Gl::DeleteShader(shader);
        GLint linked = GL_FALSE;
        Gl::GetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            char log[512]{};
            Gl::GetProgramInfoLog(program, sizeof log, nullptr, log);
            throw MobileGL::RuntimeError(std::string("Program link failed: ") + log);
        }
        return program;
    }

    GLuint BuildProgram(const std::string& version, const std::string& fragment, const char* main) {
        const GLuint vertex = CompileShader(GL_VERTEX_SHADER, version + kVertex);
        const GLuint pixel = CompileShader(GL_FRAGMENT_SHADER, version + kFragmentInputs + fragment + main);
        return LinkProgram({vertex, pixel});
    }

    struct OceanHdrPasses {
        static constexpr int WaveSize = 256;
        GLuint spectrumProgram = 0;
        GLuint synthesisProgram = 0;
        GLuint waterProgram = 0;
        GLuint postProgram = 0;
        GLuint spectrumBuffer = 0;
        GLuint waveImage = 0;
        GLuint hdrImage = 0;
        GLuint hdrTarget = 0;
        GLint spectrumTime = -1;
        GLint waterTime = -1;

        void Setup(const SceneWindow& egl) {
            GLint major = 0;
            GLint minor = 0;
            Gl::GetIntegerv(GL_MAJOR_VERSION, &major);
            Gl::GetIntegerv(GL_MINOR_VERSION, &minor);
            if (major < 4 || (major == 4 && minor < 5)) {
                throw MobileGL::RuntimeError("Ocean Sunrise requires desktop GL 4.5");
            }
            const std::string version = "#version 450 core\n";
            spectrumProgram = LinkProgram({CompileShader(GL_COMPUTE_SHADER, version + kOceanSpectrum)});
            synthesisProgram = LinkProgram({CompileShader(GL_COMPUTE_SHADER, version + kOceanSynthesis)});
            waterProgram =
                BuildProgram(version, std::string("#define MOBILEGL_OCEAN_HDR\n") + kOceanSunrise, kOceanHdrMain);
            postProgram = BuildProgram(version, "", kOceanPost);
            spectrumTime = Gl::GetUniformLocation(spectrumProgram, "uTime");
            waterTime = Gl::GetUniformLocation(waterProgram, "uTime");

            Gl::CreateBuffers(1, &spectrumBuffer);
            Gl::NamedBufferStorage(spectrumBuffer, 24 * 4 * sizeof(float), nullptr, 0);
            Gl::BindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, spectrumBuffer);
            Gl::CreateTextures(GL_TEXTURE_2D, 1, &waveImage);
            Gl::TextureStorage2D(waveImage, 1, GL_RGBA32F, WaveSize, WaveSize);
            Gl::TextureParameteri(waveImage, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            Gl::TextureParameteri(waveImage, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

            Gl::CreateTextures(GL_TEXTURE_2D, 1, &hdrImage);
            Gl::TextureStorage2D(hdrImage, 1, GL_RGBA16F, egl.width, egl.height);
            Gl::TextureParameteri(hdrImage, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            Gl::TextureParameteri(hdrImage, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            Gl::TextureParameteri(hdrImage, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            Gl::TextureParameteri(hdrImage, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            Gl::CreateFramebuffers(1, &hdrTarget);
            Gl::NamedFramebufferTexture(hdrTarget, GL_COLOR_ATTACHMENT0, hdrImage, 0);
            if (Gl::CheckNamedFramebufferStatus(hdrTarget, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                throw MobileGL::RuntimeError("RGBA16F framebuffer unavailable");
            }
            Gl::UseProgram(waterProgram);
            Gl::Uniform2f(Gl::GetUniformLocation(waterProgram, "uExtent"), egl.width, egl.height);
            Gl::Uniform1i(Gl::GetUniformLocation(waterProgram, "uCapillaryWaves"), 0);
            Gl::UseProgram(postProgram);
            Gl::Uniform2f(Gl::GetUniformLocation(postProgram, "uExtent"), egl.width, egl.height);
            Gl::Uniform1i(Gl::GetUniformLocation(postProgram, "uRadiance"), 1);
            if (Gl::GetError() != GL_NO_ERROR) throw MobileGL::RuntimeError("Ocean GL 4.5 setup failed");
        }

        void Draw(float time) const {
            Gl::UseProgram(spectrumProgram);
            Gl::Uniform1f(spectrumTime, time + 4.0f);
            Gl::DispatchCompute(1, 1, 1);
            Gl::MemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

            Gl::UseProgram(synthesisProgram);
            Gl::BindImageTexture(0, waveImage, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
            Gl::DispatchCompute(WaveSize / 8, WaveSize / 8, 1);
            Gl::MemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);

            Gl::BindFramebuffer(GL_FRAMEBUFFER, hdrTarget);
            Gl::UseProgram(waterProgram);
            Gl::BindTextureUnit(0, waveImage);
            Gl::Uniform1f(waterTime, time);
            Gl::DrawArrays(GL_TRIANGLES, 0, 3);

            Gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
            Gl::UseProgram(postProgram);
            Gl::BindTextureUnit(1, hdrImage);
            Gl::DrawArrays(GL_TRIANGLES, 0, 3);
        }
    };

    struct SceneCancellation {
        JNIEnv* env;
        jobject flag;
        jmethodID get;

        bool Requested() const { return env->CallBooleanMethod(flag, get) == JNI_TRUE; }
    };

    std::string RunScene(const Scene& scene, ANativeWindow* window, bool vsync, const SceneCancellation& cancellation) {
        if (cancellation.Requested()) return Error("Canceled");
        SceneWindow egl;
        egl.Open(window, vsync);
        const auto* renderer = reinterpret_cast<const char*>(Gl::GetString(GL_RENDERER));
        const auto* version = reinterpret_cast<const char*>(Gl::GetString(GL_VERSION));
        const auto rendererName = JsonString(renderer ? renderer : "Unknown renderer");
        const bool oceanHdr = scene.kind == SceneKind::OceanHdr;
        OceanHdrPasses ocean;
        GLuint program = 0;
        GLint timeUniform = -1;
        if (oceanHdr) {
            ocean.Setup(egl);
        } else {
            const bool es = version && std::string_view(version).starts_with("OpenGL ES");
            program = BuildProgram(es ? "#version 300 es\nprecision highp float;\n" : "#version 330 core\n",
                                   scene.fragment, kFragmentMain);
            Gl::UseProgram(program);
            Gl::Uniform2f(Gl::GetUniformLocation(program, "uExtent"), egl.width, egl.height);
            timeUniform = Gl::GetUniformLocation(program, "uTime");
        }
        constexpr GLfloat triangle[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
        GLuint vao = 0;
        GLuint vbo = 0;
        Gl::GenVertexArrays(1, &vao);
        Gl::BindVertexArray(vao);
        Gl::GenBuffers(1, &vbo);
        Gl::BindBuffer(GL_ARRAY_BUFFER, vbo);
        Gl::BufferData(GL_ARRAY_BUFFER, sizeof triangle, triangle, GL_STATIC_DRAW);
        Gl::VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        Gl::EnableVertexAttribArray(0);
        Gl::Viewport(0, 0, egl.width, egl.height);

        const auto start = Clock::now();
        const auto draw = [&] {
            const float time = std::chrono::duration<float>(Clock::now() - start).count();
            if (oceanHdr) {
                ocean.Draw(time);
            } else {
                Gl::Uniform1f(timeUniform, time);
                if (scene.kind == SceneKind::ApiChurn) IssueRedundantCalls(program, vao, vbo, timeUniform, time);
                Gl::DrawArrays(GL_TRIANGLES, 0, 3);
            }
            if (!Egl::SwapBuffers(egl.display, egl.surface)) {
                throw MobileGL::RuntimeError("eglSwapBuffers failed");
            }
        };
        for (int i = 0; i < 8; ++i) {
            if (cancellation.Requested()) return Error("Canceled");
            draw();
        }

        std::vector<double> frameTimes;
        const auto sampleStart = Clock::now();
        auto end = sampleStart;
        do {
            if (cancellation.Requested()) return Error("Canceled");
            const auto begin = end;
            draw();
            end = Clock::now();
            frameTimes.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
        } while (end - sampleStart < std::chrono::seconds(5));

        const GLenum glError = Gl::GetError();
        std::sort(frameTimes.begin(), frameTimes.end());
        const auto count = frameTimes.size();
        const double seconds = std::chrono::duration<double>(end - sampleStart).count();
        std::string report = "{\"renderer\":" + rendererName + ",\"frames\":" + std::to_string(count) +
                             ",\"fps\":" + std::to_string(count / seconds) +
                             ",\"medianFrameMs\":" + std::to_string(frameTimes[count / 2]) +
                             ",\"p95FrameMs\":" + std::to_string(frameTimes[(count * 95 + 99) / 100 - 1]) +
                             ",\"glError\":" + std::to_string(glError);
        if (scene.kind == SceneKind::ApiChurn) {
            report += ",\"redundantCallsPerFrame\":" + std::to_string(kRedundantCallsPerFrame);
        }
        return report + "}";
    }
} // namespace

extern "C" JNIEXPORT jstring JNICALL Java_top_mobilegl_plugin_TestActivity_nativeSampleCatalog(JNIEnv* env, jclass) {
    std::string catalog = "[";
    for (const auto& scene : kScenes) {
        if (catalog.size() > 1) catalog += ',';
        catalog += JsonString(scene.title);
    }
    catalog += ']';
    return env->NewStringUTF(catalog.c_str());
}

extern "C" JNIEXPORT jstring JNICALL Java_top_mobilegl_plugin_TestService_nativeRunSample(
    JNIEnv* env, jclass, jstring sample, jobject surface, jboolean vsync, jobject canceled) {
    const auto flagType = env->GetObjectClass(canceled);
    const auto get = env->GetMethodID(flagType, "get", "()Z");
    env->DeleteLocalRef(flagType);
    if (!get) return nullptr;
    const SceneCancellation cancellation{env, canceled, get};
    std::unique_ptr<ANativeWindow, decltype(&ANativeWindow_release)> window(
        surface ? ANativeWindow_fromSurface(env, surface) : nullptr, ANativeWindow_release);
    if (!window) return env->NewStringUTF("{\"error\":\"Surface unavailable\"}");
    const char* chars = env->GetStringUTFChars(sample, nullptr);
    if (!chars) return nullptr;
    const std::string selected(chars);
    env->ReleaseStringUTFChars(sample, chars);

    std::string result = Error("Unknown scene");
    try {
        for (const auto& scene : kScenes) {
            if (selected == scene.title) {
                result = RunScene(scene, window.get(), vsync == JNI_TRUE, cancellation);
                break;
            }
        }
    }
    catch (const std::exception& error) {
        result = Error(error.what());
    }
    catch (...) {
        result = Error("Native rendering failed");
    }
    return env->NewStringUTF(result.c_str());
}

#endif
