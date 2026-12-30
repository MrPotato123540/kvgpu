# Geliştirme ortamı

Motoru, modelleri ve RTL'i derlemek için gereken her şey tek komutla kurulur.
İki yol vardır; ikisi de aynı betikleri kullanır.

## Docker ile (Debian 12)

```sh
docker build -t kvgpu-dev .        # imajı kurar; araçlar kaynaktan derlenir
docker run --rm -it \
  -v "$PWD:/work" -w /work \
  --user "$(id -u):$(id -g)" \
  kvgpu-dev
# --rm    : kapanınca kapsayıcıyı siler
# -it     : etkileşimli kabuk açar
# -v / -w : repoyu /work olarak bağlar ve orada başlar
# --user  : üretilen dosyalar root'a değil sana ait olur
```

Debian paketleri `snapshot.debian.org` üzerinden sabit bir günün deposundan
gelir, bu yüzden imaj ileride de aynı sürümlerle kurulur.

## Docker'sız, root yetkisi olmadan (Debian veya Ubuntu)

```sh
tools/dev/setup.sh      # ~/.local/share/kvgpu-dev altına kurar
tools/dev/run.sh bash   # ortamın içinde komut çalıştırır; repo /work altındadır
```

Bu yol paketleri indirip bir dizine açar ve kullanıcı ad alanı (user
namespace, root yetkisi gerektirmeyen yalıtım) ile o dizinin içinde çalışır.
Sisteme hiçbir şey kurmaz; kaldırmak için dizini silmek yeter.

## Denetimleri kendi makinende koşmak

GitHub'ın koştuğu denetimler tek betikte. Private repoda Actions dakikası sınırlı olduğu için PR açmadan önce burada koşulur.

```bash
tools/check_all.sh
# Seçeneksiz: oyun dosyası, kopya kod, betik ve birim testleri ile kısa RTL testleri

tools/check_all.sh engine build/motor
# engine      : motoru derler, test sahnelerini çizdirip modelleri karşılaştırır
# build/motor : derleme klasörü, yoksa oluşturulur
```

GitHub'da elle başlatılan işler, Actions sayfasındaki "Run workflow" düğmesiyle seçilir:

| İş akışı | Seçenek | Ne yapar |
|---|---|---|
| Engine | `packages` | Kart ve PC paketlerini derler |
| Engine | `desktop` | Değiştirilmemiş masaüstü çizicisini ve 86 birim testini derler, yaklaşık iki saat |
| Yocto | `parse`, `build` | Tarifleri denetler, ya da sürücüyü ve öz testi derler (saatler) |
| Development image | | Geliştirme imajını baştan derler |

## İçinde ne var

| Araç | Ne için |
|---|---|
| gcc (x86-64) | PC derlemesi, birim testleri |
| aarch64-linux-gnu-gcc ve `/opt/sysroot-arm64` | Kart için çapraz derleme (cross compile) |
| qemu-aarch64-static | ARM64 programlarını PC'de denemek |
| Verilator, sv2v, Yosys | RTL simülasyonu ve sentez denetimi |
| Mesa llvmpipe | Ekran kartı olmadan OpenGL |
| Shaderc | Motorun Vulkan yolu (yalnızca PC'de) |

Sürümler ve sağlama toplamları (checksum) `tools/dev/versions.env` içindedir.
Kurulumun çalıştığını `tools/dev/check_env.sh` denetler.

Ubuntu 22.04'ün glibc'si 2.35, kart imajınınki 2.36'dır; yani Ubuntu 22.04
sysroot'uyla derlenen programlar kartta da açılır.
