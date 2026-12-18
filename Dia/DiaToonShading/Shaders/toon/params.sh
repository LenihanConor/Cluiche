// toon/params.sh - helpers for reading a technique's fixed uniform layout (vec4 slots).
// Include as #include <toon/params.sh>. A technique declares `uniform vec4 u_toon<Name>[N];` and reads slot i,
// component c with these helpers; the layout is documented beside the technique's parameter struct. No world vocabulary.
#ifndef DIA_TOON_PARAMS_SH
#define DIA_TOON_PARAMS_SH

// Component c (0..3) of a vec4 slot.
float toonSlotFloat(vec4 slot, int c)
{
    if (c == 0) return slot.x;
    if (c == 1) return slot.y;
    if (c == 2) return slot.z;
    return slot.w;
}

// A bool packed as 0 or 1.
bool toonParamBool(float v)
{
    return v > 0.5;
}

// An int (or enum ordinal) packed as a float.
int toonParamInt(float v)
{
    return int(floor(v + 0.5));
}

#endif // DIA_TOON_PARAMS_SH
