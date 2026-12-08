// MobileGL - MobileGL/MG_Test/BackendLoader/BackendLoaderTest.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include <gtest/gtest.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <algorithm>

#include <Init.h>
#include <MG_Backend/DirectGLES/BackendObject_DirectGLES.h>
#include <MG_Backend/DirectVulkan/BackendObject_DirectVulkan.h>
#include <MG_Util/BackendLoaders/OpenGL/Loader.h>
#include <MG_Util/SelfTest/DriverBugProbes.h>
#include <MG_Util/SelfTest/IndirectBaseInstanceProbe.h>
#include <MG_Util/SelfTest/TextureBufferRangeProbe.h>

// ProbeIndirectBaseInstance is driven against a fake GLES driver: a GLESFunctionsTable
// populated with captureless lambdas backed by the file-scope state below (buffer stores,
// bound targets, always-succeeding compile/link). Each test configures what the fake's
// indirect draws do with the command's baseInstance word: ignore it, shift the instanced
// fetch by it, add it to gl_InstanceID, or fail.
namespace {
    struct FakeDriverState {
        // What each of the located-interface-block probe's draws reads back, in the order the
        // probe makes them: unlocated control, located subject, located vertex-to-fragment
        // control. Empty means "conforming driver" - every read returns the payload - which is
        // what keeps this probe invisible to every other test in this file.
        std::vector<bool> ioBlockPayloadArrives;
        std::size_t ioBlockReads = 0;
        std::size_t ioBlockDraws = 0;
        // Behavior knobs, configured per test before running the probe.
        GLint maxVertexSsboBlocks = 4;
        // GL_MAX_COMPUTE_WORK_GROUP_COUNT / _SIZE per axis, answered through glGetIntegeri_v.
        // Above the GL minimums and distinct per axis, so a loader that left an initializer in
        // place or copied one axis into another is caught.
        GLint maxComputeWorkGroupCount[3] = {70001, 70002, 70003};
        GLint maxComputeWorkGroupSize[3] = {1500, 1501, 100};
        GLint glesMajorVersion = 3;
        GLint glesMinorVersion = 1;
        GLint maxVertexImageUniforms = 2;
        GLint maxGeometryImageUniforms = 3;
        GLint maxTessControlImageUniforms = 6;
        GLint maxTessEvaluationImageUniforms = 7;
        GLint maxFragmentImageUniforms = 4;
        GLint maxComputeImageUniforms = 5;
        bool maxGeometryImageUniformsQueried = false;
        // Per-stage GL_MAX_*_SHADER_STORAGE_BLOCKS. The vertex and fragment pnames are ES 3.1,
        // but the tessellation and geometry ones only exist from ES 3.2 on, so asking for them
        // on an older context raises GL_INVALID_ENUM - the same shape as the buffer-texture and
        // anisotropy probes. The "queried" flags are what pin that gating; the "raises error"
        // knob is what pins the drain.
        GLint maxTessControlSsboBlocks = 6;
        GLint maxTessEvaluationSsboBlocks = 7;
        GLint maxGeometrySsboBlocks = 8;
        GLint maxFragmentSsboBlocks = 9;
        bool tessAndGeometrySsboBlocksQueried = false;
        bool perStageSsboBlockQueryRaisesError = false;
        // GL_MAX_CLIP_DISTANCES. Not ES core in any version - it exists only as
        // GL_MAX_CLIP_DISTANCES_EXT under GL_EXT_clip_cull_distance - so asking a driver without
        // the extension raises GL_INVALID_ENUM and leaves the out-param untouched. The "queried"
        // flag is what pins the gating; the "raises error" knob is what pins the drain.
        GLint maxClipDistances = 8;
        bool maxClipDistancesQueried = false;
        bool clipDistanceQueryRaisesError = false;
        // GL_MAX_VIEWPORTS / GL_VIEWPORT_SUBPIXEL_BITS / GL_VIEWPORT_BOUNDS_RANGE are
        // GL_OES_viewport_array state and, like the clip-distance pname, exist nowhere in ES core.
        GLint maxViewports = 32;
        GLint viewportSubpixelBits = 8;
        bool viewportArrayLimitsQueried = false;
        // GL_LAYER_PROVOKING_VERTEX is ES 3.2 core; GL_VIEWPORT_INDEX_PROVOKING_VERTEX comes with
        // GL_OES_viewport_array. Both must go unasked where they do not exist, and a driver answer
        // outside the four legal conventions must not be forwarded as one.
        GLint layerProvokingVertex = GL_FIRST_VERTEX_CONVENTION;
        GLint viewportIndexProvokingVertex = GL_LAST_VERTEX_CONVENTION;
        bool layerProvokingVertexQueried = false;
        // A driver rejecting one of the UNCONDITIONAL probes. GL_SMOOTH_LINE_WIDTH_RANGE is the
        // realistic one - it is desktop-only state that every GLES driver refuses - and it stands
        // in for the whole run: whatever it leaves behind must not reach the application.
        bool smoothLineWidthQueryRaisesError = false;
        // What the driver answers for the four multisample ceilings. Zero is the value that has
        // to be floored away: the frontend would otherwise advertise a sample count it rejects.
        GLint multisampleCeiling = 4;
        GLfloat minFragmentInterpolationOffset = -0.75f;
        GLfloat maxFragmentInterpolationOffset = 0.625f;
        GLint fragmentInterpolationOffsetBits = 6;
        bool fragmentInterpolationLimitsQueried = false;
        bool fragmentInterpolationQueryRaisesError = false;
        // The indirect draw adds the command's baseInstance word to gl_InstanceID, as Mali and
        // ANGLE-on-Vulkan do.
        bool drawLeaksBaseInstanceWord = false;
        // Which element of the divisor'd attribute the indirect draws fetch: instance 0's, the
        // one at the command's baseInstance, or one neither behavior explains.
        enum class InstancedFetch {
            Unshifted,
            Shifted,
            Unexplained
        };
        InstancedFetch instancedFetch = InstancedFetch::Unshifted;
        GLuint instancedAttributeBuffer = 0; // GL_ARRAY_BUFFER binding captured by glVertexAttribIPointer
        GLenum errorRaisedByDraw = GL_NO_ERROR;
        // The indirect draw rasterizes nothing, so the probe's target keeps its cleared color.
        bool indirectDrawWritesNoFragment = false;
        // The color the last indirect draw left in the probe's 1x1 target, until it is read
        // back or cleared: the fetched attribute element, gl_InstanceID, 0, and alpha 255.
        unsigned char indirectPixel[4] = {0, 0, 0, 0};
        bool indirectPixelPending = false;
        // GL_MAX_VIEWS_OVR, a GL_OVR_multiview pname.
        GLint maxViews = 4;

        GLenum pendingError = GL_NO_ERROR;
        std::vector<std::string> extensions;

        // GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT the fake reports, and whether it was ever asked:
        // querying it on a driver without the extension would raise GL_INVALID_ENUM.
        GLfloat maxTextureMaxAnisotropy = 16.0f;
        bool maxTextureMaxAnisotropyQueried = false;

        // Buffer textures. GL_MAX_TEXTURE_BUFFER_SIZE is only a legal pname once they exist, so
        // asking on a driver without them raises GL_INVALID_ENUM - the same shape as the
        // anisotropy probe above. The three entry-point knobs are separate because the
        // unsuffixed name is the ES 3.2 CORE spelling while an EXT/OES driver exports the
        // suffixed one: a resolver that only looks for the core name declares every extension
        // driver unsupported, which is exactly the bug these knobs exist to pin.
        GLint maxTextureBufferSize = 131072;
        bool maxTextureBufferSizeQueried = false;
        bool textureBufferSizeQueryRaisesError = false;
        bool hasCoreTexBufferEntryPoint = true;
        bool hasExtTexBufferEntryPoint = false;
        bool hasOesTexBufferEntryPoint = false;

        GLuint nextBufferId = 1;
        GLuint nextShaderId = 1;
        GLuint nextProgramId = 1;
        GLuint nextVertexArrayId = 1;
        GLuint nextFramebufferId = 1;
        GLuint nextRenderbufferId = 1;

        std::map<GLuint, std::vector<unsigned char>> bufferStores; // buffer id -> data store
        std::map<GLenum, GLuint> boundBuffers;                     // target -> buffer id
        std::map<GLuint, GLuint> boundSsboBases;                   // SSBO binding index -> buffer id

        int createdShaders = 0;
        int createdPrograms = 0;
        int createdBuffers = 0;
        int createdVertexArrays = 0;
        int createdFramebuffers = 0;
        int createdRenderbuffers = 0;
        int aliveShaders = 0;
        int alivePrograms = 0;
        int aliveBuffers = 0;
        int aliveVertexArrays = 0;
        int aliveFramebuffers = 0;
        int aliveRenderbuffers = 0;

        bool drawIssued = false;
    };

    FakeDriverState g_fake;

    void ResetFakeDriver() {
        g_fake = FakeDriverState{};
    }

    std::vector<unsigned char>* StoreOfBufferBoundTo(GLenum target) {
        const auto boundIt = g_fake.boundBuffers.find(target);
        if (boundIt == g_fake.boundBuffers.end() || boundIt->second == 0) {
            return nullptr;
        }
        const auto storeIt = g_fake.bufferStores.find(boundIt->second);
        return storeIt != g_fake.bufferStores.end() ? &storeIt->second : nullptr;
    }

    // One indirect draw of the fake driver; baseInstanceOffset is the byte offset of the
    // command's baseInstance word in the bound GL_DRAW_INDIRECT_BUFFER.
    void FakeIndirectDraw(std::uintptr_t baseInstanceOffset) {
        g_fake.drawIssued = true;
        GLuint baseInstance = 0;
        if (const auto* command = StoreOfBufferBoundTo(GL_DRAW_INDIRECT_BUFFER);
            command != nullptr && command->size() >= baseInstanceOffset + sizeof(baseInstance)) {
            std::memcpy(&baseInstance, command->data() + baseInstanceOffset, sizeof(baseInstance));
        }
        using InstancedFetch = FakeDriverState::InstancedFetch;
        const std::size_t element = g_fake.instancedFetch == InstancedFetch::Shifted       ? baseInstance
                                    : g_fake.instancedFetch == InstancedFetch::Unexplained ? baseInstance + 1
                                                                                           : 0;
        GLint fetched = 0;
        const auto storeIt = g_fake.bufferStores.find(g_fake.instancedAttributeBuffer);
        if (storeIt != g_fake.bufferStores.end() && storeIt->second.size() >= (element + 1) * sizeof(GLint)) {
            std::memcpy(&fetched, storeIt->second.data() + element * sizeof(GLint), sizeof(fetched));
        }
        if (g_fake.errorRaisedByDraw != GL_NO_ERROR) {
            g_fake.pendingError = g_fake.errorRaisedByDraw;
            return;
        }
        const bool wrote = !g_fake.indirectDrawWritesNoFragment;
        g_fake.indirectPixel[0] = wrote ? static_cast<unsigned char>(fetched) : 0x00;
        g_fake.indirectPixel[1] =
            wrote && g_fake.drawLeaksBaseInstanceWord ? static_cast<unsigned char>(baseInstance) : 0x00;
        g_fake.indirectPixel[2] = 0x00;
        g_fake.indirectPixel[3] = wrote ? 0xff : 0x00;
        g_fake.indirectPixelPending = true;
    }

    // What glReadPixels returns for the indirect baseInstance probe's target: the color its last
    // draw wrote, or the cleared color when that draw wrote none. False when no such draw is
    // pending, which is every other probe's read.
    bool ReadIndirectProbePixel(unsigned char* out) {
        if (!g_fake.indirectPixelPending) return false;
        std::memcpy(out, g_fake.indirectPixel, sizeof(g_fake.indirectPixel));
        g_fake.indirectPixelPending = false;
        return true;
    }

