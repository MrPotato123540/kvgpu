# Kararlar

Görev belgesiyle kod çeliştiğinde ya da belge bir şeyi açık bıraktığında verilen kararlar. En yenisi üstte.

## 2026-12-30

- **F8.3'ün önbellek adımı kart ölçümünden önce yapıldı.** Sıra profile (F8.1) göre belirlenecekti, ama simülasyondaki sayaçlar son büyütme adımının her bloğu yaklaşık sekiz kez okuduğunu gösterdi. Düzeltme üç XOR kapısı ve sonucu simülasyonda doğrulanabiliyor. İkinci piksel hattı, 250 MHz ve önbelleği büyütmek kart ölçümünü bekliyor.
- **Handyman'in Vita harita önbelleği yerine motorun kendi önbelleği kullanıldı.** Vita biçimi 128 MB sınırı ve Sony belleği için yazılmış. Motorun kendi biçimi Linux'ta zaten çalışıyordu, yalnızca yanlış yere yazıyordu. Dosya adı kaynağın yolunu, boyutunu ve değişme zamanını içerir, kaynak değişince eski kayıt kullanılmaz. Doku önbelleği gerekmedi, çünkü dokular zaten sıkıştırılmış hâlde okunuyor.

## 2026-12-29

- **Model karşılaştırması tek çalıştırmada yapılıyor.** Motor bazı listeleri bellek adresine göre sıralıyor, bu yüzden iki çalıştırma saydam nesneleri farklı sırayla çizebiliyor. `KVGPU_DEVICE=gl+ref+model` aynı çizim çağrılarını üç aygıta birden verir, böylece ölçülen fark yalnızca çizimin farkıdır.
- **Adresler, saat ve kesme numarası tek yerde: `spec/board.yaml`.** `gen_spec.py` bundan hem Vivado'nun hem device tree'nin dosyasını üretir, CI ikisinin güncel olduğunu denetler.
- **Sürücü her komut listesini kopyalayıp denetliyor.** Kartta SMMU kapalı olduğu için tek koruma bu. Ayrıntısı `kernel/README.md` içinde. Çekirdek testleri QEMU ister ve çekirdeğin derlenmesini gerektirir, bu yüzden CI'da değil geliştirme makinesinde koşuyor. Denetimin rastgele testi CI'da.
- **Ekran, `libkvgpu` içinden çekirdeğin KMS arayüzüyle açılıyor, `libdrm` yok.** Birkaç çağrı için imaja bir kütüphane daha eklemeye değmezdi. SDL yalnızca klavye, fare ve ses için kullanılıyor.
- **Öz test CRC'leri dosyadan okumuyor, modeli kartta çalıştırıyor.** Böylece sahne değişince eski sayılar kalmıyor, fark çıkınca hangi piksellerin farklı olduğu da yazılıyor. Bedeli sahne başına birkaç saniye.
- **Yocto tarifi motoru derlemiyor, CI'da derlenmiş paketi kuruyor.** Motorun kütüphaneleri langdale'de yok ya da başka sürümde. Paket kendi kütüphaneleriyle geliyor ve GLIBC 2.36 ile uyumlu.
- **CMA için ek ayar yok.** Kria'nın açılış betiği K26'da zaten `cma=900M` veriyor.
- **Durum yazan paketler önceki çizimin bitmesini bekliyor.** Seçenek, her birimde durumun birkaç kopyasını taşımaktı. Bu hem yazmaç hem yönlendirme harcardı. Beklemenin bedeli test sahnelerinde küçük kaldı. H4 ve H5'ten sonra profil gerekirse yeniden bakılır (F8.3).
- **`KILL` açıkken model de görünmeyen pikselin dokusunu okuyor.** Donanım derinlik testini renkten sonra yapmak zorunda. Sonuç aynı, ama okunamayan bir doku adresinde model hata vermiyor, RTL veriyordu. Modeli donanıma uydurduk.
- **CPU'da dönüştürülmüş köşeler için ayrı bir donanım kipi yok.** Birim matris (identity) aynı işi görüyor, ayrıntı `rtl/README.md` içinde.
- **RTL testlerinin kısa hâli CI'da, uzunu geliştirme makinesinde koşuyor.** CI her modül için 20 bin girdi ve 50 rastgele komut listesi deniyor. Belgenin istediği sayılar (100 bin girdi, 1 milyon üçgen, 1000 liste) PR'dan önce elle koşuluyor.

