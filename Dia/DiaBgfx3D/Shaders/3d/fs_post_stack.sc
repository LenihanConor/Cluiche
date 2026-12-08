$input v_texcoord0

#include <bgfx_shader.sh>

// Default composite (DiaBgfx3D Feature D): built from the effect includes in post/. A game can write its own pass
// from any subset (see fs_post_includes_test.sc for the smallest example). With every effect off the output is
// the scene colour scaled by exposure (unchanged at the default 1.0).
#include "post/params.sh"
#include "post/tiltshift.sh"
#include "post/haze.sh"
#include "post/sky.sh"
#include "post/silhouette.sh"
#include "post/vignette.sh"

void main()
{
    vec2 uv = v_texcoord0;
    vec2 texel = u_postMisc.zw;
    float rawDepth = texture2D(s_sceneDepth, uv).x;

    vec4 c = texture2D(s_prev, uv);
    c = postTiltShift(c, uv, u_postTilt, texel, u_postRect);
    c = postHaze(c, rawDepth, u_depthParams, u_postHaze, u_postHazeColour, u_postSky2.y);
    c = postSky(c, uv, rawDepth, u_depthParams, u_postSky, u_postSky2, u_postSkyHorizon, u_postSkyZenith, u_postSkyCloud, u_postSilInk, u_postRect, texel, u_postMisc.y);
    c = postSilhouette(c, uv, u_depthParams, u_postSil, u_postSil2, u_postSilInk, texel, u_postMisc.y, u_postRect, u_postTilt, u_postSky2.y);
    c = postVignette(c, uv, u_postMisc.x, u_postRect);
    gl_FragColor = vec4(c.rgb * u_postParams.x, c.a);
}
