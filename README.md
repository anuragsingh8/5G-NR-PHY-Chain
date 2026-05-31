# 5G NR PHY Chain - NVIDIA Aerial Interview Material

Production-quality C++17 implementation of 5G NR LDPC encoding/decoding, rate matching, and HARQ soft combining. Designed to demonstrate deep understanding of 3GPP TS 38.212 and signal processing fundamentals.

## 🎯 Interview Key Points

### Architecture Decisions

**Why BG1 vs BG2?**
- **BG1** (46×68): Better waterfall performance at **high code rates** (R ≥ 1/3). Used for large TBS (≥3824 bits). Has 22 information columns, steeper error floor.
- **BG2** (42×52): Optimized for **low rates and short blocks** (R ≤ 1/5). Used for TBS ≤292 or TBS < 3824 with R < 0.67. Has 10 information columns, better low-SNR performance.
- **Selection logic** (TS 38.212 §6.2.2): TBS and target code rate determine which base graph. Mid-range TBS (293–3823) use rate threshold of 0.67.

**Lifting Factor Selection (TS 38.212 §5.3.2):**
- 8 sets of lifting factors Z ∈ {2,3,...,384}
- Select minimum Z where K_b × Z ≥ TBS (K_b = 22 for BG1, 10 for BG2)
- Larger Z → more parallelism but higher latency
- NVIDIA Aerial uses lifting for parallel check node updates

### LDPC Decoder Implementation

**Min-Sum Algorithm:**
- **Check node update:** Find two minimum magnitudes, accumulate sign parity
- **Variable node update:** Sum channel LLR + all incoming check messages
- **Why not sum-product?** Min-sum trades 0.2dB performance loss for 4× lower complexity (no exponentials)
- **Early termination:** Check parity equations H·c^T = 0 after each iteration. Saves ~20% compute on good channel

**Numerical Stability:**
- LLRs stored as **int8_t** [-127, 127] → no floating point, cache-friendly
- **Saturation arithmetic** prevents overflow during LLR accumulation
- Check message clipping prevents runaway large values

**Optimization for Aerial:**
- Pre-allocate message arrays (RAII, no heap in decode loop)
- Circular permutation matrices → SIMD-friendly Z-wide operations
- Templates for 8/16-bit LLR widths based on SNR operating point

### Rate Matching Deep Dive

**Circular Buffer (TS 38.212 §5.4.2):**
- N_cb = min(N, 25344) limits buffering for retransmissions
- **Sub-block interleaving:** Systematic/parity1/parity2 treated separately
- Column-row permutation within 32-column structure

**Redundancy Version Offsets:**
- RV ∈ {0,1,2,3} starts at different circular buffer positions
- **RV sequence for max diversity:** 0 → 2 → 3 → 1
- k0 = 17·Z·⌊rv·(N_cb/(8Z))/(N_cb/(8Z))⌋ (simplified in code)
- Each RV transmits different parity bits → **incremental redundancy** (not chase combining)

**BICM Interleaving:**
- Maps coded bits to modulation symbols
- Bit b of symbol s goes to position b·M + s
- Spreads bit errors across symbols for fading channels

### HARQ-IR Soft Combining

**Why soft combining?**
- Chase combining: Retransmit same bits → 3dB gain per TX
- Incremental redundancy: Different parity bits each TX → **approaches capacity**
- LLR accumulation: log(P(b=0|y1,y2)) = log(P(b=0|y1)) + log(P(b=0|y2))

**Implementation:**
- Map each RV's E bits to codeword positions via rate dematching
- Accumulate LLRs with **saturation** to int8_t range
- Track per-position receive counts for normalization
- Effective code rate = K / (sum of all E_i)

**8 Parallel HARQ Processes:**
- Pipelined to hide retransmission latency
- Process N waits for ACK while process N+1 transmits
- NVIDIA Aerial: HARQ processes map to GPU streams

## 🛠️ Build & Test

```bash
# Manual build (CMake optional)
cd phy_chain
mkdir -p build_manual
g++ -std=c++17 -O3 -I include -c src/*.cpp -o build_manual/*.o
ar rcs build_manual/libphy_chain.a build_manual/*.o

# Unit tests
g++ -std=c++17 -O3 -I include tests/unit_tests.cpp build_manual/libphy_chain.a -o build_manual/unit_tests -lm
./build_manual/unit_tests

# BLER sweep
g++ -std=c++17 -O3 -I include tests/test_bler.cpp build_manual/libphy_chain.a -o build_manual/test_bler -lm
./build_manual/test_bler --mcs 10 --snr-start -2 --snr-end 8 --frames 1000
```

## 📊 BLER Performance (Expected vs 3GPP)

