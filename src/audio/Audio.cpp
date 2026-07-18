#include "audio/Audio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <list>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

namespace snake::audio {

namespace {

std::wstring widen(const std::string& value) {
#ifdef _WIN32
    if (value.empty()) return L"";
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
    if (needed <= 0) return std::wstring(value.begin(), value.end());
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, result.data(), needed);
    if (!result.empty() && result.back() == L'\0') result.pop_back();
    return result;
#else
    return std::wstring(value.begin(), value.end());
#endif
}

std::string narrow(const std::wstring& value) {
#ifdef _WIN32
    if (value.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return "Windows audio error";
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), needed, nullptr, nullptr);
    if (!result.empty() && result.back() == '\0') result.pop_back();
    return result;
#else
    return std::string(value.begin(), value.end());
#endif
}

#ifdef _WIN32
struct SoundResource {
    WAVEFORMATEX format{};
    std::vector<unsigned char> samples;
    double volume = 1.0;
};

struct MusicResource {
    std::wstring alias;
    double volume = 1.0;
};

struct Playback {
    std::int64_t resourceId = 0;
    HWAVEOUT device = nullptr;
    WAVEHDR header{};
    std::vector<unsigned char> samples;
};

struct State {
    std::map<std::int64_t, SoundResource> sounds;
    std::map<std::int64_t, MusicResource> music;
    std::map<std::string, std::int64_t> soundCache;
    std::map<std::string, std::int64_t> musicCache;
    std::list<Playback> playbacks;
    std::int64_t nextSoundId = 1;
    std::int64_t nextMusicId = 1000000;
};

State& state() {
    static State value;
    return value;
}

std::uint16_t read16(const std::vector<unsigned char>& bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

std::uint32_t read32(const std::vector<unsigned char>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

SoundResource decodeWave(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Could not open WAV sound '" + path + "'.");
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        throw std::runtime_error("Sound '" + path + "' is not a valid RIFF/WAVE file.");
    }
    SoundResource result;
    bool foundFormat = false;
    bool foundData = false;
    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const std::string chunk(reinterpret_cast<const char*>(bytes.data() + offset), 4);
        const std::uint32_t size = read32(bytes, offset + 4);
        const std::size_t dataOffset = offset + 8;
        if (dataOffset + size > bytes.size()) throw std::runtime_error("WAV sound '" + path + "' contains a truncated chunk.");
        if (chunk == "fmt ") {
            if (size < 16) throw std::runtime_error("WAV sound '" + path + "' has an invalid format chunk.");
            result.format.wFormatTag = read16(bytes, dataOffset);
            result.format.nChannels = read16(bytes, dataOffset + 2);
            result.format.nSamplesPerSec = read32(bytes, dataOffset + 4);
            result.format.nAvgBytesPerSec = read32(bytes, dataOffset + 8);
            result.format.nBlockAlign = read16(bytes, dataOffset + 12);
            result.format.wBitsPerSample = read16(bytes, dataOffset + 14);
            result.format.cbSize = 0;
            if (result.format.wFormatTag != WAVE_FORMAT_PCM ||
                (result.format.wBitsPerSample != 8 && result.format.wBitsPerSample != 16)) {
                throw std::runtime_error("WAV sound '" + path + "' must use 8-bit or 16-bit PCM samples.");
            }
            foundFormat = true;
        } else if (chunk == "data") {
            result.samples.assign(bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset),
                                  bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset + size));
            foundData = true;
        }
        offset = dataOffset + size + (size & 1u);
    }
    if (!foundFormat || !foundData || result.samples.empty()) {
        throw std::runtime_error("WAV sound '" + path + "' is missing its format or sample data.");
    }
    return result;
}

