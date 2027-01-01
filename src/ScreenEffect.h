// "3D screen" look: pixel grid, colour fringes, tilted perspective, soft depth of field.
#pragma once
static const char* const screenEffect =
    "[0:v]scale=1920:1080:force_original_aspect_ratio=decrease,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,format=gbrp[v];"
    "color=c=white:s=1920x1080,drawgrid=w=4:h=4:t=1:c=0x808080,format=gbrp[grid];"
    "[v][grid]blend=all_mode=multiply:shortest=1,eq=brightness=0.04:saturation=1.25,format=gbrp,rgbashift=rh=-3:bh=3,"
    "perspective=x0=0.07*W:y0=0.11*H:x1=0.98*W:y1=0.01*H:x2=0.07*W:y2=0.87*H:x3=0.98*W:y3=0.99*H:interpolation=cubic,"
    "split[sharp][soft];[soft]gblur=sigma=7[blur];"
    "color=c=black:s=1920x1080,format=gray,geq=lum='255*clip((abs(X/W-0.42+0.15*(Y/H-0.5))-0.18)*3.5\\,0\\,1)',"
    "format=gbrp,loop=loop=-1:size=1[mask];"
    "[sharp][blur][mask]maskedmerge,vignette=PI/5,format=yuv420p[out]";