    MobileGL::MG_External::GLESFunctionsTable MakeFakeGLESFunctions() {
        MobileGL::MG_External::GLESFunctionsTable funcs{};

        funcs.glGetIntegerv = [](GLenum pname, GLint* data) {
            switch (pname) {
            case GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS:
                if (g_fake.perStageSsboBlockQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    *data = g_fake.maxVertexSsboBlocks;
                }
                break;
            case GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS:
                if (g_fake.perStageSsboBlockQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    *data = g_fake.maxFragmentSsboBlocks;
                }
                break;
            case GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS:
                g_fake.tessAndGeometrySsboBlocksQueried = true;
                *data = g_fake.maxTessControlSsboBlocks;
                break;
            case GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS:
                g_fake.tessAndGeometrySsboBlocksQueried = true;
                *data = g_fake.maxTessEvaluationSsboBlocks;
                break;
            case GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS:
                g_fake.tessAndGeometrySsboBlocksQueried = true;
                *data = g_fake.maxGeometrySsboBlocks;
                break;
            case GL_MAX_VERTEX_IMAGE_UNIFORMS:
                *data = g_fake.maxVertexImageUniforms;
                break;
            case GL_MAX_GEOMETRY_IMAGE_UNIFORMS:
                g_fake.maxGeometryImageUniformsQueried = true;
                *data = g_fake.maxGeometryImageUniforms;
                break;
            case GL_MAX_TESS_CONTROL_IMAGE_UNIFORMS:
                g_fake.maxGeometryImageUniformsQueried = true;
                *data = g_fake.maxTessControlImageUniforms;
                break;
            case GL_MAX_TESS_EVALUATION_IMAGE_UNIFORMS:
                g_fake.maxGeometryImageUniformsQueried = true;
                *data = g_fake.maxTessEvaluationImageUniforms;
                break;
            case GL_MAX_FRAGMENT_IMAGE_UNIFORMS:
                *data = g_fake.maxFragmentImageUniforms;
                break;
            case GL_MAX_COMPUTE_IMAGE_UNIFORMS:
                *data = g_fake.maxComputeImageUniforms;
                break;
            case GL_MAX_CLIP_DISTANCES:
                g_fake.maxClipDistancesQueried = true;
                if (g_fake.clipDistanceQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    *data = g_fake.maxClipDistances;
                }
                break;
            case GL_MAX_VIEWPORTS:
                g_fake.viewportArrayLimitsQueried = true;
                *data = g_fake.maxViewports;
                break;
            case GL_VIEWPORT_SUBPIXEL_BITS:
                g_fake.viewportArrayLimitsQueried = true;
                *data = g_fake.viewportSubpixelBits;
                break;
            case GL_VIEWPORT_INDEX_PROVOKING_VERTEX:
                g_fake.viewportArrayLimitsQueried = true;
                *data = g_fake.viewportIndexProvokingVertex;
                break;
            case GL_LAYER_PROVOKING_VERTEX:
                g_fake.layerProvokingVertexQueried = true;
                *data = g_fake.layerProvokingVertex;
                break;
            case GL_MAX_COLOR_TEXTURE_SAMPLES:
            case GL_MAX_DEPTH_TEXTURE_SAMPLES:
            case GL_MAX_FRAMEBUFFER_SAMPLES:
            case GL_MAX_INTEGER_SAMPLES:
            case GL_MAX_SAMPLES:
                *data = g_fake.multisampleCeiling;
                break;
            case GL_FRAGMENT_INTERPOLATION_OFFSET_BITS:
                g_fake.fragmentInterpolationLimitsQueried = true;
                if (g_fake.fragmentInterpolationQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    *data = g_fake.fragmentInterpolationOffsetBits;
                }
                break;
            case GL_MAX_TEXTURE_BUFFER_SIZE:
                g_fake.maxTextureBufferSizeQueried = true;
                if (g_fake.textureBufferSizeQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    *data = g_fake.maxTextureBufferSize;
                }
                break;
            // FillInGLESCapabilities reads the context version before running the
            // baseInstance probe, which requires ES >= 3.1.
            case GL_MAJOR_VERSION:
                *data = g_fake.glesMajorVersion;
                break;
            case GL_MINOR_VERSION:
                *data = g_fake.glesMinorVersion;
                break;
            case GL_NUM_EXTENSIONS:
                *data = static_cast<GLint>(g_fake.extensions.size());
                break;
            case GL_MAX_VIEWS_OVR:
                *data = g_fake.maxViews;
                break;
            default:
                // Leave the caller's defaults for every other capability query.
                break;
            }
        };
        funcs.glGetError = []() -> GLenum {
            const GLenum error = g_fake.pendingError;
            g_fake.pendingError = GL_NO_ERROR;
            return error;
        };

        // String and float queries used by FillInGLESCapabilities.
        funcs.glGetString = [](GLenum name) -> const GLubyte* {
            switch (name) {
            case GL_VENDOR:
                return reinterpret_cast<const GLubyte*>("MobileGL Fake Vendor");
            case GL_RENDERER:
                return reinterpret_cast<const GLubyte*>("MobileGL Fake Renderer");
            case GL_VERSION:
                return reinterpret_cast<const GLubyte*>("OpenGL ES 3.1 (MobileGL fake)");
            case GL_SHADING_LANGUAGE_VERSION:
                return reinterpret_cast<const GLubyte*>("OpenGL ES GLSL ES 3.10 (MobileGL fake)");
            default:
                return reinterpret_cast<const GLubyte*>("");
            }
        };
        funcs.glGetStringi = [](GLenum name, GLuint index) -> const GLubyte* {
            if (name != GL_EXTENSIONS || index >= g_fake.extensions.size()) return nullptr;
            return reinterpret_cast<const GLubyte*>(g_fake.extensions[index].c_str());
        };
        funcs.glGetFloatv = [](GLenum pname, GLfloat* data) {
            switch (pname) {
            case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT:
                g_fake.maxTextureMaxAnisotropyQueried = true;
                data[0] = g_fake.maxTextureMaxAnisotropy;
                break;
            case GL_MIN_FRAGMENT_INTERPOLATION_OFFSET:
                g_fake.fragmentInterpolationLimitsQueried = true;
                if (g_fake.fragmentInterpolationQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    data[0] = g_fake.minFragmentInterpolationOffset;
                }
                break;
            case GL_MAX_FRAGMENT_INTERPOLATION_OFFSET:
                g_fake.fragmentInterpolationLimitsQueried = true;
                if (g_fake.fragmentInterpolationQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    data[0] = g_fake.maxFragmentInterpolationOffset;
                }
                break;
            case GL_SMOOTH_LINE_WIDTH_RANGE:
                if (g_fake.smoothLineWidthQueryRaisesError) {
                    g_fake.pendingError = GL_INVALID_ENUM;
                } else {
                    data[0] = 0.0f;
                    data[1] = 0.0f;
                }
                break;
            case GL_VIEWPORT_BOUNDS_RANGE:
                g_fake.viewportArrayLimitsQueried = true;
                data[0] = 0.0f;
                data[1] = 0.0f;
                break;
            // Two-component range queries.
            case GL_ALIASED_LINE_WIDTH_RANGE:
            case GL_ALIASED_POINT_SIZE_RANGE:
                data[0] = 0.0f;
                data[1] = 0.0f;
                break;
            default:
                data[0] = 0.0f;
                break;
            }
        };

        // Shader and program objects: compile/link always succeed.
        funcs.glCreateShader = [](GLenum) -> GLuint {
            ++g_fake.createdShaders;
            ++g_fake.aliveShaders;
            return g_fake.nextShaderId++;
        };
        funcs.glShaderSource = [](GLuint, GLsizei, const GLchar* const*, const GLint*) {};
        funcs.glCompileShader = [](GLuint) {};
        funcs.glGetShaderiv = [](GLuint, GLenum pname, GLint* params) {
            if (pname == GL_COMPILE_STATUS) {
                *params = GL_TRUE;
            }
        };
        funcs.glDeleteShader = [](GLuint shader) {
            if (shader != 0) {
                --g_fake.aliveShaders;
            }
        };
        funcs.glCreateProgram = []() -> GLuint {
            ++g_fake.createdPrograms;
            ++g_fake.alivePrograms;
            return g_fake.nextProgramId++;
        };
        funcs.glAttachShader = [](GLuint, GLuint) {};
        funcs.glLinkProgram = [](GLuint) {};
        funcs.glGetProgramiv = [](GLuint, GLenum pname, GLint* params) {
            if (pname == GL_LINK_STATUS) {
                *params = GL_TRUE;
            }
        };
        funcs.glDeleteProgram = [](GLuint program) {
            if (program != 0) {
                --g_fake.alivePrograms;
            }
        };
        funcs.glUseProgram = [](GLuint) {};

        // Buffer objects with byte-accurate data stores.
        funcs.glGenBuffers = [](GLsizei n, GLuint* buffers) {
            for (GLsizei i = 0; i < n; ++i) {
                buffers[i] = g_fake.nextBufferId++;
                ++g_fake.createdBuffers;
                ++g_fake.aliveBuffers;
            }
        };
        funcs.glBindBuffer = [](GLenum target, GLuint buffer) { g_fake.boundBuffers[target] = buffer; };
        funcs.glBufferData = [](GLenum target, GLsizeiptr size, const void* data, GLenum) {
            const GLuint bound = g_fake.boundBuffers[target];
            if (bound == 0) {
                return;
            }
            auto& store = g_fake.bufferStores[bound];
            store.assign((std::size_t)size, 0);
            if (data != nullptr && size > 0) {
                std::memcpy(store.data(), data, (std::size_t)size);
            }
        };
        funcs.glBindBufferBase = [](GLenum target, GLuint index, GLuint buffer) {
            if (target == GL_SHADER_STORAGE_BUFFER) {
                g_fake.boundSsboBases[index] = buffer;
            }
        };
        funcs.glDeleteBuffers = [](GLsizei n, const GLuint* buffers) {
            for (GLsizei i = 0; i < n; ++i) {
                if (buffers[i] != 0) {
                    --g_fake.aliveBuffers;
                    g_fake.bufferStores.erase(buffers[i]);
                }
            }
        };
        funcs.glMapBufferRange = [](GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield) -> void* {
            auto* store = StoreOfBufferBoundTo(target);
            if (store == nullptr || offset < 0 || (std::size_t)(offset + length) > store->size()) {
                return nullptr;
            }
            return store->data() + offset;
        };
        funcs.glUnmapBuffer = [](GLenum) -> GLboolean { return GL_TRUE; };

        // Vertex array objects.
        funcs.glGenVertexArrays = [](GLsizei n, GLuint* arrays) {
            for (GLsizei i = 0; i < n; ++i) {
                arrays[i] = g_fake.nextVertexArrayId++;
                ++g_fake.createdVertexArrays;
                ++g_fake.aliveVertexArrays;
            }
        };
        funcs.glBindVertexArray = [](GLuint) {};
        funcs.glDeleteVertexArrays = [](GLsizei n, const GLuint* arrays) {
            for (GLsizei i = 0; i < n; ++i) {
                if (arrays[i] != 0) {
                    --g_fake.aliveVertexArrays;
                }
            }
        };

        // Framebuffer/renderbuffer objects for the probe's 1x1 draw target.
        funcs.glGenFramebuffers = [](GLsizei n, GLuint* framebuffers) {
            for (GLsizei i = 0; i < n; ++i) {
                framebuffers[i] = g_fake.nextFramebufferId++;
                ++g_fake.createdFramebuffers;
                ++g_fake.aliveFramebuffers;
            }
        };
        funcs.glGenRenderbuffers = [](GLsizei n, GLuint* renderbuffers) {
            for (GLsizei i = 0; i < n; ++i) {
                renderbuffers[i] = g_fake.nextRenderbufferId++;
                ++g_fake.createdRenderbuffers;
                ++g_fake.aliveRenderbuffers;
            }
        };
        funcs.glBindFramebuffer = [](GLenum, GLuint) {};
        funcs.glBindRenderbuffer = [](GLenum, GLuint) {};
        // ---- what the located-interface-block probe draws with -------------------------
        // Enough of a rasterizer for ProbeLocatedIoBlocksLosePayload to reach a verdict: it
        // builds three programs, draws each to a 1x1 target and reads the pixel back, and the
        // fake decides what each read returns. Default behavior is a CONFORMING driver, so
        // every test that predates this one sees the probe reach "not affected" and no
        // capability it asserts on moves.
        funcs.glCheckFramebufferStatus = [](GLenum) -> GLenum { return GL_FRAMEBUFFER_COMPLETE; };
        funcs.glViewport = [](GLint, GLint, GLsizei, GLsizei) {};
        funcs.glClearColor = [](GLfloat, GLfloat, GLfloat, GLfloat) {};
        funcs.glClear = [](GLbitfield) {};
        funcs.glPixelStorei = [](GLenum, GLint) {};
        funcs.glColorMask = [](GLboolean, GLboolean, GLboolean, GLboolean) {};
        funcs.glIsEnabled = [](GLenum) -> GLboolean { return GL_FALSE; };
        funcs.glGetBooleanv = [](GLenum, GLboolean* data) {
            if (data == nullptr) return;
            for (int i = 0; i < 4; ++i)
                data[i] = GL_TRUE;
        };
        funcs.glGetIntegeri_v = [](GLenum pname, GLuint index, GLint* data) {
            if (data == nullptr) return;
            *data = 0;
            if (index >= 3) return;
            switch (pname) {
            case GL_MAX_COMPUTE_WORK_GROUP_COUNT:
                *data = g_fake.maxComputeWorkGroupCount[index];
                break;
            case GL_MAX_COMPUTE_WORK_GROUP_SIZE:
                *data = g_fake.maxComputeWorkGroupSize[index];
                break;
            default:
                break;
            }
        };
        funcs.glGetProgramInfoLog = [](GLuint, GLsizei bufSize, GLsizei* length, GLchar* infoLog) {
            if (infoLog != nullptr && bufSize > 0) infoLog[0] = '\0';
            if (length != nullptr) *length = 0;
        };
        funcs.glGetShaderInfoLog = [](GLuint, GLsizei bufSize, GLsizei* length, GLchar* infoLog) {
            if (infoLog != nullptr && bufSize > 0) infoLog[0] = '\0';
            if (length != nullptr) *length = 0;
        };
        funcs.glDrawArrays = [](GLenum, GLint, GLsizei) { ++g_fake.ioBlockDraws; };
        // One entry of ioBlockPayloadArrives is consumed per draw, in the order the probe makes
        // them: the unlocated CONTROL, then the located SUBJECT, then the located
        // vertex-to-fragment second control. Past the end of the list the driver is conforming.
        funcs.glReadPixels = [](GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void* pixels) {
            auto* out = static_cast<unsigned char*>(pixels);
            if (out == nullptr || ReadIndirectProbePixel(out)) return;
            const std::size_t index = g_fake.ioBlockReads++;
            const bool arrives =
                index < g_fake.ioBlockPayloadArrives.size() ? g_fake.ioBlockPayloadArrives[index] : true;
            // 0.25 and 0.5 as the probe's vertex stage wrote them; zeroes are what a stage that
            // received nothing reads.
            out[0] = arrives ? 0x40 : 0x00;
            out[1] = arrives ? 0x80 : 0x00;
            out[2] = 0x00;
            out[3] = 0xff;
        };
        funcs.glRenderbufferStorage = [](GLenum, GLenum, GLsizei, GLsizei) {};
        funcs.glFramebufferRenderbuffer = [](GLenum, GLenum, GLenum, GLuint) {};
        funcs.glDeleteFramebuffers = [](GLsizei n, const GLuint* framebuffers) {
            for (GLsizei i = 0; i < n; ++i) {
                if (framebuffers[i] != 0) {
                    --g_fake.aliveFramebuffers;
                }
            }
        };
        funcs.glDeleteRenderbuffers = [](GLsizei n, const GLuint* renderbuffers) {
            for (GLsizei i = 0; i < n; ++i) {
                if (renderbuffers[i] != 0) {
                    --g_fake.aliveRenderbuffers;
                }
            }
        };

        funcs.glEnable = [](GLenum) {};
        funcs.glDisable = [](GLenum) {};
        funcs.glMemoryBarrier = [](GLbitfield) {};

        // Buffer-texture entry points, each present only when its knob says so. A real loader
        // resolves the suffixed names only on a driver whose support is that extension.
        funcs.glTexBuffer =
            g_fake.hasCoreTexBufferEntryPoint
                ? static_cast<MobileGL::MG_External::GLES::glTexBuffer_PTR>([](GLenum, GLenum, GLuint) {})
                : nullptr;
        funcs.glTexBufferEXT =
            g_fake.hasExtTexBufferEntryPoint
                ? static_cast<MobileGL::MG_External::GLES::glTexBufferEXT_PTR>([](GLenum, GLenum, GLuint) {})
                : nullptr;
        funcs.glTexBufferOES =
            g_fake.hasOesTexBufferEntryPoint
                ? static_cast<MobileGL::MG_External::GLES::glTexBufferOES_PTR>([](GLenum, GLenum, GLuint) {})
                : nullptr;

        // The indirect baseInstance probe: its draws leave the fetched attribute element and
        // gl_InstanceID as the color of its 1x1 target (FakeIndirectDraw).
        funcs.glVertexAttribIPointer = [](GLuint, GLint, GLenum, GLsizei, const void*) {
            g_fake.instancedAttributeBuffer = g_fake.boundBuffers[GL_ARRAY_BUFFER];
        };
        funcs.glVertexAttribDivisor = [](GLuint, GLuint) {};
        funcs.glEnableVertexAttribArray = [](GLuint) {};
        funcs.glDrawArraysIndirect = [](GLenum, const void* indirect) {
            FakeIndirectDraw(reinterpret_cast<std::uintptr_t>(indirect) + 12);
        };
        funcs.glDrawElementsIndirect = [](GLenum, GLenum, const void* indirect) {
            FakeIndirectDraw(reinterpret_cast<std::uintptr_t>(indirect) + 16);
        };

        return funcs;
    }

