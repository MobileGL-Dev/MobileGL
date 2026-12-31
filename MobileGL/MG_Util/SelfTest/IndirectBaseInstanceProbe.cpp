// MobileGL - MobileGL/MG_Util/SelfTest/IndirectBaseInstanceProbe.cpp
// Copyright (c) 2026-2027 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "IndirectBaseInstanceProbe.h"

#include <MG_Util/Debug/Log.h>

namespace MobileGL::MG_Util::SelfTest {
    namespace {
        using MG_External::GLESFunctionsTable;

        constexpr GLuint kProbeBaseInstance = 5;
        constexpr GLint kValueBase = 100;
        constexpr GLint kInstanceValueCount = 8;

        Bool HasEveryEntryPoint(const GLESFunctionsTable& f) {
            return f.glDrawArraysIndirect && f.glDrawElementsIndirect && f.glVertexAttribIPointer &&
                   f.glVertexAttribDivisor && f.glEnableVertexAttribArray && f.glCreateShader && f.glShaderSource &&
                   f.glCompileShader && f.glGetShaderiv && f.glDeleteShader && f.glCreateProgram && f.glAttachShader &&
                   f.glLinkProgram && f.glGetProgramiv && f.glDeleteProgram && f.glUseProgram && f.glGenBuffers &&
                   f.glBindBuffer && f.glBufferData && f.glDeleteBuffers && f.glGenVertexArrays &&
                   f.glBindVertexArray && f.glDeleteVertexArrays && f.glGenFramebuffers && f.glBindFramebuffer &&
                   f.glFramebufferRenderbuffer && f.glCheckFramebufferStatus && f.glDeleteFramebuffers &&
                   f.glGenRenderbuffers && f.glBindRenderbuffer && f.glRenderbufferStorage && f.glDeleteRenderbuffers &&
                   f.glViewport && f.glClearColor && f.glClear && f.glReadPixels && f.glGetIntegerv && f.glGetFloatv &&
                   f.glGetBooleanv && f.glIsEnabled && f.glEnable && f.glDisable && f.glColorMask && f.glPixelStorei &&
                   f.glGetError;
        }

        void Drain(const GLESFunctionsTable& f) {
            while (f.glGetError() != GL_NO_ERROR) {}
        }

        GLuint CompileStage(const GLESFunctionsTable& f, GLenum type, const char* source) {
            const GLuint shader = f.glCreateShader(type);
            if (shader == 0) {
                return 0;
            }
            f.glShaderSource(shader, 1, &source, nullptr);
            f.glCompileShader(shader);
            GLint status = GL_FALSE;
            f.glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
            if (status != GL_TRUE) {
                f.glDeleteShader(shader);
                return 0;
            }
            return shader;
        }

        // The linked probe program, or 0. The shaders are deleted either way.
        GLuint BuildProbeProgram(const GLESFunctionsTable& f) {
            const char* vsSource = "#version 310 es\n"
                                   "layout(location = 0) in highp int mg_probeInstanced;\n"
                                   "flat out highp ivec2 mg_probeValue;\n"
                                   "void main() {\n"
                                   "    mg_probeValue = ivec2(mg_probeInstanced, gl_InstanceID);\n"
                                   "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
                                   "    gl_PointSize = 1.0;\n"
                                   "}\n";
            // Both values stay below 256, so an 8-bit target returns them exactly; alpha marks a
            // fragment that was actually written.
            const char* fsSource = "#version 310 es\n"
                                   "precision highp float;\n"
                                   "flat in highp ivec2 mg_probeValue;\n"
                                   "layout(location = 0) out vec4 mg_probeColor;\n"
                                   "void main() { mg_probeColor = vec4(vec2(mg_probeValue) / 255.0, 0.0, 1.0); }\n";
            const GLuint vs = CompileStage(f, GL_VERTEX_SHADER, vsSource);
            const GLuint fs = CompileStage(f, GL_FRAGMENT_SHADER, fsSource);
            GLuint program = 0;
            if (vs != 0 && fs != 0) {
                program = f.glCreateProgram();
                if (program != 0) {
                    f.glAttachShader(program, vs);
                    f.glAttachShader(program, fs);
                    f.glLinkProgram(program);
                    GLint status = GL_FALSE;
                    f.glGetProgramiv(program, GL_LINK_STATUS, &status);
                    if (status != GL_TRUE) {
                        f.glDeleteProgram(program);
                        program = 0;
                    }
                }
            }
            if (vs != 0) f.glDeleteShader(vs);
            if (fs != 0) f.glDeleteShader(fs);
            if (program == 0) {
                MGLOG_I("indirect baseInstance probe skipped: probe program failed to build (vs=%u fs=%u)", vs, fs);
            }
            return program;
        }

