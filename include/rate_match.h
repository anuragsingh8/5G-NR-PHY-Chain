#pragma once

#include <vector>
#include <cstdint>
#include <array>

namespace nr_phy {

// TS 38.212 §5.4.2: Rate Matching
// Circular buffer with sub-block interleaving and bit selection

class RateMatcher {
public:
    RateMatcher(int N, int K, int Z_c);
    
    // Rate match: N codeword bits → E output bits for transmission
    // RV ∈ {0, 1, 2, 3} for HARQ redundancy versions
    std::vector<uint8_t> match(const std::vector<uint8_t>& codeword, int E, int rv);
    
    // Rate de-match: E received LLRs → N LLR positions (with erasures)
    std::vector<int8_t> dematch(const std::vector<int8_t>& llrs, int E, int rv);
    
    int get_circular_buffer_size() const { return N_cb_; }
    
private:
    int N_;       // Codeword length
    int K_;       // Information bits
    int Z_c_;     // Lifting factor
    int N_cb_;    // Circular buffer size
    
    std::array<int, 4> rv_offsets_; // Starting positions for RV 0,1,2,3
    
    void compute_rv_offsets();
    void sub_block_interleave(std::vector<uint8_t>& bits);
    void sub_block_deinterleave(std::vector<int8_t>& llrs);
};

// Bit-interleaved coded modulation (BICM) - scrambling before modulation
class BCIMInterleaver {
public:
    BCIMInterleaver(int E, int Q_m); // E bits, Q_m bits/symbol
    
    std::vector<uint8_t> interleave(const std::vector<uint8_t>& bits);
    std::vector<int8_t> deinterleave(const std::vector<int8_t>& llrs);
    
private:
    int E_;
    int Q_m_; // Modulation order (2=QPSK, 4=16QAM, 6=64QAM, 8=256QAM)
};

} // namespace nr_phy
