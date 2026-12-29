# Durum

En yenisi üstte. Sayıların yanında "ölçüm" ya da "tahmin" yazar.

## 2026-12-29

- **Vivado betikleri hazır (H4 ve H5).** `ooc.tcl`, `build.tcl` ve raporları okuyan `read_reports.py` yazıldı. Betikler sahte Vivado komutlarıyla denendi; IP ayarlarının doğruluğunu ancak gerçek Vivado gösterir.
- **GPU'nun RTL'i bitti ve modelle bit bit aynı.** Altı test sahnesinin hepsinde RTL ile `kvmodel` arasında 921.600 pikselde 0 fark var, performans sayaçları da aynı (ölçüm). 1100 rastgele komut listesinin (413.211 kelime, 200'ü bilerek bozulmuş) bellek içeriği, fence'leri, hata kodları ve sayaçları modelle aynı, kilitlenme yok (ölçüm).
- Sahnelerin karesi simülasyonda 1,9–3,3 milyon saat sürüyor (ölçüm, 1280×720, dört karo). 200 MHz'de bu 9–17 ms eder (tahmin). Gerçek süre DDR4 gecikmesine bağlı.
- Bütün GPU için Yosys kaynak tahmini: yaklaşık 64 bin LUT (%55, dağıtık bellek ve kaydırmalı yazmaç dahil), 43 bin FF (%18), 238 DSP (%19), 26,5 BRAM (%18), 48 URAM. Bölüm 4.7 sınırlarının içinde. Kesin sayı Vivado raporuyla (**H4**) gelecek.

- Motor ekransız çalışıyor, menüsü klavyeyle geziliyor. Kart ölçüm paketi temiz bir ARM64 Debian 12'de QEMU altında bütün test sahnelerini tamamlıyor (**H2** hazır).
- Motor kendi GPU modelimizle çiziyor. Motorun kendi shader'larının llvmpipe çıktısına göre `ref` modelinin PSNR değeri en düşük 54,3 dB (ölçüm, 6 sahne, sahne başına 5 kare; sınır 45 dB). Bit bit model `ref`'e göre en düşük 57,3 dB (ölçüm; sınır 40 dB). PSNR iki görüntünün benzerliğidir, 45 dB üstünde fark gözle görülmez.
- Karolu çizim ile tek karoda çizim arasında 5.760.000 pikselde 0 fark (ölçüm).
- Ekran efektlerinin NEON ve düz C++ sürümleri arasında 0 fark (ölçüm, 5 efekt birleşimi, QEMU).
- PC önizleme paketi temiz bir Ubuntu 22.04'te pencerede çalışıyor, kare başına yaklaşık 0,4 saniye (ölçüm, geliştirme makinesi) (**H3** hazır).
- Private repo açıldı, HPL2 Handyman `daf0a23a` sürümü `engine/` altına aktarıldı.
- Varlık bekçisi aktarılan ağacın tamamında temiz (ölçüm: 2058 dosya, 0 ret).
