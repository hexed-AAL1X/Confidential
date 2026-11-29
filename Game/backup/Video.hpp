#pragma once

#include <SDL3/SDL.h>
#include <string>

class VideoPlayer {
public:
    VideoPlayer() = default;
    ~VideoPlayer();

    VideoPlayer(const VideoPlayer &) = delete;
    VideoPlayer &operator=(const VideoPlayer &) = delete;

    bool open(SDL_Renderer *renderer, const std::string &path);
    void update();
    void render(SDL_Renderer *renderer);
    void close();

    bool isPlaying() const;
    bool isFinished() const;

private:
    struct Impl;
    Impl *impl_ = nullptr;
};