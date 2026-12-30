# Durum

En yenisi üstte. Sayıların yanında "ölçüm" ya da "tahmin" yazar.

## 2026-12-30

- **İkinci harita yüklemesi çok daha hızlı** (ölçüm, geliştirme makinesi, kendi test sahnelerimiz). Haritanın birleştirilmiş üçgenleri, çarpışma verisi ve modelleri ilk yüklemede `~/.cache/hpl2` altına yazılıyor, sonrakiler oradan okunuyor.

| Sahne | İlk yükleme | İkinci yükleme |
|---|---|---|
| `t02_rooms` | 414 ms | 11 ms |
| `t04_outdoor` | 814 ms | 21 ms |
| `t06_stress` | 985 ms | 31 ms |

- **Düzeltilen hata:** motor bu önbelleği (`.map_cache_n231`) daha önce oyunun `maps/` klasörüne yazıyordu. Var olan dosyalara dokunmuyordu ama 29 Aralık'ta verilen H2 ve H3 paketleri oyun klasörüne yeni dosya ekliyordu. Artık oyun klasörüne hiçbir şey yazılmıyor (ölçüm: yüklemeden önceki ve sonraki dosya listesi aynı). Paketler yenilendi.

- **Yavaş belleğin GPU'ya etkisi** (ölçüm, simülasyon, 1280×720; süreler 200 MHz'e çevrilmiş tahmin). Bellek gecikmesi (latency), adres istendikten sonra ilk verinin gelmesine kadar geçen saat sayısıdır. Resimler her gecikmede modelle bit bit aynı.

| Sahne | 40 saat | 120 saat | 250 saat |
|---|---|---|---|
| `triangle` (neredeyse yalnızca tam ekran büyütme) | 7,9 ms | 8,6 ms | 13,3 ms |
| `triangles` | 16,6 ms | 17,3 ms | 22,0 ms |
| `room` | 10,3 ms | 11,1 ms | 15,8 ms |

  Gecikme 120 saate kadar önemsiz, 250 saatte sahne başına yaklaşık 5,5 ms ekleniyor. Eklenen süre dokuya bekleme ve hemen hemen her sahnede aynı, çünkü çoğu son adımdan, yani 640×360 resmin 1280×720'ye büyütülmesinden geliyor. Karttaki gecikme H7'de ölçülünce önden getirmenin (prefetch, F8.3) gerekip gerekmediği belli olacak.

- **Lisansların ilk taraması** (F10.1). `engine/` altında GPL bildirimi taşımayan bütün dosyalar tek tek gruplandı, `LICENSES.md` içinde eksik kalan SDL (zlib) ve RetroArch (MIT) parçaları eklendi, bildirimi değiştirmeye açıkça izin vermeyen `glut.h` silindi. "BELİRSİZ" satır yok. Kendi kodumuzun lisansı (`rtl/`, `model/`, `libkvgpu/` ve diğerleri) hâlâ seçilmedi; bu, repo herkese açılmadan önce sahibinin kararı. Son denetim F10'da yapılacak.

## 2026-12-29

- **Geliştirme ortamı temiz bir Ubuntu 22.04'te, root hakkı olmayan bir kullanıcıyla kuruluyor.** Aynı kullanıcı README'deki komutlarla PC önizleme paketini derleyip test sahnelerini çalıştırdı (ölçüm).
- **Vivado betikleri hazır (H4 ve H5).** `ooc.tcl`, `build.tcl` ve raporları okuyan `read_reports.py` yazıldı. Betikler sahte Vivado komutlarıyla denendi; IP ayarlarının doğruluğunu ancak gerçek Vivado gösterir.
- **Linux sürücüsü çalışıyor.** `kvgpu.ko` KV260'ın çekirdek kaynağına (6.6.10) karşı uyarısız derleniyor. QEMU'daki ARM64 sanal makinede sahte aygıtla yükleme, 1000 ayırma ve bırakma, hata, zaman aşımı, paylaşım ve kaldırma testleri geçti; çekirdeğin kilit ve DMA denetimleri temiz (ölçüm).
- 3 milyon rastgele komut listesinin 583.152'si sürücünün denetiminden geçti, hiçbiri tampon dışına erişmedi (ölçüm, model üzerinde).
- **Ekrana verme çalışıyor.** Sanal ekranda (`vkms`) 60 sayfa çevirme 65–70 dikey boşluk sürdü; ekranın hesapladığı sağlama toplamları GPU belleğindeki görüntüyle aynı, yani kopya yok (ölçüm).
- **Kart öz testi simülasyondaki RTL'de T0–T5'in hepsini geçti**, CRC'ler modelle aynı (ölçüm).
- Yocto katmanı AMD'nin açık katmanlarıyla `k26-smk-kv` makinesi için ayrıştırılıyor ve bütün görevleri sıralanıyor (ölçüm). Derleme denemesi sırada.
- CI'da görülen 40,7 dB'lik kare farkı GPU'dan değilmiş: deneme sahnelerimizdeki lekelerin (decal) köşeleri dört yerine üç sayıyla yazılıyordu, motor da kalanı rastgele bellekten okuyordu. Düzeltince fark kalktı.
- **GPU'nun RTL'i bitti ve modelle bit bit aynı.** Altı test sahnesinin hepsinde RTL ile `kvmodel` arasında 921.600 pikselde 0 fark var, performans sayaçları da aynı (ölçüm). 4000 rastgele komut listesinin bellek içeriği, fence'leri, hata kodları ve sayaçları modelle aynı, kilitlenme yok (ölçüm).
- Sahnelerin karesi simülasyonda 1,9–3,3 milyon saat sürüyor (ölçüm, 1280×720, dört karo). 200 MHz'de bu 9–17 ms eder (tahmin). Gerçek süre DDR4 gecikmesine bağlı.
- Bütün GPU için Yosys kaynak tahmini: yaklaşık 64 bin LUT (%55, dağıtık bellek ve kaydırmalı yazmaç dahil), 43 bin FF (%18), 238 DSP (%19), 26,5 BRAM (%18), 48 URAM. Bölüm 4.7 sınırlarının içinde. Kesin sayı Vivado raporuyla (**H4**) gelecek.

- Motor ekransız çalışıyor, menüsü klavyeyle geziliyor. Kart ölçüm paketi temiz bir ARM64 Debian 12'de QEMU altında bütün test sahnelerini tamamlıyor (**H2** hazır).
- Motor kendi GPU modelimizle çiziyor. Motorun kendi shader'larının llvmpipe çıktısına göre `ref` modelinin PSNR değeri en düşük 54,3 dB (ölçüm, 6 sahne, sahne başına 5 kare; sınır 45 dB). Bit bit model `ref`'e göre en düşük 57,3 dB (ölçüm; sınır 40 dB). PSNR iki görüntünün benzerliğidir, 45 dB üstünde fark gözle görülmez.
- Karolu çizim ile tek karoda çizim arasında 5.760.000 pikselde 0 fark (ölçüm).
- Ekran efektlerinin NEON ve düz C++ sürümleri arasında 0 fark (ölçüm, 5 efekt birleşimi, QEMU).
- PC önizleme paketi temiz bir Ubuntu 22.04'te pencerede çalışıyor, kare başına yaklaşık 0,4 saniye (ölçüm, geliştirme makinesi) (**H3** hazır).
- Private repo açıldı, HPL2 Handyman `daf0a23a` sürümü `engine/` altına aktarıldı.
- Varlık bekçisi aktarılan ağacın tamamında temiz (ölçüm: 2058 dosya, 0 ret).
