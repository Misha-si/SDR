#include "gui.h"
#include "worker.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

static std::atomic<bool> *g_running = nullptr;

static void on_sigint(int) {
    if (g_running) {
        *g_running = false;
    }
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        printf("Использование: %s <rx|tx> <uri>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *uri = argv[2];
    bool is_tx = (strcmp(argv[1], "tx") == 0);

    SignalData data;
    g_running = &data.running;
    std::signal(SIGINT, on_sigint);

    std::thread sdr_thread(run_sdr, uri, is_tx, std::ref(data));
    run_gui(data, is_tx);
    data.running = false;
    sdr_thread.join();

    return EXIT_SUCCESS;
}
