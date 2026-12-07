# MobileGL user guide

MobileGL is a desktop OpenGL implementation, up to OpenGL 4.6 core profile. Applications call
OpenGL through EGL, GLX or WGL. MobileGL runs those calls on one of two backends:

| Backend | Internal name | Runs on top of |
|---|---|---|
| **Espryt** | `DirectGLES` (the default) | the platform's OpenGL ES 3.x driver (EGL + GLES) |
| **Magma** | `DirectVulkan` | the platform's Vulkan driver |

You pick the backend at run time with `MOBILEGL_BACKEND_TYPE` (see [configuration.md](configuration.md)).

The backend can run in the application's process (monolith, or in-process split on a second
thread) or in a separate server process (out-of-process split). See [topology.md](topology.md).

This guide is for people who build, install, configure and run MobileGL. Developer notes live under
`docs/`; where they disagree with this guide, this guide follows the current code.

> **Status.** MobileGL is in development and ships no prebuilt binaries. Everything here is built
> from source. Commands were checked against the `feat/disaggregated` branch.

## Quick start

Find what you want to do, then follow the setup guide. Each one is a short list of steps that links
to the explanations below.

| You want to... | Topology | Setup guide |
|---|---|---|
| Play Minecraft on Android with the copy of MobileGL that is built into an FCL build | [monolith](topology.md#monolith) (this copy has no split layer) | [setup/android-fcl.md](setup/android-fcl.md) |
| Use MobileGL in FCL (or another launcher that reads FCL renderer plugins) without rebuilding the launcher | [monolith](topology.md#monolith) or [in-process split](topology.md#in-process-split) | [setup/android-plugin.md](setup/android-plugin.md#use-it-in-a-launcher) |
| Test out-of-process rendering on Android, with frames shown on screen | [out-of-process split](topology.md#out-of-process-split) | [setup/android-plugin.md](setup/android-plugin.md#render-a-launchers-game-out-of-process-on-screen) |
| Render on a phone's GPU for a program on a Linux PC | out-of-process split, over TCP | [setup/linux.md](setup/linux.md#render-on-a-phones-gpu-for-a-program-on-a-linux-pc) |
| Give a Linux container on Android (anland) GPU acceleration through the Android drivers | out-of-process split, Linux client as the system GL vendor | [setup/linux.md](setup/linux.md#give-a-linux-container-on-android-gpu-acceleration-anland) |
| Run a Linux program on a Linux desktop through MobileGL (experimental) | monolith or in-process split | [setup/linux.md](setup/linux.md#run-a-program-on-the-desktops-own-driver) |
| Run a Windows OpenGL program (for example Minecraft) through MobileGL | monolith; in-process split builds but is not verified | [setup/windows.md](setup/windows.md) |
| Run Minecraft on macOS through MobileGL | in the application's process; not verified | [setup/macos.md](setup/macos.md) |

First build MobileGL from source: [building.md](building.md). Which topologies each platform supports
is in [topology.md](topology.md#platform-support).

## How to tell MobileGL is active

- `GL_RENDERER` starts with `Espryt (MobileGL Core)` or `Magma (MobileGL Core)`.
- `GL_VENDOR` contains `MobileGL-Dev`.
- `GL_VERSION` looks like `4.6.0 MobileGL 26.12-dev, Direct (GLES) Backend, GIT@<hash>` (or
  `Direct (Vulkan)`).
- In Minecraft, the F3 screen shows these strings.
- The log says `Config: Active backend type set to DirectGLES` (or `DirectVulkan`). Where the log is:
  [troubleshooting.md](troubleshooting.md#logs).

## Files in this guide

Setup guides, the steps for one platform:

| File | Contents |
|---|---|
| [setup/android-fcl.md](setup/android-fcl.md) | MobileGL built into FCL: choosing the renderer and backend, settings |
| [setup/android-plugin.md](setup/android-plugin.md) | The renderer plugin APK: install, use in a launcher, on-screen out-of-process rendering, TCP server, Termux and `adb shell` programs |
| [setup/linux.md](setup/linux.md) | TCP client for a phone's GPU, the anland container, MobileGL as the system's GL vendor, a shared server, the desktop's own driver |
| [setup/windows.md](setup/windows.md) | WGL `opengl32.dll` drop-in |
| [setup/macos.md](setup/macos.md) | Minecraft through `DYLD_INSERT_LIBRARIES` |

Explanations and reference:

| File | Contents |
|---|---|
| [topology.md](topology.md) | Monolith, in-process split and out-of-process split; split builds; servers, surfaces and windows; platform support |
| [platforms.md](platforms.md) | How MobileGL plugs into Android (FCL, plugin APK), Linux (EGL, GLX, glvnd, GBM, presentation), Windows and macOS |
| [server.md](server.md) | The server executable, the plugin's render server, embedding a server in your own APK, endpoints and tokens |
| [building.md](building.md) | Getting the sources (and skipping the Git LFS test fixtures), toolchains, the Linux, Windows, macOS and Android builds, CMake options, Gradle properties, artifacts |
| [configuration.md](configuration.md) | User-facing `MOBILEGL_*` settings, Android system properties, and where settings can be set |
| [troubleshooting.md](troubleshooting.md) | Logs, common failures and their fixes |
