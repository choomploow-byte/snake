#pragma once

#include <cstdint>
#include <string>

namespace snake::audio {

std::int64_t loadSound(const std::string& path);
std::int64_t loadMusic(const std::string& path);
void play(std::int64_t resourceId, bool loop = false);
void playMusic(std::int64_t resourceId, bool loop = false);
void setVolume(std::int64_t resourceId, double volume);
void stop(std::int64_t resourceId);
void pause(std::int64_t resourceId);
void resume(std::int64_t resourceId);
void shutdown();
bool isSound(std::int64_t resourceId);
bool isMusic(std::int64_t resourceId);

} // namespace snake::audio
