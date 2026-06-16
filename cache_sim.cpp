#include <bits/stdc++.h>
#include "cache_sim.hpp"
#pragma GCC target("avx2")
#pragma GCC optimize("O3")
using namespace std;

inline constexpr uint64_t LINE_BITS = 6;   // 64-byte line
constexpr std::size_t PF = 8;    

template <size_t SETS>
struct alignas(64) Level {
    static_assert((SETS & (SETS - 1)) == 0, "SETS must be a power of two");

    static constexpr size_t   WAYS       = 8;
    static constexpr uint64_t INDEX_MASK = SETS - 1;            // e.g. 63 / 511
    static constexpr int      TAG_SHIFT  = countr_zero(SETS);   // log2(SETS): 6 / 9

    alignas(64) array<uint64_t, SETS * WAYS> tag{};
    //alignas(64) array<uint8_t,  SETS * WAYS> valid{};
    alignas(64) array<uint8_t,  SETS * WAYS> dirty{};
    // LRU recency packed per set: 8 nibbles in a u32
    alignas(64) array<uint32_t, SETS>        lru{};
    alignas(64) array<uint8_t, SETS> ifall{};

    void init() {
        tag.fill(18446744073709551615ULL);
        //valid.fill(0);
        dirty.fill(0);
        lru.fill(0x76543210u);   // identity recency order, packed nibbles
        ifall.fill(0);
    }

    typedef uint64_t v4u64 __attribute__((vector_size(32), aligned(32)));

inline int find_way(size_t set_idx, uint64_t target_tag) const {
    const uint64_t* ptr = &tag[set_idx * WAYS];
    
    // Broadcast the scalar target to a vector natively
    v4u64 target = {target_tag, target_tag, target_tag, target_tag};
    
    // Load the 8 ways into two vectors (compiler handles the vmovdqa)
    v4u64 ways_lo = *reinterpret_cast<const v4u64*>(ptr);
    v4u64 ways_hi = *reinterpret_cast<const v4u64*>(ptr + 4);
    
    // Native vector comparison (yields a vector of ~0ULL for matches, 0 for misses)
    v4u64 eq_lo = (ways_lo == target);
    v4u64 eq_hi = (ways_hi == target);
    
    // We must use the compiler hook for vmovmskpd because C++ lacks a movemask operator
    int mask_lo = __builtin_ia32_movmskpd256((__attribute__((vector_size(32))) double)eq_lo);
    int mask_hi = __builtin_ia32_movmskpd256((__attribute__((vector_size(32))) double)eq_hi);
    
    int final_mask = mask_lo | (mask_hi << 4);
    
    return final_mask ? __builtin_ctz(final_mask) : -1;
}


    // Find invald way or fall back to LRU victim (nibble 7 = LRU).
    inline int get_victim(size_t set_idx) {
        if (ifall[set_idx] == 1) [[likely]] return int(lru[set_idx] >> 28);
        const size_t base = set_idx * WAYS;
        unsigned hit = 0;
        for (size_t way = 0; way < WAYS; ++way) {
            /*if (tag[base + way] == 18446744073709551615ULL) {
                return int(way);
            }*/
           hit |= unsigned((tag[base + way]) == 18446744073709551615ULL) << way;
        }
        ifall[set_idx] = 1;
        return hit ? __builtin_ctz(hit) : int(lru[set_idx] >> 28);
    }
};

using L1 = Level<64>;
using L2 = Level<512>;

inline void promote_to_mru(uint32_t& lru_state, uint32_t target_way) {
    uint32_t x = lru_state ^ (target_way * 0x11111111U);
    uint32_t zero_indicator = (x - 0x11111111U) & ~x & 0x88888888U;

    uint32_t iso = zero_indicator & (0U - zero_indicator);
    
    uint32_t mask_y = (iso >> 3) - 1U;
    uint32_t mask_z = 0U - (iso << 1);

    lru_state = (lru_state & mask_z) | ((lru_state & mask_y) << 4) | target_way;
}

