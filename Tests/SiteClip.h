#pragma once
// Eight seconds of a running view as a video for the web site. After 8 s the sound (120 BPM) and the scripted moves are where they began, so the loop has no seam
#include "ClipFile.h"

inline constexpr int clipFrames = 250;      // 3 blocks of 512 samples each: 31.25 pictures per second
inline void recordClip (Desk& d, Component& view, const File& f, float zoom, int bits, const std::function<void()>& play, const std::function<void (double)>& move)
{
    const int w = roundToInt ((float) view.getWidth() * zoom) & ~1, h = roundToInt ((float) view.getHeight() * zoom) & ~1; f.deleteFile(); ClipFile file (f.getFullPathName().toWideCharPointer(), w, h, 125, 4, bits); check (file.ok(), "video encoder");
    Image im (Image::ARGB, w, h, false, SoftwareImageType());
    for (int i = 0; i < clipFrames && file.ok(); ++i)
    {
        move ((double) i / clipFrames); play(); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); pump (1);
        { Graphics g (im); g.fillAll (Colour (0xff15171a)); g.drawImageTransformed (view.createComponentSnapshot (view.getLocalBounds(), true, zoom), {}); } const Image::BitmapData b (im, Image::BitmapData::readOnly); file.add (b.data, b.lineStride);
    }
    check (file.finish(), f.getFileName()); std::cout << "param " << f.getFileName() << " " << w << "x" << h << " " << f.getSize() / 1024 << " KB" << std::endl;
}
