# Play Minecraft on Android with the MobileGL built into FCL

Use this when your FCL build already lists MobileGL renderers. Everything runs inside the game
process. This copy runs only the [monolith topology](../topology.md#monolith); for in-process split
or a render server, use the [plugin APK](android-plugin.md) instead. How the embedded copy works:
[platforms.md](../platforms.md#the-copy-embedded-in-fcl).

## You need

- Android 8.0 (API 26) or newer, arm64-v8a.
- An OpenGL ES 3.x driver for Espryt, or a Vulkan driver for Magma.
- An FCL build that embeds MobileGL. To build one yourself, see
  [building.md](../building.md#fcl-embedded-library).

## Steps

1. In FCL, open the game settings and pick the renderer under **OpenGL Implementation (Renderer)**:

   | FCL entry | Backend |
   |---|---|
   | `MobileGL (Dev, Espryt)` | `MOBILEGL_BACKEND_TYPE=DirectGLES` |
   | `MobileGL (Dev, Magma)` | `MOBILEGL_BACKEND_TYPE=DirectVulkan` |

   The names are from the FCL build this guide was checked against; other builds may label them
   differently. Try Espryt first; use Magma if your device's Vulkan driver is better than its GLES
   driver. Compare the in-game frame rate; there is no universal answer.
2. Optional: add settings in FCL's **Environment Variables** editor (game settings, advanced
   section), one `KEY=VALUE` per line. FCL applies them after the renderer's own variables, so they
   can also override `MOBILEGL_BACKEND_TYPE`. The FCL build checked for this guide stores the editor's
   contents launcher-wide, not per instance. Example:

   ```text
   MOBILEGL_FRAMES_IN_FLIGHT=2
   MOBILEGL_RELAXED_SEMANTICS=1
   ```

   The settings are in [configuration.md](../configuration.md). Without access to the launcher's
   settings, use the `debug.mobilegl.*` properties from `adb` instead
   ([configuration.md](../configuration.md#android-system-properties)).
3. Start the game.

## Check that it works

The F3 screen shows `Espryt (MobileGL Core)` or `Magma (MobileGL Core)` as the renderer. Other signs
and the log locations are in [README.md](../README.md#how-to-tell-mobilegl-is-active).