    MobileGL::MG_External::GLESCapabilities MakeEs31Capabilities() {
        MobileGL::MG_External::GLESCapabilities caps;
        caps.GLESVersion = {3, 1, 0};
        // The probe reads its vertex storage-block gate from caps rather than re-querying the
        // driver (FillInGLESCapabilities resolves the per-stage limits before calling it), so a
        // caps struct handed to the probe directly has to carry what the fake reports.
        caps.MaxVertexShaderStorageBlocks = g_fake.maxVertexSsboBlocks;
        return caps;
    }

    void ExpectProbeReleasedAllObjects() {
        EXPECT_GT(g_fake.createdShaders, 0);
        EXPECT_GT(g_fake.createdPrograms, 0);
        EXPECT_GT(g_fake.createdBuffers, 0);
        EXPECT_GT(g_fake.createdVertexArrays, 0);
        EXPECT_EQ(g_fake.aliveShaders, 0);
        EXPECT_EQ(g_fake.alivePrograms, 0);
        EXPECT_EQ(g_fake.aliveBuffers, 0);
        EXPECT_EQ(g_fake.aliveVertexArrays, 0);
        EXPECT_EQ(g_fake.aliveFramebuffers, 0);
        EXPECT_EQ(g_fake.aliveRenderbuffers, 0);
        EXPECT_TRUE(g_fake.bufferStores.empty());
    }
} // namespace

namespace {
    using MobileGL::MG_Util::SelfTest::IndirectBaseInstanceBehavior;
    using MobileGL::MG_Util::SelfTest::ProbeIndirectBaseInstance;
    using InstancedFetch = FakeDriverState::InstancedFetch;

    IndirectBaseInstanceBehavior RunIndirectBaseInstanceProbe() {
        const auto funcs = MakeFakeGLESFunctions();
        return ProbeIndirectBaseInstance(MakeEs31Capabilities(), funcs);
    }
} // namespace

// A driver that ignores the reserved word: nothing to advertise and nothing to correct.
TEST(IndirectBaseInstanceProbe, IgnoringDriverReportsNeither) {
    ResetFakeDriver();

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(behavior.InstanceIdIncludesBase);
    EXPECT_TRUE(g_fake.drawIssued);
    ExpectProbeReleasedAllObjects();
}

// Adreno: the fetch follows baseInstance and gl_InstanceID stays zero-based.
TEST(IndirectBaseInstanceProbe, ShiftingDriverWithZeroBasedInstanceId) {
    ResetFakeDriver();
    g_fake.instancedFetch = InstancedFetch::Shifted;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_TRUE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(behavior.InstanceIdIncludesBase);
    ExpectProbeReleasedAllObjects();
}

// Mali-G1-Ultra: the fetch follows baseInstance, gl_InstanceID includes it, and the vertex stage
// has no storage block. The probe reads through the framebuffer, so that limit must not stop it:
// a skipped probe reads as a driver that ignores the word, and GL_ARB_base_instance is withheld.
TEST(IndirectBaseInstanceProbe, DriverWithoutVertexStorageBlocksIsStillMeasured) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.instancedFetch = InstancedFetch::Shifted;
    g_fake.drawLeaksBaseInstanceWord = true;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_TRUE(behavior.ShiftsInstancedFetch);
    EXPECT_TRUE(behavior.InstanceIdIncludesBase);
    EXPECT_TRUE(g_fake.drawIssued);
    ExpectProbeReleasedAllObjects();
}

TEST(IndirectBaseInstanceProbe, LeakIntoInstanceIdIsReportedWithoutAShift) {
    ResetFakeDriver();
    g_fake.drawLeaksBaseInstanceWord = true;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_TRUE(behavior.InstanceIdIncludesBase);
    ExpectProbeReleasedAllObjects();
}

// A fetched element that is neither instance 0's nor baseInstance's proves nothing about either
// answer, so neither may be recorded.
TEST(IndirectBaseInstanceProbe, UnexplainedFetchIsInconclusive) {
    ResetFakeDriver();
    g_fake.instancedFetch = InstancedFetch::Unexplained;
    g_fake.drawLeaksBaseInstanceWord = true;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(behavior.InstanceIdIncludesBase);
    ExpectProbeReleasedAllObjects();
}

// Even when the driver would shift and leak, a draw that raises a GL error must leave the probe
// inconclusive instead of trusting what is in the target.
TEST(IndirectBaseInstanceProbe, DrawErrorIsInconclusive) {
    ResetFakeDriver();
    g_fake.instancedFetch = InstancedFetch::Shifted;
    g_fake.drawLeaksBaseInstanceWord = true;
    g_fake.errorRaisedByDraw = GL_INVALID_OPERATION;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(behavior.InstanceIdIncludesBase);
    EXPECT_TRUE(g_fake.drawIssued);
    ExpectProbeReleasedAllObjects();
}

// A draw that writes no fragment leaves the cleared color, whose zero would otherwise read as a
// zero-based gl_InstanceID. The alpha the fragment stage writes is what tells them apart.
TEST(IndirectBaseInstanceProbe, DrawThatWritesNoFragmentIsInconclusive) {
    ResetFakeDriver();
    g_fake.instancedFetch = InstancedFetch::Shifted;
    g_fake.drawLeaksBaseInstanceWord = true;
    g_fake.indirectDrawWritesNoFragment = true;

    const IndirectBaseInstanceBehavior behavior = RunIndirectBaseInstanceProbe();

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(behavior.InstanceIdIncludesBase);
    ExpectProbeReleasedAllObjects();
}

TEST(IndirectBaseInstanceProbe, Es30DriverIsNotProbed) {
    ResetFakeDriver();
    g_fake.instancedFetch = InstancedFetch::Shifted;
    const auto funcs = MakeFakeGLESFunctions();
    auto caps = MakeEs31Capabilities();
    caps.GLESVersion = {3, 0, 0};

    const IndirectBaseInstanceBehavior behavior = ProbeIndirectBaseInstance(caps, funcs);

    EXPECT_FALSE(behavior.ShiftsInstancedFetch);
    EXPECT_FALSE(g_fake.drawIssued);
    EXPECT_EQ(g_fake.createdPrograms, 0);
}

// End-to-end through the real capability query: FillInGLESCapabilities must run the probe
// against the driver it was handed and store both answers (the single call site in Loader.cpp).
TEST(IndirectBaseInstanceProbe, FillInCapabilitiesWiresBothAnswers) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.instancedFetch = InstancedFetch::Shifted;
    g_fake.drawLeaksBaseInstanceWord = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities maliLikeCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(maliLikeCaps, funcs));

    EXPECT_TRUE(g_fake.drawIssued);
    EXPECT_TRUE(maliLikeCaps.IndirectDrawBaseInstanceShiftsInstancedFetch);
    EXPECT_TRUE(maliLikeCaps.IndirectDrawInstanceIdIncludesBaseInstance);
    // The surrounding wiring came from the fake driver too.
    EXPECT_EQ(maliLikeCaps.GLESVersion.Major, 3);
    EXPECT_EQ(maliLikeCaps.GLESVersion.Minor, 1);
    EXPECT_EQ(maliLikeCaps.GLESVendorString, "MobileGL Fake Vendor");
    EXPECT_EQ(maliLikeCaps.GLESRendererString, "MobileGL Fake Renderer");
    EXPECT_EQ(maliLikeCaps.GLESVersionString, "OpenGL ES 3.1 (MobileGL fake)");
    EXPECT_EQ(maliLikeCaps.GLESShadingLanguageVersionString, "OpenGL ES GLSL ES 3.10 (MobileGL fake)");
    ExpectProbeReleasedAllObjects();

    // An ignoring driver: the same call site must record false for both.
    ResetFakeDriver();
    MobileGL::MG_External::GLESCapabilities ignoringCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(ignoringCaps, funcs));

    EXPECT_TRUE(g_fake.drawIssued);
    EXPECT_FALSE(ignoringCaps.IndirectDrawBaseInstanceShiftsInstancedFetch);
    EXPECT_FALSE(ignoringCaps.IndirectDrawInstanceIdIncludesBaseInstance);
    ExpectProbeReleasedAllObjects();
}

// Minecraft enables multi-draw terrain only with GL_ARB_base_instance, so the gate decides it:
// indirect draws are required, and either the extension or the probed native shift completes it.
TEST(IndirectBaseInstanceProbe, NonZeroIndirectBaseInstanceGate) {
    MobileGL::MG_External::GLESCapabilities caps;
    EXPECT_FALSE(MobileGL::MG_Util::BackendLoader::SupportsNonZeroIndirectBaseInstance(caps));
    caps.SupportsDrawIndirect = true;
    EXPECT_FALSE(MobileGL::MG_Util::BackendLoader::SupportsNonZeroIndirectBaseInstance(caps));
    caps.IndirectDrawBaseInstanceShiftsInstancedFetch = true;
    EXPECT_TRUE(MobileGL::MG_Util::BackendLoader::SupportsNonZeroIndirectBaseInstance(caps));
    caps.IndirectDrawBaseInstanceShiftsInstancedFetch = false;
    caps.SupportsBaseInstance = true;
    EXPECT_TRUE(MobileGL::MG_Util::BackendLoader::SupportsNonZeroIndirectBaseInstance(caps));
    caps.SupportsDrawIndirect = false;
    EXPECT_FALSE(MobileGL::MG_Util::BackendLoader::SupportsNonZeroIndirectBaseInstance(caps));
}

