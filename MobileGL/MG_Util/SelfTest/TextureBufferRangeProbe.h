// MobileGL - MobileGL/MG_Util/SelfTest/TextureBufferRangeProbe.h
// Copyright (c) 2026-2027 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once

#include <Includes.h>
#include <MG_Util/BackendLoaders/OpenGL/Loader.h>
#include <MG_Util/SelfTest/DriverBugProbes.h>

namespace MobileGL::MG_Util::SelfTest {
    // Whether the driver's glTexBufferRange view starts at its offset (GL 4.6 / ES 3.2 section
    // 8.9: texel 0 of the view is the texel at `offset` bytes into the buffer). DirectGLES
    // advertises GL_ARB_texture_buffer_range only on Honored.
    //
    // THE CONTROL first: a whole-buffer glTexBuffer view must read texels 0 and 1 of the buffer,
    // or the draw and readback themselves are broken and there is no verdict. Then THE SUBJECT:
    // a glTexBufferRange view at the smallest offset that is a multiple of both
    // GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT and the 4-byte texel must read the texels at that
    // offset. Reading the control's texels instead is OffsetIgnored; anything else, a GL error
    // or a setup failure is Inconclusive.
    //
    // Needs the buffer-texture tier and offset alignment already in `caps`. Restores every piece
    // of GL state it touches.
    MG_External::GLESCapabilities::TextureBufferRangeVerdict ProbeTextureBufferRange(
        const MG_External::GLESCapabilities& caps, const MG_External::GLESFunctionsTable& gl);

    const char* TextureBufferRangeVerdictName(MG_External::GLESCapabilities::TextureBufferRangeVerdict verdict);

    // The POST's Known Driver Bugs entry for an OffsetIgnored verdict, and nothing for any other.
    Optional<DriverBugFinding> DescribeTextureBufferRangeBug(
        MG_External::GLESCapabilities::TextureBufferRangeVerdict verdict);
} // namespace MobileGL::MG_Util::SelfTest
