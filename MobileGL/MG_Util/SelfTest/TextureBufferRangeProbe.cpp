// MobileGL - MobileGL/MG_Util/SelfTest/TextureBufferRangeProbe.cpp
// Copyright (c) 2026-2027 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "TextureBufferRangeProbe.h"

#include <MG_Util/Debug/Log.h>

#include <algorithm>
#include <numeric>

namespace MobileGL::MG_Util::SelfTest {
    namespace {
        using MG_External::GLESCapabilities;
        using MG_External::GLESFunctionsTable;
        using Verdict = GLESCapabilities::TextureBufferRangeVerdict;

        constexpr const char* kProbeName = "texture buffer range";
        constexpr Uint32 kTexelTag = 0x5A000000u;
        constexpr GLsizeiptr kRangeBytes = 16;
        // Far above any real GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT (the GL maximum is 256): a driver
        // answer beyond it is not trusted with an allocation.
        constexpr GLint kMaxProbedAlignment = 4096;

        Bool HasEveryEntryPoint(const GLESFunctionsTable& gl) {
            return gl.glCreateShader && gl.glShaderSource && gl.glCompileShader && gl.glGetShaderiv &&
                   gl.glGetShaderInfoLog && gl.glDeleteShader && gl.glCreateProgram && gl.glAttachShader &&
                   gl.glLinkProgram && gl.glGetProgramiv && gl.glDeleteProgram && gl.glUseProgram && gl.glGenBuffers &&
                   gl.glBindBuffer && gl.glBufferData && gl.glDeleteBuffers && gl.glGenTextures && gl.glBindTexture &&
                   gl.glDeleteTextures && gl.glActiveTexture && gl.glGenVertexArrays && gl.glBindVertexArray &&
                   gl.glDeleteVertexArrays && gl.glGenFramebuffers && gl.glBindFramebuffer &&
                   gl.glFramebufferRenderbuffer && gl.glCheckFramebufferStatus && gl.glDeleteFramebuffers &&
                   gl.glGenRenderbuffers && gl.glBindRenderbuffer && gl.glRenderbufferStorage &&
                   gl.glDeleteRenderbuffers && gl.glViewport && gl.glDrawArrays && gl.glReadPixels &&
                   gl.glGetIntegerv && gl.glGetBooleanv && gl.glIsEnabled && gl.glEnable && gl.glDisable &&
                   gl.glColorMask && gl.glPixelStorei && gl.glGetError;
        }

        void Drain(const GLESFunctionsTable& gl) {
            for (Int i = 0; i < 32 && gl.glGetError() != GL_NO_ERROR; ++i) {}
        }

        // The ESSL header the tier's buffer textures need: core at 320, a directive below it.
        const char* ShaderHeader(GLESCapabilities::TextureBufferTier tier) {
            using Tier = GLESCapabilities::TextureBufferTier;
            switch (tier) {
            case Tier::CoreEs32:
                return "#version 320 es\n";
            case Tier::ExtensionEXT:
                return "#version 310 es\n#extension GL_EXT_texture_buffer : require\n";
            case Tier::ExtensionOES:
                return "#version 310 es\n#extension GL_OES_texture_buffer : require\n";
            case Tier::None:
            default:
                return nullptr;
            }
        }

