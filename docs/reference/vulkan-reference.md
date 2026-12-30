# Vulkan 1.x 3D API Reference for Nirqoba (`1.175-beta`)

This reference documents Nirqoba's hardware-accelerated Vulkan 1.x 3D foundation across [lib/vulkan/](../lib/vulkan/), [lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba), and [lib/std/math3d.nrqba](../lib/std/math3d.nrqba). All `@repr(C)` structures, calling conventions, dynamic loaders, and camera math target Windows x64 (`x86_64-pc-windows-msvc`).

> **Companion Guides:**
> - Win32 windowing, timing, GDI, & surface reference: [win32-api-reference.md](win32-api-reference.md)
> - End-to-end 2D Win32 guide: [win32-game-engine.md](win32-game-engine.md)
> - Verified live 3D fixture: [tests/integration/projects/win32_vulkan_3d/src/main.nrqba](../tests/integration/projects/win32_vulkan_3d/src/main.nrqba)

---

## 1. Prerequisites, Project Setup & Linking

### 1.1 Manifest Dependencies (`Nirqoba.toml`)

[lib/vulkan/Nirqoba.toml](../lib/vulkan/Nirqoba.toml) configures the `vulkan` library package and automatically links `vulkan-1`:

```toml
[package]
name = "vulkan"
version = "0.996.0"

[lib]
name = "vulkan"
path = "loader.nrqba"

[build]
link_libs = ["vulkan-1"]
```

In a Vulkan desktop application, depend on both `win32` and `vulkan` in your project's `Nirqoba.toml`:

```toml
[package]
name = "my_vulkan_3d"
version = "0.1.0"

[bin]
name = "my_vulkan_3d"
path = "src/main.nrqba"

[dependencies]
win32 = { path = "../path/to/lib/win32" }
vulkan = { path = "../path/to/lib/vulkan" }
```

### 1.2 Automatic Linker Discovery (SDK Optional)

During native linking (`CompilationPipeline.cpp`), Nirqoba resolves `vulkan-1.lib` automatically in this order:
1. `%VULKAN_SDK%\Lib` (when the LunarG Vulkan SDK environment variable is set).
2. The bundled import library shipped in `lib/vulkan/vulkan-1.lib` (generated from [lib/vulkan/vulkan-1.def](../lib/vulkan/vulkan-1.def)), discovered relative to the compiler executable (`<exe_dir>/../lib/vulkan`, etc.).

This means **no Vulkan SDK installation is required to compile and link** Vulkan programs in Nirqoba. At runtime on Windows, a Vulkan 1.0+ ICD driver providing `vulkan-1.dll` must be present.

### 1.3 Module Imports & Resolution

Compiler search paths automatically include `lib/std/`, `lib/std/collections/`, `lib/win32/`, and `lib/vulkan/` (as well as `<exe_dir>/../lib/` in installed packages). Because `lib/win32/types.nrqba` and `lib/vulkan/types.nrqba` both end in `types.nrqba`, use Nirqoba's namespaced `<dir>_<stem>` import names:

| Import Statement | Resolved File | Role |
|---|---|---|
| `import vulkan_types;` | [lib/vulkan/types.nrqba](../lib/vulkan/types.nrqba) | Vulkan 1.x handles, constants, 51 documented `@repr(C)` structs (the module declares additional structs not repeated in this guide) |
| `import vulkan;` | [lib/vulkan/loader.nrqba](../lib/vulkan/loader.nrqba) | `PFN_*` typedefs, `VulkanGlobal`, `VulkanInstance`, `VulkanDevice` |
| `import win32_vulkan;` | [lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba) | `VK_KHR_win32_surface` struct, loader, `create_win32_surface` |
| `import swapchain;` | [lib/vulkan/swapchain.nrqba](../lib/vulkan/swapchain.nrqba) | Surface format negotiation, `Swapchain`, image views |
| `import pipeline;` | [lib/vulkan/pipeline.nrqba](../lib/vulkan/pipeline.nrqba) | SPIR-V `.spv` loader, render pass, `GraphicsPipeline`, framebuffers |
| `import math3d;` | [lib/std/math3d.nrqba](../lib/std/math3d.nrqba) | `@repr(C)` `Vec3`, `Vec4`, `Mat4`, Vulkan clip-space camera matrices |

You may also bind local project modules with `import "path/to/mod" as alias;` to avoid stem collisions.

---

## 2. Architecture & FFI Ownership Rules

1. **Three-tier dynamic dispatch:** Only `vkGetInstanceProcAddr` and `vkGetDeviceProcAddr` are statically linked (`extern "C" __stdcall`) against `vulkan-1.lib`. Every other entry point is resolved dynamically into:
   - `vulkan.VulkanGlobal`: pre-instance (`vkCreateInstance`).
   - `vulkan.VulkanInstance`: instance and physical-device entry points (`vkGetInstanceProcAddr`).
   - `vulkan.VulkanDevice`: device, queue, swapchain, pipeline, command-buffer, dynamic-rendering, and sync entry points (`vkGetDeviceProcAddr`, with core-then-`KHR` fallback for dynamic rendering).
2. **Unowned opaque FFI handles:** All Vulkan handles (`VkInstance`, `VkDevice`, `VkSwapchainKHR`, etc.) alias `ptr void` (8 bytes on x64). CDMM never attempts `memory.deallocate` on them, so teardown is explicit in reverse creation order.
3. **Local `@Nullable` variables:** Whenever a Vulkan handle variable starts as `nullptr` before being populated via an out-pointer, mark it `@Nullable`:
   ```nirqoba
   @Nullable var vulkan_types.VkInstance raw_inst = nullptr;
   let vulkan_types.VkResult res = vk_global.create_instance(&inst_info, &raw_inst);
   ```
4. **Invoking cached `PFN_*` function pointers:** When calling a raw `PFN_*` field stored inside a class or struct (such as `vk_dev.pfn_cmd_draw`), copy the function pointer into a local `let` binding before calling it:
   ```nirqoba
   let vulkan.PFN_vkCmdDraw fn_draw = vk_dev.pfn_cmd_draw;
   fn_draw(cmd_buf, 3 as uint32, 1 as uint32, 0 as uint32, 0 as uint32);
   ```

