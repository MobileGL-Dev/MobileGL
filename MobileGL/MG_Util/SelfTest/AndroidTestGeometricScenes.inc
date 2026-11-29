// MobileGL - MobileGL/MG_Util/SelfTest/AndroidTestGeometricScenes.inc
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

        constexpr const char* kTunnel = R"glsl(
float tunnelStripe(float phase, float width) {
    float aa = max(fwidth(phase), 0.001);
    float distanceToStripe = abs(fract(phase + 0.5) - 0.5);
    return (1.0 - smoothstep(width, width + aa, distanceToStripe))
           * (1.0 - smoothstep(0.18, 0.48, aa));
}

vec3 scene(vec2 p, vec2 uv, float t) {
    p -= 0.20 * vec2(sin(t * 0.51), cos(t * 0.37));
    float radius2 = dot(p, p);
    // Inverse screen radius projects equal world-space rings toward the vanishing point.
    float depth = 1.35 * inversesqrt(radius2 + 0.006) + t * 1.65;
    float angle = atan(p.y, p.x + 0.00001) + 0.34 * depth + t * 0.11;
    float crossSection = 8.0 * angle;
    float spoke = abs(sin(crossSection));
    float rails = 1.0 - smoothstep(0.06, 0.06 + max(fwidth(spoke), 0.01), spoke);
    float railGlow = 1.0 - smoothstep(0.08, 0.56, spoke);
    float rings = tunnelStripe(depth, 0.043);
    float ringGlow = tunnelStripe(depth, 0.14);
    float majorRings = tunnelStripe(depth * 0.25, 0.018);
    float panels = 0.5 + 0.5 * sin(crossSection * 0.5 + floor(depth + 0.5) * 1.7);

    vec3 walls = mix(vec3(0.026, 0.030, 0.095), vec3(0.055, 0.165, 0.223), panels);
    walls += vec3(0.06, 0.32, 0.43) * (rings * 0.85 + railGlow * 0.35);
    walls += vec3(0.20, 0.67, 0.79) * rails * (0.52 + 0.48 * ringGlow);
    walls += vec3(0.90, 0.42, 0.13) * majorRings * (0.76 + 0.24 * panels);

    float visibility = smoothstep(0.026, 0.29, radius2);
    vec3 haze = mix(vec3(0.08, 0.19, 0.29), vec3(0.25, 0.66, 0.79),
                    1.0 - smoothstep(0.0, 0.022, radius2));
    return clamp(mix(haze, walls, visibility) / (1.0 + 0.22 * radius2), 0.0, 1.0);
}
)glsl";

        constexpr const char* kKaleidoscope = R"glsl(
float kaleidoscopeFill(float distanceToEdge) {
    float aa = max(fwidth(distanceToEdge), 0.002);
    return 1.0 - smoothstep(-aa, aa, distanceToEdge);
}

vec3 scene(vec2 p, vec2 uv, float t) {
    const float wedge = 0.62831853;
    float radius = length(p);
    float angle = atan(p.y, p.x + 0.00001) + t * 0.23;
    angle += 0.12 * sin(4.0 * radius - t * 1.25);
    float folded = abs(mod(angle + 0.5 * wedge, wedge) - 0.5 * wedge);
    vec2 q = radius * vec2(sin(folded), cos(folded));
    float pulse = sin(t * 1.35);

    float petal = abs(q.x - 0.063) * 3.1 + abs(q.y - (0.50 + 0.07 * pulse)) - 0.30;
    float leaf = abs(q.x - 0.21 + 0.15 * (q.y - 0.86)) * 2.8
                 + abs(q.y - 0.90 + 0.045 * pulse) - 0.25;
    float jewel = q.x * 2.6 + abs(q.y - 0.17) - 0.107;
    float ribbon = abs(q.x - 0.25 * q.y + 0.038 + 0.023 * sin(q.y * 7.0 + t * 1.8));
    float lattice = abs(fract(q.y * 3.9 + q.x * 7.5 - t * 0.33) - 0.5);

    vec3 color = mix(vec3(0.035, 0.010, 0.086), vec3(0.15, 0.027, 0.23),
                     1.0 - smoothstep(0.0, 1.36, radius));
    float leafFill = kaleidoscopeFill(leaf);
    float petalFill = kaleidoscopeFill(petal);
    color += vec3(0.15, 0.27, 0.54) * leafFill * (0.7 + 0.3 * q.y);
    color += vec3(0.55, 0.065, 0.23) * petalFill * (1.0 - 0.78 * lattice);
    color += vec3(0.77, 0.27, 0.38) * kaleidoscopeFill(abs(petal) - 0.014);
    color += vec3(0.28, 0.58, 0.88) * kaleidoscopeFill(abs(leaf) - 0.011);
    color += vec3(0.94, 0.55, 0.19) * kaleidoscopeFill(jewel);
    color += vec3(0.73, 0.33, 0.13) * kaleidoscopeFill(ribbon - 0.008)
             * (1.0 - smoothstep(0.80, 1.47, q.y));
    color += vec3(0.28, 0.11, 0.28) * smoothstep(0.26, 0.48, lattice)
             * (1.0 - smoothstep(0.65, 1.62, radius));
    return clamp(color / (1.0 + 0.43 * radius * radius), 0.0, 1.0);
}
)glsl";

        constexpr const char* kParticles = R"glsl(
