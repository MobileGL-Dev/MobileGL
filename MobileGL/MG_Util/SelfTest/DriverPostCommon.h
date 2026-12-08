// MobileGL - MobileGL/MG_Util/SelfTest/DriverPostCommon.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header
//
// What the GLES (DriverPostGles.cpp) and Vulkan (DriverPostVulkan.cpp) POSTs share: the row
// builder, the "MobileGL reported ..." rows and the rows both backends word the same way.

#pragma once

#include "DriverPost.h"
#include "DriverPostClipDistance.h"
#include <Includes.h>
#include <MG_Util/BackendLoaders/OpenGL/Loader.h>
#include <algorithm>

namespace MobileGL::MG_Util::SelfTest::DriverPostDetail {
    // Display ranks for PostCheck::displayRank: within one backend section, FAIL
    // rows render first, then WARN, then PASS, then the device-driver identity
    // strings, and always last (regardless of status) the strings MobileGL itself
    // reports to applications. Rows are stable-sorted, so relative order within a
    // rank is preserved. Purely cosmetic: the verdict computation is unaffected.
    //
    // There is no rank between PASS and the identity blocks because there are no INFO
    // capability rows any more - see the taxonomy on ReportBuilder below.
    enum DisplayRank : Int {
        RankFail = 0,
        RankWarn = 1,
        RankPass = 2,
        RankDriverReported = 3,
        RankMobileGLReported = 4,
    };

    // ===================== THE ROW VERDICT TAXONOMY =====================
    //
    // EVERY CAPABILITY ROW IS PASS, WARN OR FAIL. INFO IS FOR IDENTITY ONLY - renderer
    // names, version strings, driver strings - and there is deliberately no way to emit an
    // INFO capability row from here: the only INFO emitters are the two identity helpers at
    // the bottom of this struct. A row that says "not supported; no impact today" tells a
    // reader nothing about whether their application will work, which is the one question
    // the screen exists to answer.
    //
    //   PASS - the backend supports the capability directly.
    //   WARN - the backend does NOT support it directly, but a MobileGL quirk substitutes
    //          and the application still sees correct behavior. The detail names the
    //          substitute and whatever it costs.
    //   FAIL - unsupported, with no substitute: an application that uses it gets wrong
    //          output, a failed draw, or nothing at all. The detail says what breaks.
    //
    // FAIL comes in two flavours, and the difference is about the BACKEND, not the row.
    // Fail() is for a capability the backend cannot start without, and it drives the
    // backend summary to UNSUPPORTED. FailOptional() is for a capability that is just as
    // unusable but that the backend runs fine without, so the summary stays DEGRADED - a
    // device with no dual-source blend still plays Minecraft, and reporting the whole
    // backend as unusable because of it would be a lie in the other direction.
    struct ReportBuilder {
        BackendPostReport report;
        Bool fatalFailed = false;
        Bool warnUnmet = false;

        void Pass(String name, String detail) { report.checks.push_back({Move(name), "PASS", Move(detail), RankPass}); }

        // FAIL on a capability the backend cannot run without: the backend summary becomes
        // UNSUPPORTED.
        void Fail(String name, String detail) {
            fatalFailed = true;
            report.checks.push_back({Move(name), "FAIL", Move(detail), RankFail});
        }

        // FAIL on a capability with no substitute that the backend can nonetheless run
        // without. The row is as red as any other FAIL - an application using it does not
        // work - but the backend summary degrades rather than declaring the whole backend
        // unusable.
        void FailOptional(String name, String detail) {
            warnUnmet = true;
            report.checks.push_back({Move(name), "FAIL", Move(detail), RankFail});
        }

        void Warn(String name, String detail) {
            warnUnmet = true;
            report.checks.push_back({Move(name), "WARN", Move(detail), RankWarn});
        }

        // A "Backend driver reported ..." identity string straight from the device
        // driver; rendered after the regular rows.
        void DriverReported(String name, String detail) {
            report.checks.push_back({Move(name), "INFO", Move(detail), RankDriverReported});
        }

        // A "MobileGL reported ..." string: what MobileGL itself reports to
        // applications on this backend; always rendered at the very bottom.
        void MobileGLReported(String name, String detail) {
            report.checks.push_back({Move(name), "INFO", Move(detail), RankMobileGLReported});
        }

        void Finalize() {
            report.verdict = fatalFailed ? "UNSUPPORTED" : (warnUnmet ? "DEGRADED" : "OK");
            std::stable_sort(report.checks.begin(), report.checks.end(),
                             [](const PostCheck& a, const PostCheck& b) { return a.displayRank < b.displayRank; });
        }
    };

    // Runs a callable when the enclosing scope exits, so driver teardown still happens
    // even if a String/format allocation throws while report rows are being built.
    template <typename Callable>
    struct ScopeGuard {
        explicit ScopeGuard(Callable callable) : onExit(Move(callable)) {}
        ScopeGuard(const ScopeGuard&) = delete;
        ScopeGuard& operator=(const ScopeGuard&) = delete;
        ~ScopeGuard() { onExit(); }

    private:
        Callable onExit;
    };

    String AppendFp64AdvertisementNote(String detail);
    // Mirrors GL_Getter.cpp's GL_EXTENSIONS case (space-separated).
    String JoinAdvertisedExtensions(const Vector<GLExtension>& extensions);
    void AppendMobileGLReportedRows(ReportBuilder& builder, const RendererInfo& identity,
                                    const Optional<String>& backendApiVersionString,
                                    const Optional<String>& advertisedExtensions);
    String EGLErrorSuffix(const MG_External::EGLFunctionsTable& eglFuncs);
    String TimerQueryDisabledNote();
    void EvaluateVertexAttribLimit(ReportBuilder& builder, Int deviceLimit, const char* rowName,
                                   const char* driverLimitName);
    // Returns whether GL_KHR_shader_subgroup is advertised, natively or emulated.
    Bool ReportShaderSubgroups(ReportBuilder& builder, const Bool nativeSupported, const String& nativeDetail);
    void EmitClipDistanceRows(ReportBuilder& builder, Vector<ClipDistancePostRow> rows);
} // namespace MobileGL::MG_Util::SelfTest::DriverPostDetail
