// MobileGL - MobileGL/MG_Util/SelfTest/DriverPostGles.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "DriverPostCommon.h"
#include "DriverPostIterationRPWitness.h"
#include "DriverPostIterationRPWitnessSpv.h"
#include "PrimitivesGeneratedNoXfbProbe.h"
#include "TextureBufferRangeProbe.h"
#include <Config.h>
#include <MG_Backend/DirectGLES/BackendObject_DirectGLES.h>
#include <MG_Backend/DirectGLES/MultiDraw.h>
#include <MG_Backend/DirectGLES/Utils.h>
#include <MG_Backend/DirectGLES/SubgroupPolicy.h>
#include <MG_Util/Converters/GLToStr/GLEnumConverter.h>
#include <MG_Util/Converters/MGToGL/TextureEnumConverter.h>
#include <MG_Util/Converters/MGToStr/TextureEnumConverter.h>
#include <MG_Util/Texture/TextureFormatProcessor.h>
#include <chrono>
#include <cstring>
#include <limits>
#include <thread>

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace MobileGL::MG_Util::SelfTest {
    using namespace DriverPostDetail;

    namespace {
        // What gl_InstanceID holds in a native indirect draw whose command carries a non-zero
        // baseInstance (ProbeIndirectBaseInstance), and how a non-conforming answer is corrected.
        void ReportIndirectInstanceId(ReportBuilder& builder, const MG_External::GLESCapabilities& caps) {
            if (!caps.IndirectDrawInstanceIdIncludesBaseInstance) {
                builder.Pass("Indirect gl_InstanceID semantics", "conforming (zero-based)");
                return;
            }
            String detail = "includes the command's baseInstance, which is not what GL promises; MobileGL's "
                            "shader rewrite subtracts it back out so gl_InstanceID stays zero-based. The "
                            "subtracted value comes from the CPU copy of the commands, so a baseInstance "
                            "written on the GPU is seen as of its last upload";
            detail += caps.MaxVertexShaderStorageBlocks >= 1
                          ? "; a shader that also reads gl_BaseInstance takes it from the command buffer instead"
                          : "; this driver has no vertex-stage storage blocks to read the command buffer with";
            builder.Warn("Indirect gl_InstanceID semantics", detail);
        }

        void EvaluateGlesChecklist(ReportBuilder& builder, const MG_External::GLESCapabilities& caps,
                                   const MG_External::GLESFunctionsTable& glesFuncs) {
            const Int major = caps.GLESVersion.Major;
            const Int minor = caps.GLESVersion.Minor;
            const Bool es31 = major > 3 || (major == 3 && minor >= 1);
            const Bool es32 = major > 3 || (major == 3 && minor >= 2);
            const String versionLabel = format("OpenGL ES {}.{}", major, minor);
            if (es32) {
                builder.Pass("OpenGL ES version", versionLabel + " (>= 3.2, full native feature set)");
            } else if (es31) {
                builder.Warn("OpenGL ES version",
                             versionLabel +
                                 " (compute shaders and native indirect draws available; ES 3.2 is recommended)");
            } else {
                builder.Fail("OpenGL ES version",
                             versionLabel + " (< 3.1: no compute shaders or native indirect draws)");
            }

            EvaluateVertexAttribLimit(builder, caps.MaxVertexAttribs, "Vertex attributes", "GL_MAX_VERTEX_ATTRIBS");

            if (caps.SupportsPolygonMode) {
                builder.Pass("Polygon mode", "glPolygonMode GL_LINE/GL_POINT available via GL_NV/ANGLE_polygon_mode");
            } else {
                builder.FailOptional("Polygon mode",
                                     "no GL_NV/ANGLE_polygon_mode; glPolygonMode GL_LINE/GL_POINT silently "
                                     "falls back to GL_FILL. There is no substitute - wireframe and point "
                                     "rasterization would have to be rebuilt out of line/point primitives - "
                                     "so an application asking for either gets solid triangles instead");
            }
            if (caps.SupportsIndexedColorMask) {
                builder.Pass("Indexed color mask",
                             "per-draw-buffer glColorMaski available (ES 3.2 core or draw_buffers_indexed)");
            } else {
                builder.FailOptional("Indexed color mask",
                                     "no indexed glColorMaski; every per-draw-buffer color mask collapses "
                                     "onto draw buffer 0's, so an MRT pass that masks its attachments "
                                     "differently writes the wrong channels to all but one of them, with "
                                     "nothing to substitute");
            }
            if (caps.SupportsDualSourceBlend) {
                builder.Pass("Dual-source blend",
                             "GL_SRC1_* dual-source blend factors available via GL_EXT_blend_func_extended");
            } else {
                builder.FailOptional("Dual-source blend",
                                     "no GL_EXT_blend_func_extended; a draw using a GL_SRC1_* blend factor "
                                     "hard-fails, and a second fragment output cannot be produced any other "
                                     "way");
            }
            EmitClipDistanceRows(builder, GlesClipDistancePostRows(caps, glesFuncs));

            if (es31) {
                GLint maxVertexSsboBlocks = 0;
                glesFuncs.glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &maxVertexSsboBlocks);
                while (glesFuncs.glGetError && glesFuncs.glGetError() != GL_NO_ERROR) {}
                if (maxVertexSsboBlocks >= 1) {
                    builder.Pass("Vertex shader storage blocks",
                                 format("GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS = {}", maxVertexSsboBlocks));
                } else {
                    builder.FailOptional(
                        "Vertex shader storage blocks",
                        format("GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS = {}; the vertex stage cannot read a "
                               "storage buffer at all, and there is nothing to read one with instead - the "
                               "Flywheel/Create indirect draw machinery, which fetches its per-instance data "
                               "from a vertex-stage SSBO, cannot run",
                               maxVertexSsboBlocks));
                }

                if (caps.MaxShaderStorageBufferBindings >= 8) {
                    builder.Pass("Shader storage buffer bindings",
                                 format("GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS = {} (the last binding is reserved "
                                        "for mg_IndirectParams)",
                                        caps.MaxShaderStorageBufferBindings));
                } else {
                    builder.Warn("Shader storage buffer bindings",
                                 format("GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS = {} (< 8); reserving the last "
                                        "binding for mg_IndirectParams leaves little room for app SSBOs",
                                        caps.MaxShaderStorageBufferBindings));
                }
            }

            if (caps.SupportsPersistentMapping) {
                builder.Pass("GL_EXT_buffer_storage", "supported (persistent buffer mapping)");
            } else {
                builder.Warn("GL_EXT_buffer_storage",
                             "not supported; the frontend emulates persistent mapping with its own "
                             "shadow storage instead, so glBufferStorage and a GL_MAP_PERSISTENT_BIT "
                             "mapping behave correctly - at the cost of the shadow copy");
            }
            if (caps.SupportsBaseInstance) {
                builder.Pass("GL_EXT_base_instance", "supported (native baseInstance draws)");
            } else if (caps.IndirectDrawBaseInstanceShiftsInstancedFetch) {
                builder.Warn("GL_EXT_base_instance",
                             "not supported; direct baseInstance draws are emulated by shifting the "
                             "instanced arrays' attribute offsets, and gl_BaseInstance by a uniform. "
                             "Native indirect draws need no emulation: this driver applies the command's "
                             "baseInstance word to the instanced fetch anyway, so GL_ARB_base_instance "
                             "is still advertised");
            } else {
                builder.Warn("GL_EXT_base_instance",
                             "not supported; direct baseInstance draws are emulated by shifting the "
                             "instanced arrays' attribute offsets, and gl_BaseInstance by a uniform. "
                             "The one gap is an INDIRECT draw whose command carries a non-zero "
                             "baseInstance and is executed natively: its vertex fetch is not shifted, so "
                             "GL_ARB_base_instance is not advertised");
            }
            // Both multi-draw rows gate on the capability flags, not the entry-point pointers:
            // eglGetProcAddress may hand back a non-NULL stub for these on drivers without the
            // extension (NVIDIA ES does, and its glMultiDrawElementsBaseVertexEXT stub silently
            // drops every draw), so the pointers prove nothing. Absence is WARN in both cases:
            // MobileGL falls back to an equivalent per-draw loop, so the output is identical and
            // only the command count changes.
            if (caps.SupportsMultiDrawIndirect) {
                builder.Pass("Multi-draw indirect",
                             "glMultiDrawArrays/ElementsIndirectEXT available via GL_EXT_multi_draw_indirect");
            } else {
                builder.Warn("Multi-draw indirect",
                             "GL_EXT_multi_draw_indirect not supported; MobileGL decomposes a multi-draw "
                             "indirect batch into per-command indirect draws, which renders the same "
                             "thing for one driver call per command instead of one per batch");
            }
            if (caps.SupportsMultiDrawElementsBaseVertex) {
                builder.Pass("Multi-draw base vertex",
                             "glMultiDrawElementsBaseVertexEXT available (EXT/OES_draw_elements_base_vertex "
                             "with GL_EXT_multi_draw_arrays); glMultiDrawElementsBaseVertex batches into one "
                             "driver call");
            } else {
                builder.Warn("Multi-draw base vertex",
                             "glMultiDrawElementsBaseVertexEXT not supported (needs EXT/OES_"
                             "draw_elements_base_vertex plus GL_EXT_multi_draw_arrays); the batch "
                             "takes the next emulation tier instead, with identical output - see "
                             "\"Multi-draw elements tier\" below for the one that will run");
            }
            // glMultiDrawElements(BaseVertex) has no ES counterpart at all, so DirectGLES
            // emulates it; these rows say which emulation the driver leaves available and
            // which one will run. The two capabilities each tier leans on come first.
            if (caps.SupportsDrawElementsBaseVertex) {
                builder.Pass("Draw elements base vertex",
                             "glDrawElementsBaseVertex available (ES 3.2 core or EXT/OES_draw_elements_base_"
                             "vertex); a multi-draw batch can replay its sub-draws with their own base "
                             "vertices");
            } else {
                builder.Warn("Draw elements base vertex",
                             "glDrawElementsBaseVertex not supported (pre-ES 3.2 without EXT/OES_draw_"
                             "elements_base_vertex); every base-vertex draw has to be emulated by rewriting "
                             "the index stream on the CPU, which costs an upload per batch");
            }
            if (caps.SupportsComputeShader) {
                builder.Pass("Compute shaders",
                             "available (ES 3.1 core); the opt-in \"compute\" multi-draw tier can flatten a "
                             "whole batch into one draw");
            } else {
                builder.FailOptional("Compute shaders",
                                     "not available (pre-ES 3.1); MobileGL advertises "
                                     "GL_ARB_compute_shader on an OpenGL 4.x context and there is no way to "
                                     "run a glDispatchCompute without the ES counterpart, so a program with "
                                     "a compute shader cannot be built at all. The default multi-draw tiers "
                                     "never use compute, so nothing else is lost");
            }
            {
                // The same resolution the backend runs, over the capabilities probed here.
                // Like the Magma tier row, the preference comes from MG_Config::Features,
                // which is only populated once MobileGL::Initialize() has parsed the
                // environment - a POST executed standalone before that reports the
                // unclamped choice, so the row names the variable rather than implying it
                // was consulted.
                using MG_Backend::DirectGLES::MultiDrawImpl::ResolveTier;
                String resolution;
                const MG_Config::GLESMultiDrawMode tier =
                    ResolveTier(caps, glesFuncs, MG_Config::Features.EsprytMultiDrawMode, &resolution);
                const String detail = "glMultiDrawElements(BaseVertex) emulation: " + resolution +
                                      "; override with MOBILEGL_ESPRYT_MULTIDRAW_MODE";
                // PASS only on the tier that hands the whole batch to the driver in one call.
                // Every other tier is a MobileGL substitute: the output is identical, the
                // command count is not.
                if (tier == MG_Config::GLESMultiDrawMode::Ext) {
                    builder.Pass("Multi-draw elements tier", detail);
                } else {
                    builder.Warn("Multi-draw elements tier",
                                 detail + " - the batch is replayed rather than handed over whole, "
                                          "which renders the same thing for more driver calls");
                }
            }
            if (caps.SupportsTextureBorderClamp) {
                builder.Pass("Texture border clamp", "supported (GL_TEXTURE_BORDER_COLOR reaches the driver, so "
                                                     "GL_CLAMP_TO_BORDER samples the color the application set)");
            } else {
                builder.FailOptional("Texture border clamp",
                                     "not supported (pre-ES 3.2 without GL_EXT/OES_texture_border_clamp); "
                                     "GL_TEXTURE_BORDER_COLOR is not synced to the driver at all, so anything "
                                     "sampling outside a GL_CLAMP_TO_BORDER texture reads the driver's default "
                                     "border instead of the requested color, and no wrap mode substitutes for it");
            }
            if (caps.SupportsTextureCubeMapArray) {
                builder.Pass("Texture cube map array",
                             "supported (GL_TEXTURE_CUBE_MAP_ARRAY textures get real storage and can be "
                             "attached to a framebuffer)");
            } else {
                builder.FailOptional("Texture cube map array",
                                     "not supported (pre-ES 3.2 without GL_EXT/OES_texture_cube_map_array); a cube "
                                     "map array texture gets no driver storage at all, so sampling one reads nothing "
                                     "and rendering to one does not reach the screen. Nothing substitutes: the "
                                     "shaders that declare a samplerCubeArray do not compile either");
            }
            // FAIL, and specifically FailOptional. The consequence is severe - buffer textures
            // are CORE in OpenGL 3.1 and MobileGL advertises a 4.x context, so an application
            // may use one without asking, and nothing degrades gracefully: the texture gets no
            // driver storage, and every shader declaring a samplerBuffer fails to compile
            // outright, because SPIRV-Cross emits `#extension GL_EXT_texture_buffer : require`
            // for it below ESSL 320, so the program never links and every draw using it silently
            // draws nothing. That is how Minecraft 26.3, whose cloud layer is built entirely
            // from gl_VertexID plus texelFetch on a GL_R8I buffer texture, loses its clouds.
            // There is no substitute, which is what makes the row FAIL; the backend still RUNS
            // everything that does not touch a buffer texture, which is what keeps the failure
            // out of the backend summary. It is exactly the shape of the "Texture cube map
            // array" row above, which loses its shaders to the same SPIRV-Cross `: require`
            // mechanism - two adjacent rows with one consequence must carry one severity.
            // The limit is stated on every tier because it is the one number an application can
            // read, and on the None tier it is knowingly a fiction (see below).
            {
                using Tier = MG_External::GLESCapabilities::TextureBufferTier;
                const Int advertisedLimit = caps.MaxTextureBufferSize;
                // A supported tier that then refused GL_MAX_TEXTURE_BUFFER_SIZE is a driver bug;
                // the row must not call MobileGL's floor "the driver's own answer" there.
                const char* limitProvenance =
                    caps.MaxTextureBufferSizeIsDriverReported
                        ? "the driver's own answer"
                        : "MobileGL's floor - this driver claims buffer textures but rejected the query";
                switch (caps.TextureBufferSupport) {
                case Tier::CoreEs32:
                    builder.Pass("Buffer textures", format("core in ES 3.2; GL_MAX_TEXTURE_BUFFER_SIZE = {} is {}, and "
                                                           "ESSL 320 needs no #extension directive to declare a "
                                                           "samplerBuffer",
                                                           advertisedLimit, limitProvenance));
                    break;
                case Tier::ExtensionEXT:
                    builder.Pass("Buffer textures",
                                 format("GL_EXT_texture_buffer; GL_MAX_TEXTURE_BUFFER_SIZE = {} is {}, "
                                        "and the directive SPIRV-Cross emits "
                                        "(GL_EXT_texture_buffer) is the one this driver wants",
                                        advertisedLimit, limitProvenance));
                    break;
                case Tier::ExtensionOES:
                    builder.Pass("Buffer textures",
                                 format("GL_OES_texture_buffer; GL_MAX_TEXTURE_BUFFER_SIZE = {} is {}. "
                                        "SPIRV-Cross hardcodes the EXT spelling, so MobileGL "
                                        "retargets the emitted #extension directive to the OES one "
                                        "this driver advertises",
                                        advertisedLimit, limitProvenance));
                    break;
                case Tier::None:
                default:
                    builder.FailOptional("Buffer textures",
                                         format("not supported (pre-ES 3.2 without GL_EXT/OES_texture_buffer); "
                                                "glTexBuffer does not exist, so a buffer texture gets no storage, "
                                                "and any shader declaring a samplerBuffer fails to compile and "
                                                "leaves its program unlinked - every draw using it is a silent "
                                                "no-op. MobileGL still reports GL_MAX_TEXTURE_BUFFER_SIZE = {}: "
                                                "the value is a floor it cannot honor, kept because an OpenGL "
                                                "4.x context may not answer 0 and GL has no way to say that a "
                                                "core feature is missing",
                                                advertisedLimit));
                    break;
                }
            }
            // Both rows are reported rather than probed: neither can come out any other way.
            // ESSL has no 64-bit float type at all, so no driver and no extension could change
            // either answer, and the rows exist so the two halves of the loss are named at
            // startup instead of discovered as a shader that will not compile or an
            // unexplained GL_INVALID_OPERATION at draw setup.
            // WARN, not PASS: ESSL has no 64-bit float type, so this backend does not support
            // fp64 directly at all. What it has is a complete substitute - the shaders build and
            // run - which is exactly what WARN means.
            builder.Warn("fp64", AppendFp64AdvertisementNote(
                                     "ESSL has no fp64 type. MobileGL narrows shader values to fp32 and recalculates "
                                     "buffer block layouts."));
            builder.Warn("64-bit vertex attributes",
                         "MobileGL converts GL_DOUBLE vertex arrays to float32 at draw time. "
                         "glVertexAttribLFormat and glVertexArrayAttribLFormat retain their GL state.");
            if (glesFuncs.glPatchParameteri != nullptr) {
                builder.Pass("Tessellation patch parameters",
                             "glPatchParameteri present (GL_PATCH_VERTICES reaches the driver)");
            } else {
                builder.FailOptional("Tessellation patch parameters",
                                     "glPatchParameteri missing (pre-ES 3.2 without "
                                     "GL_EXT_tessellation_shader); GL_PATCH_VERTICES stays at the driver "
                                     "default of 3 and a patch draw of any other size renders nothing - "
                                     "the patch size cannot be communicated any other way");
            }
            if (glesFuncs.glGenTransformFeedbacks != nullptr && glesFuncs.glBindTransformFeedback != nullptr &&
                glesFuncs.glPauseTransformFeedback != nullptr && glesFuncs.glResumeTransformFeedback != nullptr) {
                builder.Pass("Transform feedback objects",
                             "supported (each GL transform feedback object gets one of the driver's, so "
                             "several can hold a paused capture at once)");
            } else {
                builder.Warn("Transform feedback objects",
                             "entry points missing; every GL transform feedback object shares the driver's "
                             "default one, so a second object cannot open a capture while the first is paused");
            }
            if (caps.SupportsNorm16Texture) {
                builder.Pass("GL_EXT_texture_norm16", "supported");
            } else {
                builder.Warn("GL_EXT_texture_norm16",
                             "not supported; MobileGL substitutes a wider format for every 16-bit "
                             "normalized texture, so the texels are still readable at their declared "
                             "precision at the cost of the extra storage");
            }
            if (caps.SupportsRenderSnorm) {
                builder.Pass("GL_EXT_render_snorm",
                             "supported (signed-normalized formats are color-renderable, so an "
                             "SNORM render target keeps its own encoding instead of a float substitute)");
            } else {
                builder.Warn("GL_EXT_render_snorm",
                             "The driver cannot render to signed-normalized formats. MobileGL stores 8-bit SNORM "
                             "channels as 16-bit floats and 16-bit SNORM channels as 32-bit floats to preserve "
                             "precision. MobileGL clamps fragment outputs between -1 and 1.");
            }
            // FAIL, not WARN: ES 3.x core makes every float format texture-only, and every Iris
            // shaderpack renders into at least GL_R11F_G11F_B10F (Complementary's colortex0, BSL's
            // colortex0). Without this extension there is no substitute format left - a half float
            // is not renderable either - so shaderpacks cannot work at all on such a driver.
            if (caps.SupportsColorBufferFloat) {
                builder.Pass("GL_EXT_color_buffer_float",
                             "GL_R11F_G11F_B10F, GL_RGBA16F, and GL_RGBA32F are color-renderable.");
            } else if (caps.SupportsColorBufferHalfFloat) {
                builder.Warn("GL_EXT_color_buffer_float",
                             "not supported, but GL_EXT_color_buffer_half_float is; 16-bit float render "
                             "targets work, 32-bit float ones (GL_RGBA32F, and the GL_RGBA16 fallback "
                             "that lands on it) do not");
            } else {
                builder.Fail("GL_EXT_color_buffer_float",
                             "Neither GL_EXT_color_buffer_float nor GL_EXT_color_buffer_half_float is available. "
                             "The driver exposes no floating-point color-renderable format.");
            }

            // WARN and never FAIL when it is absent: this is the HOST driver's ability to
            // compile its own ESSL on its own threads, and MobileGL's own compile pool stands in
            // for all of it that matters - the pool parallelises GLSL -> SPIR-V -> ESSL
            // translation, which is where a shaderpack load actually spends its time, and it
            // does that on a driver that has never heard of the extension. The row exists so
            // that the day the driver-side half is overlapped too, the POST already says which
            // devices can.
            if (caps.SupportsParallelShaderCompile) {
                builder.Pass("Driver GL_KHR_parallel_shader_compile",
                             "supported; the device driver can also compile the translated ESSL off-thread");
            } else {
                builder.Warn(
                    "Driver GL_KHR_parallel_shader_compile",
                    "The driver compiles ESSL on the calling thread. MobileGL translates shaders in parallel.");
            }

            ReportIndirectInstanceId(builder, caps);

            builder.DriverReported("Backend driver reported GL_VENDOR", caps.GLESVendorString);
            builder.DriverReported("Backend driver reported GL_RENDERER", caps.GLESRendererString);
            builder.DriverReported("Backend driver reported GL_VERSION", caps.GLESVersionString);
        }

        // Single "Timer queries" row: GL_EXT_disjoint_timer_query presence and a real
        // GL_TIME_ELAPSED_EXT span around a trivial workload on the probe context fold
        // into one combined verdict (WARN when absent, PASS when the probe works, FAIL
        // naming the step that broke). Requires the probe context to still be current.
        void ProbeGlesTimerQuery(ReportBuilder& builder, const MG_External::GLESCapabilities& caps,
                                 const MG_External::GLESFunctionsTable& glesFuncs) {
            const String disabledNote = TimerQueryDisabledNote();
            if (!caps.SupportsDisjointTimerQuery) {
                builder.FailOptional(
                    "Timer queries",
                    "GL_EXT_disjoint_timer_query is unavailable. MobileGL has no GL_TIME_ELAPSED fallback." +
                        disabledNote);
                return;
            }
            // Every emit carries the extension-presence fact the old standalone
            // GL_EXT_disjoint_timer_query row showed, plus the probe outcome.
            const String extensionPresent = "GL_EXT_disjoint_timer_query extension present";
            // FailOptional: a driver that advertises the extension and then cannot serve a
            // query is broken in a way nothing substitutes for, but timing GPU work is not
            // something the backend needs in order to run.
            const auto fail = [&](const String& detail) {
                builder.FailOptional("Timer queries", extensionPresent + "; but " + detail + disabledNote);
            };

            if (!glesFuncs.glGenQueries || !glesFuncs.glDeleteQueries || !glesFuncs.glBeginQuery ||
                !glesFuncs.glEndQuery || !glesFuncs.glGetQueryObjectuiv || !glesFuncs.glGetQueryObjectui64vEXT ||
                !glesFuncs.glClearColor || !glesFuncs.glClear || !glesFuncs.glFlush || !glesFuncs.glFinish ||
                !glesFuncs.glGetError) {
                fail("the query entry points did not resolve through eglGetProcAddress");
                return;
            }

            // Drain stale errors so probe failures are attributable to the probe itself.
            while (glesFuncs.glGetError() != GL_NO_ERROR) {}

            GLuint queryId = 0;
            glesFuncs.glGenQueries(1, &queryId);
            if (queryId == 0) {
                fail("glGenQueries did not return a query object");
                return;
            }
            const ScopeGuard deleteQuery([&]() { glesFuncs.glDeleteQueries(1, &queryId); });

            glesFuncs.glBeginQuery(GL_TIME_ELAPSED_EXT, queryId);
            // Trivial workload inside the span: clear the 1x1 probe pbuffer and flush.
            glesFuncs.glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glesFuncs.glClear(GL_COLOR_BUFFER_BIT);
            glesFuncs.glFlush();
            glesFuncs.glEndQuery(GL_TIME_ELAPSED_EXT);
            glesFuncs.glFinish();

            const GLenum spanError = glesFuncs.glGetError();
            if (spanError != GL_NO_ERROR) {
                fail(format("GL error 0x{:x} while recording the GL_TIME_ELAPSED_EXT span", spanError));
                return;
            }

            // glFinish already drained the GPU, so a conforming driver reports the
            // result available immediately; the bounded loop only covers drivers
            // that latch availability lazily. Paced at ~100us per poll to match
            // the runtime GetQueryResult64 wait loop, bounding the worst case
            // at ~100ms so a broken driver cannot stall the POST.
            GLuint available = 0;
            for (Int attempt = 0; attempt < 1000 && available == 0; ++attempt) {
                glesFuncs.glGetQueryObjectuiv(queryId, GL_QUERY_RESULT_AVAILABLE, &available);
                if (available == 0) {
                    std::this_thread::sleep_for(std::chrono::microseconds(100));
                }
            }
            if (available == 0) {
                fail("GL_QUERY_RESULT_AVAILABLE never became true after glFinish "
                     "(1000 polls over ~100ms)");
                return;
            }

            GLuint64 elapsedNs = 0;
            glesFuncs.glGetQueryObjectui64vEXT(queryId, GL_QUERY_RESULT, &elapsedNs);
            const GLenum resultError = glesFuncs.glGetError();
            if (resultError != GL_NO_ERROR) {
                fail(format("GL error 0x{:x} while reading GL_QUERY_RESULT", resultError));
                return;
            }
            builder.Pass("Timer queries", extensionPresent +
                                              format("; timer query functional (probe observed {} ns)", elapsedNs) +
                                              disabledNote);
        }

        // Compiles + links a two-stage program on the probe context. Returns 0 on failure and writes a
        // human-readable reason into |detail|.
        GLuint CompileLinkProgram(const MG_External::GLESFunctionsTable& g, const char* vs, const char* fs,
                                  String& detail) {
            const auto compile = [&](GLenum stage, const char* src, GLuint& out) -> bool {
                out = g.glCreateShader(stage);
                if (out == 0) {
                    detail = "glCreateShader returned 0";
                    return false;
                }
                g.glShaderSource(out, 1, &src, nullptr);
                g.glCompileShader(out);
                GLint ok = GL_FALSE;
                g.glGetShaderiv(out, GL_COMPILE_STATUS, &ok);
                if (ok != GL_TRUE) {
                    GLchar log[512] = {};
                    GLsizei len = 0;
                    g.glGetShaderInfoLog(out, static_cast<GLsizei>(sizeof(log) - 1), &len, log);
                    detail = format("{} shader compile failed: {}", stage == GL_VERTEX_SHADER ? "vertex" : "fragment",
                                    len > 0 ? log : "(no info log)");
                    return false;
                }
                return true;
            };
            GLuint v = 0, f = 0;
            const ScopeGuard delV([&]() {
                if (v) g.glDeleteShader(v);
            });
            const ScopeGuard delF([&]() {
                if (f) g.glDeleteShader(f);
            });
            if (!compile(GL_VERTEX_SHADER, vs, v) || !compile(GL_FRAGMENT_SHADER, fs, f)) {
                return 0;
            }
            const GLuint prog = g.glCreateProgram();
            if (prog == 0) {
                detail = "glCreateProgram returned 0";
                return 0;
            }
            g.glAttachShader(prog, v);
            g.glAttachShader(prog, f);
            g.glLinkProgram(prog);
            GLint linked = GL_FALSE;
            g.glGetProgramiv(prog, GL_LINK_STATUS, &linked);
            if (linked != GL_TRUE) {
                detail = "program link failed";
                g.glDeleteProgram(prog);
                return 0;
            }
            return prog;
        }

        // "noperspective interpolation" row - a real correctness render, not just a compile. A viewport-
        // filling quad is drawn with strong perspective (left clip-w 1, right clip-w 8) and a varying that
        // runs 0..1 across it. At the screen center screen-linear interpolation gives 0.5 while perspective-
        // correct gives 1/(w+1) ~= 0.11, so reading the center texel tells the two apart. The varying is
        // carried either through the native `noperspective` qualifier (extension present) or through the
        // exact gl_Position.w / gl_FragCoord.w rewrite MobileGL applies when it is absent. Verdict:
        //   PASS  - extension present and the native noperspective result is screen-linear;
        //   WARN  - extension absent but the gl_Position.w/gl_FragCoord.w emulation renders screen-linear
        //           (correct, just the fallback path shipping shader packs hit on such devices);
        //   FAIL  - either path renders perspective-correct / wrong (noperspective does not actually work),
        //           or the program will not compile/link, or the render errors.
        // Requires the probe context to still be current.
        void ProbeGlesNoperspective(ReportBuilder& builder, const MG_External::GLESCapabilities& caps,
                                    const MG_External::GLESFunctionsTable& g) {
            const Bool native = caps.SupportsNoperspectiveInterpolation;
            const String pathNote = native ? "GL_NV_shader_noperspective_interpolation present (native path)"
                                           : "GL_NV_shader_noperspective_interpolation absent (gl_Position.w / "
                                             "gl_FragCoord.w emulation path)";
            // FailOptional: a shaderpack that declares a noperspective varying renders it wrong
            // and nothing stands in for the interpolation, but everything that does not use one
            // is unaffected, so the backend still runs.
            const auto fail = [&](const String& detail) {
                builder.FailOptional("noperspective interpolation", pathNote + "; " + detail);
            };

            if (!g.glCreateShader || !g.glShaderSource || !g.glCompileShader || !g.glGetShaderiv ||
                !g.glGetShaderInfoLog || !g.glDeleteShader || !g.glCreateProgram || !g.glAttachShader ||
                !g.glLinkProgram || !g.glGetProgramiv || !g.glUseProgram || !g.glDeleteProgram ||
                !g.glGenFramebuffers || !g.glBindFramebuffer || !g.glDeleteFramebuffers || !g.glGenRenderbuffers ||
                !g.glBindRenderbuffer || !g.glRenderbufferStorage || !g.glFramebufferRenderbuffer ||
                !g.glDeleteRenderbuffers || !g.glCheckFramebufferStatus || !g.glGenBuffers || !g.glBindBuffer ||
                !g.glBufferData || !g.glDeleteBuffers || !g.glGetAttribLocation || !g.glVertexAttribPointer ||
                !g.glEnableVertexAttribArray || !g.glViewport || !g.glClearColor || !g.glClear || !g.glDrawArrays ||
                !g.glReadPixels || !g.glFinish || !g.glGetError) {
                fail("the render entry points did not resolve through eglGetProcAddress");
                return;
            }

            // Match MobileGL's own ESSL target (the device's version). At #version 300 es some drivers
            // (Adreno) still treat `noperspective` as reserved even with the extension enabled; the ES 3.2
            // form the backend actually emits compiles. Emulated shaders are version-agnostic but use the
            // same header for consistency.
            const Int esslVer = caps.GLESVersion.Major * 100 + caps.GLESVersion.Minor * 10;
            const String header = format("#version {} es\n", esslVer >= 300 ? esslVer : 300);
            static const char* const kVsNativeBody = "#extension GL_NV_shader_noperspective_interpolation : require\n"
                                                     "in vec4 a_pos;\n"
                                                     "in float a_v;\n"
                                                     "noperspective out highp float v_out;\n"
                                                     "void main() { gl_Position = a_pos; v_out = a_v; }\n";
            static const char* const kFsNativeBody = "#extension GL_NV_shader_noperspective_interpolation : require\n"
                                                     "precision highp float;\n"
                                                     "noperspective in highp float v_out;\n"
                                                     "out vec4 fragColor;\n"
                                                     "void main() { fragColor = vec4(v_out, 0.0, 0.0, 1.0); }\n";
            // Exactly MobileGL's emulation (verified against EmulateNoPerspectivePass output): pre-multiply
            // the varying by clip-w in the vertex stage, recover with gl_FragCoord.w in the fragment stage,
            // no noperspective qualifier (so the driver interpolates it perspective-correct).
            static const char* const kVsEmuBody = "in vec4 a_pos;\n"
                                                  "in float a_v;\n"
                                                  "out highp float v_out;\n"
                                                  "void main() { gl_Position = a_pos; v_out = a_v * gl_Position.w; }\n";
            static const char* const kFsEmuBody =
                "precision highp float;\n"
                "in highp float v_out;\n"
                "out vec4 fragColor;\n"
                "void main() { fragColor = vec4(v_out * gl_FragCoord.w, 0.0, 0.0, 1.0); }\n";

            while (g.glGetError() != GL_NO_ERROR) {}

            const String vsSrc = header + (native ? kVsNativeBody : kVsEmuBody);
            const String fsSrc = header + (native ? kFsNativeBody : kFsEmuBody);
            String linkDetail;
            const GLuint prog = CompileLinkProgram(g, vsSrc.c_str(), fsSrc.c_str(), linkDetail);
            if (prog == 0) {
                fail(native
                         ? "a noperspective program failed to build though the extension is advertised: " + linkDetail
                         : "the emulation program failed to build: " + linkDetail);
                return;
            }
            const ScopeGuard delProg([&]() { g.glDeleteProgram(prog); });

            // 9x9 so the center texel (4,4) sits exactly at NDC (0,0).
            constexpr GLsizei kDim = 9;
            GLuint rbo = 0, fbo = 0, vbo = 0;
            g.glGenRenderbuffers(1, &rbo);
            const ScopeGuard delRbo([&]() {
                if (rbo) g.glDeleteRenderbuffers(1, &rbo);
            });
            g.glBindRenderbuffer(GL_RENDERBUFFER, rbo);
            g.glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kDim, kDim);
            g.glGenFramebuffers(1, &fbo);
            const ScopeGuard delFbo([&]() {
                if (fbo) {
                    g.glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    g.glDeleteFramebuffers(1, &fbo);
                }
            });
            g.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            g.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);
            if (g.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                fail("the probe framebuffer is incomplete");
                return;
            }

            // Interleaved [vec4 clip-pos, float v]. Left w=1, right w=8; x/y pre-multiplied by w so the quad
            // still fills NDC after the perspective divide.
            const GLfloat verts[] = {
                -1.f, -1.f, 0.f, 1.f, 0.f, //
                8.f,  -8.f, 0.f, 8.f, 1.f, //
                -1.f, 1.f,  0.f, 1.f, 0.f, //
                8.f,  8.f,  0.f, 8.f, 1.f, //
            };
            g.glGenBuffers(1, &vbo);
            const ScopeGuard delVbo([&]() {
                if (vbo) g.glDeleteBuffers(1, &vbo);
            });
            g.glBindBuffer(GL_ARRAY_BUFFER, vbo);
            g.glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);

            g.glUseProgram(prog);
            const GLint posLoc = g.glGetAttribLocation(prog, "a_pos");
            const GLint vLoc = g.glGetAttribLocation(prog, "a_v");
            if (posLoc < 0 || vLoc < 0) {
                fail("the probe vertex attributes did not resolve");
                return;
            }
            g.glEnableVertexAttribArray(static_cast<GLuint>(posLoc));
            g.glVertexAttribPointer(static_cast<GLuint>(posLoc), 4, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat),
                                    reinterpret_cast<const void*>(0));
            g.glEnableVertexAttribArray(static_cast<GLuint>(vLoc));
            g.glVertexAttribPointer(static_cast<GLuint>(vLoc), 1, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat),
                                    reinterpret_cast<const void*>(4 * sizeof(GLfloat)));

            g.glViewport(0, 0, kDim, kDim);
            g.glClearColor(0.f, 0.f, 0.f, 1.f);
            g.glClear(GL_COLOR_BUFFER_BIT);
            g.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            g.glFinish();

            const GLenum drawError = g.glGetError();
            if (drawError != GL_NO_ERROR) {
                fail(format("GL error 0x{:x} while rendering the probe quad", drawError));
                return;
            }

            GLubyte center[4] = {};
            g.glReadPixels(kDim / 2, kDim / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center);
            const GLenum readError = g.glGetError();
            if (readError != GL_NO_ERROR) {
                fail(format("GL error 0x{:x} while reading the probe pixel back", readError));
                return;
            }

            // At the center: screen-linear -> 0.5 (~128); perspective-correct -> 1/(8+1) ~= 0.111 (~28).
            const float observed = static_cast<float>(center[0]) / 255.0f;
            const int observedByte = center[0];
            constexpr float kScreenLinear = 0.5f;
            const bool screenLinear = observed > 0.5f * (kScreenLinear + 1.0f / 9.0f); // midpoint ~= 0.306
            if (!screenLinear) {
                fail(format("the center texel read {} (~{:.3f}); expected the screen-linear ~0.5 - "
                            "interpolation came out perspective-correct, so noperspective does not work here",
                            observedByte, observed));
                return;
            }
            if (native) {
                builder.Pass(
                    "noperspective interpolation",
                    pathNote + format("; native noperspective renders screen-linear (center {} ~= 0.5)", observedByte));
            } else {
                builder.Warn("noperspective interpolation",
                             pathNote + format("; the emulation renders screen-linear correctly (center {} ~= 0.5), "
                                               "but this is the fallback path with less driver coverage",
                                               observedByte));
            }
        }

        // No real ES driver renders to a three-channel image, but desktop GL applications ask for
        // one constantly - Complementary Reimagined's colortex1 is GL_RGB8_SNORM and its colortex2
        // is GL_RGB16F, and Iris refuses to load when a framebuffer built from them is not
        // COMPLETE. DirectGLES substitutes the four-channel sibling, and this row names the
        // outcome per format so the failure mode is a five-second read instead of an
        // investigation. Answered from the capability cache that was just probed on this very
        // driver, so it costs no extra GL work.
        void ReportThreeChannelColorAttachments(ReportBuilder& builder, const MG_External::GLESCapabilities& caps,
                                                const MG_Backend::FormatCapabilityCache& cache) {
            // GL_RGB8 is the control: it is ES-core renderable, and it is exactly why BSL loads on
            // the same driver where Complementary does not. The rest are one representative of
            // each widening class - signed-normalized, half float, 32-bit float, sRGB, integer -
            // so the row says which CLASS of shaderpack target a device cannot serve rather than
            // just "three-channel formats".
            constexpr TextureInternalFormat kProbedFormats[] = {
                TextureInternalFormat::RGB8,   TextureInternalFormat::RGB8Snorm, TextureInternalFormat::RGB16F,
                TextureInternalFormat::RGB32F, TextureInternalFormat::SRGB8,     TextureInternalFormat::RGB8UI};
            const SizeT targetIndex = MG_Backend::GetFormatCapabilityTargetIndex(TextureTarget::Texture2D);
            const Flags<PixelFormatNormalizeOptionBit> renderTargetOptions =
                MG_Backend::DirectGLES::TextureImpl::GetRenderTargetNormalizeOptions(caps, targetIndex);

            String nativeList;
            String widenedList;
            String unusableList;
            // GL_RGB8 is color-renderable in ES 3.0 CORE. A driver that answers no to it is
            // broken (or the probe itself is), and that is the ONLY three-channel verdict that
            // deserves a FAIL on its own - see the verdict block below.
            Bool controlFormatBroken = false;
            const auto append = [](String& list, const String& entry) {
                if (!list.empty()) list += ", ";
                list += entry;
            };

            for (const TextureInternalFormat probedFormat : kProbedFormats) {
                const SizeT formatIndex = static_cast<SizeT>(probedFormat);
                const String name = MG_Util::ConvertTextureInternalFormatToString(probedFormat);
                if (MG_Backend::HasFormatCapability(cache.FullCaps[targetIndex][formatIndex],
                                                    MG_Backend::FormatCapability::FramebufferRenderable)) {
                    append(nativeList, name);
                    continue;
                }
                if (probedFormat == TextureInternalFormat::RGB8) {
                    controlFormatBroken = true;
                }
                if (MG_Backend::HasFormatCapability(cache.CaveatCaps[targetIndex][formatIndex],
                                                    MG_Backend::FormatCapability::FramebufferRenderable)) {
                    GLenum widenedInternalFormat = GL_UNKNOWN_MGL;
                    MG_Util::TextureFormatProcessor::NormalizePixelFormat(
                        MG_Util::ConvertTextureInternalFormatToGLEnum(probedFormat), renderTargetOptions,
                        &widenedInternalFormat, nullptr, nullptr);
                    append(widenedList, name + " to " + MG_Util::ConvertGLEnumToString(widenedInternalFormat));
                    continue;
                }
                append(unusableList, name);
            }

            String detail;
            if (!nativeList.empty()) detail += "renderable natively: " + nativeList;
            if (!widenedList.empty()) {
                if (!detail.empty()) detail += "; ";
                detail += "widened to stay renderable: " + widenedList;
            }
            if (!unusableList.empty()) {
                if (!detail.empty()) detail += "; ";
                detail += "not renderable and no substitute available: " + unusableList;
            }

            // The verdict deliberately does NOT track "every probed format came out usable".
            //
            // GL_RGB32F widens to GL_RGBA32F, and GL_RGBA32F is color-renderable only under
            // GL_EXT_color_buffer_float. A perfectly healthy half-float-only driver (the common
            // mobile shape: EXT_color_buffer_half_float and nothing more) therefore reports
            // GL_RGB32F as unusable while every format a shaderpack actually renders into works.
            // FAILing that device would make the POST's hardest verdict fire on a configuration
            // MobileGL runs fine on, which is exactly how a report stops being read.
            //
            // So FAIL is reserved for the two answers that really are broken:
            //   * the ES-core control (GL_RGB8) is not renderable - the probe or the driver is
            //     wrong about something much more basic than three-channel widening; and
            //   * a widenable format has no usable fallback ON A DRIVER THAT ADVERTISES
            //     GL_EXT_color_buffer_float - the extension promises the widened float targets
            //     are renderable, so a gap here is a real, unexplained refusal.
            // Everything else is a WARN carrying the exact per-format status, which is what the
            // row is for. The "no float render targets at all" case is already a FAIL of its own
            // on the GL_EXT_color_buffer_float row above; repeating it here would only double-count.
            if (controlFormatBroken) {
                builder.Fail("Three-channel color attachments",
                             detail + " - GL_RGB8 is color-renderable in OpenGL ES 3.0 core, so a driver "
                                      "that refuses it cannot render to ANY three-channel attachment and the "
                                      "capability probe itself is suspect");
            } else if (!unusableList.empty() && caps.SupportsColorBufferFloat) {
                builder.Fail("Three-channel color attachments",
                             detail + " - GL_EXT_color_buffer_float is supported, so the widened "
                                      "four-channel float targets are required to be renderable; a framebuffer "
                                      "using one of the formats above still reports GL_FRAMEBUFFER_UNSUPPORTED, "
                                      "which Iris turns into a hard load failure");
            } else if (!unusableList.empty()) {
                builder.Warn("Three-channel color attachments",
                             detail + " - without GL_EXT_color_buffer_float the 32-bit float widening has no "
                                      "renderable target left, so a shaderpack asking for one of the formats "
                                      "above gets GL_FRAMEBUFFER_UNSUPPORTED; the half-float and fixed-point "
                                      "ones above still work");
            } else if (!widenedList.empty()) {
                builder.Warn("Three-channel color attachments",
                             detail + " - the substitution costs the extra alpha channel's memory and is "
                                      "hidden from the application by a swizzle that sets alpha to one");
            } else {
                builder.Pass("Three-channel color attachments", detail);
            }
        }

        // Everything the "MobileGL reported ..." rows need from the GLES device probe.
        struct GlesProbeSummary {
            Bool capsValid = false;
            MG_External::GLESCapabilities caps{};
        };
    } // namespace

    // The GLES device probe proper. Split out of RunGlesDriverPost so that the
    // "MobileGL reported ..." rows are appended on every path (including early
    // probe failures) before the report is finalized.
    //
    // The whole EGL bring-up chain (library load, display init, API bind, config,
    // pbuffer surface, context) is one "ES3 context" row. The detail accumulates one
    // completed-stage description per stage so no sub-fact of the old per-stage rows
    // is lost: PASS enumerates every stage's result, FAIL lists the stages that
    // completed and then names the exact stage that broke with its detail string.
    static void ProbeGlesDriver(ReportBuilder& builder, GlesProbeSummary& summary) {
        String chain;
        const auto stageDone = [&](const String& description) {
            if (!chain.empty()) {
                chain += "; ";
            }
            chain += description;
        };
        const auto failStage = [&](const String& stage, const String& detail) {
            builder.Fail("ES3 context", (chain.empty() ? "" : chain + "; but ") + stage + ": " + detail);
        };

        MG_External::EGLFunctionsTable eglFuncs{};
        BackendLoader::AcquireEGLFunctions(eglFuncs);
        const Bool eglLoaded = eglFuncs.eglGetDisplay && eglFuncs.eglInitialize && eglFuncs.eglBindAPI &&
                               eglFuncs.eglChooseConfig && eglFuncs.eglCreatePbufferSurface &&
                               eglFuncs.eglCreateContext && eglFuncs.eglMakeCurrent && eglFuncs.eglDestroySurface &&
                               eglFuncs.eglDestroyContext && eglFuncs.eglTerminate && eglFuncs.eglGetProcAddress;
        if (!eglLoaded) {
            failStage("EGL library", "libEGL.so or one of its required entry points is missing");
            return;
        }
        stageDone("libEGL.so loaded with all required entry points");

        EGLDisplay display = eglFuncs.eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY) {
            failStage("EGL display", "eglGetDisplay returned EGL_NO_DISPLAY");
            return;
        }
        EGLint eglMajor = 0;
        EGLint eglMinor = 0;
        if (!eglFuncs.eglInitialize(display, &eglMajor, &eglMinor)) {
            failStage("EGL display", "eglInitialize failed on the default display" + EGLErrorSuffix(eglFuncs));
            return;
        }
        stageDone(format("EGL {}.{} initialized on the default display", eglMajor, eglMinor));
        builder.report.available = true;

        EGLSurface surface = EGL_NO_SURFACE;
        EGLContext context = EGL_NO_CONTEXT;
        const ScopeGuard eglTeardown([&]() {
            eglFuncs.eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (surface != EGL_NO_SURFACE) {
                eglFuncs.eglDestroySurface(display, surface);
            }
            if (context != EGL_NO_CONTEXT) {
                eglFuncs.eglDestroyContext(display, context);
            }
            // eglTerminate is deliberately not called: the probe shares EGL_DEFAULT_DISPLAY with
            // the process UI renderer (HWUI), and terminating it can invalidate the UI's EGL
            // objects on pre-refcounting Android builds. Unbinding and destroying our own
            // surface/context is sufficient cleanup.
        });
        do {
            if (!eglFuncs.eglBindAPI(EGL_OPENGL_ES_API)) {
                failStage("OpenGL ES API bind", "eglBindAPI(EGL_OPENGL_ES_API) failed" + EGLErrorSuffix(eglFuncs));
                break;
            }
            stageDone("eglBindAPI(EGL_OPENGL_ES_API) succeeded");

            const EGLint configAttribs[] = {EGL_SURFACE_TYPE,
                                            EGL_PBUFFER_BIT,
                                            EGL_RENDERABLE_TYPE,
                                            EGL_OPENGL_ES3_BIT,
                                            EGL_RED_SIZE,
                                            8,
                                            EGL_GREEN_SIZE,
                                            8,
                                            EGL_BLUE_SIZE,
                                            8,
                                            EGL_ALPHA_SIZE,
                                            8,
                                            EGL_NONE};
            EGLConfig config = nullptr;
            EGLint numConfigs = 0;
            if (!eglFuncs.eglChooseConfig(display, configAttribs, &config, 1, &numConfigs)) {
                failStage("ES3 RGBA8888 pbuffer config", "eglChooseConfig failed" + EGLErrorSuffix(eglFuncs));
                break;
            }
            if (numConfigs < 1) {
                // No EGL error suffix here: eglChooseConfig succeeded, so it would read EGL_SUCCESS.
                failStage("ES3 RGBA8888 pbuffer config", "no ES3-capable RGBA8888 pbuffer config");
                break;
            }
            stageDone("ES3-renderable RGBA8888 pbuffer config found");

            const EGLint surfaceAttribs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            surface = eglFuncs.eglCreatePbufferSurface(display, config, surfaceAttribs);
            if (surface == EGL_NO_SURFACE) {
                failStage("1x1 pbuffer surface", "eglCreatePbufferSurface failed" + EGLErrorSuffix(eglFuncs));
                break;
            }
            stageDone("1x1 probe surface created");

            const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
            context = eglFuncs.eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
            if (context == EGL_NO_CONTEXT) {
                failStage("OpenGL ES 3 context", "eglCreateContext failed" + EGLErrorSuffix(eglFuncs));
                break;
            }
            if (!eglFuncs.eglMakeCurrent(display, surface, surface, context)) {
                failStage("OpenGL ES 3 context", "eglMakeCurrent failed" + EGLErrorSuffix(eglFuncs));
                break;
            }
            stageDone("ES 3 context created and made current");
            builder.Pass("ES3 context", chain);

            MG_External::GLESFunctionsTable glesFuncs{};
            BackendLoader::AcquireGLESFunctions(glesFuncs, eglFuncs.eglGetProcAddress);
            if (!BackendLoader::FillInGLESCapabilities(summary.caps, glesFuncs)) {
                builder.Fail("GLES capability query",
                             "required GLES entry points could not be resolved through eglGetProcAddress");
                break;
            }
            summary.capsValid = true;
            const MG_External::GLESCapabilities& caps = summary.caps;
            builder.report.rendererInfo = format("{} ({})", caps.GLESRendererString, caps.GLESVersionString);
            EvaluateGlesChecklist(builder, caps, glesFuncs);
            ProbeGlesTimerQuery(builder, caps, glesFuncs);
            ProbeGlesNoperspective(builder, caps, glesFuncs);
            ReportShaderSubgroups(
                builder, caps.SupportsShaderSubgroup,
                caps.SupportsShaderSubgroup
                    ? format("GL_KHR_shader_subgroup, subgroup size {}, stages 0x{:x}, features 0x{:x} (advertised: "
                             "0x{:x}, what ESSL output can spell)",
                             caps.SubgroupSize, caps.SubgroupSupportedStages, caps.SubgroupSupportedFeatures,
                             caps.SubgroupSupportedFeatures & MG_Backend::DirectGLES::kEsslPrintableSubgroupFeatures)
                    : String());
            builder.report.formatCapabilities.emplace();
            MG_Backend::DirectGLES::PopulateFormatCapabilities(glesFuncs, caps,
                                                               builder.report.formatCapabilities.value());
            ReportThreeChannelColorAttachments(builder, caps, builder.report.formatCapabilities.value());
            // The "Known Driver Bugs" section. Deliberately last, and deliberately not a
            // builder.Pass/Warn/Fail row: these are not capability checks and they must not move
            // the backend verdict, which is about whether the backend can RUN on this driver.
            // Only bugs the device actually has come back, so a clean driver adds nothing here.
            builder.report.knownDriverBugs = CollectGlesKnownDriverBugs(glesFuncs);
            // Measured by FillInGLESCapabilities, which already ran SelfTest::ProbeTextureBufferRange.
            if (Optional<DriverBugFinding> finding = DescribeTextureBufferRangeBug(caps.TextureBufferRangeSupport)) {
                builder.report.knownDriverBugs.push_back(Move(*finding));
            }
        } while (false);
    }

    BackendPostReport RunGlesDriverPost() {
        MGLOG_I("Driver POST: probing the device GLES driver");
        ReportBuilder builder;
        GlesProbeSummary summary;
        ProbeGlesDriver(builder, summary);

        // "MobileGL reported ..." rows: what applications running on the DirectGLES
        // backend (Espryt) would see. The backend API version string and the extension
        // list are built from the probe's own capability data through the same helpers
        // the real backend uses, so they cannot drift.
        Optional<String> backendApiVersionString;
        Optional<String> advertisedExtensions;
        if (summary.capsValid) {
            backendApiVersionString = MG_Backend::DirectGLES::FormatBackendAPIVersionString(
                summary.caps.GLESRendererString, summary.caps.GLESVersion.Major, summary.caps.GLESVersion.Minor);
            Vector<GLExtension> extensions = MG_Backend::DirectGLES::BuildAdvertisedExtensions(
                summary.caps.SupportsDisjointTimerQuery, summary.caps.SupportsTextureFilterAnisotropy,
                summary.caps.SupportsDrawIndirect, BackendLoader::SupportsNonZeroIndirectBaseInstance(summary.caps),
                summary.caps.SupportsTextureView, summary.caps.SupportsTextureCubeMapArray);
            if (MG_Backend::DirectGLES::ResolveEsprytSubgroupImplementation(summary.caps) !=
                MG_Backend::SubgroupImplementation::None) {
                extensions.push_back(E_GL_KHR_shader_subgroup);
            }
            advertisedExtensions = JoinAdvertisedExtensions(extensions);
        }
        AppendMobileGLReportedRows(builder, MG_Backend::DirectGLES::GetRendererIdentity(), backendApiVersionString,
                                   advertisedExtensions);

        builder.Finalize();
        MGLOG_I("Driver POST: GLES verdict = %s", builder.report.verdict.c_str());
        return builder.report;
    }
} // namespace MobileGL::MG_Util::SelfTest