---

## 3. Module `vulkan_types` ([lib/vulkan/types.nrqba](../lib/vulkan/types.nrqba))

### 3.1 Core Aliases, Version Macro & Status Constants

- **Scalar & string aliases:** `VkResult` (`int32`), `VkBool32` (`uint32`), `VkFlags` (`uint32`), `VkDeviceSize` (`uint64`), `VkStructureType` (`int32`), `CStr` (`ptr byte`).\n- **Dynamic-rendering / format aliases:** `VkFormat`, `VkImageLayout`, `VkAttachmentLoadOp`, `VkAttachmentStoreOp`, `VkResolveModeFlagBits` (`int32`), `VkRenderingFlags` (`VkFlags`), `VkSampleCountFlagBits` (`VkFlags`).
- **Opaque handles (all `ptr void`, 8 bytes):** `VkInstance`, `VkPhysicalDevice`, `VkDevice`, `VkQueue`, `VkCommandBuffer`, `VkSurfaceKHR`, `VkSwapchainKHR`, `VkImage`, `VkImageView`, `VkShaderModule`, `VkPipelineLayout`, `VkRenderPass`, `VkPipeline`, `VkPipelineCache`, `VkFramebuffer`, `VkCommandPool`, `VkSemaphore`, `VkFence`, `VkBuffer`, `VkDeviceMemory`.
- **Result & sentinel constants:**
  - `VK_SUCCESS = 0`, `VK_NOT_READY = 1`, `VK_TIMEOUT = 2`, `VK_SUBOPTIMAL_KHR = 1000001003`, `VK_ERROR_OUT_OF_DATE_KHR = -1000001004` (`int32`)
  - `VK_FALSE = 0`, `VK_TRUE = 1` (`uint32`)
  - `VK_WAIT_INFINITE = 0xFFFFFFFFFFFFFFFF` (`uint64`)
- **API version helper:** `vulkan_types.vk_make_api_version(uint32 variant, uint32 major, uint32 minor, uint32 patch) -> uint32` (`vk_make_api_version(0 as uint32, 1 as uint32, 0 as uint32, 0 as uint32)` for Vulkan 1.0).

### 3.2 Structure Types & Pipeline Constants

- **`VK_STRUCTURE_TYPE_*` (`int32`):** `VK_STRUCTURE_TYPE_APPLICATION_INFO` (`0`), `INSTANCE_CREATE_INFO` (`1`), `DEVICE_QUEUE_CREATE_INFO` (`2`), `DEVICE_CREATE_INFO` (`3`), `SUBMIT_INFO` (`4`), `FENCE_CREATE_INFO` (`8`), `SEMAPHORE_CREATE_INFO` (`9`), `IMAGE_VIEW_CREATE_INFO` (`15`), `SHADER_MODULE_CREATE_INFO` (`16`), `PIPELINE_SHADER_STAGE_CREATE_INFO` (`18`), `PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO` (`19`), `PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO` (`20`), `PIPELINE_VIEWPORT_STATE_CREATE_INFO` (`22`), `PIPELINE_RASTERIZATION_STATE_CREATE_INFO` (`23`), `PIPELINE_MULTISAMPLE_STATE_CREATE_INFO` (`24`), `PIPELINE_COLOR_BLEND_STATE_CREATE_INFO` (`26`), `PIPELINE_DYNAMIC_STATE_CREATE_INFO` (`27`), `GRAPHICS_PIPELINE_CREATE_INFO` (`28`), `PIPELINE_LAYOUT_CREATE_INFO` (`30`), `FRAMEBUFFER_CREATE_INFO` (`37`), `RENDER_PASS_CREATE_INFO` (`38`), `COMMAND_POOL_CREATE_INFO` (`39`), `COMMAND_BUFFER_ALLOCATE_INFO` (`40`), `COMMAND_BUFFER_BEGIN_INFO` (`42`), `RENDER_PASS_BEGIN_INFO` (`43`), `SWAPCHAIN_CREATE_INFO_KHR` (`1000001000`), `PRESENT_INFO_KHR` (`1000001001`), `WIN32_SURFACE_CREATE_INFO_KHR` (`1000009000`).
- **Formats, present modes, layouts & flags:**
  - `VK_FORMAT_B8G8R8A8_UNORM = 44`, `VK_FORMAT_B8G8R8A8_SRGB = 50`, `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR = 0`.
  - `VK_PRESENT_MODE_IMMEDIATE_KHR = 0`, `VK_PRESENT_MODE_MAILBOX_KHR = 1`, `VK_PRESENT_MODE_FIFO_KHR = 2`.
  - `VK_QUEUE_GRAPHICS_BIT = 0x01`, `VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT = 0x10`, `VK_SHARING_MODE_EXCLUSIVE = 0`, `VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR = 0x01`, `VK_IMAGE_VIEW_TYPE_2D = 1`, `VK_COMPONENT_SWIZZLE_IDENTITY = 0`, `VK_IMAGE_ASPECT_COLOR_BIT = 0x01`, `VK_SAMPLE_COUNT_1_BIT = 0x01`.
  - `VK_ATTACHMENT_LOAD_OP_LOAD/CLEAR/DONT_CARE` (`0/1/2`), `VK_ATTACHMENT_STORE_OP_STORE/DONT_CARE` (`0/1`), `VK_IMAGE_LAYOUT_UNDEFINED = 0`, `VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL = 2`, `VK_IMAGE_LAYOUT_PRESENT_SRC_KHR = 1000001002`.
  - `VK_PIPELINE_BIND_POINT_GRAPHICS = 0`, `VK_SUBPASS_EXTERNAL = 0xFFFFFFFF`, `VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT = 0x00000400`, `VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT = 0x00000100`.
  - `VK_SHADER_STAGE_VERTEX_BIT = 0x01`, `VK_SHADER_STAGE_FRAGMENT_BIT = 0x10`, `VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST = 3`, `VK_POLYGON_MODE_FILL = 0`, `VK_CULL_MODE_NONE = 0`, `VK_CULL_MODE_BACK_BIT = 2`, `VK_FRONT_FACE_COUNTER_CLOCKWISE = 0`, `VK_FRONT_FACE_CLOCKWISE = 1`, `VK_LOGIC_OP_COPY = 3`, `VK_BLEND_FACTOR_ZERO = 0`, `VK_BLEND_FACTOR_ONE = 1`, `VK_BLEND_OP_ADD = 0`, `VK_COLOR_COMPONENT_ALL = 0x0F`, `VK_DYNAMIC_STATE_VIEWPORT = 0`, `VK_DYNAMIC_STATE_SCISSOR = 1`.
  - `VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT = 0x02`, `VK_COMMAND_BUFFER_LEVEL_PRIMARY = 0`, `VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT = 0x01`, `VK_SUBPASS_CONTENTS_INLINE = 0`, `VK_FENCE_CREATE_SIGNALED_BIT = 0x01`.
  - **Dynamic rendering (`VK_KHR_dynamic_rendering` / Vulkan 1.3):** `VK_API_VERSION_1_3 = 4206592`, `VK_KHR_DYNAMIC_RENDERING_SPEC_VERSION = 1`, `VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME = "VK_KHR_dynamic_rendering"`.
  - **Dynamic rendering sTypes (`int32`):** `VK_STRUCTURE_TYPE_RENDERING_INFO` (`1000044000`), `RENDERING_ATTACHMENT_INFO` (`1000044001`), `PIPELINE_RENDERING_CREATE_INFO` (`1000044002`), `PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES` (`1000044003`), `COMMAND_BUFFER_INHERITANCE_RENDERING_INFO` (`1000044004`), each with an identical `_KHR` alias.
  - **Dynamic rendering flags (`uint32`):** `VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT = 0x01`, `VK_RENDERING_SUSPENDING_BIT = 0x02`, `VK_RENDERING_RESUMING_BIT = 0x04`, with `_KHR` aliases.
  - **Resolve modes (`int32`):** `VK_RESOLVE_MODE_NONE = 0`, `SAMPLE_ZERO_BIT = 0x01`, `AVERAGE_BIT = 0x02`, `MIN_BIT = 0x04`, `MAX_BIT = 0x08`, with `_KHR` aliases.
  - **Dynamic rendering layouts/constants:** `VK_ATTACHMENT_STORE_OP_NONE = 1000301000` (distinct from `DONT_CARE`, with `_KHR`/`_QCOM`/`_EXT` aliases), `VK_FORMAT_UNDEFINED = 0`, `VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL = 4`, depth/stencil layouts `1000117000`, `1000117001`, `1000241000`, `1000241001`, `1000241002`, `1000241003`, and `VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL = 1000314000`, `VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL = 1000314001` (with `_KHR` aliases).

