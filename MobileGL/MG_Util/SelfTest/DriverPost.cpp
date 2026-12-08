// MobileGL - MobileGL/MG_Util/SelfTest/DriverPost.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "DriverPostCommon.h"
#include <Config.h>
#include <MGGitHash.h>
// Only for the compile-time MAX_VERTEX_ATTRIBS constant asserted below. The POST still executes no
// MG_State code: it runs standalone, before MG_State::Init().
#include <MG_State/GLState/VertexArrayState/VertexArrayObject.h>
#include <MG_Backend/SubgroupImplementation.h>
#include <MG_Util/Converters/MGToStr/GLExtensionConverter.h>
#include <MG_Util/Async/ShaderCompilePool.h>

namespace MobileGL::MG_Util::SelfTest::DriverPostDetail {
    // Both backends' fp64 rows end the same way, and the sentence they end with depends on
    // a config flag rather than on anything either backend probes: doubles WORK on every
    // backend, but GL_ARB_gpu_shader_fp64 additionally promises 64-bit PRECISION, which only
    // a backend that consumes fp64 natively actually has. The string is opt-in either way -
    // advertising it is a decision about the whole extension's surface, not just about
    // precision - so the row has to say which way it went.
    String AppendFp64AdvertisementNote(String detail) {
        if (MG_Config::Features.AdvertiseFp64) {
            return Move(detail) +
                   ". MOBILEGL_ADVERTISE_FP64 enables GL_ARB_gpu_shader_fp64. Full precision requires native fp64.";
        }
        return Move(detail) +
               ". GL_ARB_gpu_shader_fp64 is hidden by default. MOBILEGL_ADVERTISE_FP64 controls exposure.";
    }

    // ---- "MobileGL reported ..." row assembly -------------------------------
    // The vendor/version/renderer strings mirror GL_Getter.cpp's GL_VENDOR /
    // GL_VERSION / GL_RENDERER cases; the backend API version string and the
    // extension list come from the per-backend single-source-of-truth helpers
    // (GetRendererIdentity / FormatBackendAPIVersionString /
    // BuildAdvertisedExtensions) shared with the real backends.

    // Mirrors GL_Getter.cpp's GL_VENDOR case.
    static String BuildReportedGLVendor(const RendererInfo& identity) {
        if (identity.ExtraVendor.has_value()) {
            return format("{}{}", MG_Config::CoreVendor, identity.ExtraVendor.value());
        }
        return MG_Config::CoreVendor;
    }

    // Mirrors GL_Getter.cpp's GL_VERSION case.
    static String BuildReportedGLVersion(const RendererInfo& identity) {
        return format("{} {} {}, {} Backend, GIT@" GIT_COMMIT_HASH_SHORT,
                      identity.RendererGLInfo.TargetGLVersion.toString(), MG_Config::ProjectName,
                      MG_Config::CoreVersion.toFormattedString(MG_Config::DefaultVersionStringFormatAttrib),
                      identity.BackendName);
    }

    // Mirrors GL_Getter.cpp's GL_RENDERER case.
    static String BuildReportedGLRenderer(const RendererInfo& identity, const String& backendApiVersionString) {
        return format("{} ({}) ({})", identity.RendererName, MG_Config::CoreName, backendApiVersionString);
    }

    // Mirrors GL_Getter.cpp's GL_EXTENSIONS case (space-separated).
    String JoinAdvertisedExtensions(const Vector<GLExtension>& extensions) {
        String result;
        for (const auto& extension : extensions) {
            if (!result.empty()) {
                result += " ";
            }
            result += ConvertGLExtToString(extension);
        }
        return result;
    }

