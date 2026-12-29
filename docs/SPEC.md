# kvgpu belirtimi

Donanımın (`rtl/`) ve bire bir modelin (`model/kvmodel.cpp`) uyması gereken tanım budur. Yazmaç, paket ve durum kelimelerinin listesi [REGISTERS.md](REGISTERS.md) içindedir ve `spec/kvgpu.yaml` dosyasından üretilir. Bu belge o alanların ne yaptığını ve sonucun her bitinin nasıl hesaplandığını söyler.

Bağlayıcı olan sonuç bitleridir. Donanım işlemleri başka sırayla ya da koşut yapabilir, yeter ki belleğe yazılan sonuç aynı olsun.

## 1. Gösterim

| Yazılış | Anlamı |
|---|---|
| `u4.12` | İşaretsiz sabit noktalı sayı (fixed-point): 4 tam, 12 kesir biti. Saklanan tam sayı `n` ise değer `n / 2^12`. |
| `s1.16` | İşaretli (iki tümleyen), işaret dışında 1 tam, 16 kesir biti, toplam 18 bit. |
| `f32` | Bölüm 3'teki kayan noktalı sayı (floating point). |
| `a >> n` | Aşağı yuvarlayan sağa kaydırma: `floor(a / 2^n)`, negatif sayıda da. `n` negatifse sola kaydırma. |
| `sınırla(x, a, b)` | `min(max(x, a), b)` |
| `[a, b)` | `a` dahil, `b` hariç aralık |

Belirtilmeyen her ara sonuç tam tutulur, yani taşmaz ve yuvarlanmaz.

## 2. Bellek, komutlar ve hatalar

**Adresler.** GPU 40 bit fiziksel adres kullanır. Durum kelimelerindeki adresler 64 baytın katıdır ve 64'e bölünmüş yazılır. Bayt sırası küçük sonludur (little-endian).

**Komut halkası (ring buffer).** `RING_BASE` adresinde `RING_SIZE` tane 32 bit kelime durur, boy 2'nin kuvvetidir. İşlemci paketleri yazar, sonra `RING_TAIL` yazmacını son paketin arkasına götürür. GPU `RING_HEAD` ile `RING_TAIL` eşit olana kadar paket çalıştırır. Bir paket halkanın sonunda ikiye bölünebilir. `CTRL.ENABLE` sıfırken yeni paket başlamaz.

**Sıra.** Paketlerin sonucu, her paket öncekinin bitmesini beklemiş gibidir. `FENCE` paketi önceki bütün yazmalar bellekte görünür olduktan sonra `FENCE` yazmacını değiştirir.

**Çağrı.** `CALL`, bellekteki bir paket listesini çalıştırır. Liste içinden yeniden `CALL` yapılamaz. Aynı arayüz listesini ekranın her karosu için yeniden oynatmak bununla yapılır.

**Hatalar.** İlk hata `ERROR_CODE` ve `ERROR_INFO` yazmaçlarına yazılır, `STATUS.ERROR` ve `IRQ_STATUS.ERROR` bir olur. GPU o paketi bırakır, sonraki paketleri çalıştırmaz ve `CTRL.RESET` yazılana kadar öyle bekler. Bellek veri yolu bu durumda da kilitlenmez: başlamış aktarımlar tamamlanır. Hata çıkan paketin o ana kadar karo belleğine yazdıkları belirsizdir. Denetimler:

