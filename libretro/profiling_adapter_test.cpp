#include "core/profile.h"
#include <libretro.h>

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>

extern "C" {
void retro_set_environment(retro_environment_t);
void retro_set_video_refresh(retro_video_refresh_t);
void retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void retro_init();
void retro_deinit();
bool retro_load_game(const retro_game_info*);
void retro_unload_game();
void retro_run();
bool retro_unserialize(const void*, std::size_t);
}

static unsigned av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
static unsigned video_frames = 0;
static std::size_t audio_frames = 0;
static void videoFrame(const void* data, unsigned, unsigned, std::size_t) {
  assert(data != nullptr);
  ++video_frames;
}
static std::size_t audioBatch(const int16_t*, std::size_t frames) {
  audio_frames += frames;
  return frames;
}
static std::string log_lines;
static void logLine(retro_log_level, const char* format, ...) {
  char line[512];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  log_lines += line;
}
static bool environment(unsigned command, void* data) {
  if (command == RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE) {
    *static_cast<unsigned*>(data) = av_mask;
    return true;
  }
  if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
    static_cast<retro_log_callback*>(data)->log = logLine;
    return true;
  }
  return command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT;
}
static void put32(std::vector<unsigned char>& rom, std::size_t at, unsigned value) {
  for (unsigned i = 0; i < 4; ++i) rom[at + i] = value >> (i * 8);
}

int main() {
  // A synthetic cartridge with an ARM self-branch on each CPU. No game data.
  std::vector<unsigned char> rom(0x10000);
  std::memcpy(rom.data(), "ARGON PROFILE", 12);
  std::memcpy(rom.data() + 12, "TEST", 4);
  put32(rom, 0x20, 0x8000);
  put32(rom, 0x24, 0x02000000);
  put32(rom, 0x28, 0x02000000);
  put32(rom, 0x2c, 4);
  put32(rom, 0x30, 0x9000);
  put32(rom, 0x34, 0x03800000);
  put32(rom, 0x38, 0x03800000);
  put32(rom, 0x3c, 4);
  put32(rom, 0x8000, 0xeafffffe);
  put32(rom, 0x9000, 0xeafffffe);
  char path[] = "/tmp/argon-profile-rom-XXXXXX";
  const int fd = mkstemp(path);
  assert(fd >= 0);
  std::FILE* file = fdopen(fd, "wb");
  assert(file);
  assert(std::fwrite(rom.data(), 1, rom.size(), file) == rom.size());
  std::fclose(file);
  retro_game_info game{path, nullptr, 0, nullptr};
  retro_set_environment(environment);
  retro_init();

  setenv("DS_PROFILE", "2", 1);
  unsetenv("ARGON_PERF_LOG");
  assert(retro_load_game(&game));
  retro_run();
  retro_unload_game();
  assert(!ds::prof::enabled && !ds::prof::heavy);
  assert(log_lines.find("ds_profile:") == std::string::npos);

  setenv("ARGON_PERF_LOG", "1", 1);
  log_lines.clear();
  assert(!retro_load_game(nullptr));
  assert(!ds::prof::enabled);
  assert(log_lines.empty());
  assert(retro_load_game(&game));
  assert(ds::prof::enabled && !ds::prof::heavy);
  retro_run();
  retro_run();
  retro_unload_game();
  assert(!ds::prof::enabled);
  assert(log_lines.find("ds_profile: frames=2") != std::string::npos);
  assert(log_lines.find("[profile] cpu arm9") != std::string::npos);
  assert(log_lines.find("ds_profile_jit:") != std::string::npos);
  const std::string first = log_lines;
  retro_unload_game();
  assert(log_lines == first);

  log_lines.clear();
  assert(retro_load_game(&game));
  retro_run();
  const unsigned char invalid_state = 0;
  assert(!retro_unserialize(&invalid_state, 1));
  assert(log_lines.find("ds_video: recovery antialiasing=off") != std::string::npos);
  assert(ds::prof::enabled);
  retro_run();
  retro_unload_game();
  assert(log_lines.find("ds_profile: frames=2") != std::string::npos);
  assert(log_lines.find("ds_profile: frames=4") == std::string::npos);
  assert(!ds::prof::enabled);

  log_lines.clear();
  setenv("ARGON_PERF_LOG", "0", 1);
  assert(retro_load_game(&game));
  retro_run();
  retro_unload_game();
  assert(log_lines.find("ds_profile:") == std::string::npos);
  // Suppressed frames still deliver audio, and recovery never presents stale output.
  retro_set_video_refresh(videoFrame);
  retro_set_audio_sample_batch(audioBatch);
  assert(retro_load_game(&game));
  retro_run();
  assert(video_frames == 1);
  const auto audio_before = audio_frames;
  av_mask = RETRO_AV_ENABLE_AUDIO;
  for (unsigned i = 0; i < 3; ++i) retro_run();
  assert(video_frames == 1 && audio_frames > audio_before);
  av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
  for (unsigned i = 0; i < 6 && video_frames == 1; ++i) retro_run();
  assert(video_frames > 1);
  retro_unload_game();

  setenv("ARGON_PERF_LOG", "1", 1);
  log_lines.clear();
  video_frames = 0;
  assert(retro_load_game(&game));
  av_mask = RETRO_AV_ENABLE_AUDIO;
  for (unsigned i = 0; i < 12; ++i) retro_run();
  retro_unload_game();
  const auto skip_log = log_lines.find("ds_skip:");
  assert(skip_log != std::string::npos);
  const auto accepted = log_lines.find("accepted=", skip_log);
  assert(accepted != std::string::npos);
  assert(std::strtoull(log_lines.c_str() + accepted + 9, nullptr, 10) == 4);
  assert(log_lines.find("refused=0", skip_log) != std::string::npos);

  setenv("ARGON_PERF_LOG", "0", 1);
  video_frames = 0;
  av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
  assert(retro_load_game(&game));
  for (unsigned i = 0; i < 16; ++i) {
    av_mask = (i % 2 == 0) ? RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO : RETRO_AV_ENABLE_AUDIO;
    retro_run();
  }
  assert(video_frames > 1);
  retro_unload_game();
  video_frames = 0;
  av_mask = RETRO_AV_ENABLE_AUDIO;
  assert(retro_load_game(&game));
  for (unsigned i = 0; i < 3; ++i) retro_run();
  // Failed state replacement must clear pending skip/recovery policy.
  assert(!retro_unserialize(nullptr, 0));
  av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
  retro_run();
  assert(video_frames == 1);
  retro_unload_game();
  retro_deinit();
  unlink(path);
  unsetenv("ARGON_PERF_LOG");
  unsetenv("DS_PROFILE");
}