    // ---- Asynchronous shader compilation ------------------------------------
    // MobileGL's OWN capability row, appended for both backends: nothing about it comes
    // from the device driver, so it is the same fact on Espryt and on Magma. The POST
    // rule ("every new capability gets a row") applies to frontend capabilities too -
    // and this one especially, because it is the capability that changes what
    // applications DO, not just what they can do: with the extension advertised, Iris
    // and Sodium batch their pipeline compiles and poll GL_COMPLETION_STATUS_KHR.
    //
    // PASS when it is on (the intended configuration once the default flips), WARN when it
    // is off: the capability is not advertised, and what stands in for it - compiling on
    // the calling thread - produces exactly the same programs, just without the overlap.
    // Either way the row names MOBILEGL_ASYNC_SHADER_COMPILE, so a user reading a POST page
    // can tell which side of the switch they are on and how to change it.
    static void AppendAsyncShaderCompileRow(ReportBuilder& builder) {
        constexpr const char* rowName = "Asynchronous shader compilation";
        if (!MG_Util::Async::AsyncShaderCompileEnabled()) {
            builder.Warn(rowName, "off; GL_KHR_parallel_shader_compile is not advertised and "
                                  "glCompileShader/glLinkProgram run on the calling thread instead. The "
                                  "programs are identical - only the overlap is lost, so a shaderpack load "
                                  "takes as long as its compiles do (set environment variable "
                                  "MOBILEGL_ASYNC_SHADER_COMPILE=1 to enable it)");
            return;
        }
        const Uint threads = MG_Util::Async::DetectShaderCompileThreadCount();
        builder.Pass(rowName, format("on with {} compiler thread{}; GL_KHR_parallel_shader_compile is advertised "
                                     "and GL_MAX_SHADER_COMPILER_THREADS_KHR = {} (set environment variable "
                                     "MOBILEGL_ASYNC_SHADER_COMPILE=0 to disable it, or "
                                     "MOBILEGL_ASYNC_SHADER_COMPILE_THREADS=n to change the count)",
                                     threads, threads == 1 ? "" : "s", threads));
    }

    // Appends the four "MobileGL reported ..." rows for one backend section.
    // GL_VENDOR and GL_VERSION only depend on the backend's static identity, so
    // they are always concrete; GL_RENDERER and GL_EXTENSIONS need data from the
    // device probe and degrade to an explanatory detail when it failed.
    void AppendMobileGLReportedRows(ReportBuilder& builder, const RendererInfo& identity,
                                    const Optional<String>& backendApiVersionString,
                                    const Optional<String>& advertisedExtensions) {
        static const String Unavailable = "unavailable (backend probe failed)";
        // Frontend capability, not a probe result, so it is appended on every path -
        // including one where the device probe failed outright.
        AppendAsyncShaderCompileRow(builder);
        builder.MobileGLReported("MobileGL reported GL_VENDOR", BuildReportedGLVendor(identity));
        builder.MobileGLReported("MobileGL reported GL_VERSION", BuildReportedGLVersion(identity));
        builder.MobileGLReported("MobileGL reported GL_RENDERER",
                                 backendApiVersionString.has_value()
                                     ? BuildReportedGLRenderer(identity, backendApiVersionString.value())
                                     : Unavailable);
        builder.MobileGLReported("MobileGL reported GL_EXTENSIONS",
                                 advertisedExtensions.has_value() ? advertisedExtensions.value() : Unavailable);
    }

    String EGLErrorSuffix(const MG_External::EGLFunctionsTable& eglFuncs) {
        if (!eglFuncs.eglGetError) {
            return "";
        }
        return format(" (EGL error 0x{:x})", eglFuncs.eglGetError());
    }

    // Suffix folded into each backend's single "Timer queries" row when the user
    // disabled timer queries; the note rides along with whatever combined verdict
    // the row carries instead of being a standalone INFO row, and spells out the
    // cause (the environment variable) and its consequence explicitly.
    String TimerQueryDisabledNote() {
        return MG_Config::Features.DisableTimerQuery
                   ? "; environment variable MOBILEGL_DISABLE_TIMERQUERY is set, disabling timer "
                     "queries as a result"
                   : "";
    }

    // ---- Vertex attribute limit --------------------------------------------
    // GL 3.3 Core mandates GL_MAX_VERTEX_ATTRIBS >= 16 (spec table 6.32); a driver below
    // that cannot back a conformant core context at all.
    constexpr Int kGL33MinVertexAttribs = 16;

    // The capacity of the per-context current-vertex-attribute array, which is also the width of
    // the Uint32 attribute masks the backends pass around. Pinned to the state layer's constant so
    // the two can never drift: a mismatch between them is precisely the defect this row guards.
    constexpr Int kMobileGLMaxVertexAttribs = MG_State::GLState::VertexArrayObject::MAX_VERTEX_ATTRIBS;
    static_assert(kMobileGLMaxVertexAttribs <= 32, "Vertex attribute masks are Uint32");
    static_assert(kMobileGLMaxVertexAttribs >= kGL33MinVertexAttribs,
                  "MobileGL cannot advertise a conformant GL 3.3 Core GL_MAX_VERTEX_ATTRIBS");

