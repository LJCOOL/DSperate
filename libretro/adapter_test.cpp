#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "compositor.h"
#include "input.h"
#include <libretro.h>

#ifndef DSPERATE_TRANSLATORS_ONLY
extern "C" {
unsigned retro_api_version();
void retro_set_environment(retro_environment_t);
void retro_set_video_refresh(retro_video_refresh_t);
void retro_set_audio_sample(retro_audio_sample_t);
void retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void retro_set_input_poll(retro_input_poll_t);
void retro_set_input_state(retro_input_state_t);
void retro_init();
void retro_deinit();
void retro_get_system_info(struct retro_system_info*);
void retro_get_system_av_info(struct retro_system_av_info*);
bool retro_load_game(const struct retro_game_info*);
void retro_unload_game();
void retro_run();
}

static bool smokeEnvironment(unsigned cmd, void* data) {
  if (cmd != RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) return false;
  *static_cast<const char**>(data) = "/tmp";
  return true;
}

static void smokeVideo(const void*, unsigned, unsigned, size_t) {}
static void smokeAudio(int16_t, int16_t) {}
static size_t smokeAudioBatch(const int16_t*, size_t frames) { return frames; }
static void smokeInputPoll() {}
static int16_t smokeInputState(unsigned, unsigned, unsigned, unsigned) { return 0; }
#endif

int main() {
  using namespace dsperate_adapter;

  std::array<std::uint32_t, kScreenWidth * kScreenHeight> top{};
  std::array<std::uint32_t, kScreenWidth * kScreenHeight> bottom{};
  std::array<std::uint32_t, kOutputWidth * kOutputHeight> output;
  top[0] = 0xFF112233;
  top[191 * 256] = 0xFF445566;
  top[1] = 0x00112233;
  bottom[0] = 0xFF778899;
  bottom[191 * 256 + 255] = 0xFF778899;
  composeFrame(top.data(), bottom.data(), output.data());
  assert(output[0] == 0xFF112233);
  assert(output[1] == 0xFF112233);
  assert(output[512] == 0xFF112233);
  assert(output[382 * 512] == 0xFF445566);
  assert(output[2] == 0xFF112233);
  assert(output[192 * 512 + 256] == 0xFF778899);
  assert(output[383 * 512 + 511] == 0xFF778899);
  assert(pointerCoordinate(-0x7fff, 255) == 0);
  assert(pointerCoordinate(0x7fff, 255) == 255);
  assert(pointerCoordinate(-0x7fff, 191) == 0);
  assert(pointerCoordinate(0x7fff, 191) == 191);
  assert(pointerCoordinate(-0x8000, 255) == 0);

  const std::uint16_t joypad =
      (1u << 8) | (1u << 3) | (1u << 10) | (1u << 13);
  const DsInput translated = translateInput({joypad, 0, 0x7fff, true});
  assert(translated.buttons == ((1u << 0) | (1u << 3) | (1u << 9)));
  assert(translated.x == 127);
  assert(translated.y == 191);
  assert(translated.down);
  assert(!translated.lid);

#ifndef DSPERATE_TRANSLATORS_ONLY
  assert(retro_api_version() == 1);

  retro_system_info system_info{};
  retro_get_system_info(&system_info);
  assert(std::strcmp(system_info.library_name, "DSperate") == 0);
  assert(std::strcmp(system_info.library_version, "1.0.0") == 0);
  assert(std::strcmp(system_info.valid_extensions, "nds|zip") == 0);
  assert(system_info.need_fullpath);
  assert(!system_info.block_extract);

  retro_system_av_info av_info{};
  retro_get_system_av_info(&av_info);
  assert(av_info.geometry.base_width == 512);
  assert(av_info.geometry.base_height == 384);
  assert(av_info.geometry.max_width == 512);
  assert(av_info.geometry.max_height == 384);
  assert(av_info.geometry.aspect_ratio == 4.0f / 3.0f);
  assert(std::abs(av_info.timing.fps - 59.83) < 0.01);
  assert(av_info.timing.sample_rate == 32768.0);

  retro_set_environment(smokeEnvironment);
  retro_set_video_refresh(smokeVideo);
  retro_set_audio_sample(smokeAudio);
  retro_set_audio_sample_batch(smokeAudioBatch);
  retro_set_input_poll(smokeInputPoll);
  retro_set_input_state(smokeInputState);
  retro_init();

  const retro_game_info invalid_game{"/tmp/argon-invalid-dsperate-rom.nds", nullptr, 0, nullptr};
  assert(!retro_load_game(&invalid_game));
  retro_unload_game();
  retro_deinit();
#endif
}
