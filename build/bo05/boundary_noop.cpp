// Separate translation unit for the call-boundary control in boundary_probe.
// Compiled without /GL and linked from a static object, so it is not inlined
// into the caller: this is the same boundary shape as a runtime entry.
extern "C" void nrq_boundary_noop(void* a, void* b) {
  (void)a;
  (void)b;
}
