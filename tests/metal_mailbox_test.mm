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
@property(nonatomic) uint64_t signalled;
@property(nonatomic) uint64_t awaited;
@property(nonatomic, copy) MTLCommandBufferHandler scheduled;
@property(nonatomic, copy) MTLCommandBufferHandler completed;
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
- (void)encodeSignalEvent:(id<MTLEvent>)event value:(uint64_t)value {
    self.signalled = value;
}
- (void)encodeWaitForEvent:(id<MTLEvent>)event value:(uint64_t)value {
    self.awaited = value;
}
- (void)addScheduledHandler:(MTLCommandBufferHandler)handler {
    self.scheduled = handler;
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler {
    self.completed = handler;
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
        id<MTLCommandQueue> copies = (id<MTLCommandQueue>)recorder;
        auto* renderer = [RecordingQueue new];
        id<MTLCommandQueue> queue = (id<MTLCommandQueue>)renderer;
        const auto waiting = [&] {
            return dispatch_semaphore_wait(layer.entered, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) == 0;
        };
        conduit::metal::drawable_mailbox mailbox(copies);
        mailbox.track((id<MTLDrawable>)layer, record);
        if (displayed != 0 || skipped != 1)
            return 6;
        layer.presentedTime = 1.0;
        if (mailbox.acquire(layer, 8, 8, record))
            return 1;
        mailbox.submitted(layer, queue);
        if (!waiting())
            return 2;
        auto first = mailbox.acquire(layer, 8, 8, record);
        mailbox.submitted(layer, queue);
        auto second = mailbox.acquire(layer, 8, 8, record);
        mailbox.submitted(layer, queue);
        auto third = mailbox.acquire(layer, 8, 8, record);
        mailbox.submitted(layer, queue);
        if (!first || !second || second == first || third != first)
            return 3;
        auto latest = mailbox.acquire(layer, 8, 8, record);
        mailbox.submitted(layer, queue);
        dispatch_semaphore_signal(layer.releaseDrawable);
        if (!waiting() || latest != second || recorder.copied != latest)
            return 4;
        if (displayed != 1 || skipped != 1)
            return 7;
        // The renderer's queue only signals its frame. Everything that touches the
        // drawable waits for that frame on the other queue.
        if (renderer.copied || renderer.scheduled || renderer.signalled != 4 || recorder.awaited != 4)
            return 10;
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
        // A target cannot be rendered to again until its copy has completed.
        auto finished = recorder.completed;
        auto fifth = mailbox.acquire(layer, 8, 8, record);
        mailbox.submitted(layer, queue);
        auto sixth = mailbox.acquire(layer, 8, 8, record);
        if (fifth != first || !sixth || sixth == first || sixth == latest || !finished)
            return 11;
        finished([recorder commandBuffer]);
        mailbox.submitted(layer, queue);
        dispatch_semaphore_signal(layer.releaseDrawable);
        if (!waiting() || recorder.copied != sixth || recorder.awaited != 6)
            return 12;
        // With nothing pending, the drawable is kept for the next frame.
        dispatch_semaphore_signal(layer.releaseDrawable);
        [NSThread sleepForTimeInterval:0.02];
        auto seventh = mailbox.acquire(layer, 8, 8, record);
        if (seventh != first && seventh != latest)
            return 13;
        mailbox.submitted(layer, queue);
        if (!waiting() || recorder.copied != seventh || recorder.awaited != 7 || renderer.copied)
            return 14;
        // A mode change or resize must detach the blocked worker immediately.
        mailbox.reset();
        dispatch_semaphore_signal(layer.releaseDrawable);
        if (mailbox.acquire(layer, 16, 16, record))
            return 5;
    }
    return 0;
}
