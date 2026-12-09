#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <SDL.h>
#include <SDL_opengl.h>
#include "imgui.h"
#include "implot.h"
#include "backends/imgui_impl_sdl2.h"
#include "backends/imgui_impl_opengl3.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <mutex>
#include <stdio.h> 
#include <stdlib.h> 
#include <stdint.h>
#include <string.h>
#include <signal.h>
#include <thread>
#include <vector>

static volatile sig_atomic_t keep_running = 1;

static void on_sigint(int) {
    keep_running = 0;
}

struct SignalData {
    std::atomic<bool> running{true};
    double sample_rate = 1e6;
    std::vector<std::complex<double>> samples;
    std::mutex mtx;
};

const int16_t AMP = 1500;
const size_t SPS = 10;// сколько семплов занимает 1 символы
const int16_t h[SPS] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1};

void gen_bits(int *bits, size_t n){
    for (size_t i = 0; i < n; i++){
        bits[i] = rand()%2;
    }
    
}

void bpsk(const int *bits, int16_t *sym, size_t num_sym){
    for (int i = 0; i < num_sym; i++){
        if (bits[i]==1){
            sym[2*i]=AMP;
        }  else {
            sym[2*i]=-AMP;
        }
        sym[2*i+1]=0;
    }
}

void qpsk(const int *bits, int16_t *sym, size_t num_sym){
    for (int i = 0; i< num_sym; i++){

        int bit_i = bits[2*i];
        int bit_q = bits[2*i+1];

        if (bit_i == 1){
            sym[2*i]=AMP;
        } else {
            sym[2*i]=-AMP;
        }

        if (bit_q == 1){
            sym[2*i+1]=AMP;
        } else {
            sym[2*i+1]=-AMP;
        }
    }
}

void upsample(const int16_t *sym, size_t num_sym, int16_t *out, size_t sps){
    memset(out, 0 , num_sym * sps *2*sizeof(int16_t));
    for (size_t i = 0;i < num_sym; i++){
        size_t idx = i*sps*2;
        out[idx] = sym[2*i];
        out[idx+1]= sym[2*i+1];
    }
}

void convolve(const int16_t *in, int16_t *out, size_t total_samples) {
    for (size_t n = 0; n < total_samples; n++) {
        int32_t sum_i = 0;
        int32_t sum_q = 0;

        for (size_t k = 0; k < SPS; k++) {
            if (n >= k) {
                size_t idx = n-k;
                sum_i += in[2*idx] * h[k];
                sum_q += in[2*idx + 1] * h[k];
            }
        }
        out[2*n] = (int16_t)sum_i;
        out[2*n+1] = (int16_t)sum_q;
    }
}

void matched_filter(const int16_t *in, int16_t *out, size_t total_samples) {
    for (size_t n = 0; n < total_samples; n++) {
        int32_t sum_i = 0;
        int32_t sum_q = 0;

        for (size_t k = 0; k < SPS; k++) {
            if (n >= k) {
                size_t idx = n - k;
                sum_i += in[2 * idx] * h[k];
                sum_q += in[2 * idx + 1] * h[k];
            }
        }
        out[2 * n]     = (int16_t)(sum_i / (int32_t)SPS);
        out[2 * n + 1] = (int16_t)(sum_q / (int32_t)SPS);
    }
}


