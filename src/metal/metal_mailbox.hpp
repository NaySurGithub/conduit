#pragma once

#include <conduit/types.hpp>

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <dispatch/dispatch.h>

#include <memory>
#include <mutex>

namespace conduit::metal {
    // One outstanding nextDrawable per layer generation. Frames render offscreen and the
    // latest one is copied into each drawable as it becomes available, never a backlog.
    //
    // A drawable can still be on the display when it is handed out, and GPU work that
    // touches it then waits for the next refresh. Copies have their own queue so that this
    // wait cannot hold back the renderer's later frames.
    class drawable_mailbox {
        struct state_t {
            std::mutex mutex;
            dispatch_queue_t presenter = dispatch_queue_create("conduit.metal.present", DISPATCH_QUEUE_SERIAL);
            presentation_callback callback = nullptr;
            id<MTLCommandQueue> copies = nil;
            // The renderer signals each frame's number here; its copy waits for it.
            id<MTLEvent> rendered = nil;
            uint64_t frame = 0;
            id<CAMetalDrawable> ready = nil;
            id<MTLTexture> pending = nil;
            uint64_t pending_frame = 0;
            NSMutableArray<id<MTLTexture>>* spares = [NSMutableArray array];
            bool fetching = false;
            bool cancelled = false;
        };

        std::shared_ptr<state_t> state;
        id<MTLCommandQueue> copies = nil;
        id<MTLTexture> rendering = nil;

        static void fetch(std::shared_ptr<state_t> slot, CAMetalLayer* layer) {
            // Capture the layer, never the swapchain or its device wrapper.
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
              for (;;) {
                  @autoreleasepool {
                      id<CAMetalDrawable> drawable = [layer nextDrawable];
                      std::lock_guard lock(slot->mutex);
                      if (slot->cancelled)
                          return;
                      if (!drawable || !slot->pending) {
                          slot->ready = drawable;
                          slot->fetching = false;
                          return;
                      }
                      copy(slot, slot->pending, slot->pending_frame, drawable);
                      slot->pending = nil;
                  }
              }
            });
        }

        // presentDrawable: can stall Metal submission on the window server. Keep
        // the same scheduling point, but serialize presents off the GPU queue.
        // The layer's drawable pool bounds the number of outstanding presents.
        static void schedule(std::shared_ptr<state_t> slot, id<MTLCommandBuffer> cb, id<MTLDrawable> drawable) {
            [cb addScheduledHandler:^(id<MTLCommandBuffer>) {
              dispatch_async(slot->presenter, ^{
                {
                    std::lock_guard lock(slot->mutex);
                    if (slot->cancelled)
                        return;
                }
                [drawable present];
              });
            }];
        }

        // Call with the slot locked. The source is reused once the copy has read it.
        static void copy(const std::shared_ptr<state_t>& slot, id<MTLTexture> source, uint64_t frame,
                         id<CAMetalDrawable> drawable) {
            id<MTLTexture> target = drawable.texture;
            if (source.width != target.width || source.height != target.height ||
                source.pixelFormat != target.pixelFormat)
                return;
            id<MTLCommandBuffer> cb = [slot->copies commandBuffer];
            [cb encodeWaitForEvent:slot->rendered value:frame];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            const MTLOrigin origin = MTLOriginMake(0, 0, 0);
            [blit copyFromTexture:source
                      sourceSlice:0
                      sourceLevel:0
                     sourceOrigin:origin
                       sourceSize:MTLSizeMake(source.width, source.height, 1)
                        toTexture:target
                 destinationSlice:0
                 destinationLevel:0
                destinationOrigin:origin];
            [blit endEncoding];
            std::shared_ptr<state_t> owner = slot;
            [cb addCompletedHandler:^(id<MTLCommandBuffer>) {
              std::lock_guard lock(owner->mutex);
              if (!owner->cancelled)
                  [owner->spares addObject:source];
            }];
            track(drawable, slot->callback);
            schedule(slot, cb, drawable);
            [cb commit];
        }

    public:
        // Tests pass their own queue to observe the copies.
        explicit drawable_mailbox(id<MTLCommandQueue> copies = nil) : copies(copies) {}

        void present(id<MTLCommandBuffer> cb, id<MTLDrawable> drawable) {
            if (state)
                schedule(state, cb, drawable);
            else
                [cb presentDrawable:drawable];
        }

        static void track(id<MTLDrawable> drawable, presentation_callback callback) {
            if (!callback)
                return;
            if (@available(macOS 10.15.4, *)) {
                [drawable addPresentedHandler:^(id<MTLDrawable> frame) { callback(frame.presentedTime > 0); }];
            }
        }

        ~drawable_mailbox() { reset(); }

        void reset() {
            if (state) {
                std::lock_guard lock(state->mutex);
                state->cancelled = true;
            }
            state.reset();
            rendering = nil;
        }

        // Returns the offscreen target for the next frame. Without one, the caller waits for
        // `drawable` itself: on the first frame, and after a timed-out acquisition so that a
        // hidden window cannot cause a spin.
        id<MTLTexture> acquire(CAMetalLayer* layer, NSUInteger width, NSUInteger height,
                               presentation_callback callback) {
            if (!state) {
                state = std::make_shared<state_t>();
                state->callback = callback;
                state->copies = copies ? copies : [layer.device newCommandQueue];
                state->rendered = [layer.device newEvent];
                if (!state->copies || !state->rendered) {
                    reset();
                    return nil;
                }
            }
            {
                std::lock_guard lock(state->mutex);
                if (!state->fetching && !state->ready) {
                    if (state->pending)
                        [state->spares addObject:state->pending];
                    state->pending = nil;
                    return nil;
                }
                rendering = state->spares.lastObject;
                if (rendering)
                    [state->spares removeLastObject];
            }
            if (!rendering) {
                auto* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:layer.pixelFormat
                                                                                width:width
                                                                               height:height
                                                                            mipmapped:NO];
                desc.storageMode = MTLStorageModePrivate;
                desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                rendering = [layer.device newTextureWithDescriptor:desc];
                if (!rendering)
                    reset();
            }
            return rendering;
        }

        // Call after the frame is committed to `queue`.
        void submitted(CAMetalLayer* layer, id<MTLCommandQueue> queue) {
            if (!state)
                return;
            std::lock_guard lock(state->mutex);
            if (rendering) {
                const uint64_t frame = ++state->frame;
                id<MTLCommandBuffer> done = [queue commandBuffer];
                [done encodeSignalEvent:state->rendered value:frame];
                [done commit];
                if (state->ready) {
                    copy(state, rendering, frame, state->ready);
                    state->ready = nil;
                } else {
                    // The skipped frame's target is only ever written by `queue`, in order.
                    if (state->pending)
                        [state->spares addObject:state->pending];
                    state->pending = rendering;
                    state->pending_frame = frame;
                }
                rendering = nil;
            }
            if (!state->fetching) {
                state->fetching = true;
                fetch(state, layer);
            }
        }
    };
}
