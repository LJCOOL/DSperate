#include "core/nds.h"
#include "core/profile.h"
#include <string>

#include <cassert>
#include <cstdio>
#include <cstdlib>

#ifdef NDEBUG
#error Raster equivalence tests require assertions enabled
#endif

using namespace ds;

static void write32(NDS& nds, u32 address, u32 value) {
  nds.bus.dma_write32(Cpu::ARM9, address, value);
}
static void command(NDS& nds, u32 cmd, u32 value) {
  write32(nds, 0x04000400 + cmd * 4, value);
}

static u64 draw(unsigned scene, u32 mode, u32 blend = 0, int alpha_override = -1, u32 alpha_ref = 0) {
  NDS nds;
  nds.bus.dma_write16(Cpu::ARM9, 0x04000304, 0x820F);
  nds.bus.dma_write16(Cpu::ARM9, 0x04000060, mode);
  write32(nds, 0x04000350, 0x001F0000);
  write32(nds, 0x04000354, 0x7FFF);
  write32(nds, 0x04000340, alpha_ref);
  for (unsigned i = 0; i < 32; ++i)
    nds.bus.dma_write16(Cpu::ARM9, 0x04000380 + i * 2, static_cast<u16>(i | (31-i) << 5 | i << 10));
  command(nds, 0x10, 0); command(nds, 0x15, 0);
  command(nds, 0x10, 1); command(nds, 0x15, 0);
  command(nds, 0x60, 0xBFFF0000);
  const s16 points[][4][2] = {
    {{-3500,-3000}, {2500,-1800}, {3500,2900}, {-2000,3500}},
    {{3500,-3000}, {-2500,-1800}, {-3500,2900}, {2000,3500}},
    {{-5000,-2500}, {2000,-3500}, {4800,3200}, {-3000,2400}},
    {{-3000,0}, {3000,0}, {2000,0}, {-2000,0}},
  };
  for (unsigned layer = 0; layer < (scene == 2 ? 2u : 1u); ++layer) {
    const u32 alpha = alpha_override < 0 ? (layer ? 16u : 31u) : static_cast<u32>(alpha_override);
    command(nds, 0x29, (alpha << 16) | (blend << 4) | 0xC0 | ((layer + 1) << 24));
    command(nds, 0x40, 1);
    for (unsigned i = 0; i < 4; ++i) {
      command(nds, 0x20, (i & 1) ? 0x03E0 : 0x001F);
      command(nds, 0x23, static_cast<u16>(points[scene][i][0]) |
          (static_cast<u32>(static_cast<u16>(points[scene][i][1])) << 16));
      command(nds, 0x23, layer ? static_cast<u16>(-1000) : 0);
    }
    command(nds, 0x41, 0);
  }
  command(nds, 0x50, 0);
  nds.gpu3d.vblank();
  nds.gpu3d.render_frame();
  const auto ref = nds.gpu3d.frame_ref();
  u64 hash = 14695981039346656037ull;
  for (s32 y = 0; y < 192; ++y) {
    const u32* pixels = nds.gpu3d.line(ref, y);
    for (unsigned x = 0; x < 256; ++x) {
      for (unsigned byte = 0; byte < 4; ++byte) {
        hash ^= (pixels[x] >> (byte * 8)) & 255;
        hash *= 1099511628211ull;
      }
    }
  }
  return hash;
}

int main(int argc, char**) {
  if (argc > 1) {
    // Emit deterministic hashes for paired reference/fused process runs.
    for (unsigned scene = 0; scene < 4; ++scene)
      for (u32 blend = 0; blend < 4; ++blend)
        for (int alpha : {0, 16, 31})
          for (u32 mode : {0u, 4u, 8u, 16u, 32u, 48u, 64u}) {
            const auto hash = draw(scene, mode, blend, alpha, (mode & 4) ? 31 : 0);
            std::printf("%u %u %d %u %016llx\n", scene, blend, alpha, mode, static_cast<unsigned long long>(hash));
          }
    return 0;
  }
  // Captured from the unmodified rasterizer; each covers all 256x192 pixels.
  const u64 expected[] = {
    0x6c230f8f714b3a21ull,
    0x3f96dcf3f73bbe03ull,
    0x0424d6ad52b291acull,
    0x0424d6ad52b291acull,
    0xf61d4316d3867a40ull,
    0x2f643a50e45cfff3ull,
    0x8491a1a697daf50full,
    0x8491a1a697daf50full,
    0x9f6910a43e028d24ull,
    0x00e70356efff0d26ull,
    0xf14e7baf826ff2e2ull,
    0x278cd00b0ab1066dull,
    0xe93ff8a343106910ull,
    0xe93ff8a343106910ull,
    0xc69366d828002325ull,
    0xc69366d828002325ull
  };
  for (bool profiling : {false, true}) {
  prof::set_level(nullptr);
  prof::reset();
  prof::set_level(profiling ? "1" : nullptr);
  unsigned case_index = 0;
  const u32 modes[] = {0, 1u << 4, 1u << 5, (1u << 4) | (1u << 5)};
  for (unsigned scene = 0; scene < 4; ++scene) {
    for (u32 mode : modes) {
      const auto hash = draw(scene, mode);
      if (hash != expected[case_index]) {
        std::fprintf(stderr, "raster scene=%u mode=%x: got %016llx expected %016llx\n",
            scene, mode, static_cast<unsigned long long>(hash),
            static_cast<unsigned long long>(expected[case_index]));
      }
      assert(hash == expected[case_index]);
      ++case_index;
    }
  }
  if (profiling) {
    std::FILE* report = std::tmpfile();
    assert(report);
    prof::report(report);
    std::rewind(report);
    std::string output;
    char line[512];
    while (std::fgets(line, sizeof(line), report)) output += line;
    std::fclose(report);
#if DSPERATE_NEON
    assert(output.find("3d resolve (of which)") != std::string::npos);
    const char* fused_override = std::getenv("DS_R3D_FUSED");
    const bool fused_enabled = !(fused_override && std::string(fused_override) == "0");
    assert((output.find("3d fused shade pixels") != std::string::npos) == fused_enabled);
#else
    assert(output.find("3d scalar (of which)") != std::string::npos);
#endif
    assert(output.find("3d depth+attrs (of which)") != std::string::npos);
    assert(output.find("3d edges (of which)") != std::string::npos);
    assert(output.find("3d depth generate (of which)") != std::string::npos);
    assert(output.find("3d depth test (of which)") != std::string::npos);
    assert(output.find("3d attributes (of which)") != std::string::npos);
    const auto* a = prof::detail::get();
    assert(a->count[prof::C_FACTOR_HIDDEN] <= a->count[prof::C_FACTOR_PIXELS]);
  }
  }
  prof::set_level(nullptr);
  prof::reset();
}