int run_sdr(const char *uri, bool is_tx, SignalData &data)
{
    double freq1 = 821e6;
    double freq2 = 850e6;
    double tx_freq;
    double rx_freq;
    const char *filename;

    if (is_tx == true){ 
        tx_freq = freq1;
        rx_freq = freq2;
        filename = "txdata.pcm";
    }
    if (is_tx == false){ 
        rx_freq = freq1;
        tx_freq = freq2;
        filename = "rxdata.pcm";
    }
    // Создание сущности устройства
    // args can be user defined or from the enumeration result
    SoapySDRKwargs args = {};
    SoapySDRKwargs_set(&args, "driver", "plutosdr");
    if (1) {
        SoapySDRKwargs_set(&args, "uri", uri);
    } else {
        SoapySDRKwargs_set(&args, "uri", "ip:192.168.2.1");
    }
    SoapySDRKwargs_set(&args, "direct", "1");
    SoapySDRKwargs_set(&args, "timestamp_every", "1920");
    SoapySDRKwargs_set(&args, "loopback", "0");
    SoapySDRDevice *sdr = SoapySDRDevice_make(&args);
    SoapySDRKwargs_clear(&args);

    if (sdr == NULL)
    {
        printf("SoapySDRDevice_make fail: %s\n", SoapySDRDevice_lastError());
        data.running = false;
        return EXIT_FAILURE;
    }

    // Настраиваем устройства RX\TX
    if (SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, 0, 1e6) != 0)
    {
        printf("setSampleRate rx fail: %s\n", SoapySDRDevice_lastError());
    }
    if (SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, 0, rx_freq, NULL) != 0)
    {
        printf("setFrequency rx fail: %s\n", SoapySDRDevice_lastError());
    }
    if (SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_TX, 0, 1e6) != 0)
    {
        printf("setSampleRate tx fail: %s\n", SoapySDRDevice_lastError());
    }
    if (SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, 0, tx_freq, NULL) != 0)
    {
        printf("setFrequency tx fail: %s\n", SoapySDRDevice_lastError());
    }
    printf("SoapySDRDevice_getFrequency tx: %lf\n", SoapySDRDevice_getFrequency(sdr, SOAPY_SDR_TX, 0));
    
    // Настройка каналов и стримов
    size_t channels[] = {0} ; // {0} or {0, 1} 
    // TODO: - с вариантом {0, 1} необходимо разробраться, не работают 2 канала

    size_t channel_count = sizeof(channels) / sizeof(channels[0]);
    SoapySDRStream *rxStream = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, channels, channel_count, NULL);
    if (rxStream == NULL)
    {
        printf("setupStream rx fail: %s\n", SoapySDRDevice_lastError());
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }
    SoapySDRDevice_setGainMode(sdr, SOAPY_SDR_RX, 0, false);
    if(SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, 0, 65.0) !=0 ){
        printf("setGain rx fail: %s\n", SoapySDRDevice_lastError());
    }
    if(SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, 0, 0.0) !=0 ){
        printf("setGain tx fail: %s\n", SoapySDRDevice_lastError());
    }
    SoapySDRStream *txStream = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_TX, SOAPY_SDR_CS16, channels, channel_count, NULL);
    if (txStream == NULL)
    {
        printf("setupStream tx fail: %s\n", SoapySDRDevice_lastError());
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }

    // Получение MTU (Maximum Transmission Unit), в нашем случае - размер буферов. 
    size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
    size_t tx_mtu = SoapySDRDevice_getStreamMTU(sdr, txStream);
    printf("MTU - TX: %lu, RX: %lu\n", tx_mtu, rx_mtu);
    {
        std::lock_guard<std::mutex> lock(data.mtx);
        data.samples.resize(rx_mtu);
    }
    

    int16_t tx_buff[2 * tx_mtu];
    int16_t rx_buffer[2 * rx_mtu];
    int16_t rx_filtered[2 * rx_mtu];

    memset(tx_buff, 0, sizeof(tx_buff));

    if (is_tx) {
        size_t num_sym = tx_mtu/SPS;   // 1920 / 4 = 480 символов
        size_t max_bits = num_sym*2;   // 960 бит потому что 

        int tx_bits[max_bits];
        int16_t mod_sym[2*num_sym];
        int16_t upsampled[2*tx_mtu];
        int16_t final_sig[2*tx_mtu];

        gen_bits(tx_bits,max_bits);
        bpsk(tx_bits, mod_sym, num_sym); 
        //qpsk(tx_bits, mod_sym, num_sym); 
        upsample(mod_sym, num_sym, upsampled, SPS);
        convolve(upsampled, final_sig, tx_mtu);

        // Кладём сигнал в tx_buff со сдвигом << 4 после 12 слов заголовка
        for (size_t i = 0; i + 6 < tx_mtu; i++) {
            tx_buff[12+2*i] = final_sig[2*i] << 4;
            tx_buff[12+2*i+1] = final_sig[2*i+1] << 4;
        }
    }
    //заполнение tx_buff значениями сэмплов первые 16 бит - I, вторые 16 бит - Q.

    //prepare fixed bytes in transmit buffer
    //we transmit a pattern of FFFF FFFF [TS_0]00 [TS_1]00 [TS_2]00 [TS_3]00 [TS_4]00 [TS_5]00 [TS_6]00 [TS_7]00 FFFF FFFF
    //that is a flag (FFFF FFFF) followed by the 64 bit timestamp, split into 8 bytes and packed into the lsb of each of the DAC words.
    //DAC samples are left aligned 12-bits, so each byte is left shifted into place
    for(size_t i = 0; i < 2; i++)
    {
        tx_buff[0 + i] = 0xffff;
        // 8 x timestamp words
        tx_buff[10 + i] = 0xffff;
    }

    //activate streams
    SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0); //start streaming
    SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0); //start streaming

    //here goes
    printf("Start test...\n");
    const long  timeoutUs = 400000; // arbitrarily chosen (взяли из srsRAN)

    // При первом запуске отчищаем rx_buff от возможного мусора.
    for (size_t buffers_read = 0; buffers_read < 128; /* in loop */)
    {
        void *buffs[] = {rx_buffer}; //void *buffs[] = {rx_buff[0][0], rx_buff[0][1]}; //array of buffers
        int flags; //flags set by receive operation
        long long timeNs; //timestamp for receive buffer
        // Read samples
        int sr = SoapySDRDevice_readStream(sdr, rxStream, buffs, rx_mtu, &flags, &timeNs, timeoutUs); // 100ms timeout
        if (sr < 0)
        {
            // Skip read on error (likely timeout)
            continue;
        }
        // Increment number of buffers read
        buffers_read++;
    }

    long long last_time = 0;

    // Пример по записи сэмплов в фай. Не использовать в Release, операция не быстрая
    #if 0
    FILE *file = fopen(filename, "a+");
    fwrite(txp[0], proc->writeBlockSize * sizeof(int), 1, file);
    fclose(file);
    #endif

    // Создаем файл для записи сэмплов с rx_buff
    FILE *file = fopen(filename, "wb");
    
    // Количество итерация
    size_t iteration_count = 10;
    // Начинается работа с получением и отправкой сэмплов
    //for (size_t buffers_read = 0; buffers_read < iteration_count; buffers_read++)
    size_t buffers_read = 0;




    while (keep_running && data.running)
    {
        void *rx_buffs[] = {rx_buffer};
        int flags;        // flags set by receive operation
        long long timeNs; // timestamp for receive buffer

        int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu, &flags, &timeNs, timeoutUs);
        if (sr < 0)
        {
            // Skip read on error (likely timeout)
            continue;
        }

        if (!is_tx) {
            // Приёмник: фильтруем сигнал и отдаём в GUI очищенный rx_filtered
            matched_filter(rx_buffer, rx_filtered, (size_t)sr);

            std::lock_guard<std::mutex> lock(data.mtx);
            if (data.samples.size() != (size_t)sr) {
                data.samples.resize(sr);
            }
            for (int i = 0; i < sr; i++) {
                data.samples[i] = std::complex<double>(rx_filtered[2 * i], rx_filtered[2 * i + 1]);
            }
        } else {
            // Передатчик: отдаём в GUI сырой rx_buffer как и раньше
            std::lock_guard<std::mutex> lock(data.mtx);
            if (data.samples.size() != (size_t)sr) {
                data.samples.resize(sr);
            }
            for (int i = 0; i < sr; i++) {
                data.samples[i] = std::complex<double>(rx_buffer[2 * i], rx_buffer[2 * i + 1]);
            }
        }

        // Dump info
        if (buffers_read % 50 == 0) {
            printf("Buffer: %lu - Samples: %i, Flags: %i, Time: %lli, TimeDiff: %lli\n", buffers_read, sr, flags, timeNs, timeNs - last_time);
        }
        fwrite(rx_buffer, 2 * rx_mtu * sizeof(int16_t), 1, file);
        last_time = timeNs;

        // Переменная для времени отправки сэмплов относительно текущего приема
        long long tx_time = timeNs + (25 * 1000 * 1000); // на 4 [мс] в будущее

        // Добавляем время, когда нужно передать блок tx_buff, через N -наносекунд
        for(size_t i = 0; i < 8; i++)
        {
            // Extract byte from tx time
            uint8_t tx_time_byte = (tx_time >> (i * 8)) & 0xff;

            // Add byte to buffer
            tx_buff[2 + i] = tx_time_byte << 4;
        }

        // Send buffer
        void *tx_buffs[] = {tx_buff};
        if( (is_tx) ){
            printf("buffers_read: %d\n", buffers_read);
            flags = SOAPY_SDR_HAS_TIME;
            int st = SoapySDRDevice_writeStream(sdr, txStream, (const void * const*)tx_buffs, tx_mtu, &flags, tx_time, timeoutUs);
            if ((size_t)st != tx_mtu)
            {
                printf("TX Failed: %i\n", st);
            }
        }
        buffers_read++;
    }
    fclose(file);

    //stop streaming
    SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
    SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);

    //shutdown the stream
    SoapySDRDevice_closeStream(sdr, rxStream);
    SoapySDRDevice_closeStream(sdr, txStream);

    //cleanup device handle
    SoapySDRDevice_unmake(sdr);

    // Process each rx buffer, looking for transmitted timestamp
    for (size_t j = 0; j < channel_count; j++)
    {
        printf("Checking channel %zu\n", j);
        //check_channel(sample_count, channel_count, j, tx_timestamps, rx_timestamps, (uint16_t**)rx_buff, rx_mtu);
    }

    //all done
    printf("test complete!\n");

    return EXIT_SUCCESS;
}

