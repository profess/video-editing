#include "media/still.hpp"

#import <CoreGraphics/CoreGraphics.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <cstdint>
#include <type_traits>

#include "media/media_file.hpp"

namespace editor {
namespace {

struct Release {
  void operator()(CFTypeRef object) const { CFRelease(object); }
};
template <class Ref>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Release>;
using Source = Owned<CGImageSourceRef>;

constexpr const char* kUnreadable = "the picture can't be read";

/// Null if the file isn't one of the kinds of pictures that the app takes.
Source open_still(const std::filesystem::path& path) {
  NSURL* const url = [NSURL fileURLWithPath:@(path.c_str())];
  Source source(CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr));
  if (!source) return nullptr;
  NSSet<NSString*>* const known =
      [NSSet setWithObjects:@"public.png", @"public.jpeg", @"public.heic", @"public.heif",
                            @"org.webmproject.webp", @"public.tiff", @"com.microsoft.bmp", nil];
  NSString* const type = (__bridge NSString*)CGImageSourceGetType(source.get());
  if (!type || ![known containsObject:type] || CGImageSourceGetCount(source.get()) == 0) {
    return nullptr;
  }
  return source;
}

StillSize size_of(CGImageSourceRef source) {
  NSDictionary* const facts = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nil));
  StillSize size{.width = [facts[(id)kCGImagePropertyPixelWidth] intValue],
                 .height = [facts[(id)kCGImagePropertyPixelHeight] intValue],
                 .has_alpha = [facts[(id)kCGImagePropertyHasAlpha] boolValue] == YES};
  if (size.width <= 0 || size.height <= 0) throw MediaError(kUnreadable);
  // 5 to 8 lie on their side.
  if ([facts[(id)kCGImagePropertyOrientation] intValue] >= 5) std::swap(size.width, size.height);
  return size;
}

std::shared_ptr<__CVBuffer> read(CGImageSourceRef source, int longest) {
  NSDictionary* const options = @{
    (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
    (id)kCGImageSourceCreateThumbnailWithTransform : @YES,
    (id)kCGImageSourceThumbnailMaxPixelSize : @(longest),
  };
  const Owned<CGImageRef> image(
      CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options));
  if (!image) throw MediaError(kUnreadable);
  const std::size_t width = CGImageGetWidth(image.get());
  const std::size_t height = CGImageGetHeight(image.get());

  NSDictionary* const memory = @{
    (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
    (id)kCVPixelBufferMetalCompatibilityKey : @YES,
  };
  CVPixelBufferRef created = nullptr;
  if (CVPixelBufferCreate(nullptr, width, height, kCVPixelFormatType_32BGRA,
                          (__bridge CFDictionaryRef)memory, &created) != kCVReturnSuccess) {
    throw MediaError("there is no room for the picture");
  }
  std::shared_ptr<__CVBuffer> pixels(created, CFRelease);
  CVPixelBufferLockBaseAddress(created, 0);
  const Owned<CGColorSpaceRef> colours(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
  const Owned<CGContextRef> canvas(
      CGBitmapContextCreate(CVPixelBufferGetBaseAddress(created), width, height, 8,
                            CVPixelBufferGetBytesPerRow(created), colours.get(),
                            static_cast<std::uint32_t>(kCGImageAlphaPremultipliedFirst) |
                                static_cast<std::uint32_t>(kCGBitmapByteOrder32Little)));
  if (canvas) {
    const CGRect all = CGRectMake(0, 0, static_cast<CGFloat>(width), static_cast<CGFloat>(height));
    CGContextClearRect(canvas.get(), all);
    CGContextDrawImage(canvas.get(), all, image.get());
  }
  CVPixelBufferUnlockBaseAddress(created, 0);
  if (!canvas) throw MediaError(kUnreadable);
  return pixels;
}

int transparent_permille(CVPixelBufferRef pixels) {
  CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
  const auto* bytes = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(pixels));
  const std::size_t row = CVPixelBufferGetBytesPerRow(pixels);
  const std::size_t width = CVPixelBufferGetWidth(pixels);
  const std::size_t height = CVPixelBufferGetHeight(pixels);
  std::size_t clear = 0;
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      if (bytes[y * row + 4 * x + 3] < 255) ++clear;
    }
  }
  CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
  const std::size_t all = width * height;
  return static_cast<int>((clear * 1000 + all - 1) / all);
}

}  // namespace

std::optional<StillSize> still_size(const std::filesystem::path& path) {
  @autoreleasepool {
    const Source source = open_still(path);
    return source ? std::optional(size_of(source.get())) : std::nullopt;
  }
}

std::optional<StillFacts> probe_still(const std::filesystem::path& path) {
  @autoreleasepool {
    const Source source = open_still(path);
    if (!source) return std::nullopt;
    const StillSize size = size_of(source.get());
    StillFacts facts{.width = size.width, .height = size.height};
    if (size.has_alpha) {
      facts.transparent_permille = transparent_permille(read(source.get(), kStillLongest).get());
    }
    return facts;
  }
}

std::shared_ptr<__CVBuffer> read_still(const std::filesystem::path& path, int longest) {
  @autoreleasepool {
    const Source source = open_still(path);
    if (!source) throw MediaError(kUnreadable);
    return read(source.get(), longest);
  }
}

}  // namespace editor
