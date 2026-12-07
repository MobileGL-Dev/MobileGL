# MobileGL on Linux

How the Linux library plugs into the system (EGL, GLX, glvnd, GBM, presentation, fallback) is in
[platforms.md](../platforms.md#linux). Build it first ([building.md](../building.md#linux)); the
examples below assume a split build installed as in
[Files to install](#files-to-install), with the vendor JSON under `/opt/mobilegl/share`.

## Render on a phone's GPU for a program on a Linux PC

This uses the [out-of-process split](../topology.md#out-of-process-split) over TCP. Client and server
must be built from the same commit.

1. Start a TCP server on the phone: [android-plugin.md](android-plugin.md#render-for-a-program-on-another-machine-tcp-server).
2. On the Linux machine, run any EGL or GLX program against it:

   ```sh
   MOBILEGL_TRANSPORT=spawn MOBILEGL_IPC_CONTROL=tcp://192.168.1.20:40613 MOBILEGL_IPC_TOKEN=<token> MOBILEGL_LOG_FILE_PATH=/tmp/mgl.log __EGL_VENDOR_LIBRARY_FILENAMES=/opt/mobilegl/share/glvnd/egl_vendor.d/50_mobilegl.json eglinfo -B
   ```

   (`eglinfo` and `glxinfo` come with your distribution's GL utilities package.)

The client writes `/tmp/mgl.client.log`; the server's lines are forwarded to `/tmp/mgl.server.log`. A
successful connection logs `MG_Remote client: control=tcp data=stream server=192.168.1.20:40613 ... dial=connect`.

## Give a Linux container on Android GPU acceleration (anland)

The server runs on Android, embedded in the anland app; the container installs the client library as
its system GL vendor. The architecture is in [platforms.md](../platforms.md#the-anland-setup).

1. Build the client library for aarch64 glibc with `MOBILEGL_BUILD_DISAGGREGATED=ON`
   ([building.md](../building.md#linux)).
2. Inside the container, install it as the system GL vendor
   ([below](#use-mobilegl-as-the-systems-gl-vendor)). The example [`client.conf`](#clientconf) there
   already points at the anland server, `unix:@anland-mobilegl`.

The anland app, its container scripts and the compositor patch belong to the anland project.

## Use MobileGL as the system's GL vendor

Every process on the machine then uses MobileGL while a MobileGL server is reachable, and the
distribution's driver otherwise ([platforms.md](../platforms.md#mobilegl-as-the-systems-gl-vendor)).
Use this only with a `client.conf` that connects to a running server.

### Files to install

Copy each library to a new file and rename it into place; never overwrite a `.so` that running
processes have mapped.

| Path | Contents |
|---|---|
| `/opt/mobilegl/lib/libMobileGL.so` | the library |
| `/opt/mobilegl/lib/libEGL.so.1`, `libGL.so.1` (and the unversioned names) | optional symlinks to `libMobileGL.so`, for programs started with `LD_LIBRARY_PATH=/opt/mobilegl/lib` |
| `/usr/share/glvnd/egl_vendor.d/10_mobilegl.json` | EGL vendor, sorted ahead of the distribution's `50_*.json` |
| `/opt/mobilegl/share/glvnd/egl_vendor.d/50_mobilegl.json` | the same JSON, for forcing MobileGL per process with `__EGL_VENDOR_LIBRARY_FILENAMES` |
| `<libdir>/libGLX_mobilegl.so.0` | symlink to `/opt/mobilegl/lib/libMobileGL.so`; `<libdir>` is the system library directory (`/usr/lib` on Arch, `/usr/lib/<triplet>` on Debian/Ubuntu) |
| `/etc/mobilegl/client.conf` | client settings (below) |
| `/etc/mobilegl/backend` | optional: one line, `DirectGLES` or `DirectVulkan` |
| `<gbm backend dir>/mobilegl_gbm.so` | GBM backend; the directory libgbm searches (`/usr/lib/gbm` on Arch; `GBM_BACKENDS_PATH` overrides it) |
| `/etc/environment.d/10-mobilegl.conf` and `/etc/profile.d/mobilegl.sh` | `__GLX_VENDOR_LIBRARY_NAME=mobilegl` and `GBM_BACKEND=mobilegl` for the systemd user session and login shells |

The vendor JSON (both copies):

```json
{"file_format_version":"1.0.0","ICD":{"library_path":"/opt/mobilegl/lib/libMobileGL.so"}}
```

`/etc/environment.d/10-mobilegl.conf`:

```text
__GLX_VENDOR_LIBRARY_NAME=mobilegl
GBM_BACKEND=mobilegl
```

`/etc/profile.d/mobilegl.sh`:

```sh
export __GLX_VENDOR_LIBRARY_NAME=mobilegl
export GBM_BACKEND=mobilegl
```

### `client.conf`

Every process that loads `libMobileGL.so` reads `/etc/mobilegl/client.conf`. Its format and
precedence are in [configuration.md](../configuration.md#where-settings-come-from). For a server on
an abstract Unix socket:

```text
MOBILEGL_TRANSPORT=spawn
MOBILEGL_IPC_DATA=shm
MOBILEGL_IPC_CONTROL=unix:@anland-mobilegl
```

Other Linux settings (`MOBILEGL_DEVICE_DRM_NODE`, `MOBILEGL_GBM_LIBRARY`, `MOBILEGL_X11_DIAL`) are in
[configuration.md](../configuration.md#linux-desktop).

### Check that it works

```sh
eglinfo -B
```

```sh
glxinfo -B
```

The renderer line names `Espryt (MobileGL Core)` or `Magma (MobileGL Core)` while the server is up,
and the distribution's driver while it is down. To see the fallback without stopping the server,
point one process at an endpoint nobody listens on:

```sh
sed 's|^MOBILEGL_IPC_CONTROL=.*|MOBILEGL_IPC_CONTROL=unix:@nobody|' /etc/mobilegl/client.conf > /tmp/down.conf
```

```sh
MOBILEGL_CONFIG_FILE=/tmp/down.conf eglinfo -B
```

## Run a shared server on Linux

A Linux server is offscreen; its arguments and environment rules are in
[server.md](../server.md#the-server-executable). Over TCP, reachable from other machines:

```sh
env -u MOBILEGL_TRANSPORT MOBILEGL_IPC_DIAL=no MOBILEGL_IPC_TOKEN=<16+ byte secret> ./libMobileGLServer.so tcp://0.0.0.0:40613 --serve
```

## Run a program on the desktop's own driver

This runs MobileGL in-process on the desktop's own GLES or Vulkan driver. It is experimental
([platforms.md](../platforms.md#on-a-desktops-own-driver)); prefer Magma for EGL programs.

EGL programs, through glvnd:

```sh
MOBILEGL_BACKEND_TYPE=DirectVulkan MOBILEGL_LOG_FILE_PATH=/tmp/mgl.log __EGL_VENDOR_LIBRARY_FILENAMES=/opt/mobilegl/share/glvnd/egl_vendor.d/50_mobilegl.json eglinfo -B
```

GLX programs (with `libGLX_mobilegl.so.0` installed as above):

```sh
MOBILEGL_BACKEND_TYPE=DirectVulkan __GLX_VENDOR_LIBRARY_NAME=mobilegl glxinfo -B
```

Without glvnd, start the program with `LD_LIBRARY_PATH` pointing at the build directory, so its
`libEGL.so.1`/`libGL.so.1` resolve to MobileGL's symlinks.
