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
| `rtl/`, `tb/`, `spec/`, `model/`, `libkvgpu/`, `vivado/`, `tools/`, `docs/` | SEÇİLMEDİ | Public yapmadan önce repo sahibi seçecek. `engine/` içinden kod kopyalanmaz. |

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

Lisansı netleşmeyen bir parça çıkarsa bu tabloya `BELİRSİZ` diye yazılır ve kullanılmadan önce seçenek önerilir.