### 3.3 Exact x64 `@repr(C)` Struct Layouts (51 Documented Structs)

The 51 structs listed here preserve declaration order and exact x64 C ABI alignment padding (`sizeof(T)` matches C `sizeof(T)` on Windows x64). `lib/vulkan/types.nrqba` contains additional public `@repr(C)` declarations beyond this list. Note: In `VkPipelineShaderStageCreateInfo`, the shader module field is named `shader_module` because `module` is a reserved keyword in Nirqoba.

| Struct | Size (B) | Key Fields |
|---|---|---|
| `VkExtent2D` | 8 | `uint32 width`, `uint32 height` |
| `VkExtent3D` | 12 | `uint32 width`, `uint32 height`, `uint32 depth` |
| `VkOffset2D` | 8 | `int32 x`, `int32 y` |
| `VkRect2D` | 16 | `VkOffset2D offset`, `VkExtent2D extent` |
| `VkViewport` | 24 | `float x, y, width, height, minDepth, maxDepth` |
| `VkApplicationInfo` | 48 | `sType`, `pNext`, `pApplicationName`, `applicationVersion`, `pEngineName`, `engineVersion`, `apiVersion` |
| `VkInstanceCreateInfo` | 64 | `sType`, `pNext`, `flags`, `pApplicationInfo`, `enabledLayerCount`, `ppEnabledLayerNames`, `enabledExtensionCount`, `ppEnabledExtensionNames` |
| `VkQueueFamilyProperties` | 24 | `queueFlags`, `queueCount`, `timestampValidBits`, `minImageTransferGranularity` |
| `VkDeviceQueueCreateInfo` | 40 | `sType`, `pNext`, `flags`, `queueFamilyIndex`, `queueCount`, `pQueuePriorities` |
| `VkDeviceCreateInfo` | 72 | `sType`, `pNext`, `flags`, `queueCreateInfoCount`, `pQueueCreateInfos`, `enabledLayerCount`, `ppEnabledLayerNames`, `enabledExtensionCount`, `ppEnabledExtensionNames`, `pEnabledFeatures` |
| `VkSurfaceCapabilitiesKHR` | 52 | `minImageCount`, `maxImageCount`, `currentExtent`, `minImageExtent`, `maxImageExtent`, `maxImageArrayLayers`, `supportedTransforms`, `currentTransform`, `supportedCompositeAlpha`, `supportedUsageFlags` |
| `VkSurfaceFormatKHR` | 8 | `int32 format`, `int32 colorSpace` |
| `VkSwapchainCreateInfoKHR` | 104 | `sType`, `pNext`, `flags`, `surface`, `minImageCount`, `imageFormat`, `imageColorSpace`, `imageExtent`, `imageArrayLayers`, `imageUsage`, `imageSharingMode`, `queueFamilyIndexCount`, `pQueueFamilyIndices`, `preTransform`, `compositeAlpha`, `presentMode`, `clipped`, `oldSwapchain` |
| `VkComponentMapping` | 16 | `int32 r, g, b, a` |
| `VkImageSubresourceRange` | 20 | `aspectMask`, `baseMipLevel`, `levelCount`, `baseArrayLayer`, `layerCount` |
| `VkImageViewCreateInfo` | 80 | `sType`, `pNext`, `flags`, `image`, `viewType`, `format`, `components`, `subresourceRange` |
| `VkShaderModuleCreateInfo` | 40 | `sType`, `pNext`, `flags`, `codeSize`, `pCode` |
| `VkPipelineShaderStageCreateInfo` | 48 | `sType`, `pNext`, `flags`, `stage`, **`shader_module`**, `pName`, `pSpecializationInfo` |
| `VkVertexInputBindingDescription` | 12 | `binding`, `stride`, `inputRate` |
| `VkVertexInputAttributeDescription` | 16 | `location`, `binding`, `format`, `offset` |
| `VkPipelineVertexInputStateCreateInfo` | 48 | `sType`, `pNext`, `flags`, `vertexBindingDescriptionCount`, `pVertexBindingDescriptions`, `vertexAttributeDescriptionCount`, `pVertexAttributeDescriptions` |
| `VkPipelineInputAssemblyStateCreateInfo` | 32 | `sType`, `pNext`, `flags`, `topology`, `primitiveRestartEnable` |
| `VkPipelineViewportStateCreateInfo` | 48 | `sType`, `pNext`, `flags`, `viewportCount`, `pViewports`, `scissorCount`, `pScissors` |
| `VkPipelineRasterizationStateCreateInfo` | 64 | `sType`, `pNext`, `flags`, `depthClampEnable`, `rasterizerDiscardEnable`, `polygonMode`, `cullMode`, `frontFace`, `depthBiasEnable`, `depthBiasConstantFactor`, `depthBiasClamp`, `depthBiasSlopeFactor`, `lineWidth` |
| `VkPipelineMultisampleStateCreateInfo` | 48 | `sType`, `pNext`, `flags`, `rasterizationSamples`, `sampleShadingEnable`, `minSampleShading`, `pSampleMask`, `alphaToCoverageEnable`, `alphaToOneEnable` |
| `VkPipelineColorBlendAttachmentState` | 32 | `blendEnable`, `srcColorBlendFactor`, `dstColorBlendFactor`, `colorBlendOp`, `srcAlphaBlendFactor`, `dstAlphaBlendFactor`, `alphaBlendOp`, `colorWriteMask` |
| `VkPipelineColorBlendStateCreateInfo` | 56 | `sType`, `pNext`, `flags`, `logicOpEnable`, `logicOp`, `attachmentCount`, `pAttachments`, `float[4] blendConstants` |
| `VkPipelineDynamicStateCreateInfo` | 32 | `sType`, `pNext`, `flags`, `dynamicStateCount`, `pDynamicStates` |
| `VkPushConstantRange` | 12 | `stageFlags`, `offset`, `size` |
| `VkPipelineLayoutCreateInfo` | 48 | `sType`, `pNext`, `flags`, `setLayoutCount`, `pSetLayouts`, `pushConstantRangeCount`, `pPushConstantRanges` |
| `VkGraphicsPipelineCreateInfo` | 144 | `sType`, `pNext`, `flags`, `stageCount`, `pStages`, `pVertexInputState`, `pInputAssemblyState`, `pTessellationState`, `pViewportState`, `pRasterizationState`, `pMultisampleState`, `pDepthStencilState`, `pColorBlendState`, `pDynamicState`, `layout`, `renderPass`, `subpass`, `basePipelineHandle`, `basePipelineIndex` |
| `VkAttachmentDescription` | 36 | `flags`, `format`, `samples`, `loadOp`, `storeOp`, `stencilLoadOp`, `stencilStoreOp`, `initialLayout`, `finalLayout` |
| `VkAttachmentReference` | 8 | `attachment`, `layout` |
| `VkSubpassDescription` | 72 | `flags`, `pipelineBindPoint`, `inputAttachmentCount`, `pInputAttachments`, `colorAttachmentCount`, `pColorAttachments`, `pResolveAttachments`, `pDepthStencilAttachment`, `preserveAttachmentCount`, `pPreserveAttachments` |
| `VkSubpassDependency` | 28 | `srcSubpass`, `dstSubpass`, `srcStageMask`, `dstStageMask`, `srcAccessMask`, `dstAccessMask`, `dependencyFlags` |
| `VkRenderPassCreateInfo` | 64 | `sType`, `pNext`, `flags`, `attachmentCount`, `pAttachments`, `subpassCount`, `pSubpasses`, `dependencyCount`, `pDependencies` |
| `VkFramebufferCreateInfo` | 64 | `sType`, `pNext`, `flags`, `renderPass`, `attachmentCount`, `pAttachments`, `width`, `height`, `layers` |
| `VkCommandPoolCreateInfo` | 24 | `sType`, `pNext`, `flags`, `queueFamilyIndex` |
| `VkCommandBufferAllocateInfo` | 32 | `sType`, `pNext`, `commandPool`, `level`, `commandBufferCount` |
| `VkCommandBufferBeginInfo` | 32 | `sType`, `pNext`, `flags`, `pInheritanceInfo` |
| `VkClearValue` | 16 | `float r, g, b, a` |
| `VkRenderPassBeginInfo` | 64 | `sType`, `pNext`, `renderPass`, `framebuffer`, `renderArea`, `clearValueCount`, `pClearValues` |
| `VkSubmitInfo` | 72 | `sType`, `pNext`, `waitSemaphoreCount`, `pWaitSemaphores`, `pWaitDstStageMask`, `commandBufferCount`, `pCommandBuffers`, `signalSemaphoreCount`, `pSignalSemaphores` |
| `VkPresentInfoKHR` | 64 | `sType`, `pNext`, `waitSemaphoreCount`, `pWaitSemaphores`, `swapchainCount`, `pSwapchains`, `pImageIndices`, `pResults` |
| `VkSemaphoreCreateInfo` | 24 | `sType`, `pNext`, `flags` |
| `VkFenceCreateInfo` | 24 | `sType`, `pNext`, `flags` |
| `VkRenderingAttachmentInfo` | 72 | `sType`, `pNext`, `imageView`, `imageLayout`, `resolveMode`, `resolveImageView`, `resolveImageLayout`, `loadOp`, `storeOp`, `clearValue` |
| `VkRenderingInfo` | 72 | `sType`, `pNext`, `flags`, `renderArea`, `layerCount`, `viewMask`, `colorAttachmentCount`, `pColorAttachments`, `pDepthAttachment`, `pStencilAttachment` |
| `VkPipelineRenderingCreateInfo` | 40 | `sType`, `pNext`, `viewMask`, `colorAttachmentCount`, `pColorAttachmentFormats`, `depthAttachmentFormat`, `stencilAttachmentFormat` |
| `VkPhysicalDeviceDynamicRenderingFeatures` | 24 | `sType`, `pNext`, `dynamicRendering` |
| `VkCommandBufferInheritanceRenderingInfo` | 56 | `sType`, `pNext`, `flags`, `viewMask`, `colorAttachmentCount`, `pColorAttachmentFormats`, `depthAttachmentFormat`, `stencilAttachmentFormat`, `rasterizationSamples` |

