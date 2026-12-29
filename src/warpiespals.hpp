#pragma once

#include <cstdint>

namespace warpiespals {
static const uint8_t paletteDefault[10][3] = {
	{0,   192, 64 },
    {64,  255, 0  },
    {255, 255, 0  },
    {255, 64,  0  },
    {255, 0,   0  },
	{255, 0,   64 },
    {255, 0,   255},
    {0,   0,   255},
    {0,   255, 192},
    {0,   255, 192},
};

static const uint8_t paletteFreqsShift[10][3] = {
	{0,   0,   64 },
    {0,   0,   255},
    {0,   255, 192},
    {0,   192, 64 },
    {64,  255, 0  },
	{255, 255, 0  },
    {255, 192, 0  },
    {255, 64,  0  },
    {255, 0,   0  },
    {255, 0,   0  },
};

static const uint8_t paletteParasiteFeatureMode[10][3] = {
	{255, 64,  0  },
    {0,   192, 64 },
    {255, 0,   64 },
    {0,   255, 192},
    {64,  255, 0  },
	{0,   0,   255},
    {255, 255, 0  },
    {255, 0,   255},
    {0,   255, 192},
    {255, 0,   0  },
};
} // namespace warpiespals