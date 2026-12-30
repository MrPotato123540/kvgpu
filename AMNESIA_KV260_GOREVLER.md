# Amnesia: The Dark Descent'i Kria KV260'ta çalıştırma

## Duet görev listesi

Bu dosya projenin tek iş listesidir.

- **Duet** her şeyi yazar: motor uyarlaması, GPU'nun C++ modeli, SystemVerilog kodu, Linux sürücüsü, Yocto katmanı, Vivado betikleri, testler ve belgeler.
- **Repo sahibi** yalnızca Vivado'yu, PetaLinux'u ve kartı çalıştırır, raporları gönderir (Bölüm 7).

Hazırlanma tarihi: 29 Aralık 2026. İncelenen kaynaklar ve commit'ler Bölüm 11'de.

Bir görev, yalnızca **Kabul** satırındaki koşul sağlanınca `[x]` yapılır. Takılan görevin altına `ENGEL:` satırı eklenir ve neden yazılır.

---

## 0. Çalışma kuralları

1. **Bütün işi kendi görevlerinde yap.** Claude Code veya Cowork oturumu başlatma, Fast mode kullanma. Bunlar Duet kredisinden değil, repo sahibinin plan limitinden düşer.
2. **Kart gerektirmeyen işi öne al.** Duet promosyon kredisi 8 Ocak 2027 23:59 PT'de (Türkiye saatiyle 9 Ocak 10:59) bitiyor. Kullanılmayan kısım her haftalık sıfırlamada siliniyor ve hesapta 24 saatlik bir üst sınır da olabilir. Öncelik sırası Bölüm 6'nın başında. **Kredi bittikten sonra iş plan limitinden düşer.** Kredinin bittiğini görürsen veya 8 Ocak geçtiyse dur, devam etmeden önce repo sahibine sor.
3. **Repo private kalacak.** GitHub'da public bir reponun fork'u da public olur ve görünürlüğü ayrıca değiştirilemez. Bu yüzden Fork düğmesini kullanma. Yeni bir private repo aç, kaynak kodu oraya aktar. *(30 Aralık 2026'da değişti: repo sahibi repoyu herkese açtı.)*
4. **Oyun dosyası kullanma.** Model, doku, ses, harita, script, yazı tipi, shader, ekran görüntüsü veya gerçek oyundan alınmış kayıt (trace) repoya girmez. Bunları indirme, repo sahibinden isteme, Steam hesabı bilgisi de isteme. Bu kural repo private iken de geçerli. Testler için F1.5'teki özgün sahneleri kullan.
5. **Commit'lerin yazarı repo sahibi olsun.** `Co-Authored-By`, `Claude-Session` gibi satırlar ekleme. Dosyalara gerçek ad, okul veya e-posta yazma.
6. **Her görev ayrı dal ve ayrı PR.** CI yeşilse kendin birleştir, onay bekleme. *(30 Aralık 2026'da değişti: PR açılmıyor. Bütün denetimler yerelde geçince iş doğrudan `main` dalına push'lanır, sonuçlar commit metnine yazılır.)*
7. **Kanıtsız "tamam" yok.** Görevi kapatırken çalıştırdığın komutu ve sonucunu PR'a yaz. Çalıştırmadığın testi geçmiş gösterme. Her sayının yanına "ölçüm" veya "tahmin" yaz.
8. **Sonucu erken paylaş.** Uzun işlerde ilk sonucu hemen `docs/DURUM.md` dosyasına ekle. Repo sahibinden bir şey bekliyorsan durma, bağımsız sıradaki göreve geç.
9. **Belge ile kod çelişirse koda güven.** Farkı tarih ve gerekçeyle `docs/KARARLAR.md` dosyasına yaz, sonra bu dosyayı güncelle.
10. **Dil:** kod, kod yorumları ve commit mesajları İngilizce, `docs/` Türkçe. Türkçe metinde terimi ilk geçtiği yerde İngilizcesiyle ver ve kısaca açıkla.

---

## 1. Hedef

**v1 şu olunca biter:** KV260, sahibinin kendi Steam dosyalarıyla ana menüyü açar, yeni oyun başlatır ve ilk haritayı 640×360 sahne, 1280×720 çıkışla oynanabilir şekilde çizer. Hedef 30 FPS, kabul edilen alt sınır 20 FPS.

**v1 görüntüsü PC sürümüyle aynı değildir.** Temel alınan çizici (renderer) PS Vita için sadeleştirilmiştir:

- Nesne başına tek yerel ışık kullanır.
- Gölge, normal ve specular haritası, bloom, su yansıması ve kırılması yoktur.
- Etkileşimli nesnelerin parlama ve dış çizgi efektleri kapalıdır.

Bu özellikler hız hedefi tutunca F9'da eklenir.

**Kapsam dışı:** genel amaçlı OpenGL veya Vulkan sürücüsü, Windows desteği, oyunun içerik dosyalarını değiştirmek.

---

## 2. Araştırmada bulunanlar

| # | Bulgu | Projeye etkisi |
|---|---|---|
| 1 | Resmî Amnesia reposu, README'sine göre artık derlenmiyor: gereken FBX SDK 2012 bulunamıyor. Kod 35 GLSL dosyasını adıyla çağırıyor, ama hiçbiri repoda yok. | Resmî repo temel alınmayacak. |
| 2 | **HPL2 Handyman** (GPL-3.0) motoru 64 bit ARM Linux'ta derliyor, FBX'i ve eski kütüphane sorunlarını çözmüş. | Temel kod bu olacak. ARM uyarlamasının büyük kısmı hazır. |
| 3 | Aynı fork'ta PS Vita için ayrı bir **forward çizici** var: 480×272 sahne, RGBA8 renk, 16 bit derinlik, nesne başına 1 ışık. Varsayılan ayarda sahne için 7 shader programı kullanıyor ve kaynakları repoda. Arayüzün 2 programı yalnızca renk ve doku × renk hesaplıyor. | GPU'yu bu küçük ve sabit işe göre tasarlayabiliriz. |
| 4 | Vita sürümü 444 MHz CPU ve 222 MHz GPU ile çalışıyor. KV260'ta 4 adet 1333 MHz Cortex-A53 var. | CPU tarafı umut verici, ama henüz ölçülmedi. H2 testi bunu gösterecek. Fizik kütüphanesi (Newton 2.31) ARM64'te SIMD kullanmadan çalışıyor, orada kazanç payı var. |
| 5 | KV260'ın programlanabilir kısmı (PL): 117.120 LUT, 234.240 FF, 1.248 DSP, 144 BRAM (36 Kb), 64 URAM (288 Kb). | Bölüm 4.7'deki bütçe bu sayılara dayanıyor. |
| 6 | 640×360 renk + derinlik 1,84 MB tutuyor ve 60 URAM'e sığıyor. | Kare belleği çip içinde durabilir, DDR4 trafiği ciddi azalır. |
| 7 | KV260'ın HDMI ve DisplayPort çıkışlarının ikisi de işlemci tarafındaki (PS) DisplayPort'tan besleniyor. Çekirdek sürücüsü bellekten görüntü gösterebiliyor. | PL'den video çıkışı yazmaya gerek yok. |
| 8 | PetaLinux 2024.1: Linux 6.6, Yocto "langdale". PL paketi için `dfx_user_dts` sınıfı kullanılıyor. | Sürücü ve katman bu sürümlere göre yazılacak. |
| 9 | FuryGpu, aynı FPGA ailesinden bir Kria modülünde sabit işlevli GPU'yu 400 MHz'de çalıştırdı. | 200 MHz hedefi makul. Kodu açık değil, ondan kod alınmayacak. |

**Bilinen belirsizlikler**

- Handyman'in README'sine göre oyun her platform ve ayarda baştan sona oynanarak denenmedi, ARM64 Linux sürümü deneysel ve Vita'da kare hızı ayarı sürüyor.
- Shader'ların işlem sayısı ölçüldü (`docs/shader_olcum.md`): tek spot ışıklı ve sisli katı yüzey fragman başına 60 çarpma, 39 toplama, 7 bölme, 3 karekök ve 1 doku okuması yapıyor. Işıma dokusu ve dither açıkken 65 çarpma ve 2 doku okuması. Yalnızca bütün ekran efektleri açıkken 9 doku okuması gerekiyor, o yüzden efektler v1'de ARM'da kalıyor.
- ~~Oyunun gerçek haritalarında çizim çağrısı, üçgen ve üst üste çizim (overdraw) sayısı bilinmiyor.~~ H3 raporuyla geldi (30 Aralık): ağır karede 630 çizim, 130 bin üçgen, sahnede 14 kata kadar üst üste çizim. Ayrıntısı `docs/DURUM.md` içinde.

---

## 3. Mimari kararlar

| Karar | Neden | Ne zaman değişir |
|---|---|---|
| **K1.** Temel kod HPL2 Handyman, commit `daf0a23a` | ARM64 derlemesi ve bağımsız shader'lar hazır | Handyman derlenmezse: `shamazmazum/AmnesiaTheDarkDescent` (ARM64'te denenmedi) |
| **K2.** Deferred çizici yerine Vita forward çizicisi | Çoklu çizim hedefi, G-buffer ve occlusion query gerekmiyor | Değişmez |
| **K3.** GPU sabit işlevli (fixed-function): birkaç kip, komut seti ve derleyici yok | Yazması, doğrulaması ve hızlandırması çok daha kolay | F9'daki efektler sığmazsa küçük bir programlanabilir birim eklenir |
| **K4.** Kare belleği URAM'de, en çok 640×360. Daha büyük hedefler 640×360 karolar halinde, komut listesi her karoda yeniden oynatılarak çizilir | Çizim sırasında DDR4'e renk ve derinlik trafiği olmaz | URAM yetmezse derinlik 16 bite iner (45 URAM) |
| **K5.** OpenGL yazılmaz. Motorun `iLowLevelGraphics` soyut sınıfı için yeni bir backend yazılır | Motor çizim işlerini bu sınıf üzerinden yapıyor, Vita ve Vulkan sürümleri de aynı yolu izlemiş | Değişmez |
| **K6.** İki C++ modeli: `refgpu` (float, matematik referansı) ve `kvmodel` (RTL ile bit bit aynı) | Hatanın matematikte mi donanımda mı olduğu hemen anlaşılır | Değişmez |
| **K7.** RTL taşınabilir SystemVerilog, GPU çekirdeğinde Xilinx IP yok | Bütün tasarım Verilator'da simüle edilebilir | Yalnızca üst seviyede SmartConnect ve saat üreteci IP'si |
| **K8.** Görüntü, PS DisplayPort'a DRM/KMS ile verilir | Çekirdek sürücüsü hazır | Değişmez |
| **K9.** Ekran efektleri önce ARM'da NEON ile yapılır | Sürekli açık değiller, ilk sürümde donanımı büyütmeye değmez | CPU'da 4 ms'yi geçerse F9'da donanıma taşınır |
| **K10.** Hedef saat 200 MHz, tek saat alanı | Zamanlamayı kapatmak kolay, bütçe yeterli | Bütçe yetmezse 250 MHz veya ikinci piksel hattı |