---

## 3.4 Dynamic Rendering Declaration vs Runtime Validation

- **Declarations (compile-time):** the five structures, aliases, constants,
  flags, resolve modes and layouts above are exact x64 C ABI declarations
  copied from Khronos `vulkan_core.h`. The
  `vulkan_dynamic_rendering_bindings` integration fixture asserts sizes,
  alignments, field offsets and constant values with `static_assert` and
  runtime byte-layout probes. It validates declarations only and always runs.
- **Runtime validation (separate):** the
  `vulkan_dynamic_rendering_runtime` project fixture creates a headless
  device against an installed ICD and probes the core and `KHR` entry points;
  it is marked `requires_vulkan` and is skipped when no ICD is present. It
  validates loader/dispatch wiring, not a rendered frame. No Vulkan SDK,
  headers or validation layers are required to compile and link, and the
  validated machine had no validation layers installed; validation-layer-clean
  execution is not claimed.
- **Device support is not assumed:** `VulkanDevice.has_dynamic_rendering()`
  reports only whether both entry points were resolved. Enabling
  `VkPhysicalDeviceDynamicRenderingFeatures` / `VK_KHR_dynamic_rendering` and
  querying physical-device feature or API-version support remain caller
  responsibilities; no dedicated feature/core-version query helper is provided.
