# Shader ölçümü

Bu tabloyu `tools/shaders/count_ops.py --write docs/shader_olcum.md` üretir, elle değiştirilmez.

Handyman'in varsayılan ayarda kullandığı 7 sahne programının bir pikselde yaptığı iş. Shader metni GLSL'e çevrilir, SPIR-V'ye (ekran kartı sürücülerinin ara dili) derlenir ve o durumda sabit olan ayarlar metne gömülüp sadeleştirilir. Üç bileşenli bir çarpma 3 sayılır. Hepsi ölçüm.

| Program | Durum | doku | çarpma | toplama | bölme | kök | üs | sin | karşılaştırma |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Solid | ışıksız, sisli | 1 | 11 | 7 | 1 | 0 | 0 | 0 | 6 |
| Solid | 1 nokta ışık, sisli | 1 | 45 | 27 | 5 | 2 | 0 | 0 | 16 |
| Solid | 1 spot ışık, sisli | 1 | 60 | 39 | 7 | 3 | 0 | 0 | 27 |
| Solid | 1 spot ışık, sis, ışıma dokusu, dither | 2 | 65 | 43 | 7 | 3 | 0 | 0 | 29 |
| LitDecal | 1 spot ışık, sisli | 1 | 60 | 39 | 7 | 3 | 0 | 0 | 28 |
| Translucent | Add, sisli | 1 | 9 | 2 | 1 | 0 | 0 | 0 | 6 |
| Translucent | Alpha, sisli | 1 | 7 | 2 | 1 | 0 | 0 | 0 | 6 |
| SkyBox | gamma yok | 1 | 10 | 2 | 0 | 1 | 0 | 0 | 3 |
| SceneComposite | gamma 1,2 | 1 | 6 | 6 | 0 | 0 | 0 | 0 | 5 |
| SceneEffectsComposite | bütün efektler açık | 9 | 57 | 34 | 8 | 1 | 0 | 2 | 38 |
| ImageTrailAccum | bozulma açık | 4 | 27 | 14 | 2 | 0 | 0 | 2 | 9 |

`kök` karekök ve ters karekök, `üs` üs alma ve 2 tabanında logaritma, `karşılaştırma` seçme, alt ve üst sınır işlemleridir. Sis eğrisi, ışık sönümü ve gamma donanımda tablodan okunacağı için oradaki işlem sayısı bu tablodan azdır.