        GLuint CompileStage(const GLESFunctionsTable& gl, GLenum stage, const String& source) {
            const GLuint shader = gl.glCreateShader(stage);
            if (shader == 0) return 0;
            const char* text = source.c_str();
            gl.glShaderSource(shader, 1, &text, nullptr);
            gl.glCompileShader(shader);
            GLint compiled = GL_FALSE;
            gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
            if (compiled == GL_FALSE) {
                char log[512] = {0};
                gl.glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(log) - 1), nullptr, log);
                MGLOG_I("[post] %s probe: a stage did not compile: %s", kProbeName, log);
                gl.glDeleteShader(shader);
                return 0;
            }
            return shader;
        }

        GLuint BuildProgram(const GLESFunctionsTable& gl, const char* header) {
            const String vertex = String(header) + "void main() {\n"
                                                   "    vec2 p = vec2(float((gl_VertexID & 1) * 4) - 1.0,\n"
                                                   "                  float((gl_VertexID & 2) * 2) - 1.0);\n"
                                                   "    gl_Position = vec4(p, 0.0, 1.0);\n"
                                                   "}\n";
            const String fragment = String(header) +
                                    "precision highp float;\n"
                                    "precision highp int;\n"
                                    "layout(binding = 0) uniform highp usamplerBuffer mg_probeTexels;\n"
                                    "layout(location = 0) out highp uvec4 mg_probeColor;\n"
                                    "void main() {\n"
                                    "    mg_probeColor = uvec4(texelFetch(mg_probeTexels, 0).r,\n"
                                    "                          texelFetch(mg_probeTexels, 1).r, 0u, 1u);\n"
                                    "}\n";
            const GLuint vs = CompileStage(gl, GL_VERTEX_SHADER, vertex);
            const GLuint fs = vs != 0 ? CompileStage(gl, GL_FRAGMENT_SHADER, fragment) : 0;
            GLuint program = 0;
            if (vs != 0 && fs != 0) {
                program = gl.glCreateProgram();
                if (program != 0) {
                    gl.glAttachShader(program, vs);
                    gl.glAttachShader(program, fs);
                    gl.glLinkProgram(program);
                    GLint linked = GL_FALSE;
                    gl.glGetProgramiv(program, GL_LINK_STATUS, &linked);
                    if (linked == GL_FALSE) {
                        MGLOG_I("[post] %s probe: the program did not link", kProbeName);
                        gl.glDeleteProgram(program);
                        program = 0;
                    }
                }
            }
            if (vs != 0) gl.glDeleteShader(vs);
            if (fs != 0) gl.glDeleteShader(fs);
            return program;
        }

        // Everything the probe disturbs, put back on the way out.
        struct SavedState {
            GLint program = 0, vertexArray = 0, drawFramebuffer = 0, readFramebuffer = 0, renderbuffer = 0;
            GLint activeTexture = GL_TEXTURE0, textureBuffer = 0, bufferBinding = 0, packBuffer = 0;
            GLint packAlignment = 4, packRowLength = 0, packSkipPixels = 0, packSkipRows = 0;
            GLint viewport[4] = {0, 0, 0, 0};
            GLboolean colorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
            GLboolean scissorTest = GL_FALSE, rasterizerDiscard = GL_FALSE, cullFace = GL_FALSE;
            GLboolean depthTest = GL_FALSE, blend = GL_FALSE;

            void Save(const GLESFunctionsTable& gl) {
                gl.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
                gl.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
                gl.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
                gl.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
                gl.glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
                gl.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
                gl.glActiveTexture(GL_TEXTURE0);
                gl.glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &textureBuffer);
                gl.glGetIntegerv(GL_TEXTURE_BUFFER_BINDING, &bufferBinding);
                gl.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
                gl.glGetIntegerv(GL_PACK_ALIGNMENT, &packAlignment);
                gl.glGetIntegerv(GL_PACK_ROW_LENGTH, &packRowLength);
                gl.glGetIntegerv(GL_PACK_SKIP_PIXELS, &packSkipPixels);
                gl.glGetIntegerv(GL_PACK_SKIP_ROWS, &packSkipRows);
                gl.glGetIntegerv(GL_VIEWPORT, viewport);
                gl.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
                scissorTest = gl.glIsEnabled(GL_SCISSOR_TEST);
                rasterizerDiscard = gl.glIsEnabled(GL_RASTERIZER_DISCARD);
                cullFace = gl.glIsEnabled(GL_CULL_FACE);
                depthTest = gl.glIsEnabled(GL_DEPTH_TEST);
                blend = gl.glIsEnabled(GL_BLEND);
            }

            static void SetEnabled(const GLESFunctionsTable& gl, GLenum cap, GLboolean enabled) {
                if (enabled != GL_FALSE)
                    gl.glEnable(cap);
                else
                    gl.glDisable(cap);
            }

            void Restore(const GLESFunctionsTable& gl) const {
                gl.glUseProgram(static_cast<GLuint>(program));
                gl.glBindVertexArray(static_cast<GLuint>(vertexArray));
                gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer));
                gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFramebuffer));
                gl.glBindRenderbuffer(GL_RENDERBUFFER, static_cast<GLuint>(renderbuffer));
                gl.glActiveTexture(GL_TEXTURE0);
                gl.glBindTexture(GL_TEXTURE_BUFFER, static_cast<GLuint>(textureBuffer));
                gl.glActiveTexture(static_cast<GLenum>(activeTexture));
                gl.glBindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(bufferBinding));
                gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
                gl.glPixelStorei(GL_PACK_ALIGNMENT, packAlignment);
                gl.glPixelStorei(GL_PACK_ROW_LENGTH, packRowLength);
                gl.glPixelStorei(GL_PACK_SKIP_PIXELS, packSkipPixels);
                gl.glPixelStorei(GL_PACK_SKIP_ROWS, packSkipRows);
                gl.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                gl.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
                SetEnabled(gl, GL_SCISSOR_TEST, scissorTest);
                SetEnabled(gl, GL_RASTERIZER_DISCARD, rasterizerDiscard);
                SetEnabled(gl, GL_CULL_FACE, cullFace);
                SetEnabled(gl, GL_DEPTH_TEST, depthTest);
                SetEnabled(gl, GL_BLEND, blend);
            }
        };

        // Draws one pixel through the view bound to unit 0 and returns its first two channels.
        Bool DrawAndRead(const GLESFunctionsTable& gl, Uint32 (&texels)[2]) {
            gl.glDrawArrays(GL_TRIANGLES, 0, 3);
            GLuint pixel[4] = {0, 0, 0, 0};
            gl.glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, pixel);
            if (gl.glGetError() != GL_NO_ERROR) return false;
            texels[0] = pixel[0];
            texels[1] = pixel[1];
            return true;
        }
    } // namespace

    const char* TextureBufferRangeVerdictName(Verdict verdict) {
        switch (verdict) {
        case Verdict::Honored:
            return "honored";
        case Verdict::OffsetIgnored:
            return "offset ignored";
        case Verdict::Inconclusive:
            return "inconclusive";
        case Verdict::NotRun:
        default:
            return "not run";
        }
    }

    Optional<DriverBugFinding> DescribeTextureBufferRangeBug(Verdict verdict) {
        if (verdict != Verdict::OffsetIgnored) return std::nullopt;
        return DriverBugFinding{
            "glTexBufferRange views ignore their offset", DriverBugVerdict::Unfixable,
            "A glTexBufferRange view reads from the start of the buffer instead of from its offset. MobileGL "
            "does not advertise GL_ARB_texture_buffer_range, but GL 4.3 core glTexBufferRange calls still reach "
            "the driver unchanged."};
    }

    Verdict ProbeTextureBufferRange(const GLESCapabilities& caps, const GLESFunctionsTable& gl) {
        const auto texBuffer = BackendLoader::SelectTexBufferEntryPoint(caps, gl);
        const auto texBufferRange = BackendLoader::SelectTexBufferRangeEntryPoint(caps, gl);
        const char* header = ShaderHeader(caps.TextureBufferSupport);
        if (texBuffer == nullptr || texBufferRange == nullptr || header == nullptr || !HasEveryEntryPoint(gl)) {
            return Verdict::NotRun;
        }
        const GLint alignment = std::max(1, caps.TextureBufferOffsetAlignment);
        if (alignment > kMaxProbedAlignment) {
            MGLOG_I("[post] %s probe: GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT = %d is not plausible", kProbeName, alignment);
            return Verdict::Inconclusive;
        }
        const GLintptr offset = std::lcm(static_cast<GLintptr>(alignment), static_cast<GLintptr>(sizeof(Uint32)));
        const SizeT texelCount = static_cast<SizeT>(offset + kRangeBytes) / sizeof(Uint32);
        Vector<Uint32> words(texelCount);
        for (SizeT i = 0; i < texelCount; ++i) {
            words[i] = kTexelTag | static_cast<Uint32>(i);
        }
        const SizeT offsetTexel = static_cast<SizeT>(offset) / sizeof(Uint32);

        Drain(gl);
        SavedState saved;
        saved.Save(gl);

        const GLuint program = BuildProgram(gl, header);
        GLuint vao = 0, buffer = 0, framebuffer = 0, renderbuffer = 0;
        GLuint textures[2] = {0, 0}; // [0] whole-buffer control, [1] range subject
        Verdict verdict = Verdict::Inconclusive;
        if (program != 0) {
            gl.glGenVertexArrays(1, &vao);
            gl.glGenBuffers(1, &buffer);
            gl.glGenTextures(2, textures);
            gl.glGenFramebuffers(1, &framebuffer);
            gl.glGenRenderbuffers(1, &renderbuffer);

            gl.glBindBuffer(GL_TEXTURE_BUFFER, buffer);
            gl.glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(words.size() * sizeof(Uint32)), words.data(),
                            GL_STATIC_DRAW);
            gl.glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
            gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA32UI, 1, 1);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
            gl.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            gl.glPixelStorei(GL_PACK_ALIGNMENT, 4);
            gl.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
            gl.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
            gl.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
            gl.glViewport(0, 0, 1, 1);
            gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glDisable(GL_RASTERIZER_DISCARD);
            gl.glDisable(GL_CULL_FACE);
            gl.glDisable(GL_DEPTH_TEST);
            gl.glDisable(GL_BLEND);
            gl.glUseProgram(program);
            gl.glBindVertexArray(vao);
            gl.glActiveTexture(GL_TEXTURE0);

            Uint32 control[2] = {0, 0};
            Uint32 subject[2] = {0, 0};
            const Bool ready = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE &&
                               gl.glGetError() == GL_NO_ERROR;
            Bool controlRead = false;
            Bool subjectRead = false;
            if (ready) {
                gl.glBindTexture(GL_TEXTURE_BUFFER, textures[0]);
                texBuffer(GL_TEXTURE_BUFFER, GL_R32UI, buffer);
                controlRead = DrawAndRead(gl, control);
            }
            if (controlRead) {
                gl.glBindTexture(GL_TEXTURE_BUFFER, textures[1]);
                texBufferRange(GL_TEXTURE_BUFFER, GL_R32UI, buffer, offset, kRangeBytes);
                subjectRead = gl.glGetError() == GL_NO_ERROR && DrawAndRead(gl, subject);
            }
            const Bool controlPassed = controlRead && control[0] == words[0] && control[1] == words[1];
            if (!controlPassed) {
                MGLOG_I("[post] %s probe reached no verdict: the whole-buffer control read 0x%08x 0x%08x", kProbeName,
                        control[0], control[1]);
            } else if (!subjectRead) {
                MGLOG_I("[post] %s probe reached no verdict: the range view raised a GL error", kProbeName);
            } else if (subject[0] == words[offsetTexel] && subject[1] == words[offsetTexel + 1]) {
                verdict = Verdict::Honored;
            } else if (subject[0] == words[0] && subject[1] == words[1]) {
                verdict = Verdict::OffsetIgnored;
            } else {
                MGLOG_I("[post] %s probe reached no verdict: the range view read 0x%08x 0x%08x", kProbeName, subject[0],
                        subject[1]);
            }
            MGLOG_I("[post] %s probe: offset %lld (alignment %d): %s", kProbeName, static_cast<long long>(offset),
                    alignment, TextureBufferRangeVerdictName(verdict));
        }

        saved.Restore(gl);
        if (program != 0) gl.glDeleteProgram(program);
        if (vao != 0) gl.glDeleteVertexArrays(1, &vao);
        if (buffer != 0) gl.glDeleteBuffers(1, &buffer);
        if (textures[0] != 0 || textures[1] != 0) gl.glDeleteTextures(2, textures);
        if (framebuffer != 0) gl.glDeleteFramebuffers(1, &framebuffer);
        if (renderbuffer != 0) gl.glDeleteRenderbuffers(1, &renderbuffer);
        Drain(gl);
        return verdict;
    }
} // namespace MobileGL::MG_Util::SelfTest
