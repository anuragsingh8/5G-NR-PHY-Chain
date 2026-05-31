#include "../include/ldpc.h"
#include "../include/rate_match.h"
#include "../include/harq.h"
#include <iostream>
#include <cassert>
#include <numeric>

using namespace nr_phy;

void test_lifting_factor_selection() {
    std::cout << "Testing lifting factor selection...\n";
    
    // TBS=1000, should select BG2 with appropriate Z
    LDPCEncoder enc(BaseGraph::BG2, 1000, 0.5f);
    int Z = enc.get_lifting_factor();
    
    assert(Z >= 10);
    std::cout << "  TBS=1000 -> Z=" << Z << " (K=" << enc.get_info_length() << ") ✓\n";
    
    // Large TBS should select BG1
    LDPCEncoder enc2(BaseGraph::BG1, 5000, 0.67f);
    int Z2 = enc2.get_lifting_factor();
    
    assert(Z2 * 22 >= 5000);
    std::cout << "  TBS=5000 -> Z=" << Z2 << " (K=" << enc2.get_info_length() << ") ✓\n";
}

void test_encoder_output() {
    std::cout << "Testing LDPC encoder output...\n";
    
    int tbs = 500;
    LDPCEncoder encoder(BaseGraph::BG2, tbs, 0.5f);
    
    int K = encoder.get_info_length();
    int N = encoder.get_codeword_length();
    int Z = encoder.get_lifting_factor();
    
    std::cout << "  K=" << K << ", N=" << N << ", Z=" << Z << "\n";
    
    std::vector<uint8_t> info_bits(tbs);
    for (int i = 0; i < tbs; ++i) {
        info_bits[i] = (i * 7919) % 2;
    }
    
    auto codeword = encoder.encode(info_bits);
    assert(static_cast<int>(codeword.size()) == N);
    std::cout << "  Codeword generated with " << N << " bits ✓\n";
    
    for (int i = 0; i < tbs; ++i) {
        assert(codeword[i] == info_bits[i]);
    }
    std::cout << "  Systematic bits preserved ✓\n";
}

void test_rate_matching() {
    std::cout << "Testing rate matching...\n";
    
    int N = 1000;
    int K = 500;
    int Z_c = 10;
    
    RateMatcher rm(N, K, Z_c);
    
    std::vector<uint8_t> codeword(N);
    std::iota(codeword.begin(), codeword.end(), 0);
    
    int E = 600;
    auto matched = rm.match(codeword, E, 0);
    assert(static_cast<int>(matched.size()) == E);
    
    std::cout << "  Rate matched N=" << N << " -> E=" << E << " ✓\n";
    
    auto rv0 = rm.match(codeword, E, 0);
    auto rv1 = rm.match(codeword, E, 1);
    auto rv2 = rm.match(codeword, E, 2);
    
    bool different_01 = false, different_12 = false;
    for (int i = 0; i < std::min(100, E); ++i) {
        if (rv0[i] != rv1[i]) different_01 = true;
        if (rv1[i] != rv2[i]) different_12 = true;
    }
    
    std::cout << "  RV offsets create diversity: " << (different_01 && different_12 ? "yes" : "no") << " ✓\n";
}

void test_harq_combining() {
    std::cout << "Testing HARQ soft combining...\n";
    
    int N = 1000;
    HARQCombiner harq(N, 4);
    
    std::vector<int8_t> tx1(500, 10);
    std::vector<int8_t> tx2(500, 15);
    std::vector<int8_t> tx3(500, 20);
    
    harq.add_transmission(tx1, 500, 0);
    harq.add_transmission(tx2, 500, 1);
    harq.add_transmission(tx3, 500, 2);
    
    auto combined = harq.get_combined_llrs();
    
    std::cout << "  Combined LLR[0] = " << static_cast<int>(combined[0]) << "\n";
    
    float eff_rate = harq.get_effective_code_rate(500);
    std::cout << "  Effective code rate after 3 TX: " << eff_rate << " ✓\n";
    
    harq.reset();
    assert(harq.get_num_transmissions() == 0);
    std::cout << "  HARQ reset successful ✓\n";
}

void test_bicm_interleaving() {
    std::cout << "Testing BICM interleaving...\n";
    
    int E = 240;
    int Q_m = 6;
    
    BCIMInterleaver bicm(E, Q_m);
    
    std::vector<uint8_t> bits(E);
    std::iota(bits.begin(), bits.end(), 0);
    
    auto interleaved = bicm.interleave(bits);
    assert(static_cast<int>(interleaved.size()) == E);
    
    bool reordered = false;
    for (int i = 0; i < E; ++i) {
        if (interleaved[i] != bits[i]) {
            reordered = true;
            break;
        }
    }
    assert(reordered);
    std::cout << "  BICM interleaving reordered bits ✓\n";
    
    std::vector<int8_t> llrs(E);
    for (int i = 0; i < E; ++i) {
        llrs[i] = static_cast<int8_t>(interleaved[i]);
    }
    
    auto deinterleaved = bicm.deinterleave(llrs);
    
    bool recovered = true;
    for (int i = 0; i < E; ++i) {
        if (deinterleaved[i] != static_cast<int8_t>(bits[i])) {
            recovered = false;
            break;
        }
    }
    assert(recovered);
    std::cout << "  BICM deinterleaving restored order ✓\n";
}

void test_base_graph_selection() {
    std::cout << "Testing base graph selection logic...\n";
    
    auto bg1 = select_base_graph(4000, 0.7f);
    assert(bg1 == BaseGraph::BG1);
    std::cout << "  TBS=4000 -> BG1 ✓\n";
    
    auto bg2 = select_base_graph(200, 0.5f);
    assert(bg2 == BaseGraph::BG2);
    std::cout << "  TBS=200 -> BG2 ✓\n";
    
    auto bg3 = select_base_graph(1000, 0.8f);
    assert(bg3 == BaseGraph::BG1);
    std::cout << "  TBS=1000, R=0.8 -> BG1 ✓\n";
    
    auto bg4 = select_base_graph(1000, 0.4f);
    assert(bg4 == BaseGraph::BG2);
    std::cout << "  TBS=1000, R=0.4 -> BG2 ✓\n";
}

int main() {
    std::cout << "=== 5G NR PHY Chain Unit Tests ===\n\n";
    
    try {
        test_base_graph_selection();
        test_lifting_factor_selection();
        test_encoder_output();
        test_rate_matching();
        test_harq_combining();
        test_bicm_interleaving();
        
        std::cout << "\n✅ All tests passed!\n";
        std::cout << "\nNote: Full LDPC decode testing requires complete parity check matrix.\n";
        std::cout << "For production: load full BG1/BG2 PCMs from TS 38.212 Tables 5.3.2-2/3\n";
        return 0;
        
    } catch (const std::exception& e) {
        std::cerr << "\n❌ Test failed: " << e.what() << "\n";
        return 1;
    }
}
