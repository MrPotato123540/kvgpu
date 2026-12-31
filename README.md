# kvgpu

Kria KV260 kartının FPGA'sine yazılmış, sabit işlevli (fixed-function) küçük bir GPU ve onu kullanan her şey: belirtim, C++ modelleri, SystemVerilog, Linux sürücüsü, Yocto katmanı ve HPL2 oyun motorunun bu GPU ile çizen bir uyarlaması.

Hedef, motorun 640×360 sahneyi 200 MHz'de en az 30 FPS ile çizip 1280×720 ekrana vermesi.

> Bu repoda oyuna ait hiçbir dosya yok ve olmayacak. Testler kodla üretilen kendi sahnelerimizi kullanır. Oyunu çalıştırmak için kendi kopyan gerekir.

## Durum

Simülasyonda bitti, gerçek kartta henüz denenmedi. Güncel sayılar [`docs/DURUM.md`](docs/DURUM.md) içinde.

| Parça | Durum |
|---|---|
| Belirtim ve C++ modelleri | Bitti. Model, motorun kendi shader'larının çıktısına en az 54 dB benziyor (ölçüm) |
| RTL (devrenin SystemVerilog tarifi) | Bitti. 4000 rastgele komut listesinde modelle bit bit aynı (ölçüm) |
| Linux sürücüsü | QEMU'da sahte aygıtla sınandı |
| Vivado betikleri | Yazıldı, gerçek sentez raporu bekleniyor |
| Yocto katmanı | Tarifler ayrıştırılıyor, imaj denenmedi |
| Kart | Denenmedi |

## Nasıl çalışıyor

```
motor (engine/)  ->  libkvgpu  ->  kvgpu.ko  ->  GPU (rtl/)  ->  DDR4  ->  DisplayPort
                        |
                        +->  C++ modeli ya da simülasyondaki RTL (kart olmadan)
```

Motor her karede üçgenleri, dokuları ve ışık değerlerini `libkvgpu`'ya verir. O da bunları komut listesine çevirir. GPU listeyi bellekten okur, köşeleri dönüştürür, üçgenleri piksellere böler, dokuyu ve tek bir ışığı hesaplayıp sonucu çipin içindeki karo belleğinde (tile memory) toplar. Bitmiş görüntü belleğe yazılır ve ekran denetleyicisi onu kopyalamadan gösterir.

| Klasör | İçerik |
|---|---|
| `docs/SPEC.md`, `spec/` | GPU'nun belirtimi, yazmaç ve paket listesi |
| `model/` | Bit bit kesin model (`kvmodel`) ve çift duyarlıklı başvuru (`refgpu`) |
| `rtl/`, `tb/` | Devre ve Verilator testleri |
| `libkvgpu/` | Komut listesi kitaplığı ve kart öz testi |
| `kernel/` | Linux DRM sürücüsü ve device tree overlay |
| `vivado/` | Sentez ve bitstream betikleri |
| `yocto/` | PetaLinux 2024.1 için `meta-kvgpu` katmanı |
| `engine/` | HPL2 Handyman kopyası ve bizim çizim arka ucumuz |
| `tools/` | Geliştirme ortamı, test sahneleri, paketleme |

## PC'de dene

Kart gerekmez. Debian 12 ya da Ubuntu 22.04 ve üstü yeterli (`xz-utils` paketi genellikle kuruludur). Root hakkı istemez. Yaklaşık 10 GB boş yer ve ilk kurulumda bir saate yakın süre ister.

```sh
tools/dev/setup.sh
# Derleyiciyi ve araçları ~/.local/share/kvgpu-dev klasörüne kurar.
# Sisteme bir şey yüklemez; klasörü silince iz kalmaz.

tools/dev/run.sh tools/build_engine.sh x64 kvgpu /work/build/x64
# run.sh        : arkasındaki komutu kurulan ortamın içinde çalıştırır; repo orada /work olur
# x64           : bu bilgisayar için derler (kart için arm64)
# kvgpu         : bizim GPU ile çizen sürüm
# /work/build/x64 : derleme klasörü

tools/dev/run.sh tools/package.sh preview /work/build/x64 /work/build/kvgpu-onizleme.tar.xz
# preview : PC önizleme paketi; kütüphaneleri ve test sahnelerini de içine koyar

tar -xJf build/kvgpu-onizleme.tar.xz -C build && build/kvgpu-onizleme/onizleme.sh
# Test sahnesini pencerede açar. Kendi oyun kopyan için: --game "/yol/oyun"
```

Önizlemede GPU'nun yazılım modeli çizer. Kare başına yarım saniye kadar sürer, amacı hız değil görüntünün doğruluğudur.

Docker kullanıyorsan `docker build -t kvgpu-dev .` aynı ortamı verir.

## Testler

```sh
cmake -S . -B build && cmake --build build && (cd build && ctest)
# Modeller, kitaplık, öz test ve sürücünün komut denetimi; bir dakikadan kısa sürer

tools/dev/run.sh tb/run.sh
# RTL testlerinin hepsi, saatler sürebilir. Kısa hâli: tb/run.sh +count=20000
```

## Kart

1. Sentez ve bitstream: [`vivado/README.md`](vivado/README.md)
2. PetaLinux imajı, yükleme ve öz test: [`docs/PETALINUX.md`](docs/PETALINUX.md)
3. Bir şey ters giderse: [`docs/HATA_AYIKLAMA.md`](docs/HATA_AYIKLAMA.md)

## Bilinen eksikler

- Nesne başına bir ışık var. Gölge, normal haritası, parlama (specular), bloom ve su yansıması yok.
- Doku filtresi bilinear, mip düzeyleri arasında geçiş yok.
- Tam ekran efektleri işlemcide hesaplanıyor.
- GPU her kare için bütün bellek adreslerini fiziksel adres olarak kullanır. Güvenliği sürücünün komut denetimi sağlar.
- Hız sayıları simülasyondandır, karttaki DDR4 gecikmesini içermez.

## Licence

The licence depends on the folder:

- **Apache-2.0** ([`LICENSE`](LICENSE)): the GPU, its models, the library, the tools and the documents. Copyright 2026 MrPotato123540.
- **GPL-2.0-only** ([`kernel/LICENSE`](kernel/LICENSE)): the Linux driver in `kernel/`.
- **GPL-3.0-or-later** ([`engine/LICENSE`](engine/LICENSE)): the engine in `engine/`, which comes from HPL2 Handyman.

[`LICENSES.md`](LICENSES.md) has the full list, third-party parts included.