    // Both backends index a fixed-size, per-context array of current generic vertex attribute
    // values by shader input location, and both clamp the GL_MAX_VERTEX_ATTRIBS they advertise
    // to that array's capacity. A driver reporting more attributes than the array can hold used
    // to make the DirectVulkan draw path walk locations past the end of it -- an out-of-bounds
    // read in release builds, and a MOBILEGL_ASSERT abort in debug builds -- as soon as a shader
    // declared a vertex input at a high location whose array was disabled. The clamp closes that
    // hole, so this row exists to make the underlying driver/host mismatch visible rather than
    // silently swallowed.
    void EvaluateVertexAttribLimit(ReportBuilder& builder, Int deviceLimit, const char* rowName,
                                   const char* driverLimitName) {
        if (deviceLimit < kGL33MinVertexAttribs) {
            builder.Fail(rowName, format("{} = {} (< {}); OpenGL 3.3 Core requires at least {} generic vertex "
                                         "attributes, so this driver cannot back a conformant core context",
                                         driverLimitName, deviceLimit, kGL33MinVertexAttribs, kGL33MinVertexAttribs));
            return;
        }
        if (deviceLimit > kMobileGLMaxVertexAttribs) {
            builder.Warn(rowName, format("{} = {} (> {}); MobileGL clamps GL_MAX_VERTEX_ATTRIBS to {} because its "
                                         "current-vertex-attribute storage and its Uint32 attribute masks hold {} "
                                         "locations, so the driver's extra attributes stay unusable",
                                         driverLimitName, deviceLimit, kMobileGLMaxVertexAttribs,
                                         kMobileGLMaxVertexAttribs, kMobileGLMaxVertexAttribs));
            return;
        }
        builder.Pass(rowName, format("{} = {}; MobileGL advertises GL_MAX_VERTEX_ATTRIBS = {}", driverLimitName,
                                     deviceLimit, deviceLimit));
    }

    // "Shader subgroups": how this backend implements GL_KHR_shader_subgroup on this driver
    // (MG_Backend/SubgroupImplementation.h) - the driver's own operations at their native width,
    // the 32-lane compute emulation, or nothing - and whether the iterationRP repairs are armed.
    // `nativeDetail` describes what the driver offers natively, or is empty when it has nothing.
    // Returns whether GL_KHR_shader_subgroup is advertised, natively or emulated.
    Bool ReportShaderSubgroups(ReportBuilder& builder, const Bool nativeSupported, const String& nativeDetail) {
        using MG_Backend::SubgroupImplementation;
        const String itrp = MG_Backend::ShouldApplyIterationRPFixes()
                                ? "iterationRP repairs armed (MOBILEGL_ITRP_FIX)"
                                : "iterationRP repairs DISABLED (MOBILEGL_ITRP_FIX=ForceOff)";
        const SubgroupImplementation implementation = MG_Backend::ResolveSubgroupImplementation(nativeSupported);
        switch (implementation) {
        case SubgroupImplementation::Native:
            builder.Pass("Shader subgroups", format("native: {}; {}", nativeDetail, itrp));
            break;
        case SubgroupImplementation::Emulated:
            builder.Pass("Shader subgroups",
                         format("emulated: {}-lane virtual subgroups in workgroup-shared memory, compute stage "
                                "only, every feature ({}); {}",
                                MG_Backend::kEmulatedSubgroupSize,
                                nativeSupported
                                    ? "forced over native " + nativeDetail + " by MOBILEGL_SUBGROUP_EMULATION=ForceOn"
                                    : String("the driver has no subgroup operations"),
                                itrp));
            break;
        case SubgroupImplementation::None:
            builder.FailOptional("Shader subgroups",
                                 "the driver has no subgroup operations and MOBILEGL_SUBGROUP_EMULATION=ForceOff "
                                 "turned the emulation off, so GL_KHR_shader_subgroup is not advertised");
            break;
        }
        return implementation != SubgroupImplementation::None;
    }

    void EmitClipDistanceRows(ReportBuilder& builder, Vector<ClipDistancePostRow> rows) {
        for (ClipDistancePostRow& row : rows) {
            switch (row.verdict) {
            case ClipDistancePostRow::Verdict::Pass:
                builder.Pass(Move(row.name), Move(row.detail));
                break;
            case ClipDistancePostRow::Verdict::Warn:
                builder.Warn(Move(row.name), Move(row.detail));
                break;
            case ClipDistancePostRow::Verdict::FailOptional:
                builder.FailOptional(Move(row.name), Move(row.detail));
                break;
            }
        }
    }
} // namespace MobileGL::MG_Util::SelfTest::DriverPostDetail