TEST(ImageUniformCapabilities, QueriesRealPerStageLimitsAndConservativelyGatesGeometry) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities es31Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es31Caps, funcs));
    EXPECT_EQ(es31Caps.MaxVertexImageUniforms, g_fake.maxVertexImageUniforms);
    EXPECT_EQ(es31Caps.MaxGeometryImageUniforms, 0);
    EXPECT_EQ(es31Caps.MaxTessControlImageUniforms, 0);
    EXPECT_EQ(es31Caps.MaxTessEvaluationImageUniforms, 0);
    EXPECT_EQ(es31Caps.MaxFragmentImageUniforms, g_fake.maxFragmentImageUniforms);
    EXPECT_EQ(es31Caps.MaxComputeImageUniforms, g_fake.maxComputeImageUniforms);
    EXPECT_FALSE(g_fake.maxGeometryImageUniformsQueried);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    MobileGL::MG_External::GLESCapabilities es32Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es32Caps, funcs));
    EXPECT_EQ(es32Caps.MaxVertexImageUniforms, g_fake.maxVertexImageUniforms);
    EXPECT_EQ(es32Caps.MaxGeometryImageUniforms, g_fake.maxGeometryImageUniforms);
    EXPECT_EQ(es32Caps.MaxTessControlImageUniforms, g_fake.maxTessControlImageUniforms);
    EXPECT_EQ(es32Caps.MaxTessEvaluationImageUniforms, g_fake.maxTessEvaluationImageUniforms);
    EXPECT_EQ(es32Caps.MaxFragmentImageUniforms, g_fake.maxFragmentImageUniforms);
    EXPECT_EQ(es32Caps.MaxComputeImageUniforms, g_fake.maxComputeImageUniforms);
    EXPECT_TRUE(g_fake.maxGeometryImageUniformsQueried);
}

// The per-stage GL_MAX_*_SHADER_STORAGE_BLOCKS probes. These decide whether an application is
// told it may declare a storage block in a graphics stage, and on a driver that cannot serve one
// a wrong answer is not a cosmetic mis-report: the program is built, the driver refuses it at
// link time, the frontend reports LINK_STATUS true anyway, and every draw with it renders
// nothing. A Mali-G925-Immortalis reports 0 for vertex, both tessellation stages and geometry.
TEST(PerStageStorageBlockCapabilities, TakesTheDriverValuesAndGatesTessAndGeometryOnEs32) {
    const auto funcs = MakeFakeGLESFunctions();

    // ES 3.1: the tessellation and geometry pnames do not exist, so they must not be asked for
    // and the stages must report the spec minimum of 0 rather than a hopeful driver number.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 3;
    MobileGL::MG_External::GLESCapabilities es31Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es31Caps, funcs));
    EXPECT_EQ(es31Caps.MaxVertexShaderStorageBlocks, 3);
    EXPECT_EQ(es31Caps.MaxFragmentShaderStorageBlocks, g_fake.maxFragmentSsboBlocks);
    EXPECT_EQ(es31Caps.MaxTessControlShaderStorageBlocks, 0);
    EXPECT_EQ(es31Caps.MaxTessEvaluationShaderStorageBlocks, 0);
    EXPECT_EQ(es31Caps.MaxGeometryShaderStorageBlocks, 0);
    EXPECT_FALSE(g_fake.tessAndGeometrySsboBlocksQueried);

    // ES 3.2: all five are real pnames and all five driver values must come through verbatim.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 3;
    g_fake.glesMinorVersion = 2;
    MobileGL::MG_External::GLESCapabilities es32Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es32Caps, funcs));
    EXPECT_EQ(es32Caps.MaxVertexShaderStorageBlocks, 3);
    EXPECT_EQ(es32Caps.MaxTessControlShaderStorageBlocks, g_fake.maxTessControlSsboBlocks);
    EXPECT_EQ(es32Caps.MaxTessEvaluationShaderStorageBlocks, g_fake.maxTessEvaluationSsboBlocks);
    EXPECT_EQ(es32Caps.MaxGeometryShaderStorageBlocks, g_fake.maxGeometrySsboBlocks);
    EXPECT_EQ(es32Caps.MaxFragmentShaderStorageBlocks, g_fake.maxFragmentSsboBlocks);
    EXPECT_TRUE(g_fake.tessAndGeometrySsboBlocksQueried);
}

// Zero has to survive the round trip intact. It is the answer that matters most - it is what
// ARM's driver actually reports - so a probe that silently substituted a floor would put the
// bug straight back.
TEST(PerStageStorageBlockCapabilities, AZeroFromTheDriverIsReportedAsZero) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.maxTessControlSsboBlocks = 0;
    g_fake.maxTessEvaluationSsboBlocks = 0;
    g_fake.maxGeometrySsboBlocks = 0;
    g_fake.maxFragmentSsboBlocks = 16;

    MobileGL::MG_External::GLESCapabilities maliLikeCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(maliLikeCaps, funcs));

    EXPECT_EQ(maliLikeCaps.MaxVertexShaderStorageBlocks, 0);
    EXPECT_EQ(maliLikeCaps.MaxTessControlShaderStorageBlocks, 0);
    EXPECT_EQ(maliLikeCaps.MaxTessEvaluationShaderStorageBlocks, 0);
    EXPECT_EQ(maliLikeCaps.MaxGeometryShaderStorageBlocks, 0);
    EXPECT_EQ(maliLikeCaps.MaxFragmentShaderStorageBlocks, 16);
}

// A rejected query must leave no error behind for the application's first glGetError to find,
// and must fall back to the spec minimums rather than to whatever the untouched out-param held.
TEST(PerStageStorageBlockCapabilities, ARejectedQueryIsDrainedAndFallsBackToTheSpecMinimums) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.perStageSsboBlockQueryRaisesError = true;
    g_fake.maxVertexSsboBlocks = 12;
    g_fake.maxFragmentSsboBlocks = 12;

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.MaxVertexShaderStorageBlocks, 0);
    EXPECT_EQ(caps.MaxFragmentShaderStorageBlocks, 4);
    EXPECT_EQ(g_fake.pendingError, static_cast<GLenum>(GL_NO_ERROR));
}

// GL_MAX_CLIP_DISTANCES is the same defect as the per-stage storage blocks above, one pname
// over: the query does not exist without GL_EXT_clip_cull_distance, so an unguarded probe left
// an optimistic 8 behind on every ARM driver. Advertising eight clip planes a driver cannot host
// does not make gl_ClipDistance work - SPIRV-Cross emits it behind an `#extension ... : require`
// the ESSL compiler rejects, DirectGLES has nowhere to put the per-distance enables, and the
// draw renders nothing while LINK_STATUS says everything is fine.
TEST(ClipDistanceCapabilities, NoExtensionMeansNoClipDistancesAndNoQuery) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_FALSE(caps.SupportsClipDistance);
    EXPECT_EQ(caps.MaxClipDistances, 0);
    EXPECT_FALSE(g_fake.maxClipDistancesQueried)
        << "GL_MAX_CLIP_DISTANCES is not ES core; asking for it without the extension only leaks "
           "a GL_INVALID_ENUM";
}

// The other half of the same claim, and the one that keeps this from being a blanket zero: a
// driver that HAS the extension must have its real limit come through untouched. Adreno does,
// and it passes the clip-distance conformance cases on the strength of it.
TEST(ClipDistanceCapabilities, TheExtensionIsQueriedAndItsLimitIsReportedVerbatim) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_clip_cull_distance");
    g_fake.maxClipDistances = 6;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_TRUE(caps.SupportsClipDistance);
    EXPECT_TRUE(g_fake.maxClipDistancesQueried);
    EXPECT_EQ(caps.MaxClipDistances, 6);
}

// A driver that advertises the extension and then refuses the query is a driver fault, not a
// missing feature - but the answer has to be the honest zero either way, and the error must not
// be left for the application's first glGetError to find.
TEST(ClipDistanceCapabilities, ARejectedQueryIsDrainedAndReportsZero) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_clip_cull_distance");
    g_fake.clipDistanceQueryRaisesError = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_TRUE(g_fake.maxClipDistancesQueried);
    EXPECT_EQ(caps.MaxClipDistances, 0);
    EXPECT_EQ(funcs.glGetError(), GL_NO_ERROR) << "the failed query must not leave an error behind";
}

// The same defect one more time, for the three GL_OES_viewport_array pnames. Their advertised
// values do not come from the driver (GL_Getter answers GL_MAX_VIEWPORTS from the frontend state
// width and floors GL_SUBPIXEL_BITS at its own constant), so what this pins is the other half of
// the class defect: a pname that does not exist must not be asked for, because the GL_INVALID_ENUM
// it raises is then attributed to whatever the application calls next.
TEST(ViewportArrayCapabilities, TheLimitsAreOnlyAskedForWhenTheExtensionIsPresent) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities withoutCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(withoutCaps, funcs));
    EXPECT_FALSE(withoutCaps.SupportsViewportArray);
    EXPECT_FALSE(g_fake.viewportArrayLimitsQueried);
    EXPECT_EQ(withoutCaps.MaxViewports, 16) << "the OpenGL core minimum, not a driver answer";
    EXPECT_FLOAT_EQ(withoutCaps.ViewportBoundsRangeMin, -32768.0f);
    EXPECT_FLOAT_EQ(withoutCaps.ViewportBoundsRangeMax, 32767.0f);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OES_viewport_array");
    MobileGL::MG_External::GLESCapabilities withCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(withCaps, funcs));
    EXPECT_TRUE(withCaps.SupportsViewportArray);
    EXPECT_TRUE(g_fake.viewportArrayLimitsQueried);
    EXPECT_EQ(withCaps.MaxViewports, g_fake.maxViewports);
    EXPECT_EQ(withCaps.ViewportSubpixelBits, g_fake.viewportSubpixelBits);
}

// GL_LAYER_PROVOKING_VERTEX and GL_VIEWPORT_INDEX_PROVOKING_VERTEX name which vertex of a
// primitive supplies gl_Layer and gl_ViewportIndex. MobileGL used to answer a hard-coded
// GL_LAST_VERTEX_CONVENTION for both, derived from nothing, and got it wrong on both test devices
// in OPPOSITE directions. GL_UNDEFINED_VERTEX is a legal answer (GL 4.6 table 23.65) and it is
// the honest one wherever the capability that would give the convention meaning is absent.
TEST(ProvokingVertexConventions, AreTakenFromTheDriverOnlyWhereThePnameExists) {
    const auto funcs = MakeFakeGLESFunctions();

    // ES 3.1, no viewport array: neither pname exists, so neither is asked for.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities es31Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es31Caps, funcs));
    EXPECT_FALSE(g_fake.layerProvokingVertexQueried);
    EXPECT_EQ(es31Caps.LayerProvokingVertex, static_cast<GLenum>(GL_UNDEFINED_VERTEX));
    EXPECT_EQ(es31Caps.ViewportIndexProvokingVertex, static_cast<GLenum>(GL_UNDEFINED_VERTEX));

    // ES 3.2 with the viewport array: both exist and both driver answers come through verbatim.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    g_fake.extensions.emplace_back("GL_OES_viewport_array");
    MobileGL::MG_External::GLESCapabilities es32Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es32Caps, funcs));
    EXPECT_TRUE(g_fake.layerProvokingVertexQueried);
    EXPECT_EQ(es32Caps.LayerProvokingVertex, static_cast<GLenum>(GL_FIRST_VERTEX_CONVENTION));
    EXPECT_EQ(es32Caps.ViewportIndexProvokingVertex, static_cast<GLenum>(GL_LAST_VERTEX_CONVENTION));

    // ES 3.2 WITHOUT the viewport array - the shape of both test devices. The layer convention is
    // real and comes from the driver; the viewport-index one describes a selection that never
    // happens, because only viewport 0 is ever rasterized, and stays undefined.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    MobileGL::MG_External::GLESCapabilities deviceLikeCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(deviceLikeCaps, funcs));
    EXPECT_EQ(deviceLikeCaps.LayerProvokingVertex, static_cast<GLenum>(GL_FIRST_VERTEX_CONVENTION));
    EXPECT_EQ(deviceLikeCaps.ViewportIndexProvokingVertex, static_cast<GLenum>(GL_UNDEFINED_VERTEX));
}

// A driver answering something that is not one of the four legal conventions must not have it
// forwarded as one: GL_UNDEFINED_VERTEX describes "MobileGL cannot tell you" exactly.
TEST(ProvokingVertexConventions, AnIllegalDriverAnswerBecomesUndefined) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    g_fake.layerProvokingVertex = 0x1234;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_TRUE(g_fake.layerProvokingVertexQueried);
    EXPECT_EQ(caps.LayerProvokingVertex, static_cast<GLenum>(GL_UNDEFINED_VERTEX));
}

