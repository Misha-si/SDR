#include "worker.h"
#include "config.h"
#include "demodulate.h"
#include "gui.h"
#include "modulate.h"
#include "sdr.h"

#include <SoapySDR/Formats.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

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

    SoapySDRDevice *sdr = make_device(uri);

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

    while (data.running)
    {
        void *rx_buffs[] = {rx_buffer};
        int flags;        // flags set by receive operation
        long long timeNs; //timestamp for receive buffer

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
