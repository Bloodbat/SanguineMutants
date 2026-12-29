#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aestus {
static const std::vector<std::string> displayModels = {
	"T",
	"S",
	"P",
};

static const std::vector<std::string> menuLabels = {
	"Tidal Modulator",
	"Sheep - Wavetable synthesizer",
};

static const uint8_t kPeacocksString = 2;
} // namespace aestus