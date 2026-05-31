#pragma once

#include <vector>
#include <cstdint>
#include <memory>

namespace nr_phy {

// HARQ Soft Combining: Incremental Redundancy (IR)
// Accumulates LLRs across multiple HARQ transmissions

class HARQCombiner {
public:
    HARQCombiner(int N_codeword, int max_transmissions = 4);
    
    // Add new transmission with RV and E bits
    void add_transmission(const std::vector<int8_t>& llrs, int E, int rv);
    
    // Get combined LLRs for decoder input
    std::vector<int8_t> get_combined_llrs() const { return combined_llrs_; }
    
    // Reset for new HARQ process
    void reset();
    
    int get_num_transmissions() const { return num_tx_; }
    float get_effective_code_rate(int K) const;
    
private:
    int N_;              // Codeword length
    int max_tx_;         // Max HARQ transmissions
    int num_tx_;         // Current transmissions
    int total_bits_rx_;  // Total E bits received
    
    std::vector<int8_t> combined_llrs_;   // Accumulated LLRs
    std::vector<int16_t> llr_counts_;     // # times each position received
};

// HARQ Process Manager (8 parallel processes per UE)
class HARQProcessManager {
public:
    HARQProcessManager(int num_processes = 8, int N_codeword = 8448);
    
    HARQCombiner& get_process(int process_id);
    void reset_process(int process_id);
    void reset_all();
    
private:
    std::vector<std::unique_ptr<HARQCombiner>> processes_;
};

} // namespace nr_phy
