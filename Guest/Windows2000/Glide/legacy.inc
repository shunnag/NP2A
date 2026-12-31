/* Fixed-vertex Glide 2.x entry points shared by GLIDE and GLIDE2X.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_GLIDE21
// Win32 Glide 2.x displays the optional swap-time logo only when
// a plug-in supplies the pixels. There is no plug-in or public getter.
void WINAPI grGlideShamelessPlug(BOOL enable)
{
    (void)enable;
}
#endif

WORD WINAPI guEndianSwapBytes(WORD value)
{
    return (WORD)((value >> 8) | (value << 8));
}

DWORD WINAPI guEndianSwapWords(DWORD value)
{
    return (value >> 16) | (value << 16);
}

// The same triangle fan also covers polygons with constant gradients.
void WINAPI grDrawPlanarPolygon(int count, const int *indices, const Vertex2 *v)
{
    grDrawPolygon(count, indices, v);
}

void WINAPI grDrawPlanarPolygonVertexList(int count, const Vertex2 *v)
{
    grDrawPolygonVertexList(count, v);
}

// DELTA0 fixes only the RGB iterators. C0 and the alpha iterator
// remain independent. Vertices already in the batch own their RGB.
void WINAPI grConstantColorValue4(float a, float r, float green, float b)
{
    (void)a;
    g.state.delta_rgb = (g.state.delta_rgb & DELTA0) |
                        (component(r) << 16) | (component(green) << 8) | component(b);
}

// Short forms for the fixed-function combiners. On the last TMU the
// incoming signal is zero.
void WINAPI grTexCombineFunction(unsigned unit, unsigned function)
{
    static const BYTE modes[][2] = {
        {0,0}, {1,0}, {3,8}, {4,8}, {3,1}, {6,8},
        {7,12}, {7,4}, {7,13}, {7,5}, {0,0}
    };
    if (function >= sizeof modes / sizeof modes[0]) return;
    unsigned op = modes[function][0], factor = modes[function][1];
    grTexCombine(unit, op, factor, op, factor, function == 10, function == 10);
}

void WINAPI guTexCombineFunction(unsigned unit, unsigned function)
{
    grTexCombineFunction(unit, function);
}

void WINAPI guAlphaSource(unsigned source)
{
    switch (source) {
    case 0: grAlphaCombine(1, 0, 1, 2, FALSE); break; // constant
    case 1: grAlphaCombine(1, 0, 0, 2, FALSE); break; // iterated
    case 2: grAlphaCombine(3, 8, 1, 1, FALSE); break; // texture
    case 3: grAlphaCombine(3, 1, 0, 1, FALSE); break; // texture * iterated
    }
}

void WINAPI guColorCombineFunction(unsigned function)
{
    static const BYTE modes[][4] = {
        {0,0,1,2}, {1,0,1,2}, {1,0,0,2}, {1,0,0,2},
        {3,8,1,1}, {3,1,1,1}, {3,1,0,1}, {3,1,0,1},
        {5,1,0,1}, {3,3,1,1}, {4,3,0,1}, {4,8,0,1},
        {6,8,0,1}, {7,4,1,0}, {4,3,0,1}, {5,1,0,1}, {0,0,1,2}
    };
    if (function >= sizeof modes / sizeof modes[0]) return;
    g.state.delta_rgb &= 0xffffff;
    if (function == 3 || function == 7) g.state.delta_rgb |= DELTA0;
    const BYTE *args = modes[function];
    grColorCombine(args[0], args[1], args[2], args[3], function == 16);
}
