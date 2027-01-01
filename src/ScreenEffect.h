// "3D screen" look as an ffmpeg filter: pixel grid, colour fringes, perspective, depth of field.
#pragma once
#include <string>

struct EffectSettings
{
    double angle = 0.5, zoom = 1.15, x = 0.5, y = 0.5, blur = 4.0; // angle -1..1, x/y 0..1
    int animation = 1; // 1 none, 2 zoom in, 3 pan across, 4 swing
};

// t is the animation position as an ffmpeg expression, 0..1.
// seconds = length of the render, or 0 for a still preview.
inline std::string buildEffect(const EffectSettings& s, const std::string& t, double seconds)
{
    // Like a real lens: closer means a shallower depth of field.
    const double shownZoom = s.animation == 2 && seconds <= 0 ? 1 + (s.zoom - 1) * 0.854 : s.zoom;
    const double depth = shownZoom < 2.5 ? shownZoom - 1 : 1.5;
    const double sigma = s.blur * (0.4 + 1.6 * depth);
    const double band = 0.26 - 0.13 * depth > 0.07 ? 0.26 - 0.13 * depth : 0.07;
    // During "slow zoom in" the blur builds up together with the zoom.
    const std::string rise = s.animation == 2 && seconds > 0 ? ",fade=t=in:st=0:d=" + std::to_string(seconds) : "";
    auto n = [](double v) { return "(" + std::to_string(v) + ")"; };
    const std::string p = "((1-cos(PI*" + t + "))/2)"; // ease in and out
    const std::string z = s.animation == 2 ? "(1+" + n(s.zoom - 1) + "*" + p + ")" : n(s.zoom);
    const std::string px = s.animation == 3 ? p : n(s.x);
    const std::string a = s.animation == 4 ? "(" + n(s.angle) + "*(2*" + p + "-1))" : n(s.angle);

    const std::string hw = "(W/(2*" + z + "))", hh = "(H/(2*" + z + "))";
    const std::string cx = "(" + hw + "+(W-2*" + hw + ")*" + px + ")", cy = "(" + hh + "+(H-2*" + hh + ")*" + n(s.y) + ")";
    const std::string hl = hh + "*(1-0.22*max(" + a + "\\,0))", hr = hh + "*(1-0.22*max(-" + a + "\\,0))";
    const std::string l = cx + "-" + hw, r = cx + "+" + hw;

    return "[0:v]fps=30,scale=1920:1080:force_original_aspect_ratio=decrease,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,format=gbrp[v];"
           "color=c=white:s=1920x1080:r=30,drawgrid=w=4:h=4:t=1:c=0xb8b8b8,format=gbrp[grid];"
           "[v][grid]blend=all_mode=multiply:shortest=1,eq=brightness=0.07:saturation=1.2,format=gbrp,rgbashift=rh=-2:bh=2,"
           "perspective=x0=" + l + ":y0=" + cy + "-" + hl + ":x1=" + r + ":y1=" + cy + "-" + hr
           + ":x2=" + l + ":y2=" + cy + "+" + hl + ":x3=" + r + ":y3=" + cy + "+" + hr
           + ":eval=frame,split[sharp][soft];[soft]gblur=sigma=" + std::to_string(sigma) + "[blur];"
           "color=c=black:s=1920x1080:r=30,format=gray,geq=lum='255*clip((abs(X/W-0.45)-" + std::to_string(band) + ")*3.5\\,0\\,1)',"
           "trim=end_frame=1,format=gbrp,loop=loop=-1:size=1" + rise + "[mask];"
           "[sharp][blur][mask]maskedmerge,vignette=PI/8,format=yuv420p[out]";
}
