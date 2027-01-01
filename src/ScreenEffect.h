// "3D screen" look as an ffmpeg filter: pixel grid, colour fringes, perspective, depth of field.
#pragma once
#include <cmath>
#include <string>

struct EffectSettings
{
    double angle = 25, zoom = 1.2, x = 0.5, y = 0.5, blur = 3.0; // angle in degrees, x/y 0..1
    int animation = 1; // 1 none, 2 zoom in, 3 pan across, 4 swing
    double tilt = 0; // degrees: above 0 = seen from the top, below 0 = from the bottom
};

// t is the animation position as an ffmpeg expression, 0..1.
// seconds = length of the render, or 0 for a still preview.
inline std::string buildEffect(const EffectSettings& s, const std::string& t, double seconds)
{
    // Like a real lens: closer means a shallower depth of field.
    const double shownZoom = s.animation == 2 && seconds <= 0 ? 1 + (s.zoom - 1) * 0.854 : s.zoom;
    const double depth = shownZoom < 2.5 ? shownZoom - 1 : 1.5;
    const double sigma = s.blur * (0.4 + 1.6 * depth);
    const double band = 0.34 - 0.13 * depth > 0.14 ? 0.34 - 0.13 * depth : 0.14;
    // During "slow zoom in" the blur builds up together with the zoom.
    const std::string rise = s.animation == 2 && seconds > 0 ? ",fade=t=in:st=0:d=" + std::to_string(seconds) : "";
    auto n = [](double v) { return "(" + std::to_string(v) + ")"; };
    const std::string p = "((1-cos(PI*" + t + "))/2)"; // ease in and out
    const std::string z = s.animation == 2 ? "(1+" + n(s.zoom - 1) + "*" + p + ")" : n(s.zoom);
    const std::string px = s.animation == 3 ? p : n(s.x);
    // A flat screen rotated in 3D and seen through a camera.
    const std::string swing = s.animation == 4 ? "*(2*" + p + "-1)" : "";
    const std::string yaw = "(" + n(s.angle * 0.0174533) + swing + ")", pitch = "(" + n(s.tilt * 0.0174533) + swing + ")";
    const std::string keep = "(1-1/" + z + ")"; // how far the view may move when zoomed
    const std::string py = n((s.y - 0.5) * 1080) + "*" + keep, pxx = "(" + px + "-0.5)*1920*" + keep;
    auto corner = [&](int i) {
        const std::string X = "(" + std::string(i % 2 ? "960" : "-960") + "-" + pxx + ")";
        const std::string Y = "(" + std::string(i / 2 ? "540" : "-540") + "-" + py + ")";
        const std::string depth = "(" + Y + "*sin(" + pitch + ")+" + X + "*sin(" + yaw + ")*cos(" + pitch + "))";
        const std::string scale = z + "*2600/(2600+" + depth + ")";
        const std::string u = "960+" + X + "*cos(" + yaw + ")*" + scale;
        const std::string v = "540+(" + Y + "*cos(" + pitch + ")-" + X + "*sin(" + yaw + ")*sin(" + pitch + "))*" + scale;
        const std::string k = std::to_string(i);
        return "x" + k + "=" + u + ":y" + k + "=" + v;
    };
    const std::string quad = corner(0) + ":" + corner(1) + ":" + corner(2) + ":" + corner(3);

    // Lens blur: round (disc) bokeh, done in linear light so highlights bloom like through glass.
    const std::string linear = "format=gbrp16le,lutrgb=r='pow(val/maxval\\,2.2)*maxval':g='pow(val/maxval\\,2.2)*maxval':b='pow(val/maxval\\,2.2)*maxval'";
    const double k = sigma / 1.3;
    auto lens = [&](const std::string& in, const std::string& name, double factor) {
        const std::string disc = "0 0 1 1 1 0 0 0 1 1 1 1 1 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 0 1 1 1 1 1 0 0 0 1 1 1 0 0";
        std::string f = "[" + in + "]" + linear;
        if (factor > 0.2)
        {
            const double d = factor < 1 ? 1 : factor;
            const int w = (int) (960 / d) * 2, h = (int) (540 / d) * 2;
            f += ",scale=" + std::to_string(w) + ":" + std::to_string(h) + ":flags=area,convolution=";
            for (int i = 0; i < 3; ++i) f += std::to_string(i) + "m='" + disc + "':" + std::to_string(i) + "rdiv=0.027027:";
            f.pop_back();
            f += ",scale=1920:1080:flags=bicubic,format=gbrp16le";
        }
        return f + "[" + name + "];";
    };
    const double gx = std::sin(s.angle * 0.0174533), gy = std::sin(s.tilt * 0.0174533) * 0.5625;
    const double g = std::sqrt(gx * gx + gy * gy);
    const std::string dist = g > 0.1 ? "abs((X/W-0.5)*" + n(gx / g) + "+(Y/H-0.5)*" + n(gy / g) + ")"
                                     : "hypot(X/W-0.5\\,(Y/H-0.5)*0.7)";
    const std::string focus = "255*clip((" + dist + "-" + std::to_string(band / 2) + ")*2.6\\,0\\,1)";

    return "[0:v]fps=30,scale=1920:1080:force_original_aspect_ratio=decrease:flags=lanczos:in_color_matrix=bt709,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,format=yuv444p,unsharp=5:5:1.2,format=gbrp[v];"
           "color=c=white:s=1920x1080:r=30,drawgrid=w=4:h=4:t=1:c=0xb0b0b0,format=gbrp[grid];"
           "[v][grid]blend=all_mode=multiply:shortest=1,lutrgb=r='clip(val*1.16\\,0\\,255)':g='clip(val*1.16\\,0\\,255)':b='clip(val*1.16\\,0\\,255)',format=gbrp,rgbashift=rh=-2:bh=2,"
           "drawbox=x=0:y=0:w=iw:h=ih:color=black:t=3,perspective=" + quad
           + ":sense=destination:eval=frame:interpolation=cubic,split=3[sharp][a][b];" + lens("a", "near", k / 2) + lens("b", "far", k) +
           "[sharp]" + linear + "[s];"
           // Blur grows with distance from the focus line, which follows the tilt of the screen.
           "color=c=black:s=1920x1080:r=30,format=gray,geq=lum='" + focus + "',trim=end_frame=1,"
           "format=gbrp16le,loop=loop=-1:size=1" + rise + ",split[m1][m2];"
           "[m1]lutrgb=r='min(val*2\\,maxval)':g='min(val*2\\,maxval)':b='min(val*2\\,maxval)'[half];"
           "[m2]lutrgb=r='max(val*2-maxval\\,0)':g='max(val*2-maxval\\,0)':b='max(val*2-maxval\\,0)'[rest];"
           "[s][near][half]maskedmerge[mid];[mid][far][rest]maskedmerge,"
           "lutrgb=r='pow(val/maxval\\,1/2.2)*maxval':g='pow(val/maxval\\,1/2.2)*maxval':b='pow(val/maxval\\,1/2.2)*maxval',"
           "format=rgb24,vignette=PI/10," + std::string(seconds > 0 ? "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p" : "format=rgb24") + "[out]";
}
