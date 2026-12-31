// User clipping of scaled point sprites. Work in screen coordinates,
// where all four corners have the same depth and reciprocal W.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

enum { RS8_POINT_CORNERS = 4 + RS8_USER_PLANES };
typedef struct { double x, y; } RS8PointXY;
typedef struct {
    unsigned mask;
    RS8PointXY slope[RS8_USER_PLANES];
    double distance[RS8_USER_PLANES];
} RS8PointClip;

// Find world-space displacements for unit clip-space X and Y. A
// programmable vertex supplies clip coordinates already. The fixed
// pipeline uses a world-space plane, including a skinned centre, so
// only view * projection belongs here. Solve both right hand sides
// once per draw. Leave unconstrained components at zero.
static bool rs8_point_axes(const RS8Context *c, bool program, RS8PointClip *out)
{
    double a[4][6] = {0};
    unsigned pivot[4], rows = 0;
    for (unsigned i=0; i<4; ++i) {
        if (program) a[i][i] = 1;
        else {
            RS8Vec v = rs8_vector(c->t->view + 4*i, 16, 0);
            for (unsigned j=0; j<4; ++j) for (unsigned k=0; k<4; ++k)
                a[j][i] += (double)v[k] * c->projection.row[k][j];
        }
    }
    a[0][4] = 2.0 / c->t->width;
    a[1][5] = -2.0 / c->t->height;
    for (unsigned i=0; i<4; ++i) {
        unsigned best = rows;
        for (unsigned j=rows+1; j<4; ++j)
            if (fabs(a[j][i]) > fabs(a[best][i])) best = j;
        if (a[best][i] == 0) continue;
        double divisor = a[best][i];
        for (unsigned k=i; k<6; ++k) {
            double v = a[best][k];
            a[best][k] = a[rows][k];
            a[rows][k] = v / divisor;
        }
        for (unsigned j=0; j<4; ++j) if (j != rows) {
            double f = a[j][i];
            for (unsigned k=i; k<6; ++k) a[j][k] -= f * a[rows][k];
        }
        pivot[rows++] = i;
    }
    for (unsigned j=rows; j<4; ++j)
        if (a[j][4] != 0 || a[j][5] != 0) return false;
    out->mask = c->planes->mask;
    for (unsigned bits=out->mask; bits; bits &= bits-1) {
        unsigned i = __builtin_ctz(bits);
        RS8Vec n = rs8_vector(c->planes->equation[i], 16, 0);
        RS8PointXY d = {0};
        for (unsigned j=0; j<rows; ++j) {
            d.x += a[j][4] * n[pivot[j]];
            d.y += a[j][5] * n[pivot[j]];
        }
        if (!isfinite(d.x) || !isfinite(d.y)) return false;
        out->slope[i] = d;
    }
    return true;
}

// Each plane adds at most one corner to a convex polygon. Keep any
// point exactly on the plane once, and validate the bound even under
// floating-point roundoff. The caller still uses the original point's
// square to derive sprite UVs.
static bool rs8_point_polygon(const RS8PointClip *planes, const RS8Vertex *v,
                               RS8PointXY *corners, unsigned *count)
{
    unsigned n = *count;
    RS8PointXY next[RS8_POINT_CORNERS];
    for (unsigned bits=planes->mask; bits && n >= 3; bits &= bits-1) {
        unsigned i = __builtin_ctz(bits);
        RS8PointXY g = planes->slope[i], last = corners[n-1];
        double d = planes->distance[i];
        double a = d + g.x*(last.x-v->x) + g.y*(last.y-v->y);
        unsigned written = 0;
        for (unsigned j=0; j<n; ++j) {
            RS8PointXY point = corners[j];
            double b = d + g.x*(point.x-v->x) + g.y*(point.y-v->y);
            if (!isfinite(b)) return false;
            if ((a < 0 && b > 0) || (a > 0 && b < 0)) {
                if (written == RS8_POINT_CORNERS || !isfinite(a-b)) return false;
                double t = a / (a-b);
                next[written++] = (RS8PointXY){last.x + t*(point.x-last.x), last.y + t*(point.y-last.y)};
            }
            if (b >= 0) {
                if (written == RS8_POINT_CORNERS) return false;
                next[written++] = point;
            }
            last = point;
            a = b;
        }
        n = written;
        memcpy(corners, next, n * sizeof(*corners));
    }
    *count = n;
    return true;
}
