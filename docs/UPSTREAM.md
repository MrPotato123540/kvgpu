# `engine/` nereden geldi, neyi değiştirdik

`engine/` klasörü HPL2 Handyman'in tek bir sürümünün kopyasıdır. GitHub fork'u değildir: public bir reponun fork'u da public olur ve görünürlüğü ayrıca değiştirilemez.

| | |
|---|---|
| Kaynak | https://github.com/FridiNaTor1/HPL2-handyman |
| Commit | `daf0a23a38434958081c5877363ea343695fd5e9` (sürüm 1.5) |
| Aktarma tarihi | 29 Aralık 2026 |
| Lisans | GPL-3.0-or-later, metni `engine/LICENSE` dosyasında |

`LICENSE` dosyası ve kaynak dosyaların başındaki telif satırları olduğu gibi duruyor.

## Aktarılmayan dosyalar

Bunlar kopyaya hiç girmedi, git geçmişinde de yoklar.

| Dosya | Neden |
|---|---|
| `HPL2/dependencies.zip` | İçinde Autodesk FBX SDK ve FMOD başlıkları ile derlenmiş kütüphaneler var, bunları dağıtma hakkımız yok. Derleme için gereken iki açık kaynak parça (OALWrapper ve binreloc) zip'ten çıkarılıp `engine/HPL2/dependencies/` altına kondu. Geri kalan kütüphaneler dağıtımın paketlerinden geliyor, Newton ve AngelScript ise sabitlenmiş kaynaktan derleniyor. |
| `amnesia/src/game/platform/vita/gxm-shader-cache-v1/` | Sony'nin kapalı derleyicisiyle üretilmiş ikili Vita shader'ları. Linux'ta kullanılmıyor. |
| `Lux.ico`, `Lux.icns`, `launcher_bg.jpg`, `App.ico`, `icon0.png`, Linux pencere simgesi, Android simgesi | Oyunun markasını taşıyan görseller. |
| `amnesia/src/launcher/glut32.lib` | Kaynağı belirsiz derlenmiş kütüphane. Eski Windows başlatıcısı için. |

Bu yüzden Windows, macOS, Android ve Vita paketleri bu kopyadan derlenmez. Hedefimiz yalnızca Linux.

## Bizim değişikliklerimiz

Her değişiklik, dosyanın içinde `kvgpu, <tarih>` notuyla da işaretlenir.

| Tarih | Dosya | Değişiklik |
|---|---|---|
| 2026-12-29 | `.gitignore` | `dependencies/` satırı çıkarıldı, çünkü kaynak parçalar artık repoda. |
| 2026-12-29 | `amnesia/src/game/CMakeLists.txt` | Oyunun simgesi yerine CMake içinde yazılan düz renkli 16×16 simge kullanılıyor. |
| 2026-12-29 | `HPL2/core/` ve `amnesia/src/game/` içinde 76 dosya | `HPL2_VITA` anahtarı üçe ayrıldı: `HPL2_FORWARD_RENDERER` (tek geçişli çizici), `HPL2_LOW_SPEC` (küçük doku, bellek ve fizik politikaları), `HPL2_VITA` (yalnızca Sony platformu). |
| 2026-12-29 | `HPL2/core/.../impl/*KvGpu*`, `ForwardBackend.h`, `PerfProbe`, `InputScript`, `amnesia/src/game/LuxBench` | Yeni dosyalar: kendi GPU'muzun motor tarafı, süre ölçümü, betikle tuş basma, `--bench` kipi, çizim istatistikleri. |
| 2026-12-29 | `HPL2/core/sources/impl/PlatformUnix.cpp` | FLTK (eski pencere kütüphanesi) başlığı yalnızca SDL1 ile isteniyor. Bu başlık repoya almadığımız `dependencies.zip` içindeydi. |
| 2026-12-29 | `HPL2/core/sources/gui/GuiGfxElement.cpp` | Animasyonu olmayan metin imleci programı çökertiyordu, düzeltildi. |
| 2026-12-30 | `HPL2/core/.../resources/DerivedCache`, `BinaryBuffer.cpp`, `WorldLoaderHplMap.cpp`, `MeshLoaderCollada.cpp`, `World.cpp` | Hazırlanmış harita, model ve yol ağı dosyaları oyunun klasörü yerine `~/.cache/hpl2` altına yazılıyor. |
| 2026-12-30 | `HPL2/core/sources/engine/Engine.cpp` | Yapacak iş yokken döngü yerine 1 ms uyku; oyun mantığının süresi ayrı ölçülüyor. |
| 2026-12-30 | `HPL2/core/sources/scene/SubMeshEntity.cpp`, `include/scene/SkinningKernel.h`, `tests/SkinningKernelTest.cpp` | İskelete bağlı köşelerin hesabı ayrı dosyaya alındı ve vektör komutlarıyla yazıldı. |
| 2026-12-30 | `HPL2/core/sources/graphics/RenderList.cpp` | Kendi GPU'muzda katı nesneler duruma göre değil, önden arkaya sıralanıyor. |
| 2026-12-30 | `amnesia/src/launcher/glut.h` | Silindi. GLUT başlığının bildirimi dağıtıma izin veriyor ama değiştirmekten söz etmiyor. Yalnızca SDL1'li Windows başlatıcısı kullanıyordu. |
| 2026-12-29 | `HPL2/dependencies/OALWrapper/` | Handyman'in `PatchOALWrapper.cmake` betiği bu dosyaları derleme sırasında yamalıyor. Yamanmış hâli kaydedildi, böylece derleme repodaki dosyaları değiştirmiyor. |