class StubCacheSim final : public csot::CacheSim {
    L1 l1_;
    L2 l2_;
public:

    void on_init() override {
        l1_.init();    // fills in-object arrays; no allocation anywhere
        l2_.init();
    }

    csot::CacheStats run(const csot::MemAccess* __restrict__ acc, size_t n) override {
        uint64_t* __restrict__ l1tag = l1_.tag.data();
        //csot::CacheStats s{};
        uint64_t reads = 0, writes = 0;
        uint64_t l1_hits = 0, l1_misses = 0;
        uint64_t l2_hits = 0, l2_misses = 0;
        uint64_t dirty_writebacks = 0;

        for (size_t i = 0; i < n; ++i) {
            const csot::MemAccess& a = acc[i];

            if (a.is_write) {
                //++s.writes;
                ++writes;
            } else {
                //++s.reads;
                ++reads;
            }

            const uint64_t b  = a.address >> LINE_BITS;
            const bool     wr = a.is_write != 0;

            const size_t   s1 = b & L1::INDEX_MASK;     // and rax, 63
            const uint64_t t1 = b >> L1::TAG_SHIFT;     // shr rax, 6

            // ---------------- L1 Probe ----------------
            int w1 = l1_.find_way(s1, t1);

            if (w1 != -1) [[likely]]{
                //++s.l1_hits;
                ++l1_hits;
                if (wr) l1_.dirty[s1 * L1::WAYS + w1] = 1;
                promote_to_mru(l1_.lru[s1], w1);
                continue;
            }

            //++s.l1_misses;
            ++l1_misses;

            // ---------------- L2 Probe ----------------
            const size_t   s2 = b & L2::INDEX_MASK;     // and rax, 511
            const uint64_t t2 = b >> L2::TAG_SHIFT;     // shr rax, 9

            int w2 = l2_.find_way(s2, t2);

            if (w2 != -1) [[likely]]{
                //++s.l2_hits;
                ++l2_hits;
                promote_to_mru(l2_.lru[s2], w2);
            } else {
                //++s.l2_misses;
                ++l2_misses;

                int v = l2_.get_victim(s2);
                size_t base2 = s2 * L2::WAYS;

                if (l2_.dirty[base2 + v]) {
                    //++s.dirty_writebacks;
                    ++dirty_writebacks;
                }

                l2_.dirty[base2 + v] = 0;
                l2_.tag[base2 + v]   = t2;

                promote_to_mru(l2_.lru[s2], v);
            }

            // ---------------- sec 5.4 ----------------
            int l1vic = l1_.get_victim(s1);
            size_t base1 = s1 * L1::WAYS;

            if (l1_.dirty[base1 + l1vic]) [[unlikely]] {
                // Reconstruct the victim's block number from (tag, set).
                const uint64_t bv  = (l1_.tag[base1 + l1vic] << L1::TAG_SHIFT) | s1;
                const size_t   s2v = bv & L2::INDEX_MASK;
                const uint64_t t2v = bv >> L2::TAG_SHIFT;
                size_t k = s2v * L2::WAYS;

                int wv = l2_.find_way(s2v, t2v);
                if (wv >= 0)  l2_.dirty[k + wv] = true;
                else {
                    int vv = l2_.get_victim(s2v);
                    if ( l2_.dirty[k + vv]) [[likely]] ++dirty_writebacks; //++s.dirty_writebacks;
                    l2_.dirty[k + vv] = 0;
                    l2_.tag[k + vv]   = t2v;
                    promote_to_mru(l2_.lru[s2v], vv);
                }
            }

            l1_.dirty[base1 + l1vic] = wr;
            l1_.tag[base1 + l1vic]   = t1;
            promote_to_mru(l1_.lru[s1], l1vic);
        }

        //return s;
        return {reads, writes, l1_hits, l1_misses, l2_hits, l2_misses, dirty_writebacks};
    }
};

extern "C" csot::CacheSim* create_cache_sim() {
    return new StubCacheSim();
}