// MobileGL - MobileGL/MG_Util/SelfTest/IndirectBaseInstanceFetchProbe.cpp
// Copyright (c) 2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "IndirectBaseInstanceFetchProbe.h"

#include <MG_Util/Debug/Log.h>
#include <cstring>

namespace MobileGL::MG_Util::SelfTest {
    namespace {
        GLuint CompileStage(const MG_External::GLESFunctionsTable& f, GLenum type, const char* source) {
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
        GLuint BuildProbeProgram(const MG_External::GLESFunctionsTable& f, const char* vsSource, const char* fsSource) {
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
                MGLOG_I("indirect instanced fetch probe skipped: probe program failed to build (vs=%u fs=%u)", vs, fs);
            }
            return program;
        }
    } // namespace

    Bool ProbeIndirectBaseInstanceShiftsInstancedFetch(const MG_External::GLESCapabilities& caps,
                                                       const MG_External::GLESFunctionsTable& f) {
        const Bool esVersionOk =
            caps.GLESVersion.Major > 3 || (caps.GLESVersion.Major == 3 && caps.GLESVersion.Minor >= 1);
        if (!esVersionOk || !f.glDrawArraysIndirect || !f.glDrawElementsIndirect || !f.glVertexAttribIPointer ||
            !f.glVertexAttribDivisor || !f.glEnableVertexAttribArray || !f.glBindBufferBase || !f.glMapBufferRange ||
            !f.glUnmapBuffer || !f.glMemoryBarrier || !f.glCreateShader || !f.glCreateProgram) {
            return false;
        }
        if (caps.MaxVertexShaderStorageBlocks < 1) {
            MGLOG_I("indirect instanced fetch probe skipped: GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS = %d",
                    caps.MaxVertexShaderStorageBlocks);
            return false;
        }
        while (f.glGetError() != GL_NO_ERROR) {}

        const char* vsSource = "#version 310 es\n"
                               "layout(location = 0) in highp int mg_probeInstanced;\n"
                               "layout(std430, binding = 0) buffer MgProbeResult { highp int mg_probeValue; };\n"
                               "void main() {\n"
                               "    mg_probeValue = mg_probeInstanced;\n"
                               "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
                               "    gl_PointSize = 1.0;\n"
                               "}\n";
        const char* fsSource = "#version 310 es\n"
                               "void main() {}\n";
        const GLuint program = BuildProbeProgram(f, vsSource, fsSource);
        if (program == 0) {
            while (f.glGetError() != GL_NO_ERROR) {}
            return false;
        }

        constexpr GLuint kProbeBaseInstance = 5;
        constexpr GLint kValueBase = 100;
        GLint instanceValues[8];
        for (GLint i = 0; i < 8; ++i) {
            instanceValues[i] = kValueBase + i;
        }
        const GLushort index = 0;
        // DrawElementsIndirectCommand, then DrawArraysIndirectCommand at a 4-aligned offset.
        const GLuint commands[9] = {1, 1, 0, 0, kProbeBaseInstance, 1, 1, 0, kProbeBaseInstance};
        constexpr GLintptr kArraysCommandOffset = 5 * sizeof(GLuint);
        const GLint sentinel = -1;

        // ES makes indirect draws INVALID_OPERATION on the default vertex array object.
        GLuint vao = 0;
        f.glGenVertexArrays(1, &vao);
        f.glBindVertexArray(vao);
        GLuint buffers[4] = {0, 0, 0, 0}; // result SSBO, instanced attribute, index, indirect commands
        f.glGenBuffers(4, buffers);
        f.glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
        f.glBufferData(GL_ARRAY_BUFFER, sizeof(instanceValues), instanceValues, GL_STATIC_DRAW);
        f.glVertexAttribIPointer(0, 1, GL_INT, 0, nullptr);
        f.glVertexAttribDivisor(0, 1);
        f.glEnableVertexAttribArray(0);
        f.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[2]);
        f.glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(index), &index, GL_STATIC_DRAW);
        f.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, buffers[3]);
        f.glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(commands), commands, GL_STATIC_DRAW);

        // Its own 1x1 target: draws are validated against framebuffer completeness even under
        // GL_RASTERIZER_DISCARD, and the default framebuffer may be incomplete (surfaceless contexts).
        GLuint framebuffer = 0;
        GLuint renderbuffer = 0;
        f.glGenFramebuffers(1, &framebuffer);
        f.glGenRenderbuffers(1, &renderbuffer);
        f.glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
        f.glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 1, 1);
        f.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        f.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
        f.glUseProgram(program);

        // Draws one form and returns what the shader read, or the sentinel when the draw raised an
        // error or the result could not be mapped.
        const auto readBack = [&](Bool indexed) -> GLint {
            f.glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers[0]);
            f.glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(sentinel), &sentinel, GL_STATIC_DRAW);
            f.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffers[0]);
            f.glEnable(GL_RASTERIZER_DISCARD);
            if (indexed) {
                f.glDrawElementsIndirect(GL_POINTS, GL_UNSIGNED_SHORT, nullptr);
            } else {
                f.glDrawArraysIndirect(GL_POINTS, reinterpret_cast<const void*>(kArraysCommandOffset));
            }
            f.glDisable(GL_RASTERIZER_DISCARD);
            f.glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            const GLenum drawError = f.glGetError();
            if (drawError != GL_NO_ERROR) {
                MGLOG_I("indirect instanced fetch probe inconclusive: %s draw raised GL error 0x%x",
                        indexed ? "elements" : "arrays", drawError);
                return sentinel;
            }
            f.glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers[0]);
            GLint written = sentinel;
            if (const void* mapped = f.glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, sizeof(GLint), GL_MAP_READ_BIT)) {
                std::memcpy(&written, mapped, sizeof(written));
                f.glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
            }
            return written;
        };
        const GLint elementsRead = readBack(true);
        const GLint arraysRead = readBack(false);
        constexpr GLint kShifted = kValueBase + static_cast<GLint>(kProbeBaseInstance);
        const Bool shifts = elementsRead == kShifted && arraysRead == kShifted;
        MGLOG_I("indirect instanced fetch probe: elements draw read %d, arrays draw read %d "
                "(%d = shifted by baseInstance, %d = not shifted)",
                elementsRead, arraysRead, kShifted, kValueBase);

        f.glUseProgram(0);
        f.glBindFramebuffer(GL_FRAMEBUFFER, 0);
        f.glBindRenderbuffer(GL_RENDERBUFFER, 0);
        f.glDeleteFramebuffers(1, &framebuffer);
        f.glDeleteRenderbuffers(1, &renderbuffer);
        f.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
        f.glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        f.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        f.glBindBuffer(GL_ARRAY_BUFFER, 0);
        f.glBindVertexArray(0);
        f.glDeleteVertexArrays(1, &vao);
        f.glDeleteBuffers(4, buffers);
        f.glDeleteProgram(program);
        while (f.glGetError() != GL_NO_ERROR) {}
        return shifts;
    }
} // namespace MobileGL::MG_Util::SelfTest
