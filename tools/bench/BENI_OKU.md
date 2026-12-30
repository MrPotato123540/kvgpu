# KV260 CPU ölçüm paketi

Bu paket motoru **grafik çizmeden** çalıştırır ve bir karenin işlemcide ne
kadar sürdüğünü ölçer. Ekran, klavye ve internet gerekmez.

Önce oyun dosyası olmadan dene; paketteki test sahneleri kullanılır:

```sh
./run_bench.sh --out deneme
# --out : sonuçların yazılacağı klasör
```

Sonra kendi oyun kopyanla ölç:

```sh
./run_bench.sh --game "/home/petalinux/Amnesia The Dark Descent" --out rapor
# --game : oyun klasörünün karttaki yolu (içinde config/ ve maps/ olmalı)
# --out  : sonuçların yazılacağı klasör
```

İsteğe bağlı: `--frames 900` harita başına ölçülen kare sayısı,
`--maps "maps/main/ch01/a.map maps/main/ch02/b.map"` ölçülecek haritalar.

`rapor/` içinde her harita için bir CSV (kare başına bir satır, süreler
mikrosaniye), bir özet (`summary.txt`), kart bilgisi (`system.txt`) ve motorun
günlüğü (`.log`) oluşur. Kayıtlı oyunlarına, ayarlarına ve
oyun klasörüne dokunulmaz: motorun hazırladığı ara dosyalar `rapor/home`
altında durur ve ölçüm bitince silinir.

Raporda harita ve kaynak dosyalarının adları geçer, oyunun içeriği geçmez.
