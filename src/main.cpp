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
constexpr double GAIN_DB = 45.0;

constexpr int16_t AMP = 1500;
constexpr size_t SPS = 4;
constexpr int16_t PULSE_H[SPS] = {1, 1, 1, 1};
constexpr long TIMEOUT_US = 400000;

static volatile sig_atomic_t keep_running = 1;

static void on_sigint(int) {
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

void load_bits(std::vector<int> &bits) {
  FILE *f = fopen("bits.txt", "r");
  if (!f) f = fopen("../bits.txt", "r");
  if (!f) f = fopen("../../bits.txt", "r");

  size_t count = 0;
  if (f) {
    int ch;
    while ((ch = fgetc(f)) != EOF && count < bits.size()) {
      if (ch == '0' || ch == '1') bits[count++] = ch - '0';
    }
    fclose(f);
    printf("[TX] Загружено %zu бит из bits.txt\n", count);
  } else {
    printf("[TX] bits.txt не найден — случайные биты\n");
    srand(static_cast<unsigned>(time(nullptr)));
    for (int &b : bits) b = rand() & 1;
  }
}

void bpsk(const int *bits, int16_t *sym, size_t n) {
  for (size_t i = 0; i < n; i++) {
    sym[2 * i] = bits[i] ? AMP : -AMP;
    sym[2 * i + 1] = 0;
  }
}

void qpsk(const int *bits, int16_t *sym, size_t n) {
  for (size_t i = 0; i < n; i++) {
    sym[2 * i] = bits[2 * i] ? AMP : -AMP;
    sym[2 * i + 1] = bits[2 * i + 1] ? AMP : -AMP;
  }
}

void upsample(const int16_t *in, size_t n, std::vector<int16_t> &out) {
  std::fill(out.begin(), out.end(), 0);
  for (size_t i = 0; i < n; i++) {
    out[2 * i * SPS] = in[2 * i];
    out[2 * i * SPS + 1] = in[2 * i + 1];
  }
}

void convolve(const int16_t *in, int16_t *out, size_t n) {
  for (size_t i = 0; i < n; i++) {
    int32_t re = 0, im = 0;
    for (size_t k = 0; k < SPS && k <= i; k++) {
      re += in[2 * (i - k)] * PULSE_H[k];
      im += in[2 * (i - k) + 1] * PULSE_H[k];
    }
    out[2 * i] = static_cast<int16_t>(re);
    out[2 * i + 1] = static_cast<int16_t>(im);
  }
}

int run_rx(SoapySDRDevice *sdr) {
  FILE *file = fopen("rxdata.pcm", "wb");
  if (!file) {
    perror("Не удалось открыть rxdata.pcm");
    return 1;
  }

  size_t ch = 0;
  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, ch, SAMPLE_RATE_HZ);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, ch, FREQ1_HZ, nullptr);
  SoapySDRDevice_setGainMode(sdr, SOAPY_SDR_RX, ch, false);
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, ch, GAIN_DB);

  SoapySDRStream *rx = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, &ch, 1, nullptr);
  SoapySDRDevice_activateStream(sdr, rx, 0, 0, 0);

  size_t mtu = SoapySDRDevice_getStreamMTU(sdr, rx);
  std::vector<int16_t> buf(2 * mtu);
  void *buffs[] = {buf.data()};

  long long last_time = 0;
  size_t iter = 0;
  while (keep_running) {
    int flags = 0;
    long long timeNs = last_time;
    int sr = SoapySDRDevice_readStream(sdr, rx, buffs, mtu, &flags, &timeNs, TIMEOUT_US);
    if (iter % 50 == 0 || sr < 0) {
      printf("[RX] buf=%zu samples=%d timeDiff=%lld\n", iter, sr, timeNs - last_time);
    }
    if (sr > 0) {
      last_time = timeNs;
      fwrite(buf.data(), 2 * static_cast<size_t>(sr) * sizeof(int16_t), 1, file);
    }
    iter++;
  }

  fclose(file);
  SoapySDRDevice_deactivateStream(sdr, rx, 0, 0);
  SoapySDRDevice_closeStream(sdr, rx);
  return 0;
}

