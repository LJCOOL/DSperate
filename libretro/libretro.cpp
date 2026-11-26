#include "compositor.h"
#include "input.h"

#include "core/input/input_log.h"
#include "core/nds.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>

#include <libretro.h>

namespace {

struct Session {
  std::unique_ptr<ds::NDS> nds;
  std::string rom_path;
  std::string bios9_path;
  std::string bios7_path;
  std::string firmware_path;
  std::array<std::uint32_t, 512 * 384> frame{};
  std::array<ds::s16, 2048 * 2> audio{};
};

std::unique_ptr<Session> session;
retro_environment_t environment_callback = nullptr;
retro_video_refresh_t video_callback = nullptr;
retro_audio_sample_t audio_sample_callback = nullptr;
retro_audio_sample_batch_t audio_batch_callback = nullptr;
retro_input_poll_t input_poll_callback = nullptr;
retro_input_state_t input_state_callback = nullptr;

static constexpr char kName[] = "DSperate";
static constexpr char kVersion[] = "1.0.0";
static constexpr char kExtensions[] = "nds|zip";

std::string existingPath(const std::string& directory, const char* name) {
  if (directory.empty()) return {};

  std::string path = directory;
  if (path.back() != '/') path.push_back('/');
  path += name;

  std::ifstream file(path);
  return file.good() ? path : std::string();
}

bool pathIsReadable(const char* path) {
  std::ifstream file(path);
  return file.good();
}

void clearCallbacks() {
  environment_callback = nullptr;
  video_callback = nullptr;
  audio_sample_callback = nullptr;
  audio_batch_callback = nullptr;
  input_poll_callback = nullptr;
  input_state_callback = nullptr;
}

}

extern "C" {

unsigned retro_api_version() {
  return 1;
}

void retro_set_environment(retro_environment_t callback) {
  environment_callback = callback;
}

void retro_set_video_refresh(retro_video_refresh_t callback) {
  video_callback = callback;
}

void retro_set_audio_sample(retro_audio_sample_t callback) {
  audio_sample_callback = callback;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) {
  audio_batch_callback = callback;
}

void retro_set_input_poll(retro_input_poll_t callback) {
  input_poll_callback = callback;
}

void retro_set_input_state(retro_input_state_t callback) {
  input_state_callback = callback;
}

void retro_init() {}

void retro_deinit() {
  session.reset();
  clearCallbacks();
}

void retro_get_system_info(struct retro_system_info* info) {
  info->library_name = kName;
  info->library_version = kVersion;
  info->valid_extensions = kExtensions;
  info->need_fullpath = true;
  info->block_extract = false;
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
  info->geometry.base_width = 512;
  info->geometry.base_height = 384;
  info->geometry.max_width = 512;
  info->geometry.max_height = 384;
  info->geometry.aspect_ratio = 4.0f / 3.0f;
  info->timing.fps = static_cast<double>(ds::ARM9_CLOCK_HZ) / ds::CYCLES_PER_FRAME;
  info->timing.sample_rate = ds::spu::Spu::SAMPLE_RATE;
}

bool retro_load_game(const struct retro_game_info* game_info) {
  if (game_info == nullptr || game_info->path == nullptr || game_info->path[0] == '\0') return false;
  if (!pathIsReadable(game_info->path)) return false;

  const char* system_directory = nullptr;
  if (environment_callback != nullptr) {
    environment_callback(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_directory);
  }
  const std::string directory = system_directory != nullptr ? system_directory : std::string();

  auto next = std::make_unique<Session>();
  next->nds = std::make_unique<ds::NDS>();
  next->rom_path = game_info->path;
  next->bios9_path = existingPath(directory, "bios9.bin");
  next->bios7_path = existingPath(directory, "bios7.bin");
  next->firmware_path = existingPath(directory, "firmware.bin");

  if (!next->nds->load_bios(next->bios9_path, next->bios7_path, next->firmware_path)) return false;
  if (!next->nds->load_rom(next->rom_path)) return false;
  next->nds->reset();
  next->nds->setup_direct_boot();
  session = std::move(next);
  return true;
}

void retro_unload_game() {
  session.reset();
}

void retro_run() {
  if (session == nullptr || session->nds == nullptr) return;

  if (input_poll_callback != nullptr) input_poll_callback();

  dsperate_adapter::InputSnapshot input{};
  if (input_state_callback != nullptr) {
    for (unsigned id = 0; id <= RETRO_DEVICE_ID_JOYPAD_R2; ++id) {
      if (input_state_callback(0, RETRO_DEVICE_JOYPAD, 0, id) != 0) {
        input.joypad |= static_cast<std::uint16_t>(1u << id);
      }
    }
    input.pointer_x = input_state_callback(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
    input.pointer_y = input_state_callback(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
    input.pointer_pressed = input_state_callback(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) != 0;
  }

  const dsperate_adapter::DsInput translated = dsperate_adapter::translateInput(input);
  ds::input::Frame frame;
  frame.buttons = translated.buttons;
  frame.x = translated.x;
  frame.y = translated.y;
  frame.down = translated.down;
  frame.lid = translated.lid;
  ds::input::apply(*session->nds, frame);
  session->nds->run_frame();

  while (session->nds->spu.available() != 0) {
    const std::size_t frames = session->nds->spu.take(session->audio.data(), 2048);
    if (frames == 0) break;
    if (audio_batch_callback) {
      audio_batch_callback(session->audio.data(), frames);
    } else if (audio_sample_callback) {
      for (std::size_t i = 0; i < frames; ++i) {
        audio_sample_callback(session->audio[i * 2], session->audio[i * 2 + 1]);
      }
    }
  }

  dsperate_adapter::composeFrame(
      session->nds->gpu.framebuffer(0),
      session->nds->gpu.framebuffer(1),
      session->frame.data());
  if (video_callback != nullptr) {
    video_callback(session->frame.data(), 512, 384, 512 * sizeof(std::uint32_t));
  }
}

void retro_set_controller_port_device(unsigned, unsigned) {}

std::size_t retro_serialize_size() {
  return 0;
}

bool retro_serialize(void*, std::size_t) {
  return false;
}

bool retro_unserialize(const void*, std::size_t) {
  return false;
}

void* retro_get_memory_data(unsigned) {
  return nullptr;
}

std::size_t retro_get_memory_size(unsigned) {
  return 0;
}

}
