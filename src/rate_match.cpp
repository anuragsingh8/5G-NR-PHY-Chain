#include "../include/rate_match.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace nr_phy {

RateMatcher::RateMatcher(int N, int K, int Z_c) 
    : N_(N), K_(K), Z_c_(Z_c), N_cb_(0) {
    
    // TS 38.212 §5.4.2.1: Circular buffer size
    // N_cb = min(N, 25344) for BG1 with limited buffer
    // For flexible impl, use full codeword
    N_cb_ = N_;
    
    compute_rv_offsets();
}

void RateMatcher::compute_rv_offsets() {
    // TS 38.212 Table 5.4.2.1-2: RV starting positions
    // k0 = 17 * Z_c * floor(rv * N_cb / (8 * Z_c * ceil(N_cb / (8 * Z_c))))
    
    int n_groups = (N_cb_ + 8 * Z_c_ - 1) / (8 * Z_c_); // ceil(N_cb / 8Z_c)
    
    rv_offsets_[0] = 0; // RV=0 starts at beginning
    
    for (int rv = 1; rv < 4; ++rv) {
        int k0_group = (rv * n_groups) / 4; // Integer division
        rv_offsets_[rv] = k0_group * 8 * Z_c_;
        
        // Ensure within circular buffer
        rv_offsets_[rv] = rv_offsets_[rv] % N_cb_;
    }
}

std::vector<uint8_t> RateMatcher::match(const std::vector<uint8_t>& codeword, int E, int rv) {
    if (static_cast<int>(codeword.size()) != N_) {
        throw std::runtime_error("Codeword size mismatch");
    }
    
    std::vector<uint8_t> output(E);
    
    // Sub-block interleaving (TS 38.212 §5.4.2.2)
    std::vector<uint8_t> interleaved = codeword;
    sub_block_interleave(interleaved);
    
    // Circular buffer bit selection starting from RV offset
    int k0 = rv_offsets_[rv];
    
    for (int i = 0; i < E; ++i) {
        int circ_idx = (k0 + i) % N_cb_;
        output[i] = interleaved[circ_idx];
    }
    
    return output;
}

std::vector<int8_t> RateMatcher::dematch(const std::vector<int8_t>& llrs, int E, int rv) {
    // Initialize with erasures (LLR=0 means no information)
    std::vector<int8_t> output(N_, 0);
    
    int k0 = rv_offsets_[rv];
    
    // Place received LLRs in circular buffer positions
    for (int i = 0; i < E && i < static_cast<int>(llrs.size()); ++i) {
        int circ_idx = (k0 + i) % N_cb_;
        output[circ_idx] = llrs[i];
    }
    
    // Reverse sub-block interleaving
    sub_block_deinterleave(output);
    
    return output;
}

void RateMatcher::sub_block_interleave(std::vector<uint8_t>& bits) {
    // TS 38.212 §5.4.2.2: Column-row permutation within sub-blocks
    // Simplified: in production, split into systematic/parity1/parity2 sub-blocks
    
    if (bits.size() != static_cast<size_t>(N_)) return;
    
    // Column permutation pattern for interleaving
    int num_cols = 32; // Standard sub-block interleaver width
    int num_rows = (N_ + num_cols - 1) / num_cols;
    
    std::vector<uint8_t> temp(N_);
    
    for (int i = 0; i < N_; ++i) {
        int row = i / num_cols;
        int col = i % num_cols;
        
        // Interleaved position (write by column, read by row)
        int interleaved_pos = col * num_rows + row;
        if (interleaved_pos < N_) {
            temp[interleaved_pos] = bits[i];
        }
    }
    
    bits = temp;
}

void RateMatcher::sub_block_deinterleave(std::vector<int8_t>& llrs) {
    if (llrs.size() != static_cast<size_t>(N_)) return;
    
    int num_cols = 32;
    int num_rows = (N_ + num_cols - 1) / num_cols;
    
    std::vector<int8_t> temp(N_);
    
    for (int i = 0; i < N_; ++i) {
        int col = i / num_rows;
        int row = i % num_rows;
        
        int original_pos = row * num_cols + col;
        if (original_pos < N_) {
            temp[original_pos] = llrs[i];
        }
    }
    
    llrs = temp;
}

// ========== BICM INTERLEAVER ==========

BCIMInterleaver::BCIMInterleaver(int E, int Q_m) : E_(E), Q_m_(Q_m) {
    if (E_ % Q_m_ != 0) {
        throw std::runtime_error("E must be divisible by Q_m for BICM");
    }
}

std::vector<uint8_t> BCIMInterleaver::interleave(const std::vector<uint8_t>& bits) {
    // TS 38.211 §7.3.1.3: Bit interleaving within symbols
    int num_symbols = E_ / Q_m_;
    std::vector<uint8_t> output(E_);
    
    for (int s = 0; s < num_symbols; ++s) {
        for (int b = 0; b < Q_m_; ++b) {
            // Map bit b of symbol s
            int input_idx = s * Q_m_ + b;
            int output_idx = b * num_symbols + s;
            
            if (input_idx < static_cast<int>(bits.size()) && output_idx < E_) {
                output[output_idx] = bits[input_idx];
            }
        }
    }
    
    return output;
}

std::vector<int8_t> BCIMInterleaver::deinterleave(const std::vector<int8_t>& llrs) {
    int num_symbols = E_ / Q_m_;
    std::vector<int8_t> output(E_);
    
    for (int s = 0; s < num_symbols; ++s) {
        for (int b = 0; b < Q_m_; ++b) {
            int interleaved_idx = b * num_symbols + s;
            int output_idx = s * Q_m_ + b;
            
            if (interleaved_idx < static_cast<int>(llrs.size()) && output_idx < E_) {
                output[output_idx] = llrs[interleaved_idx];
            }
        }
    }
    
    return output;
}

} // namespace nr_phy
