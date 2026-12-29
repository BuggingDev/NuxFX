// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Draws what After Effects' panels need from Direct2D and reads the pixels back: layers, pill buttons, turned
// arcs and rounded rectangles in a group. Build and run with tests/run_d2d1_layers_test.sh.
// Exit codes: 0 pass, 1 a check failed, 2 no Direct3D device.
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <dwrite.h>

enum { SIDE = 128 };
static ID2D1Factory1 *factory;
static ID2D1DeviceContext *dc;
static ID2D1Bitmap1 *target, *readable;
static ID2D1SolidColorBrush *white, *red;
static unsigned int pixels[SIDE][SIDE];
static int failed;

static void check(int ok, const char *what)
{
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}
static D2D1_POINT_2F at(float x, float y) { D2D1_POINT_2F p = {x, y}; return p; }
static D2D1_RECT_F box(float l, float t, float r, float b) { D2D1_RECT_F q = {l, t, r, b}; return q; }
static void begin(void)
{
    D2D1_COLOR_F black = {0, 0, 0, 1};
    ID2D1DeviceContext_BeginDraw(dc);
    ID2D1DeviceContext_Clear(dc, &black);
}
static void end(const char *what)
{
    D2D1_MAPPED_RECT m;
    HRESULT hr = ID2D1DeviceContext_EndDraw(dc, NULL, NULL);
    if (SUCCEEDED(hr)) hr = ID2D1Bitmap1_CopyFromBitmap(readable, NULL, (ID2D1Bitmap *)target, NULL);
    if (SUCCEEDED(hr)) hr = ID2D1Bitmap1_Map(readable, D2D1_MAP_OPTIONS_READ, &m);
    if (FAILED(hr)) { printf("FAIL %s: 0x%08lx\n", what, (unsigned long)hr); failed++; memset(pixels, 0x55, sizeof(pixels)); return; }
    for (int y = 0; y < SIDE; y++) memcpy(pixels[y], m.bits + y * m.pitch, sizeof(pixels[y]));
    ID2D1Bitmap1_Unmap(readable);
}
static int green(int x, int y) { return pixels[y][x] >> 8 & 255; }
static int reds(int x, int y) { return pixels[y][x] >> 16 & 255; }
// No pixel brighter than a trace outside of the rectangle.
static int inside(int l, int t, int r, int b)
{
    for (int y = 0; y < SIDE; y++)
        for (int x = 0; x < SIDE; x++)
            if ((x < l || x >= r || y < t || y >= b) && (pixels[y][x] & 0xffffff)) return 0;
    return 1;
}
static void push(D2D1_RECT_F bounds, ID2D1Geometry *mask, float opacity)
{
    D2D1_LAYER_PARAMETERS p = {bounds, mask, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, {{{1, 0, 0, 1, 0, 0}}}, opacity, NULL, D2D1_LAYER_OPTIONS_NONE};
    ID2D1RenderTarget_PushLayer((ID2D1RenderTarget *)dc, &p, NULL);
}
static void fill(D2D1_RECT_F r, ID2D1SolidColorBrush *b) { ID2D1DeviceContext_FillRectangle(dc, &r, (ID2D1Brush *)b); }

