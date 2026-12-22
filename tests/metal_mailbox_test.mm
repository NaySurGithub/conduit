#include "metal/metal_mailbox.hpp"

// Gate drawable availability without a window or a running display server.
@interface ControlledLayer : CAMetalLayer
@property(nonatomic, strong) dispatch_semaphore_t entered;
@property(nonatomic, strong) dispatch_semaphore_t releaseDrawable;
@property(nonatomic, strong) dispatch_semaphore_t presented;
@property(nonatomic, strong) id<MTLTexture> texture;
@property(nonatomic) CFTimeInterval presentedTime;
@property(nonatomic) BOOL presentedOnMainThread;
@end

@implementation ControlledLayer
- (void)present {
    self.presentedOnMainThread = [NSThread isMainThread];
    dispatch_semaphore_signal(self.presented);
}
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler {
    handler((id<MTLDrawable>)self);
}
- (id<CAMetalDrawable>)nextDrawable {
    dispatch_semaphore_signal(self.entered);
    dispatch_semaphore_wait(self.releaseDrawable, DISPATCH_TIME_FOREVER);
    return (id<CAMetalDrawable>)self;
}
@end

// Record the source selected for presentation without submitting to a display.
@interface RecordingQueue : NSObject
@property(nonatomic, strong) id<MTLTexture> copied;
@property(nonatomic, copy) MTLCommandBufferHandler scheduled;
@end

@implementation RecordingQueue
- (id<MTLCommandBuffer>)commandBuffer {
    return (id<MTLCommandBuffer>)self;
}
- (id<MTLBlitCommandEncoder>)blitCommandEncoder {
    return (id<MTLBlitCommandEncoder>)self;
}
- (void)copyFromTexture:(id<MTLTexture>)source
            sourceSlice:(NSUInteger)slice
            sourceLevel:(NSUInteger)level
           sourceOrigin:(MTLOrigin)origin
             sourceSize:(MTLSize)size
              toTexture:(id<MTLTexture>)destination
       destinationSlice:(NSUInteger)dstSlice
       destinationLevel:(NSUInteger)dstLevel
      destinationOrigin:(MTLOrigin)dstOrigin {
    self.copied = source;
}
- (void)endEncoding {
}
- (void)addScheduledHandler:(MTLCommandBufferHandler)handler {
    self.scheduled = handler;
}
- (void)commit {
}
@end

static int displayed = 0, skipped = 0;
static void record(bool shown) noexcept {
    ++(shown ? displayed : skipped);
}

int main() {
    @autoreleasepool {
        auto device = MTLCreateSystemDefaultDevice();
        if (!device)
            return 77;
        auto* layer = [ControlledLayer layer];
        layer.device = device;
        layer.presented = dispatch_semaphore_create(0);
        layer.entered = dispatch_semaphore_create(0);
        layer.releaseDrawable = dispatch_semaphore_create(0);
        auto* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:layer.pixelFormat
                                                                        width:8
                                                                       height:8
                                                                    mipmapped:NO];
        layer.texture = [device newTextureWithDescriptor:desc];
        auto* recorder = [RecordingQueue new];
        id<MTLCommandQueue> queue = (id<MTLCommandQueue>)recorder;
        const auto waiting = [&] {
            return dispatch_semaphore_wait(layer.entered, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) == 0;
        };
        conduit::metal::drawable_mailbox mailbox;
        mailbox.track((id<MTLDrawable>)layer, record);
        if (displayed != 0 || skipped != 1)
            return 6;
        layer.presentedTime = 1.0;
        id<CAMetalDrawable> drawable = nil;
        if (mailbox.acquire(layer, 8, 8, drawable, record))
            return 1;
        mailbox.submitted(layer, queue);
        if (!waiting())
            return 2;
        auto first = mailbox.acquire(layer, 8, 8, drawable, record);
        mailbox.submitted(layer, queue);
        auto second = mailbox.acquire(layer, 8, 8, drawable, record);
        mailbox.submitted(layer, queue);
        auto third = mailbox.acquire(layer, 8, 8, drawable, record);
        mailbox.submitted(layer, queue);
        if (!first || !second || second == first || third != first || drawable)
            return 3;
        auto latest = mailbox.acquire(layer, 8, 8, drawable, record);
        mailbox.submitted(layer, queue);
        dispatch_semaphore_signal(layer.releaseDrawable);
        if (!waiting() || latest != second || recorder.copied != latest)
            return 4;
        if (displayed != 1 || skipped != 1)
            return 7;
        // Both the blit and direct paths must wait for Metal to schedule the
        // buffer before handing the drawable to the window server.
        const auto checkPresent = [&] {
            auto handler = recorder.scheduled;
            recorder.scheduled = nil;
            if (!handler || dispatch_semaphore_wait(layer.presented, DISPATCH_TIME_NOW) == 0)
                return false;
            handler([recorder commandBuffer]);
            return dispatch_semaphore_wait(layer.presented, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) == 0 &&
                   !layer.presentedOnMainThread;
        };
        if (!checkPresent())
            return 8;
        mailbox.present([recorder commandBuffer], (id<MTLDrawable>)layer);
        if (!checkPresent())
            return 9;
        // A mode change or resize must detach the blocked worker immediately.
        mailbox.reset();
        dispatch_semaphore_signal(layer.releaseDrawable);
        if (mailbox.acquire(layer, 16, 16, drawable, record))
            return 5;
    }
    return 0;
}
