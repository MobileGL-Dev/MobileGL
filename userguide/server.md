# The MobileGL server

In the [out-of-process split](topology.md#out-of-process-split), the backend runs in a server process.
A server comes in three forms:

| Form | Where | Display |
|---|---|---|
| [`libMobileGLServer.so`](#the-server-executable), started by a client (`fork`) or by you | Linux, Android | offscreen only |
| [The plugin's render server](#the-plugins-render-server) | Android, inside the plugin APK | offscreen, or on-screen with **On-screen window** |
| [A server embedded in your own APK](#embedding-the-server-in-your-own-apk) | Android | offscreen, or windowed |

A server needs a split build of the same commit as its clients ([topology.md](topology.md#which-server-the-client-uses)).

## Environment rules

These apply to every form:

- The server's environment needs `MOBILEGL_IPC_DIAL=no`. It stops the server from acting as a client
  itself.
- The server must not inherit `MOBILEGL_TRANSPORT`, `MOBILEGL_IPC_SERVER_PATH`, `MOBILEGL_IPC_RING_MB`
  or `MOBILEGL_IPC_STAGE_MB`. It refuses to start otherwise (exit codes in
  [troubleshooting.md](troubleshooting.md#the-server-does-not-start)).
- Settings reach a server only through its own environment, and backend settings belong there
  ([configuration.md](configuration.md#where-settings-come-from)).

## Endpoints and tokens

A server listens on one endpoint: `tcp://host:port`, `@name` (abstract Unix socket) or a file path
(a Unix socket). Clients reach it with `MOBILEGL_IPC_CONTROL=tcp://...` or `unix:...`.

Clients present a token as `MOBILEGL_IPC_TOKEN`; client and server must agree. A server listening on a
non-loopback TCP address (`0.0.0.0` counts) requires a token of at least 16 bytes. Without a token,
listen on `tcp://127.0.0.1:<port>`.

## Backend selection

The client's `MOBILEGL_BACKEND_TYPE` decides the backend for its session. A server started with
`MOBILEGL_BACKEND_TYPE` in its environment is pinned: it refuses clients that ask for the other
backend. The plugin's on-screen server keeps the first session's backend for its whole process
lifetime; to switch, stop the server and start it again.

## The server executable

`libMobileGLServer.so` is an executable with a library name, because the library directory is the only
place in an APK from which Android lets an app run executables. With `MOBILEGL_IPC_CONTROL=fork` (the
default for `spawn`), a client starts it itself. To run a shared server, start it yourself:

```sh
env -u MOBILEGL_TRANSPORT MOBILEGL_IPC_DIAL=no ./libMobileGLServer.so @mobilegl --serve --max-sessions 16
```

Arguments:

| Argument | Meaning |
|---|---|
| `<endpoint>` (or `MOBILEGL_IPC_ENDPOINT`) | Where to listen |
| `--serve` | Keep accepting sessions. Without it, the process serves one session and exits. |
| `--max-sessions <1-64>` | Unix sockets with `--serve` only, default 1. Each session gets its own forked process and backend. |

The server prints `MG_Remote server: pid=<pid> listening on <endpoint>` when it is ready.

A Linux server is offscreen: it has no display of its own, so clients present their windows
themselves ([topology.md](topology.md#windows-and-surfaces)), and `MOBILEGL_IPC_SURFACE=server` is
refused.

## The plugin's render server

The plugin APK ([setup/android-plugin.md](setup/android-plugin.md)) starts a server from its
**Render Server** tab:

| Mode | Component | Process | What it is for |
|---|---|---|---|
| Offscreen (default) | `MobileGLServerService` (foreground service) running `libMobileGLServer.so <endpoint> --serve` | `:mglsrv` | Remote clients over TCP, offscreen (pbuffer) programs, same-device programs through the broker |
| On-screen (tick **On-screen window**) | `MobileGLDisplayActivity`, a full-screen Activity with an in-process server | `:mglwin` | Clients that set `MOBILEGL_IPC_SURFACE=server`: their window surface is drawn into this Activity |

Fields:

| Field | Default | Notes |
|---|---|---|
| Listen endpoint | `tcp://0.0.0.0:40613` | An endpoint as above. Relative file paths resolve against the app's files directory. |
| Auth token | empty | See [Endpoints and tokens](#endpoints-and-tokens). **Generate token** makes a random one. |
| Extra env | empty | `KEY=VALUE;KEY` list for the server process (`KEY` alone unsets). For example `MOBILEGL_BACKEND_TYPE=DirectVulkan` pins the server's backend. |

Only one server runs at a time: starting one stops the other. The plugin flavor does not export these
components, so other apps and `adb` cannot start them by component name; use the screen. The
on-screen server keeps its first configuration for the life of its process.

The on-screen display window only shows frames. It has no input handling: touch and keys go to
whichever window has focus. It must be visible when a client creates its window surface. If it goes
away while a client renders into it, that session ends with a device loss; the server keeps
listening, and the next session renders when the window is back. It draws each client's frames at the
size the client asks for, letterboxed to the screen.

A known open issue: each on-screen run logs `MG_Remote server: shared image 1 could not be sent on the
aux socket (rc=3)`. Rendering continues.

### Programs outside the plugin on the same device

Android does not let another app (Termux, an `adb shell` program) connect to the plugin's sockets
directly. The plugin ships a broker for this: a helper class, run with `app_process` under the
program's own user, asks the plugin for a connected socket pair and then starts the program with
`MOBILEGL_TRANSPORT=spawn`, `MOBILEGL_IPC_CONTROL=fd:<control>,<aux>` and `MOBILEGL_IPC_DATA=shm`
already set. It needs the offscreen server with a token of at least 16 bytes, so the program renders
offscreen. Steps are in [setup/android-plugin.md](setup/android-plugin.md#run-a-termux-or-adb-shell-program-on-the-plugins-server).

Helper options:

| Option | Meaning |
|---|---|
| `--server <package>` | The plugin to ask (default: the APK the helper was loaded from) |
| `--timeout-ms <n>` | How long to wait (default 10000) |
| `--keep-affinity` | Do not keep the program off the server's reserved CPU core |

The token can also come from a file named by `MOBILEGL_IPC_TOKEN_FILE`; never put it on the command
line.

## Embedding the server in your own APK

An app can host the server itself instead of using the plugin. The C interface is
`MobileGL/MG_Remote/Server/EmbeddedServer.h` (plain C types, also reachable through `dlsym`); the
library must be a split build.

1. Before loading `libMobileGL.so`, set `MOBILEGL_IPC_ROLE=server` and `MOBILEGL_IPC_DIAL=no`, and
   unset the variables listed in [Environment rules](#environment-rules). Running the server in its
   own process keeps a GPU fault away from your UI.
2. For a windowed server, call `mobilegl_server_display_install_android(callback, user)`, then
   `mobilegl_server_display_attach_android(window, width, height)` with the `ANativeWindow` of your
   `Surface`, and `mobilegl_server_display_detach(timeout_ms)` when the surface is destroyed.
3. Call `mobilegl_server_serve_inprocess("<endpoint>")` on a thread of its own (it blocks). Stop it
   with `mobilegl_server_stop_inprocess()`, then `mobilegl_server_display_uninstall(timeout_ms)`.

`MOBILEGL_IPC_INPROC_MAX_SESSIONS` sets how many sessions an embedded Unix-socket server takes at once
(default 16, at most 256). Clients connect with `MOBILEGL_TRANSPORT=spawn`,
`MOBILEGL_IPC_CONTROL=unix:@<name>` (or `tcp://...`) and, for a windowed server,
`MOBILEGL_IPC_SURFACE=server`. For more offscreen clients at the same time, package
`libMobileGLServer.so` and run it as `libMobileGLServer.so @<name> --serve --max-sessions <1-64>` from
your own service. `MobileGLServerService.java` and `ServerEnvironment.java` in `android-plugin/` are
working examples. The anland setup uses exactly this interface
([setup/linux.md](setup/linux.md#give-a-linux-container-on-android-gpu-acceleration-anland)).

## Logs

Where each server writes its log: [troubleshooting.md](troubleshooting.md#logs).