| Kod | Ne zaman |
|---|---|
| `OPCODE` | Tanımsız işlem kodu, liste içinde `CALL` |
| `PACKET` | Paket kendi listesinin sonunu aşıyor, `SET` veya `LUT` sıfır kelimelik ya da aralık dışında, `DRAW` sayısı 3'ün katı değil |
| `STATE` | Karo eni 8..640 arasında 8'in katı, boyu 4..360 arasında 4'ün katı, sol kenarı 8'in katı değil; `VERTEX_COUNT` 1..65536 dışında; `CULL` = 3, `BLEND` > 5, `MIX` > 4; açık bir dokunun düzey sayısı 12'den büyük ya da en uzun kenarı `LEVELS` kez yarılanınca sıfır oluyor |
| `INDEX` | İndeks `VERTEX_COUNT` değerinden küçük değil |
| `BUS` | Bellek hata yanıtı verdi. `ERROR_INFO` hatalı adresin yakınını gösterir (aynı birimin son isteği, 64 baytlık birimlerle) |
| `TIMEOUT` | Bir paket `TIMEOUT` saatten uzun sürdü |

**Karo (tile).** Çizim çip içindeki en çok 640×360 piksellik renk ve derinlik belleğine yapılır. `TILE_POS` karonun ekrandaki yerini verir. Köşe konumları, `SCISSOR` ve dither (bölüm 8.2) ekran konumuyla çalışır, bu yüzden aynı liste farklı karolarda oynatılınca karo sınırında tek piksel bile değişmez.

`LOAD` ve `STORE` karoyu bellekten okur ve yazar. Karonun `(x, y)` pikseli (karoya göre) şuradadır:

- Blok düzeni: `taban + floor(y / 4) · satır + floor(x / 4) · 64 + (y mod 4) · 16 + (x mod 4) · 4`. Bu, RGBA8 doku düzeninin aynısıdır, çizilen sahne doğrudan doku olarak okunur.
- `LINEAR`: `taban + y · satır + 4 · x`. Ekrana verilen görüntü için.

Renk pikseli bellekte R, G, B, A baytlarıdır. `SWAP_RB` bir ise B, G, R, A olur. Derinlik 32 bitlik kelimenin alt 24 bitidir, yazarken üst bitler sıfırdır, okurken atılır. `CLEAR` yalnızca scissor ile karonun kesişimini doldurur.

## 3. Kayan noktalı sayılar

Köşe işlemleri `f32` ile yapılır. Biçim IEEE-754 tek duyarlıktır, kurallar daha dardır:

- Toplama ve çarpma en yakına, eşitlikte çifte yuvarlar (round to nearest even).
- Üssü 0 olan her sayı `+0` okunur, sonucu bu kadar küçük olan işlem `+0` verir (denormal yok). `−0` üretilmez.
- Üssü 255 olan sayı aynı işaretli en büyük sonlu sayı (`0x7F7FFFFF`) okunur. Taşan sonuç da o olur. Sonsuz ve NaN yoktur.
- `a − b = a + (−b)`. `dot4(a, b) = ((a0·b0) + (a1·b1)) + ((a2·b2) + (a3·b3))`, her işlem ayrı yuvarlanır.
- Tam sayıdan `f32`'ye çevirme sıfıra doğru yuvarlar.
- `sabit(a, f, n)`: `floor(a · 2^f + 1/2)`, `n` bitlik işaretli sayıya sınırlanır.

**Ters alma.** `x`, `[2^24, 2^25)` içinde bir tam sayı, yani 1 ile 2 arasında 24 kesir bitli bir sayı olsun. `i = floor(x / 2^14) − 1024` ve `T(i) = floor((2^29 + d) / (2d))`, `d = 2049 + 2i`:

```
e = floor((2^41 − x·T(i)) / 2^14)
ters(x) = T(i)·2^8 + floor(T(i)·e / 2^19)        yaklaşık 2^49 / x
```

Bağıl hata 2^−21,5'ten küçüktür (ölçüm, 20 milyon rastgele sayı). `rcp(a)`: anlamlı kısım (gizli bir dahil 24 bit) `m` için `y = ters(2m)`; `y = 2^25` ise sonuç tam olarak 2'nin kuvvetidir, değilse yeni anlamlı kısım `floor(y / 2)` olur, üs buna göre ayarlanır. `rcp(0)` en büyük sayıdır.

