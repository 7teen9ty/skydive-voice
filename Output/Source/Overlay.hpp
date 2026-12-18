#pragma once
#include <vector>

// A Skydive overlay may contain a very small caption on an otherwise
// transparent desktop-sized surface. Take the union of ALL visible pixels,
// independent of position. Never fall back to capturing the desktop.
struct OverlayStats {
    CGRect bounds = CGRectZero;
    size_t visible = 0;
    bool inverted = false;
    int scale = 1;
};

static id preparedOverlay(id frame, OverlayStats *stats = nullptr) {
    CGImageRef image = (__bridge CGImageRef)frame;
    if (!image) return nil;
    const size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
    if (!w || !h || w > 16384 || h > 16384 || w*h > 40000000) return frame;
    CGContextRef mask = CGBitmapContextCreate(nullptr,w,h,8,0,nullptr,kCGImageAlphaOnly);
    if (!mask) return frame;
    CGContextSetBlendMode(mask,kCGBlendModeCopy);
    CGContextDrawImage(mask,CGRectMake(0,0,w,h),image);
    size_t left=w, top=h, right=0, bottom=0, visible=0;
    auto alpha = (const unsigned char *)CGBitmapContextGetData(mask);
    size_t stride = CGBitmapContextGetBytesPerRow(mask);
    for (size_t y=0; y<h; ++y) {
        const auto row = alpha+y*stride;
        for (size_t x=0; x<w; ++x) {
            if (!row[x]) continue;
            ++visible;
            left = std::min(left,x);
            top = std::min(top,y);
            right = std::max(right,x+1);
            bottom = std::max(bottom,y+1);
        }
    }
    CGContextRelease(mask);
    if (!visible) return frame;
    size_t width = right-left, height = bottom-top;
    CGRect bounds = CGRectMake(left,top,width,height);
    if (stats) { stats->visible = visible; stats->bounds = bounds; }
    if (width*height > 4500000 || width < 32 || height < 8 ||
        (width == w && height == h)) return frame;
    CGImageRef crop = CGImageCreateWithImageInRect(image,bounds);
    if (!crop) return frame;
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    std::vector<unsigned char> pixels(width*height*4);
    CGContextRef color = CGBitmapContextCreate(pixels.data(),width,height,8,width*4,rgb,
        (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(rgb);
    if (!color) { CGImageRelease(crop); return frame; }
    CGContextDrawImage(color, CGRectMake(0,0,width,height),crop);
    CGImageRelease(crop);
    CGContextRelease(color);

    // In a light-on-dark caption most of the plate is dark. Composite
    // premultiplied RGB on the matching background, then give Vision dark
    // glyphs on a white margin. Keep unbacked or plain images untouched.
    size_t light=0, dark=0;
    for (size_t i=0; i<pixels.size(); i+=4) {
        auto p = pixels.data()+i;
        if (p[3] < 32) continue;
        if (p[0]+p[1]+p[2] > 2*p[3]) ++light;
        if (p[0]+p[1]+p[2] < p[3]) ++dark;
    }
    if (light < 12 || dark < 12) return frame;
    bool invert = dark > light;
    for (size_t i=0; i<pixels.size(); i+=4) {
        auto p = pixels.data()+i;
        for (size_t c=0; c<3; ++c)
            p[c] = invert ? 255-p[c] : 255-p[3]+std::min(p[c],p[3]);
        p[3] = 255;
    }
    rgb = CGColorSpaceCreateDeviceRGB();
    color = CGBitmapContextCreate(pixels.data(),width,height,8,width*4,rgb,
        (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(rgb);
    if (!color) return frame;
    CGImageRef normalized = CGBitmapContextCreateImage(color);
    CGContextRelease(color);
    if (!normalized) return frame;
    int scale = width <= 800 && height <= 300 ? 3 : width <= 1600 && height <= 800 ? 2 : 1;
    if (stats) { stats->inverted = invert; stats->scale = scale; }
    constexpr size_t pad = 48;
    size_t outWidth = width*scale+2*pad, outHeight = height*scale+2*pad;
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef canvas = CGBitmapContextCreate(nullptr,outWidth,outHeight,8,0,gray,kCGImageAlphaNone);
    CGColorSpaceRelease(gray);
    if (!canvas) { CGImageRelease(normalized); return frame; }
    CGContextSetGrayFillColor(canvas,1,1);
    CGContextFillRect(canvas, CGRectMake(0,0,outWidth,outHeight));
    CGContextSetInterpolationQuality(canvas,kCGInterpolationHigh);
    CGContextDrawImage(canvas, CGRectMake(pad,pad,width*scale,height*scale),normalized);
    CGImageRelease(normalized);
    id result = CFBridgingRelease(CGBitmapContextCreateImage(canvas));
    CGContextRelease(canvas);
    return result ?: frame;
}
