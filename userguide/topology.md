# Topologies: where the backend runs

MobileGL has two halves. The **frontend** (GL state tracking, shader translation) always runs in the
application. The **backend** (Espryt or Magma, the part that talks to the driver) can run in three
places. `MOBILEGL_TRANSPORT` picks one:

| Topology | `MOBILEGL_TRANSPORT` | Where the backend runs | Needs a split build |
|---|---|---|---|
| [Monolith](#monolith) | `monolith` (default) | on the application's GL thread | No |
| [In-process split](#in-process-split) | `inproc` | on a second thread of the application's process | Yes |
| [Out-of-process split](#out-of-process-split) | `spawn` | in a separate server process, on this machine or another | Yes |

Monolith and in-process split have the same shape: MobileGL is a library inside the application's
process, it draws into the application's own window, and nothing else needs to run. Anywhere one of
them works, the other works too, given a split build. They differ only in which thread runs the
backend, which affects performance, not where MobileGL can be used. Out-of-process split is the one
that changes the setup: it needs a server.

## Split builds

A *split build* is a library built with `MOBILEGL_BUILD_DISAGGREGATED=ON`
([building.md](building.md#cmake-options)). Only a split build has `inproc` and `spawn`. In a build
without the split layer, `MOBILEGL_TRANSPORT` is silently ignored and everything runs monolith.

| Build | Split layer |
|---|---|
| Direct CMake (Linux, Android, macOS, Windows) | yes by default |
| Plugin APK ([setup/android-plugin.md](setup/android-plugin.md)) | yes by default |
| Copy embedded in FCL ([setup/android-fcl.md](setup/android-fcl.md)) | no |

## Monolith

The frontend and the backend run on the application's GL thread. This is the default and the
simplest setup, and it works in every build.

## In-process split

The frontend runs on the application's GL thread and the backend runs on a second thread of the same
process, fed through a ring buffer. On a CPU-bound application (Minecraft, for example) this can raise
the frame rate; it costs up to one extra frame of latency.

The log confirms it:

```text
Config: MOBILEGL_TRANSPORT=inproc - the MGPipe record stream crosses a real ring to an apply thread
```

## Out-of-process split

The backend runs in a separate server process ([server.md](server.md)). The client sends GL commands
to it and gets frames back. This adds a process boundary and a socket for every frame. Over TCP,
every GL object creation, query and readback waits for a network round trip; expect loading-heavy
programs to be slow over Wi-Fi. It exists for sharing one GPU-owning
server between processes, sandboxes or machines: a phone rendering for a Linux PC, a Linux container
on Android using the Android GPU drivers, or programs that are not allowed to open the GPU
themselves.

### Which server the client uses

With `MOBILEGL_TRANSPORT=spawn`, `MOBILEGL_IPC_CONTROL` says which server:

| `MOBILEGL_IPC_CONTROL` | Server | Data plane |
|---|---|---|
| unset / `fork` | The client starts its own `libMobileGLServer.so`, found next to `libMobileGL.so` or at `MOBILEGL_IPC_SERVER_PATH` | shared memory |
| `unix:/path` or `unix:@name` | A running server on a Unix socket (`@` is an abstract socket) | shared memory |
| `tcp://host:port` | A running server over TCP, on this machine or another | stream |
| `fd:<control>,<aux>` | A socket pair handed over by the plugin's broker ([server.md](server.md#programs-outside-the-plugin-on-the-same-device)) | shared memory |

`MOBILEGL_IPC_DATA` overrides the data plane, within what the connection allows
([configuration.md](configuration.md#transport-split-builds-only)).

Client and server must come from the same source revision. A different wire layout is refused; a
compatible wire from a different build logs a `compatible wire with different build` warning. Build
both ends from one commit.

The client picks the backend for its session with its own `MOBILEGL_BACKEND_TYPE`. A server can pin
one backend and refuse the other ([server.md](server.md#backend-selection)).

### Windows and surfaces

A window surface has to be presented by someone. There are two ways, selected with
`MOBILEGL_IPC_SURFACE`:

| `MOBILEGL_IPC_SURFACE` | Who presents | Works when |
|---|---|---|
| `offscreen` (default) | The server renders into shared images; the client presents them in its own window | The client's window system can take the images: Linux Wayland and X11 ([platforms.md](platforms.md#presentation-on-linux)), and pbuffer (offscreen) surfaces everywhere |
| `server` | The server draws into a window **it** owns; the client's window handle is ignored | The server has a display: the plugin's on-screen server, or an app that embeds a windowed server ([server.md](server.md)) |

On Android, a client's window cannot be handed to another process, and a server rejects an Android
window surface in `offscreen` mode. So a windowed Android application (a launcher's Minecraft, for example)
can render out of process only with `MOBILEGL_IPC_SURFACE=server` and a server that has a window.
Without that, creating the window surface fails
([troubleshooting.md](troubleshooting.md#out-of-process-rendering-on-android)). This is a property of
Android, not a missing feature.

A session's first surface decides its kind: if it is a pbuffer, the session is offscreen, and a later
server-window surface is refused (`SurfaceModeMismatch`). The application must create its window
surface first.

### Losing the server

When the server dies or its window goes away, the client's session is lost. With the default
`MOBILEGL_IPC_RECOVER=1`, the application's next context or surface creation starts a fresh session;
contexts from before the loss stay lost.

## Which topology to use

- To run one application as fast as possible: monolith, or in-process split if the application is
  CPU-bound and you have a split build. Compare the frame rate; there is no universal answer.
- To render for another process, a container or another machine: out-of-process split.

## Platform support

| Platform | Monolith | In-process split | Out-of-process split | Server |
|---|---|---|---|---|
| Android, copy embedded in FCL | yes | no (built without the split layer) | no | no |
| Android, plugin APK | yes | yes | yes | yes, offscreen or on-screen |
| Linux (glibc) | yes; on a desktop's own driver experimental ([setup/linux.md](setup/linux.md#run-a-program-on-the-desktops-own-driver)) | the same as monolith | yes | yes, offscreen only |
| Windows (WGL) | yes, but see the build note in [building.md](building.md#windows) | builds by default, not verified | no: no server executable is built for Windows | no |
| macOS | the code exists (CGL and NSOpenGL frontends); not covered by CI and not verified for this guide | | | |