---

## 4. GPU sözleşmesi

Bu bölüm donanımın neyi yapması gerektiğini tanımlar. Ayrıntılı ve bağlayıcı sürümü F2'de `docs/SPEC.md` olacak.

### 4.1 Girdi

- Yalnızca üçgen listesi, 16 bit indeks.
- Köşe (vertex) 72 bayt: `position` float4 (0), `normal` float3 (16), `color` float4 (28), `texcoord` float3 (44), `tangent` float4 (56). Parantez içi bayt konumudur. `tangent` v1'de okunmaz.
- Çizim başına: model-view-projection, model-view, normal ve UV matrisleri, ışık, sis, doku ve durum bilgileri.
- İskelet animasyonu, parçacıklar, görünürlük ve ışık seçimi CPU'da kalır. Handyman'de çok iş parçacıklı iskelet hesabı zaten var.

### 4.2 Üçgen işleme

Kırpma (en az yakın düzlem), perspektif bölme, arka yüz eleme, scissor dikdörtgeni, polygon offset, top-left kuralı ve 2×2 piksellik quad'lar.

### 4.3 Fragman kipleri

| Kip | Kullanan programlar | Yaptığı iş |
|---|---|---|
| **A. LIT** | Solid, LitDecal | Doku × köşe rengi, alfa testi, sıralı saydamlık (dither), ışıma dokusu, 1 nokta veya spot ışık, ortam ışığı, sis |
| **B. BLEND** | Translucent | Doku × köşe rengi, dither, sise göre saydamlık, 5 ayrı malzeme formülü |
| **C. SKY** | SkyBox | Cube map × renk |
| **D. GUI** | Renkli ve dokulu arayüz | Köşe rengi, isteğe bağlı doku |
| **E. COMPOSITE** | SceneComposite | Sahneyi bilinear büyütme, gamma tablosu |
| **F. EFFECTS** | SceneEffectsComposite, ImageTrailAccum | Bozulma, radyal bulanıklık, sepya, iz bırakma. v1'de ARM'da |

