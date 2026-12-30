# Hata ayıklama

Kartta bir adım geçmediğinde önce bu tabloya bak. Her satırda belirti, en olası neden ve bana göndereceğin çıktı var. Adımlar birbirinin üstüne kurulu olduğu için hep **ilk** geçmeyen adımla başla.

Çoğu durumda tek komutun çıktısı yeter:

```sh
sudo kvgpu-selftest --all --out rapor && tar -czf rapor.tar.gz rapor
# rapor/selftest.txt : adımların günlüğü
# rapor/system.txt   : çekirdek sürümü, bellek ve sürücü iletileri
# rapor/*.ppm        : GPU'nun ve modelin çizdiği deneme görüntüleri (oyun görüntüsü içermez)
```

## Yükleme

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| `xmutil loadapp` hata veriyor | `shell.json`, `.dtbo` ya da `.bit.bin` eksik; başka uygulama yüklü | `ls -l /lib/firmware/xilinx/kvgpu`, `sudo xmutil listapps`, `dmesg \| tail -30` |
| Yükleme anında kart donuyor | Kontrol yolu yanıt vermiyor: PL saati ya da sıfırlaması yok, AXI genişliği yanlış | Seri konsoldaki son satırlar, H5'in `reports/impl` klasörü |
| Fan durdu | Bitstream fan pinini sürmüyor | Kartı kapat; `reports/impl` klasörü |

## T0: kimlik ve kesme

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| `/dev/dri/renderD*` yok | Sürücü yüklenmedi ya da kimliği okuyamadı | `dmesg \| grep -i kvgpu`, `lsmod \| grep kvgpu` |
| Kimlik `0xffffffff` ya da `0` | Yazmaçların adresi yanlış ya da GPU sıfırlamada kalmış | `rapor/selftest.txt`, `sudo cat /proc/iomem \| grep -i kvgpu` |
| "empty list did not finish" | Kesme gelmiyor ya da komut halkası bellekten okunamıyor | `grep kvgpu /proc/interrupts` (iki kez, arka arkaya), `dmesg \| grep kvgpu` |

## T1: bellek

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Her dört sözcükten ikisi yanlış | HP0 kapısı 64 bitte kalmış, overlay'deki AFI ayarı uygulanmamış | `rapor/selftest.txt` ("bits" değeri önemli) |
| Az sayıda ve rastgele yerde yanlış | Zamanlama payı yetersiz ya da CPU önbelleği eşitlenmiyor | `rapor/selftest.txt`, `reports/impl/timing_summary.rpt` |
| Yalnızca 4 GB üstünde yanlış | Adresin üst bitleri yolda kesiliyor | T1'in iki açılıştaki günlüğü (`docs/PETALINUX.md`, 40 bit denemesi) |
| Hız 500 MB/s altında | Bellek yolu dar ya da ekran denetleyicisiyle çekişiyor | `rapor/selftest.txt`, `sudo cat /sys/kernel/debug/clk/clk_summary \| grep pl0` |

## T2: düz renk

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Sayılar doğru, ekran siyah | Ekran yolu: başka program ekranı tutuyor, monitörde 1280×720 yok | Testin ilk satırları, `modetest -M xlnx -c` |
| Renkler yer değiştirmiş (kırmızı yerine mavi) | Ekran biçimi yanlış seçilmiş | Ekranın fotoğrafı (yalnızca bu test ekranı) |
| Görüntü ikiye bölünüyor (yırtılma) | Sayfa çevirme dikey boşluğu beklemiyor | `rapor/system.txt` |
| Yatay çizgiler, kayma | Satır uzunluğu (stride) yanlış | `rapor/T2_*.ppm` |

## T3: tek üçgen

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Üçgen yok, zemin doğru | Köşe ya da indeks okuması | `rapor/T3_*.ppm`, `dmesg \| grep kvgpu` |
| Yalnızca kenar pikselleri farklı | Köşe hesabında bir DSP yolu yetişmiyor | `rapor/T3_*.ppm`, en kötü zamanlama yolları |
| "GPU error" iletisi | Komut listesi hatası ya da takılma; ileti nedenini ve yerini söyler | İletinin tamamı |

## T4: dokulu küp

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Doku yanlış, ışık doğru | Doku önbelleği ya da blok çözücü | `rapor/T4_*.ppm` |
| Doku doğru, ışık yanlış ya da bantlı | Eğri tabloları yüklenmiyor ya da ışık yolu yetişmiyor | `rapor/T4_*.ppm` |
| Her çalıştırmada farklı pikseller bozuk | Bellek sırası ya da zamanlama | Testi üç kez koş, üç `selftest.txt` |

## T5: bütün sahneler

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Tek sahne bozuk | O sahnenin kullandığı özellik; adı günlükte yazar | O sahnenin `_gpu` ve `_model` dosyaları |
| Bir sahnede takılıp "timeout" | Doku birimi bellekten yanıt bekliyor; sürücü 3 saniye sonra sıfırlar | `dmesg \| grep kvgpu` |
| Uzun çalışınca bozuluyor | Isı ya da güç | `sudo xmutil xlnx_platformstats` |

## T6: ana menü

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Oyun açılmadan kapanıyor | Dosya adı büyük/küçük harf sorunu ya da eksik kütüphane | `rapor/oyun.txt` |
| Menü görünüyor, klavye ve fare çalışmıyor | `/dev/input` izni | `ls -l /dev/input`, `id` |
| Yazılar bozuk ya da boş kutular | Yazı dokusu yüklemesi | `rapor/oyun.json` ve gördüğünün tarifi |

## T7: ilk harita

| Belirti | Olası neden | Gönderilecek |
|---|---|---|
| Harita yüklenirken bellek hatası | CMA dolu | `grep -i cma /proc/meminfo`, `rapor/oyun.log` |
| Düşük kare hızı | CPU ya da GPU darboğazı; `tools/read_frames.py` ayırır | `kvgpu-oyun --bench ... --no-screen` çıktısı: `rapor/kareler.csv` |
| Uzun oynayınca donma, çökme ya da yavaşlama | Isınma, bellek sızıntısı ya da belirli bir harita | `kvgpu-dayaniklilik` çıktısı: `sonuc.txt`, `sicaklik.csv` ve çöken haritanın klasörü |
| Yüzeyler titriyor | Derinlik kapsamı ya da bellek sırası | Hangi nesne, ne zaman; `rapor/oyun.json` |
| Belirli bir yüzey siyah ya da parlak | Bir malzeme türü yanlış çevriliyor | Yüzeyin tarifi ve `rapor/oyun.json` |

Oyundan ekran görüntüsü gönderme. Tarif ve sayıları içeren `oyun.json` yeterli (`--count` seçeneği yazar); o dosyada dosya adı, metin ya da görüntü yoktur.

## Motoru başka aygıtla karşılaştırma

Sorunun GPU'da mı yoksa motorda mı olduğunu ayırmak için aynı sahneyi yazılım modeliyle çiz:

```sh
KVGPU_DEVICE=model kvgpu-oyun --game "..." --bench maps/main/ch01/HARITA.map --frames 5 --no-screen
# KVGPU_DEVICE=model : GPU yerine kesin modeli kullanır (kare başına saniyeler sürer)
```

Test derlemelerinde `KVGPU_DEVICE=gl+ref` iki aygıtı yan yana koşar. `KVGPU_TRACE="1 60"` bu karelerde iki resmin ilk ayrıldığı çizimi bütün değerleriyle günlüğe yazar.