int run_tx(SoapySDRDevice *sdr, bool is_qpsk) {
  FILE *file = fopen("txdata.pcm", "wb");
  if (!file) {
    perror("Не удалось открыть txdata.pcm");
    return 1;
  }

  size_t ch = 0;
  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, ch, SAMPLE_RATE_HZ);
  SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_TX, ch, SAMPLE_RATE_HZ);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, ch, FREQ2_HZ, nullptr);
  SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, ch, FREQ1_HZ, nullptr);
  SoapySDRDevice_setGainMode(sdr, SOAPY_SDR_RX, ch, false);
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, ch, GAIN_DB);
  SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, ch, GAIN_DB);

  SoapySDRStream *rx = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, &ch, 1, nullptr);
  SoapySDRStream *tx = SoapySDRDevice_setupStream(sdr, SOAPY_SDR_TX, SOAPY_SDR_CS16, &ch, 1, nullptr);
  SoapySDRDevice_activateStream(sdr, rx, 0, 0, 0);
  SoapySDRDevice_activateStream(sdr, tx, 0, 0, 0);

  size_t mtu = SoapySDRDevice_getStreamMTU(sdr, tx);
  size_t num_sym = mtu / SPS;

  std::vector<int> bits(num_sym * 2, 0);
  std::vector<int16_t> sym(2 * num_sym);
  std::vector<int16_t> up(2 * mtu);
  std::vector<int16_t> sig(2 * mtu);
  std::vector<int16_t> rx_buf(2 * mtu);
  std::vector<int16_t> tx_buf(2 * mtu, 0);

  load_bits(bits);
  if (is_qpsk) qpsk(bits.data(), sym.data(), num_sym);
  else bpsk(bits.data(), sym.data(), num_sym);
  upsample(sym.data(), num_sym, up);
  convolve(up.data(), sig.data(), mtu);

  // Заголовок и полезный сигнал не меняются между буферами — заполняем сигнал один раз
  tx_buf[0] = tx_buf[1] = tx_buf[10] = tx_buf[11] = static_cast<int16_t>(0xffff);
  for (size_t i = 0; i + 6 < mtu; i++) {
    tx_buf[12 + 2 * i] = static_cast<int16_t>(sig[2 * i] << 4);
    tx_buf[12 + 2 * i + 1] = static_cast<int16_t>(sig[2 * i + 1] << 4);
  }

  void *rx_buffs[] = {rx_buf.data()};
  void *tx_buffs[] = {tx_buf.data()};
  long long last_time = 0;
  size_t iter = 0;

  while (keep_running) {
    int flags = 0;
    long long timeNs = last_time;
    int sr = SoapySDRDevice_readStream(sdr, rx, rx_buffs, mtu, &flags, &timeNs, TIMEOUT_US);
    if (sr > 0) last_time = timeNs;

    if (iter % 2 == 0) {
      long long tx_time = last_time + 4000000LL; // +4 мс
      for (size_t i = 0; i < 8; i++) {
        tx_buf[2 + i] = static_cast<int16_t>(((tx_time >> (i * 8)) & 0xff) << 4);
      }
      int tx_flags = SOAPY_SDR_HAS_TIME;
      int st = SoapySDRDevice_writeStream(sdr, tx, (const void * const *)tx_buffs, mtu, &tx_flags, tx_time, TIMEOUT_US);
      if (st < 0 || static_cast<size_t>(st) != mtu) {
        printf("[TX] Failed: %d\n", st);
      }
    }

    fwrite(sig.data(), 2 * mtu * sizeof(int16_t), 1, file);
    iter++;
  }

  fclose(file);
  SoapySDRDevice_deactivateStream(sdr, rx, 0, 0);
  SoapySDRDevice_deactivateStream(sdr, tx, 0, 0);
  SoapySDRDevice_closeStream(sdr, rx);
  SoapySDRDevice_closeStream(sdr, tx);
  return 0;
}

int main(int argc, char *argv[]) {
  if (argc < 2) {
    printf("Использование: %s <rx|tx> [uri] [bpsk|qpsk]\n", argv[0]);
    return 1;
  }

  const char *uri = (argc > 2) ? argv[2] : "usb:6.6.6";
  bool is_qpsk = (argc > 3 && strcmp(argv[3], "qpsk") == 0);

  signal(SIGINT, on_sigint);
  SoapySDRDevice *sdr = make_device(uri);
  if (!sdr) {
    fprintf(stderr, "Ошибка подключения к %s\n", uri);
    return 1;
  }

  int res = 0;
  if (strcmp(argv[1], "rx") == 0) res = run_rx(sdr);
  else if (strcmp(argv[1], "tx") == 0) res = run_tx(sdr, is_qpsk);
  else {
    printf("Ошибка режима: укажи rx или tx\n");
    res = 1;
  }

  SoapySDRDevice_unmake(sdr);
  return res;
}