Denklemlerin kaynağı `HPL2/core/sources/impl/VitaGxmForwardShaderSources.cpp`. Tek ışıklı sürüm için `SpecializeFixedOneLightFragment` fonksiyonundaki sadeleştirmeyi esas al. Işık sönümü, sis eğrisi ve gamma için donanıma formül gömme. Bunları 256 girişli, sürücünün yüklediği tablolar (LUT) yap ki sonradan oyunun kendi sönüm dokuları da kullanılabilsin.

### 4.4 Doku birimi

- Biçimler: BC1, BC2, BC3 (DXT1/3/5) ve RGBA8. Diğer biçimler yüklenirken RGBA8'e çevrilir.
- Bilinear filtre ve mipmap, wrap ve clamp, v1'de 2 doku birimi. Cube map yalnızca kip C için.
- Önbellek, çözülmüş 4×4 blokları tutar. Doku DDR4'te sıkıştırılmış kalır.

### 4.5 Derinlik ve karıştırma

- Derinlik karşılaştırma fonksiyonları, derinlik yazma, renk maskesi, erken derinlik testi.
- Altı karıştırma (blend) kipi yeterli:

| Kip | Kaynak × | Hedef × |
|---|---|---|
| None | 1 | 0 |
| Add | 1 | 1 |
| Mul | 0 | kaynak renk |
| MulX2 | hedef renk | kaynak renk |
| Alpha | kaynak alfa | 1 − kaynak alfa |
| PremulAlpha | 1 | 1 − kaynak alfa |

Arayüzdeki "Modulate" kipi matematiksel olarak Mul ile aynıdır.

### 4.6 v1'de gerekmeyenler

Stencil, çoklu çizim hedefi, occlusion query, MSAA, 3B doku, float çizim hedefi, geometry shader ve programlanabilir shader. Vita sürümü arayüz kırpmasını stencil ile yapıyor, bizde piksel hassasiyetli scissor bunun yerini alır.

### 4.7 Bütçe

**Piksel bütçesi (tahmin).** 200 MHz ve saat başına 1 fragman, 30 FPS:

| Geçiş | Çözünürlük | Varsayılan üst üste çizim | Fragman/s | Kapasitenin payı |
|---|---|---|---|---|
| Sahne | 640×360 | 4 | 27,6 milyon | %14 |
| Büyütme + arayüz | 1280×720 | 1,5 | 41,5 milyon | %21 |
| Sahne (sonraki hedef) | 1280×720 | 4 | 110,6 milyon | %55 |

Bu tablo doku önbelleği kaçırmalarını ve boru hattı beklemelerini içermez, o yüzden pay bırakıldı.

**Çip içi kare belleği (hesap).** 64 URAM var:

| Boyut | Biçim | Bayt | URAM |
|---|---|---|---|
| 480×272 | RGBA8 + D24S8 | 1.044.480 | 32 |
| 640×360 | RGBA8 + D16 | 1.382.400 | 45 |
| **640×360** | **RGBA8 + D24S8** | **1.843.200** | **60** |
| 960×540 | RGBA8 + D16 | 3.110.400 | 96, sığmaz |

**Kaynak sınırları (hedef).** LUT en çok %70, DSP %50, BRAM %70, URAM 60 adet. Bir modül kendi payını aşarsa PR birleştirilmez.

**Bellek (tahmin).** Karede 100 bin üçgen için köşe verisi yaklaşık 150 MB/s. Tek bir 128 bit HP portu 200 MHz'de teorik 3,2 GB/s taşır.

---

## 5. Repo yapısı

```text
/
├─ AMNESIA_KV260_GOREVLER.md   bu dosya
├─ docs/       SPEC.md, DURUM.md, KARARLAR.md, UPSTREAM.md, PETALINUX.md, HATA_AYIKLAMA.md
├─ engine/     HPL2 Handyman kopyası ve bizim backend         GPL-3.0-or-later
├─ spec/       kvgpu.yaml: yazmaç ve komutların tek kaynağı
├─ model/      refgpu ve kvmodel
├─ libkvgpu/   kullanıcı alanı kütüphanesi (model / verilator / drm)
├─ rtl/        SystemVerilog GPU
├─ tb/         testbench'ler
├─ vivado/     saf Tcl betikleri, XDC
├─ kernel/     kvgpu.ko ve device tree overlay                GPL-2.0-only
├─ yocto/      meta-kvgpu
├─ scenes/     kodla üretilmiş özgün test sahneleri           CC0
├─ tools/      varlık denetimi, ölçüm, rapor okuma
└─ reports/    repo sahibinin gönderdiği sentez ve kart raporları
```

---

## 6. Görevler

### Öncelik sırası

| Sıra | Görevler | Neden |
|---|---|---|
| 1 | F0, F1 | H2 testini açar. Projenin hızını en çok belirleyecek sayı CPU süresidir |
| 2 | F2, F3 | Oyunu PC'de, hiç donanım olmadan bizim GPU modeliyle çizdirir |
| 3 | F4 | En çok yazma ve simülasyon burada, F3 ile paralel yürür |
| 4 | F5.1–F5.3, F6.1–F6.4 | Sahibin sentezine hazırlık |
| 5 | Kalanlar | Kart sonuçlarına bağlı |

8 Ocak'a kadar mümkün olduğunca ilk dört sırayı ilerlet. Hepsinin yetişeceği varsayılmıyor.

### F0. Altyapı

- [x] **F0.1 Private repo.** Yapıyı Bölüm 5'teki gibi kur. HPL2 Handyman'in `daf0a23a` sürümünü `engine/` altına aktar, `LICENSE` ve telif satırlarını koru.
  - **Kabul:** repo private görünüyor, `docs/UPSTREAM.md` kaynak adresini, commit'i ve bizim değişikliklerimizi listeliyor.