**Ters karekök.** `x`, `[2^16, 2^18)` içinde, yani 1 ile 4 arasında 16 kesir bitli olsun. 513 noktalı tablo: `p(j) = 256 + j` (`j < 256`), değilse `2j`; `Y(j) = floor((floor(√floor(2^44 / p(j))) + 1) / 2)`.

```
x < 2^17:  j = floor(x / 2^8) mod 256,        k = x mod 256
x ≥ 2^17:  j = 256 + floor(x / 2^9) mod 256,  k = floor(x / 2) mod 256
terskök(x) = Y(j) − floor((Y(j) − Y(j+1))·k / 2^8)      yaklaşık 2^25 / √x
```

Bağıl hata 2^−15'ten küçüktür (ölçüm). `rsqrt(a)`: `a = m·2^e` için `e` çiftse 17 kesir bitine kadar kesilmiş `m`, tekse onun iki katı tabloya girer; üs `−floor(e/2)` olur, 17 bitlik sonuç `f32` anlamlı kısmının üstüne yerleşir. `rsqrt(0) = 0`.

## 4. Köşeler

Köşe 72 bayttır: `position` f32×4 (0), `normal` f32×3 (16), `color` f32×4 (28), `texcoord` f32×3 (44), `tangent` f32×4 (56, okunmaz). İndeksler 16 bittir, her üç indeks bir üçgendir.

Her köşe için, `t = (texcoord, 1)`:

| Sonuç | Hesap |
|---|---|
| Kırpma uzayı konumu `(x, y, z, w)` | `MATRIX_CLIP` satırları · `position` |
| `u, v` | `MATRIX_UV` satırları · `t` |
| `q = (qx, qy, qz)` | `MATRIX_LIGHT` satırları · `position`; `SKY` kipinde satırlar · `t` |
| `n` | `m = MATRIX_NORMAL` · `(normal, 0)`; `n = m · rsqrt(dot4(m, m))` |
| `r, g, b, a` | `color` |
| `sis` | `FOG_ROW` · `position` |

`q`, ışığın merkezinden yüzeye giden vektörün ışık yarıçapına bölünmüş hâlidir. Işığa uzaklık bu uzayda 1 olunca ışık biter. Böylece fragman aşamasında ne yarıçap ne de kamera konumu gerekir.

**Kırpma.** Üç köşesi de aynı düzlemin dışında olan üçgen atılır (`x < −w`, `x > w` ve aynısı `y`, `z` için). Kalan üçgen sırayla altı düzlemle kırpılır (Sutherland–Hodgman). Uzaklıklar: `w + z`, `w − z`, `2w + x`, `2w − x`, `2w + y`, `2w − y`. Uzaklığı negatif olmayan köşe içeridedir. Son dördü ekranın iki katı genişliğinde koruma bandıdır (guard band), bu bandın içinde kalan taşmayı scissor halleder.

İçerideki `I` ve dışarıdaki `O` köşesi arasındaki yeni köşe `t = dI · rcp(dI − dO)` ile `I + t·(O − I)` olur, her bileşen için ayrı. Komşu üçgenlerde aynı sonuç çıksın diye hesap hep içeriden dışarıya yapılır. Çokgen, ilk köşesi çevresinde yelpaze biçiminde üçgenlere bölünür.

**Ekran konumu.** `VIEWPORT = (sx, ox, sy, oy)`, `iw = |rcp(w)|`:

```
X = sabit(ox + sx·(x·iw), 8, 20)      1/256 piksel
Y = sabit(oy + sy·(y·iw), 8, 20)      y aşağı doğru
Z = (z·iw)/2 + 1/2                    f32
```

## 5. Üçgen kurulumu ve kapsama

`alan = (X1 − X0)(Y2 − Y0) − (X2 − X0)(Y1 − Y0)`, tam sayı. Pozitif alan ekranda saat yönüdür. `alan = 0` ise ya da `CULL` o yönü atıyorsa üçgen çizilmez. Alan negatifse 1 ve 2 numaralı köşeler yer değiştirir.