// The multisample ceilings are ES 3.1 state; a driver that answers zero - or an older context
// that answers nothing - must not have that reach GL_Getter, which would then reject the sample
// count it just advertised.
TEST(MultisampleCapabilities, TheAdvertisedSampleCountsNeverFallBelowOne) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.multisampleCeiling = 0;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.MaxColorTextureSamples, 1);
    EXPECT_EQ(caps.MaxDepthTextureSamples, 1);
    EXPECT_EQ(caps.MaxFramebufferSamples, 1);
    EXPECT_EQ(caps.MaxIntegerSamples, 1);
    EXPECT_EQ(caps.MaxSamples, 1);
    EXPECT_EQ(caps.MaxSampleMaskWords, 1);
}

// The whole point of the drain, stated once at the level that matters: capability init is the
// first thing that ever touches the driver, so an error it leaves behind surfaces at the
// APPLICATION's first glGetError and is blamed on an unrelated call. GL_SMOOTH_LINE_WIDTH_RANGE
// is the stand-in because it is desktop-only state that every real GLES driver refuses.
TEST(CapabilityProbeHygiene, ARejectedUnconditionalProbeLeavesNoErrorBehind) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.smoothLineWidthQueryRaisesError = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(funcs.glGetError(), GL_NO_ERROR)
        << "capability init must not hand the application an error it never caused";
}

TEST(FragmentInterpolationCapabilities, QueriesOnlyWhenSupportedAndPreservesDriverLimits) {
    const auto funcs = MakeFakeGLESFunctions();

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities unsupportedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(unsupportedCaps, funcs));
    EXPECT_FALSE(unsupportedCaps.SupportsShaderMultisampleInterpolation);
    EXPECT_FALSE(g_fake.fragmentInterpolationLimitsQueried);
    EXPECT_FLOAT_EQ(unsupportedCaps.MinFragmentInterpolationOffset, -0.5f);
    EXPECT_FLOAT_EQ(unsupportedCaps.MaxFragmentInterpolationOffset, 0.4375f);
    EXPECT_EQ(unsupportedCaps.FragmentInterpolationOffsetBits, 4);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OES_shader_multisample_interpolation");
    // A stale error from an earlier capability probe must not make the optional
    // interpolation query look like it failed.
    g_fake.pendingError = GL_INVALID_OPERATION;
    MobileGL::MG_External::GLESCapabilities supportedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(supportedCaps, funcs));
    EXPECT_TRUE(supportedCaps.SupportsShaderMultisampleInterpolation);
    EXPECT_TRUE(g_fake.fragmentInterpolationLimitsQueried);
    EXPECT_FLOAT_EQ(supportedCaps.MinFragmentInterpolationOffset, g_fake.minFragmentInterpolationOffset);
    EXPECT_FLOAT_EQ(supportedCaps.MaxFragmentInterpolationOffset, g_fake.maxFragmentInterpolationOffset);
    EXPECT_EQ(supportedCaps.FragmentInterpolationOffsetBits, g_fake.fragmentInterpolationOffsetBits);
    EXPECT_EQ(funcs.glGetError(), GL_NO_ERROR);
}

// Buffer textures are core in the OpenGL 3.1+ context MobileGL advertises but need ES 3.2 or
// EXT/OES_texture_buffer on the host. The tier decides three things at once: whether glTexBuffer
// may be called at all, which #extension directive the emitted ESSL must carry, and whether
// GL_MAX_TEXTURE_BUFFER_SIZE is a driver answer or MobileGL's own floor.
using TextureBufferTier = MobileGL::MG_External::GLESCapabilities::TextureBufferTier;

TEST(BufferTextureCapabilities, Es32ResolvesToCoreAndTakesTheDriverLimit) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::CoreEs32);
    EXPECT_TRUE(caps.MaxTextureBufferSizeIsDriverReported);
    EXPECT_EQ(caps.MaxTextureBufferSize, g_fake.maxTextureBufferSize);
    EXPECT_TRUE(g_fake.maxTextureBufferSizeQueried);
}

// The regression this pins: an ES 3.1 driver whose support is GL_EXT_texture_buffer exports
// glTexBufferEXT and NOT the unsuffixed core name. A resolver that requires the core pointer
// declares this driver unsupported and then refuses to compile shaders it could have run.
TEST(BufferTextureCapabilities, Es31WithExtResolvesThroughTheSuffixedEntryPoint) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_texture_buffer");
    g_fake.hasCoreTexBufferEntryPoint = false;
    g_fake.hasExtTexBufferEntryPoint = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::ExtensionEXT);
    EXPECT_TRUE(caps.MaxTextureBufferSizeIsDriverReported);
    EXPECT_EQ(caps.MaxTextureBufferSize, g_fake.maxTextureBufferSize);
}

TEST(BufferTextureCapabilities, Es31WithOesResolvesThroughTheSuffixedEntryPoint) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OES_texture_buffer");
    g_fake.hasCoreTexBufferEntryPoint = false;
    g_fake.hasOesTexBufferEntryPoint = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    // The tier, not just a boolean: it is what selects the OES spelling of the #extension
    // directive SPIRV-Cross hardcodes as EXT.
    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::ExtensionOES);
    EXPECT_TRUE(caps.MaxTextureBufferSizeIsDriverReported);
}

// EXT wins over OES on a driver advertising both, because SPIRV-Cross emits the EXT spelling
// natively and that tier needs no directive rewriting at all.
TEST(BufferTextureCapabilities, ExtIsPreferredWhenBothExtensionsArePresent) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OES_texture_buffer");
    g_fake.extensions.emplace_back("GL_EXT_texture_buffer");
    g_fake.hasExtTexBufferEntryPoint = true;
    g_fake.hasOesTexBufferEntryPoint = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::ExtensionEXT);
}

// The motivating driver (the emulator SDK's ANGLE: ES 3.1, neither extension). The pname is
// never asked - it would raise GL_INVALID_ENUM - and the floor MobileGL keeps advertising is
// flagged as not being a driver answer, because an OpenGL 4.x context may not report 0.
TEST(BufferTextureCapabilities, Es31WithNeitherExtensionIsUnsupportedAndNeverQueriesTheLimit) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::None);
    EXPECT_FALSE(caps.MaxTextureBufferSizeIsDriverReported);
    EXPECT_FALSE(g_fake.maxTextureBufferSizeQueried);
    EXPECT_EQ(caps.MaxTextureBufferSize, 65536) << "the OpenGL 3.1 spec floor, not the fake's limit";
}

// An extension string with no entry point behind it is not support. This is the ES analogue of
// the multi-draw stub hazard: eglGetProcAddress may hand back live-looking pointers, so the
// two signals are required together.
TEST(BufferTextureCapabilities, AnExtensionStringWithoutAnEntryPointIsNotSupport) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_texture_buffer");
    g_fake.hasCoreTexBufferEntryPoint = false;
    g_fake.hasExtTexBufferEntryPoint = false;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::None);
    EXPECT_FALSE(caps.MaxTextureBufferSizeIsDriverReported);
}

// A driver that claims buffer textures and then refuses the query is a driver bug. The floor
// stands in, and the flag says the number was not the driver's - the POST row and the
// capability log both branch on exactly that.
TEST(BufferTextureCapabilities, ARejectedLimitQueryIsDrainedAndMarkedAsNotDriverReported) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    g_fake.textureBufferSizeQueryRaisesError = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_EQ(caps.TextureBufferSupport, TextureBufferTier::CoreEs32);
    EXPECT_TRUE(g_fake.maxTextureBufferSizeQueried);
    EXPECT_FALSE(caps.MaxTextureBufferSizeIsDriverReported);
    EXPECT_EQ(caps.MaxTextureBufferSize, 65536);
    EXPECT_EQ(funcs.glGetError(), GL_NO_ERROR) << "the failed query must not leave an error behind";
}

// A stale error from an earlier probe must not be mistaken for this query failing.
TEST(BufferTextureCapabilities, AStaleErrorDoesNotDiscardTheDriverLimit) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    g_fake.pendingError = GL_INVALID_OPERATION;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_TRUE(caps.MaxTextureBufferSizeIsDriverReported);
    EXPECT_EQ(caps.MaxTextureBufferSize, g_fake.maxTextureBufferSize);
}

TEST(FragmentInterpolationCapabilities, QueryErrorIsDrainedAndFallsBackToCoreMinimums) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OES_shader_multisample_interpolation");
    g_fake.fragmentInterpolationQueryRaisesError = true;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));

    EXPECT_TRUE(g_fake.fragmentInterpolationLimitsQueried);
    EXPECT_FLOAT_EQ(caps.MinFragmentInterpolationOffset, -0.5f);
    EXPECT_FLOAT_EQ(caps.MaxFragmentInterpolationOffset, 0.4375f);
    EXPECT_EQ(caps.FragmentInterpolationOffsetBits, 4);
    EXPECT_EQ(funcs.glGetError(), GL_NO_ERROR);
}

// The extension string is what apps gate on (LWJGL builds GLCapabilities from it), so advertising
// it on a driver that cannot filter anisotropically would leave them silently on trilinear.
TEST(TextureAnisotropyCapabilities, ExtensionIsAdvertisedOnlyWhenTheHostDriverSupportsIt) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };

    const auto without =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    EXPECT_FALSE(contains(without, MobileGL::E_GL_EXT_texture_filter_anisotropic));
    EXPECT_FALSE(contains(without, MobileGL::E_GL_ARB_texture_filter_anisotropic));

    const auto with =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, true, false, false, false, false);
    EXPECT_TRUE(contains(with, MobileGL::E_GL_EXT_texture_filter_anisotropic));
    EXPECT_TRUE(contains(with, MobileGL::E_GL_ARB_texture_filter_anisotropic));

    // Same rule on the Vulkan backend, where the gate is the samplerAnisotropy device feature.
    const auto vkWithout =
        MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    EXPECT_FALSE(contains(vkWithout, MobileGL::E_GL_EXT_texture_filter_anisotropic));
    const auto vkWith = MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, true, false, false);
    EXPECT_TRUE(contains(vkWith, MobileGL::E_GL_EXT_texture_filter_anisotropic));
    EXPECT_TRUE(contains(vkWith, MobileGL::E_GL_ARB_texture_filter_anisotropic));
}

// Cube map arrays are core at the version MobileGL claims, but there is nothing underneath on a
// pre-ES-3.2 driver without EXT/OES_texture_cube_map_array, and no VK_IMAGE_VIEW_TYPE_CUBE_ARRAY
// without the imageCubeArray feature. The string has to follow the capability on both backends -
// and it has to BE there when the capability is, because KHR-GL4*.texture_gather.*-cube-array
// gates on the string with no core-version fallback.
TEST(CubeMapArrayAdvertisement, FollowsTheHostCapabilityOnBothBackends) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };

    const auto esWithout =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    EXPECT_FALSE(contains(esWithout, MobileGL::E_GL_ARB_texture_cube_map_array));
    const auto esWith =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, true);
    EXPECT_TRUE(contains(esWith, MobileGL::E_GL_ARB_texture_cube_map_array));

    const auto vkWithout =
        MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    EXPECT_FALSE(contains(vkWithout, MobileGL::E_GL_ARB_texture_cube_map_array));
    const auto vkWith = MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, true);
    EXPECT_TRUE(contains(vkWith, MobileGL::E_GL_ARB_texture_cube_map_array));
}

// The core-plumbing strings carry no capability gate: they name entry points that have been real
// on both backends for as long as the backends have existed, and an application that gates its
// entry-point resolution on the string (LWJGL does) would otherwise call through null. Pinned
// together so a future edit cannot quietly drop one, and pinned on BOTH backends so the two
// cannot disagree about what MobileGL is.
TEST(CorePlumbingAdvertisement, IsUnconditionalAndIdenticalOnBothBackends) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    const MobileGL::GLExtension expected[] = {MobileGL::E_GL_ARB_sync,
                                              MobileGL::E_GL_ARB_shader_atomic_counters,
                                              MobileGL::E_GL_ARB_vertex_array_object,
                                              MobileGL::E_GL_ARB_sampler_objects,
                                              MobileGL::E_GL_ARB_map_buffer_range,
                                              MobileGL::E_GL_ARB_copy_buffer,
                                              MobileGL::E_GL_ARB_copy_image,
                                              MobileGL::E_GL_ARB_texture_swizzle,
                                              MobileGL::E_GL_ARB_vertex_type_2_10_10_10_rev,
                                              MobileGL::E_GL_ARB_texture_rg,
                                              MobileGL::E_GL_ARB_depth_buffer_float,
                                              MobileGL::E_GL_ARB_texture_float,
                                              MobileGL::E_GL_ARB_viewport_array};

    // Every gate off: none of these may depend on one.
    const auto es =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    const auto vk = MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    for (const auto extension : expected) {
        EXPECT_TRUE(contains(es, extension)) << "DirectGLES stopped advertising extension " << extension;
        EXPECT_TRUE(contains(vk, extension)) << "DirectVulkan stopped advertising extension " << extension;
    }
}

