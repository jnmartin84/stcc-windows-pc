typedef struct FixedCameraPreset {
    uint16_t ticks, duration;
    uint8_t rotation;
} FixedCameraPreset;

static const uint32_t camera_displacements[] = {
    0x0000c8f5u,
    0x000191ebu,
    0x00025ae1u,
    0x00031999u,
    0x000323d7u,
    0x0003ecccu,
    0x0004b5c2u,
    0x00057eb8u,
    0x000647aeu,
};

static const FixedCameraPreset fixed_presets[] = {
    {0, 170, 0},
    {24, 540, 1},
    {560, 565, 2},
    {590, 600, 4},
};
typedef struct MenuCameraPreset {
    uint8_t duration;
    uint8_t subjects[4];
    uint8_t offsets[4];
} MenuCameraPreset;

static const uint32_t menu_camera_offsets[][3] = {
    {0x00040000u, 0x00018000u, 0x000a0000u},
    {0x00008000u, 0x00018000u, 0x00090000u},
    {0x00008000u, 0x00010000u, 0x00080000u},
    {0x00008000u, 0x00010000u, 0x00050000u},
    {0x00033333u, 0x00010000u, 0x00000000u},
    {0xfffccccdu, 0x00010000u, 0x00000000u},
    {0xfffccccdu, 0x00010000u, 0xfff60000u},
    {0x00020000u, 0x00018000u, 0x000f0000u},
    {0x00020000u, 0x00010000u, 0x000a0000u},
    {0x00020000u, 0x00010000u, 0x00050000u},
};

static const MenuCameraPreset forward_presets[] = {
    {50, {8, 8, 8, 8}, {0, 1, 2, 3}},
    {40, {8, 8, 8, 0}, {1, 2, 3, 4}},
    {39, {8, 8, 0, 1}, {2, 3, 4, 5}},
    {37, {8, 0, 1, 2}, {3, 4, 5, 4}},
    {37, {0, 1, 2, 3}, {4, 5, 4, 5}},
    {37, {1, 2, 3, 4}, {5, 4, 5, 4}},
    {37, {2, 3, 4, 5}, {4, 5, 4, 5}},
    {37, {3, 4, 5, 6}, {5, 4, 5, 4}},
    {37, {4, 5, 6, 7}, {4, 5, 4, 5}},
    {37, {5, 6, 7, 7}, {5, 4, 5, 6}},
};

static const MenuCameraPreset reverse_presets[] = {
    {39, {8, 8, 8, 0}, {7, 8, 9, 4}},
    {39, {8, 8, 0, 1}, {8, 9, 4, 5}},
    {39, {8, 0, 1, 2}, {9, 4, 5, 4}},
    {39, {0, 1, 2, 3}, {4, 5, 4, 5}},
    {39, {1, 2, 3, 4}, {5, 4, 5, 4}},
    {39, {2, 3, 4, 5}, {4, 5, 4, 5}},
    {39, {3, 4, 5, 6}, {5, 4, 5, 4}},
    {39, {4, 5, 6, 7}, {4, 5, 4, 5}},
    {39, {5, 6, 7, 7}, {5, 4, 5, 6}},
};