`i` köşesinin karşısındaki kenar `j = i+1`'den `k = i+2`'ye gider (mod 3). Merkezi `(px + 1/2, py + 1/2)` olan piksel için:

```
E_i = (X_k − X_j)·(256·py + 128 − Y_j) − (Y_k − Y_j)·(256·px + 128 − X_j)
```

Piksel, üç `E_i` de pozitifse üçgenin içindedir. `E_i = 0` ise yalnızca kenar sol (`Y_k < Y_j`) ya da üst (`Y_k = Y_j`, `X_k > X_j`) kenarsa içeridedir (top-left kuralı). Bu tam sayı hesabı sayesinde ortak kenarda ne boş ne çift piksel kalır.

Çizilen pikseller karonun ve scissor'ın içinde kalanlardır.

## 6. Ara değerleme

**Derinlik.** `A = rcp(alan) · 2^8`, `dz1 = Z1 − Z0`, `dz2 = Z2 − Z0`, `f32` ile:

```
zx = (dz1·(Y2−Y0) − dz2·(Y1−Y0))·A
zy = (dz2·(X1−X0) − dz1·(X2−X0))·A
z0 = (Z0 + (zx/2^8)·(128 − X0)) + (zy/2^8)·(128 − Y0)
OFFSET açıksa: z0 = z0 + (OFFSET_UNITS + OFFSET_SLOPE·max(|zx|, |zy|))
D(px, py) = sabit(z0, 40, 56) + px·sabit(zx, 40, 56) + py·sabit(zy, 40, 56)     mod 2^56, işaretli
derinlik = sınırla(floor(D / 2^16), 0, 2^24 − 1)
```

`px, py` ekran konumudur. Köşe farkları tam sayıdan `f32`'ye çevrilir. Aynı üç köşeyle çizilen iki üçgen aynı derinliği verir, `EQUAL` karşılaştırması bu yüzden güvenlidir.

**Perspektif.** `U`, üç `iw`'nin en büyük üssü olsun. `W_i`, `iw_i`'nin 24 bitlik anlamlı kısmının `U − üs(iw_i)` kadar sağa kaydırılmışıdır.

```
N1 = E_1·W_1,   N2 = E_2·W_2,   S = E_0·W_0 + N1 + N2
```

Bunlar piksel boyunca doğrusaldır, donanım çarpma yapmadan toplayarak ilerler. `S`'nin en üst biti 24. bite gelecek biçimde üçü birden kaydırılır (`S', N1', N2'`; `S = 0` ise `S' = 2^24`):

```
b1 = min(floor(N1'·ters(S') / 2^25), 2^24)       u0.24
b2 = min(floor(N2'·ters(S') / 2^25), 2^24)
c1 = floor((b1 + 64) / 2^7),  c2 = floor((b2 + 64) / 2^7)      u0.17
```

**Öznitelikler.** Her öznitelik için `d1 = a1 − a0`, `d2 = a2 − a0` (`f32`). `e`, `a0`, `d1`, `d2`'nin en büyük üssüdür (2'nin kuvveti olarak). Üç sayının anlamlı kısmı `e`'ye göre sağa kaydırılıp işaretli `m0, m1, m2` tam sayıları olur, birim `2^(e−23)`. `n`'nin üç bileşeni tek `e` paylaşır, `SKY` kipinde `q` da öyle.

```
u, v, q:            V = m0 + floor((b1·m1 + b2·m2) / 2^24)
n, renk, sis:       V = m0 + floor((c1·m1 + c2·m2) / 2^17)
sabit değer(f) = V >> (23 − f − e)
```

## 7. Dokular

**Düzen.** Doku 4×4 texel bloklarının satırlarıdır. Blok boyu RGBA8'de 64, BC1'de 8, BC2 ve BC3'te 16 bayttır. `l` düzeyinin boyu `max(1, W >> l)` ve `max(1, H >> l)`, satırdaki blok sayısı `ceil(en / 4)` olur. Düzey `taban + 64·(LEVEL[l] + yüz·FACE)` adresinde başlar.

