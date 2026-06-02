#!/bin/bash

################################################################################
# 5G NR PHY Chain - Automated Build Script (Linux/macOS)
# Usage: ./build.sh [options]
# Options: --clean, --test, --production
################################################################################

set -e  # Exit on error

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'  # No Color

# Defaults
CLEAN=false
RUN_TESTS=true
USE_PRODUCTION=false
BUILD_DIR="build"

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --clean)
            CLEAN=true
            shift
            ;;
        --no-test)
            RUN_TESTS=false
            shift
            ;;
        --production)
            USE_PRODUCTION=true
            shift
            ;;
        *)
            echo "Unknown option: $1"
            echo "Usage: ./build.sh [--clean] [--no-test] [--production]"
            exit 1
            ;;
    esac
done

echo -e "${BLUE}================================${NC}"
echo -e "${BLUE}5G NR PHY Chain Build Script${NC}"
echo -e "${BLUE}================================${NC}\n"

# Step 1: Clean if requested
if [ "$CLEAN" = true ]; then
    echo -e "${YELLOW}[1/6] Cleaning previous build...${NC}"
    rm -rf "$BUILD_DIR"
    rm -f *.o *.a
    echo -e "${GREEN}✓ Cleaned${NC}\n"
fi

# Step 2: Create build directory
echo -e "${YELLOW}[2/6] Creating build directory...${NC}"
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
echo -e "${GREEN}✓ Build directory ready${NC}\n"

# Step 3: Compile source files
echo -e "${YELLOW}[3/6] Compiling source files...${NC}"
if [ "$USE_PRODUCTION" = true ]; then
    echo -e "  Using PRODUCTION implementation..."
    cp ../../ldpc_production.cpp ../src/ldpc.cpp 2>/dev/null || true
    cp ../../test_bler_enhanced.cpp ../tests/test_bler.cpp 2>/dev/null || true
fi

g++ -std=c++17 -O3 -march=native -I../include \
    -c ../src/ldpc.cpp ../src/rate_match.cpp ../src/harq.cpp

if [ $? -eq 0 ]; then
    echo -e "${GREEN}✓ Compilation successful${NC}\n"
else
    echo -e "${RED}✗ Compilation failed${NC}"
    exit 1
fi

# Step 4: Create static library
echo -e "${YELLOW}[4/6] Creating static library...${NC}"
ar rcs libphy_chain.a ldpc.o rate_match.o harq.o

if [ -f libphy_chain.a ]; then
    SIZE=$(du -h libphy_chain.a | cut -f1)
    echo -e "${GREEN}✓ Library created ($SIZE)${NC}\n"
else
    echo -e "${RED}✗ Library creation failed${NC}"
    exit 1
fi

# Step 5: Build unit tests
echo -e "${YELLOW}[5/6] Building unit tests...${NC}"
g++ -std=c++17 -O3 -I../include \
    ../tests/unit_tests.cpp libphy_chain.a -o unit_tests -lm

if [ -f unit_tests ]; then
    echo -e "${GREEN}✓ Unit tests built${NC}\n"
else
    echo -e "${RED}✗ Unit tests build failed${NC}"
    exit 1
fi

# Step 6: Build BLER test
echo -e "${YELLOW}[6/6] Building BLER test...${NC}"
g++ -std=c++17 -O3 -I../include \
    ../tests/test_bler.cpp libphy_chain.a -o test_bler -lm

if [ -f test_bler ]; then
    echo -e "${GREEN}✓ BLER test built${NC}\n"
else
    echo -e "${RED}✗ BLER test build failed${NC}"
    exit 1
fi

# Run tests if requested
if [ "$RUN_TESTS" = true ]; then
    echo -e "${BLUE}================================${NC}"
    echo -e "${BLUE}Running Tests${NC}"
    echo -e "${BLUE}================================${NC}\n"
    
    echo -e "${YELLOW}Running unit tests...${NC}\n"
    ./unit_tests
    
    echo -e "\n${YELLOW}Running BLER sweep (MCS 5, quick test)...${NC}\n"
    ./test_bler --mcs 5 --snr-start 0 --snr-end 3 --snr-step 1.0 --frames 50
    
    if [ -f bler_mcs5.csv ]; then
        echo -e "\n${GREEN}✓ CSV results created${NC}"
        echo -e "\nResults (bler_mcs5.csv):"
        cat bler_mcs5.csv
    fi
fi

# Final summary
echo -e "\n${BLUE}================================${NC}"
echo -e "${GREEN}✅ BUILD COMPLETE${NC}"
echo -e "${BLUE}================================${NC}"
echo -e "\n${YELLOW}Executables:${NC}"
echo "  • ./build/unit_tests      - Component validation"
echo "  • ./build/test_bler       - BLER sweep simulator"
echo -e "\n${YELLOW}To run more tests:${NC}"
echo "  cd build"
echo "  ./test_bler --mcs 10 --snr-start 4 --snr-end 8 --frames 100"
echo "  ./test_bler --mcs 28 --snr-start 18 --snr-end 24 --frames 100"
echo -e "\n${YELLOW}To clean and rebuild:${NC}"
echo "  ./build.sh --clean\n"