- [x] **F0.2 Varlık bekçisi.** `tools/check_assets.py` oyun dosyası uzantılarını (`.dds .dae .msh .map .ent .mat .hps .ogg .lang .ps` ve benzerleri) `scenes/` dışında reddetsin. `engine/` içindeki meşru dosyalar için beyaz liste kullan. Hem pre-commit hem CI'da çalışsın.
  - **Kabul:** kasıtlı eklenen sahte bir `.dds` CI'ı kırıyor.
- [x] **F0.3 Geliştirme ortamı.** Sürümleri sabitlenmiş Dockerfile ve root gerektirmeyen kurulum betiği: Debian 12 tabanı, Verilator 5.x, Yosys, sv2v, aarch64 çapraz derleyici, qemu-user, Mesa llvmpipe.
  - **Kabul:** temiz makinede tek komutla kuruluyor.
- [x] **F0.4 CI.** Lint, birim testleri, ARM64 derlemesi ve varlık bekçisi. Private repolarda Actions süresi sınırlı olduğu için uzun simülasyonları kendi bilgisayarında koş.
  - **Kabul:** boş bir PR yeşil dönüyor.
- [x] **F0.5 Kayıt dosyaları.** `docs/DURUM.md`, `docs/KARARLAR.md` ve kökte `LICENSES.md`.
  - **Kabul:** üçü de ilk içerikleriyle repoda.

### F1. Motoru ekransız çalıştır

- [x] **F1.1 Değiştirmeden derle.** Handyman'i x86-64 ve ARM64 için derle. Podman yoksa aynı paketleri kullanan bir betik yaz. Kendi testlerini (`VulkanShaderTranslatorTest`, `AngelScriptNativeCallTest`) koş.
  - **Kabul:** iki mimaride de çalıştırılabilir dosya ve test çıktıları.
- [x] **F1.2 `HPL2_VITA` anahtarını ayır.** Bu anahtar 126 dosyada 604 yerde geçiyor ve üç ayrı şeyi karıştırıyor. Şöyle böl: `HPL2_FORWARD_RENDERER` (çizici), `HPL2_LOW_SPEC` (küçük doku ve bellek politikaları), `HPL2_VITA` (yalnızca Sony platformu).
  - **Kabul:** Linux'ta forward çizici açık derleniyor, masaüstü yolunun testleri hâlâ geçiyor.
- [x] **F1.3 Forward çiziciyi taşı.** `RendererVitaForward.cpp` Sony'ye yalnızca zamanlayıcı çağrılarıyla ve `LowLevelGraphicsVitaGxm`, `TextureVitaGxm` başlıklarıyla bağlı. Zamanlayıcıları `std::chrono` ile, bu başlıkları ortak bir arayüzle değiştir.
  - **Kabul:** `cRendererForward` Linux'ta derleniyor ve F1.4 ile çalışıyor.
- [x] **F1.4 Null backend.** `iLowLevelGraphics` ve ilgili sınıfların hiçbir şey çizmeyen sürümü. Kare başına çizim, üçgen, durum değişimi ve doku yükleme sayısını CSV'ye yazsın.
  - **Kabul:** motor bir test sahnesini 1000 kare boyunca hatasız dönüyor.
- [x] **F1.5 Özgün test sahneleri.** Odalar, ışıklar, saydam yüzeyler, decal'ler, parçacıklar ve gökyüzü içeren haritaları kodla üret. Motor kodunda adı geçen `core_box`, `core_pyramid`, `core_5_5_sphere`, `core_7_7_sphere`, `core_12_12_sphere`, `core_dissolve` ve `core_falloff_linear` dosyalarının özgün karşılıklarını da üret, eksik çıkan olursa listeyi tamamla. İstersen `20kdc/HPL2Engine` içindeki `assets/` klasörüne bak: lisans dosyası açıkça yalnızca dokulardan (CC BY-SA 3.0) söz ediyor, modellerin durumu belirsiz.
  - **Kabul:** motor, tek bir Steam dosyası olmadan en az 5 test sahnesi yüklüyor.
- [x] **F1.6 Ölçüm kipi.** `--bench <harita> --frames N --csv dosya`: sabit kamera yolu, sabit zaman adımı. Oyun mantığı, fizik, görünürlük, ışık seçimi, iskelet ve çizim hazırlama sürelerini ayrı yaz.
  - **Kabul:** aynı makinede art arda iki ölçüm arasındaki fark %5'in altında.
- [x] **F1.7 Girdi ve ses.** Pencere sistemi olmadan klavye, fare ve gamepad: SDL2'nin `evdev` sürücüsünü dene (`SDL_VIDEODRIVER=evdev`, SDL 2.24.2 kaynağında var), yetmezse evdev'i doğrudan oku. Ses için önce OpenAL Soft null çıkışı, sonra ALSA (DisplayPort veya USB ses kartı).
  - **Kabul:** null backend ile menüde klavyeyle gezilebiliyor.
- [x] **F1.8 Kart ölçüm paketi.** Kütüphaneleriyle birlikte `kv260-bench.tar.xz`. Gereken en yüksek GLIBC sürümünü raporla, PetaLinux 2024.1'dekinden yeni olmasın. **H2'yi açar.**
  - **Kabul:** paket temiz bir ARM64 rootfs'te (QEMU) test sahnesiyle çalışıyor.

### F2. Belirtim

- [x] **F2.1 Shader ölçümü.** Varsayılan ayarda kullanılan 7 sahne programının (Solid, LitDecal, Translucent, SkyBox, SceneComposite, SceneEffectsComposite, ImageTrailAccum) doku okuması ve aritmetik işlem sayılarını betikle çıkar.
  - **Kabul:** `docs/shader_olcum.md` tablosu ve onu yeniden üreten betik. Bölüm 2'deki tahmin düzeltildi.
- [x] **F2.2 Tek kaynaklı tanım.** Yazmaçlar, komut paketleri ve bit alanları `spec/kvgpu.yaml` içinde. C başlığı, SystemVerilog paketi ve belge tablosu buradan üretilsin.
  - **Kabul:** üretilen dosyalar elle değiştirilirse CI kırılıyor.
