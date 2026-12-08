// MobileGL - MobileGL/MG_Util/SelfTest/DriverPostVulkan.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "DriverPostCommon.h"
#include "DriverPostIterationRPWitness.h"
#include "DriverPostIterationRPWitnessSpv.h"
#include "PrimitivesGeneratedNoXfbProbe.h"
#include "TextureBufferRangeProbe.h"
#include <Config.h>
#include <MG_Backend/DirectVulkan/BackendObject_DirectVulkan.h>
#include <MG_Util/Converters/GLToStr/GLEnumConverter.h>
#include <MG_Util/Converters/MGToGL/TextureEnumConverter.h>
#include <MG_Util/Converters/MGToStr/TextureEnumConverter.h>
#include <MG_Util/Texture/TextureFormatProcessor.h>
#include <chrono>
#include <cstring>
#include <limits>
#include <thread>

#if !defined(_WIN32)
#include <dlfcn.h>
#endif

namespace MobileGL::MG_Util::SelfTest {
    using namespace DriverPostDetail;

    namespace {
        // The Vulkan loader is bootstrapped through dlopen + vkGetInstanceProcAddr instead of
        // static linking so the POST also works in build configurations that do not link a
        // Vulkan loader (and degrades gracefully when the device ships none). The library
        // handle is intentionally never closed: Android Vulkan ICDs may register threads and
        // state that do not survive unloading, and the loader stays resident for the real
        // backend anyway.
        void* OpenVulkanLoaderLibrary() {
#if defined(_WIN32)
            return reinterpret_cast<void*>(LoadLibraryA("vulkan-1.dll"));
#else
            static const char* const LoaderNames[] = {
#if defined(__APPLE__)
                "libvulkan.dylib",
                "libvulkan.1.dylib",
                "libMoltenVK.dylib",
#else
                "libvulkan.so.1",
                "libvulkan.so",
#endif
            };
            for (const char* name : LoaderNames) {
                if (void* library = dlopen(name, RTLD_LOCAL | RTLD_NOW)) {
                    MGLOG_I("Driver POST: loaded Vulkan loader library: %s", name);
                    return library;
                }
            }
            return nullptr;
#endif
        }