void applyVolume(std::vector<unsigned char>& samples, const WAVEFORMATEX& format, double volume) {
    if (volume >= 0.9999) return;
    if (format.wBitsPerSample == 8) {
        for (auto& sample : samples) {
            const int centered = static_cast<int>(sample) - 128;
            sample = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(centered * volume)) + 128, 0, 255));
        }
    } else {
        for (std::size_t offset = 0; offset + 1 < samples.size(); offset += 2) {
            std::int16_t sample = 0;
            std::memcpy(&sample, samples.data() + offset, sizeof(sample));
            sample = static_cast<std::int16_t>(std::clamp<long long>(std::llround(sample * volume), -32768ll, 32767ll));
            std::memcpy(samples.data() + offset, &sample, sizeof(sample));
        }
    }
}

void cleanupFinished() {
    auto& s = state();
    for (auto it = s.playbacks.begin(); it != s.playbacks.end();) {
        if ((it->header.dwFlags & WHDR_DONE) == 0) {
            ++it;
            continue;
        }
        waveOutUnprepareHeader(it->device, &it->header, sizeof(WAVEHDR));
        waveOutClose(it->device);
        it = s.playbacks.erase(it);
    }
}

void sendMci(const std::wstring& command, const std::string& context) {
    const MCIERROR error = mciSendStringW(command.c_str(), nullptr, 0, nullptr);
    if (error == 0) return;
    wchar_t message[256]{};
    mciGetErrorStringW(error, message, static_cast<UINT>(std::size(message)));
    const std::wstring detail(message);
    throw std::runtime_error(context + ": " + narrow(detail));
}
#endif

} // namespace

std::int64_t loadSound(const std::string& path) {
#ifdef _WIN32
    auto& s = state();
    const auto cached = s.soundCache.find(path);
    if (cached != s.soundCache.end()) return cached->second;
    SoundResource resource = decodeWave(path);
    const std::int64_t id = s.nextSoundId++;
    s.sounds.emplace(id, std::move(resource));
    s.soundCache[path] = id;
    return id;
#else
    (void)path;
    throw std::runtime_error("Audio playback is only available on Windows.");
#endif
}

std::int64_t loadMusic(const std::string& path) {
#ifdef _WIN32
    auto& s = state();
    const auto cached = s.musicCache.find(path);
    if (cached != s.musicCache.end()) return cached->second;
    const auto extension = std::filesystem::path(path).extension().string();
    if (extension != ".mp3" && extension != ".MP3") {
        throw std::runtime_error("Streamed music currently supports MP3 files.");
    }
    const std::int64_t id = s.nextMusicId++;
    const std::wstring alias = L"snake_music_" + std::to_wstring(id);
    sendMci(L"open \"" + widen(path) + L"\" type mpegvideo alias " + alias, "Could not open music");
    s.music[id] = MusicResource{alias, 1.0};
    s.musicCache[path] = id;
    return id;
#else
    (void)path;
    throw std::runtime_error("Audio playback is only available on Windows.");
#endif
}

