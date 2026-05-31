#include "../include/ldpc.h"
#include "../include/rate_match.h"
#include "../include/harq.h"
#include <iostream>
#include <fstream>
#include <cmath>
#include <random>
#include <iomanip>
#include <map>
#include <cstring>

using namespace nr_phy;

struct MCSEntry {
    int mcs_index;
    int q_m;
    float code_rate;
};

static const std::map<int, MCSEntry> MCS_TABLE = {
    {0,  {0,  2, 120.0f/1024}},
    {5,  {5,  2, 379.0f/1024}},
    {10, {10, 4, 340.0f/1024}},
    {16, {16, 4, 616.0f/1024}},
    {20, {20, 6, 616.0f/1024}},
    {28, {28, 6, 948.0f/1024}},
};

class AWGNChannel {
public:
    AWGNChannel(unsigned seed = 12345) : gen_(seed), normal_(0.0, 1.0) {}
    
    std::vector<float> add_noise(const std::vector<uint8_t>& bits, float snr_db) {
        float snr_linear = std::pow(10.0f, snr_db / 10.0f);
        float noise_sigma = 1.0f / std::sqrt(2.0f * snr_linear);
        
        std::vector<float> symbols(bits.size());
        for (size_t i = 0; i < bits.size(); ++i) {
            float symbol = (bits[i] == 0) ? 1.0f : -1.0f;
            float noise = noise_sigma * normal_(gen_);
            symbols[i] = symbol + noise;
        }
        return symbols;
    }
    
    std::vector<int8_t> symbols_to_llrs(const std::vector<float>& symbols, float snr_db) {
        float snr_linear = std::pow(10.0f, snr_db / 10.0f);
        float noise_var = 1.0f / (2.0f * snr_linear);
        
        std::vector<int8_t> llrs(symbols.size());
        for (size_t i = 0; i < symbols.size(); ++i) {
            float llr = 2.0f * symbols[i] / noise_var;
            if (llr > 127.0f) llr = 127.0f;
            if (llr < -127.0f) llr = -127.0f;
            llrs[i] = static_cast<int8_t>(std::round(llr));
        }
        return llrs;
    }
    
private:
    std::mt19937 gen_;
    std::normal_distribution<float> normal_;
};

