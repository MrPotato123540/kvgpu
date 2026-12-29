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
