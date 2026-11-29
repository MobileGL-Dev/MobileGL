// MobileGL - MobileGL/MG_Util/SelfTest/AndroidTestOceanSunrise.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

    constexpr const char* kOceanSunrise = R"glsl(
        const vec3 sunriseSun = vec3(-0.1432, 0.0678, 0.9874);
        const vec3 sunriseLight = vec3(1.0, 0.54, 0.23);
#ifdef MOBILEGL_OCEAN_HDR
        layout(binding = 0) uniform sampler2D uCapillaryWaves;
#endif

        float sunriseHash(vec3 cell) {
            vec3 p = fract(cell * vec3(0.1031, 0.11369, 0.13787));
            p += dot(p, p.yzx + 19.19);
            return fract((p.x + p.y) * p.z);
        }

        float sunriseNoise(vec3 p) {
            vec3 cell = floor(p);
            vec3 f = fract(p);
            vec3 u = f * f * (3.0 - 2.0 * f);
            float a = mix(sunriseHash(cell), sunriseHash(cell + vec3(1, 0, 0)), u.x);
            float b = mix(sunriseHash(cell + vec3(0, 1, 0)), sunriseHash(cell + vec3(1, 1, 0)), u.x);
            float c = mix(sunriseHash(cell + vec3(0, 0, 1)), sunriseHash(cell + vec3(1, 0, 1)), u.x);
            float d = mix(sunriseHash(cell + vec3(0, 1, 1)), sunriseHash(cell + vec3(1, 1, 1)), u.x);
            return mix(mix(a, b, u.y), mix(c, d, u.y), u.z);
        }

        float sunriseCloudDensity(vec3 point, float time) {
            float height = clamp((point.y - 40.0) / 58.0, 0.0, 1.0);
            float profile = smoothstep(0.0, 0.24, height) * (1.0 - smoothstep(0.48, 1.0, height));
            vec3 p = point * vec3(0.017, 0.032, 0.017) + vec3(8.3 - 0.045 * time, -2.0, 3.7);
            float cover = sunriseNoise(vec3(p.xz * 0.61, 3.5));
            float billow = 0.60 * sunriseNoise(p) + 0.26 * sunriseNoise(p * 2.03 + 5.1)
                         + 0.10 * sunriseNoise(p * 4.13 - 2.7) + 0.04 * sunriseNoise(p * 8.23 + 7.4);
            return max(0.0, billow - mix(0.64, 0.37, cover)) * profile * 2.6;
        }

        vec3 sunriseAtmosphere(vec3 ray, bool sunDisk) {
            float elevation = max(0.0, ray.y);
            float alignment = clamp(dot(ray, sunriseSun), 0.0, 1.0);
            float horizon = exp(-elevation * 7.0);
            vec3 zenith = mix(vec3(0.045, 0.18, 0.36), vec3(0.16, 0.30, 0.49), horizon);
            vec3 dawn = mix(vec3(0.39, 0.20, 0.18), vec3(1.14, 0.46, 0.16), pow(alignment, 5.0));
            vec3 sky = mix(zenith, dawn, horizon * 0.73);
            sky += sunriseLight * (0.37 * pow(alignment, 24.0) + 0.95 * pow(alignment, 162.0));
            if (sunDisk) {
                float sunMask = smoothstep(0.99963, 0.99971, alignment);
                sky += vec3(9.2, 5.2, 2.45) * sunMask;
            }
            return sky;
        }

        vec3 sunriseClouds(vec3 sky, vec3 origin, vec3 ray, float time, int steps) {
            if (ray.y < 0.012) return sky;
            float entry = max(0.0, (40.0 - origin.y) / ray.y);
            float exit = min(1500.0, (98.0 - origin.y) / ray.y);
            if (exit <= entry) return sky;
            float stepLength = (exit - entry) / float(steps);
            float transmission = 1.0;
            vec3 cloud = vec3(0.0);
            float jitter = 0.32 + 0.36 * sunriseHash(vec3(gl_FragCoord.xy, 17.0));
            for (int i = 0; i < 36; ++i) {
                if (i >= steps || transmission < 0.014) break;
                float distanceToSample = entry + (float(i) + jitter) * stepLength;
                vec3 point = origin + ray * distanceToSample;
                float density = sunriseCloudDensity(point, time);
                if (density < 0.008) continue;
                float lightDensity = sunriseCloudDensity(point + 11.0 * sunriseSun + vec3(0, 4, 0), time);
                float lightDepth = sunriseCloudDensity(point + 26.0 * sunriseSun + vec3(0, 8, 0), time);
                float light = exp(-4.8 * lightDensity - 2.5 * lightDepth);
                float edge = clamp((density - lightDensity) * 2.6, 0.0, 1.0);
                float phase = pow(max(0.0, dot(ray, sunriseSun)), 7.0);
                vec3 ambient = vec3(0.17, 0.23, 0.35);
                vec3 scatter = ambient + sunriseLight * (light * (0.45 + 1.65 * phase) + edge * 0.32);
                scatter = mix(sky * 0.76, scatter, exp(-distanceToSample * 0.0011));
                float opacity = 1.0 - exp(-0.086 * density * stepLength);
                cloud += transmission * opacity * scatter;
                transmission *= 1.0 - opacity;
            }
            return sky * transmission + cloud;
        }

        // The same spectrum drives the intersection and the analytic surface normal.
        vec3 sunriseWave(vec2 position, float time, int bands, float detail) {
            const mat2 turn = mat2(0.7648, 0.6442, -0.6442, 0.7648);
            vec2 direction = vec2(0.270, 0.963);
            float frequency = 0.47;
            float amplitude = 0.55;
            vec3 field = vec3(0.0);
            for (int i = 0; i < 14; ++i) {
                if (i >= bands) break;
                float phase = frequency * dot(position, direction) - sqrt(9.81 * frequency) * time
                            + float(i * i) * 0.82;
                float wave = sin(phase);
                float harmonic = cos(2.0 * phase);
                float fade = i < 8 ? 1.0 : detail;
                field.x += fade * amplitude * (wave - 0.20 * harmonic);
                field.yz += fade * amplitude * frequency * direction * (cos(phase) + 0.40 * sin(2.0 * phase));
                direction = turn * direction;
                frequency *= 1.56;
                amplitude *= 0.53;
            }
            return field;
        }

        float sunriseSurfaceDistance(vec3 origin, vec3 ray, float time) {
            float entry = (origin.y - 1.45) / -ray.y;
            if (entry > 190.0) return origin.y / -ray.y;
            float lo = max(0.0, entry);
            float hi = lo;
            for (int i = 0; i < 32; ++i) {
                vec3 point = origin + ray * hi;
                float gap = point.y - sunriseWave(point.xz, time, 8, 0.0).x;
                if (gap <= 0.0) {
                    for (int refine = 0; refine < 7; ++refine) {
                        float mid = 0.5 * (lo + hi);
                        vec3 probe = origin + ray * mid;
                        if (probe.y > sunriseWave(probe.xz, time, 8, 0.0).x) lo = mid;
                        else hi = mid;
                    }
                    return 0.5 * (lo + hi);
                }
                lo = hi;
                hi += max(0.045, gap / (-ray.y + 0.84));
            }
            return origin.y / -ray.y;
        }

        vec3 sunriseWater(vec3 origin, vec3 ray, float time) {
            float distanceToSurface = sunriseSurfaceDistance(origin, ray, time);
            vec3 point = origin + ray * distanceToSurface;
            float detail = 1.0 - smoothstep(35.0, 195.0, distanceToSurface);
            vec3 wave = sunriseWave(point.xz, time, 14, detail);
#ifdef MOBILEGL_OCEAN_HDR
            vec4 ripples = texture(uCapillaryWaves, fract(point.xz / 32.0));
            wave.x += ripples.x * 0.18 * detail;
            wave.yz += ripples.yz * 0.25 * detail;
#endif
            float swell = 1.0 - smoothstep(75.0, 470.0, distanceToSurface);
            vec3 normal = normalize(vec3(-wave.y * swell, 1.0, -wave.z * swell));
            float facing = clamp(dot(-ray, normal), 0.0, 1.0);
            vec3 reflection = reflect(ray, normal);
            reflection.y = max(reflection.y, 0.007);
            reflection = normalize(reflection);
            vec3 sky = sunriseAtmosphere(reflection, false);
            sky = sunriseClouds(sky, point, reflection, time, 16);
            float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
            float waveLight = max(0.0, dot(normal, sunriseSun));
            vec3 body = vec3(0.012, 0.062, 0.082) + vec3(0.024, 0.26, 0.23)
                      * (0.22 + 0.78 * waveLight) * clamp(wave.x + 0.58, 0.0, 1.0);
            vec3 halfVector = normalize(sunriseSun - ray);
            float sunDot = clamp(dot(normal, halfVector), 0.0, 1.0);
            float streak = 1.5 * pow(sunDot, 98.0) + 7.4 * pow(sunDot, 570.0);
            streak *= (0.19 + 0.81 * smoothstep(0.0, 0.14, waveLight))
                    * (1.0 - 0.65 * smoothstep(65.0, 350.0, distanceToSurface));
            float crest = smoothstep(0.76, 1.12, wave.x) * smoothstep(0.20, 0.70, length(wave.yz));
            float bubbles = sunriseNoise(vec3(point.xz * 2.9, time * 0.65));
            float foam = crest * smoothstep(0.44, 0.67, bubbles) * detail;
            vec3 color = mix(body, 0.83 * sky, fresnel) + sunriseLight * streak;
#ifdef MOBILEGL_OCEAN_HDR
            float subsurface = pow(max(dot(ray, sunriseSun), 0.0), 5.0) * (1.0 - facing);
            color += vec3(0.035, 0.32, 0.22) * subsurface * smoothstep(0.08, 0.88, wave.x);
            foam = max(foam, smoothstep(0.65, 0.94, wave.x + ripples.w * 0.24) * detail * 0.45);
#endif
            color = mix(color, vec3(0.58, 0.72, 0.72) * (0.55 + 0.45 * waveLight), foam * 0.63);
            vec3 mist = sunriseAtmosphere(normalize(vec3(ray.x, 0.008, ray.z)), false) * 0.84;
            return mix(mist, color, exp(-distanceToSurface * 0.0027));
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            float time = t + 4.0;
            vec3 origin = vec3(0.22 * sin(time * 0.31), 2.55 + 0.14 * sin(time * 0.69), time * 0.23);
            vec3 ray = normalize(vec3(p.x * 0.72, p.y * 0.72 - 0.18, 1.32));
            vec3 radiance;
            if (ray.y < -0.004) {
                radiance = sunriseWater(origin, ray, time);
            } else {
                radiance = sunriseAtmosphere(ray, true);
                radiance = sunriseClouds(radiance, origin, ray, time, 36);
            }
            float vignette = 1.0 - 0.23 * smoothstep(0.20, 0.72, length(uv - 0.5));
            vec3 exposed = max(vec3(0.0), radiance * 1.12 * vignette);
#ifdef MOBILEGL_OCEAN_HDR
            return exposed;
#else
            vec3 mapped = (exposed * (2.51 * exposed + 0.03)) / (exposed * (2.43 * exposed + 0.59) + 0.14);
            return pow(clamp(mapped, 0.0, 1.0), vec3(1.0 / 2.2));
#endif
        }
    )glsl";