static void apply_theme(bool dark) {
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding    = 6.0f;
    style.FrameRounding     = 4.0f;
    style.PopupRounding     = 4.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabRounding      = 4.0f;
    style.TabRounding       = 4.0f;

    style.WindowPadding     = ImVec2(10.0f, 10.0f);
    style.FramePadding      = ImVec2(8.0f, 6.0f);
    style.ItemSpacing       = ImVec2(8.0f, 7.0f);
    style.ItemInnerSpacing  = ImVec2(6.0f, 4.0f);
    style.WindowBorderSize  = 0.0f;
    style.ChildBorderSize   = 1.0f;
    style.FrameBorderSize   = 1.0f;

    ImVec4 *c = style.Colors;
    ImPlotStyle &plot_style = ImPlot::GetStyle();
    plot_style.PlotBorderSize = 1.0f;

    if (dark) {
        c[ImGuiCol_WindowBg]             = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
        c[ImGuiCol_ChildBg]              = ImVec4(0.12f, 0.13f, 0.16f, 1.00f);
        c[ImGuiCol_PopupBg]              = ImVec4(0.14f, 0.16f, 0.20f, 0.98f);
        c[ImGuiCol_Border]               = ImVec4(0.20f, 0.23f, 0.28f, 1.00f);
        c[ImGuiCol_FrameBg]              = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
        c[ImGuiCol_FrameBgHovered]       = ImVec4(0.16f, 0.18f, 0.23f, 1.00f);
        c[ImGuiCol_FrameBgActive]        = ImVec4(0.20f, 0.24f, 0.30f, 1.00f);
        c[ImGuiCol_TitleBg]              = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
        c[ImGuiCol_TitleBgActive]        = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
        c[ImGuiCol_Button]               = ImVec4(0.16f, 0.18f, 0.23f, 1.00f);
        c[ImGuiCol_ButtonHovered]        = ImVec4(0.22f, 0.27f, 0.35f, 1.00f);
        c[ImGuiCol_ButtonActive]         = ImVec4(0.28f, 0.35f, 0.45f, 1.00f);
        c[ImGuiCol_Separator]            = ImVec4(0.20f, 0.23f, 0.28f, 1.00f);
        c[ImGuiCol_Text]                 = ImVec4(0.92f, 0.94f, 0.96f, 1.00f);
        c[ImGuiCol_TextDisabled]         = ImVec4(0.52f, 0.56f, 0.62f, 1.00f);

        plot_style.Colors[ImPlotCol_PlotBg]       = ImVec4(0.07f, 0.08f, 0.10f, 1.00f);
        plot_style.Colors[ImPlotCol_PlotBorder]   = ImVec4(0.20f, 0.23f, 0.28f, 1.00f);
        plot_style.Colors[ImPlotCol_LegendBg]     = ImVec4(0.10f, 0.11f, 0.14f, 0.88f);
        plot_style.Colors[ImPlotCol_LegendBorder] = ImVec4(0.20f, 0.23f, 0.28f, 0.80f);
        plot_style.Colors[ImPlotCol_AxisGrid]     = ImVec4(0.16f, 0.18f, 0.23f, 0.65f);
        plot_style.Colors[ImPlotCol_AxisText]     = ImVec4(0.72f, 0.76f, 0.82f, 1.00f);
        plot_style.Colors[ImPlotCol_TitleText]    = ImVec4(0.92f, 0.94f, 0.96f, 1.00f);
    } else {
        c[ImGuiCol_WindowBg]             = ImVec4(0.94f, 0.95f, 0.97f, 1.00f);
        c[ImGuiCol_ChildBg]              = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
        c[ImGuiCol_PopupBg]              = ImVec4(1.00f, 1.00f, 1.00f, 0.98f);
        c[ImGuiCol_Border]               = ImVec4(0.82f, 0.85f, 0.90f, 1.00f);
        c[ImGuiCol_FrameBg]              = ImVec4(0.96f, 0.97f, 0.98f, 1.00f);
        c[ImGuiCol_FrameBgHovered]       = ImVec4(0.90f, 0.92f, 0.96f, 1.00f);
        c[ImGuiCol_FrameBgActive]        = ImVec4(0.84f, 0.88f, 0.94f, 1.00f);
        c[ImGuiCol_TitleBg]              = ImVec4(0.92f, 0.94f, 0.97f, 1.00f);
        c[ImGuiCol_TitleBgActive]        = ImVec4(0.88f, 0.91f, 0.95f, 1.00f);
        c[ImGuiCol_Button]               = ImVec4(0.92f, 0.94f, 0.97f, 1.00f);
        c[ImGuiCol_ButtonHovered]        = ImVec4(0.85f, 0.89f, 0.95f, 1.00f);
        c[ImGuiCol_ButtonActive]         = ImVec4(0.78f, 0.84f, 0.92f, 1.00f);
        c[ImGuiCol_Separator]            = ImVec4(0.84f, 0.87f, 0.92f, 1.00f);
        c[ImGuiCol_Text]                 = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
        c[ImGuiCol_TextDisabled]         = ImVec4(0.48f, 0.52f, 0.58f, 1.00f);

        plot_style.Colors[ImPlotCol_PlotBg]       = ImVec4(0.98f, 0.99f, 1.00f, 1.00f);
        plot_style.Colors[ImPlotCol_PlotBorder]   = ImVec4(0.82f, 0.85f, 0.90f, 1.00f);
        plot_style.Colors[ImPlotCol_LegendBg]     = ImVec4(1.00f, 1.00f, 1.00f, 0.92f);
        plot_style.Colors[ImPlotCol_LegendBorder] = ImVec4(0.82f, 0.85f, 0.90f, 0.80f);
        plot_style.Colors[ImPlotCol_AxisGrid]     = ImVec4(0.86f, 0.89f, 0.93f, 0.80f);
        plot_style.Colors[ImPlotCol_AxisText]     = ImVec4(0.24f, 0.28f, 0.34f, 1.00f);
        plot_style.Colors[ImPlotCol_TitleText]    = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
    }
}

