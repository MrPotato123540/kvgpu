# Durum

En yenisi üstte. Sayıların yanında "ölçüm" ya da "tahmin" yazar.

## 2026-12-31

- **H5 bitti: GPU'nun bitstream'i üretildi ve 200 MHz'e yetişiyor.** Yerleştirme ve bağlamadan sonra en dar yolun payı 0,184 ns (WNS), hiçbir yol geç kalmıyor (TNS 0) ve bağlanmamış sinyal yok (ölçüm, Vivado 2024.1). `af60515` commit'inin RTL'i ile üretildi:

| Kaynak | H4, yalnızca sentez | H5, bütün tasarım |
|---|---|---|
| LUT | 45.148 (%38,5) | 46.724 (%39,9) |
| FF | 38.372 (%16,4) | 42.119 (%18,0) |
| DSP | 169 (%13,5) | 165 (%13,2) |
| BRAM | 26,5 (%18,4) | 26,5 (%18,4) |
| URAM | 60 (%93,8) | 60 (%93,8) |

  Güç tahmini 4,4 W (Vivado'nun hesabı). En dar yolların hepsi uzun teller: gecikmenin 0,11 ns'si mantık, 4–5 ns'si yol. İki yazmaçtan çıkıyorlar, komut okuyucunun durum verisi ve sıfırlama sinyali. İkisi de GPU'nun her yanına gidiyor. İkisi de çoğaltıldı: her birim kendi kopyasını kullanıyor, böylece tellerin çipi baştan başa geçmesi gerekmiyor. Resimler ve kare süreleri değişmedi (ölçüm, simülasyon). Kazancı bir sonraki Vivado derlemesi gösterecek. F5.4 kapandı.
- **GPU'nun büyük sürümü artık `main` içinde, seçenek olarak.** İki piksel hattı ve iki köşe birimi `-pipes 2 -units 2` ile açılıyor, varsayılan hâlâ H5'te derlenen küçük sürüm. İkisinin yazmaçları ve komutları aynı, yani sürücü ve yazılım H5'in bitstream'iyle uyumlu kalıyor. Büyük sürüm henüz Vivado'dan geçmedi.
- **H6 için PetaLinux derlemek gerekmiyor.** Kartta çalışan sisteme kurulan bir paket hazırlandı: `tools/board_package.sh` derler, `kur.sh` kurar, `dene.sh` FPGA olmadan dener, `kaldir.sh` geri alır. Adımlar `docs/PETALINUX.md` içinde. Sürücü, AMD'nin KV260 paketindeki çekirdeğin ayarlarıyla derlendi. O çekirdeğin kendisi (`Image`, `6.6.10-xilinx-v2024.1-g3af4295e00ef`) sanal bir ZynqMP'de (QEMU) açıldı. Kurma, sürücü denemesi ve kaldırma orada geçti, çekirdek günlüğünde uyarı yok (ölçüm). Overlay de aynı paketteki `system.dtb` üzerine sorunsuz uygulanıyor. Sanal makinede FPGA ve `xmutil` yok, onları H7 gösterecek.

## 2026-12-30

- **İkinci piksel hattı ve ikinci köşe birimi yazıldı (F8.3), simülasyonda modelle aynı resmi çiziyor.** Varsayılan sürüm değişmedi, büyük sürüm `-pipes 2 -units 2` seçenekleriyle derleniyor. Kare başına GPU süresi (tahmin: RTL simülasyonu, 200 MHz, 100 saat bellek gecikmesi, ekran kararırken çizilen ek katman dahil):

| Kare | Küçük sürüm | İki piksel hattı | İki köşe birimi de |
|---|---|---|---|
| Tur, ortalama | 20,7 ms | 15,3 ms | 12,9 ms |
| Tur, ağır | 29,3 ms | 23,6 ms | 18,4 ms |
| Elle oyun, ortalama | 23,8 ms | 16,9 ms | 14,7 ms |
| Elle oyun, ağır | 37,5 ms | 27,0 ms | 22,8 ms |

  En ağır kare de artık 30 FPS'nin 33 ms sınırının altında. Bellek gecikmesi 250 saat olursa en ağır kare 31 ms sürüyor. H4 raporundaki modül sayılarından hesaplanan yer: LUT yaklaşık %61, DSP %26, BRAM %36, URAM yine %94 (tahmin; sınırlar %70, %50, %70 ve 60 adet). Yerleştirme ve 200 MHz ancak Vivado'da belli olur. Denenen: 8 sahnede 0 fark, 560 rastgele komut listesinde 0 fark (ölçüm, simülasyon).
- **H2 raporu geldi: kartın işlemcisi yetiyor, plan aynen sürüyor.** Oyun gerçek KV260'ta grafik kapalı ölçüldü (4 çekirdek Cortex-A53, 1333 MHz, Linux 6.6.10, PetaLinux 2024.1). Karar tablosundaki sınır 25 ms (ölçüm):

| Harita | Ortalama | Ortanca | 100 karenin 95'i bunun altında |
|---|---|---|---|
| `00_rainy_hall` | 10,8 ms | 8,8 ms | 19,9 ms |
| `08_cellar_maze` | 16,5 ms | 16,8 ms | 21,6 ms |
| `15_prison_south` | 10,7 ms | 9,9 ms | 17,3 ms |
| `23_torture_transept` | 11,1 ms | 10,3 ms | 17,0 ms |

  En büyük iki parça fizik (ortalama 2,6–6,5 ms) ve oyun mantığı (2,3–4,3 ms). İkisi F8.2 için sıradaki aday. Aynı haritalarda çizim dışında kalan iş sahibin bilgisayarında 3,6–4,2 ms, kartta 9,6–15,6 ms sürdü; kartın çekirdekleri 2,4–3,8 kat yavaş (ölçüm).
- **İşlemci ve GPU birlikte (tahmin).** İkisi aynı anda çalışınca kare süresini uzun olan belirler, sırayla çalışınca süreler toplanır. Motor GPU'yu beklemeden sonraki karenin hesabına geçiyor, yani beklenen birinci sütun:

| Kare | İşlemci | GPU | Aynı anda | Sırayla |
|---|---|---|---|---|
| Ortalama | 11–17 ms | 16–19 ms | 16–19 ms | 27–36 ms |
| Ağır | 17–22 ms | 25–33 ms | 25–33 ms | 42–55 ms |

  30 FPS için 33 ms, 20 FPS için 50 ms var. Aynı anda çalışırken 20 FPS rahat, 30 FPS en ağır karede sınırda, ve sınırı GPU koyuyor. İkinci piksel hattı (F8.3) bu yüzden önce geliyor. Tabloda olmayanlar: ekran efektleri açıkken işlemcide onlara giden süre, komutları sürücünün denetlemesi ve işlemci ile GPU'nun aynı belleği paylaşması.
- **H2 paketinin kartta takıldığı iki hata düzeltildi.** PetaLinux imajında `C.UTF-8` dil ayarı yok, motor da onu bulamayınca kapanıyordu. Motor artık UTF-8 metni kendisi çeviriyor ve sistemde hangi ayar olursa olsun açılıyor. Betikler haritaları yalnızca `maps/main` içinde arıyordu, oyunda ise `ch01`, `ch02` gibi alt klasörlerdeler. Aynı iki hata `kvgpu-oyun`, `kvgpu-dayaniklilik` ve PC paketinde de vardı, hepsi düzeltildi. Betikler artık oyunun klasör düzenini taklit eden bir testle deneniyor. Denerken üçüncü bir hata çıktı ve o da düzeltildi: ev klasörünün adında Türkçe harf varsa motor açılırken çöküyordu.
- **H4 raporu geldi: GPU çipe sığıyor ve sentezde 200 MHz'e yetişiyor.** 14 modülün hepsi 5 ns'lik saat süresinin içinde. Bütün GPU 45.148 LUT (%38,5), 38.372 FF (%16,4), 169 DSP (%13,5), 26,5 BRAM (%18,4) ve 60 URAM (%93,8) kullanıyor (ölçüm, Vivado 2024.1 sentezi). Süreler yerleştirmeden önceki hesaptır, kesin sonucu H5 verir.
- **Üç dar yer gevşetildi (F5.4).** Sinyalin iki yazmaç (register) arasındaki yolu uzunsa araya bir yazmaç daha konur, böylece iş iki saate bölünür. Payı en az olan üç yol:

| Yol | H4'teki pay | Yapılan |
|---|---|---|
| Sıkıştırılmış doku bloğunun saydamlık hesabı | 0,05 ns | Bölme işlemi ayrı saatlere bölündü, çözücü 3 yerine 5 saat sürüyor |
| Karo belleğinin okunması | 0,33 ns | Sekiz URAM'lik zincir yerine her URAM'in kendi çıkış yazmacı var, seçim iki saatte yapılıyor; toplam yine 5 saat |
| Köşe önbelleğinde arama | 1,22 ns | İndeks önce bir yazmaca alınıyor |

  Resimler modelle bit bit aynı kaldı: 8 sahnede 0 fark, 800 rastgele komut listesinde 0 fark (ölçüm, simülasyon). Kare süresi uzamadı. Yeni payı Vivado gösterecek, elimizde henüz ölçüm yok. F5.4, H5 raporuna kadar açık.
- **H3 raporu geldi: oyun GPU modelimizle açılıyor ve oynanıyor.** Dört haritalık tur ve elle oynanan bir oturum temiz kapandı, desteklenmeyen çizim yok (ölçüm, sahibin bilgisayarı). Sahip görüntü için "doğru gibiydi" dedi, ama düşük kare hızında net göremedi. Görüntüye kartta (H8) yeniden bakılacak.
- **Gerçek oyun, test sahnelerimizden çok daha ağır; 7–14 ms tahmini geçerli değil.** Rapordaki sayılarla (çizim, üçgen, piksel) aynı ağırlıkta yapay kareler üretilip RTL simülasyonunda koşuldu (`tb/run.sh load`). Süreler GPU'nun bir kareye harcadığı zaman; 200 MHz ve 100 saat bellek gecikmesi varsayan tahmin:

| Kare | Üçgen | Sahnede piksel | GPU süresi |
|---|---|---|---|
| Tur, ortalama | 59 bin | 0,8 milyon | 16 ms |
| Tur, ağır | 127 bin | 1,3 milyon | 25 ms |
| Elle oyun, ortalama | 63 bin | 1,4 milyon | 19 ms |
| Elle oyun, ağır | 112 bin | 3,2 milyon | 33 ms |

  30 FPS'nin sınırı 33 ms, ilk hedef olan 20 FPS'nin sınırı 50 ms. Yani 20 FPS için GPU'da pay var. 30 FPS ortalama karede tutuyor, en ağır karede sınırda. Ekran karartılıp açılırken tam ekran bir katman daha çizildiği için bu sürelere yaklaşık 5 ms ekleniyor. Bellek gecikmesi 250 saat olursa ağır kare 37 ms sürüyor. İşlemcinin süresi bu tabloda yok, onu H2 gösterecek.
- **GPU aynı üçgenler için daha az köşe hesaplıyor.** GPU son 32 köşeyi aklında tutuyor, unuttuğunu yeniden hesaplıyor ve bu 16 saat sürüyor. Motor artık üçgenleri yüklerken aynı köşeleri art arda kullanacak sıraya koyuyor. Yukarıdaki tablo bu sıralamayla. Oyunun dosyalarındaki sıranın ne kadar kötü olduğunu bilmiyoruz; ağır karede köşe sayısı 1,4 kat olsaydı süre 38 ms olurdu. Kare başına hesaplanan köşe (ölçüm, GPU modeli):

| Sahne | Önce | Sonra |
|---|---|---|
| `t02_rooms` | 32.757 | 30.417 (%7 az) |
| `t04_outdoor` | 61.728 | 34.628 (%44 az) |
| `t06_stress` | 86.157 | 69.437 (%19 az) |

- **Modelin köşe sayacı düzeltildi.** Model her köşeyi bir kez sayıyordu, donanımın unuttuklarını saymıyordu. H3 raporundaki `vertices` bu yüzden en iyi durumu gösteriyor.
- **Günlükteki iki "Skeletons in mesh file ... differ" satırı yanlış alarm.** Motorun bu bölümü Handyman'den geldiği gibi duruyor. Fizik gövdesine bağlanan kemikleri listeden siliyor, sonra kalan sayıyı iskeletin tamamıyla karşılaştırıyor. İp ve ceset gibi kemikleri fizikle hareket eden her nesnede yazabilir, bir şeyi bozmaz.
- **Yocto katmanı (F6.6) CI'da baştan sona geçti; H6 açık.** Sürücü AMD'nin 6.6 çekirdeğine karşı derlendi. Sürücü, öz test, overlay ve oyunun motoru `rpm` ile küçük bir imaja birlikte kuruldu, dosyaların yerinde olduğu denetlendi (ölçüm, koşu 52811203697). Bitstream yerine boş bir dosya kullanıldı, çünkü gerçeği H5'te üretilecek. Bu imaj kartı açmaz: açılış parçaları Vivado'dan gelen donanım tanımını ister, onları PetaLinux H6'da derler. PetaLinux'un kendisiyle henüz denenmedi.
- **Denetimler kendi makinede koşuyor:** `tools/check_all.sh`. GitHub'daki koşular yalnızca PR'da ve ilgili dosya değişince başlıyor.
- **Lisans denetimi bitti** (F10.1). `LICENSES.md` içinde belirsiz satır yok ve denetimin sonuçları orada. `engine/` ile kendi kodumuz arasında kopyalanmış parça arayan `tools/check_copying.py` CI'a eklendi. Kendi kodumuzun lisansını repo sahibi henüz seçmedi.

- **CPU için ilk hızlandırmalar** (F8.2, ölçüm, x86 geliştirme makinesi, `--bench`). İskelete bağlı köşelerin yerini hesaplayan döngü vektör komutlarıyla yazıldı; kartta aynı kod NEON'a derleniyor. Süreler kare başına, üç tekrarın ortalaması:

| Sahne | İskelet, önce | sonra |
|---|---|---|
| `t05_dynamic` | 0,136 ms | 0,091 ms |
| `t06_stress` | 0,101 ms | 0,069 ms |

- **GPU aynı kareyi daha az piksel boyayarak çiziyor.** Katı nesneler önden arkaya sıralanınca, arkada kalan piksel dokusu okunmadan eleniyor (ölçüm, GPU modeli, 640×360, kare başına ortalama). Üçgen ve çizim sayısı değişmedi.

| Sahne | Boyanan piksel, önce | sonra |
|---|---|---|
| `t02_rooms` | 534.911 | 437.364 (%18 az) |
| `t04_outdoor` | 155.205 | 156.085 |
| `t05_dynamic` | 305.968 | 237.727 (%22 az) |
| `t06_stress` | 331.639 | 288.933 (%13 az) |

- **Fizikte denenen üç yol bırakıldı:** vektör komutları, ek iş parçacıkları ve 30 Hz fizik. Sayıları ve nedenleri `KARARLAR.md` içinde.

- **Profil ve dayanıklılık araçları hazır, kartta denenmeyi bekliyor** (F8.1 ve F8.5'in yazılabilen kısmı). `kvgpu-oyun` artık her karenin süresini motorun bölümlerine, GPU'yu beklemeye ve ekranı beklemeye ayırıp GPU sayaçlarıyla birlikte yazıyor. `tools/read_frames.py` bundan darboğazı söylüyor. `kvgpu-dayaniklilik` bütün haritaları yüklüyor, çökeni adıyla yazıp devam ediyor, sonra 30 dakika koşup sıcaklık ve bellek kaydediyor. PC'de grafiksiz denendi (ölçüm): bir dakikada 1833 harita yüklemesi, çökme yok; kasıtlı bozuk harita adıyla raporlandı. Bellek yükleme başına yaklaşık 0,1 MB büyüyor; 33 haritada önemsiz.
- **Oyunu ölçerken yavaşlatan bir ayar kaldırıldı.** Kart paketi, GPU'yu her adımda bekleten ayrıntılı sayımı hep açık tutuyordu, CPU ile GPU hiç aynı anda çalışmıyordu. Sayım artık yalnızca `--count` ile açılıyor.
- **Resim GPU'ya bir oyun adımı daha erken gidiyor.** Motor resmi hazırladıktan sonra önce oyun mantığını çalıştırıp sonra GPU'ya gönderiyordu. Şimdi GPU bu sırada çiziyor. Yapacak iş yokken de CPU boş döngü yerine uyuyor. Kazanç kartta ölçülecek.

- **İkinci harita yüklemesi çok daha hızlı** (ölçüm, geliştirme makinesi, kendi test sahnelerimiz). Haritanın birleştirilmiş üçgenleri, çarpışma verisi ve modelleri ilk yüklemede `~/.cache/hpl2` altına yazılıyor, sonrakiler oradan okunuyor.

| Sahne | İlk yükleme | İkinci yükleme |
|---|---|---|
| `t02_rooms` | 414 ms | 11 ms |
| `t04_outdoor` | 814 ms | 21 ms |
| `t06_stress` | 985 ms | 31 ms |

- **Düzeltilen hata:** motor bu önbelleği (`.map_cache_n231`) daha önce oyunun `maps/` klasörüne yazıyordu. Var olan dosyalara dokunmuyordu ama 29 Aralık'ta verilen H2 ve H3 paketleri oyun klasörüne yeni dosya ekliyordu. Artık oyun klasörüne hiçbir şey yazılmıyor (ölçüm: yüklemeden önceki ve sonraki dosya listesi aynı). Paketler yenilendi.

- **Doku önbelleği (cache) bellekten yaklaşık 8 kat az veri okuyor** (F8.3'ün ilk adımı; ölçüm, simülasyon, 1280×720). GPU pikselleri karonun genişliği boyunca satır satır çiziyor. Önbellek ise satırda yalnızca 32 blok tutabiliyordu, bu yüzden son büyütme adımında aynı blokları her satırda yeniden okuyordu. Blokların önbellekteki yerini seçen formüle üç XOR kapısı eklendi, artık 256 blokluk bir satır çakışmadan sığıyor. Kaynak kullanımı pratikte aynı, resimler modelle hâlâ bit bit aynı.

| Sahne | Kareye okunan veri, önce | sonra |
|---|---|---|
| `triangle` | 8,1 MB | 1,0 MB |
| `room` | 8,2 MB | 1,1 MB |
| `interface` | 8,5 MB | 1,4 MB |

  Bellek yavaşladığında fark büyüyor. Bellek gecikmesi (latency), adres istendikten sonra ilk verinin gelmesine kadar geçen saat sayısıdır. Süreler 200 MHz'e çevrilmiş tahmin:

| Sahne | 40 saat, önce | sonra | 250 saat, önce | sonra |
|---|---|---|---|---|
| `triangle` | 7,9 ms | 7,3 ms | 13,3 ms | 7,9 ms |
| `room` | 10,3 ms | 9,8 ms | 15,8 ms | 10,5 ms |
| `interface` | 13,6 ms | 13,1 ms | 19,2 ms | 13,8 ms |

- **Lisansların ilk taraması** (F10.1). `engine/` altında GPL bildirimi taşımayan bütün dosyalar tek tek gruplandı, `LICENSES.md` içinde eksik kalan SDL (zlib) ve RetroArch (MIT) parçaları eklendi, bildirimi değiştirmeye açıkça izin vermeyen `glut.h` silindi. "BELİRSİZ" satır yok. Kendi kodumuzun lisansı (`rtl/`, `model/`, `libkvgpu/` ve diğerleri) hâlâ seçilmedi; bu, repo herkese açılmadan önce sahibinin kararı. Son denetim F10'da yapılacak.

## 2026-12-29

- **Geliştirme ortamı temiz bir Ubuntu 22.04'te, root hakkı olmayan bir kullanıcıyla kuruluyor.** Aynı kullanıcı README'deki komutlarla PC önizleme paketini derleyip test sahnelerini çalıştırdı (ölçüm).
- **Vivado betikleri hazır (H4 ve H5).** `ooc.tcl`, `build.tcl` ve raporları okuyan `read_reports.py` yazıldı. Betikler sahte Vivado komutlarıyla denendi; IP ayarlarının doğruluğunu ancak gerçek Vivado gösterir.
- **Linux sürücüsü çalışıyor.** `kvgpu.ko` KV260'ın çekirdek kaynağına (6.6.10) karşı uyarısız derleniyor. QEMU'daki ARM64 sanal makinede sahte aygıtla yükleme, 1000 ayırma ve bırakma, hata, zaman aşımı, paylaşım ve kaldırma testleri geçti; çekirdeğin kilit ve DMA denetimleri temiz (ölçüm).
- 3 milyon rastgele komut listesinin 583.152'si sürücünün denetiminden geçti, hiçbiri tampon dışına erişmedi (ölçüm, model üzerinde).
- **Ekrana verme çalışıyor.** Sanal ekranda (`vkms`) 60 sayfa çevirme 65–70 dikey boşluk sürdü; ekranın hesapladığı sağlama toplamları GPU belleğindeki görüntüyle aynı, yani kopya yok (ölçüm).
- **Kart öz testi simülasyondaki RTL'de T0–T5'in hepsini geçti**, CRC'ler modelle aynı (ölçüm).
- Yocto katmanı AMD'nin açık katmanlarıyla `k26-smk-kv` makinesi için ayrıştırılıyor ve bütün görevleri sıralanıyor (ölçüm).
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
