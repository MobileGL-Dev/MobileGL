// MobileGL - MobileGL/MG_Util/SelfTest/AndroidTestLandscapeScenes.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

    constexpr const char* kAurora = R"glsl(
        float auroraHash(vec2 cell) {
            vec3 v = fract(vec3(cell.xyx) * vec3(0.1031, 0.1030, 0.0973));
            v += dot(v, v.yzx + 33.33);
            return fract((v.x + v.y) * v.z);
        }

        vec3 auroraCurtain(vec2 p, float t, float height, float phase, vec3 tint) {
            float x = p.x;
            float fold = sin(2.6 * x - phase + 0.52 * t);
            float hem = height + 0.14 * fold + 0.075 * sin(5.4 * x + phase - 0.31 * t);
            float rise = p.y - hem;
            float ray = 0.62 + 0.24 * sin(34.0 * x + 4.0 * fold - 1.6 * t + phase)
                        + 0.14 * sin(59.0 * x - 8.0 * p.y + 1.2 * t);
            float veil = smoothstep(-0.050, 0.022, rise)
                       * (1.0 - smoothstep(0.045, 0.40 + 0.08 * fold, rise));
            float edge = 1.0 - smoothstep(0.0, 0.040, abs(rise));
            vec3 high = mix(tint, vec3(0.37, 0.21, 0.72), smoothstep(0.08, 0.32, rise));
            return high * veil * ray + 0.22 * tint * edge;
        }

        float auroraRidge(float x, float phase) {
            return 0.095 * abs(sin(3.0 * x + phase))
                 + 0.042 * abs(sin(8.0 * x - phase))
                 + 0.018 * abs(sin(16.0 * x + phase));
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            const float shore = -0.48;
            float aa = fwidth(p.y);
            bool reflection = p.y < shore;
            float depth = max(shore - p.y, 0.0);
            vec2 q = p;
            if (reflection) {
                float ripple = sin(103.0 * depth - 4.2 * t + 6.0 * p.x);
                q = vec2(p.x + (0.011 + 0.05 * depth) * ripple, shore + 2.3 * depth);
            }

            vec3 sky = mix(vec3(0.080, 0.145, 0.233), vec3(0.017, 0.023, 0.087),
                           smoothstep(shore, 1.0, q.y));
            if (!reflection) {
                vec2 grid = q * 49.0;
                vec2 cell = floor(grid);
                float seed = auroraHash(cell);
                vec2 offset = 0.48 * (vec2(seed, auroraHash(cell + 9.0)) - 0.5);
                float star = 1.0 - smoothstep(0.021, 0.021 + 36.0 * aa,
                                              length(fract(grid) - 0.5 - offset));
                sky += vec3(0.60, 0.74, 1.0) * star * step(0.88, seed)
                       * (0.68 + 0.32 * sin(1.8 * t + 77.0 * seed));

                vec2 moon = q - vec2(0.96, 0.65);
                float rim = 1.0 - smoothstep(0.096 - aa, 0.096 + aa, length(moon));
                float shadow = smoothstep(0.088 - aa, 0.088 + aa, length(moon - vec2(-0.035, 0.024)));
                sky += vec3(0.55, 0.66, 0.84) * rim * shadow;
                sky += vec3(0.05, 0.071, 0.12) * (1.0 - smoothstep(0.08, 0.26, length(moon)));
            }

            sky += auroraCurtain(q, t, 0.26, 3.8, vec3(0.28, 0.19, 0.53));
            sky += auroraCurtain(q, t, 0.12, 1.7, vec3(0.13, 0.57, 0.43));
            sky += auroraCurtain(q, t, -0.06, 0.3, vec3(0.20, 0.83, 0.62));

            float farPeaks = shore + 0.09 + 1.45 * auroraRidge(q.x, 1.0);
            float nearPeaks = shore + 0.024 + auroraRidge(q.x + 0.43, 2.7);
            sky = mix(sky, vec3(0.10, 0.15, 0.23), 1.0 - smoothstep(farPeaks - aa, farPeaks + aa, q.y));
            sky = mix(sky, vec3(0.035, 0.051, 0.10), 1.0 - smoothstep(nearPeaks - aa, nearPeaks + aa, q.y));
            if (reflection) {
                float crest = sin(170.0 * depth - 5.0 * t + 5.0 * p.x);
                sky = mix(vec3(0.023, 0.050, 0.094), sky, (0.64 + 0.10 * crest) * (1.0 - 0.9 * depth));
            }
            return clamp(sky * (0.85 + 0.15 * sin(3.14159 * uv.x)), 0.0, 1.0);
        }
    )glsl";

    constexpr const char* kOcean = R"glsl(
        float oceanCloud(vec2 p, float t, float height, float phase) {
            float x = 3.3 * p.x - 0.11 * t + phase;
            float fold = sin(x) + 0.41 * sin(2.8 * x - phase);
            float center = height + 0.038 * fold;
            float body = 1.0 - smoothstep(0.012, 0.083, abs(p.y - center));
            return body * smoothstep(-0.55, 0.95, fold);
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            const float horizon = -0.20;
            const vec2 sunCenter = vec2(-0.38, 0.044);
            const float sunRadius = 0.23;
            float aa = fwidth(p.y);
            vec2 sun = p - sunCenter;
            if (p.y >= horizon) {
                vec3 sky = mix(vec3(0.99, 0.34, 0.22), vec3(0.14, 0.085, 0.30),
                               smoothstep(horizon, 0.97, p.y));
                sky += vec3(0.24, 0.14, 0.023) * (1.0 - smoothstep(0.19, 1.06, length(sun)));
                float disc = 1.0 - smoothstep(sunRadius - aa, sunRadius + aa, length(sun));
                vec3 sunlight = mix(vec3(1.0, 0.54, 0.20), vec3(1.0, 0.95, 0.65),
                                    smoothstep(-sunRadius, 0.17, sun.y));
                sky = mix(sky, sunlight, disc);
                float lowerCloud = oceanCloud(p, t, -0.075, 2.0);
                float upperCloud = oceanCloud(p, t, 0.52, 0.1)
                                 + 0.60 * oceanCloud(p, t, 0.66, 2.9);
                sky = mix(sky, vec3(0.54, 0.21, 0.29), 0.60 * lowerCloud);
                sky = mix(sky, vec3(0.30, 0.13, 0.32), 0.62 * upperCloud);
                return clamp(sky, 0.0, 1.0);
            }

            // Inverse depth compresses the crests toward the horizon.
            float depth = horizon - p.y;
            float along = p.x / (depth + 0.16);
            float distance = 1.0 / (depth + 0.090);
            float swell = sin(6.1 * distance + 0.9 * sin(0.85 * along) - 2.8 * t);
            float chop = sin(19.0 * distance - 1.5 * along + 3.6 * t);
            float crossing = sin(9.5 * distance + 2.4 * along - 1.8 * t);
            float crest = 0.56 * swell + 0.29 * chop + 0.15 * crossing;
            float visibility = smoothstep(0.016, 0.15, depth);
            vec3 water = mix(vec3(0.31, 0.16, 0.30), vec3(0.054, 0.115, 0.245),
                             smoothstep(0.0, 0.66, depth));
            water += vec3(0.19, 0.15, 0.28) * (0.5 + 0.5 * crest) * visibility;
            water += vec3(0.33, 0.19, 0.25) * smoothstep(0.61, 0.94, crest) * visibility;

            float gold = abs(sun.x + (0.025 + 0.20 * depth) * (chop + 0.55 * crossing));
            float spread = 0.13 + 0.52 * depth;
            float trail = (1.0 - smoothstep(0.025, spread, gold))
                        * mix(0.30, 0.82 * smoothstep(-0.17, 0.79, crest), visibility);
            water += vec3(1.0, 0.52, 0.19) * trail;
            water = mix(water, vec3(0.67, 0.31, 0.31), 0.31 * (1.0 - smoothstep(0.0, 0.021, depth)));
            return clamp(water, 0.0, 1.0);
        }
    )glsl";

    constexpr const char* kDunes = R"glsl(
        float duneProfile(float x, float phase) {
            return 0.14 * sin(2.2 * x + phase) + 0.066 * sin(4.8 * x - phase)
                 + 0.021 * sin(8.1 * x + 0.7 * phase);
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            float aa = fwidth(p.y);
            vec3 color = mix(vec3(0.93, 0.78, 0.60), vec3(0.23, 0.60, 0.66),
                             smoothstep(-0.28, 0.98, p.y));
            vec2 toSun = p - vec2(0.76, 0.48);
            float sunDistance = length(toSun);
            color += vec3(0.17, 0.11, 0.03) * (1.0 - smoothstep(0.08, 0.57, sunDistance));
            color = mix(color, vec3(1.0, 0.89, 0.64),
                        1.0 - smoothstep(0.101 - aa, 0.101 + aa, sunDistance));

            float highCloud = p.y - 0.67 - 0.055 * sin(2.3 * p.x - 0.12 * t);
            float cloud = (1.0 - smoothstep(0.012, 0.056, abs(highCloud)))
                        * smoothstep(0.2, 0.95, sin(2.3 * p.x + 1.0 - 0.10 * t));
            color = mix(color, vec3(0.98, 0.83, 0.70), 0.19 * cloud);

            float farDune = -0.15 + duneProfile(0.86 * p.x, 3.4);
            float middleDune = -0.34 + 1.3 * duneProfile(p.x, 1.7);
            float closeDune = -0.59 + 1.12 * duneProfile(p.x + 0.25, -0.2);
            float foreground = -0.81 + 1.28 * duneProfile(p.x + 0.16, 3.0);
            color = mix(color, vec3(0.75, 0.42, 0.31),
                        1.0 - smoothstep(farDune - aa, farDune + aa, p.y));
            color = mix(color, mix(vec3(0.94, 0.64, 0.34), vec3(0.70, 0.35, 0.25),
                                   smoothstep(0.0, 0.22, middleDune - p.y)),
                        1.0 - smoothstep(middleDune - aa, middleDune + aa, p.y));

            // A dark slip face follows the lee side of the close ridge.
            float depth = max(closeDune - p.y, 0.0);
            float lee = smoothstep(0.0, 0.064, depth) * smoothstep(-0.34, 0.10, p.x + 1.26 * depth);
            vec3 nearSand = mix(vec3(0.95, 0.52, 0.24), vec3(0.57, 0.245, 0.175), lee);
            float ripples = sin(101.0 * depth + 16.0 * p.x + 2.7 * sin(5.1 * p.x));
            nearSand += vec3(0.060, 0.035, 0.020) * ripples * smoothstep(0.011, 0.11, depth);
            color = mix(color, nearSand, 1.0 - smoothstep(closeDune - aa, closeDune + aa, p.y));

            float frontDepth = max(foreground - p.y, 0.0);
            float sandWave = max(sin(88.0 * frontDepth + 18.0 * p.x + 1.1 * sin(7.9 * p.x)), 0.0);
            vec3 front = mix(vec3(0.95, 0.60, 0.30), vec3(0.63, 0.29, 0.18),
                             smoothstep(0.0, 0.24, frontDepth));
            front += vec3(0.10, 0.064, 0.035) * sandWave * smoothstep(0.010, 0.09, frontDepth);
            color = mix(color, front, 1.0 - smoothstep(foreground - aa, foreground + aa, p.y));

            // Broad plumes lift above the ridge while thin streamers race along the sand.
            float wind = p.x - 0.54 * t;
            float gust = sin(5.7 * wind);
            float dustCenter = closeDune + 0.058 + 0.036 * gust;
            float dust = (1.0 - smoothstep(0.009, 0.098, abs(p.y - dustCenter)))
                       * smoothstep(-0.32, 0.95, gust + 0.32 * sin(13.0 * wind));
            float stream = 0.030 * sin(7.0 * wind) + 0.016 * sin(17.0 * wind);
            float drift = (1.0 - smoothstep(0.010, 0.082, abs(p.y - foreground + 0.045 - stream)))
                        * smoothstep(0.08, 0.95, sin(8.0 * wind + 0.4) + 0.24 * sin(23.0 * wind));
            color = mix(color, vec3(1.0, 0.81, 0.55), 0.50 * dust + 0.44 * drift);
            return clamp(color * (0.92 + 0.08 * uv.x), 0.0, 1.0);
        }
    )glsl";

    constexpr const char* kCity = R"glsl(
        float cityHash(vec2 cell) {
            vec3 v = fract(vec3(cell.xyx) * vec3(0.1031, 0.1030, 0.0973));
            v += dot(v, v.yzx + 33.33);
            return fract((v.x + v.y) * v.z);
        }

        vec3 cityBlock(vec3 sky, vec2 p, float t, float aa, float row) {
            float pitch = mix(6.1, 10.3, row);
            float block = p.x * pitch + row * 5.68;
            float id = floor(block);
            float seed = cityHash(vec2(id, row));
            float local = fract(block) - 0.5;
            float width = 0.29 + 0.19 * cityHash(vec2(id, row + 11.7));
            float height = mix(0.15, 0.80, seed) + 0.14 * row;
            float crown = mix(0.042, 0.12, seed);
            float tint = cityHash(vec2(id, row + 24.1));
            vec3 neon = mix(vec3(0.11, 0.81, 0.96), vec3(0.99, 0.20, 0.55), step(0.58, tint));
            vec3 wall = mix(vec3(0.024, 0.031, 0.089), vec3(0.069, 0.046, 0.143), row);

            // The setback and a narrow service face give the tower an uneven outline.
            float side = (abs(local) - width) / pitch;
            float body = max(side, p.y - height);
            float roof = max((abs(local + 0.054) - width * 0.56) / pitch, p.y - height - crown);
            float silhouette = min(body, roof);
            float building = 1.0 - smoothstep(-aa, aa, silhouette);
            float service = smoothstep(width * 0.27, width * 0.52, local);
            wall *= 1.0 - 0.45 * service;

            vec2 panes = vec2((local + 0.5) * 5.0, p.y * mix(23.0, 31.0, row));
            vec2 pane = abs(fract(panes) - 0.5);
            float window = (1.0 - smoothstep(0.26, 0.41, pane.x))
                         * (1.0 - smoothstep(0.15, 0.32, pane.y));
            float occupancy = cityHash(floor(panes) + vec2(5.0 * id, 13.0 * row));
            float blink = 0.76 + 0.24 * sin(0.9 * t + 31.0 * occupancy);
            wall += neon * step(0.49 + 0.12 * row, occupancy) * window * blink * (0.43 - 0.20 * service);

            float edge = 1.0 - smoothstep(aa, aa + 0.009, abs(silhouette));
            float sign = (1.0 - smoothstep(0.07, 0.10, abs(local + 0.16)))
                       * (1.0 - smoothstep(0.042, 0.050, abs(p.y - height + 0.13)));
            wall += neon * (0.54 * edge + 0.71 * sign * step(0.78, tint));
            sky = mix(sky, wall, building);

            float antenna = max(abs(local + 0.054) / pitch, abs(p.y - height - crown - 0.059) - 0.059);
            float antennaLight = length(vec2((local + 0.054) / pitch, p.y - height - crown - 0.119));
            sky += neon * step(0.64, seed) * (0.59 * (1.0 - smoothstep(aa, aa + 0.003, antenna))
                   + (0.54 + 0.40 * sin(2.8 * t + 11.0 * seed)) * (1.0 - smoothstep(0.003, 0.013, antennaLight)));
            return sky;
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            const float shore = -0.43;
            float aa = fwidth(p.y);
            float depth = max(shore - p.y, 0.0);
            float ripple = sin(94.0 * depth - 4.8 * t + 4.1 * p.x);
            vec2 q = vec2(p.x + 0.10 * depth * ripple, abs(p.y - shore));
            q.y += 0.56 * depth;
            vec3 color = mix(vec3(0.47, 0.19, 0.40), vec3(0.033, 0.030, 0.14),
                             smoothstep(0.0, 1.15, q.y));
            vec2 moon = q - vec2(0.87, 1.07);
            float moonDistance = length(moon);
            color += vec3(0.21, 0.13, 0.30) * (1.0 - smoothstep(0.14, 0.76, moonDistance));
            color = mix(color, vec3(0.82, 0.62, 0.85),
                        1.0 - smoothstep(0.154 - aa, 0.154 + aa, moonDistance));

            if (q.y < 1.21) {
                color = cityBlock(color, q - vec2(0.0, 0.12), t, aa, 1.0);
                color = cityBlock(color, q, t, aa, 0.0);
            }
            if (depth > 0.0) {
                float shimmer = 0.55 + 0.22 * ripple + 0.12 * sin(167.0 * depth + 3.9 * t);
                color = mix(vec3(0.031, 0.045, 0.13), color, shimmer * (1.0 - 1.23 * depth));
            }

            float road = abs(p.y - shore);
            float lane = 1.0 - smoothstep(aa, 0.007 + aa, road);
            float traffic = smoothstep(0.857, 0.97, fract(1.89 * p.x - 0.62 * t + 0.07 * sin(11.0 * p.x)));
            float headlights = smoothstep(0.92, 0.99, fract(2.8 * p.x + 0.82 * t));
            color += lane * (vec3(0.13, 0.43, 0.58) + vec3(0.63, 0.10, 0.30) * traffic
                           + vec3(0.41, 0.50, 0.43) * headlights);
            return clamp(color * (0.92 + 0.08 * sin(3.14159 * uv.x)), 0.0, 1.0);
        }
    )glsl";

    constexpr const char* kOrbit = R"glsl(
        float orbitHash(vec2 cell) {
            vec3 v = fract(vec3(cell.xyx) * vec3(0.1031, 0.1030, 0.0973));
            v += dot(v, v.yzx + 33.33);
            return fract((v.x + v.y) * v.z);
        }

        vec3 scene(vec2 p, vec2 uv, float t) {
            const vec2 center = vec2(-0.62, -0.22);
            const float radius = 0.79;
            const vec3 light = vec3(0.86, 0.41, 0.30);
            float aa = fwidth(p.y);
            vec2 q = p - center;
            float orb = length(q);
            float galaxy = p.y - 0.38 * p.x - 0.50;
            vec3 color = vec3(0.019, 0.019, 0.061);
            color += vec3(0.15, 0.09, 0.19) * (1.0 - smoothstep(0.0, 0.46, abs(galaxy)))
                   * (0.61 + 0.39 * sin(3.7 * p.x + 0.7 * sin(7.0 * galaxy)));

            if (orb > radius - aa) {
                vec2 grid = p * 42.0;
                vec2 cell = floor(grid);
                float seed = orbitHash(cell);
                vec2 shift = 0.49 * (vec2(seed, orbitHash(cell + 21.0)) - 0.5);
                float size = 0.024 + 0.095 * smoothstep(0.94, 1.0, seed);
                float star = 1.0 - smoothstep(size, size + 29.0 * aa, length(fract(grid) - 0.5 - shift));
                vec3 starlight = mix(vec3(0.43, 0.64, 0.94), vec3(1.0, 0.77, 0.55), orbitHash(cell - 33.0));
                color += starlight * star * step(0.83, seed) * (0.71 + 0.29 * sin(2.2 * t + 54.0 * seed));
            }

            // Draw the back half of the ring before the globe and the front half afterward.
            vec2 ring = vec2(dot(q, vec2(0.9659, 0.2588)), dot(q, vec2(-0.2588, 0.9659)));
            float ringRadius = length(vec2(ring.x, ring.y * 3.8));
            float ringMask = smoothstep(0.98, 1.014, ringRadius) * (1.0 - smoothstep(1.35, 1.40, ringRadius));
            float ringDivision = 1.0 - smoothstep(0.014, 0.024, abs(ringRadius - 1.25));
            float ringBand = 0.65 + 0.21 * sin(110.0 * ringRadius) + 0.14 * sin(183.0 * ringRadius);
            vec3 ringColor = mix(vec3(0.33, 0.33, 0.63), vec3(0.89, 0.65, 0.47),
                                 smoothstep(-1.2, 0.86, ring.x));
            float ringAlpha = ringMask * (0.36 + 0.60 * ringBand) * (1.0 - 0.78 * ringDivision);
            if (ring.y >= 0.0) color = mix(color, ringColor, ringAlpha);

            float limbLight = smoothstep(-0.24, 0.77, dot(q, light.xy));
            float halo = 1.0 - smoothstep(0.0, 0.117, abs(orb - radius));
            color += vec3(0.25, 0.51, 0.88) * halo * halo * limbLight;

            if (orb < radius + aa) {
                vec2 disk = q / radius;
                float face = sqrt(max(1.0 - dot(disk, disk), 0.0));
                vec3 normal = vec3(disk, face);
                float lit = max(0.0, dot(normal, light));
                float latitude = dot(normal, vec3(-0.21, 0.91, 0.34));
                float current = 0.49 * sin(19.0 * latitude + 3.2 * disk.x + 1.1 * face - 0.84 * t);
                float belts = sin(31.0 * latitude + current) + 0.32 * sin(61.0 * latitude + 2.0 * current);
                float filaments = sin(92.0 * latitude + 3.7 * current + 1.8 * disk.x + 0.52 * t);
                vec3 gas = mix(vec3(0.079, 0.26, 0.52), vec3(0.38, 0.78, 0.82), smoothstep(-0.8, 1.0, belts));
                gas += vec3(0.25, 0.26, 0.19) * smoothstep(0.47, 1.15, belts + 0.25 * filaments);
                gas *= 0.13 + 0.86 * sqrt(lit);
                float rim = 1.0 - smoothstep(0.0, 0.22, face);
                gas += vec3(0.35, 0.58, 0.96) * rim * limbLight;
                color = mix(color, gas, 1.0 - smoothstep(radius - aa, radius + aa, orb));
            }
            if (ring.y < 0.0) color = mix(color, ringColor, ringAlpha);

            vec2 moonCenter = vec2(0.94 + 0.13 * sin(0.41 * t), 0.46 + 0.08 * sin(0.41 * t + 1.2));
            vec2 moon = (p - moonCenter) / 0.174;
            float moonDisk = dot(moon, moon);
            if (moonDisk < 1.0 + 12.0 * aa) {
                float face = sqrt(max(1.0 - moonDisk, 0.0));
                float illumination = max(0.0, dot(vec3(moon, face), vec3(0.67, 0.45, 0.55)));
                float craters = (1.0 - smoothstep(0.22, 0.42, length(moon - vec2(0.30, 0.25))))
                              + (1.0 - smoothstep(0.14, 0.28, length(moon - vec2(-0.43, -0.26))))
                              + (1.0 - smoothstep(0.10, 0.22, length(moon - vec2(0.62, -0.37))));
                vec3 surface = vec3(0.65, 0.57, 0.69) * (0.12 + 0.88 * illumination) * (1.0 - 0.39 * craters);
                color = mix(color, surface, 1.0 - smoothstep(1.0 - 12.0 * aa, 1.0 + 12.0 * aa, moonDisk));
            }
            return clamp(color * (0.94 + 0.06 * sin(3.14159 * uv.x)), 0.0, 1.0);
        }
    )glsl";
