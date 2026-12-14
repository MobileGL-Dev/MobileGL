// MobileGL - MobileGL/MG_Util/Miscellany/MemoryPage.h
// Copyright (c) 2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once

#include <bit>
#include <cstddef>

namespace MobileGL::MG_Util {

    struct MemoryPageGeometry {
        std::size_t Bytes = 0;
        unsigned Shift = 0;

        static constexpr MemoryPageGeometry FromBytes(std::size_t bytes) {
            if (!std::has_single_bit(bytes)) return {};
            return {bytes, static_cast<unsigned>(std::countr_zero(bytes))};
        }

        constexpr std::size_t AlignDown(std::size_t value) const { return value & ~(Bytes - 1); }
        constexpr std::size_t AlignUp(std::size_t value) const { return AlignDown(value + Bytes - 1); }
        constexpr std::size_t PageIndex(std::size_t offset) const { return offset >> Shift; }
    };

    // Process-wide geometry. Bytes == 0 means the kernel query failed; callers must not
    // protect memory using a guessed page size. Initialize outside signal handlers.
    const MemoryPageGeometry& SystemMemoryPages() noexcept;

} // namespace MobileGL::MG_Util
