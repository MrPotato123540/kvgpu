# Linux sürücüsü

`kvgpu.ko`, GPU'yu Linux'a `/dev/dri/renderD*` aygıtı olarak tanıtan küçük bir DRM (Direct Rendering Manager, çekirdeğin grafik altyapısı) sürücüsüdür. Lisansı GPL-2.0-only.

| Dosya | İşi |
|---|---|
| `kvgpu_drm.h` | Uygulamalarla arayüz (ioctl'ler) |
| `kvgpu_drv.c` | Aygıtı bulma, tampon (buffer) ayırma ve paylaşma |
| `kvgpu_job.c` | Komut halkası, kesme, zaman aşımı ve sıfırlama |
| `kvgpu_check.c` | Komut listelerinin denetimi |
| `kvgpu_fake.c` | Donanımsız deneme aygıtı (`fake=1`) |
| `kvgpu_regs.h` | `spec/kvgpu.yaml`'dan üretilir |

## Neden her liste denetleniyor

Kartın varsayılan ayarında SMMU (GPU ile bellek arasındaki adres denetleyicisi) kapalıdır. Yani GPU'ya verilen yanlış bir adres çekirdeğin belleğini bozabilir. Bu yüzden sürücü şunları yapar:

1. Listeyi kendi belleğine kopyalar. Uygulama listeyi sonradan değiştirse bile çalışan şey denetlenen kopyadır. `CALL` ile çağrılan listeler de kopyalanıp yerine yazılır.
2. Durum yazmaçlarını GPU gibi izler ve her `DRAW`, `LOAD`, `STORE` için dokunulabilecek en geniş adres aralığını hesaplar: köşeler, indeksler, dokuların bütün düzeyleri ve yüzleri, karo hedefleri.
3. Aralık bütünüyle o uygulamanın tek bir tamponu içinde değilse listeyi `EINVAL` ile reddeder.

GPU'yu başka bir uygulama kullandıysa sıradaki listeden önce karo belleği temizlenir, durum ve eğri tabloları geri yüklenir. Böylece uygulamalar birbirinin görüntüsünü göremez.

Bir iş 3 saniyeden uzun sürerse ya da GPU hata verirse sürücü GPU'yu sıfırlar. Bekleyen işler `EIO` ile biter, sonraki işler normal çalışır.

## Derleme ve testler

```sh
make -C kernel KERNEL_SRC=/yol/linux-derleme ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
# KERNEL_SRC    : derlenmiş çekirdeğin çıktı klasörü (make O=... ile verilen yer)
# ARCH          : hedef mimari
# CROSS_COMPILE : çapraz derleyicinin ön eki

kernel/tests/run_qemu.sh /yol/linux-derleme
# Modülü sahte aygıtla ARM64 QEMU'da yükler. Çekirdeğin kilit, bellek ve DMA
# denetimleri açıktır (tests/kernel.config); onların uyarısı da testi düşürür.
```

`run_board_kernel.sh` aynı denemeyi kartın kendi çekirdeği ve kurulum paketiyle yapar, bkz. [`docs/PETALINUX.md`](../docs/PETALINUX.md).

`check_fuzz` rastgele listeleri denetimden geçirir, kabul edilenleri GPU modelinde çalıştırır ve tampon dışına tek bir erişim bile olmadığını doğrular. CI'da koşar.
