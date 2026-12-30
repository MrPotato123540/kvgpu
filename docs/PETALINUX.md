# PetaLinux imajı (H6) ve kartta kurulum

Bu belge `yocto/meta-kvgpu` katmanını PetaLinux 2024.1 projesine ekleyip KV260 için imaj üretmeyi anlatır. Yocto, Linux imajını tariflerden (recipe) derleyen sistemdir. PetaLinux, AMD'nin bunun üstüne kurduğu araçtır. Katman (layer), tariflerin durduğu klasördür.

Katmanın getirdiği paketler:

| Paket | İçinde ne var |
|---|---|
| `kvgpu-mod` | Çekirdek sürücüsü, `kvgpu.ko` |
| `kvgpu` | `/lib/firmware/xilinx/kvgpu`: bitstream, device tree overlay ve `shell.json` |
| `kvgpu-selftest` | Kart öz testi (H7) |
| `kvgpu-game` | Motor ve kütüphaneleri, `/opt/kvgpu`. Oyun verisi içermez |
| `packagegroup-kvgpu` | Hepsini birden kurar |

## 1. İki dosyayı yerine koy

```sh
ls build/vivado/kvgpu.bit.bin
# H5'te üretilen bitstream. Vivado başka bir bilgisayardaysa dosyayı bu yola kopyala.

cp kvgpu-oyun.tar.xz build/
# Oyunun motor paketi. GitHub'da Actions > Engine > Run workflow > packages ile
# derlenir ve "board package" çıktısında durur.
```

Dosyalardan biri yoksa o paket imaja girmez, geri kalanlar derlenir. Böylece bitstream hazır olmadan da imajı deneyebilirsin.

## 2. Projeyi kur

```sh
source /opt/petalinux/2024.1/settings.sh
# PetaLinux komutlarını bu terminale tanıtır; yolu kendi kurulumuna göre değiştir

petalinux-create -t project -s xilinx-kv260-starterkit-v2024.1-final.bsp -n kv260
# -t project : yeni proje oluşturur
# -s         : AMD'nin KV260 başlangıç paketi (BSP); kartın ayarları bundan gelir.
#              Dosya adı indirdiğin sürüme göre biraz farklı olabilir.
# -n kv260   : proje klasörünün adı

cd kv260
petalinux-config
# Menü açılır: Yocto Settings > User Layers > user layer 0
# Oraya bu reponun tam yolunu yaz: /ev/yolun/kvgpu/yocto/meta-kvgpu
# Kaydet ve çık
```

Katman, kaynak kodunu bulunduğu repodan alır. Bu yüzden `meta-kvgpu` klasörünü tek başına başka yere kopyalama, reponun içinde bırak.

```sh
echo 'IMAGE_INSTALL:append = " packagegroup-kvgpu"' >> project-spec/meta-user/conf/petalinuxbsp.conf
# IMAGE_INSTALL : imaja kurulacak paketlerin listesi
# :append       : listenin sonuna ekler; tırnaktan sonraki boşluk gereklidir

petalinux-build
# İmajı derler. İlk seferde saatler sürebilir, sonrakiler yalnızca değişeni derler.

petalinux-package --wic --bootfiles "ramdisk.cpio.gz.u-boot boot.scr Image system.dtb system-zynqmp-sck-kv-g-revB.dtb" --disk-name "sda"
# --wic       : SD karta yazılacak tek dosya üretir (images/linux/petalinux-sdimage.wic)
# --bootfiles : açılış bölümüne konacak dosyalar
# --disk-name : KV260'ta SD kart sda olarak görünür
```

Paketleme bir dosyayı bulamadığını söylerse `ls images/linux` ile gerçek adlara bak. BSP'nin kendi `README` dosyasında da o sürümün tam komutu yazar.

Derleme hata verirse ekrandaki son satırları değil, hatada adı geçen `log.do_...` dosyasını gönder.

### `do_package` adımı "Cannot mkdir: Bad address" derse

Ubuntu 22.04'ün güvenlik güncellemesi almış `tar` programı, dosya açmak için `openat2` adlı yeni bir çekirdek çağrısı kullanıyor. PetaLinux 2024.1'in içindeki `pseudo` bu çağrıyı tanımıyor. `pseudo`, derlemeyi yönetici yetkisi varmış gibi çalıştıran yardımcı programdır. Hatayı Ubuntu 22.04'te Yocto ile gördük (ölçüm). PetaLinux kendi `tar` programını kullanıyorsa sende hiç çıkmaz, bunu henüz deneyemedik.

Çıkarsa Ubuntu 22.04'ün ilk `tar` sürümünü ayrı bir klasöre koy. Sistemindeki `tar` değişmez:

```sh
mkdir -p ~/eski-tar && cd ~/eski-tar
apt-get download tar=1.34+dfsg-1build3
# download : paketi kurmaz, yalnızca bu klasöre indirir
# tar=...  : istenen sürüm; Ubuntu 22.04'ün ilk günkü paketi

dpkg -x tar_*.deb .
# -x : paketin içindekileri kurmadan bu klasöre (.) açar

export PATH="$HOME/eski-tar/bin:$PATH"
# PATH : komutların arandığı klasörler; başa eklenen önce bulunur.
#        Yalnızca bu terminal için geçerlidir, aynı terminalde petalinux-build çalıştır.

cd /ev/yolun/kv260
rm build/tmp/hosttools/tar
# hosttools : derlemenin kullandığı programların kısayolları. İlk derlemede bir
#             kez kurulur; tar kısayolunu silince yenisi eski tar'a bağlanır.
```

