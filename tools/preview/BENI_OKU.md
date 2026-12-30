# PC önizleme paketi

Bu paket oyunu bilgisayarında bir pencerede açar. Görüntüyü ekran kartın değil,
KV260'a yazacağımız grafik işlemcisinin (GPU) **bit bit aynı sonucu veren
yazılım modeli** çizer. Bu yüzden yavaştır: saniyede birkaç kare normaldir.

Önce oyun dosyası olmadan dene; paketteki test sahneleri açılır:

```sh
./onizleme.sh --tour 20 --out deneme
# --tour 20    : oynamadan, her haritadan 20 kare göster ve kendiliğinden bit
# --out deneme : raporun yazılacağı klasör
```

Sonra kendi oyun kopyanla:

```sh
./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out rapor
# --game : oyun klasörünün yolu (içinde config/ ve maps/ olmalı)
# --tour 60 : dört haritanın her birinden 60 kare
# --out  : raporun yazılacağı klasör
```

`--tour` yazmazsan oyun normal menüsüyle açılır ve elle oynayabilirsin.

Görüntüye kare kare, acele etmeden bakmak için:

```sh
mkdir -p "$HOME/kareler"
KVGPU_DUMP="$HOME/kareler 10" ./onizleme.sh --game "$HOME/Amnesia The Dark Descent" --tour 60 --out rapor
# KVGPU_DUMP : her 10. kareyi bu klasöre resim (.ppm) olarak yazar, resim başına 3 MB
```

Bu resimlerde oyunun görüntüsü vardır, onları kimseye gönderme.

`rapor/` içinde `tur1.json`, `tur2.json` … (elle oynarsan `oyun.json`) oluşur.
JSON dosyalarında yalnızca sayılar vardır: çizim, üçgen, üst üste çizim
(overdraw) ve doku istatistikleri. Dosya adı ve görüntü yoktur. Motorun günlüğü
`rapor/gunluk/` altına ayrılır, çünkü onda harita ve dosya adları geçer.

Kayıtlı oyunlarına, ayarlarına ve oyun klasörüne dokunulmaz: paket kendi ayar
klasörünü ve hazırladığı ara dosyaları `rapor/home` altında tutar.