- **Out of scope here:** the `swapchain` and render-pass convenience APIs are
  unchanged. Dynamic rendering migrates consumers to the raw command/struct
  bindings without changing the existing `VkRenderPass`/`VkFramebuffer` path.

---

## 4. Module `vulkan` ([lib/vulkan/loader.nrqba](../lib/vulkan/loader.nrqba))

### 4.1 Static Loader Entry Points & `PFN_*` Typedefs

```nirqoba
public extern "C" __stdcall ptr void function vkGetInstanceProcAddr(
    vulkan_types.VkInstance instance,
    ptr byte name
);

public extern "C" __stdcall ptr void function vkGetDeviceProcAddr(
    vulkan_types.VkDevice device,
    ptr byte name
);
```

`loader.nrqba` exports `PFN_*` C function pointer type aliases for global (`vkCreateInstance`), instance/physical-device/surface (`vkDestroyInstance`, `vkEnumeratePhysicalDevices`, `vkGetPhysicalDeviceQueueFamilyProperties`, `vkCreateDevice`, `vkDestroySurfaceKHR`, `vkGetPhysicalDeviceSurfaceSupportKHR`, `vkGetPhysicalDeviceSurfaceCapabilitiesKHR`, `vkGetPhysicalDeviceSurfaceFormatsKHR`, `vkGetPhysicalDeviceSurfacePresentModesKHR`), device/swapchain (`vkDestroyDevice`, `vkDeviceWaitIdle`, `vkGetDeviceQueue`, `vkCreateSwapchainKHR`, `vkDestroySwapchainKHR`, `vkGetSwapchainImagesKHR`, `vkAcquireNextImageKHR`, `vkQueuePresentKHR`), pipeline/renderpass/shader (`vkCreateImageView`, `vkDestroyImageView`, `vkCreateShaderModule`, `vkDestroyShaderModule`, `vkCreatePipelineLayout`, `vkDestroyPipelineLayout`, `vkCreateRenderPass`, `vkDestroyRenderPass`, `vkCreateGraphicsPipelines`, `vkDestroyPipeline`, `vkCreateFramebuffer`, `vkDestroyFramebuffer`), command recording (`vkCreateCommandPool`, `vkDestroyCommandPool`, `vkAllocateCommandBuffers`, `vkResetCommandBuffer`, `vkBeginCommandBuffer`, `vkEndCommandBuffer`, `vkCmdBeginRenderPass`, `vkCmdEndRenderPass`, `vkCmdBeginRendering`/`vkCmdBeginRenderingKHR`, `vkCmdEndRendering`/`vkCmdEndRenderingKHR`, `vkCmdBindPipeline`, `vkCmdSetViewport`, `vkCmdSetScissor`, `vkCmdPushConstants`, `vkCmdDraw`), and synchronization (`vkCreateSemaphore`, `vkDestroySemaphore`, `vkCreateFence`, `vkDestroyFence`, `vkWaitForFences`, `vkResetFences`, `vkQueueSubmit`).

The module-private helper `load_device_proc(dev, core_name, khr_name)` tries `vkGetDeviceProcAddr(dev, core_name)` first and falls back to the `KHR` alias when the core Vulkan 1.3 name is absent.

### 4.2 `vulkan.VulkanGlobal`

| Member | Signature / Behavior |
|---|---|
| `pfn_create_instance` | `public PFN_vkCreateInstance` loaded via `vkGetInstanceProcAddr(nullptr, "vkCreateInstance")` |
| `VulkanGlobal.load()` | `static function load() -> VulkanGlobal` |
| `is_valid()` | Returns `self.pfn_create_instance != nullptr` |
| `create_instance(info, out_instance)` | Calls `vkCreateInstance(info, nullptr, out_instance)` (`borrow ptr VkInstanceCreateInfo`, `borrow mut ptr VkInstance`) |

### 4.3 `vulkan.VulkanInstance`

Stores `public vulkan_types.VkInstance handle` and 9 loaded instance `pfn_*` function pointers (`pfn_destroy_instance`, `pfn_enumerate_physical_devices`, `pfn_get_queue_family_props`, `pfn_create_device`, `pfn_destroy_surface`, `pfn_get_surface_support`, `pfn_get_surface_caps`, `pfn_get_surface_formats`, `pfn_get_surface_present_modes`).

