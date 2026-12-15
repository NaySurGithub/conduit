// Desktop OpenGL (core profile) contexts through WGL, for api::opengl on Windows. The OpenGL ES backend runs on
// them unchanged: it draws to offscreen textures and only blits the finished image to the window.
#include "gles/gles_platform.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <string>

namespace conduit::gles {
    namespace {
        // WGL_ARB_create_context, WGL_ARB_create_context_profile
        constexpr int wgl_context_major_version = 0x2091;
        constexpr int wgl_context_minor_version = 0x2092;
        constexpr int wgl_context_flags = 0x2094;
        constexpr int wgl_context_profile_mask = 0x9126;
        constexpr int wgl_context_debug_bit = 0x0001;
        constexpr int wgl_context_core_profile_bit = 0x0001;

        using create_context_attribs_fn = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
        using swap_interval_fn = BOOL(WINAPI*)(int);

        HMODULE opengl32() {
            static const HMODULE module = LoadLibraryA("opengl32.dll");
            return module;
        }

        // one pixel format for the hidden window and every window surface, so the context fits all of them
        const PIXELFORMATDESCRIPTOR& pixel_format() {
            static const PIXELFORMATDESCRIPTOR pfd = [] {
                PIXELFORMATDESCRIPTOR p{};
                p.nSize = sizeof(p);
                p.nVersion = 1;
                p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
                p.iPixelType = PFD_TYPE_RGBA;
                p.cColorBits = 32;
                p.cAlphaBits = 8;
                p.iLayerType = PFD_MAIN_PLANE;
                return p;
            }();
            return pfd;
        }

        bool apply_pixel_format(HDC dc) {
            const int current = GetPixelFormat(dc);
            const int wanted = ChoosePixelFormat(dc, &pixel_format());
            if (!wanted)
                return false;
            // a window keeps the first format it is given: it must be the one the context was made for
            if (current)
                return current == wanted;
            return SetPixelFormat(dc, wanted, &pixel_format()) == TRUE;
        }

        const wchar_t* window_class() {
            static const wchar_t* name = [] {
                WNDCLASSW wc{};
                wc.style = CS_OWNDC;
                wc.lpfnWndProc = DefWindowProcW;
                wc.hInstance = GetModuleHandleW(nullptr);
                wc.lpszClassName = L"conduit_wgl_hidden";
                RegisterClassW(&wc);
                return wc.lpszClassName;
            }();
            return name;
        }

        class wgl_context;

        class wgl_surface final : public gl_surface {
        public:
            wgl_surface(wgl_context& context, HWND window, HDC dc) : context_(context), window_(window), dc_(dc) {}
            ~wgl_surface() override;
            bool bind() override;
            void swap() override { SwapBuffers(dc_); }
            void set_interval(int interval) override;
            void extent(uint32_t& width, uint32_t& height) override {
                RECT r{};
                GetClientRect(window_, &r);
                width = static_cast<uint32_t>(r.right > r.left ? r.right - r.left : 0);
                height = static_cast<uint32_t>(r.bottom > r.top ? r.bottom - r.top : 0);
            }
            // the window's client area is the drawable: nothing to resize
            void resize(uint32_t, uint32_t) override {}

        private:
            wgl_context& context_;
            HWND window_;
            HDC dc_;
            int interval_ = -1;
        };

        class wgl_context final : public gl_context {
        public:
            ~wgl_context() override {
                if (context_) {
                    wglMakeCurrent(nullptr, nullptr);
                    wglDeleteContext(context_);
                }
                if (window_) {
                    if (dc_)
                        ReleaseDC(window_, dc_);
                    DestroyWindow(window_);
                }
            }