vec3 particleHash(vec2 cell) {
    vec3 hash = fract(cell.xyx * vec3(0.1031, 0.11369, 0.13787));
    hash += dot(hash, hash.yzx + 19.19);
    return fract((hash.xxy + hash.yzz) * hash.zyx);
}

vec3 particleLayer(vec2 p, float t, float size, float density, float sparkle, vec3 tint) {
    vec3 seed = particleHash(floor(p));
    // The widest halo stays within its cell, so only one cell needs sampling.
    vec2 local = fract(p) - mix(vec2(0.23), vec2(0.77), seed.xy);
    float radius2 = dot(local, local);
    float core = 1.0 - smoothstep(size * size * 0.15, size * size, radius2);
    float halo = max(1.0 - radius2 * 25.0, 0.0);
    vec2 axis = abs(local);
    float rays = (1.0 - smoothstep(0.001, 0.027, min(axis.x, axis.y)))
                 * (1.0 - smoothstep(0.025, 0.21, max(axis.x, axis.y)));
    float twinkle = 1.0 - abs(fract(t * (0.33 + seed.x * 0.31) + seed.y) * 2.0 - 1.0);
    float intensity = core + halo * halo * 0.19 + rays * sparkle * twinkle * 0.60;
    return mix(tint, vec3(0.98, 0.81, 0.59), twinkle * seed.y * sparkle)
           * intensity * step(1.0 - density, seed.z) * (0.38 + 0.62 * twinkle);
}

vec3 scene(vec2 p, vec2 uv, float t) {
    float band = p.y + 0.28 * p.x + 0.18 * sin(p.x * 2.8 + t * 0.19);
    float cloud = 1.0 - smoothstep(0.03, 0.69, abs(band));
    vec3 color = vec3(0.015, 0.022, 0.063);
    color += cloud * mix(vec3(0.073, 0.040, 0.12), vec3(0.027, 0.099, 0.15), uv.x);

    vec2 drift = t * vec2(0.11, -0.066);
    color += particleLayer(31.0 * (p + 0.29 * drift) + vec2(11.0, 7.0), t, 0.061, 0.27, 0.0,
                           vec3(0.26, 0.39, 0.56));
    color += particleLayer(18.0 * (p + 0.64 * drift) + vec2(3.0, 19.0), t, 0.060, 0.25, 0.23,
                           vec3(0.48, 0.73, 0.90));
    color += particleLayer(9.0 * (p + drift), t, 0.087, 0.17, 1.0, vec3(0.69, 0.83, 0.95));
    return clamp(color / (1.0 + 0.20 * dot(p, p)), 0.0, 1.0);
}
)glsl";

        constexpr const char* kMetaballs = R"glsl(
void metaballField(vec2 offset, float inverseRadius2, inout float field, inout vec2 slope) {
    float falloff = max(1.0 - dot(offset, offset) * inverseRadius2, 0.0);
    float falloff2 = falloff * falloff;
    field += falloff2 * falloff;
    slope -= offset * (6.0 * inverseRadius2 * falloff2);
}

