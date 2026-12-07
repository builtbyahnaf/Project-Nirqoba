import io
p='runtime/src/gc.cpp'
s=io.open(p,encoding='utf-8',newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
def j(lines): return nl.join(lines)

# upper bound on any indexed tail, next to the index
old = j([
"std::vector<GcPage*> tail_pages;",
"",
"void index_tail_page_locked(GcPage& page) {",
])
assert s.count(old)==1
s = s.replace(old, j([
"std::vector<GcPage*> tail_pages;",
"",
"// Upper bound on the tail space of any indexed page. A page whose tail cannot",
"// serve the request used to cost nothing because a reservation always charged",
"// the whole page; now that a tail is left behind, a large payload can face",
"// thousands of indexed pages that all hold too little. This answers \"can any of",
"// them serve?\" in one comparison, and a full scan that finds nothing recomputes",
"// it exactly, so the walk happens once per heap state rather than per refill.",
"size_t max_indexed_tail_bytes = 0;",
"",
"size_t indexed_tail_bytes(const GcPage& page) {",
"  return page.capacity > page.used ? page.capacity - page.used : 0;",
"}",
"",
"void index_tail_page_locked(GcPage& page) {",
]), 1)

# raise the bound whenever a tail is published
old = j([
"void note_page_tail_locked(GcPage& page) {",
"  if (page.used >= page.capacity) {",
"    unindex_tail_page_locked(page);",
"  } else {",
"    index_tail_page_locked(page);",
"  }",
"}",
])
assert s.count(old)==1
s = s.replace(old, j([
"void note_page_tail_locked(GcPage& page) {",
"  if (page.used >= page.capacity) {",
"    unindex_tail_page_locked(page);",
"  } else {",
"    index_tail_page_locked(page);",
"    const size_t remaining = indexed_tail_bytes(page);",
"    if (remaining > max_indexed_tail_bytes) max_indexed_tail_bytes = remaining;",
"  }",
"}",
]), 1)

# the refill gates its scan and recomputes on a miss
old = j([
"  if (!page) {",
"    // Newest first, as the reverse scan did: the most recently carved page is the",
"    // one most likely to still be resident and partly free.",
"    for (auto candidate = tail_pages.rbegin(); candidate != tail_pages.rend();",
"         ++candidate) {",
"      GcPage* possible = *candidate;",
"      if (!possible) continue;",
"      const size_t remaining = possible->capacity - possible->used;",
"      if (remaining >= minimum_span) {",
"        page = possible;",
"        available = remaining;",
"        break;",
"      }",
"    }",
"  }",
])
assert s.count(old)==1
s = s.replace(old, j([
"  if (!page && max_indexed_tail_bytes >= minimum_span) {",
"    // Newest first, as the reverse scan did: the most recently carved page is the",
"    // one most likely to still be resident and partly free.",
"    for (auto candidate = tail_pages.rbegin(); candidate != tail_pages.rend();",
"         ++candidate) {",
"      GcPage* possible = *candidate;",
"      if (!possible) continue;",
"      const size_t remaining = indexed_tail_bytes(*possible);",
"      if (remaining >= minimum_span) {",
"        page = possible;",
"        available = remaining;",
"        break;",
"      }",
"    }",
"    if (!page) {",
"      // Nothing indexed can serve this size. Record that exactly, so the next",
"      // refill of the same size skips the walk instead of repeating it.",
"      max_indexed_tail_bytes = 0;",
"      for (const GcPage* possible : tail_pages)",
"        if (possible) {",
"          const size_t remaining = indexed_tail_bytes(*possible);",
"          if (remaining > max_indexed_tail_bytes)",
"            max_indexed_tail_bytes = remaining;",
"        }",
"    }",
"  }",
]), 1)
io.open(p,'w',encoding='utf-8',newline='').write(s)
print('u4b done')