**Mip düzeyi (mip level).** Düzey, komşu piksellere bakmadan üçgenin eğimlerinden hesaplanır. Bütün eğimler piksel başına, `u` doku 0'ın eniyle, `v` boyuyla çarpılmış (texel) birimdedir. `G_i = ∂E_i/∂x · iw_i` olmak üzere:

```
∂(u/w)/∂x = G_1·du1 + G_2·du2,       ∂(1/w)/∂x = (G_1 + G_2) + G_0
ux = (∂(u/w)/∂x − (u − u0)·∂(1/w)/∂x) / S
ρ² = max(ux² + vx², uy² + vy²)
düzey = floor(log2(ρ) + LOD_BIAS + 1/2),  sınırla(0, LEVELS)
```

Düzey en yakın tam sayıya yuvarlandığı için bu yolda 12 bitlik anlamlı kısım yeter. İşlemler bölüm 10'daki "küçük sayılar" kuralıyla yapılır. İki doku da doku 0'a göre hesaplanan `ρ`'yu kullanır, boy farkını sürücü `LOD_BIAS`'a yazar. Küp dokuda düzey 0'dır.

**Adresleme.** `u`, 24 kesir bitine getirilir. Yineleme (repeat) kipinde tam kısım atılır, kenara tutma (clamp) kipinde `[0, 2^24]` aralığına sınırlanır. Düzeyin eni `n` ise:

```
p = floor(u·n / 2^16)                                 texel, 8 kesir biti
nearest:   i0 = i1 = min(floor(p / 256), n − 1),  ağırlık = 0
bilinear:  i0 = floor((p − 128) / 256),  i1 = i0 + 1,  ağırlık = (p − 128) mod 256
```

Yinelemede `−1` yerine `n − 1`, `n` yerine `0` geçer. Kenara tutmada ikisi de `[0, n − 1]`'e sınırlanır.

**Küp.** Yön vektörü `d = floor(V / 2^8)`. En büyük mutlak bileşen yüzü seçer, eşitlikte x, sonra y önceliklidir. Yüz sırası ve eksenler OpenGL ile aynıdır: +x (−z, −y), −x (z, −y), +y (x, z), −y (x, −z), +z (x, −y), −z (−x, −y). `m` büyük bileşen, `c` yüz ekseni, `(k, r)` bölüm 8.1'deki ters kökün `m²` için sonucu ise koordinat `2^23 + floor(((c·2^16) >> (k + 8))·r / 2^10)`, `[0, 2^24]`'e sınırlanır. Bu, 1/2 + c/(2m) değeridir.

**Blok çözme.** 5 ve 6 bitlik renkler üst bitleri alta kopyalanarak 8 bite çıkar. Ara renkler:

- BC1'de `c0 > c1` ise, BC2 ve BC3'te her zaman: `floor((2a + b + 1) / 3)` ve `floor((a + 2b + 1) / 3)`.
- BC1'de `c0 ≤ c1` ise: `floor((a + b + 1) / 2)`, dördüncü renk siyah ve saydam.
- BC2 saydamlığı 4 bit, 17 ile çarpılır.
- BC3 saydamlığı: `a0 > a1` ise `floor(((7−k)·a0 + k·a1 + 3) / 7)`, `k = 1..6`; değilse `floor(((5−k)·a0 + k·a1 + 2) / 5)`, `k = 1..4`, sonra 0 ve 255.

**Süzme.** Ağırlıklar `wu`, `wv`, 0..255:

```
s = (t00·(256−wu) + t10·wu)·(256−wv) + (t01·(256−wu) + t11·wu)·wv
c = floor((s + 128) / 256),   sonuç = floor((257·c + 2048) / 4096)       u1.12, 255 → 4096
```

## 8. Fragman denklemleri