static void layers(void)
{
    D2D1_RECT_F all = box(0, 0, SIDE, SIDE), part = box(32, 32, 64, 64);
    ID2D1RectangleGeometry *rectangle;
    ID2D1EllipseGeometry *circle;
    D2D1_ELLIPSE e = {{64, 64}, 32, 32};
    ID2D1Factory1_CreateRectangleGeometry(factory, &part, &rectangle);
    ID2D1Factory1_CreateEllipseGeometry(factory, &e, &circle);
    begin();
    fill(all, red);
    push(all, (ID2D1Geometry *)rectangle, 1);
    fill(all, white);
    ID2D1DeviceContext_PopLayer(dc);
    end("rectangle layer");
    check(green(48, 48) == 255 && green(20, 48) == 0 && reds(20, 48) == 255 && green(70, 70) == 0, "a layer with a rectangle keeps the rest of the panel");
    begin();
    push(all, (ID2D1Geometry *)circle, 1);
    fill(all, white);
    ID2D1DeviceContext_PopLayer(dc);
    end("circle layer");
    check(green(64, 64) == 255 && green(35, 35) == 0 && inside(31, 31, 97, 97), "a layer with a circle");
    begin();
    push(all, NULL, 0.5f);
    fill(part, white);
    ID2D1DeviceContext_PopLayer(dc);
    end("opacity layer");
    check(green(48, 48) > 120 && green(48, 48) < 136 && green(80, 80) == 0, "a layer with an opacity");
    begin();
    push(all, (ID2D1Geometry *)circle, 1);
    push(all, (ID2D1Geometry *)rectangle, 0.5f);
    fill(all, white);
    ID2D1DeviceContext_PopLayer(dc);
    ID2D1DeviceContext_PopLayer(dc);
    fill(box(100, 100, 110, 110), white);
    end("nested layers");
    check(green(60, 60) > 120 && green(60, 60) < 136 && green(33, 33) == 0 && green(80, 64) == 0 && green(105, 105) == 255, "layers in layers");
    ID2D1RectangleGeometry_Release(rectangle);
    ID2D1EllipseGeometry_Release(circle);
}

static ID2D1PathGeometry1 *outline(float l, float t, float r, float b, float radius, float error)
{
    ID2D1PathGeometry1 *path;
    ID2D1GeometrySink *s;
    D2D1_ARC_SEGMENT a = {{0, 0}, {radius, radius}, 90, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL};
    ID2D1Factory1_CreatePathGeometry(factory, &path);
    ID2D1PathGeometry1_Open(path, &s);
    ID2D1GeometrySink_BeginFigure(s, at(l + radius, t), D2D1_FIGURE_BEGIN_FILLED);
    ID2D1GeometrySink_AddLine(s, at(r - radius, t));
    a.point = at(r, t + radius); ID2D1GeometrySink_AddArc(s, &a);
    ID2D1GeometrySink_AddLine(s, at(r, b - radius - error));
    a.point = at(r - radius, b); ID2D1GeometrySink_AddArc(s, &a);
    ID2D1GeometrySink_AddLine(s, at(l + radius, b));
    a.point = at(l, b - radius); ID2D1GeometrySink_AddArc(s, &a);
    ID2D1GeometrySink_AddLine(s, at(l, t + radius + error));
    a.point = at(l + radius, t); ID2D1GeometrySink_AddArc(s, &a);
    ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_CLOSED);
    ID2D1GeometrySink_Close(s);
    ID2D1GeometrySink_Release(s);
    return path;
}
static void corners(void)
{
    ID2D1PathGeometry1 *p = outline(20, 30, 100, 90, 20, 0);
    begin();
    ID2D1DeviceContext_FillGeometry(dc, (ID2D1Geometry *)p, (ID2D1Brush *)white, NULL);
    end("round corners");
    check(green(60, 60) == 255 && green(28, 38) == 255 && green(91, 81) == 255 && green(22, 32) == 0 && green(98, 88) == 0 && inside(20, 30, 100, 90),
          "round corners of turned arcs");
    ID2D1PathGeometry1_Release(p);
    // The end of a pill: a line of rounding error between two arcs, in both directions.
    for (int i = -1; i <= 1; i++) {
        p = outline(20, 50, 100, 74, 12, (float)i * 8e-6f);
        begin();
        ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)p, (ID2D1Brush *)white, 2, NULL);
        end("pill");
        check(green(60, 50) > 0 && green(60, 62) == 0 && inside(18, 48, 102, 76), "the outline of a pill button stays at the button");
        ID2D1PathGeometry1_Release(p);
    }
}
static void group(void)
{
    D2D1_ROUNDED_RECT q = {{20, 30, 100, 90}, 20, 20};
    ID2D1RoundedRectangleGeometry *r;
    ID2D1GeometryGroup *g;
    ID2D1Factory1_CreateRoundedRectangleGeometry(factory, &q, &r);
    ID2D1Factory1_CreateGeometryGroup(factory, D2D1_FILL_MODE_WINDING, (ID2D1Geometry **)&r, 1, &g);
    begin();
    ID2D1DeviceContext_FillGeometry(dc, (ID2D1Geometry *)g, (ID2D1Brush *)white, NULL);
    end("group");
    check(green(60, 60) == 255 && green(28, 38) == 255 && green(22, 32) == 0 && inside(20, 30, 100, 90), "a rounded rectangle in a group");
    ID2D1GeometryGroup_Release(g);
    ID2D1RoundedRectangleGeometry_Release(r);
}