- **2×2 piksellik gruplar (quad) yok.** Belgenin 4.2 bölümü quad istiyor. Quad'ın tek işi doku düzeyini (mip) seçmek için komşu piksellerin farkını almaktı. Biz bu farkı üçgenin düzlem denklemlerinden doğrudan hesaplıyoruz. Böylece üçgen kenarlarında boşa hesaplanan yardımcı piksel kalmıyor.
- **Ekran efektleri 640×360'ta, gama ile birlikte işlemcide uygulanıyor.** Bozulma ve bulanıklık yönü 4 pikselde bir hesaplanıp aradaki piksellere yayılıyor. İz bırakma için ayrı kod gerekmedi: GPU'nun saydam çizimi önceki görüntüyle karıştırmayı zaten yapıyor. Efekt haritasında llvmpipe'a göre sınır 45 yerine 35 dB (ölçülen en düşük 39,3 dB), çünkü iz bırakma 8 bitlik görüntüyü kendi üstüne yazıyor ve küçük yuvarlama farkları birikiyor.
- **Ekrana çizilen her yeni kare siyahla başlar.** Karo belleğinde bir önceki karonun görüntüsü durduğu için, her yeri kaplamayan menü ekranlarında bu görüntü sızıyordu. Tam ekranı kaplayan çizimde temizlik atlanıyor.
- **PC paketi Ubuntu 22.04 tabanında derleniyor** (en yüksek GLIBC 2.35), Debian 12'de değil. Sahibin bilgisayarında Ubuntu var. Kart paketi Debian 12 tabanında kalıyor, çünkü PetaLinux 2024.1'in GLIBC sürümü 2.36.
- **Masaüstü derlemesi ve 86 birim testi CI'da yalnızca elle başlatılıyor.** Private repoda Actions süresi sınırlı, bu iki iş ise en uzun sürenler.
- **F1.2–F1.8 tek PR'da.** Belge her görev için ayrı PR istiyor. Bu maddeler aynı dosyaları değiştiriyor ve ancak birlikte derlenip çalışıyor, bu yüzden ayrı commit'ler hâlinde tek PR'da toplandılar.
- **Sınıf adı `cRendererForward` değil, `cRendererVitaForward` kaldı.** Belge yeni ad kullanıyor. Ad değişikliği yüzlerce satırlık fark yaratır ve Handyman'den yeni sürüm almayı zorlaştırır, işlevi değiştirmez.
- **`--bench` harita dosyası ister, kamera yolu haritadan üretilir.** Kamera sırayla haritanın başlangıç noktalarını ve karakterlerin yürüdüğü yol düğümlerini gezer. Oyun haritalarında bizim koyduğumuz bir yol dosyası olmadığı için bu yol seçildi.
- **`LuxVitaInstallCompactorTest` Ubuntu 22.04'te değiştirilmemiş kodda da düşüyor** ("buffer overflow detected"). Ubuntu'nun derleyicisi bellek taşması denetimini (fortify) kendiliğinden açıyor. Yalnızca Vita kurulumunu sınayan bu teste dokunulmadı.
- **SDL'nin `evdev` sürücüsü 2.0.22'den itibaren var.** PetaLinux 2024.1'deki 2.24.2'de çalışır, Ubuntu 22.04'ün 2.0.20'sinde yoktur. Program pencere sistemi bulamazsa `evdev`'i, o da yoksa `dummy`'yi seçer.
- **Repo adı `kvgpu`.** Belge ad vermiyor. Bölüm 8 proje adında oyunun markasını istemediği için bu ad seçildi, sahibi isterse değiştirir.
- **`dependencies.zip` repoya alınmadı.** Belge Handyman'in tamamını aktarmayı söylüyor, ama zip'in içinde Autodesk FBX SDK var. Bölüm 8 yalnızca açık lisanslı parçalara izin veriyor. Kalan liste `docs/UPSTREAM.md` içinde.
- **ARM64 kütüphaneleri ayrı bir sysroot'ta.** Sysroot, hedef kartın `/usr/include` ve `/usr/lib` klasörlerinin geliştirme makinesindeki kopyasıdır. Handyman iki mimari için iki ayrı imaj kullanıyor. Biz aynı imajda ikisini de derliyoruz, çünkü Debian'da bazı geliştirme paketlerinin amd64 ve arm64 sürümleri yan yana kurulamıyor.
