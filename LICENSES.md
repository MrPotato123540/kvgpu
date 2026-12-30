# Lisanslar

| Yol | Lisans | Not |
|---|---|---|
| `engine/` | GPL-3.0-or-later | HPL2 Handyman kopyası, ayrıntısı `docs/UPSTREAM.md`. Bizim backend'imiz de bu lisansla. |
| `engine/HPL2/dependencies/OALWrapper/` | zlib | Frictional Games. Metin klasörün `LICENSE` dosyasında. |
| `engine/HPL2/dependencies/OALWrapper/include/AL/` | LGPL-2.0-or-later | OpenAL Soft başlıkları. Kütüphaneye dinamik bağlanılıyor. |
| `engine/HPL2/dependencies/sources/binreloc/` | Kamu malı | Yazarı dosyanın başında lisansı serbest bırakıyor. |
| `engine/HPL2/core/*/impl/tinyXml/` | zlib | Bildirim dosyaların başında. |
| `engine/HPL2/core/sources/impl/script*.cpp` | zlib | AngelScript eklentileri. |
| `engine/HPL2/core/include/impl/VitaGxm{Bootstrap,Color,Textured}Shaders.h` | zlib | SDL'den alınmış Vita parçacıkları. Derlenmiyor. |
| `engine/HPL2/core/include/impl/VitaGxmMeshShaders.h` | MIT | RetroArch'tan. Derlenmiyor. |
| `engine/amnesia/src/android/`, `engine/amnesia/src/game/platform/vita/` | Kendi bildirim dosyalarında | Yalnızca bildirim metinleri ve kaynak. Derlenmiyor. |
| `kernel/` | GPL-2.0-only | GPL-3.0 koddan kopyalanmaz. `kvgpu_drm.h` kullanıcı programlarının da okuduğu arayüz olduğu için Linux'un `Linux-syscall-note` istisnasını taşır, böylece GPL-3.0'lı motor onu kullanabilir. |
| `scenes/` | CC0-1.0 | Kodla üretilen kendi içeriğimiz. |
| `yocto/` | SEÇİLMEDİ | Tarifler. `rtl/` ile birlikte seçilecek. |
| `rtl/`, `tb/`, `spec/`, `model/`, `libkvgpu/`, `vivado/`, `tools/`, `docs/`, `reports/`, `.github/`, `.githooks/` ve kökteki dosyalar | SEÇİLMEDİ | Repo sahibi henüz seçmedi. Lisans seçilene kadar bu dosyaları okuyabilirsin, ama kopyalama, değiştirme ve dağıtma izni verilmiş değil. `engine/` içinden kod kopyalanmaz, `tools/check_copying.py` bunu CI'da denetler. `libkvgpu/` ve `model/` GPL-3.0'lı motora bağlandığı için seçilecek lisans GPL-3.0 ile uyumlu olmalı (örneğin MIT, Apache-2.0 veya GPL-3.0-or-later). |

## Derlemede kullanılan, repoda durmayan parçalar

| Parça | Lisans | Nasıl kullanılıyor |
|---|---|---|
| Newton Dynamics 2.31 | zlib | Sabit commit'ten indirilip statik bağlanıyor. |
| AngelScript 2.35.1 | zlib | Sabit commit'ten indirilip statik bağlanıyor. |
| SDL2, zlib | zlib | Dinamik. |
| libogg, libvorbis, libtheora | BSD-3-Clause | Dinamik. |
| DevIL, OpenAL Soft | LGPL-2.1 ve LGPL-2.0 | Dinamik, yani kullanıcı kendi derlediği sürümle değiştirebilir. |
| Shaderc, glslang, SPIRV-Tools | Apache-2.0 ve BSD | Yalnızca masaüstü Vulkan yolunda. |
| Verilator, Yosys, sv2v | LGPL-3.0 veya Artistic-2.0, ISC, BSD-3-Clause | Yalnızca geliştirme aracı. |

## Hazır paketler

`tools/package.sh` ile yapılan paketlerde motorla birlikte yukarıdaki dinamik kütüphaneler ve onların Ubuntu ya da Debian'dan gelen bağımlılıkları da var. Paketin `licenses/` klasörü her kütüphanenin adını ve lisans metnini taşır. Bir paketi başkasına veren kişi, GPL-3.0 gereği o sürümün kaynağını da vermelidir; paketteki `BUILD` dosyası commit numarasını yazar.

## Denetim (F10.1)

| Denetim | Sonuç (ölçüm, 30 Aralık 2026) |
|---|---|
| `engine/` içinde GPL bildirimi taşımayan dosyalar | Gruplanıp yukarıdaki tabloya yazıldı |
| `tools/check_copying.py`: `rtl/ model/ libkvgpu/ kernel/ tb/ spec/` ile `engine/` arasında 24 eşit sözcüklük parça | 122 dosya 1842 dosyayla karşılaştırıldı, ortak parça yok |
| Işık ve sis denklemleri | Elle karşılaştırıldı. Shader mesafe ve sis eğrisini formülle hesaplıyor, bizimki `docs/SPEC.md` içindeki tablo okumayı yapıyor. Satır satır çeviri değil |
| `tools/check_assets.py --all`: bütün dalların geçmişi | 2582 dosya. Tek ret, bekçinin çalıştığını gösteren `test-guard-must-fail` dalındaki 1 satırlık sahte `docs/fake.dds`. Oyun içeriği değil, 52 baytlık bir metin |

Lisansı netleşmeyen bir parça çıkarsa bu tabloya `BELİRSİZ` diye yazılır ve kullanılmadan önce seçenek önerilir.