| Method | Signature / Behavior |
|---|---|
| `VulkanInstance.load(inst)` | Loads all 9 instance-level functions from `vkGetInstanceProcAddr`. |
| `is_complete()` | Returns `true` if `handle != nullptr` and all 9 `pfn_*` pointers are non-null. |
| `pick_physical_device()` | Queries GPU count and returns the first `VkPhysicalDevice` (or `nullptr`). |
| `find_graphics_present_queue_family(phys, surface)` | Returns first `int32` queue family index supporting both `VK_QUEUE_GRAPHICS_BIT` and surface present, or `-1`. |
| `create_device(phys, info, out_device)` | Calls `vkCreateDevice(phys, info, nullptr, out_device)`. |
| `destroy_surface(surface)` | Calls `vkDestroySurfaceKHR(handle, surface, nullptr)` when non-null. |
| `destroy()` | Calls `vkDestroyInstance(handle, nullptr)` and nulls `self.handle`. |

### 4.4 `vulkan.VulkanDevice`

Stores `public vulkan_types.VkDevice handle` and 42 device-level `pfn_*` function pointers: 40 core-required pointers loaded via `vkGetDeviceProcAddr`, plus 2 optional dynamic-rendering pointers loaded with the core-then-`KHR` fallback. The optional fields are deliberately excluded from `is_complete()` because they are absent on devices without Vulkan 1.3 or `VK_KHR_dynamic_rendering`.

| Method | Signature / Behavior |
|---|---|
| `VulkanDevice.load(dev)` | Resolves all 42 device/command/swapchain/sync function pointers; dynamic rendering probes `vkCmdBeginRendering`/`vkCmdEndRendering` first, then `vkCmdBeginRenderingKHR`/`vkCmdEndRenderingKHR`. |
| `is_complete()` | Verifies `handle` and the 40 essential device, swapchain, pipeline, and queue functions are non-null; does not require the two optional dynamic-rendering pointers. |
| `has_dynamic_rendering()` | Returns `true` only when `handle`, `pfn_cmd_begin_rendering`, and `pfn_cmd_end_rendering` are all non-null (entry-point availability, not physical-device feature support). |
| `begin_rendering(command_buffer, info)` | Null-safe wrapper around `pfn_cmd_begin_rendering(command_buffer, info)`; no-op when the command buffer or entry point is null. |
| `end_rendering(command_buffer)` | Null-safe wrapper around `pfn_cmd_end_rendering(command_buffer)`; no-op when the command buffer or entry point is null. |
| `wait_idle()` | Calls `vkDeviceWaitIdle(handle) -> VkResult`. |
| `get_queue(family_index, queue_index)` | Queries `vkGetDeviceQueue` and returns `VkQueue`. |
| `acquire_next_image(swapchain, timeout, semaphore, fence, out_image_index)` | Calls `vkAcquireNextImageKHR` (`borrow mut ptr uint32 out_image_index`). |
| `queue_submit(queue, submit_count, submits, fence)` | Calls `vkQueueSubmit(queue, submit_count, submits, fence)`. |
| `queue_present(queue, info)` | Calls `vkQueuePresentKHR(queue, info)`. |
| `create_command_pool(queue_family_index, out_pool)` | Creates command pool with `VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT`. |
| `destroy_command_pool(pool)` | Calls `vkDestroyCommandPool` if non-null. |
| `allocate_command_buffer(pool, out_cmd)` | Allocates 1 primary command buffer. |
| `create_semaphore(out_sem)` / `destroy_semaphore(sem)` | Creates/destroys `VkSemaphore`. |
| `create_fence(bool signaled, out_fence)` / `destroy_fence(fence)` | Creates (`VK_FENCE_CREATE_SIGNALED_BIT` when `signaled == true`) or destroys `VkFence`. |
| `wait_for_fence(fence)` / `reset_fence(fence)` | Waits indefinitely (`VK_WAIT_INFINITE`) on a single fence / resets a single fence. |
| `destroy()` | Calls `vkDestroyDevice(handle, nullptr)` and nulls `self.handle`. |

Direct command recording uses the public `pfn_*` fields on `VulkanDevice` (copied to local `let` bindings): `pfn_reset_command_buffer`, `pfn_begin_command_buffer`, `pfn_end_command_buffer`, `pfn_cmd_begin_render_pass`, `pfn_cmd_end_render_pass`, `pfn_cmd_begin_rendering`, `pfn_cmd_end_rendering`, `pfn_cmd_bind_pipeline`, `pfn_cmd_set_viewport`, `pfn_cmd_set_scissor`, `pfn_cmd_push_constants`, `pfn_cmd_draw`, `pfn_destroy_render_pass`.

---

## 5. Module `win32_vulkan` ([lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba))

```nirqoba
import win32_vulkan;
```

Bridges a Win32 `NativeWindow` to Vulkan's presentation surface extension:

- **Constants:** `VK_KHR_SURFACE_EXTENSION_NAME` (`"VK_KHR_surface"`), `VK_KHR_WIN32_SURFACE_EXTENSION_NAME` (`"VK_KHR_win32_surface"`), `VK_KHR_SWAPCHAIN_EXTENSION_NAME` (`"VK_KHR_swapchain"`).
- **`VkWin32SurfaceCreateInfoKHR` (40 bytes, align 8):** `{ VkStructureType sType, ptr void pNext, VkFlags flags, types.HINSTANCE hinstance, types.HWND hwnd }`.
- **`create_win32_surface(instance, borrow ptr win32.NativeWindow window, borrow mut ptr VkSurfaceKHR out_surface)`:** Extracts `(*window).handle()` and calls `create_win32_surface_hwnd`, obtaining `HINSTANCE` via `user32.GetModuleHandleA(nullptr)` and invoking `vkCreateWin32SurfaceKHR`.

---

## 6. Module `swapchain` ([lib/vulkan/swapchain.nrqba](../lib/vulkan/swapchain.nrqba))