void play(std::int64_t resourceId, bool loop) {
#ifdef _WIN32
    cleanupFinished();
    auto& s = state();
    const auto found = s.sounds.find(resourceId);
    if (found == s.sounds.end()) throw std::runtime_error("Unknown sound resource.");
    s.playbacks.emplace_back();
    auto& playback = s.playbacks.back();
    playback.resourceId = resourceId;
    playback.samples = found->second.samples;
    applyVolume(playback.samples, found->second.format, found->second.volume);
    MMRESULT result = waveOutOpen(&playback.device, WAVE_MAPPER, &found->second.format, 0, 0, CALLBACK_NULL);
    if (result != MMSYSERR_NOERROR) {
        s.playbacks.pop_back();
        throw std::runtime_error("Windows could not open an audio output device.");
    }
    playback.header.lpData = reinterpret_cast<LPSTR>(playback.samples.data());
    playback.header.dwBufferLength = static_cast<DWORD>(playback.samples.size());
    if (loop) {
        playback.header.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
        playback.header.dwLoops = 0xFFFFFFFFu;
    }
    waveOutPrepareHeader(playback.device, &playback.header, sizeof(WAVEHDR));
    if (waveOutWrite(playback.device, &playback.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(playback.device, &playback.header, sizeof(WAVEHDR));
        waveOutClose(playback.device);
        s.playbacks.pop_back();
        throw std::runtime_error("Windows could not play the sound.");
    }
#else
    (void)resourceId; (void)loop;
#endif
}

void playMusic(std::int64_t resourceId, bool loop) {
#ifdef _WIN32
    auto& s = state();
    const auto found = s.music.find(resourceId);
    if (found == s.music.end()) throw std::runtime_error("Unknown music resource.");
    sendMci(L"seek " + found->second.alias + L" to start", "Could not rewind music");
    sendMci(L"play " + found->second.alias + (loop ? L" repeat" : L""), "Could not play music");
#else
    (void)resourceId; (void)loop;
#endif
}

void setVolume(std::int64_t resourceId, double volume) {
#ifdef _WIN32
    auto& s = state();
    if (auto sound = s.sounds.find(resourceId); sound != s.sounds.end()) {
        sound->second.volume = volume;
        return;
    }
    if (auto music = s.music.find(resourceId); music != s.music.end()) {
        music->second.volume = volume;
        sendMci(L"setaudio " + music->second.alias + L" volume to " + std::to_wstring(static_cast<int>(volume * 1000.0)),
                "Could not set music volume");
        return;
    }
    throw std::runtime_error("Unknown audio resource.");
#else
    (void)resourceId; (void)volume;
#endif
}

void stop(std::int64_t resourceId) {
#ifdef _WIN32
    auto& s = state();
    if (auto music = s.music.find(resourceId); music != s.music.end()) {
        sendMci(L"stop " + music->second.alias, "Could not stop music");
        return;
    }
    for (auto it = s.playbacks.begin(); it != s.playbacks.end();) {
        if (it->resourceId != resourceId) { ++it; continue; }
        waveOutReset(it->device);
        waveOutUnprepareHeader(it->device, &it->header, sizeof(WAVEHDR));
        waveOutClose(it->device);
        it = s.playbacks.erase(it);
    }
#else
    (void)resourceId;
#endif
}

void pause(std::int64_t resourceId) {
#ifdef _WIN32
    auto& s = state();
    if (auto music = s.music.find(resourceId); music != s.music.end()) {
        sendMci(L"pause " + music->second.alias, "Could not pause music");
        return;
    }
    for (auto& playback : s.playbacks) if (playback.resourceId == resourceId) waveOutPause(playback.device);
#else
    (void)resourceId;
#endif
}

void resume(std::int64_t resourceId) {
#ifdef _WIN32
    auto& s = state();
    if (auto music = s.music.find(resourceId); music != s.music.end()) {
        sendMci(L"resume " + music->second.alias, "Could not resume music");
        return;
    }
    for (auto& playback : s.playbacks) if (playback.resourceId == resourceId) waveOutRestart(playback.device);
#else
    (void)resourceId;
#endif
}

void shutdown() {
#ifdef _WIN32
    auto& s = state();
    for (auto& playback : s.playbacks) {
        waveOutReset(playback.device);
        waveOutUnprepareHeader(playback.device, &playback.header, sizeof(WAVEHDR));
        waveOutClose(playback.device);
    }
    s.playbacks.clear();
    for (const auto& [id, music] : s.music) {
        (void)id;
        mciSendStringW((L"close " + music.alias).c_str(), nullptr, 0, nullptr);
    }
    s.sounds.clear();
    s.music.clear();
    s.soundCache.clear();
    s.musicCache.clear();
#endif
}

bool isSound(std::int64_t resourceId) {
#ifdef _WIN32
    return state().sounds.contains(resourceId);
#else
    (void)resourceId;
    return false;
#endif
}

bool isMusic(std::int64_t resourceId) {
#ifdef _WIN32
    return state().music.contains(resourceId);
#else
    (void)resourceId;
    return false;
#endif
}

} // namespace snake::audio
