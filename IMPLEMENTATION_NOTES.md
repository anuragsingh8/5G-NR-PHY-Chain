# Implementation Notes - 5G NR PHY Chain

## Code Structure

```
phy_chain/
├── include/
│   ├── ldpc.h          # LDPC encoder/decoder, BG selection
│   ├── rate_match.h    # Rate matching, BICM interleaving
│   └── harq.h          # HARQ soft combining, process manager
├── src/
│   ├── ldpc.cpp        # Min-sum BP decoder, parity encoding
│   ├── rate_match.cpp  # Circular buffer, RV offsets
│   └── harq.cpp        # LLR accumulation with saturation
├── tests/
│   ├── unit_tests.cpp  # Component tests
│   └── test_bler.cpp   # BLER vs SNR sweeps with AWGN
└── README.md           # Interview prep guide
```

## Key Data Structures

### PCMEntry (Parity Check Matrix Element)
```cpp
struct PCMEntry {
    uint8_t row;        // Check node index
    uint8_t col;        // Variable node index (base graph)
    int16_t shift;      // Circulant shift value (mod Z), -1 = no edge
};
```
**Why compact representation?** Full 46×68 matrix would be 3128 elements, mostly zeros. Storing only ~200 non-zero circulants saves 16× memory.

### LLR Data Type Choice
```cpp
std::vector<int8_t> llrs;  // [-127, 127] range
```
**Trade-offs:**
- int8_t: 8× smaller than float, cache-friendly, SIMD-friendly
- Loss: ~0.1dB SNR penalty from quantization
- NVIDIA Aerial: Uses int8_t for throughput-critical paths, float for golden reference

### Message Arrays (Pre-allocated)
```cpp
std::vector<int16_t> v_to_c_;  // Variable → Check
std::vector<int16_t> c_to_v_;  // Check → Variable
```
**RAII pattern:** Allocated in constructor, reused across frames. **Zero heap allocations in decode loop.**

## Algorithm Details

### Lifting Factor Selection Algorithm

```cpp
int min_Z_needed = (tbs + K_b - 1) / K_b;  // Ceiling division

// Search all 51 lifting values
for (const auto& set : LIFTING_SETS) {
    for (int z : set) {
        if (z >= min_Z_needed && z < Z_) {
            Z_ = z;  // Find minimum valid Z
        }
    }
}
```

**Why ceiling division?** TBS=1000, K_b=10 → need Z ≥ 100. Next valid lift in table is Z=104.

**Why minimize Z?** Lower latency (fewer parallel sub-blocks to process), but reduces hardware utilization.

### Min-Sum Check Node Update

```cpp
// Simplified single-check min-sum
int sign = 1;
int16_t min1 = 32767, min2 = 32767;

for (int16_t val : incoming_messages) {
    int abs_val = std::abs(val);
    if (abs_val < min1) {
        min2 = min1;
        min1 = abs_val;
    } else if (abs_val < min2) {
        min2 = abs_val;
    }
    sign *= (val >= 0) ? 1 : -1;
}

// Output to each variable: sign × (min of others)
outgoing = sign * min1;  // Simplified; full version excludes self
```

**Key insight:** Check node enforces parity constraint. If confidence is high (large LLR), send weak message (small LLR) to force correction elsewhere.

### RV Offset Calculation

```cpp
int n_groups = (N_cb + 8*Z_c - 1) / (8*Z_c);
rv_offsets[rv] = (rv * n_groups / 4) * (8 * Z_c);
```

**Pattern:** RV sequence 0→2→3→1 spaces out starting positions for maximum diversity.
- RV 0: Start at bit 0
- RV 2: Start at ~50% through buffer
- RV 3: Start at ~75%
- RV 1: Start at ~25%

### HARQ LLR Saturation

```cpp
int32_t sum = combined_llrs[pos] + new_llr;
combined_llrs[pos] = static_cast<int8_t>(
    std::clamp(sum, int32_t(-127), int32_t(127))
);
```

**Why saturate?** After 4 retransmissions, accumulated LLR could be 4×127 = 508, overflowing int8_t. Saturation is cheaper than rescaling and preserves sign.

## Performance Considerations

### Cache Optimization

**Message array layout:** Store messages in check-major order for locality during check node updates.

**Circulant structure:** Process Z positions together → SIMD across lift index.

### GPU Parallelization Strategy (NVIDIA Aerial)

1. **Across Z (lifting dimension):** Each thread handles one z ∈ [0, Z-1]
2. **Across code blocks:** Process multiple CBs in parallel
3. **Layered scheduling:** Update check rows in groups (horizontal layers)

**Example:** Z=384, 46 checks → Launch 384 threads, each handles one column of check updates.

### SIMD Opportunities

```cpp
// AVX-512: Process 16 int32 additions in parallel
__m512i llr_vec = _mm512_loadu_si512(&llrs[i]);
__m512i msg_vec = _mm512_loadu_si512(&messages[i]);
__m512i sum = _mm512_add_epi32(llr_vec, msg_vec);
sum = _mm512_max_epi32(sum, _mm512_set1_epi32(-127));
sum = _mm512_min_epi32(sum, _mm512_set1_epi32(127));
```