struct PlotSnapshot {
    std::vector<std::complex<double>> samples;
    double sample_rate;
};

void run_gui(SignalData &data, bool is_tx) {
    SDL_Init(SDL_INIT_VIDEO);

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_Window *window = SDL_CreateWindow(
        is_tx ? "SDR [TX]" : "SDR [RX]",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1180, 640,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext context = SDL_GL_CreateContext(window);
    SDL_GL_SetSwapInterval(1);

    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;

    static bool dark_mode = true;
    apply_theme(dark_mode);

    ImGui_ImplSDL2_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 330");

    PlotSnapshot snapshot;
    const ImPlotFlags plot_flags = ImPlotFlags_NoMenus;

    while (data.running && keep_running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT ||
                (event.type == SDL_WINDOWEVENT &&
                 event.window.event == SDL_WINDOWEVENT_CLOSE &&
                 event.window.windowID == SDL_GetWindowID(window))) {
                data.running = false;
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::Begin("MainLayout", nullptr,
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings);

        ImGui::BeginChild("TopHeader", ImVec2(0, 34.0f), false);
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(is_tx ? "PLUTO SDR [TX]" : "PLUTO SDR [RX]");

            const float btn_w = 110.0f;
            ImGui::SameLine(ImGui::GetWindowWidth() - btn_w - ImGui::GetStyle().WindowPadding.x);
            if (ImGui::Button(dark_mode ? "Dark" : "Light", ImVec2(btn_w, 24.0f))) {
                dark_mode = !dark_mode;
                apply_theme(dark_mode);
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::Spacing();

        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float plot_w = (available.x - ImGui::GetStyle().ItemSpacing.x) / 2.0f;

        {
            std::lock_guard<std::mutex> lock(data.mtx);
            snapshot.samples = data.samples;
            snapshot.sample_rate = data.sample_rate;
        }
        const int count = static_cast<int>(snapshot.samples.size());

        const ImVec4 col_i    = dark_mode ? ImVec4(0.20f, 0.75f, 1.00f, 0.90f) : ImVec4(0.05f, 0.50f, 0.85f, 0.95f);
        const ImVec4 col_q    = dark_mode ? ImVec4(1.00f, 0.60f, 0.20f, 0.90f) : ImVec4(0.88f, 0.45f, 0.05f, 0.95f);
        const ImVec4 col_mag  = dark_mode ? ImVec4(0.20f, 0.85f, 0.55f, 0.95f) : ImVec4(0.08f, 0.65f, 0.40f, 0.95f);
        const ImVec4 col_dots = dark_mode ? ImVec4(0.20f, 0.75f, 1.00f, 0.85f) : ImVec4(0.05f, 0.50f, 0.85f, 0.85f);

        if (ImPlot::BeginPlot("Constellation (I and Q)", ImVec2(plot_w, available.y),
                             plot_flags | ImPlotFlags_NoLegend | ImPlotFlags_Equal)) {
            ImPlot::SetupAxes("I", "Q");
            ImPlot::SetupAxesLimits(-2500, 2500, -2500, 2500);

            ImPlotSpec spec_dots;
            spec_dots.Marker = ImPlotMarker_Circle;
            spec_dots.MarkerSize = 2.5f;
            spec_dots.MarkerFillColor = col_dots;
            spec_dots.MarkerLineColor = col_dots;
            ImPlot::PlotScatterG("IQ", [](int index, void *ptr) {
                auto &snap = *static_cast<PlotSnapshot *>(ptr);
                return ImPlotPoint(snap.samples[index].real(), snap.samples[index].imag());
            }, &snapshot, count, spec_dots);
            ImPlot::EndPlot();
        }

        ImGui::SameLine();

        
        ImGui::SameLine();

        ImPlot::SetNextAxisToFit(ImAxis_X1);
        if (ImPlot::BeginPlot("Amplitude vs Time", ImVec2(plot_w, available.y), plot_flags)) {
            ImPlot::SetupAxes("Time, ms", "Amplitude");
            ImPlot::SetupAxisLimits(ImAxis_Y1, -2500.0, 2500.0, ImPlotCond_Always);

            ImPlotSpec spec_i;
            spec_i.LineColor = col_i;
            spec_i.LineWeight = 1.5f;
            ImPlot::PlotLineG("I", [](int index, void *ptr) {
                auto &snap = *static_cast<PlotSnapshot *>(ptr);
                return ImPlotPoint(1000.0 * index / snap.sample_rate, snap.samples[index].real());
            }, &snapshot, count, spec_i);

            ImPlotSpec spec_q;
            spec_q.LineColor = col_q;
            spec_q.LineWeight = 1.5f;
            ImPlot::PlotLineG("Q", [](int index, void *ptr) {
                auto &snap = *static_cast<PlotSnapshot *>(ptr);
                return ImPlotPoint(1000.0 * index / snap.sample_rate, snap.samples[index].imag());
            }, &snapshot, count, spec_q);

            ImPlotSpec spec_mag;
            spec_mag.LineColor = col_mag;
            spec_mag.LineWeight = 1.8f;
            ImPlot::PlotLineG("|IQ|", [](int index, void *ptr) {
                auto &snap = *static_cast<PlotSnapshot *>(ptr);
                return ImPlotPoint(1000.0 * index / snap.sample_rate, std::abs(snap.samples[index]));
            }, &snapshot, count, spec_mag);
            ImPlot::EndPlot();
        }

        ImGui::End();

        ImGui::Render();
        int width_pixels, height_pixels;
        SDL_GL_GetDrawableSize(window, &width_pixels, &height_pixels);
        glViewport(0, 0, width_pixels, height_pixels);

        if (dark_mode) {
            glClearColor(0.09f, 0.10f, 0.12f, 1.0f);
        } else {
            glClearColor(0.94f, 0.95f, 0.97f, 1.0f);
        }
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    data.running = false;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

int main(int argc, char *argv[])
{
    signal(SIGINT, on_sigint);

    if (argc < 3){
        printf("Использование: %s <rx|tx> <uri>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *uri = argv[2];
    bool is_tx = (strcmp(argv[1], "tx") == 0);

    SignalData data;
    std::thread sdr_thread(run_sdr, uri, is_tx, std::ref(data));
    run_gui(data, is_tx);
    data.running = false;
    sdr_thread.join();

    return EXIT_SUCCESS;
}