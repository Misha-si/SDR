# SDR
Синица Михаил ИКС-433

Производственная практика: работа с ADALM-Pluto SDR

## Структура проекта

```text
.
├── include/
│   ├── config.h
│   ├── sdr.h
│   ├── modulate.h
│   ├── demodulate.h
│   ├── gui.h
│   └── worker.h
├── src/
│   ├── main.cpp
│   ├── worker.cpp
│   ├── sdr.cpp
│   ├── modulate.cpp
│   ├── demodulate.cpp
│   ├── gui.cpp
│   ├── gr.py
│   └── CMakeLists.txt
├── docs/
│   └── report1.md
├── thirdparty/
└── bits.txt
```


## Сборка

```bash
cd src
cmake -B build
cmake --build build
```

## Запуск

1. Определить URI подключённых плат PlutoSDR:
   ```bash
   SoapySDRUtil --find
   ```

2. Запустить приёмник и передатчик в разных терминалах:
   ```bash
   # Приёмник
   ./main rx usb:1.6.5

   # Передатчик (bpsk или qpsk)
   ./main tx usb:3.4.5 bpsk
   ```
   Принятые отсчёты сохранятся в `rxdata.pcm`

3. Посмотрить графики принятого сигнала:
   ```bash
   python3 ../gr.py
   ```