void run_bler_sweep(int mcs, float snr_start, float snr_end, float snr_step, int num_frames) {
    if (MCS_TABLE.find(mcs) == MCS_TABLE.end()) {
        std::cerr << "Invalid MCS index: " << mcs << "\n";
        return;
    }
    
    const MCSEntry& mcs_entry = MCS_TABLE.at(mcs);
    
    std::cout << "\n=== BLER Sweep: MCS=" << mcs 
              << " (Q_m=" << mcs_entry.q_m 
              << ", R=" << mcs_entry.code_rate << ") ===\n";
    
    int tbs = 1000;
    BaseGraph bg = select_base_graph(tbs, mcs_entry.code_rate);
    std::cout << "Using " << (bg == BaseGraph::BG1 ? "BG1" : "BG2") << "\n";
    
    LDPCEncoder encoder(bg, tbs, mcs_entry.code_rate);
    int Z = encoder.get_lifting_factor();
    int K = encoder.get_info_length();
    int N = encoder.get_codeword_length();
    
    std::cout << "Code parameters: K=" << K << ", N=" << N << ", Z=" << Z << "\n";
    std::cout << "Actual code rate: " << static_cast<float>(K) / N << "\n\n";
    
    LDPCDecoder decoder(bg, Z, 50);
    RateMatcher rate_matcher(N, K, Z);
    
    int E = static_cast<int>(K / mcs_entry.code_rate);
    AWGNChannel channel;
    
    std::cout << std::setw(8) << "SNR(dB)" 
              << std::setw(12) << "BLER" 
              << std::setw(12) << "Errors"
              << std::setw(12) << "Frames"
              << std::setw(12) << "Avg Iter\n";
    std::cout << std::string(56, '-') << "\n";
    
    // Use simple array instead of vector for results to avoid reallocation
    int num_snr_points = static_cast<int>((snr_end - snr_start) / snr_step) + 2;
    float* snr_values = new float[num_snr_points];
    float* bler_values = new float[num_snr_points];
    int* error_counts = new int[num_snr_points];
    float* iter_values = new float[num_snr_points];
    
    int snr_idx = 0;
    
    for (float snr = snr_start; snr <= snr_end + 1e-5f && snr_idx < num_snr_points; snr += snr_step) {
        int block_errors = 0;
        int total_iters = 0;
        
        for (int frame = 0; frame < num_frames; ++frame) {
            std::vector<uint8_t> info_bits(tbs);
            for (int i = 0; i < tbs; ++i) {
                info_bits[i] = (frame * 7919 + i * 131) % 2;
            }
            
            auto codeword = encoder.encode(info_bits);
            auto matched_bits = rate_matcher.match(codeword, E, 0);
            auto symbols = channel.add_noise(matched_bits, snr);
            auto rx_llrs = channel.symbols_to_llrs(symbols, snr);
            auto full_llrs = rate_matcher.dematch(rx_llrs, E, 0);
            
            std::vector<uint8_t> decoded_bits;
            bool success = decoder.decode(full_llrs, decoded_bits);
            total_iters += decoder.get_num_iterations();
            
            if (!success) {
                block_errors++;
                continue;
            }
            
            bool error = false;
            for (int i = 0; i < tbs; ++i) {
                if (decoded_bits[i] != info_bits[i]) {
                    error = true;
                    break;
                }
            }
            
            if (error) {
                block_errors++;
            }
        }
        
        float bler = static_cast<float>(block_errors) / num_frames;
        float avg_iter = static_cast<float>(total_iters) / num_frames;
        
        snr_values[snr_idx] = snr;
        bler_values[snr_idx] = bler;
        error_counts[snr_idx] = block_errors;
        iter_values[snr_idx] = avg_iter;
        
        std::cout << std::setw(8) << std::fixed << std::setprecision(1) << snr
                  << std::setw(12) << std::scientific << std::setprecision(3) << bler
                  << std::setw(12) << block_errors
                  << std::setw(12) << num_frames
                  << std::setw(12) << std::fixed << std::setprecision(1) << avg_iter
                  << "\n";
        
        snr_idx++;
        
        if (bler < 1e-4f) {
            std::cout << "BLER threshold reached, stopping.\n";
            break;
        }
    }
    
    // Write CSV file
    char filename[64];
    std::sprintf(filename, "bler_mcs%d.csv", mcs);
    
    FILE* csv = std::fopen(filename, "w");
    if (!csv) {
        std::cerr << "Error: Could not open " << filename << "\n";
        goto cleanup;
    }
    
    std::fprintf(csv, "SNR_dB,BLER,BlockErrors,TotalFrames,AvgIterations\n");
    
    for (int i = 0; i < snr_idx; ++i) {
        std::fprintf(csv, "%.1f,%.6e,%d,%d,%.1f\n",
                    snr_values[i], bler_values[i], error_counts[i], 
                    num_frames, iter_values[i]);
    }
    
    std::fclose(csv);
    std::cout << "\nResults saved to " << filename << "\n";
    std::cout << "\n✅ BLER sweep completed successfully\n";

cleanup:
    delete[] snr_values;
    delete[] bler_values;
    delete[] error_counts;
    delete[] iter_values;
}

int main(int argc, char* argv[]) {
    int mcs = 5;
    float snr_start = -5.0f;
    float snr_end = 10.0f;
    float snr_step = 1.0f;
    int num_frames = 1000;
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--mcs" && i + 1 < argc) {
            mcs = std::stoi(argv[++i]);
        } else if (arg == "--snr-start" && i + 1 < argc) {
            snr_start = std::stof(argv[++i]);
        } else if (arg == "--snr-end" && i + 1 < argc) {
            snr_end = std::stof(argv[++i]);
        } else if (arg == "--snr-step" && i + 1 < argc) {
            snr_step = std::stof(argv[++i]);
        } else if (arg == "--frames" && i + 1 < argc) {
            num_frames = std::stoi(argv[++i]);
        } else if (arg == "--snr" && i + 1 < argc) {
            float snr = std::stof(argv[++i]);
            snr_start = snr_end = snr;
        }
    }
    
    std::cout << "5G NR BLER Test\n";
    std::cout << "===============\n";
    
    run_bler_sweep(mcs, snr_start, snr_end, snr_step, num_frames);
    
    return 0;
}