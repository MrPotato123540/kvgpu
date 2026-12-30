# RTL

GPU'nun SystemVerilog kaynağı. Bir komut listesinin sonucu `model/kvmodel.cpp` ile bit bit aynıdır; davranışın tanımı `docs/SPEC.md` içindedir.

Tek saat ve senkron reset kullanılır. Xilinx'e özel hücre (primitive) yoktur: DSP, BRAM ve URAM bloklarını sentez aracı kodun biçiminden kendisi çıkarır (inference). Bu yüzden aynı kaynak Verilator'da, Yosys'te ve Vivado'da değişmeden derlenir.

## Verinin yolu

```
AXI4-Lite ─ kv_csr ─ kv_cmd ─┬─ kv_geom ─────────── kv_pixel ───────────── kv_fbmem (URAM)
                             │  indeks, köşe,       kaplama, derinlik,         │
                             │  kırpma, kurulum     doku, ışık, karıştırma     │
                             └─ kv_tile ───────── temizle / yükle / sakla ─────┘
AXI4 (128 bit) ── kv_axi_read (5 istemci) · kv_axi_write
```

1. **Komutlar (`kv_cmd`).** Halkadan (ring buffer) paketleri okur, başlığı denetler ve işi başlatır. Durum yazan bir paket (SET, LUT) önceki çizimlerin tamamen bitmesini bekler. Böylece hiçbir birim durumun kopyasını taşımak zorunda kalmaz. Hatalı bir paket de ancak önceki işler bitince bildirilir, yani hata kodu her zaman listedeki ilk hataya aittir.
2. **Geometri (`kv_geom`).** Köşeleri (vertex) okur, matrisle çarpar, görüş alanına göre kırpar ve üçgenin denklemlerini kurar. Kayan noktalı işlemler az sayıda çarpıcı ve toplayıcıyı saat saat paylaşır. Paylaşım çizelgesini `tools/gen_geom.py` üretir (`kv_prog_*.sv`); 16 saatte bir köşe ve bir üçgen çıkar.
3. **Piksel hattı (`kv_pixel`).** `kv_raster` kapsanan pikselleri saat başına en çok bir tane olmak üzere sıralar. `kv_ztest` görünmeyenleri eler, `kv_interp` ara değerleri hesaplar, `kv_tex` dokuyu okur, `kv_frag` rengi bulur, `kv_rop` karo belleğine karıştırır.
4. **Karo işlemleri (`kv_tile`).** Karo belleğini temizler, DDR4'ten doldurur ya da DDR4'e yazar.

## Tasarım kuralları

- **Uzun boru hatları durmaz.** `kv_interp` 48, `kv_frag` 69 saat sürer. Bunların her yazmacına bir "dur" sinyali götürmek 200 MHz'i zorlaştırırdı. Bunun yerine her hattın sonunda kuyruk (FIFO) vardır ve hatta, kuyrukta yeri ayrılmamış iş girmez (credit counter).
- **Doku önbelleği beklerken çalışmaya devam eder.** Bulunamayan blok istenir, piksel sıraya girer, arkasından gelenler etiketlerine bakmayı sürdürür. Yanıtlar sırayla geldiği için ek bir eşleştirme gerekmez.
- **Aynı pikselin art arda yazılması.** Karo belleğinin okunması 5 saat sürer. `kv_hazard`, hattaki bir pikselin üstüne gelen ikinci çizimi ilki yazılana kadar bekletir.
- **Reset yarım aktarım bırakmaz.** `CTRL.RESET` yeni bellek isteklerini keser, yoldaki yanıtların hepsini bekler ve birimleri ondan sonra sıfırlar.

## Hata ayıklama

- `kvgpu_top #(.ILA(1))` seçilmiş 32 sinyali `mark_debug` ile işaretler. Vivado bunlara ILA (yonga içindeki mantık çözümleyici) bağlayabilir.
- **B planı: köşe dönüşümü işlemcide.** `MATRIX_CLIP` birim matris olduğunda köşe konumları kırpma uzayında (clip space) hazır verilmiş sayılır. Geometri biriminde kuşku varsa dönüşüm işlemcide yapılıp aynı yolla çizilebilir; donanımda ayrı bir kip gerekmez. `libkvgpu/tests/scenes.cpp` içindeki `triangles` sahnesi böyle çizilir.

## Testler

```sh
tb/run.sh lint                    # verilator --lint-only -Wall, her modül için
tb/run.sh                         # lint ve bütün testler
tb/run.sh random +count=1000      # yalnızca rastgele komut listeleri
# +count=N : rastgele girdi sayısı
KVGPU_FROM=400 tb/run.sh random +count=450   # 1000'lik koşunun 400-450 arası, hata ararken
tb/run.sh load                    # süre ölçümü: gerçek oyun kadar ağır yapay kareler
# +layers=1    : ekrana tek katman; +vertices=2 : üçgen başına dönüştürülen köşe
# KVGPU_SIM_LATENCY=250 : bellek gecikmesi, saat olarak
```

Testler RTL'i ve modeli aynı girdiyle koşturup çıktıları karşılaştırır. `top` ve `random` bütün GPU'yu `libkvgpu`'nun `verilator` arka ucuyla sürer; bellek yanıtları rastgele geciktirilir ve bekletilir. Aynı arka uç motorda da kullanılabilir: `cmake -DKVGPU_VERILATOR=ON` ve `KVGPU_DEVICE=verilator`.