`t0`, `t1` doku sonuçlarıdır, kapalı doku 1 (4096) okunur. Renkler `u4.12`, ara çarpımlar `floor((a·b + 2048) / 4096)` ile yuvarlanır (aşağıda `a ⊗ b`).

**Tablo okuma.** Tablo girdisi `(değer u0.16, fark s0.15)`. 16 bitlik koordinat `x` için `T(x) = değer[x / 256] + floor(fark[x / 256] · (x mod 256) / 256)`. Işık sönümü, sis eğrisi ve gamma bu tablolardan gelir, donanımda formülleri yoktur.

### 8.1 Işık

`q`: `s1.16`'ya sınırlanmış sabit değer(16). `n = floor(V / 2^8)`. `D = q·q`, `R = floor(D / 2^16)`. `R ≥ 65536` ise ışık 0'dır.

`terskök` için `v = x·2^(2k+16)`: `top`, `v`'nin en üst bitinin yeri ise `k = floor(top / 2) − 8`, `r = terskök(v >> 2k)`. `D` için `(k_d, r_d)`, `n·n` için `(k_n, r_n)`.

```
F = −(n·q),  F ≤ 0 ise ışık 0
cosθ = min( floor( floor( floor( (F >> (k_d + k_n − 8))·r_d / 2^17 )·r_n / 2^17 ) / 2^8 ), 65536)
sönüm = RADIAL(R)
SPOT açıksa:
  açı = floor( ((−q·SPOT_AXIS) >> (k_d + 8))·r_d / 2^17 )
  h = min( floor((açı − SPOT_COS)·SPOT_SCALE / 2^10), 65536),  h ≤ 0 ise ışık 0
  sönüm = floor(sönüm·SPOT(65536 − h) / 2^16)
L = floor(cosθ·sönüm / 2^16)                    u1.16
```

### 8.2 Atılan pikseller

Sırayla: derinlik testi, `DITHER`, `KILL_TEX0` (`t0.a < 2048`), `KILL_TEX1` (`t1.a < 2048`), `KILL_ALPHA` (renk çarpımından sonra `a < 41`).

`KILL` bitlerinden biri açıkken derinlik testinin sonucu renk hesabından sonra uygulanır, çünkü atılan bir piksel derinliği değiştirmemelidir. Çıkan görüntü aynıdır. Farkı yalnızca görünmeyen pikselin dokusunun da okunması ve `PERF_SHADED` ile `PERF_TEXELS` sayaçlarına girmesidir.

Dither, ekran konumundan sabit bir desen üretir: `(12664746·px + 9560334·py + 11112540) mod 2^24 > COVERAGE` ise piksel atılır. Katsayılar 0,754877666 ve 0,569840296'nın 2^24 katıdır.

### 8.3 Kipler

`f`: çarpan. `VERTEX_COLOR` açıksa köşe renginin `[0, 32767]`'ye sınırlanmış sabit değer(12)'si, kapalıysa `COLOR`. `c = min(t0 ⊗ f, 32767)`.
`s`: `FOG` açıksa `FOG(sınırla(sabit değer(16), 0, 65535))`, değilse 0.
`γ(x)`: `x`'i 4096'ya sınırlar. `GAMMA` açıksa `floor((GAMMA(16·min(x, 4095)) + 8) / 16)` olur.

**LIT**, her renk kanalı için:

```
gelen = min(AMBIENT + floor(LIGHT·L / 2^16), 65535)
v = min(c ⊗ gelen, 65535)
EMISSION açıksa v = min(v + t1 ⊗ EMISSION, 65535)
v = v + floor(((FOG_COLOR − v)·s + 32768) / 2^16)
sonuç = γ(v),  saydamlık = c.a
```

**BLEND**, `o = floor((min(OPACITY, 4096)·(65536 − s) + 32768) / 2^16)`:

| `MIX` | Renk | Saydamlık |
|---|---|---|
| `SCALE` | `γ(c) ⊗ o` | `c.a` |
| `TO_ONE` | `γ(c) ⊗ o + (4096 − o)` | `c.a` |
| `TO_HALF` | `γ(c) ⊗ o + floor((4096 − o) / 2)` | `c.a` |
| `ALPHA_ONLY` | `γ(c)` | `c.a ⊗ o` |
| `SCALE_ALL` | `γ(c) ⊗ o` | `c.a ⊗ o` |

**SKY** ve **COPY**: `γ(c)`, `c.a`. SKY dokuyu küp yönüyle okur.

`OPAQUE` açıksa saydamlık 4096 olur. Dört kanal 8 bite `floor((min(x, 4096)·255 + 2048) / 4096)` ile iner.

Motorun beş saydam malzeme formülü bu tabloya bire bir oturur: Add → `SCALE`, Mul → `TO_ONE`, MulX2 → `TO_HALF`, Alpha → `ALPHA_ONLY`, PremulAlpha → `SCALE_ALL`. Yalnızca ışıma çizen ek geçiş, ortam ışığı ve sis rengi 0 olan LIT'tir. Büyütme (SceneComposite) ve arayüz COPY'dir.

## 9. Derinlik testi ve karıştırma

`COMPARE`'in üç biti sırayla "yeni < eski", "eşit", "yeni > eski" durumlarını geçirir. `DEPTH_TEST` kapalıysa piksel geçer ve derinlik yazılmaz. Derinlik yalnızca piksel sonunda çizilirse yazılır. Piksel atabilen seçenek (dither dışında) yoksa test doku okunmadan yapılabilir, sonuç değişmez.

8 bitlik kaynak `k` ve hedef `h` için `r(x) = floor((y + floor(y / 256)) / 256)`, `y = min(x, 65025) + 128`. Bu, `x / 255`'in en yakın tam sayısıdır.

| `BLEND` | Sonuç, dört kanalda |
|---|---|
| `NONE` | `r(255·k)` |
| `ADD` | `r(255·(k + h))` |
| `MUL` | `r(k·h)` |
| `MULX2` | `r(2·k·h)` |
| `ALPHA` | `r(k·k.a + h·(255 − k.a))` |
| `PREMUL` | `r(255·k + h·(255 − k.a))` |

`COLOR_MASK` bitlerinden sıfır olan kanal değişmez.

## 10. Küçük sayılar

Mip yolunda sayı `m·2^e`'dir, `m` 12 bittir ve en üst biti birdir ya da sayı sıfırdır. Her işlemin sonucu 12 bite kesilir (sıfıra doğru). Toplama ve çıkarmada küçük sayı, iki koruma bitiyle birlikte büyüğün üssüne kaydırılırken kesilir, üs farkı 13'ten büyükse atılır. Eğimler `f32` sonuçlarının üst 12 bitidir.

`log2(m·2^e) = 64·(e + 11) + L[floor(m / 32) mod 64]`, birim 1/64. `L[i]`, `64·log2(1 + (2i + 1)/128)`'in en yakın tam sayısıdır. `ρ² = 0` ise düzey 0'dır. Sıra: `lod = floor(log2(ρ²·S²) / 2) − log2(S)`, düzey `floor((lod + 8·LOD_BIAS + 32) / 64)`.

`S`'nin gerçek değeri `S·2^(U − 23)`, üst 12 biti kullanılır.

## 11. Sayı biçimleri neden böyle

`model/tests/precision_study.cpp` her ara değerin alt bitlerini sırayla keser ve altı test sahnesini `refgpu` (double) ile karşılaştırır. Tablo PSNR'dır (dB): iki görüntü arasındaki ortalama farkın logaritmik ölçüsü, büyük olması iyidir, 40 dB üstünde fark gözle zor seçilir. Hepsi ölçüm. Kalın satır seçilen biçimdir.

