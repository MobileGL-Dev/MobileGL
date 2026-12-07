# Run Minecraft on macOS through MobileGL

MobileGL is injected into the game with `DYLD_INSERT_LIBRARIES` and runs on Magma over MoltenVK. How
this works: [platforms.md](../platforms.md#macos). This setup is not covered by CI.

## You need

- `libMobileGL.dylib`, built as in [building.md](../building.md#macos).
- The Vulkan loader and MoltenVK. With Homebrew, the MoltenVK ICD is usually
  `/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json`.

## Steps

1. In a launcher such as PrismLauncher, keep the stock LWJGL/GLFW natives and set this wrapper
   command in the instance settings:

   ```sh
   env DYLD_INSERT_LIBRARIES=/absolute/path/to/MobileGL/build-macos/libMobileGL.dylib MOBILEGL_BACKEND_TYPE=DirectVulkan VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json
   ```

2. Add `-XstartOnFirstThread` to the JVM arguments.
3. Start the game.

## Check that it works

The F3 screen shows `Magma (MobileGL Core)` and the `Direct (Vulkan)` backend.
