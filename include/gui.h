#pragma once

#include <atomic>
#include <complex>
#include <mutex>
#include <vector>

struct SignalData {
    std::atomic<bool> running{true};
    double sample_rate = 1e6;
    std::vector<std::complex<double>> samples;
    std::mutex mtx;
};

void run_gui(SignalData &data, bool is_tx);