## 3. Karta yükle ve dene (H7)

```sh
sudo xmutil unloadapp
# Yüklü PL uygulamasını kaldırır. PL, çipin programlanabilir mantık (FPGA) tarafıdır.

sudo xmutil loadapp kvgpu
# Bitstream'i ve overlay'i yükler. Sürücü (kvgpu.ko) bundan sonra kendiliğinden gelir.

ls -l /dev/dri/
# card0/renderD128 ekran denetleyicisi ya da kvgpu olabilir; iki kart görünmeli

sudo kvgpu-selftest --all --out rapor
# --all : T0'dan T5'e bütün adımlar, ilk hatada durur
# --out : günlük, CRC'ler ve görüntüler bu klasöre yazılır
```

Adımlar ekranda da görünür. Monitör 1280×720 desteklemiyorsa ya da bir masaüstü çalışıyorsa test bunu yazar ve ekransız sürer. Masaüstünü durdurmak için:

```sh
sudo systemctl stop weston 2>/dev/null; sudo xmutil desktop_disable
# weston          : PetaLinux'un küçük masaüstü, kuruluysa durdurur
# desktop_disable : Kria imajlarında masaüstünü kapatır
```

### `xmutil` yoksa

`fpgautil` aynı işi yapar:

```sh
cd /lib/firmware/xilinx/kvgpu
sudo fpgautil -b kvgpu.bit.bin -o kvgpu.dtbo
# -b : yüklenecek bitstream
# -o : ardından uygulanacak device tree overlay

sudo fpgautil -R
# -R : overlay'i geri alır
```

## Bellek

GPU'nun okuduğu her şey fiziksel olarak kesintisiz bellekte durur. Linux bunun için açılışta CMA (Contiguous Memory Allocator) adlı bir alan ayırır. Kria açılış betiği K26 için `cma=900M` verir, yani ek bir ayar gerekmez. Kontrol etmek için:

```sh
grep -i cma /proc/meminfo
# CmaTotal : ayrılan alan, CmaFree : boş kalan
```

Değer 700 MB'nin altındaysa açılış betiğindeki `bootargs` satırında `cma=` değerini değiştir.

### 40 bit adres denemesi (T1)

KV260'ın 4 GB belleğinin üst yarısı `0x8_0000_0000` adresinden başlar. CMA normalde alt yarıya düşer, bu yüzden öz test "no address above 4 GiB" yazar. Üst bölgeyi de denemek için bir kez şu değerle açılış yap:

```
cma=900M@0x800000000-0x880000000
```

`@` işaretinden sonrası, alanın hangi adres aralığından alınacağını söyler. Bu yalnızca deneme içindir. SD kart ya da ağ sorun çıkarırsa eski değere dön, çünkü bazı aygıtlar üst bölgeye erişemez.

## Oyunu çalıştırma (H8)

```sh
kvgpu-oyun --game "/home/petalinux/Amnesia The Dark Descent" --out rapor
# --game : kendi Steam kopyanın karttaki yolu; içindeki hiçbir dosya değiştirilmez
# --out  : rapor ve günlük klasörü

kvgpu-oyun --game "/home/petalinux/Amnesia The Dark Descent" --bench maps/main/ch01/HARITA.map --frames 900
# --bench  : oynamadan bir haritayı ölçer
# --frames : ölçülecek kare sayısı

kvgpu-oyun --game "/home/petalinux/Amnesia The Dark Descent" --out sayim --count
# --count : üçgen, piksel ve doku sayılarını da oyun.json dosyasına yazar;
#           her adımdan sonra GPU'yu beklediği için oyun yavaşlar

kvgpu-dayaniklilik --game "/home/petalinux/Amnesia The Dark Descent" --out dayaniklilik --minutes 30
# Bütün haritaları sırayla yükler, sonra 30 dakika boyunca haritadan haritaya geçer
# --minutes : uzun koşunun süresi; 0 yazarsan yalnızca yüklemeleri dener
```

İki komut da sayıları `kareler.csv` dosyasına yazar: her karenin süresi motorun hangi bölümüne, GPU'yu beklemeye ya da ekranı beklemeye gitmiş. Dayanıklılık koşusu ayrıca `sonuc.txt` (hangi harita yüklendi, kaç ms sürdü, bellek ne kadar) ve `sicaklik.csv` (beş saniyede bir sıcaklık, saat hızı ve bellek) üretir. Harita adları bu dosyalarda geçer, oyunun içeriği geçmez.

İlk harita yüklemesi uzun sürer, sonrakiler `~/.local/share/kvgpu-oyun/.cache` altındaki hazır dosyaları kullanır.

Klavye ve fare doğrudan `/dev/input` altından okunur. Kullanıcın `input`, `video` ve `render` gruplarında değilse `sudo` ile çalıştır.

## Katmanı PetaLinux olmadan deneme

```sh
yocto/check.sh /genis/bir/klasor parse
# AMD'nin açık katmanlarını indirir, tarifleri KV260 için ayrıştırır, görevleri sıralar

yocto/check.sh /genis/bir/klasor build
# Ek olarak sürücüyü ve öz testi derler; derleyici de baştan derlendiği için saatler sürer

yocto/check.sh /genis/bir/klasor image
# Bütün paketleri küçük bir imaja kurar, dosyaların yerinde olduğuna bakar.
# Bu imaj kartı açmaz, yalnızca paketlerin birlikte kurulabildiğini gösterir.
```
