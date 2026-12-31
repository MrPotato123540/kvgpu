// SPDX-License-Identifier: Apache-2.0
// Records passed between the stages of the GPU.
package kv_types_pkg;
  localparam int FB_LAT = 5;      // tile memory: clocks from read address to data
  localparam int SLOT_LOG2 = 4;   // triangles between setup and tile memory
  localparam int ATTRIBUTES = 13;
  // Vertices between transform and setup: 32 of the vertex cache, then 16 that
  // the clipper made.
  typedef logic [5:0] vertex_t;
  // Attribute numbers.
  localparam int AT_U = 0, AT_V = 1, AT_QX = 2, AT_NX = 5, AT_R = 8, AT_FOG = 12;

  // Fixed latency pipelines: clocks from input to output.
  localparam int INTERP_LAT = 48;
  localparam int CUBE_LAT = 16;
  localparam int BCDEC_LAT = 5;
  localparam int TEXFILTER_LAT = 6;
  localparam int FRAG_LAT = 69;

  typedef logic [SLOT_LOG2-1:0] slot_t;
  typedef logic [17:0] place_t;  // pixel in the tile memory, y * 640 + x

  // m * 2^e with m = 2048..4095, or 0. docs/SPEC.md, section 10.
  typedef struct packed {
    logic neg;
    logic signed [11:0] e;
    logic [11:0] m;
  } mini_t;

  // (m0 + b1 m1 + b2 m2) * 2^(e - 23)
  typedef struct packed {
    logic signed [24:0] m0;
    logic signed [24:0] m1;
    logic signed [24:0] m2;
    logic signed [8:0] e;
  } attribute_t;

  // What the rasteriser needs of a triangle. Positions are inside the tile,
  // e and z belong to pixel (x0 & ~7, y0).
  typedef struct packed {
    logic [9:0] x0;
    logic [9:0] x1;  // not included
    logic [8:0] y0;
    logic [8:0] y1;
    logic [2:0] open;  // pixels exactly on this edge are outside
    logic [2:0][43:0] e;
    logic [2:0][20:0] dx;
    logic [2:0][20:0] dy;
    logic [55:0] z;
    logic [55:0] zx;
    logic [55:0] zy;
  } edges_t;

  typedef struct packed {
    logic [2:0][23:0] q;  // 1/w of the corners, common scale 2^s_exp
    logic signed [8:0] s_exp;
  } weights_t;

  // Values of a triangle on their way into the slot memories, one of each
  // kind per clock. Slopes: 0 d(u/w)/dx, 1 d(u/w)/dy, 2 d(v/w)/dx,
  // 3 d(v/w)/dy, 4 d(1/w)/dx, 5 d(1/w)/dy.
  typedef struct packed {
    logic a_we;
    slot_t a_slot;
    logic [3:0] a_index;
    attribute_t a;
    logic q_we;
    slot_t q_slot;
    weights_t q;
    logic m_we;
    slot_t m_slot;
    logic [2:0] m_index;
    mini_t m;
  } values_bus_t;

  // A triangle with its corners in the order of a positive area.
  typedef struct packed {
    logic keep;               // otherwise only the corners are given back
    logic borrowed;           // the clipper gives the corners back
    vertex_t [2:0] corner;
    logic [2:0][19:0] x;
    logic [2:0][19:0] y;
    logic [41:0] area;
    logic [9:0] x0;           // box inside the tile
    logic [9:0] x1;
    logic [8:0] y0;
    logic [8:0] y1;
  } screen_triangle_t;

  // Up to eight covered pixels side by side: the edge functions without their
  // low 8 bits and the depth belong to the first one.
  typedef struct packed {
    logic last;
    slot_t slot;
    logic [6:0] sx;
    logic [8:0] y;
    logic [7:0] mask;
    logic [2:0][35:0] e;
    logic [55:0] z;
  } span_t;

  // A covered pixel, or with `last` the mark behind a triangle's pixels.
  typedef struct packed {
    logic last;
    slot_t slot;
    logic [9:0] x;
    logic [8:0] y;
    logic [23:0] z;
  } pixel_t;

  typedef logic [ATTRIBUTES-1:0][26:0] values_t;

  // A shaded pixel on its way to the tile memory.
  typedef struct packed {
    pixel_t p;
    logic drop;
    logic [31:0] rgba;
  } shaded_t;

  function automatic place_t place(logic [9:0] x, logic [8:0] y);
    return place_t'({y, 9'b0}) + place_t'({y, 7'b0}) + place_t'(x);
  endfunction
endpackage
