#pragma once

#include <vector>
#include <cstdint>
#include <array>
#include <stdexcept>

namespace nr_phy {

// TS 38.212 Table 5.3.2-1: Lifting factors Z = {2, 3, ..., 384}
// Organized in 8 sets for efficient Z selection
constexpr std::array<std::array<int, 8>, 8> LIFTING_SETS = {{
    {2,   4,   8,   16,  32,  64,  128, 256},
    {3,   6,   12,  24,  48,  96,  192, 384},
    {5,   10,  20,  40,  80,  160, 320, -1},
    {7,   14,  28,  56,  112, 224, -1,  -1},
    {9,   18,  36,  72,  144, 288, -1,  -1},
    {11,  22,  44,  88,  176, 352, -1,  -1},
    {13,  26,  52,  104, 208, -1,  -1,  -1},
    {15,  30,  60,  120, 240, -1,  -1,  -1}
}};

// Base Graph parameters
struct BaseGraphParams {
    int n_cb_max;     // Maximum code block size (bits)
    int k_cb;         // Information bits per CB
    int num_info_cols; // K columns
    int num_parity_cols; // N-K columns
    int num_check_rows; // M rows
    int rate_den;      // Rate denominator for selection
};

constexpr BaseGraphParams BG1_PARAMS = {8448, 0, 22, 24, 46, 3}; // R >= 1/3
constexpr BaseGraphParams BG2_PARAMS = {3840, 0, 10, 32, 42, 5}; // R >= 1/5

enum class BaseGraph { BG1, BG2 };

// Compact PCM representation: (row_idx, col_idx, shift_value)
struct PCMEntry {
    uint8_t row;
    uint8_t col;
    int16_t shift; // -1 means no connection (zero)
};

class LDPCEncoder {
public:
    LDPCEncoder(BaseGraph bg, int tbs, float code_rate);
    
    // Encode K information bits → N codeword bits (including filler)
    std::vector<uint8_t> encode(const std::vector<uint8_t>& info_bits);
    
    int get_lifting_factor() const { return Z_; }
    int get_codeword_length() const { return N_; }
    int get_info_length() const { return K_; }
    BaseGraph get_base_graph() const { return bg_; }
    
private:
    BaseGraph bg_;
    int Z_;           // Lifting factor
    int K_;           // Information bits (K = K_b * Z)
    int N_;           // Codeword bits (N = N_b * Z)
    int K_b_;         // Base graph K columns
    int N_b_;         // Base graph N columns
    
    std::vector<PCMEntry> pcm_;
    
    void select_lifting_factor(int tbs);
    void load_base_graph();
    void compute_parity_bits(std::vector<uint8_t>& codeword);
};

class LDPCDecoder {
public:
    LDPCDecoder(BaseGraph bg, int Z, int max_iter = 50);
    
    // Min-sum belief propagation: LLRs → decoded bits
    // Returns true if early termination (parity check satisfied)
    bool decode(const std::vector<int8_t>& llrs, std::vector<uint8_t>& decoded_bits);
    
    int get_num_iterations() const { return iter_count_; }
    
private:
    BaseGraph bg_;
    int Z_;
    int K_;
    int N_;
    int max_iter_;
    int iter_count_;
    
    std::vector<PCMEntry> pcm_;
    
    // Message passing arrays (RAII managed)
    std::vector<int16_t> v_to_c_;  // Variable → Check messages
    std::vector<int16_t> c_to_v_;  // Check → Variable messages
    std::vector<int16_t> var_llr_; // Variable node LLRs
    
    void load_base_graph();
    bool check_parity(const std::vector<uint8_t>& bits);
    int min_sum_check_node(const std::vector<int16_t>& inputs);
};

// Utility: select BG1 or BG2 based on TBS and code rate (TS 38.212 §6.2.2)
inline BaseGraph select_base_graph(int tbs, float code_rate) {
    if (tbs >= 3824) {
        return BaseGraph::BG1;
    } else if (tbs <= 292) {
        return BaseGraph::BG2;
    } else {
        // 293 <= TBS < 3824: use rate threshold
        return (code_rate >= 0.67f) ? BaseGraph::BG1 : BaseGraph::BG2;
    }
}

} // namespace nr_phy
