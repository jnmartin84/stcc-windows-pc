#include "model_catalog.h"

/* Owner numbers are keys in generated STTB packages. Geometry and texture
 * bases locate model references in the original BIN assets. */
// clang-format off
const StccModelLoadConfig stcc_car_assets[STCC_CAR_ASSETS] = {
    {"ALFA1PM.BIN", "ALFA1PC.BIN", "ALF1P1.BIN",  STCC_BIN_CAR,         0x224000, 0x25c2e800,  5, STCC_MODEL_BASE},
    {"BENTZ1PM.BIN", "BENTZ1PC.BIN", "BEN1P1.BIN",  STCC_BIN_CAR,         0x20a800, 0x25c1f800,  6, STCC_MODEL_BASE},
    {"OPEL1PM.BIN", "OPEL1PC.BIN", "OPL1P1.BIN",  STCC_BIN_CAR,         0x218000, 0x25c27000,  7, STCC_MODEL_BASE},
    {"SUPRA1PM.BIN", "SUPRA1PC.BIN", "SPR1P1.BIN",  STCC_BIN_CAR,         0x200000, 0x25c18000,  8, STCC_MODEL_BASE},
    {"CEL1PS.BIN",  "CEL1PC.BIN",  "CEL1P1.BIN",  STCC_BIN_EXTRA_CAR,   0x230000, 0x25c47000,  9, STCC_MODEL_BASE},
    {"DEL1PS.BIN",  "DEL1PC.BIN",  "DEL1P1.BIN",  STCC_BIN_EXTRA_CAR,   0x23d800, 0x25c4e800, 10, STCC_MODEL_BASE},
    {"ALFA2PM.BIN", "ALFA1PC.BIN", "ALF1P2.BIN",  STCC_BIN_CAR,         0x224000, 0x25c2e800, 11, STCC_MODEL_BASE},
    {"BENTZ2PM.BIN", "BENTZ1PC.BIN", "BEN1P2.BIN",  STCC_BIN_CAR,         0x20a800, 0x25c1f800, 12, STCC_MODEL_BASE},
    {"OPEL2PM.BIN", "OPEL1PC.BIN", "OPL1P2.BIN",  STCC_BIN_CAR,         0x218000, 0x25c27000, 13, STCC_MODEL_BASE},
    {"SUPRA2PM.BIN", "SUPRA1PC.BIN", "SPR1P1.BIN",  STCC_BIN_CAR,         0x200000, 0x25c18000, 14, STCC_MODEL_BASE},
    {"AIS1PS.BIN",  "AIS1PC.BIN",  "AI1P1.BIN",   STCC_BIN_EXTRA_CAR,   0x24b000, 0x25c5d800, 15, STCC_MODEL_BASE},
    {"AIS1PS.BIN",  "AIS2PC.BIN",  "AI1P1.BIN",   STCC_BIN_EXTRA_CAR,   0x24b000, 0x25c5d800, 16, STCC_MODEL_BASE},
    {"AIS1PS.BIN",  "AIS3PC.BIN",  "AI1P1.BIN",   STCC_BIN_EXTRA_CAR,   0x24b000, 0x25c5d800, 17, STCC_MODEL_BASE},
};

const StccModelLoadConfig stcc_lead_asset =
    {"SPIDR1PM.BIN", "SPIDR1PC.BIN", "SEN1P1.BIN", STCC_BIN_LEAD, 0x24b000, 0x25c3d800, 18, STCC_MODEL_BASE};