        void* VulkanLoaderSymbol(void* library, const char* name) {
#if defined(_WIN32)
            return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name));
#else
            return dlsym(library, name);
#endif
        }

        Bool HasVkExtension(const Vector<VkExtensionProperties>& extensions, const char* name) {
            return std::any_of(extensions.begin(), extensions.end(), [name](const VkExtensionProperties& extension) {
                return std::strcmp(extension.extensionName, name) == 0;
            });
        }

        String VkApiVersionToString(Uint32 version) {
            return format("{}.{}.{}", VK_VERSION_MAJOR(version), VK_VERSION_MINOR(version), VK_VERSION_PATCH(version));
        }

        // Real timestamp-query probe, emitting the backend's single "Timer queries" row:
        // a throwaway logical device records two vkCmdWriteTimestamp(BOTTOM_OF_PIPE)
        // queries and reads them back. Both outcomes state the validBits and period
        // values (the facts of the old standalone rows): PASS adds the observed span,
        // FAIL names the step (and VkResult) that broke. Every created object is torn
        // down from a scope guard before the caller's instance guard runs.
        void ProbeVulkanTimerQuery(ReportBuilder& builder, PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                   VkInstance instance, VkPhysicalDevice physicalDevice,
                                   Uint32 graphicsQueueFamilyIndex, Uint32 timestampValidBits, Float timestampPeriod) {
            const String disabledNote = TimerQueryDisabledNote();
            const String timestampFacts =
                format("timestampValidBits = {} on the graphics queue family; timestampPeriod = {} ns per tick",
                       timestampValidBits, timestampPeriod);
            // FailOptional, for the same reason as the GLES row: the backend does not need to
            // time GPU work in order to run.
            const auto fail = [&](const String& detail) {
                builder.FailOptional("Timer queries", timestampFacts + "; but " + detail + disabledNote);
            };
            const auto vkCreateDeviceFn =
                reinterpret_cast<PFN_vkCreateDevice>(getInstanceProcAddr(instance, "vkCreateDevice"));
            const auto vkDestroyDeviceFn =
                reinterpret_cast<PFN_vkDestroyDevice>(getInstanceProcAddr(instance, "vkDestroyDevice"));
            const auto vkGetDeviceQueueFn =
                reinterpret_cast<PFN_vkGetDeviceQueue>(getInstanceProcAddr(instance, "vkGetDeviceQueue"));
            const auto vkCreateCommandPoolFn =
                reinterpret_cast<PFN_vkCreateCommandPool>(getInstanceProcAddr(instance, "vkCreateCommandPool"));
            const auto vkDestroyCommandPoolFn =
                reinterpret_cast<PFN_vkDestroyCommandPool>(getInstanceProcAddr(instance, "vkDestroyCommandPool"));
            const auto vkAllocateCommandBuffersFn = reinterpret_cast<PFN_vkAllocateCommandBuffers>(
                getInstanceProcAddr(instance, "vkAllocateCommandBuffers"));
            const auto vkBeginCommandBufferFn =
                reinterpret_cast<PFN_vkBeginCommandBuffer>(getInstanceProcAddr(instance, "vkBeginCommandBuffer"));
            const auto vkEndCommandBufferFn =
                reinterpret_cast<PFN_vkEndCommandBuffer>(getInstanceProcAddr(instance, "vkEndCommandBuffer"));
            const auto vkCreateQueryPoolFn =
                reinterpret_cast<PFN_vkCreateQueryPool>(getInstanceProcAddr(instance, "vkCreateQueryPool"));
            const auto vkDestroyQueryPoolFn =
                reinterpret_cast<PFN_vkDestroyQueryPool>(getInstanceProcAddr(instance, "vkDestroyQueryPool"));
            const auto vkCmdResetQueryPoolFn =
                reinterpret_cast<PFN_vkCmdResetQueryPool>(getInstanceProcAddr(instance, "vkCmdResetQueryPool"));
            const auto vkCmdWriteTimestampFn =
                reinterpret_cast<PFN_vkCmdWriteTimestamp>(getInstanceProcAddr(instance, "vkCmdWriteTimestamp"));
            const auto vkCreateFenceFn =
                reinterpret_cast<PFN_vkCreateFence>(getInstanceProcAddr(instance, "vkCreateFence"));
            const auto vkDestroyFenceFn =
                reinterpret_cast<PFN_vkDestroyFence>(getInstanceProcAddr(instance, "vkDestroyFence"));
            const auto vkWaitForFencesFn =
                reinterpret_cast<PFN_vkWaitForFences>(getInstanceProcAddr(instance, "vkWaitForFences"));
            const auto vkQueueSubmitFn =
                reinterpret_cast<PFN_vkQueueSubmit>(getInstanceProcAddr(instance, "vkQueueSubmit"));
            const auto vkGetQueryPoolResultsFn =
                reinterpret_cast<PFN_vkGetQueryPoolResults>(getInstanceProcAddr(instance, "vkGetQueryPoolResults"));
            const auto vkDeviceWaitIdleFn =
                reinterpret_cast<PFN_vkDeviceWaitIdle>(getInstanceProcAddr(instance, "vkDeviceWaitIdle"));

            if (vkCreateDeviceFn == nullptr || vkDestroyDeviceFn == nullptr || vkGetDeviceQueueFn == nullptr ||
                vkCreateCommandPoolFn == nullptr || vkDestroyCommandPoolFn == nullptr ||
                vkAllocateCommandBuffersFn == nullptr || vkBeginCommandBufferFn == nullptr ||
                vkEndCommandBufferFn == nullptr || vkCreateQueryPoolFn == nullptr || vkDestroyQueryPoolFn == nullptr ||
                vkCmdResetQueryPoolFn == nullptr || vkCmdWriteTimestampFn == nullptr || vkCreateFenceFn == nullptr ||
                vkDestroyFenceFn == nullptr || vkWaitForFencesFn == nullptr || vkQueueSubmitFn == nullptr ||
                vkGetQueryPoolResultsFn == nullptr || vkDeviceWaitIdleFn == nullptr) {
                fail("vkGetInstanceProcAddr could not resolve the entry points required for the "
                     "timestamp probe");
                return;
            }

            const Float queuePriority = 1.0f;
            VkDeviceQueueCreateInfo queueInfo{};
            queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueInfo.queueFamilyIndex = graphicsQueueFamilyIndex;
            queueInfo.queueCount = 1;
            queueInfo.pQueuePriorities = &queuePriority;

            VkDeviceCreateInfo deviceInfo{};
            deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            deviceInfo.queueCreateInfoCount = 1;
            deviceInfo.pQueueCreateInfos = &queueInfo;

            VkDevice device = VK_NULL_HANDLE;
            VkResult result = vkCreateDeviceFn(physicalDevice, &deviceInfo, nullptr, &device);
            if (result != VK_SUCCESS || device == VK_NULL_HANDLE) {
                fail(format("vkCreateDevice failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkCommandPool commandPool = VK_NULL_HANDLE;
            VkQueryPool queryPool = VK_NULL_HANDLE;
            VkFence fence = VK_NULL_HANDLE;
            Bool fenceWaitTimedOut = false;
            // Same teardown-on-every-path style as the caller's instance guard; runs
            // before that guard, so device objects die before the instance does. The
            // idle wait keeps an in-flight submission from racing object destruction.
            const ScopeGuard destroyDeviceObjects([&]() {
                if (fenceWaitTimedOut) {
                    // The probe fence never signaled within its timeout, so the
                    // submission may still be executing - or the GPU is hung.
                    // vkDeviceWaitIdle could then block forever and destroying
                    // in-flight objects is undefined, so the probe deliberately
                    // leaks the device objects (device, pools, fence): a hung
                    // GPU must not hang the POST.
                    return;
                }
                vkDeviceWaitIdleFn(device);
                if (fence != VK_NULL_HANDLE) {
                    vkDestroyFenceFn(device, fence, nullptr);
                }
                if (queryPool != VK_NULL_HANDLE) {
                    vkDestroyQueryPoolFn(device, queryPool, nullptr);
                }
                if (commandPool != VK_NULL_HANDLE) {
                    vkDestroyCommandPoolFn(device, commandPool, nullptr);
                }
                vkDestroyDeviceFn(device, nullptr);
            });

            VkQueue queue = VK_NULL_HANDLE;
            vkGetDeviceQueueFn(device, graphicsQueueFamilyIndex, 0, &queue);
            if (queue == VK_NULL_HANDLE) {
                fail("vkGetDeviceQueue returned a null graphics queue");
                return;
            }

            VkCommandPoolCreateInfo poolInfo{};
            poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            poolInfo.queueFamilyIndex = graphicsQueueFamilyIndex;
            result = vkCreateCommandPoolFn(device, &poolInfo, nullptr, &commandPool);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateCommandPool failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkCommandBufferAllocateInfo allocInfo{};
            allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            allocInfo.commandPool = commandPool;
            allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            allocInfo.commandBufferCount = 1;
            VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
            result = vkAllocateCommandBuffersFn(device, &allocInfo, &commandBuffer);
            if (result != VK_SUCCESS) {
                fail(format("vkAllocateCommandBuffers failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkQueryPoolCreateInfo queryPoolInfo{};
            queryPoolInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            queryPoolInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
            queryPoolInfo.queryCount = 2;
            result = vkCreateQueryPoolFn(device, &queryPoolInfo, nullptr, &queryPool);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateQueryPool failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkCommandBufferBeginInfo beginInfo{};
            beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            result = vkBeginCommandBufferFn(commandBuffer, &beginInfo);
            if (result != VK_SUCCESS) {
                fail(format("vkBeginCommandBuffer failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            vkCmdResetQueryPoolFn(commandBuffer, queryPool, 0, 2);
            vkCmdWriteTimestampFn(commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queryPool, 0);
            vkCmdWriteTimestampFn(commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queryPool, 1);
            result = vkEndCommandBufferFn(commandBuffer);
            if (result != VK_SUCCESS) {
                fail(format("vkEndCommandBuffer failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkFenceCreateInfo fenceInfo{};
            fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            result = vkCreateFenceFn(device, &fenceInfo, nullptr, &fence);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateFence failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkSubmitInfo submitInfo{};
            submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submitInfo.commandBufferCount = 1;
            submitInfo.pCommandBuffers = &commandBuffer;
            result = vkQueueSubmitFn(queue, 1, &submitInfo, fence);
            if (result != VK_SUCCESS) {
                fail(format("vkQueueSubmit failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            constexpr Uint64 FenceTimeoutNs = 5'000'000'000ull; // 5 s: a POST must never hang the launcher
            result = vkWaitForFencesFn(device, 1, &fence, VK_TRUE, FenceTimeoutNs);
            if (result != VK_SUCCESS) {
                // Skip the teardown idle wait too (see the scope guard): the
                // submission is still pending on a possibly-hung GPU.
                fenceWaitTimedOut = true;
                fail(format("vkWaitForFences did not signal within 5 s (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            Uint64 timestamps[2] = {0, 0};
            result = vkGetQueryPoolResultsFn(device, queryPool, 0, 2, sizeof(timestamps), timestamps, sizeof(Uint64),
                                             VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            if (result != VK_SUCCESS) {
                fail(format("vkGetQueryPoolResults failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            const Uint64 validMask = timestampValidBits >= 64 ? ~0ull : ((1ull << timestampValidBits) - 1ull);
            const Uint64 t0 = timestamps[0] & validMask;
            const Uint64 t1 = timestamps[1] & validMask;
            if (t1 < t0) {
                fail(format("timestamps are not monotonic (t0 = {}, t1 = {})", t0, t1));
                return;
            }
            const Uint64 elapsedNs =
                static_cast<Uint64>(static_cast<Double>(t1 - t0) * static_cast<Double>(timestampPeriod));
            builder.Pass("Timer queries",
                         timestampFacts +
                             format("; timer query functional (t1 >= t0, probe observed {} ns)", elapsedNs) +
                             disabledNote);
        }

        // GL_PRIMITIVES_GENERATED for draws made with transform feedback INACTIVE. GL
        // defines the query to count them; the DirectVulkan backend serves it from the
        // stream query's primitivesNeeded, and an affected Mali driver answers 0 there
        // unless a capture span is open - the exact shape the CTS uses to measure the
        // tessellator (see PrimitivesGeneratedNoXfbProbe.h). One row:
        //   PASS - the stream query counts the capture-less draw exactly.
        //   WARN - it answers 0, and the CLIPPING_INPUT_PRIMITIVES statistics control
        //          on the same draw answers exactly right, so the renderer substitutes
        //          a pipeline-statistics pool for such draws (the same probe, run at
        //          renderer bring-up, is what arms it).
        //   FAIL (optional) - it answers 0 with no working substitute, or the probe
        //          could not reach a verdict; applications sizing capture buffers from
        //          the query get 0.
        // Throwaway device on purpose, like every probe here: the row reports the
        // driver, not the renderer's configuration - MOBILEGL_MAGMA_PRIMGEN_QUERY_REROUTE
        // steers the renderer, never this row.
        void ProbeVulkanPrimitivesGeneratedNoXfb(ReportBuilder& builder, PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                                 VkInstance instance, VkPhysicalDevice physicalDevice,
                                                 Uint32 graphicsQueueFamilyIndex,
                                                 const Vector<VkExtensionProperties>& deviceExtensions,
                                                 const VkPhysicalDeviceFeatures& features,
                                                 PFN_vkGetPhysicalDeviceFeatures2 getFeatures2,
                                                 PFN_vkGetPhysicalDeviceProperties2 getProperties2) {
            constexpr const char* RowName = "Primitives-generated query without capture";
            const auto fail = [&](String detail) { builder.FailOptional(RowName, Move(detail)); };

            if (!HasVkExtension(deviceExtensions, VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME) ||
                getFeatures2 == nullptr || getProperties2 == nullptr) {
                fail("Without VK_EXT_transform_feedback, the backend has no GPU counter for "
                     "GL_PRIMITIVES_GENERATED, even during capture.");
                return;
            }
            VkPhysicalDeviceTransformFeedbackFeaturesEXT xfbFeatures{};
            xfbFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT;
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext = &xfbFeatures;
            getFeatures2(physicalDevice, &features2);
            VkPhysicalDeviceTransformFeedbackPropertiesEXT xfbProperties{};
            xfbProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT;
            VkPhysicalDeviceProperties2 properties2{};
            properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            properties2.pNext = &xfbProperties;
            getProperties2(physicalDevice, &properties2);
            if (xfbFeatures.transformFeedback != VK_TRUE || xfbProperties.transformFeedbackQueries != VK_TRUE) {
                fail("VK_EXT_transform_feedback does not provide usable stream queries on this device. "
                     "GL_PRIMITIVES_GENERATED and GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN return 0.");
                return;
            }

            const auto vkCreateDeviceFn =
                reinterpret_cast<PFN_vkCreateDevice>(getInstanceProcAddr(instance, "vkCreateDevice"));
            const auto vkDestroyDeviceFn =
                reinterpret_cast<PFN_vkDestroyDevice>(getInstanceProcAddr(instance, "vkDestroyDevice"));
            const auto vkGetDeviceQueueFn =
                reinterpret_cast<PFN_vkGetDeviceQueue>(getInstanceProcAddr(instance, "vkGetDeviceQueue"));
            if (vkCreateDeviceFn == nullptr || vkDestroyDeviceFn == nullptr || vkGetDeviceQueueFn == nullptr) {
                fail("vkGetInstanceProcAddr could not resolve the device-creation entry points");
                return;
            }

            const Float queuePriority = 1.0f;
            VkDeviceQueueCreateInfo queueInfo{};
            queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueInfo.queueFamilyIndex = graphicsQueueFamilyIndex;
            queueInfo.queueCount = 1;
            queueInfo.pQueuePriorities = &queuePriority;

            // Only what the probe itself needs: the transform feedback feature (a
            // stream-query pool may not be created without it), the two candidate
            // substitutes' features, and tessellationShader for the PATCHES shape -
            // each only where the device has it. The dedicated
            // primitives-generated query is taken with BOTH its bits or not at all,
            // mirroring the renderer (without the discard bit two of the three
            // shapes may not run inside it).
            VkPhysicalDeviceFeatures enabledFeatures{};
            enabledFeatures.pipelineStatisticsQuery = features.pipelineStatisticsQuery;
            enabledFeatures.tessellationShader = features.tessellationShader;
            VkPhysicalDeviceTransformFeedbackFeaturesEXT enabledXfbFeatures{};
            enabledXfbFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT;
            enabledXfbFeatures.transformFeedback = VK_TRUE;
            const char* enabledExtensions[2] = {VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME, nullptr};
            Uint32 enabledExtensionCount = 1;

            Bool primitivesGeneratedQueryUsable = false;
            VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT enabledPgqFeatures{};
            enabledPgqFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT;
            if (HasVkExtension(deviceExtensions, VK_EXT_PRIMITIVES_GENERATED_QUERY_EXTENSION_NAME)) {
                VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT pgqQuery{};
                pgqQuery.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT;
                VkPhysicalDeviceFeatures2 pgqFeatures2{};
                pgqFeatures2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
                pgqFeatures2.pNext = &pgqQuery;
                getFeatures2(physicalDevice, &pgqFeatures2);
                if (pgqQuery.primitivesGeneratedQuery == VK_TRUE &&
                    pgqQuery.primitivesGeneratedQueryWithRasterizerDiscard == VK_TRUE) {
                    primitivesGeneratedQueryUsable = true;
                    enabledPgqFeatures.primitivesGeneratedQuery = VK_TRUE;
                    enabledPgqFeatures.primitivesGeneratedQueryWithRasterizerDiscard = VK_TRUE;
                    enabledPgqFeatures.pNext = &enabledXfbFeatures;
                    enabledExtensions[enabledExtensionCount++] = VK_EXT_PRIMITIVES_GENERATED_QUERY_EXTENSION_NAME;
                }
            }

            VkDeviceCreateInfo deviceInfo{};
            deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            deviceInfo.pNext = primitivesGeneratedQueryUsable ? static_cast<const void*>(&enabledPgqFeatures)
                                                              : static_cast<const void*>(&enabledXfbFeatures);
            deviceInfo.queueCreateInfoCount = 1;
            deviceInfo.pQueueCreateInfos = &queueInfo;
            deviceInfo.enabledExtensionCount = enabledExtensionCount;
            deviceInfo.ppEnabledExtensionNames = enabledExtensions;
            deviceInfo.pEnabledFeatures = &enabledFeatures;

            VkDevice device = VK_NULL_HANDLE;
            const VkResult createResult = vkCreateDeviceFn(physicalDevice, &deviceInfo, nullptr, &device);
            if (createResult != VK_SUCCESS || device == VK_NULL_HANDLE) {
                fail(format("vkCreateDevice failed (VkResult = {})", static_cast<Int>(createResult)));
                return;
            }
            // The probe's own teardown destroys (and idle-waits) everything it created -
            // EXCEPT when its bounded fence wait expires, where it deliberately leaks
            // every child object rather than touch a possibly hung GPU. This device must
            // then leak with them: vkDestroyDevice requires its children destroyed and its
            // queues idle, and on the driver that just missed a 5 s deadline the realistic
            // outcome is a block inside vkDestroyDevice - the POST hang the bound exists to
            // prevent. Same shape as the timestamp probe's guard above and the iterationRP
            // witness's below.
            Bool probeFenceWaitTimedOut = false;
            const ScopeGuard destroyDevice([&]() {
                if (probeFenceWaitTimedOut) {
                    return;
                }
                vkDestroyDeviceFn(device, nullptr);
            });

            VkQueue queue = VK_NULL_HANDLE;
            vkGetDeviceQueueFn(device, graphicsQueueFamilyIndex, 0, &queue);
            if (queue == VK_NULL_HANDLE) {
                fail("vkGetDeviceQueue returned a null graphics queue");
                return;
            }

            PrimitivesGeneratedNoXfbProbeContext probeContext;
            probeContext.device = device;
            probeContext.queue = queue;
            probeContext.queueFamilyIndex = graphicsQueueFamilyIndex;
            probeContext.transformFeedbackQueriesUsable = true;
            probeContext.primitivesGeneratedQueryUsable = primitivesGeneratedQueryUsable;
            probeContext.pipelineStatisticsEnabled = enabledFeatures.pipelineStatisticsQuery == VK_TRUE;
            probeContext.tessellationEnabled = enabledFeatures.tessellationShader == VK_TRUE;
            auto& fns = probeContext.fns;
            const auto resolve = [&](const char* name) { return getInstanceProcAddr(instance, name); };
            fns.vkCreateCommandPool = reinterpret_cast<PFN_vkCreateCommandPool>(resolve("vkCreateCommandPool"));
            fns.vkDestroyCommandPool = reinterpret_cast<PFN_vkDestroyCommandPool>(resolve("vkDestroyCommandPool"));
            fns.vkAllocateCommandBuffers =
                reinterpret_cast<PFN_vkAllocateCommandBuffers>(resolve("vkAllocateCommandBuffers"));
            fns.vkBeginCommandBuffer = reinterpret_cast<PFN_vkBeginCommandBuffer>(resolve("vkBeginCommandBuffer"));
            fns.vkEndCommandBuffer = reinterpret_cast<PFN_vkEndCommandBuffer>(resolve("vkEndCommandBuffer"));
            fns.vkCreateQueryPool = reinterpret_cast<PFN_vkCreateQueryPool>(resolve("vkCreateQueryPool"));
            fns.vkDestroyQueryPool = reinterpret_cast<PFN_vkDestroyQueryPool>(resolve("vkDestroyQueryPool"));
            fns.vkCmdResetQueryPool = reinterpret_cast<PFN_vkCmdResetQueryPool>(resolve("vkCmdResetQueryPool"));
            fns.vkCmdBeginQuery = reinterpret_cast<PFN_vkCmdBeginQuery>(resolve("vkCmdBeginQuery"));
            fns.vkCmdEndQuery = reinterpret_cast<PFN_vkCmdEndQuery>(resolve("vkCmdEndQuery"));
            fns.vkCmdBeginQueryIndexedEXT =
                reinterpret_cast<PFN_vkCmdBeginQueryIndexedEXT>(resolve("vkCmdBeginQueryIndexedEXT"));
            fns.vkCmdEndQueryIndexedEXT =
                reinterpret_cast<PFN_vkCmdEndQueryIndexedEXT>(resolve("vkCmdEndQueryIndexedEXT"));
            fns.vkCreateRenderPass = reinterpret_cast<PFN_vkCreateRenderPass>(resolve("vkCreateRenderPass"));
            fns.vkDestroyRenderPass = reinterpret_cast<PFN_vkDestroyRenderPass>(resolve("vkDestroyRenderPass"));
            fns.vkCreateFramebuffer = reinterpret_cast<PFN_vkCreateFramebuffer>(resolve("vkCreateFramebuffer"));
            fns.vkDestroyFramebuffer = reinterpret_cast<PFN_vkDestroyFramebuffer>(resolve("vkDestroyFramebuffer"));
            fns.vkCmdBeginRenderPass = reinterpret_cast<PFN_vkCmdBeginRenderPass>(resolve("vkCmdBeginRenderPass"));
            fns.vkCmdEndRenderPass = reinterpret_cast<PFN_vkCmdEndRenderPass>(resolve("vkCmdEndRenderPass"));
            fns.vkCreateShaderModule = reinterpret_cast<PFN_vkCreateShaderModule>(resolve("vkCreateShaderModule"));
            fns.vkDestroyShaderModule = reinterpret_cast<PFN_vkDestroyShaderModule>(resolve("vkDestroyShaderModule"));
            fns.vkCreatePipelineLayout =
                reinterpret_cast<PFN_vkCreatePipelineLayout>(resolve("vkCreatePipelineLayout"));
            fns.vkDestroyPipelineLayout =
                reinterpret_cast<PFN_vkDestroyPipelineLayout>(resolve("vkDestroyPipelineLayout"));
            fns.vkCreateGraphicsPipelines =
                reinterpret_cast<PFN_vkCreateGraphicsPipelines>(resolve("vkCreateGraphicsPipelines"));
            fns.vkDestroyPipeline = reinterpret_cast<PFN_vkDestroyPipeline>(resolve("vkDestroyPipeline"));
            fns.vkCmdBindPipeline = reinterpret_cast<PFN_vkCmdBindPipeline>(resolve("vkCmdBindPipeline"));
            fns.vkCmdDraw = reinterpret_cast<PFN_vkCmdDraw>(resolve("vkCmdDraw"));
            fns.vkCreateFence = reinterpret_cast<PFN_vkCreateFence>(resolve("vkCreateFence"));
            fns.vkDestroyFence = reinterpret_cast<PFN_vkDestroyFence>(resolve("vkDestroyFence"));
            fns.vkQueueSubmit = reinterpret_cast<PFN_vkQueueSubmit>(resolve("vkQueueSubmit"));
            fns.vkWaitForFences = reinterpret_cast<PFN_vkWaitForFences>(resolve("vkWaitForFences"));
            fns.vkGetQueryPoolResults = reinterpret_cast<PFN_vkGetQueryPoolResults>(resolve("vkGetQueryPoolResults"));
            fns.vkDeviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(resolve("vkDeviceWaitIdle"));

            const PrimitivesGeneratedNoXfbMeasurement measurement = RunPrimitivesGeneratedNoXfbProbe(probeContext);
            // Before any return below: the guard above owns the device and must know.
            probeFenceWaitTimedOut = measurement.fenceWaitTimedOut;
            if (!measurement.ran) {
                fail(format(
                    "The probe could not run ({}). The renderer tests independently whether to use a substitute.",
                    measurement.failureReason));
                return;
            }

            const auto shapeFacts = [](const char* name, const PrimitivesGeneratedNoXfbShapeMeasurement& shape) {
                if (!shape.drawn) {
                    return format("The probe skipped {} because tessellationShader is unavailable.", name);
                }
                String facts = format("For {}, the stream query counted {} of {} expected primitives", name,
                                      shape.streamGenerated, shape.expectedPrimitives);
                if (shape.primitivesGeneratedExtMeasured) {
                    facts += format(", and the dedicated query counted {}", shape.primitivesGeneratedExt);
                }
                if (shape.statisticsMeasured) {
                    facts += format(", and the statistics query counted {}", shape.statisticsClippingInput);
                }
                if (!shape.primitivesGeneratedExtMeasured && !shape.statisticsMeasured) {
                    facts += ". Neither a dedicated query with discard support nor a pipeline statistics query was "
                             "available";
                }
                return facts + ".";
            };
            const String facts = shapeFacts("triangles", measurement.trianglesPlain) + " " +
                                 shapeFacts("triangles with rasterizer discard", measurement.trianglesDiscard) + " " +
                                 shapeFacts("patches with rasterizer discard", measurement.patchesDiscard);

            const auto statisticsExactOn = [](const PrimitivesGeneratedNoXfbShapeMeasurement& shape) {
                return shape.statisticsMeasured && shape.statisticsClippingInput == shape.expectedPrimitives;
            };
            // What the PLAIN-ONLY verdict actually measured, named from the numbers rather
            // than assumed: the shape the substitute misses may be the tessellated one
            // alone, and a missed shape may read a wrong NONZERO count rather than 0. A
            // row that always blamed rasterizer discard would put a false statement about
            // the driver into the campaign's evidence artifact, contradicted by the facts
            // string printed right after it.
            const auto describeMissedStatisticsShapes = [&]() {
                String missed;
                const auto note = [&](const char* name, const PrimitivesGeneratedNoXfbShapeMeasurement& shape) {
                    if (!shape.drawn || statisticsExactOn(shape)) {
                        return;
                    }
                    if (!missed.empty()) {
                        missed += " and ";
                    }
                    missed += name;
                    missed += shape.statisticsMeasured ? format(" (read {} of {} expected)",
                                                                shape.statisticsClippingInput, shape.expectedPrimitives)
                                                       : String(" (its statistics slot did not read back)");
                };
                note("the plain draw", measurement.trianglesPlain);
                note("triangles under rasterizer discard", measurement.trianglesDiscard);
                note("patches under rasterizer discard", measurement.patchesDiscard);
                return missed;
            };
            // The CTS's tessellator-measuring shape is a PATCHES draw under discard; say
            // whether THIS driver's substitute covers it instead of assuming it does not.
            const auto describeCtsShape = [&]() -> String {
                if (!measurement.patchesDiscard.drawn) {
                    return "The probe could not verify the CTS tessellation case because tessellationShader is "
                           "unavailable.";
                }
                return statisticsExactOn(measurement.patchesDiscard)
                           ? "The substitute counts the CTS tessellation case correctly."
                           : "The substitute fails the CTS tessellation probe.";
            };

            switch (EvaluatePrimitivesGeneratedNoXfbVerdict(measurement)) {
            case PrimitivesGeneratedNoXfbVerdict::StreamCounts:
                builder.Pass(RowName, "The stream query counts primitives without active transform feedback, as "
                                      "VK_EXT_transform_feedback specifies. " +
                                          facts);
                return;
            case PrimitivesGeneratedNoXfbVerdict::PrimitivesGeneratedExtSubstitute:
                builder.Warn(RowName,
                             "The stream query returns 0 without active transform feedback. The renderer uses "
                             "VK_QUERY_TYPE_PRIMITIVES_GENERATED_EXT to count these draws correctly, including "
                             "draws with rasterizer discard. Each draw counted by GL_PRIMITIVES_GENERATED uses one "
                             "extra query slot. " +
                                 facts);
                return;
            case PrimitivesGeneratedNoXfbVerdict::StatisticsSubstitute:
                builder.Warn(RowName, "The stream query returns 0 without active transform feedback. The renderer uses "
                                      "a clipping-invocations query to count these draws correctly, including draws "
                                      "with rasterizer discard. Each draw counted by GL_PRIMITIVES_GENERATED uses one "
                                      "extra query slot. " +
                                          facts);
                return;
            case PrimitivesGeneratedNoXfbVerdict::StatisticsSubstitutePlainOnly:
                fail("The clipping-invocations query counts the plain draw correctly but misses " +
                     describeMissedStatisticsShapes() +
                     ". The stream query also returned 0 for those draws. The renderer uses the substitute without "
                     "active transform feedback. " +
                     describeCtsShape());
                return;
            case PrimitivesGeneratedNoXfbVerdict::Unfixable: {
                // Two ways to land here, and the report must not conflate them: no
                // substitute answers even the plain draw, or one does but it is WRONG on a
                // shape the stream query answers EXACTLY - arming it would trade a correct
                // answer for a wrong one, so MobileGL refuses (see the verdict's
                // domination rule).
                String downgradeShapes;
                const auto noteDowngrade = [&](const char* name,
                                               const PrimitivesGeneratedNoXfbShapeMeasurement& shape) {
                    if (!shape.drawn || statisticsExactOn(shape) || shape.streamGenerated != shape.expectedPrimitives) {
                        return;
                    }
                    if (!downgradeShapes.empty()) {
                        downgradeShapes += " and ";
                    }
                    downgradeShapes += name;
                };
                noteDowngrade("the plain draw", measurement.trianglesPlain);
                noteDowngrade("triangles under rasterizer discard", measurement.trianglesDiscard);
                noteDowngrade("patches under rasterizer discard", measurement.patchesDiscard);
                if (statisticsExactOn(measurement.trianglesPlain) && !downgradeShapes.empty()) {
                    fail("The clipping-invocations query would replace correct stream counts for " + downgradeShapes +
                         " with incorrect counts. MobileGL keeps the stream query, which returns 0 for the plain "
                         "draw without active transform feedback. " +
                         facts);
                    return;
                }
                fail("The stream query returns 0 without active transform feedback. No statistics substitute passed. " +
                     facts);
                return;
            }
            case PrimitivesGeneratedNoXfbVerdict::Inconclusive:
                break;
            }
            fail("The probe could not determine whether the stream query works without active transform feedback. "
                 "MobileGL keeps the driver query. " +
                 facts);
        }

        // Native iterationRP compute witness. This deliberately uses a separate
        // throwaway Vulkan device rather than the real renderer's queues, and it
        // treats MOBILEGL_SUBGROUP_EMULATION as irrelevant: the row reports what the
        // driver does, not what MobileGL elects to advertise to applications.
        void ProbeVulkanIterationRPWitness(ReportBuilder& builder, PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                           VkInstance instance, VkPhysicalDevice physicalDevice,
                                           Uint32 computeQueueFamilyIndex, const VkPhysicalDeviceProperties& properties,
                                           Bool subgroupPropertiesAvailable,
                                           const VkPhysicalDeviceSubgroupProperties& subgroupProperties) {
            constexpr const char* RowName = "Subgroup first-reduction witness";
            // FailOptional, not Fail. The witness reports whether the NATIVE subgroup
            // first-reduction works; when it does not, the renderer takes its non-subgroup
            // iteration path and draws the same image. Both an Adreno 830 and lavapipe
            // fail this row's topology check today while running the DirectVulkan backend
            // perfectly well, so a fatal verdict here would have the screen announce that a
            // backend the user is looking at through that very backend cannot run.
            const auto fail = [&](String detail) { builder.FailOptional(RowName, Move(detail)); };

            if (!subgroupPropertiesAvailable) {
                fail("vkGetPhysicalDeviceProperties2 could not provide raw Vulkan subgroup properties");
                return;
            }

            IterationRPWitnessLimits limits{};
            limits.computeStageSupported = (subgroupProperties.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0;
            limits.basicSubgroupSupported =
                (subgroupProperties.supportedOperations & VK_SUBGROUP_FEATURE_BASIC_BIT) != 0;
            limits.arithmeticSubgroupSupported =
                (subgroupProperties.supportedOperations & VK_SUBGROUP_FEATURE_ARITHMETIC_BIT) != 0;
            limits.subgroupSize = subgroupProperties.subgroupSize;
            limits.maxComputeWorkGroupInvocations = properties.limits.maxComputeWorkGroupInvocations;
            limits.maxComputeWorkGroupSize = {properties.limits.maxComputeWorkGroupSize[0],
                                              properties.limits.maxComputeWorkGroupSize[1],
                                              properties.limits.maxComputeWorkGroupSize[2]};
            limits.maxComputeSharedMemorySize = properties.limits.maxComputeSharedMemorySize;
            limits.maxPerStageDescriptorStorageBuffers = properties.limits.maxPerStageDescriptorStorageBuffers;
            limits.maxDescriptorSetStorageBuffers = properties.limits.maxDescriptorSetStorageBuffers;
            limits.maxBoundDescriptorSets = properties.limits.maxBoundDescriptorSets;
            limits.maxStorageBufferRange = properties.limits.maxStorageBufferRange;

            const IterationRPWitnessEligibilityResult eligibility = EvaluateIterationRPWitnessEligibility(limits);
            if (eligibility.eligibility == IterationRPWitnessEligibility::SkipUnsupportedNativeFeatureSet) {
                // WARN, not FAIL: there is nothing to witness on a device with no native
                // subgroup contract, and the renderer takes its non-subgroup iteration path,
                // which produces the same image.
                builder.Warn(RowName, eligibility.detail + ". MobileGL uses its non-subgroup iteration path.");
                return;
            }
            if (eligibility.eligibility == IterationRPWitnessEligibility::FailInadequateLimits) {
                fail(eligibility.detail);
                return;
            }
            if (computeQueueFamilyIndex == std::numeric_limits<Uint32>::max()) {
                fail("no compute queue family is available for the native Vulkan witness");
                return;
            }

            const auto vkGetPhysicalDeviceMemoryPropertiesFn =
                reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
                    getInstanceProcAddr(instance, "vkGetPhysicalDeviceMemoryProperties"));
            const auto vkCreateDeviceFn =
                reinterpret_cast<PFN_vkCreateDevice>(getInstanceProcAddr(instance, "vkCreateDevice"));
            const auto vkDestroyDeviceFn =
                reinterpret_cast<PFN_vkDestroyDevice>(getInstanceProcAddr(instance, "vkDestroyDevice"));
            const auto vkGetDeviceQueueFn =
                reinterpret_cast<PFN_vkGetDeviceQueue>(getInstanceProcAddr(instance, "vkGetDeviceQueue"));
            const auto vkCreateBufferFn =
                reinterpret_cast<PFN_vkCreateBuffer>(getInstanceProcAddr(instance, "vkCreateBuffer"));
            const auto vkDestroyBufferFn =
                reinterpret_cast<PFN_vkDestroyBuffer>(getInstanceProcAddr(instance, "vkDestroyBuffer"));
            const auto vkGetBufferMemoryRequirementsFn = reinterpret_cast<PFN_vkGetBufferMemoryRequirements>(
                getInstanceProcAddr(instance, "vkGetBufferMemoryRequirements"));
            const auto vkAllocateMemoryFn =
                reinterpret_cast<PFN_vkAllocateMemory>(getInstanceProcAddr(instance, "vkAllocateMemory"));
            const auto vkFreeMemoryFn =
                reinterpret_cast<PFN_vkFreeMemory>(getInstanceProcAddr(instance, "vkFreeMemory"));
            const auto vkBindBufferMemoryFn =
                reinterpret_cast<PFN_vkBindBufferMemory>(getInstanceProcAddr(instance, "vkBindBufferMemory"));
            const auto vkMapMemoryFn = reinterpret_cast<PFN_vkMapMemory>(getInstanceProcAddr(instance, "vkMapMemory"));
            const auto vkUnmapMemoryFn =
                reinterpret_cast<PFN_vkUnmapMemory>(getInstanceProcAddr(instance, "vkUnmapMemory"));
            const auto vkCreateDescriptorSetLayoutFn = reinterpret_cast<PFN_vkCreateDescriptorSetLayout>(
                getInstanceProcAddr(instance, "vkCreateDescriptorSetLayout"));
            const auto vkDestroyDescriptorSetLayoutFn = reinterpret_cast<PFN_vkDestroyDescriptorSetLayout>(
                getInstanceProcAddr(instance, "vkDestroyDescriptorSetLayout"));
            const auto vkCreateDescriptorPoolFn =
                reinterpret_cast<PFN_vkCreateDescriptorPool>(getInstanceProcAddr(instance, "vkCreateDescriptorPool"));
            const auto vkDestroyDescriptorPoolFn =
                reinterpret_cast<PFN_vkDestroyDescriptorPool>(getInstanceProcAddr(instance, "vkDestroyDescriptorPool"));
            const auto vkAllocateDescriptorSetsFn = reinterpret_cast<PFN_vkAllocateDescriptorSets>(
                getInstanceProcAddr(instance, "vkAllocateDescriptorSets"));
            const auto vkUpdateDescriptorSetsFn =
                reinterpret_cast<PFN_vkUpdateDescriptorSets>(getInstanceProcAddr(instance, "vkUpdateDescriptorSets"));
            const auto vkCreateShaderModuleFn =
                reinterpret_cast<PFN_vkCreateShaderModule>(getInstanceProcAddr(instance, "vkCreateShaderModule"));
            const auto vkDestroyShaderModuleFn =
                reinterpret_cast<PFN_vkDestroyShaderModule>(getInstanceProcAddr(instance, "vkDestroyShaderModule"));
            const auto vkCreatePipelineLayoutFn =
                reinterpret_cast<PFN_vkCreatePipelineLayout>(getInstanceProcAddr(instance, "vkCreatePipelineLayout"));
            const auto vkDestroyPipelineLayoutFn =
                reinterpret_cast<PFN_vkDestroyPipelineLayout>(getInstanceProcAddr(instance, "vkDestroyPipelineLayout"));
            const auto vkCreateComputePipelinesFn = reinterpret_cast<PFN_vkCreateComputePipelines>(
                getInstanceProcAddr(instance, "vkCreateComputePipelines"));
            const auto vkDestroyPipelineFn =
                reinterpret_cast<PFN_vkDestroyPipeline>(getInstanceProcAddr(instance, "vkDestroyPipeline"));
            const auto vkCreateCommandPoolFn =
                reinterpret_cast<PFN_vkCreateCommandPool>(getInstanceProcAddr(instance, "vkCreateCommandPool"));
            const auto vkDestroyCommandPoolFn =
                reinterpret_cast<PFN_vkDestroyCommandPool>(getInstanceProcAddr(instance, "vkDestroyCommandPool"));
            const auto vkAllocateCommandBuffersFn = reinterpret_cast<PFN_vkAllocateCommandBuffers>(
                getInstanceProcAddr(instance, "vkAllocateCommandBuffers"));
            const auto vkBeginCommandBufferFn =
                reinterpret_cast<PFN_vkBeginCommandBuffer>(getInstanceProcAddr(instance, "vkBeginCommandBuffer"));
            const auto vkEndCommandBufferFn =
                reinterpret_cast<PFN_vkEndCommandBuffer>(getInstanceProcAddr(instance, "vkEndCommandBuffer"));
            const auto vkCmdBindPipelineFn =
                reinterpret_cast<PFN_vkCmdBindPipeline>(getInstanceProcAddr(instance, "vkCmdBindPipeline"));
            const auto vkCmdBindDescriptorSetsFn =
                reinterpret_cast<PFN_vkCmdBindDescriptorSets>(getInstanceProcAddr(instance, "vkCmdBindDescriptorSets"));
            const auto vkCmdDispatchFn =
                reinterpret_cast<PFN_vkCmdDispatch>(getInstanceProcAddr(instance, "vkCmdDispatch"));
            const auto vkCmdPipelineBarrierFn =
                reinterpret_cast<PFN_vkCmdPipelineBarrier>(getInstanceProcAddr(instance, "vkCmdPipelineBarrier"));
            const auto vkCreateFenceFn =
                reinterpret_cast<PFN_vkCreateFence>(getInstanceProcAddr(instance, "vkCreateFence"));
            const auto vkDestroyFenceFn =
                reinterpret_cast<PFN_vkDestroyFence>(getInstanceProcAddr(instance, "vkDestroyFence"));
            const auto vkQueueSubmitFn =
                reinterpret_cast<PFN_vkQueueSubmit>(getInstanceProcAddr(instance, "vkQueueSubmit"));
            const auto vkWaitForFencesFn =
                reinterpret_cast<PFN_vkWaitForFences>(getInstanceProcAddr(instance, "vkWaitForFences"));
            const auto vkDeviceWaitIdleFn =
                reinterpret_cast<PFN_vkDeviceWaitIdle>(getInstanceProcAddr(instance, "vkDeviceWaitIdle"));

            if (vkGetPhysicalDeviceMemoryPropertiesFn == nullptr || vkCreateDeviceFn == nullptr ||
                vkDestroyDeviceFn == nullptr || vkGetDeviceQueueFn == nullptr || vkCreateBufferFn == nullptr ||
                vkDestroyBufferFn == nullptr || vkGetBufferMemoryRequirementsFn == nullptr ||
                vkAllocateMemoryFn == nullptr || vkFreeMemoryFn == nullptr || vkBindBufferMemoryFn == nullptr ||
                vkMapMemoryFn == nullptr || vkUnmapMemoryFn == nullptr || vkCreateDescriptorSetLayoutFn == nullptr ||
                vkDestroyDescriptorSetLayoutFn == nullptr || vkCreateDescriptorPoolFn == nullptr ||
                vkDestroyDescriptorPoolFn == nullptr || vkAllocateDescriptorSetsFn == nullptr ||
                vkUpdateDescriptorSetsFn == nullptr || vkCreateShaderModuleFn == nullptr ||
                vkDestroyShaderModuleFn == nullptr || vkCreatePipelineLayoutFn == nullptr ||
                vkDestroyPipelineLayoutFn == nullptr || vkCreateComputePipelinesFn == nullptr ||
                vkDestroyPipelineFn == nullptr || vkCreateCommandPoolFn == nullptr ||
                vkDestroyCommandPoolFn == nullptr || vkAllocateCommandBuffersFn == nullptr ||
                vkBeginCommandBufferFn == nullptr || vkEndCommandBufferFn == nullptr ||
                vkCmdBindPipelineFn == nullptr || vkCmdBindDescriptorSetsFn == nullptr || vkCmdDispatchFn == nullptr ||
                vkCmdPipelineBarrierFn == nullptr || vkCreateFenceFn == nullptr || vkDestroyFenceFn == nullptr ||
                vkQueueSubmitFn == nullptr || vkWaitForFencesFn == nullptr || vkDeviceWaitIdleFn == nullptr) {
                fail("vkGetInstanceProcAddr could not resolve the Vulkan entry points required for the witness");
                return;
            }

            const Float queuePriority = 1.0f;
            VkDeviceQueueCreateInfo queueInfo{};
            queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueInfo.queueFamilyIndex = computeQueueFamilyIndex;
            queueInfo.queueCount = 1;
            queueInfo.pQueuePriorities = &queuePriority;

            VkDeviceCreateInfo deviceInfo{};
            deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            deviceInfo.queueCreateInfoCount = 1;
            deviceInfo.pQueueCreateInfos = &queueInfo;

            VkDevice device = VK_NULL_HANDLE;
            VkResult result = vkCreateDeviceFn(physicalDevice, &deviceInfo, nullptr, &device);
            if (result != VK_SUCCESS || device == VK_NULL_HANDLE) {
                fail(format("vkCreateDevice failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkBuffer outputBuffer = VK_NULL_HANDLE;
            VkDeviceMemory outputMemory = VK_NULL_HANDLE;
            VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
            VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
            VkShaderModule shaderModule = VK_NULL_HANDLE;
            VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
            VkPipeline pipeline = VK_NULL_HANDLE;
            VkCommandPool commandPool = VK_NULL_HANDLE;
            VkFence fence = VK_NULL_HANDLE;
            void* mappedOutput = nullptr;
            Bool fenceWaitTimedOut = false;
            const ScopeGuard destroyDeviceObjects([&]() {
                if (fenceWaitTimedOut) {
                    // Match ProbeVulkanTimerQuery: the command may still execute
                    // after a timeout, so intentionally retain every device-owned
                    // resource rather than risking a forever wait or UAF in the ICD.
                    return;
                }
                vkDeviceWaitIdleFn(device);
                if (fence != VK_NULL_HANDLE) vkDestroyFenceFn(device, fence, nullptr);
                if (commandPool != VK_NULL_HANDLE) vkDestroyCommandPoolFn(device, commandPool, nullptr);
                if (pipeline != VK_NULL_HANDLE) vkDestroyPipelineFn(device, pipeline, nullptr);
                if (pipelineLayout != VK_NULL_HANDLE) vkDestroyPipelineLayoutFn(device, pipelineLayout, nullptr);
                if (shaderModule != VK_NULL_HANDLE) vkDestroyShaderModuleFn(device, shaderModule, nullptr);
                if (descriptorPool != VK_NULL_HANDLE) vkDestroyDescriptorPoolFn(device, descriptorPool, nullptr);
                if (descriptorSetLayout != VK_NULL_HANDLE) {
                    vkDestroyDescriptorSetLayoutFn(device, descriptorSetLayout, nullptr);
                }
                if (mappedOutput != nullptr) vkUnmapMemoryFn(device, outputMemory);
                if (outputBuffer != VK_NULL_HANDLE) vkDestroyBufferFn(device, outputBuffer, nullptr);
                if (outputMemory != VK_NULL_HANDLE) vkFreeMemoryFn(device, outputMemory, nullptr);
                vkDestroyDeviceFn(device, nullptr);
            });

            VkQueue queue = VK_NULL_HANDLE;
            vkGetDeviceQueueFn(device, computeQueueFamilyIndex, 0, &queue);
            if (queue == VK_NULL_HANDLE) {
                fail("vkGetDeviceQueue returned a null compute queue");
                return;
            }

            VkBufferCreateInfo bufferInfo{};
            bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            bufferInfo.size = sizeof(IterationRPWitnessOutput);
            bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            result = vkCreateBufferFn(device, &bufferInfo, nullptr, &outputBuffer);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateBuffer(output SSBO) failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkMemoryRequirements memoryRequirements{};
            vkGetBufferMemoryRequirementsFn(device, outputBuffer, &memoryRequirements);
            VkPhysicalDeviceMemoryProperties memoryProperties{};
            vkGetPhysicalDeviceMemoryPropertiesFn(physicalDevice, &memoryProperties);
            Uint32 memoryTypeIndex = std::numeric_limits<Uint32>::max();
            for (Uint32 index = 0; index < memoryProperties.memoryTypeCount; ++index) {
                const Bool compatible = (memoryRequirements.memoryTypeBits & (1u << index)) != 0u;
                const VkMemoryPropertyFlags required =
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
                if (compatible && (memoryProperties.memoryTypes[index].propertyFlags & required) == required) {
                    memoryTypeIndex = index;
                    break;
                }
            }
            if (memoryTypeIndex == std::numeric_limits<Uint32>::max()) {
                fail("no host-visible/coherent memory type is compatible with the output SSBO");
                return;
            }

            VkMemoryAllocateInfo memoryInfo{};
            memoryInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            memoryInfo.allocationSize = memoryRequirements.size;
            memoryInfo.memoryTypeIndex = memoryTypeIndex;
            result = vkAllocateMemoryFn(device, &memoryInfo, nullptr, &outputMemory);
            if (result != VK_SUCCESS) {
                fail(format("vkAllocateMemory(output SSBO) failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            result = vkBindBufferMemoryFn(device, outputBuffer, outputMemory, 0);
            if (result != VK_SUCCESS) {
                fail(format("vkBindBufferMemory(output SSBO) failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            result = vkMapMemoryFn(device, outputMemory, 0, sizeof(IterationRPWitnessOutput), 0, &mappedOutput);
            if (result != VK_SUCCESS || mappedOutput == nullptr) {
                fail(format("vkMapMemory(output SSBO) failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            std::memset(mappedOutput, 0xa5, sizeof(IterationRPWitnessOutput));

            VkDescriptorSetLayoutBinding outputBinding{};
            outputBinding.binding = 0;
            outputBinding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            outputBinding.descriptorCount = 1;
            outputBinding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
            VkDescriptorSetLayoutCreateInfo descriptorSetLayoutInfo{};
            descriptorSetLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            descriptorSetLayoutInfo.bindingCount = 1;
            descriptorSetLayoutInfo.pBindings = &outputBinding;
            result = vkCreateDescriptorSetLayoutFn(device, &descriptorSetLayoutInfo, nullptr, &descriptorSetLayout);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateDescriptorSetLayout failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkDescriptorPoolSize poolSize{};
            poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            poolSize.descriptorCount = 1;
            VkDescriptorPoolCreateInfo descriptorPoolInfo{};
            descriptorPoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            descriptorPoolInfo.maxSets = 1;
            descriptorPoolInfo.poolSizeCount = 1;
            descriptorPoolInfo.pPoolSizes = &poolSize;
            result = vkCreateDescriptorPoolFn(device, &descriptorPoolInfo, nullptr, &descriptorPool);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateDescriptorPool failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
            VkDescriptorSetAllocateInfo descriptorSetInfo{};
            descriptorSetInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            descriptorSetInfo.descriptorPool = descriptorPool;
            descriptorSetInfo.descriptorSetCount = 1;
            descriptorSetInfo.pSetLayouts = &descriptorSetLayout;
            result = vkAllocateDescriptorSetsFn(device, &descriptorSetInfo, &descriptorSet);
            if (result != VK_SUCCESS) {
                fail(format("vkAllocateDescriptorSets failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            VkDescriptorBufferInfo outputDescriptor{};
            outputDescriptor.buffer = outputBuffer;
            outputDescriptor.offset = 0;
            outputDescriptor.range = sizeof(IterationRPWitnessOutput);
            VkWriteDescriptorSet descriptorWrite{};
            descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            descriptorWrite.dstSet = descriptorSet;
            descriptorWrite.dstBinding = 0;
            descriptorWrite.descriptorCount = 1;
            descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            descriptorWrite.pBufferInfo = &outputDescriptor;
            vkUpdateDescriptorSetsFn(device, 1, &descriptorWrite, 0, nullptr);

            VkShaderModuleCreateInfo shaderModuleInfo{};
            shaderModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            shaderModuleInfo.codeSize = sizeof(kDriverPostIterationRPWitnessSpv);
            shaderModuleInfo.pCode = kDriverPostIterationRPWitnessSpv;
            result = vkCreateShaderModuleFn(device, &shaderModuleInfo, nullptr, &shaderModule);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateShaderModule failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
            pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            pipelineLayoutInfo.setLayoutCount = 1;
            pipelineLayoutInfo.pSetLayouts = &descriptorSetLayout;
            result = vkCreatePipelineLayoutFn(device, &pipelineLayoutInfo, nullptr, &pipelineLayout);
            if (result != VK_SUCCESS) {
                fail(format("vkCreatePipelineLayout failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkPipelineShaderStageCreateInfo shaderStage{};
            shaderStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shaderStage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            shaderStage.module = shaderModule;
            shaderStage.pName = "main";
            VkComputePipelineCreateInfo pipelineInfo{};
            pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
            pipelineInfo.stage = shaderStage;
            pipelineInfo.layout = pipelineLayout;
            result = vkCreateComputePipelinesFn(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateComputePipelines failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkCommandPoolCreateInfo commandPoolInfo{};
            commandPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            commandPoolInfo.queueFamilyIndex = computeQueueFamilyIndex;
            result = vkCreateCommandPoolFn(device, &commandPoolInfo, nullptr, &commandPool);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateCommandPool failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            VkCommandBufferAllocateInfo commandBufferInfo{};
            commandBufferInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            commandBufferInfo.commandPool = commandPool;
            commandBufferInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            commandBufferInfo.commandBufferCount = 1;
            VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
            result = vkAllocateCommandBuffersFn(device, &commandBufferInfo, &commandBuffer);
            if (result != VK_SUCCESS) {
                fail(format("vkAllocateCommandBuffers failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkCommandBufferBeginInfo commandBufferBeginInfo{};
            commandBufferBeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            commandBufferBeginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            result = vkBeginCommandBufferFn(commandBuffer, &commandBufferBeginInfo);
            if (result != VK_SUCCESS) {
                fail(format("vkBeginCommandBuffer failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            vkCmdBindPipelineFn(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
            vkCmdBindDescriptorSetsFn(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout, 0, 1,
                                      &descriptorSet, 0, nullptr);
            vkCmdDispatchFn(commandBuffer, 1, 1, 1);
            VkBufferMemoryBarrier hostReadBarrier{};
            hostReadBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
            hostReadBarrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            hostReadBarrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            hostReadBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            hostReadBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            hostReadBarrier.buffer = outputBuffer;
            hostReadBarrier.offset = 0;
            hostReadBarrier.size = sizeof(IterationRPWitnessOutput);
            vkCmdPipelineBarrierFn(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                                   0, nullptr, 1, &hostReadBarrier, 0, nullptr);
            result = vkEndCommandBufferFn(commandBuffer);
            if (result != VK_SUCCESS) {
                fail(format("vkEndCommandBuffer failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            VkFenceCreateInfo fenceInfo{};
            fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            result = vkCreateFenceFn(device, &fenceInfo, nullptr, &fence);
            if (result != VK_SUCCESS) {
                fail(format("vkCreateFence failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }
            VkSubmitInfo submitInfo{};
            submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submitInfo.commandBufferCount = 1;
            submitInfo.pCommandBuffers = &commandBuffer;
            result = vkQueueSubmitFn(queue, 1, &submitInfo, fence);
            if (result != VK_SUCCESS) {
                fail(format("vkQueueSubmit failed (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            constexpr Uint64 FenceTimeoutNs = 5'000'000'000ull;
            result = vkWaitForFencesFn(device, 1, &fence, VK_TRUE, FenceTimeoutNs);
            if (result != VK_SUCCESS) {
                fenceWaitTimedOut = true;
                fail(format("vkWaitForFences did not signal within 5 s (VkResult = {})", static_cast<Int>(result)));
                return;
            }

            IterationRPWitnessOutput output{};
            std::memcpy(&output, mappedOutput, sizeof(output));
            const IterationRPWitnessValidationResult validation = ValidateIterationRPWitness(output);
            if (!validation.ok) {
                fail(validation.detail);
                return;
            }
            builder.Pass(RowName, validation.detail);
        }

        // Everything the "MobileGL reported ..." rows need from the Vulkan device probe.
        struct VulkanProbeSummary {
            Bool devicePropsValid = false;
            String deviceName;
            String apiVersionString;
            String driverVersionString; // raw hex, vendor-encoded (see RunVulkanDriverPost)
            Bool shaderSubgroupUsable = false;
            Bool timerQueriesSupported = false;
            Bool samplerAnisotropySupported = false;
            Bool drawIndirectFirstInstanceSupported = false;
            Bool shaderDrawParametersSupported = false;
            Bool imageCubeArraySupported = false;
        };
    } // namespace

    // The Vulkan device probe proper. Split out of RunVulkanDriverPost so that the
    // "MobileGL reported ..." rows are appended on every path (including early
    // probe failures) before the report is finalized.
    //
    // The loader bring-up chain (dlopen, instance API version, vkCreateInstance) is one
    // "Vulkan instance" row, and the two required surface instance extensions are one
    // "Surface extensions" row. Details carry every sub-fact of the old per-stage rows:
    // PASS enumerates each stage's result (and each extension's presence), FAIL lists
    // the stages that completed and then names the exact stage that broke (or states
    // per extension whether it is present or missing) with the stage detail strings.
    static void ProbeVulkanDriver(ReportBuilder& builder, VulkanProbeSummary& summary) {
        String instanceChain;
        const auto instanceStageDone = [&](const String& description) {
            if (!instanceChain.empty()) {
                instanceChain += "; ";
            }
            instanceChain += description;
        };
        const auto failInstanceStage = [&](const String& stage, const String& detail) {
            builder.Fail("Vulkan instance",
                         (instanceChain.empty() ? "" : instanceChain + "; but ") + stage + ": " + detail);
        };

        void* loaderLibrary = OpenVulkanLoaderLibrary();
        if (loaderLibrary == nullptr) {
            failInstanceStage("Vulkan loader", "libvulkan.so could not be loaded; no Vulkan loader on this device");
            return;
        }
        const auto getInstanceProcAddr =
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(VulkanLoaderSymbol(loaderLibrary, "vkGetInstanceProcAddr"));
        if (getInstanceProcAddr == nullptr) {
            failInstanceStage("Vulkan loader", "vkGetInstanceProcAddr is missing from the Vulkan loader library");
            return;
        }
        instanceStageDone("Vulkan loader library loaded and vkGetInstanceProcAddr resolved");

        const auto vkCreateInstanceFn =
            reinterpret_cast<PFN_vkCreateInstance>(getInstanceProcAddr(nullptr, "vkCreateInstance"));
        const auto vkEnumerateInstanceVersionFn = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            getInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
        const auto vkEnumerateInstanceExtensionPropertiesFn =
            reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
                getInstanceProcAddr(nullptr, "vkEnumerateInstanceExtensionProperties"));

        Uint32 instanceApiVersion = VK_API_VERSION_1_0;
        if (vkEnumerateInstanceVersionFn != nullptr) {
            vkEnumerateInstanceVersionFn(&instanceApiVersion);
        }
        if (vkCreateInstanceFn == nullptr || vkEnumerateInstanceVersionFn == nullptr ||
            instanceApiVersion < VK_API_VERSION_1_1) {
            failInstanceStage("Instance API version",
                              format("instance API {} (< 1.1); the DirectVulkan backend requires a Vulkan 1.1 "
                                     "instance",
                                     VkApiVersionToString(instanceApiVersion)));
            return;
        }
        instanceStageDone(format("instance API {}", VkApiVersionToString(instanceApiVersion)));

        Vector<VkExtensionProperties> instanceExtensions;
        if (vkEnumerateInstanceExtensionPropertiesFn != nullptr) {
            Uint32 extensionCount = 0;
            if (vkEnumerateInstanceExtensionPropertiesFn(nullptr, &extensionCount, nullptr) == VK_SUCCESS &&
                extensionCount > 0) {
                instanceExtensions.resize(extensionCount);
                if (vkEnumerateInstanceExtensionPropertiesFn(nullptr, &extensionCount, instanceExtensions.data()) ==
                    VK_SUCCESS) {
                    instanceExtensions.resize(extensionCount);
                } else {
                    instanceExtensions.clear();
                }
            }
        }
        // One row for the required surface instance extensions; the detail states each
        // extension's presence individually, and a missing one carries the "required
        // instance extension" fact plus its consequence from the old per-extension rows.
        {
            String surfaceDetail;
            Bool anySurfaceExtensionMissing = false;
            const auto recordExtension = [&](const char* name, const char* consequence) {
                if (!surfaceDetail.empty()) {
                    surfaceDetail += "; ";
                }
                if (HasVkExtension(instanceExtensions, name)) {
                    surfaceDetail += format("{} instance extension present", name);
                } else {
                    anySurfaceExtensionMissing = true;
                    surfaceDetail += format("{} missing (required instance extension; {})", name, consequence);
                }
            };
            recordExtension(VK_KHR_SURFACE_EXTENSION_NAME, "on-screen rendering is impossible");
#if defined(VK_USE_PLATFORM_ANDROID_KHR)
            recordExtension(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME, "ANativeWindow surfaces cannot be created");
#endif
            if (anySurfaceExtensionMissing) {
                builder.Fail("Surface extensions", surfaceDetail);
            } else {
                builder.Pass("Surface extensions", surfaceDetail);
            }
        }

        // Windowless (EGL pbuffer) contexts want a headless surface. Almost no mobile
        // ICD provides one - Mali r32p1 does not - so its absence is not fatal: the
        // renderer hands the WSI an AImageReader window instead. Reported because the
        // fallback costs a buffer queue the headless path does not need, and because
        // this used to abort the process instead.
        if (HasVkExtension(instanceExtensions, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME)) {
            builder.Pass("Headless surface",
                         format("Windowless contexts use {}.", VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME));
        } else {
            builder.Warn("Headless surface",
                         format("Without {}, pbuffer contexts use an AImageReader ANativeWindow. This requires "
                                "libmediandk.so and an extra buffer queue.",
                                VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME));
        }

        // The probe never creates a surface, so the instance is created without extensions.
        VkApplicationInfo appInfo{};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        appInfo.pApplicationName = "MobileGL Driver POST";
        appInfo.pEngineName = "MobileGL";
        appInfo.apiVersion = VK_API_VERSION_1_1;

        VkInstanceCreateInfo instanceInfo{};
        instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        instanceInfo.pApplicationInfo = &appInfo;

        VkInstance instance = VK_NULL_HANDLE;
        const VkResult createResult = vkCreateInstanceFn(&instanceInfo, nullptr, &instance);
        if (createResult != VK_SUCCESS || instance == VK_NULL_HANDLE) {
            failInstanceStage("Vulkan instance creation",
                              format("vkCreateInstance failed (VkResult = {})", static_cast<Int>(createResult)));
            return;
        }
        instanceStageDone("Vulkan 1.1 instance created");
        builder.Pass("Vulkan instance", instanceChain);

        const auto vkDestroyInstanceFn =
            reinterpret_cast<PFN_vkDestroyInstance>(getInstanceProcAddr(instance, "vkDestroyInstance"));
        const auto vkEnumeratePhysicalDevicesFn = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
            getInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
        const auto vkGetPhysicalDevicePropertiesFn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties"));
        const auto vkGetPhysicalDeviceQueueFamilyPropertiesFn =
            reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
                getInstanceProcAddr(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
        const auto vkGetPhysicalDeviceFeaturesFn = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures"));
        const auto vkEnumerateDeviceExtensionPropertiesFn = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
            getInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
        const auto vkGetPhysicalDeviceFeatures2Fn = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2"));
        const auto vkGetPhysicalDeviceProperties2Fn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2"));
        const auto vkGetPhysicalDeviceFormatPropertiesFn = reinterpret_cast<PFN_vkGetPhysicalDeviceFormatProperties>(
            getInstanceProcAddr(instance, "vkGetPhysicalDeviceFormatProperties"));

        // The instance is destroyed from a scope guard so it is released on every early-return
        // path and even if a String/format allocation throws while report rows are being built.
        const ScopeGuard destroyInstance([&]() {
            if (vkDestroyInstanceFn != nullptr) {
                vkDestroyInstanceFn(instance, nullptr);
            }
        });

        if (vkEnumeratePhysicalDevicesFn == nullptr || vkGetPhysicalDevicePropertiesFn == nullptr ||
            vkGetPhysicalDeviceQueueFamilyPropertiesFn == nullptr || vkGetPhysicalDeviceFeaturesFn == nullptr ||
            vkEnumerateDeviceExtensionPropertiesFn == nullptr) {
            builder.Fail("Vulkan core entry points",
                         "vkGetInstanceProcAddr could not resolve required Vulkan 1.0 functions");
            return;
        }

        // Device discovery (physical device enumeration, graphics queue selection, device
        // API version) is one "Graphics device" row; FAIL names the failing stage.
        Uint32 deviceCount = 0;
        const VkResult countResult = vkEnumeratePhysicalDevicesFn(instance, &deviceCount, nullptr);
        if (countResult != VK_SUCCESS) {
            builder.Fail("Graphics device",
                         format("vkEnumeratePhysicalDevices failed (VkResult = {})", static_cast<Int>(countResult)));
            return;
        }
        if (deviceCount == 0) {
            builder.Fail("Graphics device", "no Vulkan physical devices found");
            return;
        }
        builder.report.available = true;
        Vector<VkPhysicalDevice> devices(deviceCount);
        const VkResult enumerateResult = vkEnumeratePhysicalDevicesFn(instance, &deviceCount, devices.data());
        if (enumerateResult != VK_SUCCESS) {
            builder.Fail("Graphics device", format("vkEnumeratePhysicalDevices failed (VkResult = {})",
                                                   static_cast<Int>(enumerateResult)));
            return;
        }
        devices.resize(deviceCount);

        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        Uint32 graphicsQueueFamilyIndex = 0;
        Uint32 graphicsQueueTimestampValidBits = 0;
        Uint32 computeQueueFamilyIndex = std::numeric_limits<Uint32>::max();
        for (VkPhysicalDevice candidate : devices) {
            Uint32 queueFamilyCount = 0;
            vkGetPhysicalDeviceQueueFamilyPropertiesFn(candidate, &queueFamilyCount, nullptr);
            Vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
            vkGetPhysicalDeviceQueueFamilyPropertiesFn(candidate, &queueFamilyCount, queueFamilies.data());
            for (Uint32 familyIndex = 0; familyIndex < queueFamilyCount; ++familyIndex) {
                const VkQueueFamilyProperties& family = queueFamilies[familyIndex];
                if (family.queueCount > 0 && (family.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                    physicalDevice = candidate;
                    graphicsQueueFamilyIndex = familyIndex;
                    graphicsQueueTimestampValidBits = family.timestampValidBits;
                    break;
                }
            }
            if (physicalDevice != VK_NULL_HANDLE) {
                for (Uint32 familyIndex = 0; familyIndex < queueFamilyCount; ++familyIndex) {
                    const VkQueueFamilyProperties& family = queueFamilies[familyIndex];
                    if (family.queueCount > 0 && (family.queueFlags & VK_QUEUE_COMPUTE_BIT) != 0) {
                        computeQueueFamilyIndex = familyIndex;
                        break;
                    }
                }
                break;
            }
        }
        if (physicalDevice == VK_NULL_HANDLE) {
            builder.Fail("Graphics device",
                         format("none of the {} physical device(s) exposes a graphics queue family", deviceCount));
            return;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDevicePropertiesFn(physicalDevice, &properties);

        // driverVersion is vendor-encoded (each vendor packs its own bit layout), so it is
        // reported as raw hex instead of being decoded with the VK_VERSION_* macros.
        const String driverVersionString = format("0x{:08x}", properties.driverVersion);
        builder.report.rendererInfo = format("{} (Vulkan {}, driver {})", String(properties.deviceName),
                                             VkApiVersionToString(properties.apiVersion), driverVersionString);
        summary.devicePropsValid = true;
        summary.deviceName = String(properties.deviceName);
        summary.apiVersionString = VkApiVersionToString(properties.apiVersion);
        summary.driverVersionString = driverVersionString;

        // The chosen-device facts (name, enumeration count, graphics queue) ride along
        // on both outcomes so the device API verdict never hides them.
        const String deviceFacts = format("{} ({} device(s) enumerated, picked the first with a graphics queue); "
                                          "graphics queue family present",
                                          String(properties.deviceName), deviceCount);
        if (properties.apiVersion >= VK_API_VERSION_1_1) {
            builder.Pass("Graphics device",
                         deviceFacts + format("; device API Vulkan {}", VkApiVersionToString(properties.apiVersion)));
        } else {
            builder.Fail("Graphics device",
                         deviceFacts + format("; but Device API version: Vulkan {} (< 1.1); the DirectVulkan "
                                              "backend requires a Vulkan 1.1 device",
                                              VkApiVersionToString(properties.apiVersion)));
        }

        EvaluateVertexAttribLimit(builder, static_cast<Int>(properties.limits.maxVertexInputAttributes),
                                  "Vertex attributes", "maxVertexInputAttributes");

        Vector<VkExtensionProperties> deviceExtensions;
        Uint32 deviceExtensionCount = 0;
        if (vkEnumerateDeviceExtensionPropertiesFn(physicalDevice, nullptr, &deviceExtensionCount, nullptr) ==
                VK_SUCCESS &&
            deviceExtensionCount > 0) {
            deviceExtensions.resize(deviceExtensionCount);
            if (vkEnumerateDeviceExtensionPropertiesFn(physicalDevice, nullptr, &deviceExtensionCount,
                                                       deviceExtensions.data()) == VK_SUCCESS) {
                deviceExtensions.resize(deviceExtensionCount);
            } else {
                deviceExtensions.clear();
            }
        }
        if (HasVkExtension(deviceExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            builder.Pass("VK_KHR_swapchain", "device extension present");
        } else {
            builder.Fail("VK_KHR_swapchain", "required device extension missing; presentation is impossible");
        }

        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeaturesFn(physicalDevice, &features);
        summary.samplerAnisotropySupported = features.samplerAnisotropy == VK_TRUE;
        summary.imageCubeArraySupported = features.imageCubeArray == VK_TRUE;
        summary.drawIndirectFirstInstanceSupported = features.drawIndirectFirstInstance == VK_TRUE;
        if (features.multiDrawIndirect == VK_TRUE) {
            builder.Pass("multiDrawIndirect", "indirect multi-draw batches run as single native commands");
        } else {
            builder.Warn("multiDrawIndirect",
                         "unsupported; MobileGL unrolls a multi-draw batch into one draw per command "
                         "(tier \"indirect\" of the multi-draw dispatch is unavailable), which renders "
                         "the same thing for more commands");
        }
        if (features.drawIndirectFirstInstance == VK_TRUE) {
            builder.Pass("drawIndirectFirstInstance", "indirect commands may carry a non-zero firstInstance");
        } else {
            builder.FailOptional("drawIndirectFirstInstance",
                                 "unsupported; an indirect command carrying a non-zero baseInstance "
                                 "cannot run, and the offset cannot be folded into the command from the "
                                 "CPU because the command is on the GPU");
        }
        // Multi-draw dispatch tiers (ext -> indirect -> unroll). WARN on the missing
        // pieces: every tier has a fallback that renders the same thing, only batched
        // into more commands. The renderer resolves the same chain at device creation,
        // clamped by MOBILEGL_MAGMA_MULTIDRAW_MODE.
        {
            Bool multiDrawExtUsable = false;
            if (HasVkExtension(deviceExtensions, VK_EXT_MULTI_DRAW_EXTENSION_NAME) &&
                vkGetPhysicalDeviceFeatures2Fn != nullptr) {
                VkPhysicalDeviceMultiDrawFeaturesEXT multiDrawFeatures{};
                multiDrawFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT;
                VkPhysicalDeviceFeatures2 features2{};
                features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
                features2.pNext = &multiDrawFeatures;
                vkGetPhysicalDeviceFeatures2Fn(physicalDevice, &features2);
                multiDrawExtUsable = multiDrawFeatures.multiDraw == VK_TRUE;
            }
            if (multiDrawExtUsable) {
                builder.Pass(
                    "VK_EXT_multi_draw",
                    "The backend submits each batch in one vkCmdDrawMultiEXT or vkCmdDrawMultiIndexedEXT call.");
            } else {
                builder.Warn("VK_EXT_multi_draw", "MobileGL falls back to indirect or individual draws.");
            }
            const char* resolvedTier = multiDrawExtUsable                      ? "ext"
                                       : features.multiDrawIndirect == VK_TRUE ? "indirect"
                                                                               : "unroll";
            String tierDetail = format("The default tier is {}. MobileGL prefers the extension, then indirect draws, "
                                       "then individual draws.",
                                       resolvedTier);
            const MG_Config::MultiDrawMode multiDrawMode = MG_Config::Features.MagmaMultiDrawMode;
            if (multiDrawMode != MG_Config::MultiDrawMode::Auto) {
                tierDetail += format(" MOBILEGL_MAGMA_MULTIDRAW_MODE caps the tier at {}, subject to device support.",
                                     multiDrawMode == MG_Config::MultiDrawMode::Ext        ? "ext"
                                     : multiDrawMode == MG_Config::MultiDrawMode::Indirect ? "indirect"
                                                                                           : "unroll");
            }
            // PASS only on the tier that hands the whole batch to the driver in one command.
            if (multiDrawExtUsable) {
                builder.Pass("Multi-draw dispatch tier", tierDetail);
            } else {
                builder.Warn("Multi-draw dispatch tier", tierDetail + " The fallback can submit more commands.");
            }
        }
        if (features.vertexPipelineStoresAndAtomics == VK_TRUE) {
            builder.Pass("vertexPipelineStoresAndAtomics",
                         "supported by driver (not currently enabled by the DirectVulkan backend)");
        } else {
            builder.FailOptional("vertexPipelineStoresAndAtomics",
                                 "unsupported; a shader that writes a storage buffer or runs an atomic "
                                 "from the vertex stage cannot build a pipeline, and the write cannot be "
                                 "moved to another stage without changing what the shader does");
        }
        if (features.fillModeNonSolid == VK_TRUE) {
            builder.Pass("fillModeNonSolid", "glPolygonMode GL_LINE/GL_POINT rasterization supported");
        } else {
            builder.FailOptional("fillModeNonSolid",
                                 "unsupported; glPolygonMode GL_LINE/GL_POINT silently falls back to "
                                 "GL_FILL, and wireframe/point rasterization cannot be rebuilt out of "
                                 "the triangle pipeline");
        }
        if (features.independentBlend == VK_TRUE) {
            builder.Pass("independentBlend", "per-draw-buffer glColorMaski and indexed blend state supported");
        } else {
            builder.FailOptional("independentBlend",
                                 "unsupported; every attachment takes draw buffer 0's color mask and "
                                 "blend state, so an MRT pass that configures them separately writes the "
                                 "wrong channels to all but one attachment");
        }
        if (features.dualSrcBlend == VK_TRUE) {
            builder.Pass("dualSrcBlend", "GL_SRC1_* dual-source blend factors supported");
        } else {
            builder.FailOptional("dualSrcBlend", "unsupported; a draw using a GL_SRC1_* blend factor hard-fails, and a "
                                                 "second fragment output cannot be produced any other way");
        }
        EmitClipDistanceRows(builder, VulkanClipDistancePostRows(features.shaderClipDistance == VK_TRUE,
                                                                 features.shaderCullDistance == VK_TRUE,
                                                                 properties.limits.maxClipDistances,
                                                                 properties.limits.maxCullDistances));
        // The Magma counterpart of the GLES "Buffer textures" row, so the two sections can be
        // read side by side. Vulkan has no optional-feature bit here: a uniform texel buffer is
        // core, and maxTexelBufferElements has a spec floor of 65536 - exactly the GL 3.1 floor
        // for GL_MAX_TEXTURE_BUFFER_SIZE - so this backend can always back a buffer texture and
        // the row exists to state the limit MobileGL derives its advertisement from, not to
        // report a risk. A driver below the floor would be non-conformant, hence the Warn.
        {
            const Uint32 maxTexelBufferElements = properties.limits.maxTexelBufferElements;
            constexpr Uint32 kGL31MinTextureBufferSize = 65536;
            if (maxTexelBufferElements >= kGL31MinTextureBufferSize) {
                builder.Pass("maxTexelBufferElements",
                             format("{}; uniform texel buffers are core in Vulkan, so buffer textures "
                                    "need no extension and MobileGL advertises "
                                    "GL_MAX_TEXTURE_BUFFER_SIZE from this limit",
                                    maxTexelBufferElements));
            } else {
                builder.Warn("maxTexelBufferElements",
                             format("{} (< {}); below the OpenGL 3.1 floor for "
                                    "GL_MAX_TEXTURE_BUFFER_SIZE, so a conformant application may "
                                    "create a buffer texture larger than this driver can view",
                                    maxTexelBufferElements, kGL31MinTextureBufferSize));
            }
        }
        {
            VkImageFormatProperties sliceProbe{};
            const Bool sliceCapable =
                vkGetPhysicalDeviceImageFormatProperties(
                    physicalDevice, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_3D, VK_IMAGE_TILING_OPTIMAL,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                    VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT, &sliceProbe) == VK_SUCCESS;
            if (sliceCapable) {
                builder.Pass("2D-array-compatible 3D images",
                             "supported for the common color attachment formats (one z slice of a "
                             "GL_TEXTURE_3D texture can be attached to a framebuffer and cleared and read "
                             "back on its own; a format that refuses the flag is detected at image "
                             "creation and declines per-slice attachment)");
            } else {
                builder.FailOptional("2D-array-compatible 3D images",
                                     "VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT unavailable for color "
                                     "attachments; glFramebufferTextureLayer on a GL_TEXTURE_3D texture "
                                     "is declined for every slice past the first, and a 3D slice cannot "
                                     "be rendered into any other way");
            }
        }
        if (features.imageCubeArray == VK_TRUE) {
            builder.Pass("imageCubeArray",
                         "GL_TEXTURE_CUBE_MAP_ARRAY textures get a Vulkan image and can be sampled and "
                         "attached to a framebuffer per layer");
        } else {
            builder.FailOptional("imageCubeArray",
                                 "unsupported; a GL_TEXTURE_CUBE_MAP_ARRAY texture gets no image at all, "
                                 "so sampling one reads nothing and glFramebufferTextureLayer on one is "
                                 "declined - there is no substitute image type");
        }
        // MobileGL follows the device here: shaderFloat64 decides whether a module keeps its
        // 64-bit floats or has them narrowed before pipeline creation (DemoteFloat64Pass). Adreno
        // and Mali both report VK_FALSE, so the demoted row is what a real phone prints; lavapipe
        // reports VK_TRUE and gets real doubles.
        if (features.shaderFloat64 == VK_TRUE) {
            builder.Pass("fp64",
                         AppendFp64AdvertisementNote(
                             "The device supports shaderFloat64. MobileGL preserves fp64 unless the vertex stage "
                             "declares a 64-bit floating-point input, which triggers program-wide demotion."));
        } else {
            // WARN rather than PASS: the device does not support fp64 at all here, and what
            // stands in for it is a MobileGL pass that narrows the shader. It runs, at single
            // precision - the definition of a substitute.
            builder.Warn("fp64",
                         AppendFp64AdvertisementNote(
                             "The device does not support shaderFloat64. MobileGL narrows shader values to fp32 "
                             "before pipeline creation and recalculates buffer block layouts."));
        }
        builder.Warn("64-bit vertex attributes",
                     "MobileGL converts 64-bit vertex arrays to float32 at draw time, including on devices with "
                     "shaderFloat64. A 64-bit floating-point vertex input triggers program-wide fp64 demotion.");

        Bool shaderDrawParameters = false;
        if (vkGetPhysicalDeviceFeatures2Fn != nullptr && properties.apiVersion >= VK_API_VERSION_1_1) {
            VkPhysicalDeviceShaderDrawParametersFeatures drawParametersFeatures{};
            drawParametersFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES;
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext = &drawParametersFeatures;
            vkGetPhysicalDeviceFeatures2Fn(physicalDevice, &features2);
            shaderDrawParameters = drawParametersFeatures.shaderDrawParameters == VK_TRUE;
        } else if (HasVkExtension(deviceExtensions, VK_KHR_SHADER_DRAW_PARAMETERS_EXTENSION_NAME)) {
            // Vulkan 1.0 device: the extension alone exposes the SPIR-V DrawParameters capability.
            shaderDrawParameters = true;
        }
        if (shaderDrawParameters) {
            builder.Pass("shaderDrawParameters", "Shaders can read gl_DrawID, gl_BaseVertex, and gl_BaseInstance.");
        } else {
            builder.FailOptional("shaderDrawParameters",
                                 "unavailable; a shader reading gl_DrawID, gl_BaseVertex or "
                                 "gl_BaseInstance has no SPIR-V builtin to read them from, so such "
                                 "shaders do not work and nothing supplies the values instead");
        }
        summary.shaderDrawParametersSupported = shaderDrawParameters;

        Bool provokingVertexLast = false;
        Bool transformFeedbackPreservesProvokingVertex = false;
        Bool provokingVertexModePerPipeline = false;
        Bool transformFeedbackPreservesTriangleFanProvokingVertex = false;
        if (vkGetPhysicalDeviceFeatures2Fn != nullptr &&
            HasVkExtension(deviceExtensions, VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME)) {
            VkPhysicalDeviceProvokingVertexFeaturesEXT provokingVertexFeatures{};
            provokingVertexFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT;
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext = &provokingVertexFeatures;
            vkGetPhysicalDeviceFeatures2Fn(physicalDevice, &features2);
            provokingVertexLast = provokingVertexFeatures.provokingVertexLast == VK_TRUE;
            transformFeedbackPreservesProvokingVertex =
                provokingVertexFeatures.transformFeedbackPreservesProvokingVertex == VK_TRUE;
            if (vkGetPhysicalDeviceProperties2Fn != nullptr) {
                VkPhysicalDeviceProvokingVertexPropertiesEXT provokingVertexProperties{};
                provokingVertexProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_PROPERTIES_EXT;
                VkPhysicalDeviceProperties2 properties2{};
                properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
                properties2.pNext = &provokingVertexProperties;
                vkGetPhysicalDeviceProperties2Fn(physicalDevice, &properties2);
                provokingVertexModePerPipeline = provokingVertexProperties.provokingVertexModePerPipeline == VK_TRUE;
                transformFeedbackPreservesTriangleFanProvokingVertex =
                    provokingVertexProperties.transformFeedbackPreservesTriangleFanProvokingVertex == VK_TRUE;
            }
        }
        if (provokingVertexLast) {
            builder.Pass("provokingVertexLast",
                         "supported; flat varyings take GL's last vertex and transform feedback records "
                         "strip/fan triangles in GL's vertex order");
        } else {
            builder.FailOptional("provokingVertexLast",
                                 "unsupported; flat-shaded varyings take a primitive's first vertex "
                                 "instead of GL's last, and transform feedback records "
                                 "TRIANGLE_STRIP/TRIANGLE_FAN triangles rotated (e.g. 0,1,2 / 1,3,2 "
                                 "instead of 0,1,2 / 2,1,3). Rewriting the convention would mean "
                                 "reordering every index buffer, which MobileGL does not do");
        }
        if (provokingVertexLast && !transformFeedbackPreservesProvokingVertex) {
            builder.Warn("transformFeedbackPreservesProvokingVertex",
                         "unsupported; the captured vertex order for strips/fans is not guaranteed by the "
                         "spec even though the flat-shading convention is correct");
        }
        if (provokingVertexLast && transformFeedbackPreservesProvokingVertex &&
            !transformFeedbackPreservesTriangleFanProvokingVertex && !provokingVertexModePerPipeline) {
            builder.Warn("transformFeedbackPreservesTriangleFanProvokingVertex",
                         "unsupported and per-pipeline modes unavailable; the transform-feedback "
                         "provoking-vertex guarantee is left off so GL_TRIANGLE_FAN pipelines stay legal");
        }

        Bool primitiveTopologyListRestart = false;
        if (vkGetPhysicalDeviceFeatures2Fn != nullptr &&
            HasVkExtension(deviceExtensions, VK_EXT_PRIMITIVE_TOPOLOGY_LIST_RESTART_EXTENSION_NAME)) {
            VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT listRestartFeatures{};
            listRestartFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT;
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext = &listRestartFeatures;
            vkGetPhysicalDeviceFeatures2Fn(physicalDevice, &features2);
            primitiveTopologyListRestart = listRestartFeatures.primitiveTopologyListRestart == VK_TRUE;
        }
        if (primitiveTopologyListRestart) {
            builder.Pass("primitiveTopologyListRestart",
                         "primitive restart supported on list topologies (GL_PRIMITIVE_RESTART)");
        } else {
            builder.FailOptional("primitiveTopologyListRestart",
                                 "unsupported; primitive restart works on strip/fan topologies only, and "
                                 "a list-topology draw with GL_PRIMITIVE_RESTART enabled hard-fails - "
                                 "splitting the index stream on the CPU is not done");
        }

        // Core 1.0 features the backend turns GL stages into pipeline stages with.
        VkPhysicalDeviceFeatures coreFeatures{};
        vkGetPhysicalDeviceFeatures(physicalDevice, &coreFeatures);
        if (coreFeatures.tessellationShader == VK_TRUE) {
            builder.Pass("tessellationShader",
                         "supported (GL_PATCHES draws run the tessellation control/evaluation stages)");
        } else {
            builder.FailOptional("tessellationShader",
                                 "unsupported; a program with a tessellation control/evaluation shader "
                                 "cannot build a pipeline, so GL_PATCHES draws render nothing and there "
                                 "is no stage to run the tessellation on instead");
        }

        Bool vertexAttributeInstanceRateDivisor = false;
        if (vkGetPhysicalDeviceFeatures2Fn != nullptr &&
            HasVkExtension(deviceExtensions, VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME)) {
            VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT divisorFeatures{};
            divisorFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT;
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext = &divisorFeatures;
            vkGetPhysicalDeviceFeatures2Fn(physicalDevice, &features2);
            vertexAttributeInstanceRateDivisor = divisorFeatures.vertexAttributeInstanceRateDivisor == VK_TRUE;
        }
        if (vertexAttributeInstanceRateDivisor) {
            builder.Pass("vertexAttributeInstanceRateDivisor",
                         "supported (glVertexAttribDivisor advances an attribute every N instances)");
        } else {
            builder.FailOptional("vertexAttributeInstanceRateDivisor",
                                 "unsupported; Vulkan's instance input rate can only advance once per "
                                 "instance, so every non-zero glVertexAttribDivisor behaves as 1 and "
                                 "instanced attributes meant to change every N instances change every "
                                 "one - silently wrong geometry, with no substitute fetch rate");
        }

        VkPhysicalDeviceSubgroupProperties subgroupProperties{};
        Bool subgroupPropertiesAvailable = false;
        if (vkGetPhysicalDeviceProperties2Fn != nullptr && properties.apiVersion >= VK_API_VERSION_1_1) {
            subgroupProperties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
            VkPhysicalDeviceProperties2 properties2{};
            properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            properties2.pNext = &subgroupProperties;
            vkGetPhysicalDeviceProperties2Fn(physicalDevice, &properties2);
            subgroupPropertiesAvailable = true;
            const Bool subgroupUsable = subgroupProperties.subgroupSize > 0 &&
                                        (subgroupProperties.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0 &&
                                        (subgroupProperties.supportedOperations & VK_SUBGROUP_FEATURE_BASIC_BIT) != 0;
            // Same usability rule as the Vulkan capability loader's
            // HasUsableShaderSubgroupSupport, which decides native vs emulated in the real backend.
            summary.shaderSubgroupUsable = ReportShaderSubgroups(
                builder, subgroupUsable,
                subgroupUsable
                    ? format("subgroup size {}, stages 0x{:x}, operations 0x{:x}", subgroupProperties.subgroupSize,
                             subgroupProperties.supportedStages, subgroupProperties.supportedOperations)
                    : String());
        } else {
            summary.shaderSubgroupUsable = ReportShaderSubgroups(builder, false, String());
        }

        ProbeVulkanIterationRPWitness(builder, getInstanceProcAddr, instance, physicalDevice, computeQueueFamilyIndex,
                                      properties, subgroupPropertiesAvailable, subgroupProperties);

        ProbeVulkanPrimitivesGeneratedNoXfb(builder, getInstanceProcAddr, instance, physicalDevice,
                                            graphicsQueueFamilyIndex, deviceExtensions, features,
                                            vkGetPhysicalDeviceFeatures2Fn, vkGetPhysicalDeviceProperties2Fn);

        // The "Known Driver Bugs" section's Vulkan table (DriverBugProbes.h): each probe makes its
        // own throwaway device on the physical device picked above.
        {
            VulkanDriverBugProbeContext bugContext;
            bugContext.getInstanceProcAddr = getInstanceProcAddr;
            bugContext.instance = instance;
            bugContext.physicalDevice = physicalDevice;
            bugContext.graphicsQueueFamilyIndex = graphicsQueueFamilyIndex;
            bugContext.deviceExtensions = &deviceExtensions;
            builder.report.knownDriverBugs = CollectVulkanKnownDriverBugs(bugContext);
        }

        if (HasVkExtension(deviceExtensions, VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME)) {
            builder.Pass("VK_KHR_draw_indirect_count", "supported (count-buffer indirect draws run as single native "
                                                       "vkCmdDraw*IndirectCount commands)");
        } else {
            builder.Warn("VK_KHR_draw_indirect_count",
                         "not supported; count-buffer indirect draws (glMultiDraw*IndirectCount) fall "
                         "back to a CPU readback of the parameter buffer and one draw per command");
        }
        const Bool indexTypeUint8 = HasVkExtension(deviceExtensions, VK_KHR_INDEX_TYPE_UINT8_EXTENSION_NAME) ||
                                    HasVkExtension(deviceExtensions, VK_EXT_INDEX_TYPE_UINT8_EXTENSION_NAME);
        if (indexTypeUint8) {
            builder.Pass("Index type uint8", "supported (native GL_UNSIGNED_BYTE index buffers)");
        } else {
            builder.FailOptional("Index type uint8",
                                 "not supported; a GL_UNSIGNED_BYTE index buffer cannot be drawn - the "
                                 "backend has no widening conversion and asserts on uint8 index draws");
        }
        builder.DriverReported("Backend driver reported device", String(properties.deviceName));
        builder.DriverReported("Backend driver reported driver version", driverVersionString + " (vendor-encoded)");

        // Single "Timer queries" row: timestampValidBits, timestampPeriod, and the
        // functional timestamp probe fold into one combined verdict whose detail
        // always states the validBits and period values; the
        // MOBILEGL_DISABLE_TIMERQUERY note is appended to the same row.
        const Float timestampPeriod = properties.limits.timestampPeriod;
        // Same support rule as VulkanRenderer::CreateLogicalDeviceAndQueues
        // (m_timerQuerySupported): usable timer queries need valid timestamp bits on
        // the graphics queue family and a non-zero tick period.
        summary.timerQueriesSupported = graphicsQueueTimestampValidBits > 0 && timestampPeriod > 0.0f;
        if (graphicsQueueTimestampValidBits > 0) {
            ProbeVulkanTimerQuery(builder, getInstanceProcAddr, instance, physicalDevice, graphicsQueueFamilyIndex,
                                  graphicsQueueTimestampValidBits, timestampPeriod);
        } else {
            builder.FailOptional("Timer queries",
                                 format("timestampValidBits = 0 on the graphics queue family; timestampPeriod = {} ns "
                                        "per tick; the graphics queue cannot write a timestamp at all, so there is "
                                        "nothing to time GPU work with and glBeginQuery(GL_TIME_ELAPSED) has no "
                                        "substitute",
                                        timestampPeriod) +
                                     TimerQueryDisabledNote());
        }
        if (vkGetPhysicalDeviceFormatPropertiesFn != nullptr) {
            MG_External::VulkanCapabilities formatProbeCapabilities{};
            BackendLoader::FillInVulkanCapabilities(formatProbeCapabilities, properties);
            builder.report.formatCapabilities.emplace();
            MG_Backend::DirectVulkan::PopulateFormatCapabilities(physicalDevice, vkGetPhysicalDeviceFormatPropertiesFn,
                                                                 formatProbeCapabilities,
                                                                 builder.report.formatCapabilities.value());
        }
    }

    BackendPostReport RunVulkanDriverPost() {
        MGLOG_I("Driver POST: probing the device Vulkan driver");
        ReportBuilder builder;
        VulkanProbeSummary summary;
        ProbeVulkanDriver(builder, summary);

        // "MobileGL reported ..." rows: what applications running on the DirectVulkan
        // backend (Magma) would see. The backend API version string reuses the exact
        // GetBackendAPIVersionString format, fed with the strings this probe collected
        // (so the driver version appears in the probe's raw vendor-encoded hex form);
        // the extension list is built by the same helper the real backend uses.
        Optional<String> backendApiVersionString;
        Optional<String> advertisedExtensions;
        if (summary.devicePropsValid) {
            backendApiVersionString = MG_Backend::DirectVulkan::FormatBackendAPIVersionString(
                summary.deviceName, summary.apiVersionString, summary.driverVersionString);
            advertisedExtensions = JoinAdvertisedExtensions(MG_Backend::DirectVulkan::BuildAdvertisedExtensions(
                summary.shaderSubgroupUsable, summary.timerQueriesSupported, summary.samplerAnisotropySupported,
                summary.drawIndirectFirstInstanceSupported && summary.shaderDrawParametersSupported,
                summary.imageCubeArraySupported));
        }
        AppendMobileGLReportedRows(builder, MG_Backend::DirectVulkan::GetRendererIdentity(), backendApiVersionString,
                                   advertisedExtensions);

        builder.Finalize();
        MGLOG_I("Driver POST: Vulkan verdict = %s", builder.report.verdict.c_str());
        return builder.report;
    }
} // namespace MobileGL::MG_Util::SelfTest
