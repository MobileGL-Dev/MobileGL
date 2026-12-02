// MobileGL - MobileGL/MG_Impl/EGLImpl/EGLPlatformExtensions.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once

namespace MobileGL::MG_Impl::EGLImpl {
    // Keep libglvnd routing and direct queries consistent. Device/GBM extensions
    // are absent until their entry points and image paths exist.
    inline constexpr const char* kDeviceExtensionString = "";
#if defined(__linux__) && !defined(__ANDROID__)
// GBM is claimed as a display platform only: a display on a gbm_device is an offscreen display
// like a surfaceless one (the frames come from the backend, not from the device), and window
// surfaces on it are refused. Chromium's Wayland GPU process hands its GL implementation nothing
// but a GBM display, so without the claim it never reaches this library at all.
#define MOBILEGL_PLATFORM_WAYLAND_EXTENSIONS                                                                           \
    " EGL_KHR_platform_wayland EGL_EXT_platform_wayland EGL_KHR_platform_gbm EGL_MESA_platform_gbm"
#else
#define MOBILEGL_PLATFORM_WAYLAND_EXTENSIONS ""
#endif
    inline constexpr const char* kPlatformExtensionString =
        "EGL_EXT_client_extensions EGL_EXT_platform_base EGL_KHR_platform_base "
        "EGL_MESA_platform_surfaceless" MOBILEGL_PLATFORM_WAYLAND_EXTENSIONS;
// eglGetProcAddress answers every core GL and EGL entry point. Loaders such as GLFW read
// EGL_KHR_get_all_proc_addresses to decide that, and without it they resolve core GL from
// whatever libGL.so.1 the system has instead of from this library.
#define MOBILEGL_DISPLAY_EXTENSIONS                                                                                    \
    "EGL_KHR_create_context EGL_KHR_get_all_proc_addresses EGL_KHR_surfaceless_context EGL_KHR_no_config_context "     \
    "EGL_EXT_platform_base EGL_KHR_platform_base EGL_MESA_platform_surfaceless" MOBILEGL_PLATFORM_WAYLAND_EXTENSIONS
    inline constexpr const char* kDisplayExtensionString = MOBILEGL_DISPLAY_EXTENSIONS;
    // The split client reports a lost server session through glGetGraphicsResetStatus.
    inline constexpr const char* kDisplayExtensionStringWithResetNotification =
        MOBILEGL_DISPLAY_EXTENSIONS " EGL_EXT_create_context_robustness";
    // The display list again, with the dma-buf import a backend with shared images has (a split
    // client: the server allocates the images and names the descriptors that come back). A
    // monolith has no allocator to recognize a dma-buf with, so it never advertises these. The
    // same server answers the buffer age of its surfaces and takes swap damage to its presents.
    inline constexpr const char* kDisplayExtensionStringWithSharedImages = MOBILEGL_DISPLAY_EXTENSIONS
        " EGL_EXT_create_context_robustness"
        " EGL_KHR_image_base EGL_EXT_image_dma_buf_import EGL_EXT_image_dma_buf_import_modifiers"
        " EGL_EXT_buffer_age EGL_KHR_partial_update EGL_KHR_swap_buffers_with_damage"
        " EGL_EXT_swap_buffers_with_damage"
        // Native fences come from the server's sessions (a sync_file of a session's submitted work),
        // which is also what publishes a context's writes into dma-bufs to the compositor without a
        // swap: Chrome's GPU process ends each frame with one rather than a flush.
        " EGL_KHR_fence_sync EGL_KHR_wait_sync EGL_ANDROID_native_fence_sync";
#undef MOBILEGL_DISPLAY_EXTENSIONS
    inline constexpr const char* kClientExtensionString =
        "EGL_EXT_client_extensions EGL_KHR_client_get_all_proc_addresses EGL_KHR_create_context "
        "EGL_EXT_platform_base EGL_KHR_platform_base "
        "EGL_MESA_platform_surfaceless" MOBILEGL_PLATFORM_WAYLAND_EXTENSIONS;
} // namespace MobileGL::MG_Impl::EGLImpl
