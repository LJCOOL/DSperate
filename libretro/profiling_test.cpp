#include "profiling.h"
#include "core/profile.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <new>
#include <thread>

static thread_local bool fail_allocation = false;
void* operator new(std::size_t size) {
  if (fail_allocation) throw std::bad_alloc();
  if (void* p = std::malloc(size)) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }

static std::string contents(std::FILE* file) {
  std::rewind(file);
  std::string result;
  char line[512];
  while (std::fgets(line, sizeof(line), file)) result += line;
  return result;
}

int main() {
  using dsperate_adapter::ProfileSession;
  // DS_PROFILE must not independently enable profiling in the adapter.
  setenv("DS_PROFILE", "2", 1);
  const char* disabled_values[] = {nullptr, "", "0", "2", "true", "01", "1 "};
  for (const char* value : disabled_values) {
    ProfileSession profile;
    profile.start(value);
    assert(!profile.active());
    assert(!ds::prof::enabled && !ds::prof::heavy);
    profile.frameComplete(1.0);
    std::FILE* file = std::tmpfile();
    assert(file);
    profile.finish(file);
    assert(contents(file).empty());
    std::fclose(file);
  }

  ProfileSession profile;
  profile.start("1");
  assert(profile.active() && ds::prof::enabled && !ds::prof::heavy);
  ds::prof::add_ns(ds::prof::CPU9, 4000000);
  std::thread worker([] { ds::prof::add_ns(ds::prof::BG_DRAW, 2000000); });
  worker.join();
  profile.frameComplete(6.0);
  profile.pause();
  assert(!ds::prof::enabled);
  ds::prof::add_ns(ds::prof::CPU7, 9000000);
  profile.frameComplete(9.0);
  profile.resume();
  assert(ds::prof::enabled && !ds::prof::heavy);
  std::FILE* file = std::tmpfile();
  assert(file);
  profile.finish(file);
  assert(!profile.active() && !ds::prof::enabled && !ds::prof::heavy);
  const std::string first = contents(file);
  assert(first.find("nan") == std::string::npos);
  assert(first.find("frames=1") != std::string::npos);
  assert(first.find("cpu arm9") != std::string::npos);
  assert(first.find("2d bg draw") != std::string::npos);
  assert(first.find("worst 1 frames") != std::string::npos);
  profile.finish(file);
  assert(contents(file) == first); // repeated teardown emits nothing
  std::fclose(file);

  // Starting the next game clears worker totals and per-frame baselines too.
  profile.start("1");
  ds::prof::add_ns(ds::prof::SPU, 1000000);
  profile.frameComplete(1.0);
  file = std::tmpfile();
  assert(file);
  profile.finish(file);
  const std::string second = contents(file);
  assert(second.find("frames=1") != std::string::npos);
  assert(second.find("spu") != std::string::npos);
  assert(second.find("cpu arm9") == std::string::npos);
  assert(second.find("2d bg draw") == std::string::npos);
  assert(second.find("worst 1 frames") != std::string::npos);
  std::fclose(file);

  // Raster subdivisions must appear, without inflating parent or worker totals.
  profile.start("1");
  ds::prof::add_ns(ds::prof::R3D_SPANS, 11000000);
  const ds::prof::Stage raster_parts[] = {
    ds::prof::R3D_EDGES, ds::prof::R3D_DEPTH_ATTRS, ds::prof::R3D_TEXELS,
    ds::prof::R3D_SHADE, ds::prof::R3D_RESOLVE, ds::prof::R3D_SCALAR,
    ds::prof::R3D_SHADOW, ds::prof::R3D_DEPTH_GEN, ds::prof::R3D_DEPTH_TEST,
    ds::prof::R3D_FACTOR, ds::prof::R3D_ATTRS, ds::prof::R3D_DEPTH_FUSED
  };
  for (auto stage : raster_parts) ds::prof::add_ns(stage, 1000000);
  // Counters must work in light profiling without enabling the heavy census.
  ds::prof::add_light(ds::prof::C_FACTOR_PIXELS, 32);
  ds::prof::add_light(ds::prof::C_FACTOR_HIDDEN, 16);
  ds::prof::add_light(ds::prof::C_FACTOR_FALLBACK, 1);
  // Simulate a nested probe cost in the depth+attrs parent and span parent.
  ds::prof::detail::get()->ns[ds::prof::R3D_DEPTH_ATTRS] += 1000000;
  ds::prof::detail::get()->ns[ds::prof::R3D_SPANS] += 1000000;
  ds::prof::detail::get()->ns[ds::prof::R3D_DEPTH_TEST] += 1000000;
  ++ds::prof::detail::get()->probes[ds::prof::R3D_DEPTH_TEST];
  // W-buffer factor timing nests in the fused row and both enclosing parents.
  ds::prof::detail::get()->ns[ds::prof::R3D_SPANS] += 1000000;
  ds::prof::detail::get()->ns[ds::prof::R3D_DEPTH_ATTRS] += 1000000;
  ds::prof::detail::get()->ns[ds::prof::R3D_DEPTH_FUSED] += 1000000;
  ds::prof::detail::get()->ns[ds::prof::R3D_FACTOR] += 1000000;
  ++ds::prof::detail::get()->probes[ds::prof::R3D_FACTOR];
  ds::prof::add_light(ds::prof::C_FACTOR_FUSED_PROBES, 1);
  // Simulate a known 1 ms probe cost included in parent and child time.
  ds::prof::detail::get()->ns[ds::prof::R3D_EDGES] += 1000000;
  ++ds::prof::detail::get()->probes[ds::prof::R3D_EDGES];
  std::thread raster_worker([] {
    ds::prof::add_ns(ds::prof::R3D_SPANS, 7000000);
    ds::prof::add_ns(ds::prof::R3D_SCALAR, 5000000);
    ++ds::prof::detail::get()->probes[ds::prof::R3D_SCALAR];
  });
  raster_worker.join();
  setenv("DS_PROFILE_THREADS", "1", 1);
  ds::prof::probe_ns = 1000000.0;
  profile.frameComplete(13.0);
  file = std::tmpfile();
  assert(file);
  profile.finish(file);
  const std::string raster = contents(file);
  assert(raster.find("3d factor hidden pixels           16") != std::string::npos);
  assert(raster.find("3d factor fallback spans            1") != std::string::npos);
  for (auto stage : raster_parts) assert(raster.find(ds::prof::names[stage]) != std::string::npos);
  double sum = 0, fast = 0, typical = 0, tail = 0, delta = 0;
  auto line = raster.find("[profile] sum");
  assert(line != std::string::npos);
  assert(std::sscanf(raster.c_str() + line, "[profile] sum %lf", &sum) == 1 && sum == 16.0);
  line = raster.find("[frames] untimed");
  assert(line != std::string::npos);
  assert(std::sscanf(raster.c_str() + line, "[frames] untimed %lf %lf %lf %lf", &fast, &typical, &tail, &delta) == 4);
  assert(fast == 0 && typical == 0 && tail == 0);
  line = raster.find("[frames] band workers");
  assert(line != std::string::npos);
  assert(std::sscanf(raster.c_str() + line, "[frames] band workers %lf", &fast) == 1 && fast == 6.0);
  assert(raster.find("10.0 ms of stage time") != std::string::npos);
  assert(raster.find("6.0 ms of stage time") != std::string::npos);
  assert(raster.find("17.0 ms of stage time") == std::string::npos);
  assert(raster.find(" untimed 0.000") != std::string::npos);
  unsetenv("DS_PROFILE_THREADS");
  std::fclose(file);

  // A session which never completes a frame still shuts down safely.
  profile.start("1");
  file = std::tmpfile();
  assert(file);
  profile.finish(file);
  assert(contents(file).find("frames=0") != std::string::npos);
  std::fclose(file);
  // A renderer's first profiling probe must survive accumulator allocation failure.
  profile.start("1");
  std::thread failing_worker([] {
    fail_allocation = true;
    { ds::prof::Scope scope(ds::prof::SPU); }
    fail_allocation = false;
  });
  failing_worker.join();
  ds::prof::add_ns(ds::prof::CPU9, 1000000);
  profile.frameComplete(1.0);
  file = std::tmpfile();
  assert(file);
  profile.finish(file);
  assert(contents(file).find("incomplete") != std::string::npos);
  std::fclose(file);
  unsetenv("DS_PROFILE");
}