        // Everything the probe disturbs, put back on the way out.
        struct SavedState {
            GLint program = 0, vertexArray = 0, drawFramebuffer = 0, readFramebuffer = 0, renderbuffer = 0;
            GLint arrayBuffer = 0, indirectBuffer = 0, packBuffer = 0;
            GLint packAlignment = 4, packRowLength = 0, packSkipPixels = 0, packSkipRows = 0;
            GLint viewport[4] = {0, 0, 0, 0};
            GLfloat clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            GLboolean colorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
            GLboolean scissorTest = GL_FALSE, rasterizerDiscard = GL_FALSE, blend = GL_FALSE;

            void Save(const GLESFunctionsTable& f) {
                f.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
                f.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
                f.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
                f.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
                f.glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
                f.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
                f.glGetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING, &indirectBuffer);
                f.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
                f.glGetIntegerv(GL_PACK_ALIGNMENT, &packAlignment);
                f.glGetIntegerv(GL_PACK_ROW_LENGTH, &packRowLength);
                f.glGetIntegerv(GL_PACK_SKIP_PIXELS, &packSkipPixels);
                f.glGetIntegerv(GL_PACK_SKIP_ROWS, &packSkipRows);
                f.glGetIntegerv(GL_VIEWPORT, viewport);
                f.glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
                f.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
                scissorTest = f.glIsEnabled(GL_SCISSOR_TEST);
                rasterizerDiscard = f.glIsEnabled(GL_RASTERIZER_DISCARD);
                blend = f.glIsEnabled(GL_BLEND);
            }

            static void SetEnabled(const GLESFunctionsTable& f, GLenum cap, GLboolean enabled) {
                if (enabled != GL_FALSE)
                    f.glEnable(cap);
                else
                    f.glDisable(cap);
            }

