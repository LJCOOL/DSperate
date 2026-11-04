#include "compositor.h"
#include "input.h"
#include "jit_lifecycle.h"
#include "profiling.h"
#include "frame_skip.h"

#include "core/input/input_log.h"
#include "core/nds.h"
#include "core/state/state.h"
#include "core/gpu/worker_config.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <libretro.h>

namespace {

struct Session {
  dsperate_adapter::JitNdsOwner nds;
  std::string rom_path;
  std::string bios9_path;
  std::string bios7_path;
  std::string firmware_path;
  std::array<std::uint32_t, 512 * 384> frame{};
  std::array<ds::s16, 2048 * 2> audio{};
  dsperate_adapter::ProfileSession profile;
  bool perf_log = false;
  bool benchmark_enabled = false;
  bool benchmark_complete = false;
  dsperate_adapter::JitBenchmarkWindow benchmark_window;
  dsperate_adapter::JitEntryCounts benchmark_baseline{};
  // State built by retro_serialize_size, reused by the following retro_serialize.
  std::vector<std::uint8_t> state_cache;
  bool state_cache_valid = false;
  std::size_t state_size_hint = 0;
};

std::unique_ptr<Session> session;
retro_environment_t environment_callback = nullptr;
retro_video_refresh_t video_callback = nullptr;
retro_audio_sample_t audio_sample_callback = nullptr;
retro_audio_sample_batch_t audio_batch_callback = nullptr;
retro_input_poll_t input_poll_callback = nullptr;
retro_input_state_t input_state_callback = nullptr;
retro_log_printf_t log_callback = nullptr;
bool xrgb8888_accepted = false;

void logInfo(const char* message) noexcept;

void quiesceProfileWorkers() {
  session->nds->gpu.quiesce();
  session->nds->gpu3d.sync_raster();
}

void reportProfile() noexcept {
  if (session == nullptr || !session->profile.active()) return;
  try {
    if (session->nds) quiesceProfileWorkers();
  } catch (...) {
    logInfo("ds_profile: could not quiesce rendering workers");
    // Destruction joins the workers before any later profiler reset.
    session->profile.pause();
    return;
  }
  std::FILE* output = log_callback != nullptr ? std::tmpfile() : nullptr;
  session->profile.finish(output != nullptr ? output : stderr);
  if (output == nullptr) return;
  std::rewind(output);
  char line[384];
  while (std::fgets(line, sizeof(line), output) != nullptr) {
    const std::size_t length = std::strlen(line);
    if (length != 0 && line[length - 1] == '\n') line[length - 1] = '\0';
    logInfo(line);
  }
  std::fclose(output);
}

void destroySession() noexcept {
  reportProfile();
  if (session != nullptr && session->perf_log) {
    const auto stats = dsperate_adapter::frameSkipStats();
    char line[192];
    std::snprintf(line, sizeof(line),
        "ds_skip: requested=%llu accepted=%llu refused=%llu recovery_withheld=%llu",
        stats.requested, stats.accepted, stats.refused, stats.recovery_withheld);
    logInfo(line);
    // Peak and current resident memory show how close a session ran to the device limit.
    if (std::FILE* status = std::fopen("/proc/self/status", "r")) {
      char row[128];
      while (std::fgets(row, sizeof(row), status) != nullptr) {
        if (std::strncmp(row, "VmHWM:", 6) != 0 && std::strncmp(row, "VmRSS:", 6) != 0) continue;
        row[std::strcspn(row, "\n")] = '\0';
        std::snprintf(line, sizeof(line), "ds_memory: %s", row);
        logInfo(line);
      }
      std::fclose(status);
    }
  }
  if (session != nullptr && session->benchmark_complete) {
    const dsperate_adapter::JitEntryCounts delta =
        dsperate_adapter::jitEntryCounts() - session->benchmark_baseline;
    char line[160];
    std::snprintf(
        line,
        sizeof(line),
        "ds_bench_jit: arm9_entries=%llu arm7_entries=%llu",
        static_cast<unsigned long long>(delta.arm9),
        static_cast<unsigned long long>(delta.arm7));
    logInfo(line);
  }
  session.reset();
}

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

void logError(const char* message) noexcept {
  if (log_callback == nullptr) return;
  try {
    log_callback(RETRO_LOG_ERROR, "%s\n", message != nullptr ? message : "unknown DSperate error");
  } catch (...) {
  }
}

void logInfo(const char* message) noexcept {
  if (log_callback == nullptr) return;
  try {
    log_callback(RETRO_LOG_INFO, "%s\n", message != nullptr ? message : "");
  } catch (...) {
  }
}

void logStartupPolicy() noexcept {
  if (session == nullptr) return;

  const ds::gpu::WorkerConfig& workers = ds::gpu::worker_config();
  const bool jit_on = session->nds.jitAttached();
  const bool invalid_override =
      (workers.r3d_threads.overridden && !workers.r3d_threads.valid) ||
      (workers.thread_2d.overridden && !workers.thread_2d.valid);
  char line[320];
  std::snprintf(
      line,
      sizeof(line),
      "ds_jit: ARM9=%s ARM7=%s r3d_threads=%u override=%s valid=%s 2d_thread=%u override=%s valid=%s invalid_override=%s",
      jit_on ? "on" : "off",
      jit_on ? "on" : "off",
      workers.r3d_threads.value,
      workers.r3d_threads.overridden ? "yes" : "no",
      workers.r3d_threads.valid ? "yes" : "no",
      workers.thread_2d.value,
      workers.thread_2d.overridden ? "yes" : "no",
      workers.thread_2d.valid ? "yes" : "no",
      invalid_override ? "yes" : "no");
  logInfo(line);
  std::snprintf(line, sizeof(line), "ds_raster: bins=%u override=%s valid=%s",
                std::max(workers.r3d_bins.value, workers.r3d_threads.value),
                workers.r3d_bins.overridden ? "yes" : "no",
                workers.r3d_bins.valid ? "yes" : "no");
  logInfo(line);
}

void updateBenchmarkWindow() noexcept {
  if (session == nullptr || !session->benchmark_enabled) return;

  switch (session->benchmark_window.recordFrame()) {
    case dsperate_adapter::BenchmarkWindowEvent::none:
      break;
    case dsperate_adapter::BenchmarkWindowEvent::warmup_complete:
      session->benchmark_baseline = dsperate_adapter::jitEntryCounts();
      break;
    case dsperate_adapter::BenchmarkWindowEvent::complete:
      session->benchmark_complete = true;
      break;
  }
}

bool serializeState(std::vector<std::uint8_t>& bytes) {
  bytes.clear();
  if (session == nullptr || !session->nds || session->nds->cart == nullptr) return false;

  ds::state::Writer writer;
  // Reserving the expected size avoids the vector's doubling copies.
  if (session->state_size_hint != 0) writer.data().reserve(session->state_size_hint + (64u << 10));
  std::string error;
  if (!session->nds->save_state(writer, error)) {
    logError(error.c_str());
    return false;
  }
  bytes = std::move(writer.data());
  session->state_size_hint = bytes.size();
  return true;
}

void dropStateCache() noexcept {
  if (session == nullptr) return;
  session->state_cache_valid = false;
  std::vector<std::uint8_t>().swap(session->state_cache);
}

bool rebuildSession(const std::vector<std::uint8_t>& saved_sram, std::string& error) {
  if (session == nullptr) return false;
  if (session->profile.active()) {
    quiesceProfileWorkers();
    session->profile.pause();
  }
  session->nds.reset();

  try {
    auto replacement = std::make_unique<ds::NDS>();
    if (!replacement->load_bios(session->bios9_path, session->bios7_path, session->firmware_path, {}, &error)) {
      return false;
    }
    if (!replacement->load_rom(session->rom_path)) {
      error = "failed to reload ROM";
      return false;
    }
    replacement->reset();
    replacement->setup_direct_boot();
    replacement->gpu3d.renderer().set_aa(false);
    if (replacement->cart == nullptr) {
      error = "reloaded ROM has no cartridge";
      return false;
    }

    auto& replacement_sram = replacement->cart->sram();
    const std::size_t copy_size = std::min(saved_sram.size(), replacement_sram.size());
    std::copy_n(saved_sram.begin(), copy_size, replacement_sram.begin());
    if (!session->nds.publish(std::move(replacement), error)) return false;
    logInfo(session->nds->gpu3d.renderer().aa() ? "ds_video: recovery antialiasing=on" : "ds_video: recovery antialiasing=off");
    dsperate_adapter::resetFrameSkip();
    session->profile.resume();
    return true;
  } catch (const std::exception& exception) {
    error = exception.what();
    return false;
  } catch (...) {
    error = "unknown failure while rebuilding DSperate";
    return false;
  }
}

void clearCallbacks() {
  environment_callback = nullptr;
  video_callback = nullptr;
  audio_sample_callback = nullptr;
  audio_batch_callback = nullptr;
  input_poll_callback = nullptr;
  input_state_callback = nullptr;
  log_callback = nullptr;
  xrgb8888_accepted = false;
}

}

