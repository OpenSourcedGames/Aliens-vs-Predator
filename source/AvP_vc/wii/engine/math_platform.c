#include "3dc.h"
#include "inline.h"

#include <limits.h>
#include <math.h>

LONGLONGCH ll_zero = { 0, 0 };

int SqRoot32(int value)
{
    return value < 0 ? INT_MIN : (int)(sqrt((double)value) + 0.5);
}

static double vector_length(const VECTORCHF *v)
{
    return sqrt((v->vx * v->vx) + (v->vy * v->vy) + (v->vz * v->vz));
}

int Magnitude(VECTORCH *v)
{
    const VECTORCHF components = { v->vx, v->vy, v->vz };
    return avp_x87_round((float)vector_length(&components));
}

void FNormalise(VECTORCHF *v)
{
    float length = (float)vector_length(v);
    if (length == 0)
        return;
    v->vx /= length;
    v->vy /= length;
    v->vz /= length;
}

void Normalise(VECTORCH *v)
{
    const VECTORCHF components = { v->vx, v->vy, v->vz };
    double length = vector_length(&components);
    if (length == 0)
        return;
    float scale = (float)(ONE_FIXED / length);
    v->vx = avp_x87_round(components.vx * scale);
    v->vy = avp_x87_round(components.vy * scale);
    v->vz = avp_x87_round(components.vz * scale);
}

static VECTORCHF vector_difference(const VECTORCH *end, const VECTORCH *start)
{
    return (VECTORCHF){
        avp_signed_word((uint32_t)end->vx - (uint32_t)start->vx),
        avp_signed_word((uint32_t)end->vy - (uint32_t)start->vy),
        avp_signed_word((uint32_t)end->vz - (uint32_t)start->vz)
    };
}

void MakeNormal(VECTORCH *a, VECTORCH *b, VECTORCH *c, VECTORCH *out)
{
    const VECTORCHF u = vector_difference(b, a);
    const VECTORCHF v = vector_difference(c, a);
    VECTORCHF normal = { u.vy * v.vz - u.vz * v.vy, u.vz * v.vx - u.vx * v.vz,
                         u.vx * v.vy - u.vy * v.vx };
    FNormalise(&normal);
    out->vx = avp_x87_round(normal.vx * ONE_FIXED);
    out->vy = avp_x87_round(normal.vy * ONE_FIXED);
    out->vz = avp_x87_round(normal.vz * ONE_FIXED);
}