// A wave of many points as After Effects' motion paths: its inside is only worked out when something needs it.
static ID2D1PathGeometry1 *wave(int points, D2D1_FIGURE_END how)
{
    ID2D1PathGeometry1 *path;
    ID2D1GeometrySink *s;
    ID2D1Factory1_CreatePathGeometry(factory, &path);
    ID2D1PathGeometry1_Open(path, &s);
    ID2D1GeometrySink_BeginFigure(s, at(20, 100), D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 0; i <= points; i++) {
        float x = (float)i / (float)points;
        ID2D1GeometrySink_AddLine(s, at(20 + 80 * x, 40 + 40 * (2 * x - 1) * (2 * x - 1)));
    }
    ID2D1GeometrySink_AddLine(s, at(100, 100));
    ID2D1GeometrySink_EndFigure(s, how);
    if (ID2D1GeometrySink_Close(s) != S_OK) check(0, "Close");
    ID2D1GeometrySink_Release(s);
    return path;
}
static int filled(void) { return green(60, 70) == 255 && green(60, 98) == 255 && green(60, 34) == 0 && green(24, 50) == 0 && inside(19, 38, 101, 101); }
static void late(void)
{
    ID2D1PathGeometry1 *p = wave(200, D2D1_FIGURE_END_OPEN);
    ID2D1Geometry *g = (ID2D1Geometry *)p;
    ID2D1TransformedGeometry *moved;
    ID2D1GeometryGroup *group;
    ID2D1GeometrySink *s;
    D2D1_MATRIX_3X2_F same = {{{1, 0, 0, 1, 0, 0}}};
    D2D1_RECT_F all = box(0, 0, SIDE, SIDE), r;
    UINT32 n = 0;
    float area = 0;
    begin();
    ID2D1DeviceContext_DrawGeometry(dc, g, (ID2D1Brush *)white, 2, NULL);
    end("wave");
    check(green(60, 40) > 0 && green(60, 70) == 0 && green(20, 90) > 0 && green(100, 90) > 0, "the line of a long path");
    begin();
    ID2D1DeviceContext_FillGeometry(dc, g, (ID2D1Brush *)white, NULL);
    end("wave");
    check(filled(), "filled after its line");
    begin();
    ID2D1DeviceContext_DrawGeometry(dc, g, (ID2D1Brush *)white, 2, NULL);
    end("wave");
    check(green(60, 40) > 0 && green(60, 70) == 0, "its line after the filling");
    ID2D1PathGeometry1_Release(p);

    p = wave(200, D2D1_FIGURE_END_CLOSED); g = (ID2D1Geometry *)p;
    begin();
    push(all, g, 1);
    fill(all, white);
    ID2D1DeviceContext_PopLayer(dc);
    end("wave layer");
    check(filled(), "as the mask of a layer");
    ID2D1PathGeometry1_Release(p);

    p = wave(200, D2D1_FIGURE_END_CLOSED); g = (ID2D1Geometry *)p;
    ID2D1Factory1_CreateTransformedGeometry(factory, g, &same, &moved);
    begin();
    ID2D1DeviceContext_FillGeometry(dc, (ID2D1Geometry *)moved, (ID2D1Brush *)white, NULL);
    end("wave transformed");
    check(filled(), "as the source of a transformed geometry");
    ID2D1TransformedGeometry_Release(moved);
    ID2D1PathGeometry1_Release(p);

    p = wave(200, D2D1_FIGURE_END_CLOSED); g = (ID2D1Geometry *)p;
    ID2D1Factory1_CreateGeometryGroup(factory, D2D1_FILL_MODE_WINDING, &g, 1, &group);
    begin();
    ID2D1DeviceContext_FillGeometry(dc, (ID2D1Geometry *)group, (ID2D1Brush *)white, NULL);
    end("wave group");
    check(filled(), "in a group");
    begin();
    ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)group, (ID2D1Brush *)white, 2, NULL);
    end("wave group");
    check(green(60, 40) > 0 && green(60, 70) == 0 && green(20, 90) > 0, "the line of a group");
    ID2D1Factory1_CreateTransformedGeometry(factory, (ID2D1Geometry *)group, &same, &moved);
    ID2D1GeometryGroup_Release(group);
    begin();
    ID2D1DeviceContext_FillGeometry(dc, (ID2D1Geometry *)moved, (ID2D1Brush *)white, NULL);
    end("wave group");
    check(filled(), "a transformed group");
    ID2D1TransformedGeometry_Release(moved);
    ID2D1Factory1_CreateGeometryGroup(factory, D2D1_FILL_MODE_WINDING, &g, 1, &group);
    check(ID2D1GeometryGroup_GetBounds(group, NULL, &r) == S_OK && r.left == 20 && r.right == 100 && r.top == 40 && r.bottom == 100, "GetBounds of a group");
    begin();
    push(all, (ID2D1Geometry *)group, 1);
    fill(all, white);
    ID2D1DeviceContext_PopLayer(dc);
    end("wave group layer");
    check(filled(), "a group as the mask of a layer");
    ID2D1GeometryGroup_Release(group);
    ID2D1PathGeometry1_Release(p);

    p = wave(200, D2D1_FIGURE_END_CLOSED);
    check(ID2D1PathGeometry1_GetBounds(p, NULL, &r) == S_OK && r.left == 20 && r.right == 100 && r.top == 40 && r.bottom == 100, "GetBounds");
    ID2D1PathGeometry1_Release(p);
    p = wave(200, D2D1_FIGURE_END_CLOSED);
    check(ID2D1PathGeometry1_GetSegmentCount(p, &n) == S_OK && n > 8 && n <= 203, "GetSegmentCount");
    ID2D1PathGeometry1_Release(p);
    p = wave(200, D2D1_FIGURE_END_CLOSED);
    HRESULT hr = ID2D1PathGeometry1_ComputeArea(p, NULL, 0.25f, &area);
    check(hr == E_NOTIMPL || (hr == S_OK && area > 3700 && area < 3770), "ComputeArea");
    check(ID2D1PathGeometry1_Open(p, &s) == D2DERR_WRONG_STATE, "a finished path does not open again");
    ID2D1PathGeometry1_Release(p);

    ID2D1Factory1_CreatePathGeometry(factory, &p);
    ID2D1PathGeometry1_Open(p, &s);
    ID2D1GeometrySink_BeginFigure(s, at(0, 0), D2D1_FIGURE_BEGIN_FILLED);
    for (int i = 0; i < 100; i++) ID2D1GeometrySink_AddLine(s, at((float)i, (float)(i & 1)));
    check(ID2D1GeometrySink_Close(s) == D2DERR_WRONG_STATE, "Close inside of a figure fails");
    ID2D1GeometrySink_Release(s);
    ID2D1PathGeometry1_Release(p);
    // Memory of paths that are gone is used again for others.
    for (int i = 0; i < 2000; i++) {
        ID2D1PathGeometry1 *a = outline(20, 30, 100, 90, 20, 0);
        ID2D1Factory1_CreatePathGeometry(factory, &p);
        ID2D1PathGeometry1_Open(p, &s);
        ID2D1GeometrySink_BeginFigure(s, at(0, 0), D2D1_FIGURE_BEGIN_FILLED);
        for (int k = 0; k < 40; k++) ID2D1GeometrySink_AddLine(s, at((float)k, (float)(k & 1)));
        ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_OPEN);
        if (ID2D1GeometrySink_Close(s) != S_OK) failed++;
        ID2D1GeometrySink_Release(s);
        ID2D1PathGeometry1_Release(a);
        if (i % 3) ID2D1PathGeometry1_GetFigureCount(p, &n);
        ID2D1PathGeometry1_Release(p);
    }
    check(1, "many paths one after another");
}
// Outlines that go back on themselves: the ends of motion paths. Nothing may be drawn beyond the ends.
static void ends(void)
{
    static const struct { D2D1_POINT_2F p[4]; int count; D2D1_FIGURE_END end; const char *name; } all[] = {
        {{{40, 50}, {80, 70}, {40, 50}}, 3, D2D1_FIGURE_END_OPEN, "there and back, open"},
        {{{40, 50}, {80, 70}, {40, 50}}, 3, D2D1_FIGURE_END_CLOSED, "there and back to the start, closed"},
        {{{40, 50}, {80, 70}}, 2, D2D1_FIGURE_END_CLOSED, "one line, closed"},
        {{{40, 50}, {60, 60}, {80, 70}, {60, 60}}, 4, D2D1_FIGURE_END_CLOSED, "there and half the way back, closed"},
    };
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        ID2D1PathGeometry1 *p;
        ID2D1GeometrySink *s;
        ID2D1Factory1_CreatePathGeometry(factory, &p);
        ID2D1PathGeometry1_Open(p, &s);
        ID2D1GeometrySink_BeginFigure(s, all[i].p[0], D2D1_FIGURE_BEGIN_FILLED);
        ID2D1GeometrySink_AddLines(s, all[i].p + 1, (UINT32)all[i].count - 1);
        ID2D1GeometrySink_EndFigure(s, all[i].end);
        ID2D1GeometrySink_Close(s);
        ID2D1GeometrySink_Release(s);
        begin();
        ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)p, (ID2D1Brush *)white, 2, NULL);
        end(all[i].name);
        check(green(60, 60) > 200 && green(44, 52) > 100 && green(76, 68) > 100 && inside(36, 46, 84, 74), all[i].name);
        ID2D1PathGeometry1_Release(p);
    }
}
// Points that go straight on, and curves that leave a line in its direction. The box is that of the shape.
static void smooth(void)
{
    static const char *const names[] = {
        "a line of many points", "a line of many points across", "a rectangle that starts inside of an edge, closed by itself",
        "a rectangle that starts inside of an edge, closed by a line", "round corners of curves", "round corners of arcs",
        "round corners of quadratic curves", "a line into an arc", "a line into a curve", "a curve into a line", "a curve into a curve",
    };
    for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
        ID2D1PathGeometry1 *p;
        ID2D1GeometrySink *s;
        D2D1_FIGURE_END how = D2D1_FIGURE_END_OPEN;
        const float k = 8.9543f;                                // 20 units less the handle of a quarter circle
        ID2D1Factory1_CreatePathGeometry(factory, &p);
        ID2D1PathGeometry1_Open(p, &s);
        ID2D1GeometrySink_BeginFigure(s, i == 1 ? at(40, 40) : i == 4 || i == 5 || i == 6 ? at(60, 40) : i > 8 ? at(40, 60) : at(40, 40 + 20 * (float)(i == 2 || i == 3)), D2D1_FIGURE_BEGIN_FILLED);
        D2D1_POINT_2F to[4] = {{80, 60}, {60, 80}, {40, 60}, {60, 40}};
        D2D1_POINT_2F corner[4] = {{80, 40}, {80, 80}, {40, 80}, {40, 40}}, edge[4] = {{60, 40}, {80, 60}, {60, 80}, {40, 60}};
        D2D1_ARC_SEGMENT a = {{80, 60}, {20, 20}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL};
        D2D1_BEZIER_SEGMENT b = {{80 - k, 40}, {80, 40 + k}, {80, 60}};
        switch (i) {
        case 0: for (int x = 41; x <= 80; x++) ID2D1GeometrySink_AddLine(s, at((float)x, 40)); break;
        case 1: for (int x = 1; x <= 400; x++) ID2D1GeometrySink_AddLine(s, at(40 + (float)x / 10, 40 + (float)x / 18.4f)); break;
        case 2: case 3:
            ID2D1GeometrySink_AddLine(s, at(40, 40)); ID2D1GeometrySink_AddLine(s, at(80, 40)); ID2D1GeometrySink_AddLine(s, at(80, 80));
            ID2D1GeometrySink_AddLine(s, at(40, 80));
            if (i == 3) ID2D1GeometrySink_AddLine(s, at(40, 60));
            how = D2D1_FIGURE_END_CLOSED;
            break;
        case 4: case 5: case 6:
            for (int n = 0; n < 4; n++) {
                D2D1_POINT_2F from = edge[n], c = corner[n];
                D2D1_BEZIER_SEGMENT q = {{from.x + (c.x - from.x) * .5523f, from.y + (c.y - from.y) * .5523f}, {to[n].x + (c.x - to[n].x) * .5523f, to[n].y + (c.y - to[n].y) * .5523f}, to[n]};
                D2D1_QUADRATIC_BEZIER_SEGMENT two = {c, to[n]};
                a.point = to[n];
                if (i == 4) ID2D1GeometrySink_AddBezier(s, &q);
                else if (i == 5) ID2D1GeometrySink_AddArc(s, &a);
                else ID2D1GeometrySink_AddQuadraticBezier(s, &two);
            }
            how = D2D1_FIGURE_END_CLOSED;
            break;
        case 7: ID2D1GeometrySink_AddLine(s, at(60, 40)); ID2D1GeometrySink_AddArc(s, &a); break;
        case 8: ID2D1GeometrySink_AddLine(s, at(60, 40)); ID2D1GeometrySink_AddBezier(s, &b); break;
        case 9: case 10: {
            D2D1_BEZIER_SEGMENT up = {{40, 40 + k}, {40 + k, 40}, {60, 40}};
            ID2D1GeometrySink_AddBezier(s, &up);
            if (i == 9) ID2D1GeometrySink_AddLine(s, at(80, 40));
            else ID2D1GeometrySink_AddBezier(s, &b);
        }
        }
        ID2D1GeometrySink_EndFigure(s, how);
        ID2D1GeometrySink_Close(s);
        ID2D1GeometrySink_Release(s);
        begin();
        ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)p, (ID2D1Brush *)white, 2, NULL);
        end(names[i]);
        check((i == 1 ? green(60, 50) : green(60, 40)) > 100 && inside(38, 38, 82, 82), names[i]);
        ID2D1PathGeometry1_Release(p);
    }
}
// Corners of lines that nearly go back: they end after 10 times half of the width, here 20 pixels.
static void sharp(void)
{
    static const char *const names[3] = {"a sharp corner ends in time", "a sharp corner of a closed line ends in time", "a sharp corner at a curve ends in time"};
    for (int i = 0; i < 3; i++) {
        ID2D1PathGeometry *path;
        ID2D1GeometrySink *sink;
        D2D1_QUADRATIC_BEZIER_SEGMENT q = {at(40, 65.5f), at(10, 67)};
        ID2D1Factory1_CreatePathGeometry(factory, (ID2D1PathGeometry1 **)&path);
        ID2D1PathGeometry_Open(path, &sink);
        ID2D1GeometrySink_BeginFigure(sink, at(10, 64), D2D1_FIGURE_BEGIN_HOLLOW);
        ID2D1GeometrySink_AddLine(sink, at(70, 64));
        if (i == 2) ID2D1GeometrySink_AddQuadraticBezier(sink, &q);
        else ID2D1GeometrySink_AddLine(sink, at(10, 66));
        ID2D1GeometrySink_EndFigure(sink, i == 1 ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        ID2D1GeometrySink_Close(sink);
        ID2D1GeometrySink_Release(sink);
        begin();
        ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)path, (ID2D1Brush *)white, 4, NULL);
        end("sharp");
        ID2D1PathGeometry_Release(path);
        int beyond = 0, tip = 0;
        for (int y = 0; y < SIDE; y++) {
            for (int x = 94; x < SIDE; x++) beyond += green(x, y) > 0;
            tip += green(73, y) > 128;
        }
        check(!beyond && tip, names[i]);
    }
}
// The state of Direct3D is that of its user whenever the user looks, also between two drawings.
static void state(ID3D11Device *d3d)
{
    ID3D11DeviceContext *c;
    D3D11_VIEWPORT mine = {3, 5, 70, 80, 0, 1}, now;
    ID3D11RenderTargetView *view = NULL;
    ID3D11BlendState *blend, *other;
    D3D11_BLEND_DESC desc = {.RenderTarget[0] = {.RenderTargetWriteMask = 7}};
    FLOAT factor[4] = {.25f, .5f, .75f, 1}, factor_now[4];
    UINT mask, n;
    int right = 1;
    ID3D11Device_GetImmediateContext(d3d, &c);
    ID3D11Device_CreateBlendState(d3d, &desc, &blend);
    ID3D11DeviceContext_RSSetViewports(c, 1, &mine);
    ID3D11DeviceContext_OMSetBlendState(c, blend, factor, 0x1234);
    begin();
    for (int i = 0; i < 6; i++) {
        fill(box(10 + 10 * (float)i, 10, 15 + 10 * (float)i, 60), white);
        if (i == 2 || i == 5) {                         // after two and after three drawings in a row
            n = 1;
            memset(&now, 0, sizeof(now));
            ID3D11DeviceContext_RSGetViewports(c, &n, &now);
            ID3D11DeviceContext_OMGetBlendState(c, &other, factor_now, &mask);
            ID3D11DeviceContext_OMGetRenderTargets(c, 1, &view, NULL);
            right &= n == 1 && now.TopLeftX == 3 && now.Width == 70 && now.Height == 80 && other == blend && mask == 0x1234 &&
                factor_now[1] == .5f && !view;
            if (other) ID3D11BlendState_Release(other);
            mine.Width = 70;
            ID3D11DeviceContext_RSSetViewports(c, 1, &mine);
        }
    }
    end("state");
    int drawn = 1;
    for (int i = 0; i < 6; i++) drawn &= green(12 + 10 * i, 30) == 255 && green(17 + 10 * i, 30) == 0;
    check(right, "Direct3D keeps the state of its user between drawings");
    check(drawn, "drawings before and after the use of Direct3D");
    n = 1;
    ID3D11DeviceContext_RSGetViewports(c, &n, &now);
    check(n == 1 && now.Width == 70, "the state after EndDraw");
    ID3D11DeviceContext_ClearState(c);
    ID3D11BlendState_Release(blend);
    ID3D11DeviceContext_Release(c);
}
// Text: the same one twice, another one, and the same at another place.
static void text(void)
{
    static const GUID iid = {0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};     // IDWriteFactory
    IDWriteFactory *dwrite;
    IDWriteTextFormat *format;
    static unsigned char first[SIDE][SIDE];
    int lit = 0;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &iid, (IUnknown **)&dwrite)) ||
            FAILED(IDWriteFactory_CreateTextFormat(dwrite, L"Tahoma", NULL, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, 20, L"en-us", &format))) {
        check(0, "DirectWrite");
        return;
    }
    const WCHAR *const words[4] = {L"Playback", L"Playback", L"Playbock", L"Playback"};
    int as_first[4];
    for (int i = 0; i < 4; i++) {
        D2D1_RECT_F r = box(i == 3 ? 15 : 10, 20, SIDE, 60);
        begin();
        ID2D1DeviceContext_DrawText(dc, words[i], 8, format, &r, (ID2D1Brush *)white, D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
        end("text");
        as_first[i] = 1;
        for (int y = 0; y < SIDE; y++)
            for (int x = 0; x < SIDE - 5; x++) {
                if (!i) { first[y][x] = (unsigned char)green(x, y); lit += first[y][x] > 128; }
                else if (i < 3) as_first[i] &= first[y][x] == green(x, y);
                else as_first[i] &= first[y][x] == green(x + 5, y);
            }
    }
    if (!lit) printf("note no letters: the prefix has no font\n");
    else {
        check(as_first[1], "the same text again");
        check(!as_first[2], "another text");
        check(as_first[3], "the same text at another place");
    }
    // The longest text that is kept, turned: with a matrix, and twice
    static const WCHAR full[] = L"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijkl";
    D2D1_MATRIX_3X2_F turned = {{{.2f, .05f, -.05f, .2f, 10, 20}}}, plain = {{{1, 0, 0, 1, 0, 0}}};
    int same = 1;
    for (int i = 0; i < 2; i++) {
        D2D1_RECT_F r = box(0, 0, 4000, 60);
        begin();
        ID2D1DeviceContext_SetTransform(dc, &turned);
        ID2D1DeviceContext_DrawText(dc, full, 64, format, &r, (ID2D1Brush *)white, D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
        ID2D1DeviceContext_SetTransform(dc, &plain);
        end("long text");
        for (int y = 0; y < SIDE; y++)
            for (int x = 0; x < SIDE; x++) {
                if (!i) first[y][x] = (unsigned char)green(x, y);
                else same &= first[y][x] == green(x, y);
            }
    }
    check(same, "a long turned text again");
    IDWriteTextFormat_Release(format);
    IDWriteFactory_Release(dwrite);
}
static void speed(void)
{
    LARGE_INTEGER a, b, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    begin();
    for (int i = 0; i < 20; i++) {
        ID2D1PathGeometry1 *p = wave(1000, D2D1_FIGURE_END_OPEN);
        ID2D1Geometry *g = (ID2D1Geometry *)p;
        ID2D1GeometryGroup *group;
        ID2D1Factory1_CreateGeometryGroup(factory, D2D1_FILL_MODE_ALTERNATE, &g, 1, &group);
        ID2D1DeviceContext_DrawGeometry(dc, (ID2D1Geometry *)group, (ID2D1Brush *)white, 1, NULL);
        ID2D1GeometryGroup_Release(group);
        ID2D1PathGeometry1_Release(p);
    }
    ID2D1DeviceContext_EndDraw(dc, NULL, NULL);
    QueryPerformanceCounter(&b);
    printf("line of 1000 points in a group: %.2f ms\n", (double)(b.QuadPart - a.QuadPart) * 50 / (double)f.QuadPart);
}

int main(void)
{
    ID3D11Device *d3d;
    IDXGIDevice *dxgi;
    ID2D1Device *device;
    D2D1_SIZE_U size = {SIDE, SIDE};
    D2D1_BITMAP_PROPERTIES1 p = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS_TARGET, NULL};
    D2D1_COLOR_F w = {1, 1, 1, 1}, r = {1, 0, 0, 1};
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &d3d, NULL, NULL)) ||
        FAILED(ID3D11Device_QueryInterface(d3d, &IID_IDXGIDevice, (void **)&dxgi))) { printf("SKIP no Direct3D device\n"); return 2; }
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &IID_ID2D1Factory1, NULL, (void **)&factory)) ||
        FAILED(ID2D1Factory1_CreateDevice(factory, dxgi, &device)) ||
        FAILED(ID2D1Device_CreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc)) ||
        FAILED(ID2D1DeviceContext_CreateBitmap(dc, size, NULL, 0, &p, &target))) { printf("FAIL no Direct2D\n"); return 1; }
    p.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    ID2D1DeviceContext_CreateBitmap(dc, size, NULL, 0, &p, &readable);
    ID2D1DeviceContext_SetTarget(dc, (ID2D1Image *)target);
    ID2D1DeviceContext_CreateSolidColorBrush(dc, &w, NULL, &white);
    ID2D1DeviceContext_CreateSolidColorBrush(dc, &r, NULL, &red);
    layers();
    corners();
    group();
    late();
    ends();
    smooth();
    sharp();
    state(d3d);
    text();
    speed();
    printf("%s\n", failed ? "FAILED" : "PASSED");
    return failed != 0;
}
