/* The window and the capture API both paint into a top-down 32-bit DIB.
   Keep GDI text at device resolution and blend only the geometric edges. */
static unsigned lw_curve_coverage(double x, double y, int radius)
{
    double dx, dy, d2, r = radius;
    if (x < 0 || y < 0) return 0;
    if (x >= r || y >= r) return 255;
    dx = r - x; dy = r - y; d2 = dx * dx + dy * dy;
    if (d2 <= (r - .5) * (r - .5)) return 255;
    if (d2 >= (r + .5) * (r + .5)) return 0;
    return (unsigned)((r + .5 - sqrt(d2)) * 255.0 + .5);
}

static unsigned lw_mix_rgb(unsigned a, unsigned b, unsigned weight)
{
    unsigned result = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned v = ((a >> shift) & 255) * (255 - weight) + ((b >> shift) & 255) * weight;
        result |= ((v + 127) / 255) << shift;
    }
    return result;
}

/* Distance to a capped segment, in the mark's 16-unit view box. */
static double lw_segment_distance(double x,double y,double ax,double ay,double bx,double by)
{
    double dx=bx-ax, dy=by-ay;
    double t=((x-ax)*dx+(y-ay)*dy)/(dx*dx+dy*dy);
    t=fmax(0.0,fmin(1.0,t));
    dx=x-ax-t*dx; dy=y-ay-t*dy;
    return sqrt(dx*dx+dy*dy);
}

enum lw_form_symbol { LW_TICK,LW_DASH,LW_FOLDER,LW_CHEVRON_DOWN,LW_ATTACH,LW_UP,LW_STOP,LW_COPY };

static double lw_attach_distance(double u,double v)
{
    /* Three circular bends joined by parallel strokes, rotated 45 degrees. */
    double x=(u-v)*.70710678,y=(u+v-16)*.70710678;
    double outer=fabs(hypot(fmin(0,x+2),y)-4.2);
    double inner=fabs(hypot(fmin(0,x+2),y)-1.4);
    if(x< -2)return fmin(outer,inner);
    double right=fabs(hypot(fmax(0,x-3),y+1.4)-2.8);
    if(x>3)outer=hypot(x-3,y-4.2);
    if(x>2)inner=hypot(x-2,y+1.4);
    return fmin(inner,fmin(outer,right));
}

static double lw_folder_distance(double u,double v)
{
    /* Back panel with raised tab, then the sloping front cover. */
    static const double path[][2]={{1.5,12.8},{1.5,3.2},{5.7,3.2},{7.3,5.1},
        {12.8,5.1},{12.8,7.1},{4.2,7.1},{1.5,12.8},{12.2,12.8},{14.8,7.1},{12.8,7.1}};
    double d=16;
    for(size_t i=1;i<sizeof(path)/sizeof(path[0]);++i)
        d=fmin(d,lw_segment_distance(u,v,path[i-1][0],path[i-1][1],path[i][0],path[i][1]));
    return d;
}