const StccModelLoadConfig stcc_qualifier_assets[STCC_QUALIFIER_ASSETS] = {
    {"MAN_QFY.BIN", "ALF1P1PC.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 28, STCC_MODEL_QUALIFIER},
    {"MAN_QFY.BIN", "MER1P1PC.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 29, STCC_MODEL_QUALIFIER},
    {"MAN_QFY.BIN", "OPL1P1PC.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 30, STCC_MODEL_QUALIFIER},
    {"MAN_QFY.BIN", "SPR1P1PC.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 31, STCC_MODEL_QUALIFIER},
    {"MAN_QFY.BIN", "SRP1P1PC.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 32, STCC_MODEL_QUALIFIER},
};

const StccModelLoadConfig stcc_qualifier_intro_asset =
    {"MAN_QFY.BIN", "MAH1U1.BIN", "ETC1P1.BIN", STCC_BIN_QUALIFIER, 0x060bd000, 0x25c3f800, 33, STCC_MODEL_KEEP_OVERLAY};

const StccModelLoadConfig stcc_podium_assets[2] = {
    {"MAN_DRV.BIN", "END1U2.BIN", "END1P1.BIN", STCC_BIN_PODIUM,        0x060b6000, 0x25c47000, 34, STCC_MODEL_DRIVER},
    {"MAN_DRV.BIN", "END1U2.BIN", "END1P1.BIN", STCC_BIN_SECOND_PODIUM, 0x060b6000, 0x25c47000, 35, STCC_MODEL_DRIVER},
};

const StccModelLoadConfig stcc_frontend_asset =
    {"ETC1PM.BIN", "SPIDR1PC.BIN", "ETC1P1.BIN", STCC_BIN_FRONTEND, 0x060b6000, 0x25c3f800, 36, STCC_MODEL_BASE};
// clang-format on

#define SCENE_MODEL(m, t) {{m ".BIN", m "2.BIN", m "3.BIN"}, t ".BIN"}
#define SCENE_AUX(n) "AREA_C" n ".BIN", "CENTER" n ".BIN", "COLLI_C" n ".BIN"
const StccCourseFiles stcc_courses[STCC_COURSE_FILES] = {
    {{SCENE_MODEL("C1M", "C1L1P1"), SCENE_MODEL("C1M", "C1L1P1"), {{NULL}, NULL}},
     {"C1C2.BIN", "C1C2.BIN"},
     SCENE_AUX("1")},
    {{SCENE_MODEL("C1M", "C1L1P1"), SCENE_MODEL("C1M", "C1L1P1"), SCENE_MODEL("C1vsM", "C1L2P1")},
     {"C1C.BIN", "C1C2.BIN"},
     SCENE_AUX("1")},
    {{SCENE_MODEL("C2M", "C2L1P1"), SCENE_MODEL("C22M", "CBL1P1"), SCENE_MODEL("C2vsM", "C2L2P1")},
     {"C2C.BIN", "C22C.BIN"},
     SCENE_AUX("2")},
    {{SCENE_MODEL("C3M", "C3L1P1"), SCENE_MODEL("C3M", "C3L1P1"), SCENE_MODEL("C3vsM", "C3L2P1")},
     {"C3C.BIN", "C3C2.BIN"},
     SCENE_AUX("3")},
    {{SCENE_MODEL("C4M", "C4L1P1"), SCENE_MODEL("C4M", "C4L1P1"), SCENE_MODEL("C4vsM", "C4L2P1")},
     {"C4C.BIN", "C4C.BIN"},
     SCENE_AUX("4")},
    {{SCENE_MODEL("C5M", "C5L1P1"), {{NULL}, NULL}, SCENE_MODEL("C5vsM", "C5L2P1")},
     {"C5C.BIN", "C5C.BIN"},
     SCENE_AUX("5")}};
const StccCourseFiles stcc_special_course = {
    {SCENE_MODEL("C52M", "CxL1P1"), {{NULL}, NULL}, {{NULL}, NULL}},
    {"C52C.BIN", NULL},
    "AREA_C5.BIN",
    "CENTER5.BIN",
    "COLLI2C5.BIN"};
#undef SCENE_MODEL
#undef SCENE_AUX

StccModelLoadConfig stcc_course_asset(const StccCourseFiles *course,
                                      unsigned variant,
                                      unsigned palette,
                                      unsigned part) {
    static const uint32_t bases[STCC_STAGE_MODELS] = {0x24d000, 0x604a000, 0x27d000, 0x24d000};
    const StccCourseModelFiles *files = &course->model[variant];
    /* The fourth model uses the cinematic parts of the first file. */
    bool cinematic = part == 3;
    return (StccModelLoadConfig){.geometry = files->geometry[cinematic ? 0 : part],
                                 .palette = course->palette[palette],
                                 .textures = files->textures,
                                 .layout = cinematic ? STCC_BIN_CINEMATIC : STCC_BIN_COURSE,
                                 .geometry_base = bases[part],
                                 .texture_base = 0x25c00000,
                                 .texture_owner = part + 1,
                                 .mode = STCC_MODEL_BASE};
}
