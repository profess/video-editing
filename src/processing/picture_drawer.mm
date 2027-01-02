#include "processing/picture_drawer.hpp"

#import <CoreImage/CoreImage.h>
#import <Metal/Metal.h>

#include "media/media_file.hpp"

namespace editor {

struct PictureDrawer::State {
  CIContext* context;
};

PictureDrawer::PictureDrawer() {
  id<MTLDevice> gpu = MTLCreateSystemDefaultDevice();
  if (!gpu) throw MediaError("this needs a graphics processor");
  state_ = std::make_unique<State>();
  state_->context = [CIContext contextWithMTLDevice:gpu
                                            options:@{
                                              kCIContextWorkingColorSpace : NSNull.null,
                                              kCIContextWorkingFormat : @(kCIFormatRGBAh),
                                              kCIContextCacheIntermediates : @NO
                                            }];
}

PictureDrawer::~PictureDrawer() = default;

PixelBuffer PictureDrawer::draw(const PixelBuffer& source, OSType format, CGAffineTransform move) {
  @autoreleasepool {
    const int width = static_cast<int>(CVPixelBufferGetWidth(source.get()));
    const int height = static_cast<int>(CVPixelBufferGetHeight(source.get()));
    PixelBuffer result = make_buffer(width, height, format);
    CVBufferPropagateAttachments(source.get(), result.get());
    CIImage* image = [CIImage imageWithCVPixelBuffer:source.get()
                                             options:@{kCIImageColorSpace : NSNull.null}];
    if (!CGAffineTransformIsIdentity(move)) {
      image = [[image imageByClampingToExtent] imageByApplyingTransform:move];
    }
    CIRenderDestination* target = [[CIRenderDestination alloc] initWithPixelBuffer:result.get()];
    target.colorSpace = nil;
    NSError* error = nil;
    CIRenderTask* task = [state_->context startTaskToRender:image
                                                   fromRect:CGRectMake(0, 0, width, height)
                                              toDestination:target
                                                    atPoint:CGPointZero
                                                      error:&error];
    if (!task || ![task waitUntilCompletedAndReturnError:&error]) {
      throw MediaError("a picture could not be drawn");
    }
    return result;
  }
}

}  // namespace editor
