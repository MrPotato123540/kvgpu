# Vivado betikleri

Betikler Vivado 2024.1 için yazıldı ve yalnızca Tcl kullanıyor, yani Windows'ta da Linux'ta da aynı çalışır. Üretilen proje ve bitstream repoya girmez.

## H4: modüllerin tek tek sentezi

```sh
vivado -mode batch -source vivado/ooc.tcl -tclargs all
# -mode batch : pencere açmadan çalışır, bitince kapanır
# -source     : çalıştırılacak betik
# -tclargs    : bundan sonrası betiğin kendi seçenekleridir; "all" bütün modüller demek

vivado -mode batch -source vivado/ooc.tcl -tclargs kv_tex kv_frag -route
# kv_tex kv_frag : yalnızca bu modüller
# -route : yerleştirme ve yönlendirme (place and route) de yapar; daha uzun sürer, ama süreler gerçek olur
```

Her modül için `reports/ooc/MODÜL/` altına kaynak ve zamanlama raporları (`timing_list.rpt` en yavaş 300 yolu birer satırla yazar), `reports/ooc/summary.txt` içine tek satırlık özet yazılır.

"Out-of-context" (OOC), modülün pinler ve işlemci olmadan tek başına sentezlenmesi demektir. Hangi modülün çok büyük ya da çok yavaş olduğunu bütün tasarımı beklemeden gösterir.

## H5: bütün tasarım

```sh
vivado -mode batch -source vivado/build.tcl -tclargs -stop bd
# -stop bd : yalnızca blok tasarımı (block design) kurup denetler; ilk deneme için hızlı yol

vivado -mode batch -source vivado/build.tcl -tclargs -jobs 4
# -jobs 4 : aynı anda en çok 4 iş; her biri birkaç GB bellek ister
# Windows'ta uzun klasör yolları sorun çıkarabilir, orada -dir C:/kv ekle
```

Sonuç `build/vivado/kvgpu.bit.bin` dosyasıdır, raporlar `reports/impl/` altındadır. WNS (en kötü yolun süre payı) sıfırın altındaysa betik raporları yazar, bitstream üretmeden hatayla durur.

KV260'ın kart dosyaları kurulu değilse betik bunu söyler: Vivado'da **Tools > Vivado Store > Boards** altından Kria KV260 seçilir.

### Büyük sürüm

```sh
vivado -mode batch -source vivado/ooc.tcl -tclargs kvgpu_top -pipes 2 -units 2 -route -out reports/ooc2
# -pipes 2 : iki piksel hattı
# -units 2 : iki köşe birimi
# -route   : yerleştirip yönlendirir, süreler gerçek olur
# -out     : raporların klasörü, küçük sürümün raporları silinmesin diye ayrı
```

`build.tcl` de aynı iki seçeneği alır. Yazılmazlarsa küçük sürüm derlenir. Büyük sürümü ayrı klasöre üret ki kartta denenen küçük sürümün `kvgpu.bit.bin` dosyası silinmesin:

```sh
vivado -mode batch -source vivado/build.tcl -tclargs -pipes 2 -units 2 -dir C:/kv2 -out reports/impl2
```

İki sürümün yazmaçları ve komutları aynıdır. Sürücü, overlay ve `libkvgpu` ikisiyle de değişmeden çalışır.

## Raporları okuma

```sh
python3 tools/read_reports.py               # reports/ooc ve reports/impl
python3 tools/read_reports.py reports/impl --paths 20
# --paths 20 : en yavaş 20 yolu göster
```

LUT, FF, DSP, BRAM ve URAM kullanımını, zamanlamayı ve en yavaş yolları yazar, bölüm 4.7'deki sınırlarla karşılaştırır.

## AMD'nin örnekleriyle farklar

`kria-vitis-platforms` deposunun 2023.2 dalındaki `k26_base_starter_kit` ve `kv260_ispMipiRx_vcu_DP` tasarımlarıyla karşılaştırıldı (2024.1 için ayrı dal yok).

| Konu | AMD | Biz | Neden |
|---|---|---|---|
| Kart | `*:kv260_som:*`, `kv260_carrier` bağlantısı | Aynı | |
| İşlemci ayarı | Kart ön ayarı (preset), sonra elle yüzlerce satır | Kart ön ayarı, sonra yalnızca değişenler | DDR4, saat ve DisplayPort ayarları ön ayardan gelir |
| Saat | 100 MHz `pl_clk0`, `clk_wiz` ile 50–300 MHz | 200 MHz `pl_clk0`, `clk_wiz` yok | Tek saat yetiyor |
| Kontrol yolu | `M_AXI_HPM0_LPD`, `axi_interconnect` | `M_AXI_HPM0_FPD`, SmartConnect | `0xA0000000` adresi, belgedeki plan |
| Bellek yolu | HP0, HP2, HPC0; yalnızca alt 2 GB | HP0; alt ve üst 2 GB | GPU 40 bit adres kullanıyor, belleğin tamamına erişmeli |
| Fan | TTC0 `wave_o[2]`, A12, LVCMOS33, sürüş 4 | Aynı | |
| Çıktı | Vitis için genişletilebilir `.xsa` | `.bit.bin` ve sabit `.xsa` | Vitis kullanılmıyor |

## Vivado olmadan ne denendi

`vivado/tests/test_scripts.tcl` betikleri sahte Vivado komutlarıyla çalıştırır. Yazım hatalarını, dosya yollarını, seçenek adlarını ve akışı (yavaş tasarımda bitstream üretmeme dâhil) denetler. IP adlarının, işlemci ayarlarının ve adres bölgelerinin doğru olduğunu ancak gerçek Vivado gösterir. İlk deneme bu yüzden `-stop bd` ile yapılmalı.
