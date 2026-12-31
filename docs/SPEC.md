# kvgpu specification

This is what the hardware (`rtl/`) and the bit-exact model (`model/kvmodel.cpp`) must do. The registers, packets and state words are listed in [REGISTERS.md](REGISTERS.md), generated from `spec/kvgpu.yaml`. This document says what the fields do and how every bit of the result is computed.

Only the resulting bits count. The hardware may work in another order or in parallel as long as memory ends up the same.

## 1. Notation

| Written | Meaning |
|---|---|
| `u4.12` | Unsigned fixed-point number with 4 integer and 12 fraction bits. A stored integer `n` means `n / 2^12`. |
| `s1.16` | Signed (two's complement) with 1 integer and 16 fraction bits besides the sign, 18 bits in total. |
| `f32` | Floating point number as in section 3. |
| `a >> n` | Shift right, rounding down: `floor(a / 2^n)`, also for negative numbers. A negative `n` shifts left. |
| `clamp(x, a, b)` | `min(max(x, a), b)` |
| `[a, b)` | Range with `a` but without `b` |

Intermediate results are exact unless stated otherwise: they neither overflow nor round.

## 2. Memory, commands and errors

**Addresses.** The GPU uses 40-bit physical addresses. Addresses in state words are multiples of 64 bytes and are stored divided by 64. Byte order is little-endian.

**Command ring.** `RING_SIZE` 32-bit words at `RING_BASE`; the size is a power of 2. The CPU writes packets and then moves `RING_TAIL` behind the last one. The GPU runs packets until `RING_HEAD` equals `RING_TAIL`. A packet may wrap around the end of the ring. No new packet starts while `CTRL.ENABLE` is 0.

**Order.** The result is as if each packet waited for the one before it. `FENCE` changes the `FENCE` register only after all earlier writes are visible in memory.

**Calls.** `CALL` runs a list of packets in memory. A list cannot contain another `CALL`. This allows one list to be replayed for every tile of the screen.

**Errors.** The first error goes to `ERROR_CODE` and `ERROR_INFO`, and sets `STATUS.ERROR` and `IRQ_STATUS.ERROR`. The GPU drops that packet, runs no more packets and waits for `CTRL.RESET`. The memory bus does not hang: transfers that have started are completed. What the failed packet wrote to the tile memory is undefined. The checks:

| Code | When |
|---|---|
| `OPCODE` | Unknown opcode, or `CALL` inside a list |
| `PACKET` | The packet runs past the end of its list, `SET` or `LUT` has no words or is out of range, or the `DRAW` count is not a multiple of 3 |
| `STATE` | Tile width is not a multiple of 8 in 8..640, tile height is not a multiple of 4 in 4..360, or its left edge is not a multiple of 8; `VERTEX_COUNT` is outside 1..65536; `CULL` = 3, `BLEND` > 5, `MIX` > 4; an enabled texture has more than 12 levels, or its longer side becomes zero when halved `LEVELS` times |
| `INDEX` | An index is not below `VERTEX_COUNT` |
| `BUS` | Memory answered with an error. `ERROR_INFO` shows an address near it (the last request of that unit, in units of 64 bytes) |
| `TIMEOUT` | A packet took longer than `TIMEOUT` clocks |

**Tile.** Drawing goes to a color and depth memory of up to 640×360 pixels inside the chip. `TILE_POS` is the place of the tile on the screen. Vertex positions, `SCISSOR` and dither (section 8.2) use screen positions, so replaying a list on another tile does not change a single pixel at the border.

`LOAD` and `STORE` read the tile from memory and write it there. Pixel `(x, y)`, relative to the tile, is at:

- Block layout: `base + floor(y / 4) · stride + floor(x / 4) · 64 + (y mod 4) · 16 + (x mod 4) · 4`. This is the layout of an RGBA8 texture, so a rendered scene can be read as a texture.
- `LINEAR`: `base + y · stride + 4 · x`, for pictures that go to the display.

A color pixel is the bytes R, G, B, A in memory, or B, G, R, A with `SWAP_RB`. Depth is the lower 24 bits of a 32-bit word. The upper bits are written as zero and ignored when read. `CLEAR` only fills the part of the tile inside the scissor.

## 3. Floating point numbers

Vertex math uses `f32`. The format is IEEE-754 single precision with simpler rules:

- Addition and multiplication round to nearest, ties to even.
- A number with exponent 0 reads as `+0`, and a result that small becomes `+0` (no denormals). `−0` is never produced.
- A number with exponent 255 reads as the largest finite number with the same sign (`0x7F7FFFFF`), and so does an overflow. There is no infinity or NaN.
- `a − b = a + (−b)`. `dot4(a, b) = ((a0·b0) + (a1·b1)) + ((a2·b2) + (a3·b3))`, rounding after every operation.
- Conversion from integer to `f32` rounds towards zero.
- `fix(a, f, n)`: `floor(a · 2^f + 1/2)`, limited to a signed number of `n` bits.

**Reciprocal.** Let `x` be an integer in `[2^24, 2^25)`, that is a number between 1 and 2 with 24 fraction bits. With `i = floor(x / 2^14) − 1024` and `T(i) = floor((2^29 + d) / (2d))`, `d = 2049 + 2i`:

```
e = floor((2^41 − x·T(i)) / 2^14)
recip(x) = T(i)·2^8 + floor(T(i)·e / 2^19)        about 2^49 / x
```

The relative error is below 2^−21.5 (measured with 20 million random numbers). `rcp(a)`: for the significand `m` (24 bits with the hidden one), `y = recip(2m)`. If `y = 2^25`, the result is exactly a power of 2; otherwise the new significand is `floor(y / 2)`, and the exponent follows. `rcp(0)` is the largest number.

**Inverse square root.** Let `x` be in `[2^16, 2^18)`, that is between 1 and 4 with 16 fraction bits. The table has 513 points: `p(j) = 256 + j` for `j < 256`, otherwise `2j`; `Y(j) = floor((floor(√floor(2^44 / p(j))) + 1) / 2)`.

```
x < 2^17:  j = floor(x / 2^8) mod 256,        k = x mod 256
x ≥ 2^17:  j = 256 + floor(x / 2^9) mod 256,  k = floor(x / 2) mod 256
invroot(x) = Y(j) − floor((Y(j) − Y(j+1))·k / 2^8)      about 2^25 / √x
```

The relative error is below 2^−15 (measured). `rsqrt(a)`: for `a = m·2^e`, the table gets `m`, cut to 17 fraction bits, if `e` is even and twice that if it is odd. The exponent becomes `−floor(e/2)`, and the 17-bit result fills the top of the `f32` significand. `rsqrt(0) = 0`.

## 4. Vertices

A vertex has 72 bytes: `position` f32×4 (at 0), `normal` f32×3 (16), `color` f32×4 (28), `texcoord` f32×3 (44), `tangent` f32×4 (56, not read). Indices have 16 bits, and every three make a triangle.

For each vertex, with `t = (texcoord, 1)`:

| Result | Computation |
|---|---|
| Clip space position `(x, y, z, w)` | rows of `MATRIX_CLIP` · `position` |
| `u, v` | rows of `MATRIX_UV` · `t` |
| `q = (qx, qy, qz)` | rows of `MATRIX_LIGHT` · `position`; in `SKY` mode rows · `t` |
| `n` | `m = MATRIX_NORMAL` · `(normal, 0)`; `n = m · rsqrt(dot4(m, m))` |
| `r, g, b, a` | `color` |
| `fog` | `FOG_ROW` · `position` |

`q` is the vector from the center of the light to the surface, divided by the light's radius. The light ends at distance 1 in this space, so the pixel stage needs neither the radius nor the camera position.

**Clipping.** A triangle is dropped if all three vertices are outside the same plane (`x < −w`, `x > w`, and the same for `y` and `z`). The others are clipped against six planes in this order (Sutherland–Hodgman), with the distances `w + z`, `w − z`, `2w + x`, `2w − x`, `2w + y`, `2w − y`. A vertex is inside if its distance is not negative. The last four planes form a guard band of twice the screen size; the scissor takes care of what lies inside it.

The new vertex between `I` (inside) and `O` (outside) is `I + t·(O − I)` with `t = dI · rcp(dI − dO)`, for each component. It is always computed from inside to outside, so neighbouring triangles get the same result. The polygon is split into a fan around its first vertex.

**Screen position.** With `VIEWPORT = (sx, ox, sy, oy)` and `iw = |rcp(w)|`:

```
X = fix(ox + sx·(x·iw), 8, 20)      1/256 pixel
Y = fix(oy + sy·(y·iw), 8, 20)      y points down
Z = (z·iw)/2 + 1/2                  f32
```

## 5. Triangle setup and coverage

`area = (X1 − X0)(Y2 − Y0) − (X2 − X0)(Y1 − Y0)`, an integer. A positive area is clockwise on the screen. The triangle is not drawn if `area = 0` or `CULL` drops its direction. If the area is negative, vertices 1 and 2 swap places.

The edge opposite vertex `i` goes from `j = i+1` to `k = i+2` (mod 3). For the pixel with center `(px + 1/2, py + 1/2)`:

```
E_i = (X_k − X_j)·(256·py + 128 − Y_j) − (Y_k − Y_j)·(256·px + 128 − X_j)
```

The pixel is inside if all three `E_i` are positive. With `E_i = 0` it is inside only on a left edge (`Y_k < Y_j`) or a top edge (`Y_k = Y_j`, `X_k > X_j`): the top-left rule. Because this is integer math, a shared edge has no gaps and no pixel is drawn twice.

Only pixels inside the tile and the scissor are drawn.

## 6. Interpolation

**Depth.** With `A = rcp(area) · 2^8`, `dz1 = Z1 − Z0`, `dz2 = Z2 − Z0`, in `f32`:

```
zx = (dz1·(Y2−Y0) − dz2·(Y1−Y0))·A
zy = (dz2·(X1−X0) − dz1·(X2−X0))·A
z0 = (Z0 + (zx/2^8)·(128 − X0)) + (zy/2^8)·(128 − Y0)
with OFFSET: z0 = z0 + (OFFSET_UNITS + OFFSET_SLOPE·max(|zx|, |zy|))
D(px, py) = fix(z0, 40, 56) + px·fix(zx, 40, 56) + py·fix(zy, 40, 56)     mod 2^56, signed
depth = clamp(floor(D / 2^16), 0, 2^24 − 1)
```

`px, py` is the screen position. Vertex differences are converted from integer to `f32`. Two triangles with the same three vertices get the same depth, so the `EQUAL` comparison is safe.

**Perspective.** Let `U` be the largest exponent of the three `iw`. `W_i` is the 24-bit significand of `iw_i`, shifted right by `U − exponent(iw_i)`.

```
N1 = E_1·W_1,   N2 = E_2·W_2,   S = E_0·W_0 + N1 + N2
```

These are linear across pixels, so the hardware steps them with additions only. All three are shifted together until the top bit of `S` is bit 24 (`S', N1', N2'`; if `S = 0` then `S' = 2^24`):

```
b1 = min(floor(N1'·recip(S') / 2^25), 2^24)       u0.24
b2 = min(floor(N2'·recip(S') / 2^25), 2^24)
c1 = floor((b1 + 64) / 2^7),  c2 = floor((b2 + 64) / 2^7)      u0.17
```

**Attributes.** For each attribute, `d1 = a1 − a0` and `d2 = a2 − a0` (`f32`). `e` is the largest exponent of `a0`, `d1`, `d2` (as a power of 2). Their significands are shifted right to match `e` and become the signed integers `m0, m1, m2` in units of `2^(e−23)`. The three components of `n` share one `e`; so do those of `q` in `SKY` mode.

```
u, v, q:            V = m0 + floor((b1·m1 + b2·m2) / 2^24)
n, color, fog:      V = m0 + floor((c1·m1 + c2·m2) / 2^17)
fixed(f) = V >> (23 − f − e)
```

## 7. Textures

**Layout.** A texture is rows of 4×4 texel blocks. A block has 64 bytes in RGBA8, 8 in BC1, and 16 in BC2 and BC3. Level `l` has the size `max(1, W >> l)` by `max(1, H >> l)`, with `ceil(width / 4)` blocks per row. It starts at `base + 64·(LEVEL[l] + face·FACE)`.

**Mip level.** The level comes from the slopes of the triangle, not from neighbouring pixels. All slopes are per pixel and in texels: `u` times the width of texture 0, `v` times its height. With `G_i = ∂E_i/∂x · iw_i`:

```
∂(u/w)/∂x = G_1·du1 + G_2·du2,       ∂(1/w)/∂x = (G_1 + G_2) + G_0
ux = (∂(u/w)/∂x − (u − u0)·∂(1/w)/∂x) / S
ρ² = max(ux² + vx², uy² + vy²)
level = floor(log2(ρ) + LOD_BIAS + 1/2),  clamp(0, LEVELS)
```

The level is rounded to an integer, so 12-bit significands are enough here. The operations follow the rules for small numbers in section 10. Both textures use the `ρ` of texture 0; the driver puts the size difference into `LOD_BIAS`. Cube textures use level 0.

**Addressing.** `u` gets 24 fraction bits. Repeat mode drops the integer part, clamp mode limits it to `[0, 2^24]`. For a level of width `n`:

```
p = floor(u·n / 2^16)                                 texel, 8 fraction bits
nearest:   i0 = i1 = min(floor(p / 256), n − 1),  weight = 0
bilinear:  i0 = floor((p − 128) / 256),  i1 = i0 + 1,  weight = (p − 128) mod 256
```

In repeat mode, `−1` becomes `n − 1` and `n` becomes `0`. In clamp mode, both are limited to `[0, n − 1]`.

**Cube.** The direction is `d = floor(V / 2^8)`. The component with the largest absolute value selects the face; on a tie x comes first, then y. Faces and axes are those of OpenGL: +x (−z, −y), −x (z, −y), +y (x, z), −y (x, −z), +z (x, −y), −z (−x, −y). With `m` the large component, `c` the face axis and `(k, r)` the inverse root of `m²` as in section 8.1, the coordinate is `2^23 + floor(((c·2^16) >> (k + 8))·r / 2^10)`, limited to `[0, 2^24]`. This is 1/2 + c/(2m).

**Block decoding.** 5 and 6 bit colors become 8 bits by repeating the upper bits below. Colors in between:

- BC1 with `c0 > c1`, and always in BC2 and BC3: `floor((2a + b + 1) / 3)` and `floor((a + 2b + 1) / 3)`.
- BC1 with `c0 ≤ c1`: `floor((a + b + 1) / 2)`; the fourth color is black and transparent.
- BC2 alpha has 4 bits, multiplied by 17.
- BC3 alpha: with `a0 > a1`, `floor(((7−k)·a0 + k·a1 + 3) / 7)` for `k = 1..6`; otherwise `floor(((5−k)·a0 + k·a1 + 2) / 5)` for `k = 1..4`, then 0 and 255.

**Filtering.** With the weights `wu`, `wv` in 0..255:

```
s = (t00·(256−wu) + t10·wu)·(256−wv) + (t01·(256−wu) + t11·wu)·wv
c = floor((s + 128) / 256),   result = floor((257·c + 2048) / 4096)       u1.12, 255 → 4096
```

## 8. Pixel equations

`t0` and `t1` are the texture results; a disabled texture reads as 1 (4096). Colors are `u4.12`, and products are rounded as `floor((a·b + 2048) / 4096)`, written `a ⊗ b` below.

**Tables.** An entry is `(value u0.16, step s0.15)`. For a 16-bit coordinate `x`, `T(x) = value[x / 256] + floor(step[x / 256] · (x mod 256) / 256)`. Light falloff, fog and gamma come from these tables; the hardware has no formulas for them.

### 8.1 Light

`q` is `fixed(16)`, limited to `s1.16`. `n = floor(V / 2^8)`. `D = q·q`, `R = floor(D / 2^16)`. If `R ≥ 65536` the light is 0.

For `invroot`, write `v = x·2^(2k+16)`: with `top` the position of the highest bit of `v`, `k = floor(top / 2) − 8` and `r = invroot(v >> 2k)`. This gives `(k_d, r_d)` for `D` and `(k_n, r_n)` for `n·n`.

```
F = −(n·q),  light is 0 if F ≤ 0
cosθ = min( floor( floor( floor( (F >> (k_d + k_n − 8))·r_d / 2^17 )·r_n / 2^17 ) / 2^8 ), 65536)
falloff = RADIAL(R)
with SPOT:
  angle = floor( ((−q·SPOT_AXIS) >> (k_d + 8))·r_d / 2^17 )
  h = min( floor((angle − SPOT_COS)·SPOT_SCALE / 2^10), 65536),  light is 0 if h ≤ 0
  falloff = floor(falloff·SPOT(65536 − h) / 2^16)
L = floor(cosθ·falloff / 2^16)                    u1.16
```

### 8.2 Discarded pixels

In this order: depth test, `DITHER`, `KILL_TEX0` (`t0.a < 2048`), `KILL_TEX1` (`t1.a < 2048`), `KILL_ALPHA` (`a < 41` after the color product).

If a `KILL` bit is set, the depth test takes effect after the color is known, because a discarded pixel must not change the depth. The picture is the same. The only difference is that the textures of hidden pixels are read too and count in `PERF_SHADED` and `PERF_TEXELS`.

Dither makes a fixed pattern from the screen position: the pixel is dropped if `(12664746·px + 9560334·py + 11112540) mod 2^24 > COVERAGE`. The factors are 2^24 times 0.754877666 and 0.569840296.

### 8.3 Modes

`f` is the factor: with `VERTEX_COLOR` the vertex color as `fixed(12)`, limited to `[0, 32767]`, otherwise `COLOR`. `c = min(t0 ⊗ f, 32767)`.
`s` is `FOG(clamp(fixed(16), 0, 65535))` with `FOG`, otherwise 0.
`γ(x)` limits `x` to 4096. With `GAMMA` it is `floor((GAMMA(16·min(x, 4095)) + 8) / 16)`.

**LIT**, for each color channel:

```
incoming = min(AMBIENT + floor(LIGHT·L / 2^16), 65535)
v = min(c ⊗ incoming, 65535)
with EMISSION: v = min(v + t1 ⊗ EMISSION, 65535)
v = v + floor(((FOG_COLOR − v)·s + 32768) / 2^16)
result = γ(v),  alpha = c.a
```

**BLEND**, with `o = floor((min(OPACITY, 4096)·(65536 − s) + 32768) / 2^16)`:

| `MIX` | Color | Alpha |
|---|---|---|
| `SCALE` | `γ(c) ⊗ o` | `c.a` |
| `TO_ONE` | `γ(c) ⊗ o + (4096 − o)` | `c.a` |
| `TO_HALF` | `γ(c) ⊗ o + floor((4096 − o) / 2)` | `c.a` |
| `ALPHA_ONLY` | `γ(c)` | `c.a ⊗ o` |
| `SCALE_ALL` | `γ(c) ⊗ o` | `c.a ⊗ o` |

**SKY** and **COPY**: `γ(c)`, `c.a`. SKY reads the texture with the cube direction.

With `OPAQUE`, alpha is 4096. The four channels become 8 bits with `floor((min(x, 4096)·255 + 2048) / 4096)`.

The engine's five translucent materials map to this table: Add → `SCALE`, Mul → `TO_ONE`, MulX2 → `TO_HALF`, Alpha → `ALPHA_ONLY`, PremulAlpha → `SCALE_ALL`. The extra pass that only draws emission is LIT with ambient light and fog color 0. Upscaling (SceneComposite) and the interface use COPY.

## 9. Depth test and blending

The three bits of `COMPARE` let a pixel pass when "new < old", "equal" and "new > old", in this order. With `DEPTH_TEST` off, the pixel passes and no depth is written. Depth is written only for a pixel that is drawn in the end. If no option that can drop the pixel is on (other than dither), the test may run before the texture is read; the result is the same.

For an 8-bit source `s` and destination `d`, `r(x) = floor((y + floor(y / 256)) / 256)` with `y = min(x, 65025) + 128`. This is `x / 255` rounded to the nearest integer.

| `BLEND` | Result in all four channels |
|---|---|
| `NONE` | `r(255·s)` |
| `ADD` | `r(255·(s + d))` |
| `MUL` | `r(s·d)` |
| `MULX2` | `r(2·s·d)` |
| `ALPHA` | `r(s·s.a + d·(255 − s.a))` |
| `PREMUL` | `r(255·s + d·(255 − s.a))` |

A channel whose `COLOR_MASK` bit is zero does not change.

## 10. Small numbers

On the mip level path a number is `m·2^e`, where `m` has 12 bits with the top bit set, or the number is zero. Every result is cut to 12 bits, towards zero. In additions and subtractions, the smaller number is shifted to the larger exponent with two guard bits and cut; it is dropped if the exponents differ by more than 13. Slopes are the upper 12 bits of the `f32` results.

`log2(m·2^e) = 64·(e + 11) + L[floor(m / 32) mod 64]` in units of 1/64. `L[i]` is `64·log2(1 + (2i + 1)/128)` rounded to the nearest integer. If `ρ² = 0` the level is 0. The order is `lod = floor(log2(ρ²·S²) / 2) − log2(S)`, then the level is `floor((lod + 8·LOD_BIAS + 32) / 64)`.

The real value of `S` is `S·2^(U − 23)`; its upper 12 bits are used.

## 11. Why these number formats

`model/tests/precision_study.cpp` cuts the low bits of one intermediate value at a time and compares six test scenes with `refgpu` (double precision). The table shows PSNR in dB, all measured. Higher is better, and above 40 dB a difference is hard to see. The chosen format is bold.

| Value | Bits | triangles | textures | room | blending | sky | interface | lowest |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1/w weights | 12 | 61.5 | 37.5 | 57.4 | 56.9 | 57.3 | 56.1 | 37.5 |
| 1/w weights | 16 | 61.5 | 47.4 | 57.5 | 56.9 | 58.0 | 56.1 | 47.4 |
| 1/w weights | 18 | 61.5 | 47.3 | 57.5 | 56.9 | 57.9 | 56.1 | 47.3 |
| 1/w weights | **24** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Position and texture weights | 16 | 59.9 | 45.4 | 57.1 | 54.1 | 56.6 | 56.1 | 45.4 |
| Position and texture weights | 18 | 61.5 | 47.7 | 57.5 | 56.5 | 57.9 | 56.1 | 47.7 |
| Position and texture weights | 20 | 61.5 | 48.0 | 57.5 | 56.8 | 57.9 | 56.1 | 48.0 |
| Position and texture weights | **24** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Color, normal and fog weights | 10 | 59.1 | 48.1 | 57.5 | 56.9 | 57.7 | 56.1 | 48.1 |
| Color, normal and fog weights | 12 | 61.1 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Color, normal and fog weights | 14 | 61.4 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Color, normal and fog weights | **17** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Light vector and normal | 12 | 61.5 | 48.1 | 56.6 | 56.9 | 57.9 | 56.1 | 48.1 |
| Light vector and normal | 14 | 61.5 | 48.1 | 57.4 | 56.9 | 57.9 | 56.1 | 48.1 |
| Light vector and normal | 16 | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Light vector and normal | **18** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |
| Color, fraction bits | 8 | 40.1 | 45.2 | 45.6 | 48.0 | 47.8 | 51.3 | 40.1 |
| Color, fraction bits | 9 | 40.7 | 47.0 | 48.0 | 52.5 | 51.1 | 53.9 | 40.7 |
| Color, fraction bits | 10 | 44.5 | 47.7 | 52.5 | 55.1 | 53.9 | 55.1 | 44.5 |
| Color, fraction bits | **12** | 61.5 | 48.1 | 57.5 | 56.9 | 57.9 | 56.1 | 48.1 |

Reasons:

- **24 bits for the 1/w weights.** 16 bits look sufficient in these scenes, 12 bits are not. Floors in the game may have a 1/w that changes a thousandfold from near to far, so the full `f32` significand is kept.
- **24 bits for position and texture weights.** 18 bits lose 0.4 dB in these scenes. The loss grows with the number of repeats across a triangle: on a floor with 50 repeats of 1024 texels, 18 bits are off by 0.2 texels and 24 bits by 0.003 (calculated).
- **17 bits for the other weights, 18 bits for light vectors.** Fewer would do, but the inputs of a DSP48E2 multiplier have 27 and 18 bits, so these widths cost nothing extra.
- **12 fraction bits for colors.** With 10 bits the lowest value drops to 44.5 dB. The error adds up with additive blending on the same pixel, which is why the "triangles" scene shows it most.
- **24 bits for depth.** They fit into the 60 URAMs.

The lowest values come from the "textures" scene. The cause there is not precision: single pixels select the neighbouring texel or mip level, because nearest filtering and alpha tests make hard edges.
