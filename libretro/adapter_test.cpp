#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>

#include "compositor.h"
#include "input.h"
#include "core/gpu/worker_config.h"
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
std::size_t retro_serialize_size();
bool retro_serialize(void*, std::size_t);
bool retro_unserialize(const void*, std::size_t);
void* retro_get_memory_data(unsigned);
std::size_t retro_get_memory_size(unsigned);
}

static bool smoke_pixel_format_requested;
static bool smoke_pixel_format_accepted;
static bool smoke_accept_pixel_format = true;
static bool smoke_native_accept = false;
static unsigned smoke_native_frames = 0;

static bool smokeEnvironment(unsigned cmd, void* data) {
  if (cmd == 0x20000001u) {
    if (!smoke_native_accept) return false;
    struct Native { std::uint32_t version; const std::uint32_t* top; const std::uint32_t* bottom; };
    const auto* native = static_cast<const Native*>(data);
    assert(native && native->version == 1 && native->top && native->bottom);
    ++smoke_native_frames;
    return true;
  }
  if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
    *static_cast<const char**>(data) = "/tmp";
    return true;
  }
  if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) {
    const auto format = *static_cast<retro_pixel_format*>(data);
    smoke_pixel_format_requested = true;
    smoke_pixel_format_accepted = smoke_accept_pixel_format && format == RETRO_PIXEL_FORMAT_XRGB8888;
    return smoke_pixel_format_accepted;
  }
  return false;
}

static unsigned smoke_video_frames;
static unsigned smoke_video_width;
static unsigned smoke_video_height;
static size_t smoke_video_pitch;
static bool smoke_audio_called;

static void smokeVideo(const void*, unsigned width, unsigned height, size_t pitch) {
  ++smoke_video_frames;
  smoke_video_width = width;
  smoke_video_height = height;
  smoke_video_pitch = pitch;
}
static void smokeAudio(int16_t, int16_t) { smoke_audio_called = true; }
static size_t smokeAudioBatch(const int16_t*, size_t frames) {
  smoke_audio_called = true;
  return frames;
}
static void smokeInputPoll() {}
static int16_t smokeInputState(unsigned, unsigned, unsigned, unsigned) { return 0; }
#endif

