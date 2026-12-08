// MobileGL - MobileGL/MG_Util/SelfTest/IndirectBaseInstanceFetchProbe.h
// Copyright (c) 2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once

#include <Includes.h>
#include <MG_Util/BackendLoaders/OpenGL/Loader.h>

namespace MobileGL::MG_Util::SelfTest {
    // Whether a natively executed indirect draw applies the command's baseInstance word
    // ("reserved, must be zero" in unextended ES) to instanced (divisor != 0) attribute fetch.
    // DirectGLES runs indirect commands through glDraw*Indirect and never shifts the fetch
    // itself, so this decides whether a non-zero baseInstance selects the right per-instance
    // attributes without GL_EXT_base_instance. Adreno's ES driver shifts; a driver that ignores
    // the word leaves every command on the first instance's attributes. Minecraft's multi-draw
    // terrain path depends on exactly this.
    //
    // Both indirect forms draw one point with an int attribute of divisor 1 whose element i holds
    // 100 + i, and the vertex shader stores what it fetched. True only when both read element
    // baseInstance; a GL error or any other value is no. Restores the GL state it touches.
    Bool ProbeIndirectBaseInstanceShiftsInstancedFetch(const MG_External::GLESCapabilities& caps,
                                                       const MG_External::GLESFunctionsTable& f);
} // namespace MobileGL::MG_Util::SelfTest