- **`choose_surface_format(borrow ptr VulkanInstance inst, VkPhysicalDevice phys, VkSurfaceKHR surface) -> VkSurfaceFormatKHR`:** Prefers `VK_FORMAT_B8G8R8A8_SRGB` with `VK_COLOR_SPACE_SRGB_NONLINEAR_KHR`, falling back to `formats[0]` or `VK_FORMAT_B8G8R8A8_UNORM`.
- **`Swapchain` Class:**
  - `Swapchain.create(&vk_inst, &vk_dev, phys, surface, desired_w, desired_h) -> Swapchain`: Queries `VkSurfaceCapabilitiesKHR`, clamps extent when `currentExtent.width == 0xFFFFFFFF`, creates `VkSwapchainKHR` (`VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT`, `VK_SHARING_MODE_EXCLUSIVE`, `VK_PRESENT_MODE_FIFO_KHR`, `VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR`), enumerates swapchain images, and builds a 2D `VkImageView` for each image stored in `List<VkImageView>`.
  - Accessors: `is_valid()`, `handle()`, `format()`, `width()`, `height()`, `image_count()`, `image_view(int index)`.
  - Cleanup: `destroy(borrow ptr VulkanDevice dev)` destroys all `VkImageView` handles, clears the internal list, and calls `vkDestroySwapchainKHR`.

---

## 7. Module `pipeline` ([lib/vulkan/pipeline.nrqba](../lib/vulkan/pipeline.nrqba)) & SPIR-V Shaders

### 7.1 Pipeline Functions & `GraphicsPipeline` Class

- **`load_shader_module(borrow ptr VulkanDevice dev, string spv_path) -> VkShaderModule`:** Reads `.spv` bytes via `fs.read_bytes(spv_path)`, verifies `byte_len > 0 && byte_len % 4 == 0`, packs little-endian 32-bit SPIR-V words into a 4-byte-aligned `ptr uint32`, and creates a `VkShaderModule`.
- **`create_color_render_pass(borrow ptr VulkanDevice dev, int32 color_format) -> VkRenderPass`:** Creates a 1-attachment, 1-subpass color render pass (`VK_ATTACHMENT_LOAD_OP_CLEAR`, `VK_ATTACHMENT_STORE_OP_STORE`, `VK_IMAGE_LAYOUT_UNDEFINED` -> `VK_IMAGE_LAYOUT_PRESENT_SRC_KHR`).
- **`GraphicsPipeline.create(&vk_dev, render_pass, string vert_spv_path, string frag_spv_path) -> GraphicsPipeline`:**
  - Loads both SPIR-V shader modules, binds entry point `"main"`.
  - Configures a 64-byte vertex-stage push-constant range (`stageFlags: VK_SHADER_STAGE_VERTEX_BIT`, `offset: 0`, `size: 64`) matching `math3d.Mat4`.
  - Configures empty vertex input (procedural/vertex-index or push-constant-driven geometry), `VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST`, `VK_POLYGON_MODE_FILL`, `VK_CULL_MODE_NONE`, `VK_FRONT_FACE_CLOCKWISE`, dynamic `VK_DYNAMIC_STATE_VIEWPORT` and `VK_DYNAMIC_STATE_SCISSOR`.
  - Destroys temporary `VkShaderModule` handles after creating the pipeline.
  - Accessors & cleanup: `is_valid()`, `handle()`, `layout()`, `destroy(&vk_dev)`.
- **`create_framebuffers(&vk_dev, &sc, render_pass) -> List<VkFramebuffer>`** and **`destroy_framebuffers(&vk_dev, &fbs)`**.

### 7.2 Matching GLSL 450 Shaders & Compilation

`GraphicsPipeline`'s push-constant layout maps directly to a 64-byte `mat4` push constant block in GLSL 450:

```glsl
// vert.glsl
#version 450

layout(push_constant) uniform PushConstants {
    mat4 mvp;
} pc;

layout(location = 0) out vec4 fragColor;

vec4 positions[3] = vec4[](
    vec4( 0.0, -0.5, 0.0, 1.0),
    vec4( 0.5,  0.5, 0.0, 1.0),
    vec4(-0.5,  0.5, 0.0, 1.0)
);

vec4 colors[3] = vec4[](
    vec4(1.0, 0.2, 0.2, 1.0),
    vec4(0.2, 1.0, 0.3, 1.0),
    vec4(0.2, 0.4, 1.0, 1.0)
);

void main() {
    gl_Position = pc.mvp * positions[gl_VertexIndex];
    fragColor = colors[gl_VertexIndex];
}
```

Compile shaders to SPIR-V binary using `glslc` from the Vulkan SDK:

```powershell
glslc vert.glsl -o vert.spv
glslc frag.glsl -o frag.spv
```

---

## 8. Module `math3d` ([lib/std/math3d.nrqba](../lib/std/math3d.nrqba))

```nirqoba
import math3d;
```

All linear-algebra structs use `@repr(C)` with 32-bit `float` fields matching GLSL/SPIR-V column-major memory layout:

- **`Vec3` (12 bytes):** `{ public float x; public float y; public float z; }`
  - `vec3_new(x, y, z)`, `vec3_zero()`, `vec3_add(a, b)`, `vec3_sub(a, b)`, `vec3_neg(v)`, `vec3_scale(v, s)`, `vec3_dot(a, b)`, `vec3_cross(a, b)`, `vec3_length_sq(v)`, `vec3_length(v)`, `vec3_normalize(v)`, `vec3_lerp(a, b, t)`, `vec3_distance(a, b)`.
- **`Vec4` (16 bytes):** `{ public float x; public float y; public float z; public float w; }`
  - `vec4_new(x, y, z, w)`, `vec4_from_vec3(v, w)`, `vec4_dot(a, b)`, `vec4_add(a, b)`, `vec4_scale(v, s)`, `vec4_length(v)`, `vec4_normalize(v)`.
