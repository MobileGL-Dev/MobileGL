// MobileGL - MobileGL/MG_Util/SelfTest/AndroidTestOceanHdr.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

    constexpr const char* kOceanSpectrum = R"glsl(
        layout(local_size_x = 32) in;
        layout(std430, binding = 0) writeonly buffer Spectrum { vec4 waves[]; };
        uniform float uTime;

        void main() {
            uint index = gl_GlobalInvocationID.x;
            if (index >= 24u) return;
            float band = float(index);
            float angle = band * 2.399963;
            vec2 mode = round(vec2(cos(angle), sin(angle)) * (3.0 + band * 0.85));
            float frequency = length(mode) * 0.196350;
            float phase = band * 1.618034 - sqrt(frequency * 9.81) * uTime;
            waves[index] = vec4(mode, phase, 0.045 * exp(-band * 0.081));
        }
    )glsl";

    constexpr const char* kOceanSynthesis = R"glsl(
        layout(local_size_x = 8, local_size_y = 8) in;
        layout(std430, binding = 0) readonly buffer Spectrum { vec4 waves[]; };
        layout(rgba32f, binding = 0) uniform writeonly image2D uWaveField;

        void main() {
            ivec2 cell = ivec2(gl_GlobalInvocationID.xy);
            ivec2 size = imageSize(uWaveField);
            if (any(greaterThanEqual(cell, size))) return;
            vec2 angle = (vec2(cell) + 0.5) * 6.2831853 / vec2(size);
            float displacement = 0.0;
            vec2 slope = vec2(0.0);
            float compression = 0.0;
            for (int i = 0; i < 24; ++i) {
                vec4 wave = waves[i];
                float phase = dot(angle, wave.xy) + wave.z;
                float crest = sin(phase) * wave.w;
                displacement += crest;
                slope += cos(phase) * wave.w * wave.xy * 0.196350;
                compression += crest * dot(wave.xy, wave.xy) * 0.006;
            }
            imageStore(uWaveField, cell, vec4(displacement, slope, max(compression, 0.0)));
        }
    )glsl";

    constexpr const char* kOceanHdrMain = R"glsl(
        void main() {
            vec2 uv = gl_FragCoord.xy / uExtent;
            vec2 p = (2.0 * gl_FragCoord.xy - uExtent) / uExtent.y;
            outColor = vec4(scene(p, uv, uTime), 1.0);
        }
    )glsl";

    constexpr const char* kOceanPost = R"glsl(
        layout(binding = 1) uniform sampler2D uRadiance;

        vec3 oceanHighlight(vec3 light) {
            float luminance = dot(light, vec3(0.2126, 0.7152, 0.0722));
            return light * smoothstep(0.75, 3.5, luminance);
        }

        void main() {
            vec2 uv = gl_FragCoord.xy / uExtent;
            vec2 texel = 1.0 / uExtent;
            vec3 radiance = texture(uRadiance, uv).rgb;
            vec3 glare = vec3(0.0);
            const vec2 axes[4] = vec2[4](vec2(1, 0), vec2(0, 1), vec2(0.707, 0.707), vec2(-0.707, 0.707));
            for (int i = 0; i < 4; ++i) {
                vec2 offset = axes[i] * texel;
                glare += 0.04 * oceanHighlight(texture(uRadiance, uv + offset * 5.0).rgb);
                glare += 0.04 * oceanHighlight(texture(uRadiance, uv - offset * 5.0).rgb);
                glare += 0.025 * oceanHighlight(texture(uRadiance, uv + offset * 17.0).rgb);
                glare += 0.025 * oceanHighlight(texture(uRadiance, uv - offset * 17.0).rgb);
                glare += 0.014 * oceanHighlight(texture(uRadiance, uv + offset * 42.0).rgb);
                glare += 0.014 * oceanHighlight(texture(uRadiance, uv - offset * 42.0).rgb);
            }
            vec3 hdr = max(vec3(0.0), 1.09 * radiance + 0.54 * glare * vec3(1.0, 0.82, 0.62));
            vec3 mapped = (hdr * (2.51 * hdr + 0.03)) / (hdr * (2.43 * hdr + 0.59) + 0.14);
            outColor = vec4(pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
        }
    )glsl";
