// MobileGL - MobileGL/MG_Util/SelfTest/AndroidTestApiChurn.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

    constexpr const char* kApiChurn = R"glsl(
vec3 scene(vec2 p, vec2 uv, float t) {
    vec2 grid = p * 6.0 + 0.5;
    vec2 tile = floor(grid);
    vec2 local = fract(grid) - 0.5;
    float wave = 0.5 + 0.5 * sin(dot(tile, vec2(0.63, 0.84)) - t * 4.0);
    float glow = wave * wave;
    float edge = max(abs(local.x), abs(local.y));
    float aa = max(fwidth(grid.x), fwidth(grid.y));
    float panel = 1.0 - smoothstep(0.44 - aa, 0.44 + aa, edge);
    float rim = smoothstep(0.39 - aa, 0.39 + aa, edge) * panel;
    float radius = 0.12 + 0.19 * glow;
    float light = 1.0 - smoothstep(radius - aa, radius + aa, length(local));
    vec3 accent = mix(vec3(0.10, 0.86, 1.0), vec3(1.0, 0.36, 0.18), uv.x);
    vec3 color = vec3(0.014, 0.023, 0.046);
    color += panel * (vec3(0.016, 0.024, 0.037) + accent * (0.05 + 0.14 * glow));
    color += accent * (rim * (0.08 + 0.29 * glow) + light * (0.12 + 0.58 * glow));
    return color;
}
)glsl";

    constexpr int kApiChurnBatchesPerFrame = 96;
    constexpr int kApiChurnCallsPerBatch = 16;
    constexpr int kRedundantCallsPerFrame = kApiChurnBatchesPerFrame * kApiChurnCallsPerBatch;

    void IssueRedundantCalls(GLuint program, GLuint vao, GLuint vbo, GLint timeUniform, float time) {
        // Reapply the fullscreen draw setup, its current time, and the defaults in its fresh context.
        for (int batch = 0; batch < kApiChurnBatchesPerFrame; ++batch) {
            Gl::UseProgram(program);
            Gl::BindVertexArray(vao);
            Gl::BindBuffer(GL_ARRAY_BUFFER, vbo);
            Gl::EnableVertexAttribArray(0);
            Gl::ActiveTexture(GL_TEXTURE0);
            Gl::BindTexture(GL_TEXTURE_2D, 0);
            Gl::Uniform1f(timeUniform, time);
            Gl::Disable(GL_BLEND);
            Gl::BlendFunc(GL_ONE, GL_ZERO);
            Gl::BlendEquation(GL_FUNC_ADD);
            Gl::Disable(GL_DEPTH_TEST);
            Gl::DepthFunc(GL_LESS);
            Gl::DepthMask(GL_TRUE);
            Gl::Disable(GL_CULL_FACE);
            Gl::Disable(GL_SCISSOR_TEST);
            Gl::ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
    }