static void lw_form_mark(HDC dc,uint32_t *pixels,int stride,RECT rect,RECT clip,enum lw_form_symbol mark,unsigned ink)
{
    RECT bounds,area;
    double scale=min(rect.right-rect.left,rect.bottom-rect.top)/16.0;
    double radius=mark==LW_FOLDER?.72:mark==LW_CHEVRON_DOWN?1.2:mark==LW_UP?.9:mark>=LW_ATTACH?.7:1.0;
    if(scale<=0 || GetClipBox(dc,&bounds)==ERROR || !IntersectRect(&area,&rect,&clip) ||
       !IntersectRect(&area,&area,&bounds))return;
    POINT origin={0,0};GetViewportOrgEx(dc,&origin);GdiFlush();
    for(int y=area.top;y<area.bottom;++y)for(int x=area.left;x<area.right;++x){
        double u=8+(x+.5-(rect.left+rect.right)*.5)/scale;
        double v=8+(y+.5-(rect.top+rect.bottom)*.5)/scale;
        double distance;
        if(mark==LW_CHEVRON_DOWN)
            distance=fmin(lw_segment_distance(u,v,3.2,5.2,8,10.8),lw_segment_distance(u,v,8,10.8,12.8,5.2));
        else if(mark==LW_FOLDER)distance=lw_folder_distance(u,v);
        else if(mark==LW_ATTACH)distance=lw_attach_distance(u,v);
        else if(mark==LW_UP)distance=fmin(lw_segment_distance(u,v,8,2.5,8,13.5),
            lw_segment_distance(fabs(u-8),v,0,2.5,5,7.5));
        else if(mark==LW_STOP)distance=hypot(fmax(0,fabs(u-8)-3.4),fmax(0,fabs(v-8)-3.4))-1;
        else if(mark==LW_COPY){
            double front=fabs(hypot(fmax(0,fabs(u-9.6)-2.5),fmax(0,fabs(v-9.6)-2.5))-1.6);
            double back=fmin(lw_segment_distance(u,v,2.2,10,2.2,3.6),lw_segment_distance(u,v,3.6,2.2,10,2.2));
            if(u<3.6&&v<3.6)back=fmin(back,fabs(hypot(u-3.6,v-3.6)-1.4));
            distance=fmin(front,back);
        }
        else if(mark==LW_DASH)distance=lw_segment_distance(u,v,4,8,12,8);
        else distance=fmin(lw_segment_distance(u,v,3.5,8,6.5,11),lw_segment_distance(u,v,6.5,11,12.5,4.5));
        double coverage=(radius-distance)*scale+.5;
        if(coverage<=0)continue;
        unsigned alpha=(unsigned)(255*fmin(1.0,coverage)+.5);
        if(pixels){
            uint32_t *dst=&pixels[(size_t)(y+origin.y)*stride+x+origin.x];
            *dst=lw_mix_rgb(*dst,ink,alpha);
        }else SetPixelV(dc,x,y,lw_mix_rgb(GetPixel(dc,x,y),lw_rgb(ink),alpha));
    }
}

static void lw_round_box(HDC dc, uint32_t *pixels, int stride, RECT rect, RECT clip,
                         int radius, int border, unsigned stroke, int filled, unsigned fill)
{
    RECT area, bounds;
    POINT origin={0,0};
    int width = rect.right - rect.left, height = rect.bottom - rect.top;
    if (GetClipBox(dc,&bounds) == ERROR || !IntersectRect(&area,&rect,&clip) ||
        !IntersectRect(&area,&area,&bounds)) return;
    radius = min(radius, min(width, height) / 2);
    GetViewportOrgEx(dc,&origin);
    GdiFlush();
    for (int y = area.top; y < area.bottom; ++y) {
        uint32_t *row = pixels + (size_t)(y+origin.y) * stride;
        int dy = min(y - rect.top, rect.bottom - 1 - y);
        int edge = dy < radius ? max(radius, border) : border;
        int solid_start = max(area.left, rect.left + edge);
        int solid_end = min(area.right, rect.right - edge);
        for (int x = area.left; x < area.right;) {
            if (x == solid_start && solid_end > x) {
                if (dy < border || filled) {
                    unsigned color = dy < border ? stroke : fill;
                    for (; x < solid_end; ++x) row[x+origin.x] = color;
                } else x = solid_end;
                continue;
            }
            double dx = min(x - rect.left, rect.right - 1 - x) + .5;
            unsigned outer = lw_curve_coverage(dx, dy + .5, radius);
            unsigned inner = border ? lw_curve_coverage(dx - border, dy + .5 - border, max(0,radius - border)) : outer;
            unsigned rim = outer - min(outer,inner), body = filled ? min(outer,inner) : 0;
            if (rim + body) {
                unsigned color = !rim ? fill : !body ? stroke : lw_mix_rgb(stroke,fill,255 * body / (body + rim));
                uint32_t *dst=&row[x+origin.x];
                *dst = rim + body == 255 ? color : lw_mix_rgb(*dst,color,rim + body);
            }
            ++x;
        }
    }
}

static HBITMAP lw_paint_bitmap(HDC dc, int width, int height, void **pixels)
{
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    return CreateDIBSection(dc,&info,DIB_RGB_COLORS,pixels,NULL,0);
}
