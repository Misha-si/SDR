import numpy as np
import matplotlib.pyplot as plt

# Считывание сырых отсчетов
raw = np.fromfile("rxdata.pcm", dtype=np.int16)
real = raw[0::2].astype(np.float64)
imag = raw[1::2].astype(np.float64)

# Огибающая (модуль |IQ|)
iq_mag = np.sqrt(real**2 + imag**2)

# Окно отображения на 6 буферов (11520 сэмплов)
offset = 1920 * 10
length = 1920 * 6

x = np.arange(length)
r_slice = real[offset : offset + length]
i_slice = imag[offset : offset + length]
mag_slice = iq_mag[offset : offset + length]

# Построение на одной координатной плоскости
plt.figure(figsize=(14, 7))

plt.plot(x, r_slice, color='blue', alpha=0.7, linewidth=1.0, label='I')
plt.plot(x, i_slice, color='red', alpha=0.7, linewidth=1.0, label='Q')
plt.plot(x, mag_slice, color='darkgreen', linewidth=1.8, label='Огибающая |IQ| (полка)')

# Вертикальные границы буферов MTU (по 1920 сэмплов)
for b in range(0, length, 1920):
    plt.axvline(b, color='gray', linestyle=':', alpha=0.6)

plt.title("Радиосигнал и амплитудная полка импульсов |IQ|", fontweight='bold', fontsize=12)
plt.xlabel("Сэмплы в окне наблюдения", fontsize=10)
plt.ylabel("Амплитуда", fontsize=10)
plt.grid(True, linestyle='--', alpha=0.5)
plt.legend(loc='upper right', framealpha=0.9)

plt.tight_layout()
plt.show()