int main() {
  using namespace dsperate_adapter;
  using ds::gpu::parse_worker_setting;
  const auto compiled = parse_worker_setting(nullptr, 3, 3);
  assert(compiled.value == 3 && !compiled.overridden && compiled.valid);
  const auto override_zero = parse_worker_setting("0", 3, 3);
  assert(override_zero.value == 0 && override_zero.overridden && override_zero.valid);
  assert(parse_worker_setting("3", 2, 3).value == 3);
  assert(parse_worker_setting("1", 0, 1).value == 1);
  const auto invalid_empty = parse_worker_setting("", 3, 3);
  assert(invalid_empty.value == 3 && invalid_empty.overridden && !invalid_empty.valid);
  assert(!parse_worker_setting("-1", 3, 3).valid);
  assert(!parse_worker_setting("4", 3, 3).valid);
  assert(!parse_worker_setting("2x", 3, 3).valid);
  assert(!parse_worker_setting(" 2", 3, 3).valid);

  const auto bins_default = ds::gpu::parse_raster_bins(nullptr);
  assert(bins_default.value == 8 && !bins_default.overridden && bins_default.valid);
  for (const char* text : {"1", "2", "4", "8", "16", "32"}) {
    const auto bins = ds::gpu::parse_raster_bins(text);
    assert(bins.valid && bins.overridden && bins.value == std::strtoul(text, nullptr, 10));
  }
  for (const char* text : {"0", "33", "-1", "4x", "", " 4", "4294967296"}) {
    const auto bins = ds::gpu::parse_raster_bins(text);
    assert(!bins.valid && bins.overridden && bins.value == 8);
  }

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

  retro_set_environment(smokeEnvironment);
  retro_set_video_refresh(smokeVideo);
  retro_set_audio_sample(smokeAudio);
  retro_set_audio_sample_batch(smokeAudioBatch);
  retro_set_input_poll(smokeInputPoll);
  retro_set_input_state(smokeInputState);
  smoke_pixel_format_requested = false;
  smoke_pixel_format_accepted = false;
  retro_init();
  assert(!smoke_pixel_format_requested);

  const retro_game_info invalid_game{"/tmp/argon-invalid-dsperate-rom.nds", nullptr, 0, nullptr};
  smoke_pixel_format_requested = false;
  smoke_pixel_format_accepted = false;
  assert(!retro_load_game(&invalid_game));
  assert(smoke_pixel_format_requested);
  assert(smoke_pixel_format_accepted);
  smoke_accept_pixel_format = false;
  smoke_pixel_format_requested = false;
  smoke_pixel_format_accepted = false;
  assert(!retro_load_game(&invalid_game));
  assert(smoke_pixel_format_requested);
  assert(!smoke_pixel_format_accepted);
  retro_set_environment(nullptr);
  smoke_pixel_format_requested = false;
  smoke_pixel_format_accepted = false;
  assert(!retro_load_game(&invalid_game));
  assert(!smoke_pixel_format_requested);
  assert(!smoke_pixel_format_accepted);
  retro_set_environment(smokeEnvironment);
  smoke_accept_pixel_format = true;
  retro_unload_game();

  if (const char* test_rom = std::getenv("DSPERATE_TEST_ROM"); test_rom != nullptr && test_rom[0] != '\0') {
    retro_system_av_info av_info{};
    smoke_video_frames = 0;
    smoke_audio_called = false;
    smoke_pixel_format_requested = false;
    smoke_pixel_format_accepted = false;
    const retro_game_info valid_game{test_rom, nullptr, 0, nullptr};
    assert(retro_load_game(&valid_game));
    assert(smoke_pixel_format_requested);
    assert(smoke_pixel_format_accepted);
    retro_get_system_av_info(&av_info);
    assert(av_info.geometry.base_width == 512);
    assert(av_info.geometry.base_height == 384);
    assert(av_info.geometry.max_width == 512);
    assert(av_info.geometry.max_height == 384);
    assert(av_info.geometry.aspect_ratio == 4.0f / 3.0f);
    assert(std::abs(av_info.timing.fps - 59.83) < 0.01);
    assert(av_info.timing.sample_rate == 32768.0);
    retro_run();
    retro_run();
    assert(smoke_video_frames >= 2);
    assert(smoke_video_width == 512);
    assert(smoke_video_height == 384);
    assert(smoke_video_pitch >= 2048);
    assert(smoke_audio_called);
    const auto legacy_count = smoke_video_frames;
    smoke_native_accept = true;
    retro_run();
    assert(smoke_native_frames == 1 && smoke_video_frames == legacy_count);
    smoke_native_accept = false;
    retro_run();
    assert(smoke_video_frames == legacy_count + 1);

    retro_unload_game();
    smoke_accept_pixel_format = false;
    smoke_pixel_format_requested = false;
    smoke_pixel_format_accepted = false;
    assert(retro_load_game(&valid_game));
    assert(smoke_pixel_format_requested);
    assert(!smoke_pixel_format_accepted);
    retro_get_system_av_info(&av_info);
    smoke_video_frames = 0;
    smoke_audio_called = false;
    retro_run();
    assert(smoke_video_frames == 0);
    assert(smoke_audio_called);
    smoke_accept_pixel_format = true;
    retro_unload_game();
    retro_set_environment(nullptr);
    smoke_pixel_format_requested = false;
    smoke_pixel_format_accepted = false;
    assert(retro_load_game(&valid_game));
    assert(!smoke_pixel_format_requested);
    assert(!smoke_pixel_format_accepted);
    retro_get_system_av_info(&av_info);
    smoke_video_frames = 0;
    smoke_audio_called = false;
    retro_run();
    assert(smoke_video_frames == 0);
    assert(smoke_audio_called);
    retro_unload_game();
    retro_set_environment(smokeEnvironment);
    smoke_pixel_format_requested = false;
    smoke_pixel_format_accepted = false;
    assert(retro_load_game(&valid_game));
    assert(smoke_pixel_format_requested);
    assert(smoke_pixel_format_accepted);
    retro_get_system_av_info(&av_info);

    void* memory = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    const std::size_t memory_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    assert(memory != nullptr);
    assert(memory_size != 0);

    const std::size_t state_size = retro_serialize_size();
    assert(state_size != 0);
    std::vector<std::uint8_t> state(state_size);
    assert(retro_serialize(state.data(), state.size()));
    retro_run();
    assert(retro_unserialize(state.data(), state.size()));

    const std::uint8_t invalid_state = 0;
    assert(!retro_unserialize(&invalid_state, sizeof invalid_state));
    smoke_video_frames = 0;
    retro_run();
    assert(smoke_video_frames != 0);
    retro_unload_game();
    assert(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) == nullptr);
    assert(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0);
  }

  retro_deinit();
#endif
}
