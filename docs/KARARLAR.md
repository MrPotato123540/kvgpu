# Kararlar

Görev belgesiyle kod çeliştiğinde ya da belge bir şeyi açık bıraktığında verilen kararlar. En yenisi üstte.

## 2026-12-29

- **F1.2–F1.8 tek PR'da.** Belge her görev için ayrı PR istiyor. Bu maddeler aynı dosyaları değiştiriyor ve ancak birlikte derlenip çalışıyor, bu yüzden ayrı commit'ler hâlinde tek PR'da toplandılar.
- **Sınıf adı `cRendererForward` değil, `cRendererVitaForward` kaldı.** Belge yeni ad kullanıyor. Ad değişikliği yüzlerce satırlık fark yaratır ve Handyman'den yeni sürüm almayı zorlaştırır, işlevi değiştirmez.
- **`--bench` harita dosyası ister, kamera yolu haritadan üretilir.** Kamera sırayla haritanın başlangıç noktalarını ve karakterlerin yürüdüğü yol düğümlerini gezer. Oyun haritalarında bizim koyduğumuz bir yol dosyası olmadığı için bu yol seçildi.
- **`LuxVitaInstallCompactorTest` Ubuntu 22.04'te değiştirilmemiş kodda da düşüyor** ("buffer overflow detected"). Ubuntu'nun derleyicisi bellek taşması denetimini (fortify) kendiliğinden açıyor. Yalnızca Vita kurulumunu sınayan bu teste dokunulmadı.
- **SDL'nin `evdev` sürücüsü 2.0.22'den itibaren var.** PetaLinux 2024.1'deki 2.24.2'de çalışır, Ubuntu 22.04'ün 2.0.20'sinde yoktur. Program pencere sistemi bulamazsa `evdev`'i, o da yoksa `dummy`'yi seçer.
- **Repo adı `kvgpu`.** Belge ad vermiyor. Bölüm 8 proje adında oyunun markasını istemediği için bu ad seçildi, sahibi isterse değiştirir.
- **`dependencies.zip` repoya alınmadı.** Belge Handyman'in tamamını aktarmayı söylüyor, ama zip'in içinde Autodesk FBX SDK var. Bölüm 8 yalnızca açık lisanslı parçalara izin veriyor. Kalan liste `docs/UPSTREAM.md` içinde.
- **ARM64 kütüphaneleri ayrı bir sysroot'ta.** Sysroot, hedef kartın `/usr/include` ve `/usr/lib` klasörlerinin geliştirme makinesindeki kopyasıdır. Handyman iki mimari için iki ayrı imaj kullanıyor. Biz aynı imajda ikisini de derliyoruz, çünkü Debian'da bazı geliştirme paketlerinin amd64 ve arm64 sürümleri yan yana kurulamıyor.
