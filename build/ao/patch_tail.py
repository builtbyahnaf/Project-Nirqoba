import io
p='build/ao/tail_probe.cpp'
s=io.open(p,encoding='utf-8').read()
s=s.replace('    const uint64_t reused_before = nrq_gc_reused_span_bytes();',
            '    const uint64_t reused_before = nrq_gc_reused_span_bytes();\n    const uint64_t reclaimed_before = nrq_gc_tlab_tail_reclaimed_bytes();',1)
s=s.replace("""    const auto finish = std::chrono::steady_clock::now();
    slot = nullptr;
    nrq_gc_collect();""","""    const auto finish = std::chrono::steady_clock::now();
    const uint64_t allocated_delta =
        nrq_gc_get_allocated_bytes() - allocated_before;
    const uint64_t reused_delta = nrq_gc_reused_span_bytes() - reused_before;
    slot = nullptr;
    nrq_gc_collect();""",1)
s=s.replace("""        "pages_with_runs=%zu reused=%llu alloc=%llu pages=%zu commit=%.1f peak=%.1f\n",""",
"""        "pages_with_runs=%zu reused=%llu alloc=%llu reclaimed=%llu pages=%zu "
        "commit=%.1f peak=%.1f\n",""",1)
s=s.replace("""        static_cast<unsigned long long>(nrq_gc_reused_span_bytes() - reused_before),
        static_cast<unsigned long long>(nrq_gc_get_allocated_bytes() - allocated_before),""",
"""        static_cast<unsigned long long>(reused_delta),
        static_cast<unsigned long long>(allocated_delta),
        static_cast<unsigned long long>(nrq_gc_tlab_tail_reclaimed_bytes() -
                                        reclaimed_before),""",1)
io.open(p,'w',encoding='utf-8').write(s)
print('probe patched')
