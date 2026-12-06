// MobileGL - MobileGL/MG_IntegrationTest/Scenarios/DeviceLocalBufferScenario.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header
//
// Scenario - buffers past 64 KiB on a backend that keeps them in GPU memory.
//
// With MOBILEGL_MAGMA_DEVICE_LOCAL_BUFFERS on (Auto turns it on for a discrete GPU), DirectVulkan
// gives such a store device-local memory and no mapping: host writes reach it as staged copies,
// the first host read or unaligned write moves it to host memory, and a persistent map of it is
// declined. Each case below draws or reads through one of those paths. DirectGLES and the default
// lanes are the control; DirectVulkan.DeviceLocal. pins the placement on.

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../Harness/HeadlessGL.h"
#include "../Harness/PersistentMapPeek.h"
#include "../Harness/PipeStatsWindow.h"
#include "../Harness/ScenarioFixture.h"

#ifdef GLAPI
#undef GLAPI
#endif
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glcorearb.h>
#undef GL_GLEXT_PROTOTYPES

namespace MGITest {
    namespace {

        constexpr const char* kVS = R"(#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
out vec4 vColor;
void main() { vColor = aColor; gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0); }
)";

        constexpr const char* kFS = R"(#version 330 core
in vec4 vColor;
out vec4 o0;
void main() { o0 = vColor; }
)";

        constexpr const char* kMarkerCompute = R"(#version 430