- [x] **F2.3 `docs/SPEC.md`.** Sayı biçimleri, yuvarlama, kapsama kuralı, ara değerleme, doku adresleme, her fragman kipinin denklemi, karıştırma, karolama, hata davranışı. Denklemleri matematik olarak yaz, shader metnini kopyalama.
  - **Kabul:** belgeyi okuyan biri kaynak koda bakmadan `kvmodel`'i yazabilir.
- [x] **F2.4 Hassasiyet çalışması.** Float modeline karşı 16, 18 ve 24 bitlik ara değerleri dene.
  - **Kabul:** her sayı biçimi için seçim gerekçesi ve hata tablosu SPEC'te.

### F3. Modeller, kütüphane ve motor bağlantısı

- [x] **F3.1 `refgpu`.** Float referans modeli. Doğrulama için forward shader'ların GLSL karşılığını Mesa llvmpipe'ta çalıştır.
  - **Kabul:** test sahnelerinde llvmpipe'a göre PSNR en az 45 dB.
- [x] **F3.2 `kvmodel`.** SPEC'teki sayı biçimleriyle, RTL'in vereceği sonucu bit bit üreten model. Aşama aşama ara çıktı verebilsin.
  - **Kabul:** `refgpu`'ya göre PSNR en az 40 dB.
- [x] **F3.3 `libkvgpu`.** Tampon yönetimi, komut listesi, fence ve üç arka uç: `model`, `verilator`, `drm`.
  - **Kabul:** aynı komut listesi üç arka uca da değişmeden verilebiliyor.
- [x] **F3.4 Motor backend'i.** `*VitaGxm*` sınıflarını örnek alarak `LowLevelGraphics`, `Texture`, `VertexBuffer`, `FrameBuffer`, `DepthStencilBuffer`, `GpuProgram` ve `GpuShader` için `*KvGpu` sürümleri. Program adları doğrudan fragman kiplerine eşlensin.
  - **Kabul:** test sahneleri motor üzerinden `kvmodel` ile çiziliyor, desteklenmeyen çağrı günlüğe yazılıyor.
- [x] **F3.5 Doku yolu.** BC1/2/3 dokuları açmadan yükle, 4×4 blokları önbelleğe uygun sırala, mipmap ve cube map'i destekle.
  - **Kabul:** her biçim için bilinen girdi ve beklenen çıktı testi.
- [x] **F3.6 Arayüz ve 1280×720 çıkış.** Arayüz komut listesini 4 adet 640×360 karoda yeniden oynat. Karolar arasında yalnızca kayma ve scissor yazmaçları değişsin.
  - **Kabul:** karo sınırlarında tek çizim ile karolu çizim arasında 0 piksel fark.
- [x] **F3.7 Ekran efektleri.** Bozulma, radyal bulanıklık, sepya ve iz bırakma için NEON kodu ve düz C++ karşılığı.
  - **Kabul:** iki sürüm arasında kanal başına en çok 1 fark.
- [x] **F3.8 PC önizleme paketi.** Oyunu `kvmodel` ile pencerede çizen Linux x86-64 paketi. Yavaş çalışması normal. Çizim, üçgen, üst üste çizim ve doku istatistiklerini, oyun içeriği taşımayan bir JSON'a yazsın. **H3'ü açar.**
  - **Kabul:** paket test sahnesiyle açılıyor, JSON'da dosya adı veya görüntü verisi yok.

### F4. RTL

Her modül için ortak kabul koşulları:

- `verilator --lint-only -Wall` temiz.
- Çıktı `kvmodel` ile bit bit aynı, en az 100 bin rastgele girdi.
- AXI tarafında rastgele bekletme ile kilitlenme yok.
- Yosys (`sv2v` ile) kaynak tahmini PR'da.

Yazım kuralları: tek saat, senkron reset, Xilinx'e özel hücre yok, DSP ve URAM çıkarımla (inference). Yorumlar `/*verilator` ile başlamasın, Verilator bunu komut sanar.

- [x] **F4.1 `kv_axi`.** AXI4 okuma ve yazma yöneticileri, hakemler. 128 bit veri, 40 bit adres, 4 KB sınırı. 40 bit gerekli, çünkü 4 GB belleğin üst yarısı `0x8_0000_0000` adresinden başlıyor.
- [x] **F4.2 `kv_csr` ve `kv_cmd`.** AXI4-Lite yazmaçlar, kesme, komut halkası (ring buffer), fence, zaman aşımı, yumuşak reset. Bozuk komut hata kodu üretmeli, GPU'yu kilitlememeli.
- [x] **F4.3 `kv_fbmem`.** URAM kare belleği: temizleme, DDR4'ten yükleme, DDR4'e yazma. En çok 60 URAM.
- [x] **F4.4 `kv_raster`.** Kenar denklemleri, top-left kuralı, quad üretimi, scissor. Komşu üçgenlerde boş veya iki kez çizilen piksel olmamalı (1 milyon rastgele üçgen).
- [x] **F4.5 `kv_zrop`.** Erken ve geç derinlik testi, 6 karıştırma kipi, renk maskesi. Boru hattındaki aynı quad'a art arda yazma durumunu koru.
- [x] **Ara hedef A.** CPU'da dönüştürülmüş köşelerle düz renkli sahne, uçtan uca simülasyonda modelle aynı.
- [x] **F4.6 `kv_interp`.** Perspektif düzeltmeli ara değerleme.
- [x] **F4.7 `kv_tex`.** Mip seçimi, adresleme, önbellek, BC1/2/3 çözücü, RGBA8, bilinear, cube map yüzü seçimi.
- [x] **F4.8 `kv_frag`.** Kip A, B, C, D ve E, yüklenebilir eğri tabloları.
- [x] **Ara hedef B.** Bütün test sahneleri ışıklı ve dokulu, RTL ile `kvmodel` arasında 0 piksel fark.
- [x] **F4.9 `kv_geom`.** İndeks ve köşe okuma, köşe önbelleği, FP32 dönüşümler, kırpma, üçgen kurulumu, polygon offset. CPU'da dönüştürülmüş köşe yolunu hata ayıklama ve B planı için açık tut.
- [x] **F4.10 `kvgpu_top`.** Üst modül, performans sayaçları (meşgul saat, bekleme nedeni, fragman, doku kaçırma), isteğe bağlı ILA noktaları.
- [x] **F4.11 Bütünleşik doğrulama.** `libkvgpu` verilator arka ucuyla bütün sahneler, rastgele komut testi ve uzun koşu.
  - **Kabul:** en az 1000 rastgele komut listesi modelle aynı, kilitlenme yok.

