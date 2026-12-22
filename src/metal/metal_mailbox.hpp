#pragma once

#include <conduit/types.hpp>

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <dispatch/dispatch.h>

#include <memory>
#include <mutex>

namespace conduit::metal {
    // One outstanding nextDrawable per layer generation. Usually the next frame
    // renders directly into the prefetched drawable. Under compositor pressure
    // keep only the latest submitted image, never a backlog of old frames.
    class drawable_mailbox {
        struct state_t {
            std::mutex mutex;
            dispatch_queue_t presenter = dispatch_queue_create("conduit.metal.present", DISPATCH_QUEUE_SERIAL);
            presentation_callback callback = nullptr;
            id<CAMetalDrawable> ready = nil;
            id<MTLTexture> pending = nil;
            id<MTLTexture> spare = nil;
            bool fetching = false;
            bool cancelled = false;
        };

        std::shared_ptr<state_t> state;
        id<MTLTexture> rendering = nil;

        static void fetch(std::shared_ptr<state_t> slot, CAMetalLayer* layer, id<MTLCommandQueue> queue) {
            // Capture the layer and queue, never the swapchain or its device wrapper.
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
                      copy(queue, slot->pending, drawable, slot);
                      slot->spare = slot->pending;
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

        // All writes and copies use the same Metal queue. Commit the copy before
        // recycling its source so that a later frame cannot overwrite it first.
        static void copy(id<MTLCommandQueue> queue, id<MTLTexture> source, id<CAMetalDrawable> drawable,
                         const std::shared_ptr<state_t>& slot) {
            id<MTLTexture> target = drawable.texture;
            if (source.width != target.width || source.height != target.height ||
                source.pixelFormat != target.pixelFormat)
                return;
            id<MTLCommandBuffer> cb = [queue commandBuffer];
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
            track(drawable, slot->callback);
            schedule(slot, cb, drawable);
            [cb commit];
        }

    public:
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

        id<MTLTexture> acquire(CAMetalLayer* layer, NSUInteger width, NSUInteger height,
                               id<CAMetalDrawable> __strong& drawable, presentation_callback callback) {
            if (!state) {
                state = std::make_shared<state_t>();
                state->callback = callback;
            }
            {
                std::lock_guard lock(state->mutex);
                drawable = state->ready;
                state->ready = nil;
                if (drawable) {
                    auto texture = drawable.texture;
                    if (texture.width == width && texture.height == height)
                        return texture;
                    drawable = nil;
                }
                if (!state->fetching) {
                    // First frame or a timed-out acquisition. Let the caller use
                    // normal acquisition so a hidden window cannot cause a spin.
                    state->pending = nil;
                    return nil;
                }
                rendering = state->spare;
                state->spare = nil;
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

        void submitted(CAMetalLayer* layer, id<MTLCommandQueue> queue) {
            if (!state)
                return;
            std::lock_guard lock(state->mutex);
            if (rendering) {
                if (state->ready) {
                    // A drawable arrived while encoding this frame.
                    copy(queue, rendering, state->ready, state);
                    state->ready = nil;
                    state->spare = rendering;
                } else {
                    state->spare = state->pending;
                    state->pending = rendering;
                }
                rendering = nil;
            }
            if (!state->fetching) {
                state->fetching = true;
                fetch(state, layer, queue);
            }
        }
    };
}