| Ara değer | Bit | triangles | textures | room | blending | sky | interface | en düşük |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1/w ağırlıkları | 12 | 61.5 | 37.5 | 57.4 | 56.9 | 57.3 | 56.1 | 37.5 |
| 1/w ağırlıkları | 16 | 61.5 | 47.4 | 57.5 | 56.9 | 58.0 | 56.1 | 47.4 |
| 1/w ağırlıkları | 18 | 61.5 | 47.3 | 57.5 | 56.9 | 57.9 | 56.1 | 47.3 |
| 1/w ağırlıkları | **24** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Konum ve doku ara değer katsayısı | 16 | 59.9 | 45.4 | 57.1 | 54.1 | 56.6 | 56.1 | 45.4 |
| Konum ve doku ara değer katsayısı | 18 | 61.5 | 47.7 | 57.5 | 56.5 | 57.9 | 56.1 | 47.7 |
| Konum ve doku ara değer katsayısı | 20 | 61.5 | 48.0 | 57.5 | 56.8 | 57.9 | 56.1 | 48.0 |
| Konum ve doku ara değer katsayısı | **24** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Renk, normal, sis ara değer katsayısı | 10 | 59.1 | 48.1 | 57.5 | 56.9 | 57.7 | 56.1 | 48.1 |
| Renk, normal, sis ara değer katsayısı | 12 | 61.1 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Renk, normal, sis ara değer katsayısı | 14 | 61.4 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Renk, normal, sis ara değer katsayısı | **17** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Işık vektörü ve normal bileşeni | 12 | 61.5 | 48.1 | 56.6 | 56.9 | 57.9 | 56.1 | 48.1 |
| Işık vektörü ve normal bileşeni | 14 | 61.5 | 48.1 | 57.4 | 56.9 | 57.9 | 56.1 | 48.1 |
| Işık vektörü ve normal bileşeni | 16 | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Işık vektörü ve normal bileşeni | **18** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Renk, noktadan sonraki bit | 8 | 40.1 | 45.2 | 45.6 | 48.0 | 47.8 | 51.3 | 40.1 |
| Renk, noktadan sonraki bit | 9 | 40.7 | 47.0 | 48.0 | 52.5 | 51.1 | 53.9 | 40.7 |
| Renk, noktadan sonraki bit | 10 | 44.5 | 47.7 | 52.5 | 55.1 | 53.9 | 55.1 | 44.5 |
| Renk, noktadan sonraki bit | **12** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |

Seçimlerin gerekçesi:

- **1/w ağırlıkları 24 bit.** 16 bit bu sahnelerde yeterli görünüyor, 12 bit yetmiyor. Oyunda yakın ve uzak ucu arasında 1/w'si bin kat değişen zeminler olabileceği için `f32`'nin bütün anlamlı kısmı tutuldu.
- **Konum ve doku katsayısı 24 bit.** 18 bit bu sahnelerde 0,4 dB kaybettiriyor. Kayıp, bir üçgende dokunun kaç kez yinelendiğiyle büyüyor: 50 yinelemeli 1024 texel'lik zeminde 18 bit 0,2 texel, 24 bit 0,003 texel hata demek (hesap).
- **Diğer katsayılar 17 bit, ışık vektörleri 18 bit.** Daha azı da yeterdi. DSP48E2 çarpıcısının girişleri 27 ve 18 bit olduğu için bu genişlikler ek kaynak istemiyor.
- **Renkte 12 kesir bit.** 10 bitte en düşük değer 44,5 dB'ye iniyor. Hata, toplayarak karıştırma aynı pikselde üst üste bindikçe birikiyor, bu yüzden en çok "triangles" sahnesinde görünüyor.
- **Derinlik 24 bit.** K4 kararı: 60 URAM'e sığıyor.

En düşük değerler "textures" sahnesinden geliyor. Oradaki farkın kaynağı hassasiyet değil, tek pikselde komşu texel'in ya da mip düzeyinin seçilmesi: en yakın texel süzmesi ve alfa testi keskin sınırlar üretiyor.