vec3 scene(vec2 p, vec2 uv, float t) {
    float phase = t * 0.89;
    vec2 orbit = vec2(cos(phase), sin(phase));
    vec2 inner = vec2(cos(phase * 1.72), sin(phase * 1.72));
    vec2 swing = vec2(cos(phase * 0.66), sin(phase * 0.66));
    float field = 0.0;
    vec2 slope = vec2(0.0);
    metaballField(p - orbit * vec2(0.90, 0.46), 2.20, field, slope);
    metaballField(p + orbit.yx * vec2(0.55, 0.58), 2.61, field, slope);
    metaballField(p + orbit * vec2(0.85, 0.37) - vec2(0.03, 0.18), 3.25, field, slope);
    metaballField(p - inner * vec2(0.69, 0.56), 3.56, field, slope);
    metaballField(p - swing.yx * vec2(1.10, 0.64) + vec2(0.14, 0.21), 4.53, field, slope);

    const float iso = 0.35;
    float aa = max(fwidth(field), 0.002);
    float surface = smoothstep(iso - aa, iso + aa, field);
    // The analytic gradient gives a steep rim and a rounded interior.
    vec3 normal = normalize(vec3(-0.17 * slope, sqrt(max(field - iso + 0.018, 0.018))));
    vec3 lightDir = vec3(-0.42, 0.56, 0.714);
    vec3 halfwayDir = vec3(-0.227, 0.302, 0.926);
    float diffuse = max(dot(normal, lightDir), 0.0);
    float gloss = pow(max(dot(normal, halfwayDir), 0.0), 34.0);
    float rim = 1.0 - normal.z;
    vec3 liquid = mix(vec3(0.025, 0.24, 0.36), vec3(0.52, 0.83, 0.19), diffuse);
    liquid += vec3(0.72, 0.93, 0.70) * gloss * 0.77;
    liquid += vec3(0.06, 0.60, 0.41) * rim * rim;

    float ripple = 0.5 + 0.5 * sin(13.0 * field - t * 1.55 + 4.0 * dot(p, p));
    float halo = smoothstep(0.0, iso, field);
    vec3 background = vec3(0.024, 0.046, 0.085) + vec3(0.035, 0.19, 0.20) * halo * ripple;
    background /= 1.0 + 0.18 * dot(p, p);
    return clamp(mix(background, liquid, surface), 0.0, 1.0);
}
)glsl";

        constexpr const char* kPrism = R"glsl(
vec3 prismToLocal(vec3 v, vec2 spin, vec2 tilt, vec2 pitch) {
    vec2 yz = mat2(pitch.x, pitch.y, -pitch.y, pitch.x) * v.yz;
    vec2 xy = mat2(tilt.x, tilt.y, -tilt.y, tilt.x) * vec2(v.x, yz.x);
    vec2 xz = mat2(spin.x, spin.y, -spin.y, spin.x) * vec2(xy.x, yz.y);
    return vec3(xz.x, xy.y, xz.y);
}

vec4 prismProjections(vec3 v) {
    return vec4(v.x, 0.5 * v.x + 0.8660254 * v.z, -0.5 * v.x + 0.8660254 * v.z, v.y);
}

