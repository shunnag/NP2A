// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Rebuild the CPL3 view after the test has varied the mock DTLB.
// Only the mock uses a scan. The device maintains it on fill/eviction.
// Input is the 24-byte layout checked independently by each test.
#pragma once
static const void *test_user_view(const void *entries)
{
    static RSUserPage pages[RS_USER_PAGES];
    static unsigned used[RS_TLB_COUNT], count;
    while (count) pages[used[--count]] = (RSUserPage){0};
    for (unsigned i = 0; i < RS_TLB_COUNT; ++i) {
        RSEdgePage p;
        memcpy(&p, (const uint8_t *)entries + sizeof p * i, sizeof p);
        unsigned vpn = p.tag >> 12;
        if ((vpn & RS_TLB_MASK) != i || !(p.tag & 1) || !(p.tag & rs_user_bits())) continue;
        used[count++] = vpn;
        rs_user_grant(pages, p.tag, p.host);
    }
    return pages;
}
