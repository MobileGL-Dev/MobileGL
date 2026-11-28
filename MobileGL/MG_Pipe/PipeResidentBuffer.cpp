// MobileGL - MobileGL/MG_Pipe/PipeResidentBuffer.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "PipeApply.h"

#include <cstring>
#include <mutex>

namespace MobileGL::MG_Pipe {
    namespace {
        struct ResidentBufferMap {
            WeakPtr<std::atomic<Bool>> Lifetime;
            const void* Base = nullptr;
        };

        struct ResidentBufferMaps {
            std::mutex Mutex;
            UnorderedMap<Uint64, ResidentBufferMap> ByHandle;
        };

        ResidentBufferMaps& ResidentMaps() {
            static auto* maps = new ResidentBufferMaps();
            return *maps;
        }

        Uint64 ResidentMapKey(MGPipeHandle handle) {
            return (static_cast<Uint64>(handle.Gen) << 32) | handle.Slot;
        }
    } // namespace

    void MGPipeNoteResidentMapBase(MGPipeHandle handle, const void* base) {
        auto& maps = ResidentMaps();
        const std::lock_guard<std::mutex> lock(maps.Mutex);
        const auto it = maps.ByHandle.find(ResidentMapKey(handle));
        if (it != maps.ByHandle.end()) it->second.Base = base;
    }

    SharedPtr<const std::atomic<Bool>> MGPipeWatchResidentBuffer(MGPipeHandle handle) {
        auto& maps = ResidentMaps();
        const std::lock_guard<std::mutex> lock(maps.Mutex);
        auto& map = maps.ByHandle[ResidentMapKey(handle)];
        if (auto lifetime = map.Lifetime.lock()) return lifetime;
        auto lifetime = MakeShared<std::atomic<Bool>>(true);
        map = {lifetime, nullptr};
        return lifetime;
    }

    Bool MGPipeSeedResidentBuffer(const std::atomic<Bool>& lifetime, void* base, const void* seed, SizeT size) {
        // A same-process donation can be revoked by the apply thread as the reply arrives.
        const std::lock_guard<std::mutex> lock(ResidentMaps().Mutex);
        if (!lifetime.load(std::memory_order_acquire)) return false;
        if (seed != nullptr) std::memcpy(base, seed, size);
        return true;
    }

    void MGPipeRevokeResidentBuffer(MGPipeHandle handle, const void* mappedBase) {
        auto& maps = ResidentMaps();
        const std::lock_guard<std::mutex> lock(maps.Mutex);
        const auto it = maps.ByHandle.find(ResidentMapKey(handle));
        if (it == maps.ByHandle.end() || (mappedBase != nullptr && mappedBase != it->second.Base)) return;
        if (auto lifetime = it->second.Lifetime.lock()) lifetime->store(false, std::memory_order_release);
        maps.ByHandle.erase(it);
    }

    void MGPipeRevokeAllResidentBuffers() {
        auto& maps = ResidentMaps();
        const std::lock_guard<std::mutex> lock(maps.Mutex);
        for (const auto& entry : maps.ByHandle) {
            if (auto lifetime = entry.second.Lifetime.lock()) lifetime->store(false, std::memory_order_release);
        }
        maps.ByHandle.clear();
    }

} // namespace MobileGL::MG_Pipe
