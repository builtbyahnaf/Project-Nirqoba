# GPU cubemap and mipmap example

Demonstrates subresource image views, cubemap-compatible images and mipmap
generation:

- An 8x8 two-layer RGBA8 texture with four mips is uploaded (alternating
  red/blue columns on layer 0, green on layer 1), filtered by
  `generate_mipmaps`, and checked per layer and mip through
  `readback_image_mip`. 2D and 2D-array subresource views are created.
- An 8x8 cube-compatible image with six coloured faces and four mips is
  uploaded, filtered, read back per face, and exposed through cube,
  cube-array and single-face 2D views.
- Invalid view ranges, an invalid cube shape and invalid mip-generation or
  readback arguments are rejected before any native work.

## Run

From this directory:

```powershell
nirqoba run
```

It ends with `checks_a`, `6`, `checks_b`, `7`, `live`, `0`, `shutdown`, `0`
and `cubemap_mips_example_ok`.

This example needs no shaders or shader compiler. The program prints
`gpu_unavailable` and exits 0 on a machine without a Vulkan device.
