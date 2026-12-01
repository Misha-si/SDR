#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vector>

constexpr double FREQ1_HZ = 800e6;
constexpr double FREQ2_HZ = 850e6;
constexpr double SAMPLE_RATE_HZ = 1e6;
constexpr double RX_GAIN_DB = 45.0;
constexpr double TX_GAIN_DB = 45.0;

constexpr int16_t AMP = 1500;
constexpr size_t SPS = 4;
constexpr int16_t PULSE_H[SPS] = {1, 1, 1, 1};

static volatile sig_atomic_t keep_running = 1;

static void handle_sigint(int) {
  keep_running = 0;
}

SoapySDRDevice *make_device(const char *uri) {
  SoapySDRKwargs args = {};
  SoapySDRKwargs_set(&args, "driver", "plutosdr");
  SoapySDRKwargs_set(&args, "uri", uri);
  SoapySDRKwargs_set(&args, "direct", "1");
  SoapySDRKwargs_set(&args, "timestamp_every", "1920");
  SoapySDRKwargs_set(&args, "loopback", "0");
  SoapySDRDevice *sdr = SoapySDRDevice_make(&args);
  SoapySDRKwargs_clear(&args);
  return sdr;
}

void gen_bits(int *bits, size_t n) {
  for (size_t i = 0; i < n; i++) {
    bits[i] = rand() & 1;
  }
}

void load_bits(int *bits, size_t max_bits) {
  const char *candidates[] = {"bits.txt", "../bits.txt", "../../bits.txt"};
  FILE *bf = nullptr;
  for (const char *path : candidates) {
    bf = fopen(path, "r");
    if (bf) {
      printf("[TX] Загрузка бит из: %s\n", path);
      break;
    }
  }

  size_t count = 0;
  if (bf) {
    int ch;
    while ((ch = fgetc(bf)) != EOF && count < max_bits) {
      if (ch == '0' || ch == '1') {
        bits[count++] = ch - '0';
      }
    }
    fclose(bf);
    printf("[TX] Загружено %zu бит (максимум %zu)\n", count, max_bits);
  } else {
    printf("[TX] Файл bits.txt не найден — генерируем случайные биты.\n");
    srand(static_cast<unsigned>(time(nullptr)));
    gen_bits(bits, max_bits);
    count = max_bits;
  }

  for (; count < max_bits; count++) {
    bits[count] = 0;
  }
}

void bpsk(const int *bits, int16_t *buff, size_t num_symbols, int16_t amp) {
  for (size_t sym = 0; sym < num_symbols; sym++) {
    buff[2 * sym]     = bits[sym] ? amp : -amp;
    buff[2 * sym + 1] = 0;
  }
}

void qpsk(const int *bits, int16_t *buff, size_t num_symbols, int16_t amp) {
  for (size_t sym = 0; sym < num_symbols; sym++) {
    buff[2 * sym]     = bits[2 * sym]     ? amp : -amp;
    buff[2 * sym + 1] = bits[2 * sym + 1] ? amp : -amp;
  }
}

void upsample(const int16_t *in, size_t num_symbols, int16_t *out_buff, size_t sps) {
  for (size_t sym = 0; sym < num_symbols; sym++) {
    size_t idx = sym * sps * 2;
    out_buff[idx]     = in[2 * sym];
    out_buff[idx + 1] = in[2 * sym + 1];

    for (size_t k = 1; k < sps; k++) {
      out_buff[idx + 2 * k]     = 0;
      out_buff[idx + 2 * k + 1] = 0;
    }
  }
}

void convolve(const int16_t *in_upsmpl, int16_t *out, size_t num_samples) {
  for (size_t n = 0; n < num_samples; n++) {
    int32_t i = 0;
    int32_t q = 0;

    for (size_t k = 0; k < SPS; k++) {
      if (n >= k) {
        size_t idx = n - k;
        i += in_upsmpl[2 * idx] * PULSE_H[k];
        q += in_upsmpl[2 * idx + 1] * PULSE_H[k];
      }
    }

    out[2 * n]     = static_cast<int16_t>(i);
    out[2 * n + 1] = static_cast<int16_t>(q);
  }
}