vec3 scene(vec2 p, vec2 uv, float t) {
    vec3 camera = vec3(0.0, 0.13, 3.74);
    vec3 ray = normalize(vec3(p.x, p.y - 0.08, -1.87));
    float skyGlow = 1.0 - smoothstep(0.08, 2.46, dot(p - vec2(0.0, 0.26), p - vec2(0.0, 0.26)));
    vec3 background = mix(vec3(0.048, 0.022, 0.035), vec3(0.19, 0.10, 0.13), skyGlow);

    // Fade the projected floor grid before it reaches the horizon.
    float floorDistance = (camera.y + 1.20) / max(-ray.y, 0.001);
    vec2 floorPosition = camera.xz + floorDistance * ray.xz;
    vec2 grid = abs(fract(floorPosition * 1.5 + 0.5) - 0.5);
    vec2 gridAA = max(fwidth(floorPosition * 1.5), vec2(0.001));
    vec2 lines = 1.0 - smoothstep(vec2(0.015), gridAA + 0.015, grid);
    vec2 shadowOffset = floorPosition * vec2(0.86, 0.97);
    float shadow = 1.0 - smoothstep(0.08, 1.04, dot(shadowOffset, shadowOffset));
    vec3 floorColor = vec3(0.102, 0.061, 0.086) + vec3(0.12, 0.066, 0.064) * max(lines.x, lines.y);
    floorColor *= 1.0 - 0.70 * shadow;
    background = mix(background, floorColor, 1.0 - smoothstep(4.6, 13.0, floorDistance));

    float spinAngle = t * 0.83 + 0.28;
    float tiltAngle = 0.28 + 0.30 * sin(t * 0.76 + 0.13);
    float pitchAngle = 0.52 * sin(t * 0.98 - 0.22);
    vec2 spin = vec2(cos(spinAngle), sin(spinAngle));
    vec2 tilt = vec2(cos(tiltAngle), sin(tiltAngle));
    vec2 pitch = vec2(cos(pitchAngle), sin(pitchAngle));
    vec3 localCamera = prismToLocal(camera, spin, tilt, pitch);
    vec3 localRay = prismToLocal(ray, spin, tilt, pitch);

    // A hexagonal prism is the intersection of three side slabs and one cap slab.
    const vec4 extent = vec4(0.66, 0.66, 0.66, 0.79);
    vec4 origin = prismProjections(localCamera);
    vec4 direction = prismProjections(localRay);
    vec4 directionSign = mix(vec4(-1.0), vec4(1.0), step(vec4(0.0), direction));
    vec4 inverseDirection = directionSign / max(abs(direction), vec4(0.00001));
    vec4 nearPlane = (-extent * directionSign - origin) * inverseDirection;
    vec4 farPlane = (extent * directionSign - origin) * inverseDirection;
    float enter = max(max(nearPlane.x, nearPlane.y), max(nearPlane.z, nearPlane.w));
    float leave = min(min(farPlane.x, farPlane.y), min(farPlane.z, farPlane.w));
    if (enter <= 0.0 || leave < enter) {
        return background;
    }

    vec3 hit = localCamera + localRay * enter;
    vec4 clearance = extent - abs(prismProjections(hit));
    vec3 normal;
    if (enter == nearPlane.x) {
        normal = vec3(-directionSign.x, 0.0, 0.0);
        clearance.x = 1.0;
    } else if (enter == nearPlane.y) {
        normal = -directionSign.y * vec3(0.5, 0.0, 0.8660254);
        clearance.y = 1.0;
    } else if (enter == nearPlane.z) {
        normal = -directionSign.z * vec3(-0.5, 0.0, 0.8660254);
        clearance.z = 1.0;
    } else {
        normal = vec3(0.0, -directionSign.w, 0.0);
        clearance.w = 1.0;
    }

    float edge = min(min(clearance.x, clearance.y), min(clearance.z, clearance.w));
    float frame = 1.0 - smoothstep(0.069, 0.078, edge);
    float border = 1.0 - smoothstep(0.015, 0.027, edge);
    float inlay = 1.0 - smoothstep(0.004, 0.012, abs(edge - 0.107));
    float capInlay = abs(normal.y) * (1.0 - smoothstep(0.005, 0.014, abs(edge - 0.30)));
    vec3 lightDir = prismToLocal(vec3(-0.38, 0.60, 0.7068), spin, tilt, pitch);
    float diffuse = max(dot(normal, lightDir), 0.0);
    float specular = pow(max(dot(normal, normalize(lightDir - localRay)), 0.0), 24.0);
    float fresnel = 1.0 - max(dot(normal, -localRay), 0.0);

    float faceHue = 0.5 + dot(normal, vec3(0.30, 0.12, 0.26));
    vec3 enamel = mix(vec3(0.19, 0.17, 0.36), vec3(0.13, 0.43, 0.45), faceHue);
    enamel *= 1.0 + 0.28 * hit.y;
    vec3 brass = mix(vec3(0.57, 0.24, 0.08), vec3(1.0, 0.66, 0.27), border);
    vec3 material = mix(enamel, brass, max(frame, 0.74 * max(inlay, capInlay)));
    vec3 color = material * (0.28 + diffuse * 0.76) + vec3(0.42, 0.31, 0.19) * specular;
    color += vec3(0.13, 0.075, 0.048) * fresnel * fresnel;
    return clamp(mix(background, color, smoothstep(0.0, 0.013, leave - enter)), 0.0, 1.0);
}
)glsl";
