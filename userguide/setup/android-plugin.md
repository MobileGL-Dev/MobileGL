# The MobileGL renderer plugin APK (Android)

Use the plugin to add MobileGL to a launcher without rebuilding the launcher, to run the
[in-process split](../topology.md#in-process-split), or to run a render server for
[out-of-process](../topology.md#out-of-process-split) clients. What the plugin is and how launchers
find it: [platforms.md](../platforms.md#the-renderer-plugin-apk). If your FCL build already embeds
MobileGL and monolith is enough, the [embedded copy](android-fcl.md) is simpler.

## Install the plugin

You need Android 8.0 (API 26) or newer. The default ABI is arm64-v8a.

1. Build the APK ([building.md](../building.md#android-plugin-apk)):

   ```sh
   gradle -p android-plugin :app:assemblePluginRelease -Pmobilegl.buildDisaggregated=ON -Pmobilegl.buildDisaggregatedInproc=ON
   ```

   A release APK is signed only when the project's signing variables are set; otherwise sign it
   yourself ([building.md](../building.md#signing)).
2. Install it:

   ```sh
   adb install -r MobileGL-plugin-release-<git-hash>.apk
   ```

   Android refuses to replace an installed plugin that was signed with a different key. Either
   uninstall the old one first (the launcher then forgets its plugin settings) or build with
   `-Pmobilegl.applicationIdSuffix=.dev` to install a second copy next to it.

## Use it in a launcher

1. In the launcher's renderer list, select **MobileGL**.
2. Optional: add settings in the launcher's environment editor (FCL: **Environment Variables**), for
   example:

   ```text
   MOBILEGL_BACKEND_TYPE=DirectVulkan
   ```

   The settings are in [configuration.md](../configuration.md). The `debug.mobilegl.*` properties
   also work ([configuration.md](../configuration.md#android-system-properties)).
3. Start the game. The F3 screen shows `Espryt (MobileGL Core)` or `Magma (MobileGL Core)`.

An APK built with the command above runs the in-process split by default. If yours runs monolith
(no `Config: MOBILEGL_TRANSPORT=inproc` line in the log), add `MOBILEGL_TRANSPORT=inproc` in the
launcher's environment editor; [platforms.md](../platforms.md#the-renderer-plugin-apk) explains why.

## Render a launcher's game out of process, on screen

This is for testing the out-of-process split on Android; for normal play, monolith or `inproc` is
faster and simpler. A windowed Android game can render out of process only into a window the server
owns ([topology.md](../topology.md#windows-and-surfaces)). Client in FCL, server in the plugin, same
device:

1. In the MobileGL app, **Render Server** tab: set **Listen endpoint** to `tcp://127.0.0.1:40613`,
   leave the token empty, tick **On-screen window**, tap **Start server**. A black full-screen window
   appears; this is the display server.
2. In FCL, select the **MobileGL** plugin renderer. The FCL-embedded MobileGL entries cannot do this,
   because they are built without the split layer.
3. In FCL's **Environment Variables** editor, add:

   ```text
   MOBILEGL_TRANSPORT=spawn
   MOBILEGL_IPC_CONTROL=tcp://127.0.0.1:40613
   MOBILEGL_IPC_SURFACE=server
   ```

   If the server has a token, also add `MOBILEGL_IPC_TOKEN=<token>`.
4. Launch the game. Its frames are drawn into the display window. The window must be visible when the
   game creates its window surface; this and the window's other limits are in
   [server.md](../server.md#the-plugins-render-server).

It works if the client log has
`MG_Remote client: control=tcp data=stream server=127.0.0.1:40613 ... dial=connect`, and the
server's logcat has `listening on tcp://127.0.0.1:40613 (in-process display server, display installed)`.

## Render for a program on another machine (TCP server)

The phone renders; a client on another machine sends GL commands over TCP. The client must be a split
build of the same commit. Only window surfaces the client presents itself (Linux X11/Wayland windows)
or offscreen surfaces work this way ([topology.md](../topology.md#windows-and-surfaces)).

1. Find the phone's address:

   ```sh
   adb shell ip -f inet addr show wlan0
   ```

2. In the **Render Server** tab: endpoint `tcp://0.0.0.0:40613`, tap **Generate token**, keep
   **On-screen window** unticked, tap **Start server**.
3. Point the client at it: for a Linux client, see
   [linux.md](linux.md#render-on-a-phones-gpu-for-a-program-on-a-linux-pc).

If the network isolates devices, tunnel over adb instead: start the server on
`tcp://127.0.0.1:40613` (no token needed), run the command below on the client machine, and point the
client at `tcp://127.0.0.1:40613`:

```sh
adb forward tcp:40613 tcp:40613
```

## Run a Termux or adb shell program on the plugin's server

The program must use a split build of MobileGL built for Android (bionic). It renders offscreen. How
the broker works: [server.md](../server.md#programs-outside-the-plugin-on-the-same-device).

1. Start the **offscreen** server with a token of at least 16 bytes (**Generate token**).
2. Tap **Copy launch command**. It produces a line of this form:

   ```sh
   MOBILEGL_IPC_TOKEN='<token>' CLASSPATH=<plugin APK path> app_process / top.mobilegl.plugin.ExternalClientHelper -- <program> [args...]
   ```

3. Run it with your program in place of `<program> [args...]`.

## Host the server in your own app

See [server.md](../server.md#embedding-the-server-in-your-own-apk).