extern "C" {

unsigned retro_api_version() {
  try {
    return 1;
  } catch (const std::exception& exception) {
    logError(exception.what());
    return 1;
  } catch (...) {
    logError("unknown failure while querying DSperate API version");
    return 1;
  }
}

void retro_set_environment(retro_environment_t callback) {
  try {
    environment_callback = callback;
    log_callback = nullptr;
    xrgb8888_accepted = false;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate environment callback");
  }
}

void retro_set_video_refresh(retro_video_refresh_t callback) {
  try {
    video_callback = callback;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate video callback");
  }
}

void retro_set_audio_sample(retro_audio_sample_t callback) {
  try {
    audio_sample_callback = callback;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate audio callback");
  }
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) {
  try {
    audio_batch_callback = callback;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate audio batch callback");
  }
}

void retro_set_input_poll(retro_input_poll_t callback) {
  try {
    input_poll_callback = callback;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate input poll callback");
  }
}

void retro_set_input_state(retro_input_state_t callback) {
  try {
    input_state_callback = callback;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate input state callback");
  }
}

void retro_init() {
  try {
    log_callback = nullptr;
    xrgb8888_accepted = false;
    if (environment_callback != nullptr) {
      retro_log_callback callbacks{};
      if (environment_callback(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &callbacks)) {
        log_callback = callbacks.log;
      }
    }
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while initializing DSperate");
  }
}

void retro_deinit() {
  try {
    destroySession();
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while deinitializing DSperate");
  }
  clearCallbacks();
}

void retro_get_system_info(struct retro_system_info* info) {
  try {
    info->library_name = kName;
    info->library_version = kVersion;
    info->valid_extensions = kExtensions;
    info->need_fullpath = true;
    info->block_extract = false;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while querying DSperate system info");
  }
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
  try {
    info->geometry.base_width = 512;
    info->geometry.base_height = 384;
    info->geometry.max_width = 512;
    info->geometry.max_height = 384;
    info->geometry.aspect_ratio = 4.0f / 3.0f;
    info->timing.fps = static_cast<double>(ds::ARM9_CLOCK_HZ) / ds::CYCLES_PER_FRAME;
    info->timing.sample_rate = ds::spu::Spu::SAMPLE_RATE;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while querying DSperate AV info");
  }
}

bool retro_load_game(const struct retro_game_info* game_info) {
  try {
    xrgb8888_accepted = false;
    if (environment_callback != nullptr) {
      retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
      xrgb8888_accepted = environment_callback(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
    }
    if (game_info == nullptr || game_info->path == nullptr || game_info->path[0] == '\0') return false;
    if (!pathIsReadable(game_info->path)) return false;

    const char* system_directory = nullptr;
    if (environment_callback != nullptr) {
      environment_callback(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_directory);
    }
    const std::string directory = system_directory != nullptr ? system_directory : std::string();

    auto next = std::make_unique<Session>();
    auto candidate = std::make_unique<ds::NDS>();
    next->benchmark_enabled = [] {
      const char* value = std::getenv("ARGON_DS_BENCHMARK");
      return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    next->rom_path = game_info->path;
    next->bios9_path = existingPath(directory, "bios9.bin");
    next->bios7_path = existingPath(directory, "bios7.bin");
    next->firmware_path = existingPath(directory, "firmware.bin");

    if (!candidate->load_bios(next->bios9_path, next->bios7_path, next->firmware_path)) return false;
    if (!candidate->load_rom(next->rom_path)) return false;
    candidate->reset();
    candidate->setup_direct_boot();
    candidate->gpu3d.renderer().set_aa(false);
    destroySession();
    std::string error;
    if (!next->nds.publish(std::move(candidate), error)) {
      logError(error.c_str());
      return false;
    }
    session = std::move(next);
    dsperate_adapter::resetFrameSkip();
    const char* perf_log = std::getenv("ARGON_PERF_LOG");
    session->perf_log = perf_log != nullptr && std::strcmp(perf_log, "1") == 0;
    session->profile.start(perf_log);
    if (session->profile.active()) logInfo("ds_profile: enabled by ARGON_PERF_LOG=1");
    logStartupPolicy();
    logInfo("ds_video: 3D antialiasing=off");
    return true;
  } catch (const std::exception& exception) {
    logError(exception.what());
    return false;
  } catch (...) {
    logError("unknown failure while loading DSperate game");
    return false;
  }
}

void retro_unload_game() {
  try {
    destroySession();
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while unloading DSperate game");
  }
}

void retro_run() {
  try {
    if (session == nullptr || !session->nds) return;
    if (session->state_cache_valid) dropStateCache();

    unsigned av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
    if (environment_callback == nullptr ||
        !environment_callback(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &av_mask)) {
      av_mask = RETRO_AV_ENABLE_VIDEO | RETRO_AV_ENABLE_AUDIO;
    }
    const bool video_enabled = session->benchmark_enabled || (av_mask & RETRO_AV_ENABLE_VIDEO) != 0;
    // The latch describes the frame about to run, not the framebuffer just completed.
    const bool skipped_current_frame = session->nds->gpu.will_skip_frame();
    const auto skip = dsperate_adapter::advance(video_enabled,
        session->nds->gpu.display_phase_period(), skipped_current_frame);
    session->nds->gpu.set_frame_skip(skip.request_next_frame_skip);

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
    ds::input::apply(*session->nds.get(), frame);
    const bool profiling = session->profile.active();
    const auto frame_start = profiling ? std::chrono::steady_clock::now()
                                      : std::chrono::steady_clock::time_point{};
    if (profiling) session->profile.frameStart();
    session->nds->run_frame();
    if (profiling) {
      // No worker join here: it would draw the next 3D frame on this thread.
      // Worker totals are approximate until the final report.
      const double ms = std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - frame_start).count();
      session->profile.frameComplete(ms);
    }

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

    if (video_enabled && skip.present_current_frame && video_callback != nullptr && xrgb8888_accepted) {
      // Argon may consume native screens synchronously. Other hosts and
      // unsupported presentation modes retain the standard video callback.
      struct NativeFrame { std::uint32_t version; const std::uint32_t* top; const std::uint32_t* bottom; };
      NativeFrame native{1, session->nds->gpu.framebuffer(0), session->nds->gpu.framebuffer(1)};
      if (environment_callback != nullptr && environment_callback(0x20000001u, &native)) {
        updateBenchmarkWindow();
        return;
      }
      dsperate_adapter::composeFrame(
          session->nds->gpu.framebuffer(0),
          session->nds->gpu.framebuffer(1),
          session->frame.data());
      video_callback(session->frame.data(), 512, 384, 512 * sizeof(std::uint32_t));
    }
    updateBenchmarkWindow();
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while running DSperate frame");
  }
}

void retro_set_controller_port_device(unsigned, unsigned) {
  try {
    return;
  } catch (const std::exception& exception) {
    logError(exception.what());
  } catch (...) {
    logError("unknown failure while setting DSperate controller device");
  }
}

std::size_t retro_serialize_size() {
  try {
    dropStateCache();
    if (session == nullptr || !serializeState(session->state_cache)) return 0;
    session->state_cache_valid = true;
    return session->state_cache.size();
  } catch (const std::exception& exception) {
    logError(exception.what());
    return 0;
  } catch (...) {
    logError("unknown failure while sizing DSperate state");
    return 0;
  }
}

bool retro_serialize(void* data, std::size_t size) {
  try {
    if (data == nullptr || session == nullptr) return false;
    if (!session->state_cache_valid) {
      dropStateCache();
      if (!serializeState(session->state_cache)) return false;
    }
    const bool fits = size >= session->state_cache.size();
    if (fits) std::copy(session->state_cache.begin(), session->state_cache.end(), static_cast<std::uint8_t*>(data));
    dropStateCache();
    return fits;
  } catch (const std::exception& exception) {
    logError(exception.what());
    return false;
  } catch (...) {
    logError("unknown failure while serializing DSperate state");
    return false;
  }
}

bool retro_unserialize(const void* data, std::size_t size) {
  try {
    if (session == nullptr || !session->nds || session->nds->cart == nullptr) return false;
    dropStateCache();
    session->state_size_hint = size;
    const std::vector<std::uint8_t> saved_sram = session->nds->cart->sram();
    std::string state_error;
    bool loaded = false;
    try {
      if (data == nullptr || size == 0) {
        state_error = "invalid save state buffer";
      } else {
        ds::state::Reader reader(static_cast<const std::uint8_t*>(data), size);
        loaded = session->nds->load_state(reader, state_error);
      }
    } catch (const std::exception& exception) {
      state_error = exception.what();
    } catch (...) {
      state_error = "unknown failure while loading DSperate state";
    }
    if (loaded) {
        session->nds->gpu.set_frame_skip(false);
      dsperate_adapter::resetFrameSkip();
      return true;
    }

    std::string recovery_error;
    if (!rebuildSession(saved_sram, recovery_error) && !recovery_error.empty()) {
      logError(recovery_error.c_str());
    }
    logError(state_error.c_str());
    return false;
  } catch (const std::exception& exception) {
    logError(exception.what());
    return false;
  } catch (...) {
    logError("unknown failure while unserializing DSperate state");
    return false;
  }
}

void* retro_get_memory_data(unsigned id) {
  try {
    if (id != RETRO_MEMORY_SAVE_RAM || session == nullptr || !session->nds || session->nds->cart == nullptr)
      return nullptr;
    auto& sram = session->nds->cart->sram();
    return sram.empty() ? nullptr : sram.data();
  } catch (const std::exception& exception) {
    logError(exception.what());
    return nullptr;
  } catch (...) {
    logError("unknown failure while getting DSperate memory");
    return nullptr;
  }
}

std::size_t retro_get_memory_size(unsigned id) {
  try {
    if (id != RETRO_MEMORY_SAVE_RAM || session == nullptr || !session->nds || session->nds->cart == nullptr)
      return 0;
    return session->nds->cart->sram().size();
  } catch (const std::exception& exception) {
    logError(exception.what());
    return 0;
  } catch (...) {
    logError("unknown failure while sizing DSperate memory");
    return 0;
  }
}

}
