# How MobileGL plugs into each platform

This page explains how an application ends up calling MobileGL on each platform. The steps to set
each one up are in [setup/](README.md#quick-start); which files each build produces is in
[building.md](building.md#artifacts).

## Android

There are two ways to get MobileGL into a launcher's game process.

### The copy embedded in FCL

Some FCL (Fold Craft Launcher) builds carry MobileGL as a Gradle module and ship `libMobileGL.so`
inside the launcher APK ([building.md](building.md#fcl-embedded-library)). The launcher lists it as
renderer entries of its own and sets `MOBILEGL_BACKEND_TYPE` from the entry you pick. This copy is
arm64-v8a only and is built without the split layer, so it runs only the
[monolith topology](topology.md#monolith).

### The renderer plugin APK

The plugin is a standalone app (`top.mobilegl.plugin`, built from `android-plugin/`). It does three
jobs:

1. **Renderer plugin.** FCL and other launchers that read FCL renderer plugins find it and load its
   `libMobileGL.so` into the game process.
2. **Render server.** It can run a MobileGL server, offscreen or on-screen ([server.md](server.md#the-plugins-render-server)).
3. **Driver self-test.** Its launcher screen (**POST** tab) tests the device's GLES and Vulkan
   drivers, and can run a short benchmark.

The plugin is a split build by default, so it can run every [topology](topology.md).

The plugin advertises itself through manifest metadata. The launcher lists it as a renderer named
**MobileGL** and loads `libMobileGL.so` from the plugin's install directory.

| Metadata | Read by | Contents |
|---|---|---|
| `fclPlugin`, `renderer`, `boatEnv`, `pojavEnv` | launchers using the original FCL plugin format | Fixed environment: `LIBGL_ES=3`, `POJAV_RENDERER=opengles3`, `MOBILEGL_BACKEND_TYPE=DirectGLES`, plus `MOBILEGL_TRANSPORT=inproc` in an `inproc` build (below) |
| `fclPlugin_V2` | launchers that read the v2 renderer-plugin format | The same environment plus user options: backend (`DirectGLES`/`DirectVulkan`), frames in flight, and toggles for `MOBILEGL_DISABLE_TIMERQUERY`, `MOBILEGL_SUBGROUP_EMULATION`, `MOBILEGL_MAGMA_R11G11B10F_FALLBACK`, `MOBILEGL_ESPRYT_AVOID_SAMPLER_MIPMAP_MIN_FILTER`, `MOBILEGL_COHERENT_AS_FLUSH`, `MOBILEGL_RELAXED_SEMANTICS`, `MOBILEGL_ESPRYT_USE_ANGLE` |

The FCL build this guide was checked against reads only the original format, so it shows no plugin
options and always starts the plugin with Espryt. Settings go through FCL's **Environment Variables**
editor instead, which FCL applies after the plugin's variables.

Whether the launcher environment includes `MOBILEGL_TRANSPORT=inproc` depends on how the APK was
built ([building.md](building.md#gradle-properties)). The CI builds of `dev` and
`feat/disaggregated` include it, so their APKs default to `inproc`. Without it, the plugin runs
monolith in the launcher, although its library has the split layer.

`assembleTraceRelease` builds a second flavor, `top.mobilegl.plugin.trace`: a development APK that
replays recorded GL traces and exports the server components so that `adb` can start them by name. It
is not a renderer plugin. See `android-plugin/TRACE_REPLAY.md`.

### Settings without the launcher

On Android, `debug.mobilegl.*` system properties set MobileGL's settings for every app on the device
that loads it, without the launcher's help ([configuration.md](configuration.md#android-system-properties)).

## Linux

On Linux (glibc), `libMobileGL.so` provides:

- **EGL** for the surfaceless, Wayland and GBM platforms. On GBM it is offscreen only: window
  surfaces there are refused.
- **GLX** for X11.
- **glvnd vendor** entry points for both, so the system's `libEGL.so.1` / `libGL.so.1` (libglvnd) can
  route applications to it.
- In split builds, a GBM backend module (`mobilegl_gbm.so`) and the server executable
  (`libMobileGLServer.so`).

### Presentation on Linux

Window surfaces are drawn by the backend and then handed to the window system by the client:

| Window system | Zero-copy path (split client with server-allocated shared images) | Fallback |
|---|---|---|
| Wayland (`wl_egl_window`) | `zwp_linux_dmabuf_v1` buffers | read back into `wl_shm` buffers |
| X11 (GLX) | DRI3 + Present | read back + MIT-SHM `PutImage`, or plain `PutImage` |

Shared images come from a server that can allocate them; the Android server can. Zero-copy also needs
a compositor with `linux-dmabuf`. The log names the path chosen:

```text
Wayland: window surface 1280x720 presented through linux-dmabuf shared images (...)
glx: window 0x... (...) presented through DRI3+Present shared images (...)
```

`MOBILEGL_WAYLAND_DMABUF=0` forces `wl_shm`; `MOBILEGL_GLX_PRESENT=readback|shm|putimage` forces a
GLX readback path.

### MobileGL as the system's GL vendor

Installed as a glvnd vendor and a GBM backend, MobileGL becomes the GL implementation for every
process on the machine, and falls back to the distribution's driver whenever no MobileGL server is
reachable. Use it only with a `client.conf` that connects to a running server (`unix:` or `tcp://`,
see [topology.md](topology.md#which-server-the-client-uses)): otherwise MobileGL never declines, so it
would take over every EGL application.

How the fallback works: before a client starts a session, it probes the configured endpoint with one
non-blocking connect (bounded by `MOBILEGL_IPC_PROBE_TIMEOUT_MS`, default 250 ms; `0` disables the
probe). If nothing answers, the EGL vendor returns `EGL_NO_DISPLAY` and reports no devices, the GLX
vendor fails to load, and `mobilegl_gbm` fails `create_device`. libglvnd and libgbm then use the next
implementation.

glvnd finds EGL vendors through JSON files, so EGL needs only the vendor JSON. It picks GLX vendors per
X screen, so GLX also needs `__GLX_VENDOR_LIBRARY_NAME=mobilegl` in each process. libgbm needs
`GBM_BACKEND=mobilegl`. The files are listed in
[setup/linux.md](setup/linux.md#files-to-install).

### On a desktop's own driver

The library also runs in-process on a desktop's own driver: Espryt on the system EGL/GLES (it opens
`libEGL.so.1`, trying the system library directories first), Magma on the system Vulkan loader. CI
runs MobileGL's test binaries and trace replayer this way, on software drivers. Running real
applications this way is not covered by CI; treat it as experimental.

Prefer Magma for EGL applications. Espryt loads the system `libEGL.so.1`, which on a glvnd system is
the same dispatcher. When `__EGL_VENDOR_LIBRARY_FILENAMES` lists only MobileGL, that dispatcher can
only route Espryt back to MobileGL. This combination has not been verified.

### The anland setup

anland runs a Linux desktop (for example KDE Plasma in an Arch Linux ARM container) on a rooted
Android device. With MobileGL:

- the anland Android app embeds the MobileGL **server** through the C interface in
  [server.md](server.md#embedding-the-server-in-your-own-apk): a windowed server whose window is the
  compositor's Android surface, and offscreen servers for the other applications
  (`docs/Disaggregated/guide/embedded-server.md` describes both shapes);
- inside the container, the **client** library (built for aarch64 glibc with
  `MOBILEGL_BUILD_DISAGGREGATED=ON`) is installed as the system's GL vendor, as above, with
  `client.conf` pointing at `unix:@anland-mobilegl`. The container shares the device's network
  namespace, so the abstract socket is reachable;
- Wayland clients present zero-copy through `linux-dmabuf`, and GBM users (the compositor's GBM
  device, Chromium's GPU process) get MobileGL server images from `mobilegl_gbm.so`.

The app, its container scripts and the compositor patch belong to the anland project, not to this
repository. The developer runbook for this exact setup is in the git history.

## Windows

MobileGL builds as `MobileGL.dll` plus an identical copy named `opengl32.dll`. The copy exports the
WGL entry points (`wglCreateContext`, `wglGetProcAddress`, `wglSwapBuffers`, ...) and the OpenGL
functions. Windows searches an application's own directory before `System32`, so a program that
loads `opengl32.dll` finds the copy placed next to its executable and gets MobileGL instead of the
system OpenGL driver. The drop-in works per application directory: do not replace
`C:\Windows\System32\opengl32.dll`.

- **Magma** needs a Vulkan driver for your GPU (`vulkan-1.dll` and a vendor ICD). The Vulkan SDK alone
  provides no GPU device.
- **Espryt** on Windows always runs on ANGLE: it loads `libEGL.dll` and `libGLESv2.dll`, which need
  `d3dcompiler_47.dll`, all from one x64 ANGLE build placed next to the program.

## macOS

MobileGL builds as a dylib that exports the normal OpenGL, CGL and NSOpenGL entry points and runs
them on Magma (`DirectVulkan`) over MoltenVK. An application such as Minecraft keeps its stock
GLFW/LWJGL OpenGL path; `DYLD_INSERT_LIBRARIES` injects MobileGL, and it must be in effect before GLFW
creates its OpenGL context. This is not covered by CI.