// Strings for functionality that is core in the 4.x versions MobileGL claims, named so contexts of
// an older requested version (the conformance suite's GL 3.x runs gate on the string alone) reach
// the same surface. Unconditional on both backends; only the tessellation string follows a probed
// device capability.
TEST(CoreSurfaceAdvertisement, BatchIsUnconditionalAndTessellationFollowsTheDevice) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    const MobileGL::GLExtension expected[] = {
        MobileGL::E_GL_ARB_transform_feedback2, MobileGL::E_GL_ARB_transform_feedback3,
        MobileGL::E_GL_ARB_texture_rgb10_a2ui,  MobileGL::E_GL_EXT_texture_shared_exponent,
        MobileGL::E_GL_EXT_texture_integer,     MobileGL::E_GL_ARB_pipeline_statistics_query,
        MobileGL::E_GL_EXT_shader_integer_mix};

    const auto es =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    const auto vk = MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    for (const auto extension : expected) {
        EXPECT_TRUE(contains(es, extension)) << "DirectGLES does not advertise extension " << extension;
        EXPECT_TRUE(contains(vk, extension)) << "DirectVulkan does not advertise extension " << extension;
    }
    // Withheld until shaders can actually use the gl_FragCoord layout qualifiers it adds.
    EXPECT_FALSE(contains(es, MobileGL::E_GL_ARB_fragment_coord_conventions));
    EXPECT_FALSE(contains(vk, MobileGL::E_GL_ARB_fragment_coord_conventions));

    EXPECT_FALSE(contains(es, MobileGL::E_GL_ARB_tessellation_shader));
    EXPECT_FALSE(contains(vk, MobileGL::E_GL_ARB_tessellation_shader));
    const MobileGL::MG_Backend::AdvertisedFeatureSupport tessellation{.TessellationShader = true};
    EXPECT_TRUE(contains(MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false,
                                                                                     false, tessellation),
                         MobileGL::E_GL_ARB_tessellation_shader));
    EXPECT_TRUE(contains(
        MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false, tessellation),
        MobileGL::E_GL_ARB_tessellation_shader));
}

// ARB_cull_distance follows the backend's cull-distance capability, never the context version.
TEST(CoreSurfaceAdvertisement, CullDistanceFollowsTheDevice) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    EXPECT_FALSE(
        contains(MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false),
                 MobileGL::E_GL_ARB_cull_distance));
    EXPECT_FALSE(
        contains(MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false),
                 MobileGL::E_GL_ARB_cull_distance));
    const MobileGL::MG_Backend::AdvertisedFeatureSupport cull{.CullDistance = true};
    EXPECT_TRUE(contains(
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false, cull),
        MobileGL::E_GL_ARB_cull_distance));
    EXPECT_TRUE(
        contains(MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false, cull),
                 MobileGL::E_GL_ARB_cull_distance));
}

// ES 3.2 has tessellation in core; ES 3.1 only through GL_EXT_tessellation_shader. Either way the
// patch-size entry point has to have resolved.
TEST(TessellationCapabilities, FollowTheVersionOrTheExtension) {
    const auto funcs = MakeFakeGLESFunctions();
    auto withPatch = funcs;
    withPatch.glPatchParameteri = [](GLenum, GLint) {};

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities es31;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es31, withPatch));
    EXPECT_FALSE(es31.SupportsTessellationShader);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_tessellation_shader");
    MobileGL::MG_External::GLESCapabilities es31Ext;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es31Ext, withPatch));
    EXPECT_TRUE(es31Ext.SupportsTessellationShader);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    MobileGL::MG_External::GLESCapabilities es32NoEntryPoint;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es32NoEntryPoint, funcs));
    EXPECT_FALSE(es32NoEntryPoint.SupportsTessellationShader);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 2;
    MobileGL::MG_External::GLESCapabilities es32;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es32, withPatch));
    EXPECT_TRUE(es32.SupportsTessellationShader);
}

// glClipControl is forwarded only to a driver that both advertises GL_EXT_clip_control and
// resolves its entry point.
TEST(ClipControlCapabilities, NeedTheExtensionAndTheEntryPoint) {
    auto withEntryPoint = MakeFakeGLESFunctions();
    withEntryPoint.glClipControlEXT = [](GLenum, GLenum) {};

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    MobileGL::MG_External::GLESCapabilities noExtension;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(noExtension, withEntryPoint));
    EXPECT_FALSE(noExtension.SupportsClipControl);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_clip_control");
    MobileGL::MG_External::GLESCapabilities noEntryPoint;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(noEntryPoint, MakeFakeGLESFunctions()));
    EXPECT_FALSE(noEntryPoint.SupportsClipControl);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_clip_control");
    MobileGL::MG_External::GLESCapabilities both;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(both, withEntryPoint));
    EXPECT_TRUE(both.SupportsClipControl);
}

// DirectGLES advertises ARB_clip_control on the driver's extension; DirectVulkan always, since it
// applies clip control in its own position fixup.
TEST(CoreSurfaceAdvertisement, ClipControlFollowsTheBackendsRoute) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    EXPECT_FALSE(
        contains(MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false),
                 MobileGL::E_GL_ARB_clip_control));
    const MobileGL::MG_Backend::AdvertisedFeatureSupport clipControl{.ClipControl = true};
    EXPECT_TRUE(contains(MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false,
                                                                                     false, clipControl),
                         MobileGL::E_GL_ARB_clip_control));
    EXPECT_TRUE(
        contains(MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false),
                 MobileGL::E_GL_ARB_clip_control));
}

// DirectGLES advertises ARB_texture_buffer_range only where a driver range entry point carries
// the sub-range; DirectVulkan always, since its buffer views are built over the bound range.
TEST(CoreSurfaceAdvertisement, TextureBufferRangeFollowsTheBackendsRoute) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    EXPECT_FALSE(
        contains(MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false),
                 MobileGL::E_GL_ARB_texture_buffer_range));
    const MobileGL::MG_Backend::AdvertisedFeatureSupport range{.TextureBufferRange = true};
    EXPECT_TRUE(contains(
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false, range),
        MobileGL::E_GL_ARB_texture_buffer_range));
    EXPECT_TRUE(
        contains(MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false),
                 MobileGL::E_GL_ARB_texture_buffer_range));
}

// GL_OVR_multiview needs the driver's string and glFramebufferTextureMultiviewOVR, and a
// GL_MAX_VIEWS_OVR of at least the spec minimum; GL_OVR_multiview2 only counts on top of it.
TEST(MultiviewCapabilities, NeedTheExtensionTheEntryPointAndTwoViews) {
    auto withEntryPoint = MakeFakeGLESFunctions();
    withEntryPoint.glFramebufferTextureMultiviewOVR = [](GLenum, GLenum, GLuint, GLint, GLint, GLsizei) {};

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_OVR_multiview2");
    MobileGL::MG_External::GLESCapabilities onlyTheSecond;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(onlyTheSecond, withEntryPoint));
    EXPECT_FALSE(onlyTheSecond.SupportsMultiview);
    EXPECT_FALSE(onlyTheSecond.SupportsMultiview2);
    EXPECT_EQ(onlyTheSecond.MaxViews, 0);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions = {"GL_OVR_multiview", "GL_OVR_multiview2"};
    MobileGL::MG_External::GLESCapabilities noEntryPoint;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(noEntryPoint, MakeFakeGLESFunctions()));
    EXPECT_FALSE(noEntryPoint.SupportsMultiview);
    EXPECT_FALSE(noEntryPoint.SupportsMultiview2);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions = {"GL_OVR_multiview"};
    g_fake.maxViews = 1;
    MobileGL::MG_External::GLESCapabilities oneView;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(oneView, withEntryPoint));
    EXPECT_FALSE(oneView.SupportsMultiview);
    EXPECT_EQ(oneView.MaxViews, 0);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions = {"GL_OVR_multiview"};
    MobileGL::MG_External::GLESCapabilities firstOnly;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(firstOnly, withEntryPoint));
    EXPECT_TRUE(firstOnly.SupportsMultiview);
    EXPECT_FALSE(firstOnly.SupportsMultiview2);
    EXPECT_EQ(firstOnly.MaxViews, 4);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions = {"GL_OVR_multiview", "GL_OVR_multiview2"};
    MobileGL::MG_External::GLESCapabilities both;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(both, withEntryPoint));
    EXPECT_TRUE(both.SupportsMultiview);
    EXPECT_TRUE(both.SupportsMultiview2);
}

// Each multiview string follows the DirectGLES driver's own; DirectVulkan advertises both where the
// device has the multiview feature, and neither without it.
TEST(CoreSurfaceAdvertisement, MultiviewFollowsTheDriver) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };
    namespace DirectGLES = MobileGL::MG_Backend::DirectGLES;
    namespace DirectVulkan = MobileGL::MG_Backend::DirectVulkan;
    const auto none = DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    EXPECT_FALSE(contains(none, MobileGL::E_GL_OVR_multiview));
    EXPECT_FALSE(contains(none, MobileGL::E_GL_OVR_multiview2));

    const auto first =
        DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false, {.Multiview = true});
    EXPECT_TRUE(contains(first, MobileGL::E_GL_OVR_multiview));
    EXPECT_FALSE(contains(first, MobileGL::E_GL_OVR_multiview2));

    const auto both = DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false,
                                                            {.Multiview = true, .Multiview2 = true});
    EXPECT_TRUE(contains(both, MobileGL::E_GL_OVR_multiview));
    EXPECT_TRUE(contains(both, MobileGL::E_GL_OVR_multiview2));

    // The second string never stands without the first, whatever the flags say.
    const auto secondOnly =
        DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false, {.Multiview2 = true});
    EXPECT_FALSE(contains(secondOnly, MobileGL::E_GL_OVR_multiview2));

    const auto vulkanNone = DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    EXPECT_FALSE(contains(vulkanNone, MobileGL::E_GL_OVR_multiview));
    EXPECT_FALSE(contains(vulkanNone, MobileGL::E_GL_OVR_multiview2));
    const auto vulkan = DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false,
                                                                {.Multiview = true, .Multiview2 = true});
    EXPECT_TRUE(contains(vulkan, MobileGL::E_GL_OVR_multiview));
    EXPECT_TRUE(contains(vulkan, MobileGL::E_GL_OVR_multiview2));
}

// Minecraft 26.3 checks ARB_draw_indirect before it considers the already-advertised
// ARB_multi_draw_indirect, then separately requires ARB_base_instance before enabling its terrain
// indirect path. Pin both strings and, just as importantly, the non-zero firstInstance gate.
TEST(IndirectDrawAdvertisement, MatchesEachBackendsUsableCommandSemantics) {
    const auto contains = [](const MobileGL::Vector<MobileGL::GLExtension>& extensions, MobileGL::GLExtension wanted) {
        return std::find(extensions.begin(), extensions.end(), wanted) != extensions.end();
    };

    const auto esWithoutIndirect =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, false, false, false, false);
    EXPECT_FALSE(contains(esWithoutIndirect, MobileGL::E_GL_ARB_draw_indirect));
    EXPECT_FALSE(contains(esWithoutIndirect, MobileGL::E_GL_ARB_base_instance));

    const auto esWithoutBaseInstance =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, true, false, false, false);
    EXPECT_TRUE(contains(esWithoutBaseInstance, MobileGL::E_GL_ARB_draw_indirect));
    EXPECT_FALSE(contains(esWithoutBaseInstance, MobileGL::E_GL_ARB_base_instance));

    const auto esWithBoth =
        MobileGL::MG_Backend::DirectGLES::BuildAdvertisedExtensions(false, false, true, true, false, false);
    EXPECT_TRUE(contains(esWithBoth, MobileGL::E_GL_ARB_draw_indirect));
    EXPECT_TRUE(contains(esWithBoth, MobileGL::E_GL_ARB_base_instance));

    const auto vkWithoutBaseInstance =
        MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, false, false);
    EXPECT_TRUE(contains(vkWithoutBaseInstance, MobileGL::E_GL_ARB_draw_indirect));
    EXPECT_FALSE(contains(vkWithoutBaseInstance, MobileGL::E_GL_ARB_base_instance));

    const auto vkWithBoth =
        MobileGL::MG_Backend::DirectVulkan::BuildAdvertisedExtensions(false, false, false, true, false);
    EXPECT_TRUE(contains(vkWithBoth, MobileGL::E_GL_ARB_draw_indirect));
    EXPECT_TRUE(contains(vkWithBoth, MobileGL::E_GL_ARB_base_instance));
}

TEST(TextureAnisotropyCapabilities, MaxAnisotropyIsQueriedOnlyWhenTheExtensionIsPresent) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities absentCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(absentCaps, funcs));
    // Never probed (it would be GL_INVALID_ENUM), and reported as "no anisotropy".
    EXPECT_FALSE(g_fake.maxTextureMaxAnisotropyQueried);
    EXPECT_FLOAT_EQ(absentCaps.MaxTextureMaxAnisotropy, 1.0f);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.maxTextureMaxAnisotropy = 16.0f;
    g_fake.extensions.emplace_back("GL_EXT_texture_filter_anisotropic");
    MobileGL::MG_External::GLESCapabilities presentCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(presentCaps, funcs));
    EXPECT_TRUE(g_fake.maxTextureMaxAnisotropyQueried);
    EXPECT_FLOAT_EQ(presentCaps.MaxTextureMaxAnisotropy, 16.0f);
}