### F5. Vivado

Hedef: Vivado 2024.1, `xck26-sfvc784-2LV-c`. Vivado Windows'ta kurulu olabilir, bu yüzden betikler saf Tcl olsun ve bash gerektirmesin.

- [x] **F5.1 `vivado/ooc.tcl`.** Her modülü tek başına (out-of-context) sentezler, kaynak ve zamanlama raporu yazar. **H4'ü açar.**
  - **Kabul:** betik sözdizimi ve dosya yolları test edildi, Vivado olmadan denenemeyen kısımlar PR'da açıkça yazıldı.
- [x] **F5.2 `vivado/build.tcl`.** Block design'ı baştan kurar: Zynq UltraScale+ PS (`kv260_som` kart dosyası ve `kv260_carrier` bağlantısı), 200 MHz saat, SmartConnect, HP portları, kesme. Sentez, yerleştirme, bitstream ve `.bit.bin` üretir. WNS sıfırın altındaysa hatayla durur. Fan kontrolünü de ekle: AMD'nin K26 başlangıç tasarımında `fan_en_b` A12 pininde. **H5'i açar.**
  - **Kabul:** AMD'nin `kria-vitis-platforms` örnekleriyle karşılaştırıldı, farklar belgelendi.
- [x] **F5.3 `tools/read_reports.py`.** Raporlardan LUT, FF, DSP, BRAM, URAM, WNS, TNS ve en kötü 10 yolu çıkarır, Bölüm 4.7 sınırlarıyla karşılaştırır.
  - **Kabul:** örnek rapor üzerinde doğru sonuç veriyor.
- [x] **F5.4 Zamanlama döngüsü.** H4 ve H5 raporlarına göre RTL'i düzelt, simülasyonu yeniden koş. *(H5: WNS +0,184 ns, LUT %39,9, URAM %93,8.)*
  - **Kabul:** 200 MHz'de WNS sıfır veya üstü, kaynaklar sınırların içinde.

### F6. Linux

- [x] **F6.1 `kvgpu.ko`.** Linux 6.6 (`xlnx_rebase_v6.6_LTS_2024.1`) için küçük bir DRM render sürücüsü: GEM DMA yardımcılarıyla tampon ayırma, PRIME paylaşımı, komut gönderme, bekleme, kesme.
  - **Kabul:** bu çekirdek kaynağına karşı uyarısız derleniyor.
- [x] **F6.2 Doğrulama ve kurtarma.** Varsayılan device tree'de SMMU kapalı, yani PL'nin yazdığı yanlış bir adres bütün sistemi bozabilir. Sürücü her komuttaki adresi ve boyutu denetlesin, GPU takılırsa zaman aşımıyla sıfırlasın.
  - **Kabul:** sınır dışı adresli ve bozuk komutlar reddediliyor, testleri var.
- [x] **F6.3 Overlay ve paket.** `kvgpu.dtso`, `shell.json`, `kvgpu.bit.bin` düzeni ve CMA boyutu. Varsayılan CMA 256 MB, dokular için artırmak gerekebilir.
  - **Kabul:** `dtc` ile derleniyor, adresler `build.tcl` ile aynı kaynaktan geliyor.
- [x] **F6.4 QEMU testi.** Sürücü aarch64 QEMU'da sahte cihaz kipiyle yükleniyor, ioctl testleri koşuyor.
  - **Kabul:** yükleme, 1000 ayırma ve bırakma, kaldırma hatasız.
- [x] **F6.5 Ekrana verme.** DRM/KMS ile 1280×720 çift tampon, vsync, PRIME ile kopyasız paylaşım.
  - **Kabul:** `vkms` veya benzeri sanal ekranda sayfa çevirme çalışıyor.
- [x] **F6.6 `meta-kvgpu`.** Yocto langdale uyumlu katman: çekirdek modülü, `dfx_user_dts` ile PL paketi, `libkvgpu`, öz test ve oyunun motoru. Oyun verisi içermez. Kurulum adımları `docs/PETALINUX.md` içinde, her komutun seçenekleri açıklanmış olsun. **H6'yı açar.**
  - **Kabul:** tarifler ayrıştırılıyor ve en az çekirdek modülü ile öz test derleniyor.
- [x] **F6.7 `kvgpu-selftest`.** Kimlik yazmacından ışıklı sahneye kadar T0–T5 adımları (F7). Her adım PASS veya FAIL yazar, çıktının CRC'sini model sonucuyla karşılaştırır.
  - **Kabul:** verilator arka ucunda bütün adımlar PASS.

### F7. Kartta ilk çalıştırma

Her adım H7 veya H8 raporuyla kapanır. Bir adım geçmeden sonrakine geçme.

- [ ] **T0** Kimlik yazmacı okunuyor, kesme geliyor.
- [ ] **T1** DDR4 okuma ve yazma, 40 bit adresin üst bölgesi dahil.
- [ ] **T2** Düz renk temizleme ekranda görünüyor.
- [ ] **T3** Tek renkli üçgen, CRC modelle aynı.
- [ ] **T4** Dokulu ve ışıklı küp.
- [ ] **T5** Bütün özgün sahneler, CRC modelle aynı.
- [ ] **T6** Oyunun ana menüsü.
- [ ] **T7** İlk harita, hareket ve etkileşim.
- [x] **F7.1 `docs/HATA_AYIKLAMA.md`.** Belirti, olası neden, istenecek günlük tablosu. Örnek: ekran siyahsa önce T2, titreme varsa önbellek ve bellek sırası, takılma varsa zaman aşımı kaydı.
  - **Kabul:** T0–T7'nin her biri için en az iki belirti yazılı.

### F8. Hız ve kararlılık

- [ ] **F8.1 Profil.** `perf` ve GPU sayaçlarıyla darboğazı bul.
  - **Kabul:** kare süresinin en az %90'ı CPU veya GPU kalemlerine dağıtılmış.