- **`Mat4` (64 bytes):** `{ public float[16] data; }` stored column-major at `data[col * 4 + row]`:
  - Constructors & indexing: `mat4_zero()`, `mat4_identity()`, `mat4_get(m, col, row)`, `mat4_set(m, col, row, value)`, `mat4_transpose(m)`.
  - Multiplication & transforms: `mat4_mul(a, b)`, `mat4_mul_vec4(m, v)`, `mat4_translate(Vec3 t)`, `mat4_scale(Vec3 s)`, `mat4_rotate_x(radians)`, `mat4_rotate_y(radians)`, `mat4_rotate_z(radians)`, `mat4_rotate_axis(Vec3 axis, float radians)`.
  - **Vulkan camera matrices:**
    - `perspective_vk(float fov_rad, float aspect, float near_z, float far_z) -> Mat4`: Right-handed perspective matrix with Y inverted (`m[5] = -f`, matching Vulkan's Y-down clip space) and Z mapped to `[0.0, 1.0]`.
    - `look_at_vk(Vec3 eye, Vec3 center, Vec3 up) -> Mat4`: Right-handed view matrix compatible with `perspective_vk`.

---

## 9. End-to-End 3D Frame Loop & Reverse Teardown Order

The complete verified walkthrough lives in [tests/integration/projects/win32_vulkan_3d/src/main.nrqba](../tests/integration/projects/win32_vulkan_3d/src/main.nrqba). Its lifecycle follows 8 stages:

1. **Create window:** `win32.NativeWindow.create("ClassName", "Title", 640 as int32, 480 as int32, true)`.
2. **Load Vulkan & create `VkInstance`:** `VulkanGlobal.load()` -> `create_instance` with `win32_vulkan.VK_KHR_SURFACE_EXTENSION_NAME` and `win32_vulkan.VK_KHR_WIN32_SURFACE_EXTENSION_NAME` -> `VulkanInstance.load(raw_inst)`.
3. **Create Win32 surface:** `win32_vulkan.create_win32_surface(vk_inst.handle, &window, &surface)`.
4. **Pick GPU & create logical `VkDevice`:** `pick_physical_device()` -> `find_graphics_present_queue_family(phys, surface)` -> `create_device` with `VK_KHR_SWAPCHAIN_EXTENSION_NAME` -> `VulkanDevice.load(raw_dev)` -> `vk_dev.get_queue(...)`.
5. **Build swapchain, render pass, graphics pipeline, framebuffers, command pool/buffer & sync objects:**
   - `Swapchain.create(&vk_inst, &vk_dev, phys, surface, 640 as uint32, 480 as uint32)`
   - `pipeline.create_color_render_pass(&vk_dev, sc.format())`
   - `pipeline.GraphicsPipeline.create(&vk_dev, render_pass, "vert.spv", "frag.spv")`
   - `pipeline.create_framebuffers(&vk_dev, &sc, render_pass)`
   - `create_command_pool`, `allocate_command_buffer`, `create_semaphore` (x2), `create_fence(true, &in_flight_fence)`.
6. **Build static view-projection matrix:** `math3d.mat4_mul(math3d.perspective_vk(...), math3d.look_at_vk(...))`.
7. **Render loop (`while (window.poll_events())`):**
   - `wait_for_fence` -> `reset_fence` -> `acquire_next_image`.
   - Compute per-frame model-view-projection: `var math3d.Mat4 mvp = math3d.mat4_mul(vp, math3d.mat4_rotate_y(angle));`.
   - Reset/begin command buffer -> `fn_begin_rp` -> `fn_bind_pipe` -> `fn_set_vp` -> `fn_set_sc` -> `fn_push_const(cmd_buf, gfx_pipe.layout(), VK_SHADER_STAGE_VERTEX_BIT, 0 as uint32, 64 as uint32, &mvp)` -> `fn_draw` -> `fn_end_rp` -> `fn_end_cmd`.
   - `vk_dev.queue_submit` -> `vk_dev.queue_present`.
8. **Reverse-order teardown (prevents Vulkan validation errors and GPU resource leaks):**
   ```nirqoba
   vk_dev.wait_idle();
   vk_dev.destroy_fence(in_flight_fence);
   vk_dev.destroy_semaphore(render_done_sem);
   vk_dev.destroy_semaphore(img_avail_sem);
   vk_dev.destroy_command_pool(cmd_pool);
   pipeline.destroy_framebuffers(&vk_dev, &framebuffers);
   gfx_pipe.destroy(&vk_dev);
   let vulkan.PFN_vkDestroyRenderPass fn_drp = vk_dev.pfn_destroy_render_pass;
   fn_drp(vk_dev.handle, render_pass, nullptr);
   sc.destroy(&vk_dev);
   vk_dev.destroy();
   vk_inst.destroy_surface(surface);
   vk_inst.destroy();
   ```

---

## 10. Extending & Troubleshooting

### 10.1 Loading Additional Vulkan 1.x Functions

Any device or instance command outside the core dispatch tables can be typed with `ptr fn(...) -> ...` and loaded via `vulkan.vkGetDeviceProcAddr` or `vulkan.vkGetInstanceProcAddr`:

```nirqoba
type PFN_vkFreeMemory = ptr fn(vulkan_types.VkDevice, vulkan_types.VkDeviceMemory, ptr void) -> void;

let PFN_vkFreeMemory fn_free =
    vulkan.vkGetDeviceProcAddr(vk_dev.handle, "vkFreeMemory") as PFN_vkFreeMemory;
if (fn_free != nullptr) {
    fn_free(vk_dev.handle, mem_handle, nullptr);
}
```

### 10.2 Common Pitfalls

| Symptom | Cause & Fix |
|---|---|
| `NRQ3015` on `VkPipelineShaderStageCreateInfo { module: ... }` | `module` is a Nirqoba keyword; the field in `vulkan_types.VkPipelineShaderStageCreateInfo` is named `shader_module`. |
| Compile error on `vk_dev.pfn_cmd_draw(...)` | Indirect calls through struct/class fields require copying the function pointer into a local `let` variable first. |
| Compile error initializing `VkInstance` / `VkDevice` handle to `nullptr` | Annotate local null-initialized handles with `@Nullable var ... = nullptr;`. |
| `VkInstanceCreateInfo` / `VkSwapchainCreateInfoKHR` numeric literal type mismatch | Unsuffixed integer literals default to 64-bit `int`; cast flags and counts explicitly (`0 as uint32`, `1.0 as float`, `0 as int32`). |
| `acquire_next_image` / `queue_present` returns `VK_SUBOPTIMAL_KHR` | Accept both `VK_SUCCESS` and `VK_SUBOPTIMAL_KHR` (`1000001003`) before recreating a resized swapchain. |
| Validation layer error on machines without Vulkan SDK | Keep `enabledLayerCount: 0 as uint32` and `ppEnabledLayerNames: nullptr` unless `"VK_LAYER_KHRONOS_validation"` is confirmed installed. |
