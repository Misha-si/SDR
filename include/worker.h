#pragma once

struct SignalData;

int run_sdr(const char *uri, bool is_tx, SignalData &data);
