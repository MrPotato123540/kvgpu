# Durum

En yenisi üstte. Sayıların yanında "ölçüm" ya da "tahmin" yazar.

## 2026-12-29

- Motor ekransız çalışıyor, menüsü klavyeyle geziliyor. Kart ölçüm paketi temiz bir ARM64 Debian 12'de QEMU altında bütün test sahnelerini tamamlıyor (**H2** hazır).
- Motor kendi GPU modelimizle çiziyor. Motorun kendi shader'larının llvmpipe çıktısına göre `ref` modelinin PSNR değeri en düşük 54,3 dB (ölçüm, 6 sahne, sahne başına 5 kare; sınır 45 dB). Bit bit model `ref`'e göre en düşük 57,3 dB (ölçüm; sınır 40 dB). PSNR iki görüntünün benzerliğidir, 45 dB üstünde fark gözle görülmez.
- Karolu çizim ile tek karoda çizim arasında 5.760.000 pikselde 0 fark (ölçüm).
- Ekran efektlerinin NEON ve düz C++ sürümleri arasında 0 fark (ölçüm, 5 efekt birleşimi, QEMU).
- PC önizleme paketi temiz bir Ubuntu 22.04'te pencerede çalışıyor, kare başına yaklaşık 0,4 saniye (ölçüm, geliştirme makinesi) (**H3** hazır).
- Private repo açıldı, HPL2 Handyman `daf0a23a` sürümü `engine/` altına aktarıldı.
- Varlık bekçisi aktarılan ağacın tamamında temiz (ölçüm: 2058 dosya, 0 ret).