TEST(TextureAnisotropyCapabilities, ExtensionPresenceIsDetectedExactly) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities absentCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(absentCaps, funcs));
    EXPECT_FALSE(absentCaps.SupportsTextureFilterAnisotropy);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_texture_filter_anisotropic");
    MobileGL::MG_External::GLESCapabilities presentCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(presentCaps, funcs));
    EXPECT_TRUE(presentCaps.SupportsTextureFilterAnisotropy);
}

// eglGetProcAddress may return a non-NULL stub for an entry point the context does not
// implement (NVIDIA's ES driver does exactly that for glMultiDrawElementsBaseVertexEXT and
// the stub silently drops draws), so a resolved pointer must NEVER flip these flags on its
// own: the extension string is the authority, and the pointer only confirms callability.
TEST(MultiDrawCapabilities, PointerAloneNeverCountsAsSupport) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    auto funcs = MakeFakeGLESFunctions();
    // Simulate the stub hazard: every pointer resolved, no extension advertised.
    funcs.glMultiDrawArraysIndirectEXT = [](GLenum, const void*, GLsizei, GLsizei) {};
    funcs.glMultiDrawElementsIndirectEXT = [](GLenum, GLenum, const void*, GLsizei, GLsizei) {};
    funcs.glMultiDrawElementsBaseVertexEXT = [](GLenum, const GLsizei*, GLenum, const void* const*, GLsizei,
                                                const GLint*) {};

    MobileGL::MG_External::GLESCapabilities stubCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(stubCaps, funcs));
    EXPECT_FALSE(stubCaps.SupportsMultiDrawIndirect);
    EXPECT_FALSE(stubCaps.SupportsMultiDrawElementsBaseVertex);

    // The real NVIDIA shape: both draw_elements_base_vertex extensions advertised but
    // GL_EXT_multi_draw_arrays missing, so glMultiDrawElementsBaseVertexEXT (added only by
    // their interaction with GL_EXT_multi_draw_arrays) is still a stub.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_draw_elements_base_vertex");
    g_fake.extensions.emplace_back("GL_OES_draw_elements_base_vertex");
    MobileGL::MG_External::GLESCapabilities nvidiaShapedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(nvidiaShapedCaps, funcs));
    EXPECT_FALSE(nvidiaShapedCaps.SupportsMultiDrawElementsBaseVertex);

    // Fully supported: extensions advertised and pointers resolved.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_multi_draw_indirect");
    g_fake.extensions.emplace_back("GL_OES_draw_elements_base_vertex");
    g_fake.extensions.emplace_back("GL_EXT_multi_draw_arrays");
    MobileGL::MG_External::GLESCapabilities supportedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(supportedCaps, funcs));
    EXPECT_TRUE(supportedCaps.SupportsMultiDrawIndirect);
    EXPECT_TRUE(supportedCaps.SupportsMultiDrawElementsBaseVertex);
}

TEST(MultiDrawCapabilities, ExtensionWithoutResolvedPointerIsNotSupport) {
    // Extensions advertised but the loader could not resolve the entry points (default fake
    // table leaves them null): the flags must stay false so no caller dereferences null.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_multi_draw_indirect");
    g_fake.extensions.emplace_back("GL_EXT_draw_elements_base_vertex");
    g_fake.extensions.emplace_back("GL_EXT_multi_draw_arrays");
    const auto funcs = MakeFakeGLESFunctions();

    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));
    EXPECT_FALSE(caps.SupportsMultiDrawIndirect);
    EXPECT_FALSE(caps.SupportsMultiDrawElementsBaseVertex);
}

TEST(DrawIndirectCapabilities, RequiresEs31AndBothCoreEntryPoints) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    auto funcs = MakeFakeGLESFunctions();
    funcs.glDrawElementsIndirect = [](GLenum, GLenum, const void*) {};

    MobileGL::MG_External::GLESCapabilities supportedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(supportedCaps, funcs));
    EXPECT_TRUE(supportedCaps.SupportsDrawIndirect);

    // The same pointers on an ES 3.0 context are not core entry points and cannot back the
    // desktop extension contract.
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.glesMinorVersion = 0;
    MobileGL::MG_External::GLESCapabilities es30Caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(es30Caps, funcs));
    EXPECT_FALSE(es30Caps.SupportsDrawIndirect);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    auto missingElements = MakeFakeGLESFunctions();
    missingElements.glDrawElementsIndirect = nullptr;
    MobileGL::MG_External::GLESCapabilities missingEntryPointCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(missingEntryPointCaps, missingElements));
    EXPECT_FALSE(missingEntryPointCaps.SupportsDrawIndirect);
}

TEST(BaseInstanceCapabilities, RequiresTheExtensionAndAllThreeEntryPoints) {
    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    auto funcs = MakeFakeGLESFunctions();
    funcs.glDrawArraysInstancedBaseInstanceEXT = [](GLenum, GLint, GLsizei, GLsizei, GLuint) {};
    funcs.glDrawElementsInstancedBaseInstanceEXT = [](GLenum, GLsizei, GLenum, const void*, GLsizei, GLuint) {};
    funcs.glDrawElementsInstancedBaseVertexBaseInstanceEXT = [](GLenum, GLsizei, GLenum, const void*, GLsizei, GLint,
                                                                GLuint) {};

    // Resolved stubs alone must never make the capability true.
    MobileGL::MG_External::GLESCapabilities pointersOnlyCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(pointersOnlyCaps, funcs));
    EXPECT_FALSE(pointersOnlyCaps.SupportsBaseInstance);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_base_instance");
    MobileGL::MG_External::GLESCapabilities supportedCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(supportedCaps, funcs));
    EXPECT_TRUE(supportedCaps.SupportsBaseInstance);

    ResetFakeDriver();
    g_fake.maxVertexSsboBlocks = 0;
    g_fake.extensions.emplace_back("GL_EXT_base_instance");
    funcs.glDrawElementsInstancedBaseInstanceEXT = nullptr;
    MobileGL::MG_External::GLESCapabilities missingEntryPointCaps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(missingEntryPointCaps, funcs));
    EXPECT_FALSE(missingEntryPointCaps.SupportsBaseInstance);
}

// ===================== LOCATED INTER-STAGE INTERFACE BLOCKS =====================
//
// The capability that decides whether DirectGLES strips the layout(location) qualifier off a
// tessellation/geometry program's interface blocks, and the environment override that forces
// it either way.
//
// THE MAPPING IS INVERTED ON PURPOSE and that is exactly why it is pinned here: the variable
// is named for the EMULATION ("emit them unlocated"), the capability is named for the DRIVER
// ("located blocks work"), so forcing the emulation ON must set the capability to FALSE. A
// one-line swap of those two arms would leave every other test in the tree green - the unit
// tests drive the pass directly, and the integration lane runs on llvmpipe, which carries a
// located block correctly either way - while silently disabling the repair on the only device
// that needs it.

namespace {
    void SetEnvVarForTest(const char* name, const char* value) {
#if defined(_WIN32)
        _putenv_s(name, value);
#else
        setenv(name, value, 1);
#endif
    }

    void UnsetEnvVarForTest(const char* name) {
#if defined(_WIN32)
        _putenv_s(name, "");
#else
        unsetenv(name);
#endif
    }

    // Sets MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS (or clears it), re-reads the configuration the
    // way process start would, and runs the capability fill against the fake driver.
    MobileGL::MG_External::GLESCapabilities CapabilitiesWithOverride(
        const MobileGL::MG_External::GLESFunctionsTable& funcs, const char* value) {
        if (value == nullptr) {
            UnsetEnvVarForTest("MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS");
        } else {
            SetEnvVarForTest("MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS", value);
        }
        MobileGL::MG_ConfigLoader::Init();
        MobileGL::MG_External::GLESCapabilities caps;
        EXPECT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));
        return caps;
    }
} // namespace

TEST(LocatedIoBlockCapability, TheOverrideMapsOntoTheCapabilityInverted) {
    const auto funcs = MakeFakeGLESFunctions();

    // ONE TEST, THREE ARMS, IN THIS ORDER, because the Auto arm consults a probe that is
    // memoized for the lifetime of the process - splitting them into three test cases would
    // make the answer depend on which one gtest happened to run first.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;

    // ForceOn - "emit the blocks unlocated". The driver is NOT probed, and the capability must
    // come out FALSE. This is the assertion the inversion swap breaks.
    {
        const auto caps = CapabilitiesWithOverride(funcs, "1");
        EXPECT_FALSE(caps.SupportsLocatedInterStageIoBlocks)
            << "MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS=1 forces the emulation ON, which means "
               "declaring that this driver's located interface blocks do NOT work. A true here "
               "means the strip is disabled in the one configuration that exists to enable it.";
    }

    // ForceOff - the negative control. Also unprobed, and the capability must come out TRUE so
    // the strip stays off.
    {
        const auto caps = CapabilitiesWithOverride(funcs, "0");
        EXPECT_TRUE(caps.SupportsLocatedInterStageIoBlocks)
            << "MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS=0 forces located blocks ON, i.e. the "
               "emulation off; a false here would strip on every driver regardless of the probe.";
    }

    // Auto - the setting every real run uses. The capability is the probe's verdict, negated:
    // "the blocks lose their payload" is the same statement as "located blocks are not
    // supported". On this fake the probe finds a conforming driver, so the capability is true.
    {
        const auto caps = CapabilitiesWithOverride(funcs, nullptr);
        EXPECT_EQ(caps.SupportsLocatedInterStageIoBlocks,
                  !MobileGL::MG_Util::SelfTest::LocatedIoBlocksLosePayload(funcs).detected)
            << "with the variable unset the capability must follow the driver probe and nothing "
               "else";
        EXPECT_TRUE(caps.SupportsLocatedInterStageIoBlocks)
            << "the fake driver carries the probe's payload, so Auto must leave the strip off";
    }

    UnsetEnvVarForTest("MOBILEGL_ESPRYT_UNLOCATED_IO_BLOCKS");
    MobileGL::MG_ConfigLoader::Init();
}

// The probe's own verdict logic, driven directly rather than through the memoized accessor so
// each shape gets its own answer. Its two controls are the whole design: without them a driver
// that cannot run the shape at all, or one whose interface blocks are broken generally, would
// be reported as having this very specific defect - and would have its locations stripped for
// nothing.
TEST(LocatedIoBlockProbe, ReportsTheDefectOnlyWhenTheUnlocatedControlCarriesThePayload) {
    const auto funcs = MakeFakeGLESFunctions();
    using MobileGL::MG_Util::SelfTest::ProbeLocatedIoBlocksLosePayload;

    // A CONFORMING driver: every draw delivers. No finding.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    g_fake.ioBlockPayloadArrives = {true, true, true};
    EXPECT_FALSE(ProbeLocatedIoBlocksLosePayload(funcs).detected);

    // THE AFFECTED DRIVER: the unlocated control delivers, the located subject does not, and
    // the located vertex-to-fragment control does. That last one is what scopes the repair to
    // tessellation/geometry programs.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    g_fake.ioBlockPayloadArrives = {true, false, true};
    {
        const auto measurement = ProbeLocatedIoBlocksLosePayload(funcs);
        EXPECT_TRUE(measurement.detected);
        EXPECT_FALSE(measurement.alsoAffectsVertexToFragment);
    }

    // ...and a driver that loses the payload even without a geometry stage says so, because the
    // repair does not reach that shape and the report must not imply it does.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    g_fake.ioBlockPayloadArrives = {true, false, false};
    {
        const auto measurement = ProbeLocatedIoBlocksLosePayload(funcs);
        EXPECT_TRUE(measurement.detected);
        EXPECT_TRUE(measurement.alsoAffectsVertexToFragment);
    }

    // THE CONTROL FAILING IS NOT A FINDING. A driver that cannot carry an UNLOCATED block
    // either has something else wrong with it, and stripping locations would repair nothing
    // while changing every tessellation and geometry program on it.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    g_fake.ioBlockPayloadArrives = {false, false, false};
    EXPECT_FALSE(ProbeLocatedIoBlocksLosePayload(funcs).detected);

    // Neither is a driver the probe cannot even draw on: an inconclusive probe must leave the
    // capability exactly as it was before the probe existed.
    ResetFakeDriver();
    g_fake.glesMinorVersion = 2;
    auto crippled = MakeFakeGLESFunctions();
    crippled.glReadPixels = nullptr;
    EXPECT_FALSE(ProbeLocatedIoBlocksLosePayload(crippled).detected);
    EXPECT_EQ(g_fake.ioBlockDraws, 0u) << "an entry-point-gated probe must not draw at all";
}