## Production Extensions

### 1. Full Parity Check Matrices

Current code uses simplified PCMs (~4 entries per check). Production needs:
- BG1: 316 circulant entries (TS 38.212 Table 5.3.2-2)
- BG2: 197 circulant entries (Table 5.3.2-3)

Load from binary file or embed as constexpr array.

### 2. Layered Decoding

Standard flooding: Update all checks, then all variables (2 passes per iteration).

Layered: Update check row 0 → variable nodes → check row 1 → variables → ...
- **Benefit:** 2× faster convergence (fewer iterations for same BLER)
- **Cost:** Cannot parallelize check updates

### 3. Scaling Factors for Min-Sum

```cpp
outgoing = alpha * sign * min1;  // alpha ∈ [0.7, 0.9]
```
Compensates for min-sum approximation error. Typical values: α=0.75 (0.1dB gain).

### 4. Early Termination Enhancements

Instead of checking all parity equations every iteration:
- **First 3 iterations:** Skip check (decoder needs to initialize)
- **After 10 iterations:** Check every iteration
- **Track syndrome weight:** If flipping bits, not converging → abort early

### 5. CRC-Aided Decoding

```cpp
bool decode_with_crc(const vector<int8_t>& llrs, 
                     vector<uint8_t>& decoded) {
    if (!ldpc_decode(llrs, decoded)) return false;
    return crc24_check(decoded);  // Final verification
}
```

LDPC early termination is necessary but not sufficient. CRC catches undetected errors.

### 6. Adaptive Max Iterations

```cpp
int max_iter = select_max_iter(snr_estimate);
// SNR > 15dB: 10 iterations (relies on early term)
// SNR < 0dB: 50 iterations (hard channel)
```

## Memory Usage Analysis

**Per decode operation:**
- Codeword: N bits = 8448 bits = 1KB (max)
- LLRs: N × 8 bits = 8KB
- Messages: num_edges × 16 bits = 316 × 384 × 2 = 242KB

**Total per decoder instance:** ~250KB (fits in L2 cache)

**8 HARQ processes:** 250KB × 8 = 2MB per UE

**NVIDIA GPU (40GB HBM):** 40GB / 2MB = 20,000 parallel UEs (theoretical)

## Debugging Tips

### 1. Verify Encoder Output
```bash
# Encode all-zeros, check if codeword is valid (satisfies H*c=0)
# BG1: First 22*Z bits should be all-zero
```

### 2. LLR Sign Convention
**Positive LLR = more likely bit is 0**
**Negative LLR = more likely bit is 1**

If BLER is worse than random guessing (50%), check sign convention.

### 3. Rate Matching Circularity
```bash
# Verify: match(cw, E=N, rv=0) should return original cw
# RV offsets should sum mod N_cb
```

### 4. HARQ Accumulation
```bash
# Single TX with strong LLRs should decode
# Multiple TXs should improve (BLER decreases)
# If BLER increases, check LLR signs or saturation
```

## Integration with NVIDIA Aerial

```cpp
// Pseudo-code for Aerial integration
void aerial_decode_callback(const RxBuffer& rx_llrs) {
    // 1. HARQ soft combining
    auto& harq = harq_mgr.get_process(harq_id);
    harq.add_transmission(rx_llrs, E, rv);
    
    // 2. Rate dematching
    auto full_llrs = rate_matcher.dematch(harq.get_combined_llrs(), E, rv);
    
    // 3. LDPC decode on GPU
    cuLDPCDecode<<<grid, block>>>(full_llrs.data(), decoded_bits.data());
    
    // 4. CRC check
    if (crc24_check(decoded_bits)) {
        send_ack();
        harq.reset();
    } else {
        send_nack();  // Wait for retransmission
    }
}
```

## Common Interview Follow-ups

**Q: How would you handle variable node degree optimization?**
A: Irregular LDPC codes (different node degrees) approach capacity closer than regular codes. Use degree distribution optimization from density evolution. Example: BG1 has degree-3 and degree-19 variable nodes.

**Q: What's the error floor phenomenon?**
A: At high SNR, BLER stops improving (flattens). Caused by low-weight codewords and trapping sets in decoder. Mitigation: Post-processing, ordered statistics decoding.

**Q: How does 5G NR LDPC compare to 802.11ax (WiFi 6)?**
A: Both use QC-LDPC but different block lengths. WiFi: Z ≤ 81, N ≤ 1944. 5G: Z ≤ 384, N ≤ 26112 (multi-CB). 5G optimized for higher throughput and diverse MCS range.

**Q: Explain the waterfall region vs error floor.**
A: Waterfall: Exponential BLER decrease with SNR (10^-1 → 10^-4 in 2-3dB). Decoder effectively removing channel noise. Error floor: BLER flattens at ~10^-6, limited by code's minimum distance and graph structure, not noise.
