// toon/common.sh - DiaToonShading shared helpers (Feature 1 foundation placeholder).
// Include as #include <toon/common.sh>. No world vocabulary.
#ifndef DIA_TOON_COMMON_SH
#define DIA_TOON_COMMON_SH

// Rec. 709 luma of a linear colour.
float toonLuma(vec3 c)
{
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

#endif // DIA_TOON_COMMON_SH
