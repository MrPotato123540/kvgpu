# Kararlar

Görev belgesiyle kod çeliştiğinde ya da belge bir şeyi açık bıraktığında verilen kararlar. En yenisi üstte.

## 2026-12-29

- **Repo adı `kvgpu`.** Belge ad vermiyor. Bölüm 8 proje adında oyunun markasını istemediği için bu ad seçildi, sahibi isterse değiştirir.
- **`dependencies.zip` repoya alınmadı.** Belge Handyman'in tamamını aktarmayı söylüyor, ama zip'in içinde Autodesk FBX SDK var. Bölüm 8 yalnızca açık lisanslı parçalara izin veriyor. Kalan liste `docs/UPSTREAM.md` içinde.
- **ARM64 kütüphaneleri ayrı bir sysroot'ta.** Sysroot, hedef kartın `/usr/include` ve `/usr/lib` klasörlerinin geliştirme makinesindeki kopyasıdır. Handyman iki mimari için iki ayrı imaj kullanıyor. Biz aynı imajda ikisini de derliyoruz, çünkü Debian'da bazı geliştirme paketlerinin amd64 ve arm64 sürümleri yan yana kurulamıyor.
