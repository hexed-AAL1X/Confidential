#include "Video.hpp"
#include <SDL3/SDL.h>
#include <vlc/vlc.h>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

struct VideoFrameBuffer {
    std::mutex mtx;
    int width = 0;
    int height = 0;
    bool updated = false;
    std::vector<uint8_t> rgba;
};

struct VideoPlayer::Impl {
    libvlc_instance_t *vlc = nullptr;
    libvlc_media_player_t *mp = nullptr;
    SDL_Texture *tex = nullptr;
    int tex_w = 0;
    int tex_h = 0;
    bool finished = false;
    VideoFrameBuffer fb;
};

namespace {

unsigned vlc_setup(void **opaque, char *chroma, unsigned *width, unsigned *height,
                   unsigned *pitches, unsigned *lines) {
    auto *fb = static_cast<VideoFrameBuffer *>(*opaque);
    std::memcpy(chroma, "RV32", 4);
    *pitches = (*width) * 4;
    *lines = *height;

    std::lock_guard<std::mutex> lock(fb->mtx);
    fb->width = static_cast<int>(*width);
    fb->height = static_cast<int>(*height);
    fb->rgba.resize(static_cast<size_t>(*pitches) * (*lines), 0);
    return 1;
}

void *vlc_lock(void *opaque, void **planes) {
    auto *fb = static_cast<VideoFrameBuffer *>(opaque);
    fb->mtx.lock();
    planes[0] = fb->rgba.data();
    return nullptr;
}

void vlc_unlock(void *opaque, void *, void *const *) {
    auto *fb = static_cast<VideoFrameBuffer *>(opaque);
    fb->updated = true;
    fb->mtx.unlock();
}

} // namespace

VideoPlayer::~VideoPlayer() {
    close();
}

bool VideoPlayer::open(SDL_Renderer *renderer, const std::string &path) {
    close();
    if (!renderer || path.empty()) return false;

    auto *impl = new Impl();
    impl->vlc = libvlc_new(0, nullptr);
    if (!impl->vlc) {
        delete impl;
        return false;
    }

    libvlc_media_t *media = libvlc_media_new_path(impl->vlc, path.c_str());
    if (!media) {
        libvlc_release(impl->vlc);
        delete impl;
        return false;
    }

    impl->mp = libvlc_media_player_new_from_media(media);
    libvlc_media_release(media);
    if (!impl->mp) {
        libvlc_release(impl->vlc);
        delete impl;
        return false;
    }

    libvlc_video_set_format_callbacks(impl->mp, vlc_setup, nullptr);
    libvlc_video_set_callbacks(impl->mp, vlc_lock, vlc_unlock, nullptr, &impl->fb);

    if (libvlc_media_player_play(impl->mp) != 0) {
        libvlc_media_player_release(impl->mp);
        libvlc_release(impl->vlc);
        delete impl;
        return false;
    }

    impl_ = impl;
    return true;
}

void VideoPlayer::update() {
    if (!impl_ || !impl_->mp) return;

    libvlc_state_t state = libvlc_media_player_get_state(impl_->mp);
    if (state == libvlc_Ended || state == libvlc_Error) {
        impl_->finished = true;
    }
}

void VideoPlayer::render(SDL_Renderer *renderer) {
    if (!impl_ || !renderer) return;

    std::lock_guard<std::mutex> lock(impl_->fb.mtx);
    if (impl_->fb.updated && impl_->fb.width > 0 && impl_->fb.height > 0) {
        if (!impl_->tex || impl_->tex_w != impl_->fb.width || impl_->tex_h != impl_->fb.height) {
            if (impl_->tex) SDL_DestroyTexture(impl_->tex);
            impl_->tex_w = impl_->fb.width;
            impl_->tex_h = impl_->fb.height;
            impl_->tex = SDL_CreateTexture(
                renderer,
                SDL_PIXELFORMAT_ARGB8888,
                SDL_TEXTUREACCESS_STREAMING,
                impl_->tex_w,
                impl_->tex_h
            );
        }
        if (impl_->tex) {
            SDL_UpdateTexture(impl_->tex, nullptr, impl_->fb.rgba.data(), impl_->tex_w * 4);
        }
        impl_->fb.updated = false;
    }

    if (impl_->tex) {
        SDL_RenderTexture(renderer, impl_->tex, nullptr, nullptr);
    }
}

void VideoPlayer::close() {
    if (!impl_) return;

    if (impl_->mp) {
        libvlc_media_player_stop(impl_->mp);
        libvlc_media_player_release(impl_->mp);
        impl_->mp = nullptr;
    }
    if (impl_->vlc) {
        libvlc_release(impl_->vlc);
        impl_->vlc = nullptr;
    }
    if (impl_->tex) {
        SDL_DestroyTexture(impl_->tex);
        impl_->tex = nullptr;
    }

    delete impl_;
    impl_ = nullptr;
}

bool VideoPlayer::isPlaying() const {
    if (!impl_ || !impl_->mp || impl_->finished) return false;
    libvlc_state_t state = libvlc_media_player_get_state(impl_->mp);
    return state == libvlc_Playing || state == libvlc_Buffering;
}

bool VideoPlayer::isFinished() const {
    return !impl_ || impl_->finished;
}