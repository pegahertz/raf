#pragma once
#include <memory>
#include <string>

// Writes pictures as a short silent H.264 video for the web site, with the encoder that is part of Windows
class ClipFile
{
public:
    ClipFile (const std::wstring& path, int width, int height, int rateNum, int rateDen, int bitsPerSecond);
    ~ClipFile();
    bool ok() const;
    void add (const unsigned char* bgra, int bytesPerLine);      // width x height, 4 bytes per pixel
    bool finish();                                               // closes the file and moves its index to the front, so that it starts before it is complete
private:
    struct Impl; std::unique_ptr<Impl> d;
};
