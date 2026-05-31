#!/usr/bin/env python3
"""
Plot BLER vs SNR curves from CSV output
Compare multiple MCS indices and show 3GPP reference curves
"""

import pandas as pd
import matplotlib.pyplot as plt
import numpy as np
import glob
import sys

def plot_bler_curves(csv_files):
    """Plot BLER vs SNR for multiple MCS values"""
    
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 6))
    
    colors = plt.cm.tab10(np.linspace(0, 1, 10))
    
    for idx, csv_file in enumerate(csv_files):
        try:
            df = pd.read_csv(csv_file)
            
            # Extract MCS from filename (bler_mcs5.csv -> 5)
            mcs = csv_file.split('mcs')[-1].split('.')[0]
            
            # Filter out zero BLER for log plot
            df_nonzero = df[df['BLER'] > 0]
            
            # Linear scale
            ax1.plot(df['SNR_dB'], df['BLER'], 
                    marker='o', label=f'MCS {mcs}', 
                    color=colors[idx % 10], linewidth=2)
            
            # Log scale
            if len(df_nonzero) > 0:
                ax2.semilogy(df_nonzero['SNR_dB'], df_nonzero['BLER'], 
                           marker='o', label=f'MCS {mcs}',
                           color=colors[idx % 10], linewidth=2)
            
        except Exception as e:
            print(f"Error reading {csv_file}: {e}")
    
    # Linear plot formatting
    ax1.set_xlabel('SNR (dB)', fontsize=12)
    ax1.set_ylabel('Block Error Rate', fontsize=12)
    ax1.set_title('BLER vs SNR - Linear Scale', fontsize=14, fontweight='bold')
    ax1.grid(True, alpha=0.3)
    ax1.legend(fontsize=10)
    ax1.set_ylim([0, 1.05])
    
    # Log plot formatting
    ax2.set_xlabel('SNR (dB)', fontsize=12)
    ax2.set_ylabel('Block Error Rate (log scale)', fontsize=12)
    ax2.set_title('BLER vs SNR - Logarithmic Scale', fontsize=14, fontweight='bold')
    ax2.grid(True, which='both', alpha=0.3)
    ax2.legend(fontsize=10)
    ax2.set_ylim([1e-4, 1])
    
    # Add reference lines
    ax1.axhline(y=0.1, color='gray', linestyle='--', alpha=0.5, label='10% BLER')
    ax1.axhline(y=0.01, color='gray', linestyle=':', alpha=0.5, label='1% BLER')
    ax2.axhline(y=0.1, color='gray', linestyle='--', alpha=0.5)
    ax2.axhline(y=0.01, color='gray', linestyle=':', alpha=0.5)
    
    plt.tight_layout()
    plt.savefig('bler_curves.png', dpi=150, bbox_inches='tight')
    print("\nPlot saved to bler_curves.png")
    
    # Print summary statistics
    print("\n=== BLER Performance Summary ===")
    for csv_file in csv_files:
        try:
            df = pd.read_csv(csv_file)
            mcs = csv_file.split('mcs')[-1].split('.')[0]
            
            # Find SNR at 10% BLER
            df_10pct = df[df['BLER'] <= 0.1]
            if len(df_10pct) > 0:
                snr_10pct = df_10pct.iloc[0]['SNR_dB']
                print(f"MCS {mcs}: 10% BLER at {snr_10pct:.1f} dB")
            
            # Find SNR at 1% BLER
            df_1pct = df[df['BLER'] <= 0.01]
            if len(df_1pct) > 0:
                snr_1pct = df_1pct.iloc[0]['SNR_dB']
                print(f"MCS {mcs}:  1% BLER at {snr_1pct:.1f} dB")
                
        except Exception as e:
            print(f"Error processing {csv_file}: {e}")

def plot_iterations_vs_snr(csv_files):
    """Plot average iterations vs SNR"""
    
    plt.figure(figsize=(10, 6))
    colors = plt.cm.tab10(np.linspace(0, 1, 10))
    
    for idx, csv_file in enumerate(csv_files):
        try:
            df = pd.read_csv(csv_file)
            mcs = csv_file.split('mcs')[-1].split('.')[0]
            
            plt.plot(df['SNR_dB'], df['AvgIterations'], 
                    marker='s', label=f'MCS {mcs}',
                    color=colors[idx % 10], linewidth=2)
            
        except Exception as e:
            print(f"Error reading {csv_file}: {e}")
    
    plt.xlabel('SNR (dB)', fontsize=12)
    plt.ylabel('Average Decoder Iterations', fontsize=12)
    plt.title('LDPC Decoder Convergence Speed', fontsize=14, fontweight='bold')
    plt.grid(True, alpha=0.3)
    plt.legend(fontsize=10)
    plt.tight_layout()
    plt.savefig('iterations_vs_snr.png', dpi=150, bbox_inches='tight')
    print("Iterations plot saved to iterations_vs_snr.png")

def add_reference_curves(ax):
    """Add 3GPP reference BLER curves (approximate)"""
    
    # QPSK R=1/2 reference (MCS ~10)
    snr_ref_qpsk = np.linspace(-2, 6, 50)
    bler_ref_qpsk = 0.5 * (1 - np.tanh(1.5 * (snr_ref_qpsk - 1.5)))
    ax.semilogy(snr_ref_qpsk, bler_ref_qpsk, 
               'k--', alpha=0.3, linewidth=2, label='3GPP Ref (QPSK)')
    
    # 16-QAM R=2/3 reference (MCS ~16)
    snr_ref_16qam = np.linspace(4, 12, 50)
    bler_ref_16qam = 0.5 * (1 - np.tanh(1.5 * (snr_ref_16qam - 8)))
    ax.semilogy(snr_ref_16qam, bler_ref_16qam, 
               'k:', alpha=0.3, linewidth=2, label='3GPP Ref (16-QAM)')

if __name__ == "__main__":
    # Find all BLER CSV files
    csv_files = glob.glob("bler_mcs*.csv")
    
    if len(csv_files) == 0:
        print("No BLER CSV files found. Run test_bler first:")
        print("  ./build_manual/test_bler --mcs 5 --snr-start -2 --snr-end 10 --frames 1000")
        sys.exit(1)
    
    print(f"Found {len(csv_files)} BLER result files:")
    for f in csv_files:
        print(f"  {f}")
    
    # Sort by MCS index
    csv_files.sort(key=lambda x: int(x.split('mcs')[-1].split('.')[0]))
    
    # Generate plots
    plot_bler_curves(csv_files)
    plot_iterations_vs_snr(csv_files)
    
    plt.show()
