// MobileGL - MobileGL/MG_Util/Miscellany/MemoryPage.cpp
// Copyright (c) 2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "MemoryPage.h"

#if defined(__linux__) || defined(__ANDROID__)
#include <unistd.h>
#endif

namespace MobileGL::MG_Util {

    const MemoryPageGeometry& SystemMemoryPages() noexcept {
        static const MemoryPageGeometry pages = [] {
#if defined(__linux__) || defined(__ANDROID__)
            const long bytes = ::sysconf(_SC_PAGESIZE);
            return MemoryPageGeometry::FromBytes(bytes > 0 ? static_cast<std::size_t>(bytes) : 0);
#else
            // These platforms do not install the write-fault tracker. Preserve their
            // shadow allocation granule independently of the operating system's pages.
            return MemoryPageGeometry::FromBytes(4096);
#endif
        }();
        return pages;
    }

} // namespace MobileGL::MG_Util