// The six per-axis compute limits are the backend-owned answers that cross the MGPipe boundary
// inside MGPCaps (DynamicBackendParameters::MaxComputeWorkGroupCount/Size), so the loader has
// to take EACH axis from glGetIntegeri_v rather than leave an initializer - or one axis's
// answer - in the other slots. The integration side (AdvertisedLimitsScenario) pins the copy
// against the live getter on both backends; this pins the driver-to-caps step on its own.
TEST(ComputeWorkGroupCapabilities, TakesEveryAxisFromTheIndexedQuery) {
    const auto funcs = MakeFakeGLESFunctions();
    ResetFakeDriver();
    MobileGL::MG_External::GLESCapabilities caps;
    ASSERT_TRUE(MobileGL::MG_Util::BackendLoader::FillInGLESCapabilities(caps, funcs));
    for (int axis = 0; axis < 3; ++axis) {
        EXPECT_EQ(caps.MaxComputeWorkGroupCount[axis], g_fake.maxComputeWorkGroupCount[axis]) << "axis " << axis;
        EXPECT_EQ(caps.MaxComputeWorkGroupSize[axis], g_fake.maxComputeWorkGroupSize[axis]) << "axis " << axis;
    }
    // The initializers are the GL 4.3 minimums and every fake answer is above them, so a
    // value equal to its initializer here would mean the query never ran.
    EXPECT_GT(caps.MaxComputeWorkGroupCount[0], 65535);
    EXPECT_GT(caps.MaxComputeWorkGroupSize[2], 64);
}

namespace {
    const char* g_damageExtensions = nullptr;
    EGLDisplay g_damageDisplay = EGL_NO_DISPLAY;
    bool g_damageExtAvailable = false;
    bool g_damageKhrAvailable = false;
    std::vector<std::string> g_damageQueries;

    EGLDisplay FakeDamageDisplay() {
        return g_damageDisplay;
    }
    const char* FakeDamageQueryString(EGLDisplay display, EGLint name) {
        EXPECT_EQ(display, g_damageDisplay);
        EXPECT_EQ(name, EGL_EXTENSIONS);
        return g_damageExtensions;
    }

    EGLBoolean FakeSwapBuffersWithDamage(EGLDisplay dpy, EGLSurface surface, const EGLint* rects, EGLint nRects) {
        (void)dpy;
        (void)surface;
        (void)rects;
        (void)nRects;
        return EGL_TRUE;
    }

    __eglMustCastToProperFunctionPointerType FakeDamageGetProcAddress(const char* name) {
        g_damageQueries.emplace_back(name);
        const bool available =
            std::string(name) == "eglSwapBuffersWithDamageEXT" ? g_damageExtAvailable : g_damageKhrAvailable;
        return available ? reinterpret_cast<__eglMustCastToProperFunctionPointerType>(&FakeSwapBuffersWithDamage)
                         : nullptr;
    }
} // namespace

// EXT -> KHR -> nothing, the whole policy behind the loader's single damage-present slot.
//
// EGL_EXT_swap_buffers_with_damage and EGL_KHR_swap_buffers_with_damage define the same entry
// point with the same signature, and a driver may expose either, both or neither - Adreno
// exposes only the KHR spelling, which is why resolving the EXT name alone reported the entry
// point missing on a driver that has one. A null answer is not a failure either: the caller
// (DirectGLES::Present) reads it as "present with plain eglSwapBuffers", and a zero-rectangle
// call to either spelling is defined to be equivalent to that anyway.
TEST(SwapBuffersWithDamageResolution, PrefersExtThenKhrThenAnswersNothing) {
    using namespace MobileGL;
    MG_External::EGLFunctionsTable funcs{};
    funcs.eglGetCurrentDisplay = &FakeDamageDisplay;
    funcs.eglQueryString = &FakeDamageQueryString;
    funcs.eglGetProcAddress = &FakeDamageGetProcAddress;
    g_damageDisplay = reinterpret_cast<EGLDisplay>(1);
    g_damageExtensions = "EGL_EXT_swap_buffers_with_damage EGL_KHR_swap_buffers_with_damage";
    g_damageExtAvailable = g_damageKhrAvailable = true;
    g_damageQueries.clear();
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), &FakeSwapBuffersWithDamage);
    EXPECT_EQ(g_damageQueries, (std::vector<std::string>{"eglSwapBuffersWithDamageEXT"}));

    g_damageExtAvailable = false;
    g_damageQueries.clear();
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), &FakeSwapBuffersWithDamage);
    EXPECT_EQ(g_damageQueries,
              (std::vector<std::string>{"eglSwapBuffersWithDamageEXT", "eglSwapBuffersWithDamageKHR"}));

    g_damageExtensions = "EGL_KHR_swap_buffers_with_damage";
    g_damageQueries.clear();
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), &FakeSwapBuffersWithDamage);
    EXPECT_EQ(g_damageQueries, (std::vector<std::string>{"eglSwapBuffersWithDamageKHR"}));

    g_damageKhrAvailable = false;
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), nullptr);

    g_damageExtensions = "EGL_EXT_swap_buffers_with_damage";
    g_damageQueries.clear();
    g_damageKhrAvailable = true;
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), nullptr);
    EXPECT_EQ(g_damageQueries, (std::vector<std::string>{"eglSwapBuffersWithDamageEXT"}));

    g_damageExtAvailable = true;
    for (const char* extensions : {"", "EGL_EXT_swap_buffers_with_damage_extra", static_cast<const char*>(nullptr)}) {
        g_damageExtensions = extensions;
        g_damageQueries.clear();
        EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), nullptr);
        EXPECT_TRUE(g_damageQueries.empty());
    }
    g_damageExtensions = "EGL_EXT_swap_buffers_with_damage EGL_KHR_swap_buffers_with_damage";
    g_damageDisplay = EGL_NO_DISPLAY;
    g_damageQueries.clear();
    EXPECT_EQ(MG_Util::BackendLoader::ResolveSwapBuffersWithDamage(funcs), nullptr);
    EXPECT_TRUE(g_damageQueries.empty());
}

// ProbeTextureBufferRange against the same fake, extended with buffer-texture views: each
// texture remembers the buffer and offset it was attached with, and a read returns the first two
// words that view addresses. A driver that drops the offset reads from the start of the buffer.
namespace {
    struct FakeBufferTextureView {
        GLuint buffer = 0;
        GLintptr offset = 0;
    };
    struct FakeBufferTextureState {
        bool rangeIgnoresOffset = false;
        bool rangeRaisesError = false;
        bool readsZeroes = false;
        GLuint nextTexture = 1;
        int aliveTextures = 0;
        GLuint boundTexture = 0;
        GLuint textureBindingBeforeProbe = 77;
        std::map<GLuint, FakeBufferTextureView> views;
    };
    FakeBufferTextureState g_tbr;

    MobileGL::MG_External::GLESFunctionsTable MakeBufferTextureFake(bool withRangeEntryPoint) {
        ResetFakeDriver();
        g_tbr = FakeBufferTextureState{};
        auto funcs = MakeFakeGLESFunctions();
        funcs.glGenTextures = [](GLsizei n, GLuint* textures) {
            for (GLsizei i = 0; i < n; ++i) {
                textures[i] = g_tbr.nextTexture++;
                ++g_tbr.aliveTextures;
            }
        };
        funcs.glDeleteTextures = [](GLsizei n, const GLuint* textures) {
            for (GLsizei i = 0; i < n; ++i) {
                if (textures[i] != 0) --g_tbr.aliveTextures;
            }
        };
        funcs.glActiveTexture = [](GLenum) {};
        funcs.glBindTexture = [](GLenum, GLuint texture) { g_tbr.boundTexture = texture; };
        funcs.glGetIntegerv = [](GLenum pname, GLint* data) {
            if (pname == GL_TEXTURE_BINDING_BUFFER) {
                *data = static_cast<GLint>(g_tbr.textureBindingBeforeProbe);
                return;
            }
            if (pname == GL_MAJOR_VERSION || pname == GL_MINOR_VERSION) *data = pname == GL_MAJOR_VERSION ? 3 : 2;
        };
        funcs.glTexBuffer = [](GLenum, GLenum, GLuint buffer) { g_tbr.views[g_tbr.boundTexture] = {buffer, 0}; };
        funcs.glTexBufferRange =
            withRangeEntryPoint
                ? static_cast<MobileGL::MG_External::GLES::glTexBufferRange_PTR>(
                      [](GLenum, GLenum, GLuint buffer, GLintptr offset, GLsizeiptr) {
                          if (g_tbr.rangeRaisesError) {
                              g_fake.pendingError = GL_INVALID_VALUE;
                              return;
                          }
                          g_tbr.views[g_tbr.boundTexture] = {buffer, g_tbr.rangeIgnoresOffset ? 0 : offset};
                      })
                : nullptr;
        funcs.glReadPixels = [](GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void* pixels) {
            auto* out = static_cast<GLuint*>(pixels);
            out[0] = out[1] = out[2] = 0;
            out[3] = 1;
            if (g_tbr.readsZeroes) return;
            const auto view = g_tbr.views[g_tbr.boundTexture];
            const auto storeIt = g_fake.bufferStores.find(view.buffer);
            if (storeIt == g_fake.bufferStores.end()) return;
            const auto& store = storeIt->second;
            if (static_cast<std::size_t>(view.offset) + 2 * sizeof(GLuint) > store.size()) return;
            std::memcpy(out, store.data() + view.offset, 2 * sizeof(GLuint));
        };
        return funcs;
    }

    MobileGL::MG_External::GLESCapabilities MakeBufferTextureCaps(GLint alignment) {
        MobileGL::MG_External::GLESCapabilities caps;
        caps.GLESVersion = {3, 2, 0};
        caps.TextureBufferSupport = MobileGL::MG_External::GLESCapabilities::TextureBufferTier::CoreEs32;
        caps.TextureBufferOffsetAlignment = alignment;
        return caps;
    }

    using RangeVerdict = MobileGL::MG_External::GLESCapabilities::TextureBufferRangeVerdict;
} // namespace

TEST(TextureBufferRangeProbe, HonoringDriverIsHonoredAndEverythingIsRestored) {
    const auto funcs = MakeBufferTextureFake(true);
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(16), funcs),
              RangeVerdict::Honored);
    EXPECT_EQ(g_tbr.boundTexture, g_tbr.textureBindingBeforeProbe);
    EXPECT_EQ(g_tbr.aliveTextures, 0);
    EXPECT_EQ(g_fake.alivePrograms, 0);
    EXPECT_EQ(g_fake.aliveShaders, 0);
    EXPECT_EQ(g_fake.aliveBuffers, 0);
    EXPECT_EQ(g_fake.aliveFramebuffers, 0);
    EXPECT_EQ(g_fake.aliveRenderbuffers, 0);
    EXPECT_EQ(g_fake.pendingError, static_cast<GLenum>(GL_NO_ERROR));
}

TEST(TextureBufferRangeProbe, AnOffsetSmallerThanAWordIsRoundedUpToOne) {
    const auto funcs = MakeBufferTextureFake(true);
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(1), funcs),
              RangeVerdict::Honored);
}

TEST(TextureBufferRangeProbe, DriverDroppingTheOffsetIsReported) {
    const auto funcs = MakeBufferTextureFake(true);
    g_tbr.rangeIgnoresOffset = true;
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(16), funcs),
              RangeVerdict::OffsetIgnored);
    EXPECT_EQ(g_tbr.aliveTextures, 0);
}

TEST(TextureBufferRangeProbe, AFailingControlOrRangeCallIsInconclusive) {
    auto funcs = MakeBufferTextureFake(true);
    g_tbr.readsZeroes = true;
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(16), funcs),
              RangeVerdict::Inconclusive);

    funcs = MakeBufferTextureFake(true);
    g_tbr.rangeRaisesError = true;
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(16), funcs),
              RangeVerdict::Inconclusive);
    EXPECT_EQ(g_fake.pendingError, static_cast<GLenum>(GL_NO_ERROR));

    funcs = MakeBufferTextureFake(true);
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(1 << 20), funcs),
              RangeVerdict::Inconclusive);
}

TEST(TextureBufferRangeProbe, MissingEntryPointOrTierDoesNotRun) {
    auto funcs = MakeBufferTextureFake(false);
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(MakeBufferTextureCaps(16), funcs),
              RangeVerdict::NotRun);
    EXPECT_EQ(g_fake.createdPrograms, 0);

    funcs = MakeBufferTextureFake(true);
    auto caps = MakeBufferTextureCaps(16);
    caps.TextureBufferSupport = MobileGL::MG_External::GLESCapabilities::TextureBufferTier::None;
    EXPECT_EQ(MobileGL::MG_Util::SelfTest::ProbeTextureBufferRange(caps, funcs), RangeVerdict::NotRun);
    EXPECT_EQ(g_fake.createdPrograms, 0);
}

// Only a driver measured to drop the offset lands in the POST's Known Driver Bugs section.
TEST(TextureBufferRangeProbe, OnlyAnIgnoredOffsetIsAKnownDriverBug) {
    using MobileGL::MG_Util::SelfTest::DescribeTextureBufferRangeBug;
    const auto finding = DescribeTextureBufferRangeBug(RangeVerdict::OffsetIgnored);
    ASSERT_TRUE(finding.has_value());
    EXPECT_EQ(finding->verdict, MobileGL::MG_Util::SelfTest::DriverBugVerdict::Unfixable);
    EXPECT_FALSE(finding->name.empty());
    for (const RangeVerdict verdict : {RangeVerdict::Honored, RangeVerdict::Inconclusive, RangeVerdict::NotRun}) {
        EXPECT_FALSE(DescribeTextureBufferRangeBug(verdict).has_value());
    }
}