            void Restore(const GLESFunctionsTable& f) const {
                f.glUseProgram(static_cast<GLuint>(program));
                f.glBindVertexArray(static_cast<GLuint>(vertexArray));
                f.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer));
                f.glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFramebuffer));
                f.glBindRenderbuffer(GL_RENDERBUFFER, static_cast<GLuint>(renderbuffer));
                f.glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(arrayBuffer));
                f.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, static_cast<GLuint>(indirectBuffer));
                f.glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
                f.glPixelStorei(GL_PACK_ALIGNMENT, packAlignment);
                f.glPixelStorei(GL_PACK_ROW_LENGTH, packRowLength);
                f.glPixelStorei(GL_PACK_SKIP_PIXELS, packSkipPixels);
                f.glPixelStorei(GL_PACK_SKIP_ROWS, packSkipRows);
                f.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                f.glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
                f.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
                SetEnabled(f, GL_SCISSOR_TEST, scissorTest);
                SetEnabled(f, GL_RASTERIZER_DISCARD, rasterizerDiscard);
                SetEnabled(f, GL_BLEND, blend);
            }
        };

        // What one indirect draw produced: the attribute element and gl_InstanceID the shader
        // saw. Not conclusive when the draw raised an error, wrote no fragment, or returned a
        // value neither behavior explains.
        struct DrawReading {
            Bool conclusive = false;
            Bool shifted = false;
            Bool idIncludesBase = false;
            GLint fetched = -1;
            GLint instanceId = -1;
        };

        DrawReading DrawAndRead(const GLESFunctionsTable& f, Bool indexed, GLintptr commandOffset) {
            DrawReading reading;
            f.glClear(GL_COLOR_BUFFER_BIT);
            Drain(f);
            if (indexed) {
                f.glDrawElementsIndirect(GL_POINTS, GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(commandOffset));
            } else {
                f.glDrawArraysIndirect(GL_POINTS, reinterpret_cast<const void*>(commandOffset));
            }
            const GLenum drawError = f.glGetError();
            if (drawError != GL_NO_ERROR) {
                MGLOG_I("indirect baseInstance probe inconclusive: %s draw raised GL error 0x%x",
                        indexed ? "elements" : "arrays", drawError);
                return reading;
            }
            GLubyte pixel[4] = {0, 0, 0, 0};
            f.glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            if (f.glGetError() != GL_NO_ERROR || pixel[3] != 0xff) {
                MGLOG_I("indirect baseInstance probe inconclusive: %s draw wrote no readable fragment",
                        indexed ? "elements" : "arrays");
                return reading;
            }
            reading.fetched = pixel[0];
            reading.instanceId = pixel[1];
            constexpr GLint kBase = static_cast<GLint>(kProbeBaseInstance);
            reading.shifted = reading.fetched == kValueBase + kBase;
            reading.idIncludesBase = reading.instanceId == kBase;
            reading.conclusive = (reading.shifted || reading.fetched == kValueBase) &&
                                 (reading.idIncludesBase || reading.instanceId == 0);
            return reading;
        }
    } // namespace

    IndirectBaseInstanceBehavior ProbeIndirectBaseInstance(const MG_External::GLESCapabilities& caps,
                                                           const GLESFunctionsTable& f) {
        IndirectBaseInstanceBehavior behavior;
        const Bool esVersionOk =
            caps.GLESVersion.Major > 3 || (caps.GLESVersion.Major == 3 && caps.GLESVersion.Minor >= 1);
        if (!esVersionOk || !HasEveryEntryPoint(f)) {
            return behavior;
        }
        Drain(f);
        SavedState saved;
        saved.Save(f);

        const GLuint program = BuildProbeProgram(f);
        if (program == 0) {
            Drain(f);
            return behavior;
        }

        GLint instanceValues[kInstanceValueCount];
        for (GLint i = 0; i < kInstanceValueCount; ++i) {
            instanceValues[i] = kValueBase + i;
        }
        const GLushort index = 0;
        // DrawElementsIndirectCommand, then DrawArraysIndirectCommand at a 4-aligned offset.
        const GLuint commands[9] = {1, 1, 0, 0, kProbeBaseInstance, 1, 1, 0, kProbeBaseInstance};
        constexpr GLintptr kArraysCommandOffset = 5 * sizeof(GLuint);

        // ES makes indirect draws INVALID_OPERATION on the default vertex array object.
        GLuint vao = 0;
        f.glGenVertexArrays(1, &vao);
        f.glBindVertexArray(vao);
        GLuint buffers[3] = {0, 0, 0}; // instanced attribute, index, indirect commands
        f.glGenBuffers(3, buffers);
        f.glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
        f.glBufferData(GL_ARRAY_BUFFER, sizeof(instanceValues), instanceValues, GL_STATIC_DRAW);
        f.glVertexAttribIPointer(0, 1, GL_INT, 0, nullptr);
        f.glVertexAttribDivisor(0, 1);
        f.glEnableVertexAttribArray(0);
        f.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
        f.glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(index), &index, GL_STATIC_DRAW);
        f.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, buffers[2]);
        f.glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(commands), commands, GL_STATIC_DRAW);

        // Its own 1x1 target: the default framebuffer may be incomplete (surfaceless contexts).
        GLuint framebuffer = 0;
        GLuint renderbuffer = 0;
        f.glGenFramebuffers(1, &framebuffer);
        f.glGenRenderbuffers(1, &renderbuffer);
        f.glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        f.glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 1, 1);
        f.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        f.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);

        if (f.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            f.glUseProgram(program);
            f.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            f.glPixelStorei(GL_PACK_ALIGNMENT, 4);
            f.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
            f.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
            f.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
            f.glViewport(0, 0, 1, 1);
            f.glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            f.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            f.glDisable(GL_SCISSOR_TEST);
            f.glDisable(GL_RASTERIZER_DISCARD);
            f.glDisable(GL_BLEND);

            const DrawReading elements = DrawAndRead(f, /*indexed=*/true, 0);
            const DrawReading arrays = DrawAndRead(f, /*indexed=*/false, kArraysCommandOffset);
            const Bool agree = elements.conclusive && arrays.conclusive && elements.shifted == arrays.shifted &&
                               elements.idIncludesBase == arrays.idIncludesBase;
            if (agree) {
                behavior.ShiftsInstancedFetch = elements.shifted;
                behavior.InstanceIdIncludesBase = elements.idIncludesBase;
            }
            MGLOG_I("indirect baseInstance probe (baseInstance %u): elements draw fetched %d with gl_InstanceID %d, "
                    "arrays draw fetched %d with gl_InstanceID %d (%d = unshifted fetch)%s",
                    kProbeBaseInstance, elements.fetched, elements.instanceId, arrays.fetched, arrays.instanceId,
                    kValueBase, agree ? "" : "; inconclusive, both answers stay false");
        } else {
            MGLOG_I("indirect baseInstance probe skipped: its 1x1 framebuffer is incomplete");
        }

        saved.Restore(f);
        f.glDeleteFramebuffers(1, &framebuffer);
        f.glDeleteRenderbuffers(1, &renderbuffer);
        f.glDeleteVertexArrays(1, &vao);
        f.glDeleteBuffers(3, buffers);
        f.glDeleteProgram(program);
        Drain(f);
        return behavior;
    }
} // namespace MobileGL::MG_Util::SelfTest