int run(const char *uri, bool is_tx, int mod_mode) {
  signal(SIGINT, handle_sigint);

  SoapySDRDevice *sdr = make_device(uri);
  if (!sdr) {
    fprintf(stderr, "Ошибка инициализации устройства: %s\n", uri);
    return 1;
  }

  double rx_freq = is_tx ? FREQ2_HZ : FREQ1_HZ;
  double tx_freq = is_tx ? FREQ1_HZ : FREQ2_HZ;
  const char *filename = is_tx ? "txdata.pcm" : "rxdata.pcm";

  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, 0, SAMPLE_RATE_HZ);
  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_TX, 0, SAMPLE_RATE_HZ);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, 0, rx_freq, nullptr);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, 0, tx_freq, nullptr);

  size_t channels[] = {0};
  SoapySDRDevice_setGainMode(sdr, SOAPY_SDR_RX, 0, false);
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, 0, RX_GAIN_DB);
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, 0, TX_GAIN_DB);
  size_t channel_count = sizeof(channels) / sizeof(channels[0]);

  SoapySDRStream *rxStream = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, channels, channel_count, nullptr);
  SoapySDRStream *txStream = is_tx ? SoapySDRDevice_setupStream(sdr, SOAPY_SDR_TX, SOAPY_SDR_CS16, channels, channel_count, nullptr) : nullptr;

  SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0);
  if (txStream) {
    SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0);
  }

  size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
  size_t tx_mtu = txStream ? SoapySDRDevice_getStreamMTU(sdr, txStream) : rx_mtu;

  std::vector<int16_t> rx_buffer(2 * rx_mtu);
  std::vector<int16_t> tx_buff(2 * tx_mtu, 0);

  size_t total_samples = tx_mtu;
  size_t num_symbols = total_samples / SPS;
  size_t max_bits = num_symbols * 2;

  std::vector<int> tx_bits(max_bits, 0);
  std::vector<int16_t> mod_sym(2 * num_symbols, 0);
  std::vector<int16_t> upsampled(2 * total_samples, 0);
  std::vector<int16_t> final_sig(2 * total_samples, 0);

  if (is_tx) {
    load_bits(tx_bits.data(), max_bits);
    if (mod_mode == 1) {
      qpsk(tx_bits.data(), mod_sym.data(), num_symbols, AMP);
    } else {
      bpsk(tx_bits.data(), mod_sym.data(), num_symbols, AMP);
    }
    upsample(mod_sym.data(), num_symbols, upsampled.data(), SPS);
    convolve(upsampled.data(), final_sig.data(), total_samples);
    printf("[TX] Режим модуляции: %s, SPS=%zu, символов=%zu\n",
           mod_mode == 1 ? "QPSK" : "BPSK", SPS, num_symbols);
  }

  FILE *file = fopen(filename, "wb");
  if (!file) {
    perror("Ошибка открытия файла для записи");
    SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
    SoapySDRDevice_closeStream(sdr, rxStream);
    if (txStream) {
      SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);
      SoapySDRDevice_closeStream(sdr, txStream);
    }
    SoapySDRDevice_unmake(sdr);
    return 1;
  }

  const long timeoutUs = 400000;
  long long last_time = 0;
  size_t buffers_read = 0;
  void *rx_buffs[] = {rx_buffer.data()};

  while (keep_running) {
    int flags = 0;
    long long timeNs = last_time;
    int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu, &flags, &timeNs, timeoutUs);

    if (buffers_read % 50 == 0 || sr < 0) {
      printf("Buffer: %zu - Samples: %i, Flags: %i, Time: %lli, TimeDiff: %lli\n",
             buffers_read, sr, flags, timeNs, timeNs - last_time);
    }
    if (sr > 0) {
      last_time = timeNs;
    }

    if (is_tx && txStream) {
      long long tx_time = last_time + (4LL * 1000 * 1000);

      // Заголовок пакета: 0xffff (2 слова), 64-битный timestamp (8 слов), 0xffff (2 слова)
      tx_buff[0]  = static_cast<int16_t>(0xffff);
      tx_buff[1]  = static_cast<int16_t>(0xffff);
      tx_buff[10] = static_cast<int16_t>(0xffff);
      tx_buff[11] = static_cast<int16_t>(0xffff);

      for (size_t i = 0; i < 8; i++) {
        uint8_t tx_time_byte = (tx_time >> (i * 8)) & 0xff;
        tx_buff[2 + i] = static_cast<int16_t>(tx_time_byte << 4);
      }

      for (size_t i = 0; i + 6 < total_samples; i++) {
        tx_buff[12 + 2 * i]     = static_cast<int16_t>(final_sig[2 * i] << 4);
        tx_buff[12 + 2 * i + 1] = static_cast<int16_t>(final_sig[2 * i + 1] << 4);
      }

      if (buffers_read % 2 == 0) {
        void *tx_buffs[] = {tx_buff.data()};
        int tx_flags = SOAPY_SDR_HAS_TIME;
        int st = SoapySDRDevice_writeStream(sdr, txStream, (const void * const *)tx_buffs, total_samples, &tx_flags, tx_time, timeoutUs);
        if (st < 0 || static_cast<size_t>(st) != total_samples) {
          printf("[TX] TX Failed: %i\n", st);
        }
      }

      fwrite(final_sig.data(), 2 * total_samples * sizeof(int16_t), 1, file);
    } else if (sr > 0) {
      fwrite(rx_buffer.data(), 2 * static_cast<size_t>(sr) * sizeof(int16_t), 1, file);
    }

    buffers_read++;
  }

  fclose(file);
  SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
  SoapySDRDevice_closeStream(sdr, rxStream);
  if (txStream) {
    SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);
    SoapySDRDevice_closeStream(sdr, txStream);
  }
  SoapySDRDevice_unmake(sdr);
  return 0;
}

int main(int argc, char *argv[]) {
  if (argc < 2) {
    printf("Использовать так: %s <rx|tx> [uri] [bpsk|qpsk]\n", argv[0]);
    return 1;
  }

  const char *uri = "usb:6.6.6";
  if (argc > 2) {
    uri = argv[2];
  }

  int mod_mode = 0;
  if (argc > 3 && strcmp(argv[3], "qpsk") == 0) {
    mod_mode = 1;
  }

  if (strcmp(argv[1], "rx") == 0) {
    return run(uri, false, mod_mode);
  } else if (strcmp(argv[1], "tx") == 0) {
    return run(uri, true, mod_mode);
  } else {
    printf("Ошибка режима работы\n");
    return 1;
  }
}