- [ ] **F8.2 CPU.** Sırayla dene: çizim sıralaması ve daha az durum değişimi, çok iş parçacıklı iskelet hesabı, 30 Hz fizik (Handyman'de tanı amaçlı kodu var), oyun mantığı ile çizim hazırlamayı ayrı çekirdeklere bölmek, Newton'un SSE ile yazılmış hızlı yolunu NEON'a taşımak (Handyman'in ARM64 yaması bu yolu kapatıyor).
  - **Kabul:** her deneme önce ve sonra ölçümüyle kayıtlı.
- [ ] **F8.3 GPU.** Önbellek boyutu, ön getirme (prefetch), ikinci piksel hattı, 250 MHz. *(İkinci piksel hattı ve ikinci köşe birimi yazıldı, `-pipes 2 -units 2` ile açılıyor; Vivado sonucu bekleniyor.)*
  - **Kabul:** değişiklikler model ve RTL testlerini geçiyor.
- [x] **F8.4 Yükleme süresi.** Handyman'deki harita ve doku önbelleklerini Linux için uyarla.
  - **Kabul:** ikinci yükleme ilkinden hızlı, sayılar raporda.
- [ ] **F8.5 Dayanıklılık.** 33 kampanya haritasının yükleme testi, 30 dakikalık kesintisiz çalışma, sıcaklık kaydı.
  - **Kabul:** çökme ve kilitlenme yok.

### F9. Görüntü kalitesi

Yalnızca T7 en az 30 FPS verince başla. Her maddeyi tek tek ekle, ölç, yavaşlatırsa ayarla kapatılabilir yap.

