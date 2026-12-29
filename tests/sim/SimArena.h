#pragma once

// A standard arena for the offline RocketSim checks. The mesh comes from tests/sim/make_arena_mesh.py.

#include "RocketSim.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <vector>

namespace sim {

inline void initialize(const char* meshFile)
{
    std::ifstream in(meshFile, std::ios::binary);
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    if (bytes.size() < 1000) { std::printf("No arena mesh at %s. Run tests/sim/make_arena_mesh.py first.\n", meshFile); std::exit(2); }
    std::map<RocketSim::GameMode, std::vector<RocketSim::FileData>> meshes;
    meshes[RocketSim::GameMode::SOCCAR].push_back(RocketSim::FileData(bytes.begin(), bytes.end()));
    RocketSim::InitFromMem(meshes, true);
}

struct Field {
    std::unique_ptr<RocketSim::Arena> arena{RocketSim::Arena::Create(RocketSim::GameMode::SOCCAR, {}, 120)};
};

} // namespace sim
