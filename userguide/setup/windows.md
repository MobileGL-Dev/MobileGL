# Run a Windows OpenGL program through MobileGL

MobileGL replaces a program's `opengl32.dll` (a WGL drop-in), for example to run Minecraft through
GLFW/LWJGL on MobileGL or to compare its backends on desktop hardware. How the drop-in works:
[platforms.md](../platforms.md#windows). Only the in-process topologies are available on Windows
([topology.md](../topology.md#platform-support)).

## You need

- The build from [building.md](../building.md#windows) (see its build status note).
- For Magma: your GPU vendor's Vulkan driver.
- For Espryt: `libEGL.dll`, `libGLESv2.dll` and `d3dcompiler_47.dll` from one x64 ANGLE build.

## Steps

1. Copy `opengl32.dll` from the build into the directory of the executable that creates the GL
   context:

   | Program | Where `opengl32.dll` goes |
   |---|---|
   | A native `.exe` | next to the `.exe` |
   | A Java program (Minecraft) | next to the `java.exe` / `javaw.exe` that runs it, in the runtime's `bin` directory. Use a private copy of the Java runtime so other programs are not affected. |

   For Espryt, put the three ANGLE DLLs in the same directory.
2. Set the settings ([configuration.md](../configuration.md)) in the shell that starts the program,
   or in your launcher's environment settings. Set a log file, because MobileGL does not log to the
   console on Windows:

   ```powershell
   $env:MOBILEGL_BACKEND_TYPE = "DirectVulkan"
   ```

   ```powershell
   $env:MOBILEGL_LOG_FILE_PATH = "$PWD\mobilegl.log"
   ```

3. Start the program.

## Check that it works

- The program reports `GL_RENDERER` = `Magma (MobileGL Core) (...)` or `Espryt (MobileGL Core) (...)`.
  In Minecraft, look at the F3 screen.
- The log file exists and contains `Config: Active backend type set to DirectVulkan`.
- For Espryt, the log has `Loaded GL backend library: libGLESv2.dll` / `libEGL.dll`.
- `tools/wgl-smoke/` has two small test programs (a hand-written WGL bootstrap and a GLFW one) that
  render a triangle and check it with `glReadPixels`. Exit code 0 means pass. Build instructions are
  in `tools/wgl-smoke/README.md`.
- `tools/cts/scripts/wgl_glcts_pipeline.py` runs the Khronos OpenGL conformance suites against the
  drop-in. Its preflight checks that the suite really loaded MobileGL.

If the program still reports your GPU vendor's renderer, see
[troubleshooting.md](../troubleshooting.md#mobilegl-is-not-used-at-all).