            bool init(bool debug, std::string& error) {
                if (!opengl32()) {
                    error = "opengl32.dll is missing";
                    return false;
                }
                // a hidden window gives the context a drawable before any real window exists
                window_ = CreateWindowExW(0, window_class(), L"", WS_OVERLAPPEDWINDOW, 0, 0, 1, 1, nullptr, nullptr,
                                          GetModuleHandleW(nullptr), nullptr);
                dc_ = window_ ? GetDC(window_) : nullptr;
                if (!dc_ || !apply_pixel_format(dc_)) {
                    error = "no OpenGL pixel format on this display";
                    return false;
                }
                // a legacy context only to reach wglCreateContextAttribsARB
                const HGLRC legacy = wglCreateContext(dc_);
                if (!legacy || !wglMakeCurrent(dc_, legacy)) {
                    if (legacy)
                        wglDeleteContext(legacy);
                    error = "wglCreateContext failed";
                    return false;
                }
                const auto create = reinterpret_cast<create_context_attribs_fn>(
                    reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
                swap_interval_ = reinterpret_cast<swap_interval_fn>(
                    reinterpret_cast<void*>(wglGetProcAddress("wglSwapIntervalEXT")));
                if (create) {
                    struct version {
                        int major, minor;
                    };
                    static constexpr std::array<version, 6> versions{{{4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}}};
                    for (const version& v : versions) {
                        const int attributes[] = {wgl_context_major_version,
                                                  v.major,
                                                  wgl_context_minor_version,
                                                  v.minor,
                                                  wgl_context_profile_mask,
                                                  wgl_context_core_profile_bit,
                                                  wgl_context_flags,
                                                  debug ? wgl_context_debug_bit : 0,
                                                  0};
                        context_ = create(dc_, nullptr, attributes);
                        if (context_)
                            break;
                    }
                }
                wglMakeCurrent(nullptr, nullptr);
                wglDeleteContext(legacy);
                if (!context_) {
                    error = "this driver has no OpenGL 4.1 to 4.6 core profile";
                    return false;
                }
                if (!make_current()) {
                    error = "wglMakeCurrent failed";
                    return false;
                }
                return true;
            }

            bool make_current() override {
                bound_ = nullptr;
                return wglMakeCurrent(dc_, context_) == TRUE;
            }
            void release() override {
                bound_ = nullptr;
                wglMakeCurrent(nullptr, nullptr);
            }
            void* get_proc(const char* name) override {
                // wglGetProcAddress answers 1, 2, 3 or -1 for some failures, and nothing for the OpenGL 1.1 functions
                void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
                const auto value = reinterpret_cast<intptr_t>(p);
                if (value == 0 || value == 1 || value == 2 || value == 3 || value == -1)
                    p = reinterpret_cast<void*>(GetProcAddress(opengl32(), name));
                return p;
            }
            bool can_disable_vsync() const override { return swap_interval_ != nullptr; }

            std::unique_ptr<gl_surface> create_surface(const native_window& window, uint32_t, uint32_t) override {
                const auto hwnd = static_cast<HWND>(window.window);
                if (!hwnd || !IsWindow(hwnd))
                    return nullptr;
                const HDC dc = GetDC(hwnd);
                if (!dc)
                    return nullptr;
                if (!apply_pixel_format(dc)) {
                    ReleaseDC(hwnd, dc);
                    return nullptr;
                }
                return std::make_unique<wgl_surface>(*this, hwnd, dc);
            }

            HGLRC context() const { return context_; }
            swap_interval_fn swap_interval() const { return swap_interval_; }
            wgl_surface* bound() const { return bound_; }
            void set_bound(wgl_surface* s) { bound_ = s; }

        private:
            HWND window_ = nullptr;
            HDC dc_ = nullptr;
            HGLRC context_ = nullptr;
            swap_interval_fn swap_interval_ = nullptr;
            wgl_surface* bound_ = nullptr;
        };

        wgl_surface::~wgl_surface() {
            if (context_.bound() == this)
                context_.make_current();
            ReleaseDC(window_, dc_);
        }

        bool wgl_surface::bind() {
            if (context_.bound() == this)
                return true;
            if (wglMakeCurrent(dc_, context_.context()) != TRUE)
                return false;
            context_.set_bound(this);
            interval_ = -1;
            return true;
        }

        void wgl_surface::set_interval(int interval) {
            // the interval belongs to the drawable that is current
            if (interval == interval_ || !context_.swap_interval())
                return;
            if (context_.swap_interval()(interval) || context_.swap_interval()(1))
                interval_ = interval;
        }
    }

    bool wgl_available() {
        return opengl32() != nullptr;
    }

    std::unique_ptr<gl_context> create_wgl_context(bool debug, std::string& error) {
        auto context = std::make_unique<wgl_context>();
        if (!context->init(debug, error))
            return nullptr;
        return context;
    }
}