- [ ] Trilinear filtre
- [ ] Nesne başına 2–4 ışık (fork'taki Solid programı 4 ışığa kadar destekliyor)
- [ ] Normal ve specular haritaları
- [ ] Spot ışık gölgesi (fork'ta programı hazır, varsayılan kapalı)
- [ ] Bloom
- [ ] Ekran efektlerini donanıma taşıma
- [ ] Stencil ve nesne vurgusu
- [ ] Su yansıması ve kırılması
- [ ] 1280×720 sahne

### F10. Kapanış

- [x] **F10.1 Lisans denetimi.** Bölüm 8'deki listeyi dosya dosya doğrula.
  - **Kabul:** `LICENSES.md` eksiksiz, "BELİRSİZ" satır yok.
- [ ] **F10.2 README.** Kurulum, bilinen eksikler, ölçüm sonuçları. Oyun görüntüsü içermesin.
  - **Kabul:** temiz bir makinede yalnızca README izlenerek PC önizlemesi derleniyor.
- [x] **F10.3 Public kararı.** Repo sahibine tek sayfalık özet sun. Karar onun, repoyu kendin public yapma. *(Kararı repo sahibi 30 Aralık 2026'da verdi ve repoyu açtı.)*
  - **Kabul:** özet teslim edildi, repo hâlâ private.

---

## 7. Repo sahibine kalan işler

Aşağıdaki komut ve dosya adlarını Duet **aynen bu haliyle** çalışır hale getirecek.

| İş | Ne zaman | Duet'e dönecek şey |
|---|---|---|
| **H1** Private repo erişimi | Hemen | Bu dosya kökte, Duet'in yazma izni var |
| **H2** CPU ölçümü | F1.8 bitince | `reports/cpu/` |
| **H3** PC önizleme | F3.8 bitince | JSON raporu ve "görüntü doğru mu" yorumu |
| **H4** Modül sentezi | F5.1 bitince | `reports/ooc/` |
| **H5** Tam bitstream | F5.2 bitince, H3 onayından sonra | `reports/impl/`, bitstream repoya girmez |
| **H6** Karta kurulum (`docs/PETALINUX.md`) | F6.6 bitince | `kvgpu-deneme.txt`, ya da imaj derlenirse hata günlüğü |
| **H7** Kart öz testi | H5 ve H6 bitince | `reports/board/` |
| **H8** Oyunu kartta çalıştırma | T5 geçince | Günlük ve ölçüm dosyası |

### H2. CPU ölçümü (devam kararı)

Oyun klasörünü SD kartın ext4 bölümüne kopyala. Linux büyük/küçük harfi ayırt eder, dosya adlarını değiştirme.

```bash
tar -xJf kv260-bench.tar.xz
# -x : arşivi açar
# -J : xz sıkıştırmasını çözer
# -f : açılacak dosyanın adını alır

cd kv260-bench
./run_bench.sh --game "/home/petalinux/Amnesia The Dark Descent" --out rapor
# --game : kendi Steam kopyanın karttaki yolu
# --out  : CSV sonuçlarının yazılacağı klasör
```

Grafik kapalıyken kare başına CPU süresine göre:

| Sonuç | Karar |
|---|---|
| 25 ms veya altı | Plan aynen sürer |
| 25–40 ms | F8.2 öne alınır |
| 40 ms üstü | Hedef 20 FPS'e iner, repo sahibine sorulur |

### H4 ve H5. Vivado

```powershell
vivado -mode batch -source vivado/ooc.tcl -tclargs all
# -mode batch : Vivado'yu arayüz açmadan çalıştırır
# -source     : çalıştırılacak Tcl betiği
# -tclargs    : bundan sonrası betiğe gider; "all" bütün modüller demek

vivado -mode batch -source vivado/build.tcl
# Projeyi baştan kurar, bitstream üretir, raporları reports/impl/ altına yazar
```

### H7. Kart öz testi

```bash
sudo xmutil unloadapp
# Kartta yüklü PL uygulamasını kaldırır

sudo xmutil loadapp kvgpu
# kvgpu bitstream'ini ve device tree overlay'ini birlikte yükler

sudo kvgpu-selftest --all --out rapor
# --all : T0'dan T5'e bütün adımları koşar
# --out : günlük ve CRC sonuçlarının klasörü
```

İmajda `xmutil` yoksa Duet, `fpgautil` ile çalışan eşdeğer komutu `docs/PETALINUX.md` dosyasına yazsın.

Bu bitstream karta tek başına yüklenir. Başka bir PL tasarımıyla aynı anda çalışması hedeflenmiyor.

---

## 8. Lisans kuralları

| Bileşen | Lisans | Kural |
|---|---|---|
| Amnesia / HPL2, HPL2 Handyman | GPL-3.0-or-later | `engine/` içinde kalır. Değişiklikler tarihli olarak işaretlenir |
| Oyun içeriği | Frictional Games'e ait, GPL kapsamında değil | Hiçbir biçimde repoya girmez |
| `kernel/` | GPL-2.0-only | GPL-3.0 kodundan kopyalama, iki lisans aynı dosyada birleşemez |
| `rtl/`, `model/`, `libkvgpu/` | Public öncesi repo sahibi seçer | `engine/` içinden kod kopyalama, SPEC'ten yaz |
| Newton, AngelScript, SDL2, OALWrapper, zlib | zlib | Bildirimleri koru |
| Ogg, Vorbis, Theora | BSD-3-Clause | Bildirimleri koru |
| DevIL, OpenAL Soft | LGPL | Dinamik bağla veya yeniden bağlama yolu sun |
| Hazır RTL blokları | Dosyasına bak | Yalnızca MIT, BSD, Apache-2.0 veya Solderpad. Her birini `LICENSES.md` dosyasına ekle |
| Vivado IP ve kart dosyaları | AMD | Üretilmiş IP dosyalarını repoya koyma, yalnızca Tcl |
| FuryGpu | Açık değil | Kod veya tasarım dosyası alma |

**Private iken** lisansı belirsiz bir parça bulunursa `LICENSES.md` dosyasına "BELİRSİZ" diye yaz ve kullanmadan önce seçenek öner.

**Public yapmadan önce:** varlık bekçisi bütün git geçmişinde temiz, "BELİRSİZ" satır kalmamış, `rtl/` için lisans seçilmiş, ışık ve sis denklemlerinin shader metninden satır satır çevrilmediği kontrol edilmiş, proje adında oyunun markası yok.

Bu bölüm teknik bir çalışma kuralıdır, hukuki görüş değildir.

---

## 9. Riskler ve B planları

| Risk | Belirti | B planı |
|---|---|---|
| CPU yetmez | H2'de 40 ms üstü | F8.2, sonra 20 FPS hedefi |
| 200 MHz tutmaz | WNS negatif | Ek boru hattı aşaması, 150 MHz. Bütçe buna izin veriyor |
| URAM yetmez | 60'ın üstü | D16 (45 URAM) veya 480×272 sahne (32 URAM) |
| `kv_geom` gecikir | Ara hedef B hazır, F4.9 değil | Köşeleri CPU'da NEON ile dönüştür |
| Handyman'de hata çıkar | Yalnızca bizim sürümde bozuk sahne | Aynı sahneyi masaüstü yolunda dene, hatayı ayır |
| Gerçek oyunda farklı sorun | Testler geçiyor, oyun bozuk | H3'ün JSON raporu ve sahibin tarifi. Görüntü istenmez |
| Kredi biter | Haftalık kredi tükendi veya 8 Ocak geçti | Dur, `docs/DURUM.md` dosyasına kaldığın yeri yaz, repo sahibine sor |

---

## 10. Sözlük

| Terim | Anlamı |
|---|---|
| PS / PL | Zynq çipinin işlemci tarafı / programlanabilir mantık (FPGA) tarafı |
| RTL | Donanımın SystemVerilog ile yazılmış tarifi |
| Forward çizici | Her nesneyi ışığıyla birlikte tek geçişte çizen yöntem |
| Deferred çizici | Önce yüzey bilgilerini belleğe yazıp ışığı sonra hesaplayan yöntem |
| Fragman | Bir üçgenin tek bir piksele düşen parçası |
| Quad | Birlikte işlenen 2×2 fragman |
| Overdraw | Aynı pikselin bir karede kaç kez çizildiği |
| BC1/2/3 | 4×4 piksellik bloklar halinde sıkıştırılmış doku biçimleri (DXT) |
| URAM / BRAM | FPGA içindeki büyük / küçük bellek blokları |
| DSP | FPGA'nin hazır çarpma ve toplama birimi |
| WNS | En kötü zamanlama payı. Negatifse devre hedef saate yetişmiyor |
| Backend | Motorun soyut çizim çağrılarını belli bir donanıma çeviren kod |
| CMA | Linux'ta donanım için ayrılan fiziksel olarak kesintisiz bellek |
| Device tree overlay | Yeni donanımı çalışan Linux'a tanıtan ek tanım |
| PSNR | İki görüntünün benzerliği, dB olarak. Yüksek olması iyidir |

---

## 11. Kaynaklar

**İncelenen kod**

- [FrictionalGames/AmnesiaTheDarkDescent](https://github.com/FrictionalGames/AmnesiaTheDarkDescent), `acc95cde`
- [FridiNaTor1/HPL2-handyman](https://github.com/FridiNaTor1/HPL2-handyman), `daf0a23a` (sürüm 1.5): `docs/VITA.md`, `docs/LINUX.md`, `RendererVitaForward.cpp`, `VitaGxmForwardShaderSources.cpp`
- [20kdc/HPL2Engine](https://github.com/20kdc/HPL2Engine), `f7b0efd2`
- [Xilinx/linux-xlnx](https://github.com/Xilinx/linux-xlnx), `xlnx_rebase_v6.6_LTS_2024.1`: `zynqmp_kms.c`, `zynqmp-sck-kv-g-revB.dtso`, `xilinx_defconfig`
- [Xilinx/meta-xilinx](https://github.com/Xilinx/meta-xilinx), `rel-v2024.1`: `README.dfx.user.dts.md`
- [Xilinx/kria-vitis-platforms](https://github.com/Xilinx/kria-vitis-platforms), `60c3f54f`: KV260 kart tanımı ve fan pini
- SDL 2.24.2: `src/video/dummy/SDL_nullvideo.c`

**Belgeler**

- [K26 SOM veri sayfası (DS987)](https://www.sundance.com/wp-content/uploads/docs/k26-som-Data-Sheet.pdf)
- [KV260 ürün sayfası](https://www.amd.com/en/products/system-on-modules/kria/k26/kv260-vision-starter-kit.html)
- [2024.1 sürüm notları](https://xilinx-wiki.atlassian.net/wiki/spaces/A/pages/2950595219/2024.1+Release)
- [GitHub: fork görünürlüğü](https://docs.github.com/en/pull-requests/reference/forks)
- [Duet promosyon kredisi](https://support.claude.com/en/articles/18709048)
- [FuryGpu haberi](https://www.theregister.com/2024/03/30/furygpu_xilinx_fpga_graphics/)
