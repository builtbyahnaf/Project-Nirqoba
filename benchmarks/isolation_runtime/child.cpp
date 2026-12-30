// Minimal child executable for the S7 spawn-overhead benchmark. It exits
// immediately so process startup rather than shell work dominates, exposing
// the runtime's per-launch isolation overhead.

int main() { return 0; }
