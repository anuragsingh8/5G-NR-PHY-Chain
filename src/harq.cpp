#include "../include/harq.h"
#include "../include/rate_match.h"
#include <algorithm>
#include <stdexcept>

namespace nr_phy {

HARQCombiner::HARQCombiner(int N_codeword, int max_transmissions)
    : N_(N_codeword), max_tx_(max_transmissions), num_tx_(0), total_bits_rx_(0) {
    
    combined_llrs_.resize(N_, 0);
    llr_counts_.resize(N_, 0);
}

void HARQCombiner::add_transmission(const std::vector<int8_t>& llrs, int E, int rv) {
    if (num_tx_ >= max_tx_) {
        throw std::runtime_error("Maximum HARQ transmissions exceeded");
    }
    
    if (static_cast<int>(llrs.size()) != E) {
        throw std::runtime_error("LLR size does not match E");
    }
    
    // Map received LLRs to codeword positions based on RV offset
    // This requires knowledge of rate matching pattern
    // For simplicity, assume llrs cover first E positions cyclically
    
    for (int i = 0; i < E; ++i) {
        int pos = i % N_; // Simplified circular mapping
        
        // Soft combining: accumulate LLRs with saturation
        int32_t sum = static_cast<int32_t>(combined_llrs_[pos]) + llrs[i];
        
        // Saturate to int8_t range to prevent overflow
        combined_llrs_[pos] = static_cast<int8_t>(std::clamp(sum, static_cast<int32_t>(-127), static_cast<int32_t>(127)));
        llr_counts_[pos]++;
    }
    
    num_tx_++;
    total_bits_rx_ += E;
}

void HARQCombiner::reset() {
    std::fill(combined_llrs_.begin(), combined_llrs_.end(), 0);
    std::fill(llr_counts_.begin(), llr_counts_.end(), 0);
    num_tx_ = 0;
    total_bits_rx_ = 0;
}

float HARQCombiner::get_effective_code_rate(int K) const {
    if (total_bits_rx_ == 0) return 0.0f;
    return static_cast<float>(K) / total_bits_rx_;
}

// ========== HARQ PROCESS MANAGER ==========

HARQProcessManager::HARQProcessManager(int num_processes, int N_codeword) {
    processes_.reserve(num_processes);
    
    for (int i = 0; i < num_processes; ++i) {
        processes_.emplace_back(std::make_unique<HARQCombiner>(N_codeword));
    }
}

HARQCombiner& HARQProcessManager::get_process(int process_id) {
    if (process_id < 0 || process_id >= static_cast<int>(processes_.size())) {
        throw std::runtime_error("Invalid HARQ process ID");
    }
    return *processes_[process_id];
}

void HARQProcessManager::reset_process(int process_id) {
    if (process_id < 0 || process_id >= static_cast<int>(processes_.size())) {
        throw std::runtime_error("Invalid HARQ process ID");
    }
    processes_[process_id]->reset();
}

void HARQProcessManager::reset_all() {
    for (auto& proc : processes_) {
        proc->reset();
    }
}

} // namespace nr_phy
