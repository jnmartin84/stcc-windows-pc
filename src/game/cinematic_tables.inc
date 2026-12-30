typedef struct CrewPlacement {
    uint32_t position[3], yaw;
} CrewPlacement;

typedef struct PitLayout {
    bool mirrored;
    uint32_t yaw;
    uint32_t stage_origin[3], car_origin[3];
    CrewPlacement crew[6];
} PitLayout;

static const uint8_t course_layout[] = {0, 0, 0, 1, 0, 0, 1, 2, 0, 0};

static const PitLayout pit_layouts[] = {
    {
        .mirrored = true,
        .yaw = 0xfffe6de1,
        .stage_origin = {0xffff0000, 0x0, 0xffe8ae15},
        .car_origin = {0x380f5c, 0x0, 0x8000},
        .crew = {
            {{0x10000, 0x0, 0x40000}, 0xffff5c29},
            {{0x9999, 0x0, 0xfffd4ccd}, 0xffff4a3e},
            {{0xfffe4000, 0x0, 0x14c74}, 0xb5c2},
            {{0x1c000, 0x0, 0x14c74}, 0x3da01},
            {{0xfffe4000, 0x0, 0xfffeb38c}, 0xb5c2},
            {{0x1c000, 0x0, 0xfffeb38c}, 0x3da01},
        },
    },
    {
        .mirrored = false,
        .yaw = 0x2666,
        .stage_origin = {0xffb2fd71, 0x0, 0xffc5b334},
        .car_origin = {0x8000, 0x0, 0xffc568f6},
        .crew = {
            {{0xfffee667, 0x0, 0x40000}, 0xd70a},
            {{0xfffecccd, 0x0, 0xfffd0000}, 0x3851},
            {{0xfffe4000, 0x0, 0x14c74}, 0xb5c2},
            {{0x1c000, 0x0, 0x14c74}, 0x3da01},
            {{0xfffe4000, 0x0, 0xfffeb38c}, 0xb5c2},
            {{0x1c000, 0x0, 0xfffeb38c}, 0x3da01},
        },
    },
    {
        .mirrored = true,
        .yaw = 0xfffe6de1,
        .stage_origin = {0xffff0000, 0x0, 0xffe9ae15},
        .car_origin = {0x380f5c, 0x0, 0x18000},
        .crew = {
            {{0x10000, 0x0, 0x40000}, 0xffff5c29},
            {{0x8000, 0x0, 0xfffd4ccd}, 0xffff4a3e},
            {{0xfffe4000, 0x0, 0x14c74}, 0xb5c2},
            {{0x1c000, 0x0, 0x14c74}, 0x3da01},
            {{0xfffe4000, 0x0, 0xfffeb38c}, 0xb5c2},
            {{0x1c000, 0x0, 0xfffeb38c}, 0x3da01},
        },
    },
};

static const CrewPlacement garage_crew[] = {
    {{0xfffe3ae2, 0, 0xffeb0f5d}, 0xffff36f1},
    {{0xfffcca3e, 0, 0xffea8290}, 0},
    {{0x10000, 0, 0xffe9ae15}, 0xfffe6de1},
    {{0xfff98000, 0, 0xffe90000}, 0xffff36f1},
    {{0x9f851, 0, 0xffec570b}, 0xfffda4d1},
};
static const CrewPlacement departing_crew = {{0xfffc3ae2, 0, 0xffe94f5d}, 0};

static const uint32_t garage_camera_origin[] = {0xfffd8000, 0, 0xffecae15};

typedef struct PropPlacement {
    unsigned header;
    int16_t position[3], yaw;
} PropPlacement;

static const PropPlacement room_props[] = {
    {28, {3840, 0, -5888}, 0},
    {27, {4096, 0, -5888}, 0},
    {29, {4352, 0, -5888}, 0},
    {30, {4608, 0, -5888}, 0},
    {32, {2816, 0, -6144}, 0},
    {33, {1536, 0, -6400}, 0},
    {26, {768, 0, -6400}, 0},
    {31, {-1280, 0, -6400}, 0},
    {25, {-1792, 0, -6400}, 0},
};

static const PropPlacement pit_props[] = {
    {28, {256, 0, 2816}, 0},
    {27, {256, 0, 3072}, 0},
    {29, {256, 0, 3328}, 0},
    {30, {256, 0, 3584}, 0},
    {33, {512, 0, 1536}, -402},
};
