import io
p='runtime/include/nirqoba/runtime/gc.h'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
old = "uint64_t nrq_gc_tlab_tail_max_bytes(void);"
assert s.count(old)==1
s = s.replace(old, old + nl + nl.join([
"// Reservation space actually returned to its page at a safepoint. With the",
"// stranded total above, this is what a reservation size decision is judged on:",
"// waste that comes back is a delay, waste that does not is a leak.",
"uint64_t nrq_gc_tlab_tail_reclaimed_bytes(void);",
]), 1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('u3 gc.h done')
