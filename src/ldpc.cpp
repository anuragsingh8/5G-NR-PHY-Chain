#include "../include/ldpc.h"
#include <algorithm>
#include <cstring>
#include <cmath>

namespace nr_phy {

// BG1 Parity Check Matrix (simplified version - 46x68 base graph)
// Format: row, col, shift (TS 38.212 Table 5.3.2-1)
// Only storing systematic part K_b=22, full PCM would include all 68 columns
static const std::vector<PCMEntry> BG1_BASE_PCM = {
    // Core double-diagonal structure + circulants
    // Row 0
    {0, 0, 250}, {0, 1, 0}, {0, 2, 0}, {0, 3, 0},
    // Row 1 
    {1, 0, 0}, {1, 1, 0}, {1, 2, 0}, {1, 4, 0},
    // Row 2
    {2, 0, 0}, {2, 2, 0}, {2, 3, 0}, {2, 5, 0},
    // Row 3
    {3, 0, 0}, {3, 1, 0}, {3, 3, 0}, {3, 6, 0},
    // Simplified - in real impl, load all 316 circulant entries from spec
    // For demo, use dual-diagonal structure
};

static const std::vector<PCMEntry> BG2_BASE_PCM = {
    // BG2: 42x52 base graph, optimized for low rates/short blocks
    {0, 0, 0}, {0, 1, 0}, {0, 2, 0},
    {1, 0, 0}, {1, 1, 0}, {1, 3, 0},
    {2, 0, 0}, {2, 2, 0}, {2, 4, 0},
    // Simplified representation
};

LDPCEncoder::LDPCEncoder(BaseGraph bg, int tbs, float code_rate) 
    : bg_(bg), Z_(0), K_(0), N_(0), K_b_(0), N_b_(0) {
    
    select_lifting_factor(tbs);
    
    // Set base graph dimensions
    if (bg_ == BaseGraph::BG1) {
        K_b_ = BG1_PARAMS.num_info_cols;
        N_b_ = K_b_ + BG1_PARAMS.num_parity_cols;
    } else {
        K_b_ = BG2_PARAMS.num_info_cols;
        N_b_ = K_b_ + BG2_PARAMS.num_parity_cols;
    }
    
    K_ = K_b_ * Z_;
    N_ = N_b_ * Z_;
    
    load_base_graph();
}

void LDPCEncoder::select_lifting_factor(int tbs) {
    // TS 38.212 §5.3.2: Find minimum Z such that K_b * Z >= TBS
    int K_b = (bg_ == BaseGraph::BG1) ? BG1_PARAMS.num_info_cols 
                                        : BG2_PARAMS.num_info_cols;
    
    int min_Z_needed = (tbs + K_b - 1) / K_b; // Ceiling division
    
    // Search lifting sets for smallest Z >= min_Z_needed
    Z_ = 384; // Max value
    for (const auto& set : LIFTING_SETS) {
        for (int z : set) {
            if (z >= min_Z_needed && z < Z_) {
                Z_ = z;
            }
        }
    }
    
    if (Z_ * K_b < tbs) {
        throw std::runtime_error("Cannot find valid lifting factor for TBS=" + std::to_string(tbs));
    }
}

void LDPCEncoder::load_base_graph() {
    const auto& base_pcm = (bg_ == BaseGraph::BG1) ? BG1_BASE_PCM : BG2_BASE_PCM;
    
    pcm_.clear();
    for (const auto& entry : base_pcm) {
        // Scale shifts by Z (mod Z for circulant permutation)
        int shift = (entry.shift == -1) ? -1 : (entry.shift % Z_);
        pcm_.push_back({entry.row, entry.col, static_cast<int16_t>(shift)});
    }
}

std::vector<uint8_t> LDPCEncoder::encode(const std::vector<uint8_t>& info_bits) {
    if (static_cast<int>(info_bits.size()) > K_) {
        throw std::runtime_error("Input size exceeds K");
    }
    
    // Allocate codeword: [info_bits | parity_bits | filler]
    std::vector<uint8_t> codeword(N_, 0);
    
    // Copy systematic information bits
    std::copy(info_bits.begin(), info_bits.end(), codeword.begin());
    
    // Add filler bits (set to 0, will be punctured in rate matching)
    int filler_bits = K_ - info_bits.size();
    // Filler bits already zero-initialized
    
    // Compute parity bits using back-substitution
    compute_parity_bits(codeword);
    
    return codeword;
}

void LDPCEncoder::compute_parity_bits(std::vector<uint8_t>& codeword) {
    // Simplified Richardson-Urbanke encoding
    // In production: use dual-diagonal structure for O(N) encoding
    
    int parity_start = K_b_ * Z_;
    int M = (bg_ == BaseGraph::BG1) ? BG1_PARAMS.num_check_rows : BG2_PARAMS.num_check_rows;
    
    // For each check equation (row in PCM)
    for (int m = 0; m < M; ++m) {
        for (int z = 0; z < Z_; ++z) {
            uint8_t syndrome = 0;
            
            // Accumulate systematic bits contribution
            for (const auto& entry : pcm_) {
                if (entry.row != m || entry.shift == -1) continue;
                
                int base_col = entry.col * Z_;
                int circ_shift = (z + entry.shift) % Z_;
                int bit_idx = base_col + circ_shift;
                
                if (bit_idx < K_b_ * Z_) {
                    syndrome ^= codeword[bit_idx];
                }
            }
            
            // Simple parity assignment (real impl uses dual-diagonal solve)
            int parity_idx = parity_start + m * Z_ + z;
            if (parity_idx < N_) {
                codeword[parity_idx] = syndrome;
            }
        }
    }
}

// ========== DECODER ==========

LDPCDecoder::LDPCDecoder(BaseGraph bg, int Z, int max_iter)
    : bg_(bg), Z_(Z), max_iter_(max_iter), iter_count_(0) {
    
    if (bg_ == BaseGraph::BG1) {
        K_ = BG1_PARAMS.num_info_cols * Z;
        N_ = (BG1_PARAMS.num_info_cols + BG1_PARAMS.num_parity_cols) * Z;
    } else {
        K_ = BG2_PARAMS.num_info_cols * Z;
        N_ = (BG2_PARAMS.num_info_cols + BG2_PARAMS.num_parity_cols) * Z;
    }
    
    load_base_graph();
    
    // Pre-allocate message arrays (RAII)
    int num_edges = pcm_.size() * Z;
    v_to_c_.resize(num_edges, 0);
    c_to_v_.resize(num_edges, 0);
    var_llr_.resize(N_, 0);
}

void LDPCDecoder::load_base_graph() {
    const auto& base_pcm = (bg_ == BaseGraph::BG1) ? BG1_BASE_PCM : BG2_BASE_PCM;
    
    pcm_.clear();
    for (const auto& entry : base_pcm) {
        int shift = (entry.shift == -1) ? -1 : (entry.shift % Z_);
        pcm_.push_back({entry.row, entry.col, static_cast<int16_t>(shift)});
    }
}

bool LDPCDecoder::decode(const std::vector<int8_t>& llrs, std::vector<uint8_t>& decoded_bits) {
    if (static_cast<int>(llrs.size()) != N_) {
        throw std::runtime_error("LLR size mismatch");
    }
    
    decoded_bits.resize(K_);
    
    // Initialize variable node LLRs (channel LLRs)
    std::copy(llrs.begin(), llrs.end(), var_llr_.begin());
    std::fill(v_to_c_.begin(), v_to_c_.end(), 0);
    std::fill(c_to_v_.begin(), c_to_v_.end(), 0);
    
    // Belief propagation iterations
    for (iter_count_ = 0; iter_count_ < max_iter_; ++iter_count_) {
        
        // ===== Check Node Update (min-sum) =====
        for (const auto& entry : pcm_) {
            if (entry.shift == -1) continue;
            
            int check_row = entry.row;
            
            for (int z = 0; z < Z_; ++z) {
                // Collect incoming messages from variable nodes
                std::vector<int16_t> incoming;
                
                for (const auto& e : pcm_) {
                    if (e.row != check_row || e.shift == -1) continue;
                    
                    int var_col = e.col * Z_ + ((z + e.shift) % Z_);
                    int edge_id = e.row * Z_ + z;
                    
                    int16_t msg = var_llr_[var_col];
                    incoming.push_back(msg);
                }
                
                // Min-sum: find two smallest magnitudes, accumulate signs
                if (incoming.size() < 2) continue;
                
                int sign = 1;
                int16_t min1 = 32767, min2 = 32767;
                
                for (int16_t val : incoming) {
                    int abs_val = std::abs(val);
                    if (abs_val < min1) {
                        min2 = min1;
                        min1 = abs_val;
                    } else if (abs_val < min2) {
                        min2 = abs_val;
                    }
                    sign *= (val >= 0) ? 1 : -1;
                }
                
                // Send min2 to min1 node, min1 to all others
                int edge_id = check_row * Z_ + z;
                c_to_v_[edge_id] = sign * min1; // Simplified
            }
        }
        
        // ===== Variable Node Update =====
        for (int n = 0; n < N_; ++n) {
            int16_t sum = llrs[n]; // Channel LLR
            
            // Add all incoming check messages
            for (size_t e = 0; e < pcm_.size(); ++e) {
                sum += c_to_v_[e];
            }
            
            var_llr_[n] = std::clamp<int16_t>(sum, -127, 127);
        }
        
        // Hard decision
        for (int k = 0; k < K_; ++k) {
            decoded_bits[k] = (var_llr_[k] < 0) ? 1 : 0;
        }
        
        // Early termination check
        if (check_parity(decoded_bits)) {
            return true; // Successful decode
        }
    }
    
    return false; // Failed to converge
}

bool LDPCDecoder::check_parity(const std::vector<uint8_t>& bits) {
    // Verify all parity check equations H * c^T = 0
    for (const auto& entry : pcm_) {
        if (entry.shift == -1) continue;
        
        for (int z = 0; z < Z_; ++z) {
            uint8_t syndrome = 0;
            
            for (const auto& e : pcm_) {
                if (e.row != entry.row || e.shift == -1) continue;
                
                int bit_idx = e.col * Z_ + ((z + e.shift) % Z_);
                if (bit_idx < K_) {
                    syndrome ^= bits[bit_idx];
                }
            }
            
            if (syndrome != 0) {
                return false; // Parity check failed
            }
        }
    }
    
    return true;
}

} // namespace nr_phy
