// MobileGL - MobileGL/MG_Util/SelfTest/IndirectBaseInstanceProbe.h
// Copyright (c) 2026-2027 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once

#include <Includes.h>
#include <MG_Util/BackendLoaders/OpenGL/Loader.h>

namespace MobileGL::MG_Util::SelfTest {
    // What a natively executed indirect draw does with the command's baseInstance word, which
    // is "reserved, must be zero" in unextended ES.
    struct IndirectBaseInstanceBehavior {
        // The word shifts instanced (divisor != 0) attribute fetch. DirectGLES runs indirect
        // commands through glDraw*Indirect and never shifts the fetch itself, so this decides
        // whether a non-zero baseInstance selects the right per-instance attributes without
        // GL_EXT_base_instance. Adreno and Mali ES drivers shift; a driver that ignores the word
        // leaves every command on the first instance's attributes. Minecraft's multi-draw
        // terrain path depends on exactly this.
        Bool ShiftsInstancedFetch = false;
        // The word is also added to gl_InstanceID, which GL keeps zero-based. Mali does this,
        // and so does a driver that forwards the command to a Vulkan indirect draw. DirectGLES
        // subtracts it back out in rewritten shaders (PromoteDrawParameterGlobalsToUniforms).
        Bool InstanceIdIncludesBase = false;
    };

    // Both indirect forms draw one point into a 1x1 target with an int attribute of divisor 1
    // whose element i holds 100 + i; the fragment stage writes the fetched element and
    // gl_InstanceID as the color, which is read back. Reading through the framebuffer keeps
    // the probe independent of vertex-stage storage blocks, which Mali does not have. An
    // answer is recorded only when both forms drew and agree; a GL error, a missing fragment or
    // an unexpected value leaves both answers false. Restores the GL state it touches.
    IndirectBaseInstanceBehavior ProbeIndirectBaseInstance(const MG_External::GLESCapabilities& caps,
                                                           const MG_External::GLESFunctionsTable& f);
} // namespace MobileGL::MG_Util::SelfTest
