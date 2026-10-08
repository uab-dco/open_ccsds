# Copyright (c) 2026 Miguel Hernández-Cabronero
# Data Compression Observatory (DCO), Universitat Autònoma de Barcelona

# Corpus replay driver for fuzz harnesses.
add_library(dco_fuzz_replay STATIC src/replay_main.cpp)
target_link_libraries(dco_fuzz_replay PRIVATE dco::warnings dco::build devtool)