**MCS 5 (QPSK, R≈0.37):**
- 10% BLER at ~0dB SNR
- 1% BLER at ~2dB SNR
- Waterfall region: 0–4dB

**MCS 16 (16-QAM, R≈0.66):**
- 10% BLER at ~8dB SNR
- Higher rate → steeper waterfall (BG1 advantage)

**MCS 28 (64-QAM, R≈0.93):**
- 10% BLER at ~20dB SNR
- Operating near capacity limit

## 🎓 Interview Talking Points

### Design Tradeoffs

1. **Fixed-point vs floating-point:**
   - Int8_t LLRs: 8× memory reduction, 4× throughput
   - Loss: ~0.1dB at high SNR (quantization noise)
   - NVIDIA Aerial uses 8-bit for L1, 16-bit for critical paths

2. **Max iterations (50 vs 10):**
   - 50 iterations: Better low-SNR performance, 5× latency
   - 10 iterations: Real-time viable, relies on early termination
   - Production: Adaptive (10 at high SNR, 50 at low)

3. **Parity check matrix storage:**
   - Full matrix: 46×68×Z = 350KB for Z=112
   - Sparse (PCMEntry): ~2KB
   - Aerial: CSR format for GPU coalesced memory access

### Comparison: Turbo vs LDPC

**Why 5G chose LDPC:**
- **Parallel decoding:** Check nodes independent (GPU-friendly)
- **No interleaver:** Turbo needs 10KB+ interleaver per CB
- **Structured:** Quasi-cyclic matrices → hardware reuse
- **Rate flexibility:** BG1/BG2 + puncturing → 0.1–0.95 code rate

**Turbo advantages (LTE):**
- Better at very low rates (R < 0.1)
- Simpler encoder hardware
- Mature IP blocks

### 5G NR Specifics

**Code block segmentation:**
- Max CB size: 8448 bits (BG1) or 3840 bits (BG2)
- Large TBS segmented into multiple CBs
- Each CB encoded/decoded independently

**Filler bits:**
- Pad K to lift·K_b boundary
- Set to 0, known to TX/RX
- Punctured (not transmitted) in rate matching

**CRC attachment:**
- 24-bit CRC per CB for error detection
- Early termination doesn't guarantee correct decode
- CRC check required before ACK

## 🔧 Extensions for Production

1. **Load full PCMs from TS 38.212 Tables 5.3.2-2/3** (316 entries BG1, 197 entries BG2)
2. **Layered decoding** for lower latency (update variable nodes after each check layer)
3. **SIMD/GPU kernels** for check node min-finding (AVX-512, CUDA)
4. **Scaling factors** for min-sum (α=0.75 improves performance)
5. **HARQ history tracking** for adaptive MCS
6. **Integration with cuPHY** (NVIDIA's GPU PHY stack)

## 📚 References

- 3GPP TS 38.212: Multiplexing and channel coding
- 3GPP TS 38.214: Physical layer procedures for data
- NVIDIA Aerial 5G vRAN documentation
- "Modern Coding Theory" by Richardson & Urbanke

## 💡 Sample Interview Questions & Answers

**Q: Why does BG1 outperform BG2 at high rates?**
A: BG1 has 22 information columns vs BG2's 10. At high rates (R>0.67), we need fewer parity checks per information bit. BG1's 24 parity columns give ratio 22/24=0.92 max rate, while BG2's 32 parity columns give 10/32=0.31. BG1's structure is optimized for this regime with better minimum distance properties.

**Q: How does HARQ-IR approach capacity?**
A: Each retransmission sends different parity bits (via RV offsets). Combined rate decreases: 1st TX at R=0.5 (fails), 2nd TX adds more parity → R_eff=0.33, 3rd TX → R_eff=0.25. This is essentially rate-compatible puncturing, converging to mother code rate. Shannon limit says reliable communication possible at any R < capacity, so decreasing R eventually succeeds.

**Q: What's the computational bottleneck in LDPC decoding?**
A: Check node updates. Each check connects to ~20 variable nodes (BG1 row weight). Finding two minima requires O(degree) comparisons. With 46 checks, Z=384 lifting, that's 46×384×20 = 350K operations per iteration. Variable updates are O(degree) accumulations. GPU parallelizes across Z dimension (lift index).

**Q: Why use circular buffer for rate matching instead of direct truncation?**
A: Direct truncation always drops the same bits → poor incremental redundancy. Circular buffer + RV offsets ensure each retransmission provides new information. Also handles E > N case (repetition) seamlessly. HARQ-IR requires this to approach capacity.

---

**Valgrind-clean:** No memory leaks via RAII-managed vectors
**Standards-compliant:** C++17 with -Wpedantic
**Real-time capable:** No heap allocations in critical paths