layout(local_size_x = 1) in;
layout(std430, binding = 0) buffer Words { uint words[]; };
void main() { words[20000] = 0xC0FFEEu; }
)";

        constexpr int kSize = 64;

        struct Vertex {
            float x, y;
            unsigned char r, g, b, a;
        };
        static_assert(sizeof(Vertex) == 12, "tight vertex");

        // 288 KiB: past the 64 KiB a store may have and still be mapped.
        constexpr int kBigVertices = 24576;
        // 8.4 MB: past the size a staged write takes from the frame arena.
        constexpr int kHugeVertices = 700000;
        // 16.8 MB: past the size the frontend adopts into a persistent map when it is defined.
        constexpr int kArenaVertices = 1400000;

        void PutQuad(std::vector<Vertex>& v, int first, float x0, float y0, float x1, float y1, unsigned char r,
                     unsigned char g, unsigned char b) {
            v[first + 0] = {x0, y0, r, g, b, 255};
            v[first + 1] = {x1, y0, r, g, b, 255};
            v[first + 2] = {x0, y1, r, g, b, 255};
            v[first + 3] = {x1, y1, r, g, b, 255};
        }

        ::testing::AssertionResult Near(const Rgba8& got, int r, int g, int b) {
            const auto close = [](int v, int want) { return v >= want - 3 && v <= want + 3; };
            if (close(got.r, r) && close(got.g, g) && close(got.b, b)) return ::testing::AssertionSuccess();
            return ::testing::AssertionFailure() << "got (" << int(got.r) << ", " << int(got.g) << ", " << int(got.b)
                                                 << "), want (" << r << ", " << g << ", " << b << ")";
        }

        Rgba8 At(int x, int y) {
            return ReadPixelsRect(x, y, 1, 1).At(0, 0);
        }

        bool PlacementPinnedOnMagma() {
            const char* backend = std::getenv("MOBILEGL_BACKEND_TYPE");
            return AmbientQuirkFromEnvironment("MOBILEGL_MAGMA_DEVICE_LOCAL_BUFFERS") == AmbientQuirk::On &&
                   backend != nullptr && std::strcmp(backend, "DirectVulkan") == 0;
        }

        class DeviceLocalBufferScenario : public ScenarioTest {
        protected:
            void TearDown() override {
                if (Ready()) {
                    glDeleteBuffers(1, &m_vbo);
                    glDeleteVertexArrays(1, &m_vao);
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    glDeleteFramebuffers(1, &m_fbo);
                    glDeleteTextures(1, &m_color);
                    glDeleteProgram(m_program);
                }
                ScenarioTest::TearDown();
            }

            // A cleared target, the program and a VAO over a new buffer the caller fills.
            bool MakeScene(std::string* error) {
                m_program = CompileProgram(kVS, kFS, error);
                if (m_program == 0) return false;
                glGenTextures(1, &m_color);
                glBindTexture(GL_TEXTURE_2D, m_color);
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);
                glGenFramebuffers(1, &m_fbo);
                glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_color, 0);
                glViewport(0, 0, kSize, kSize);
                glDisable(GL_DEPTH_TEST);
                glDisable(GL_BLEND);
                glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glGenVertexArrays(1, &m_vao);
                glBindVertexArray(m_vao);
                glGenBuffers(1, &m_vbo);
                glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
                glUseProgram(m_program);
                return true;
            }

            // The attribute pointers, once the buffer has its store.
            void PointAttributes() {
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                                      reinterpret_cast<const void*>(offsetof(Vertex, r)));
            }

            GLuint m_program = 0, m_fbo = 0, m_color = 0, m_vao = 0, m_vbo = 0;
        };

    } // namespace

    TEST_F(DeviceLocalBufferScenario, AnAlignedWriteBetweenDrawsIsSeenByTheNextDrawOnly) {
        if (!Ready()) return;
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        std::vector<Vertex> v(kBigVertices);
        PutQuad(v, 0, 0.0f, 0.0f, 0.5f, 1.0f, 255, 0, 0);
        PutQuad(v, kBigVertices - 4, 0.5f, 0.0f, 1.0f, 1.0f, 0, 255, 0);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vertex)), v.data(), GL_STATIC_DRAW);
        PointAttributes();

        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); // left half red: the bytes before the write
        std::vector<Vertex> q(4);
        PutQuad(q, 0, 0.0f, 0.5f, 0.5f, 1.0f, 0, 0, 255);
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(q.size() * sizeof(Vertex)), q.data());
        glDrawArrays(GL_TRIANGLE_STRIP, kBigVertices - 4, 4); // right half: bytes the write did not touch
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);                // top-left quarter: the new bytes
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_TRUE(Near(At(kSize / 4, kSize / 4), 255, 0, 0)) << "bottom-left: the draw before the write";
        EXPECT_TRUE(Near(At(kSize / 4, kSize * 3 / 4), 0, 0, 255)) << "top-left: the draw after the write";
        EXPECT_TRUE(Near(At(kSize * 3 / 4, kSize / 2), 0, 255, 0)) << "right: bytes the write did not touch";
    }

    TEST_F(DeviceLocalBufferScenario, UnalignedWritesBetweenDrawsKeepTheBytesAroundThem) {
        if (!Ready()) return;
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        std::vector<Vertex> v(kBigVertices);
        PutQuad(v, 0, 0.0f, 0.0f, 0.5f, 1.0f, 255, 0, 0);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vertex)), v.data(), GL_STATIC_DRAW);
        PointAttributes();

        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        // Move the quad right with eight-byte position writes, then add blue with one-byte writes,
        // which no four-byte-aligned copy can carry.
        std::vector<Vertex> moved(4);
        PutQuad(moved, 0, 0.5f, 0.0f, 1.0f, 1.0f, 255, 0, 0);
        for (int i = 0; i < 4; ++i)
            glBufferSubData(GL_ARRAY_BUFFER, i * sizeof(Vertex), 8, &moved[i]);
        for (int i = 0; i < 4; ++i) {
            const unsigned char blue = 255;
            glBufferSubData(GL_ARRAY_BUFFER, i * sizeof(Vertex) + offsetof(Vertex, b), 1, &blue);
        }
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_TRUE(Near(At(kSize / 4, kSize / 2), 255, 0, 0)) << "left: the draw before the writes";
        EXPECT_TRUE(Near(At(kSize * 3 / 4, kSize / 2), 255, 0, 255)) << "right: red plus the one-byte blue";
    }

    TEST_F(DeviceLocalBufferScenario, AWriteLargerThanTheStagingArenaLands) {
        if (!Ready()) return;
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        std::vector<Vertex> v(kHugeVertices);
        PutQuad(v, 0, 0.0f, 0.0f, 0.5f, 1.0f, 255, 0, 0);
        PutQuad(v, kHugeVertices - 4, 0.5f, 0.0f, 1.0f, 1.0f, 0, 255, 0);
        const GLsizeiptr bytes = static_cast<GLsizeiptr>(v.size() * sizeof(Vertex));
        glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, v.data());
        PointAttributes();

        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDrawArrays(GL_TRIANGLE_STRIP, kHugeVertices - 4, 4);
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_TRUE(Near(At(kSize / 4, kSize / 2), 255, 0, 0)) << "left: the first bytes of the write";
        EXPECT_TRUE(Near(At(kSize * 3 / 4, kSize / 2), 0, 255, 0)) << "right: the last bytes of the write";
    }

    TEST_F(DeviceLocalBufferScenario, AnArenaSizedBufferDrawsWhatEachSubDataWrote) {
        if (!Ready()) return;
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kArenaVertices) * sizeof(Vertex), nullptr,
                     GL_DYNAMIC_DRAW);
        PointAttributes();
        if (PlacementPinnedOnMagma()) {
            bool adopted = true;
            ASSERT_TRUE(PeekBufferIsAdoptedPersistentMap(m_vbo, &adopted)) << "no frontend buffer behind the arena";
            EXPECT_FALSE(adopted) << "a device-local arena has no mapping to adopt; the frontend keeps its copy";
        }

        // Written, drawn, then written again in the same range while that draw may still read it.
        std::vector<Vertex> q(4);
        const int tail = kArenaVertices - 4;
        PutQuad(q, 0, 0.0f, 0.0f, 0.5f, 1.0f, 255, 0, 0);
        glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(tail) * sizeof(Vertex), sizeof(Vertex) * 4, q.data());
        glDrawArrays(GL_TRIANGLE_STRIP, tail, 4);
        PutQuad(q, 0, 0.5f, 0.0f, 1.0f, 1.0f, 0, 255, 0);
        glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(tail) * sizeof(Vertex), sizeof(Vertex) * 4, q.data());
        glDrawArrays(GL_TRIANGLE_STRIP, tail, 4);
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_TRUE(Near(At(kSize / 4, kSize / 2), 255, 0, 0)) << "left: the draw of the first write";
        EXPECT_TRUE(Near(At(kSize * 3 / 4, kSize / 2), 0, 255, 0)) << "right: the draw of the second write";
    }

    TEST_F(DeviceLocalBufferScenario, AGpuWriteIntoABigBufferIsReadBackWithTheHostBytesAroundIt) {
        if (!Ready()) return;
        GLint maxComputeStorageBlocks = 0;
        glGetIntegerv(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS, &maxComputeStorageBlocks);
        if (maxComputeStorageBlocks < 1) GTEST_SKIP() << "no compute shader storage blocks on this driver";
        const GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
        glShaderSource(shader, 1, &kMarkerCompute, nullptr);
        glCompileShader(shader);
        const GLuint program = glCreateProgram();
        glAttachShader(program, shader);
        glLinkProgram(program);
        glDeleteShader(shader);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        ASSERT_EQ(linked, GL_TRUE);

        std::vector<GLuint> words(kBigVertices * 3, 7u); // 288 KiB of host-written sevens
        GLuint buffer = 0;
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(words.size() * sizeof(GLuint)), words.data(),
                     GL_DYNAMIC_DRAW);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
        glUseProgram(program);
        glDispatchCompute(1, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);

        GLuint read[3] = {0, 0, 0};
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 19999 * sizeof(GLuint), sizeof(read), read);
        EXPECT_EQ(FirstGLError(), 0u);
        EXPECT_EQ(read[0], 7u) << "the host byte before the GPU write";
        EXPECT_EQ(read[1], 0xC0FFEEu) << "the GPU write";
        EXPECT_EQ(read[2], 7u) << "the host byte after the GPU write";
        glDeleteBuffers(1, &buffer);
        glDeleteProgram(program);
    }

    TEST_F(DeviceLocalBufferScenario, APersistentCoherentMapOfABigBufferDrawsWhatWasWrittenThroughIt) {
        if (!Ready()) return;
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        const GLsizeiptr bytes = static_cast<GLsizeiptr>(kBigVertices) * sizeof(Vertex);
        const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        glBufferStorage(GL_ARRAY_BUFFER, bytes, nullptr, flags);
        PointAttributes();
        auto* mapped = static_cast<Vertex*>(glMapBufferRange(GL_ARRAY_BUFFER, 0, bytes, flags));
        ASSERT_NE(mapped, nullptr);

        std::vector<Vertex> q(4);
        PutQuad(q, 0, 0.0f, 0.0f, 0.5f, 1.0f, 255, 0, 0);
        std::memcpy(mapped, q.data(), sizeof(Vertex) * 4);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glFinish(); // the draw is done with the bytes before they are rewritten
        PutQuad(q, 0, 0.5f, 0.0f, 1.0f, 1.0f, 0, 255, 0);
        std::memcpy(mapped + kBigVertices - 4, q.data(), sizeof(Vertex) * 4);
        glDrawArrays(GL_TRIANGLE_STRIP, kBigVertices - 4, 4);
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_TRUE(Near(At(kSize / 4, kSize / 2), 255, 0, 0)) << "left: the first write through the map";
        EXPECT_TRUE(Near(At(kSize * 3 / 4, kSize / 2), 0, 255, 0)) << "right: the second write through the map";
        glUnmapBuffer(GL_ARRAY_BUFFER);
    }

    // The cases above are green whether or not a store was ever device-local. This one asks the
    // library: with the placement pinned on, it says so at start-up, and an unaligned write into a
    // big store reports the move to host memory.
    TEST_F(DeviceLocalBufferScenario, ThePlacementIsArmedWhenTheEnvironmentPinsIt) {
        if (!Ready()) return;
        if (!PlacementPinnedOnMagma()) {
            GTEST_SKIP() << "needs MOBILEGL_MAGMA_DEVICE_LOCAL_BUFFERS pinned on under DirectVulkan, which the "
                            "DirectVulkan.DeviceLocal. ctest entry sets";
        }
        if (PipeStatsWindow::LibraryLogPath().empty()) {
            GTEST_SKIP() << "MOBILEGL_LOG_FILE_PATH is not set, so the library has nowhere to report the placement";
        }
        std::string error;
        ASSERT_TRUE(MakeScene(&error)) << error;
        std::vector<Vertex> v(kBigVertices);
        PutQuad(v, 0, 0.0f, 0.0f, 1.0f, 1.0f, 255, 0, 0);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vertex)), v.data(), GL_STATIC_DRAW);
        PointAttributes();
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        const PipeStatsWindow::LogMark before = PipeStatsWindow::MarkLaneLog();
        const unsigned char blue = 255;
        glBufferSubData(GL_ARRAY_BUFFER, offsetof(Vertex, b), 1, &blue);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glFinish();
        EXPECT_EQ(FirstGLError(), 0u);

        EXPECT_NE(PipeStatsWindow::ReadLaneLog().find("wire stores over 64 KiB are device-local"), std::string::npos)
            << "the placement is pinned on and the renderer never reported it";
        const std::string appended = PipeStatsWindow::ReadLaneLogSince(before);
        EXPECT_NE(appended.find("moved to host memory"), std::string::npos)
            << "an unaligned write into a 288 KiB store did not move it to host memory; log appended:\n"
            << appended;
    }

} // namespace MGITest
