#include "car_variants.h"

/* Alternate liveries keep the same physics as the base car. The first
 * three have separate garage setups, while both Supras share one.
 * The two SEGA Racing Proto entries have distinct body numbers. */
const StccCarVariant stcc_car_variants[STCC_CAR_COUNT] = {
    [STCC_CAR_ALFA] = {STCC_KIND_ALFA, STCC_KIND_ALFA, 0, 0, "AlfaRomeo 155V6Ti"},
    [STCC_CAR_MERCEDES] = {STCC_KIND_MERCEDES, STCC_KIND_MERCEDES, 1, 1, "AMG Mercedes C-Class"},
    [STCC_CAR_OPEL] = {STCC_KIND_OPEL, STCC_KIND_OPEL, 2, 2, "OPEL Calibra V6"},
    [STCC_CAR_SUPRA] = {STCC_KIND_SUPRA, STCC_KIND_SUPRA, 3, 3, "TOYOTA Supra"},
    [STCC_CAR_CELICA] = {STCC_KIND_CELICA, STCC_KIND_CELICA, 0, 3, "TOYOTA CELICA"},
    [STCC_CAR_DELTA] = {STCC_KIND_DELTA, STCC_KIND_DELTA, 0, 0, "LANCIA DELTA HF INTEGRALE"},
    [STCC_CAR_ALFA_ALT] = {STCC_KIND_ALFA, STCC_KIND_ALFA_ALT, 4, 0, "AlfaRomeo 155V6Ti"},
    [STCC_CAR_MERCEDES_ALT] =
        {STCC_KIND_MERCEDES, STCC_KIND_MERCEDES_ALT, 5, 1, "AMG Mercedes C-Class"},
    [STCC_CAR_OPEL_ALT] = {STCC_KIND_OPEL, STCC_KIND_OPEL_ALT, 6, 2, "OPEL Calibra V6"},
    [STCC_CAR_SUPRA_ALT] = {STCC_KIND_SUPRA, STCC_KIND_SUPRA, 3, 3, "TOYOTA Supra"},
    [STCC_CAR_PROTO] = {STCC_KIND_PROTO, STCC_KIND_PROTO, 7, 4, "SEGA Racing Proto"},
    [STCC_CAR_PROTO_ALT] = {STCC_KIND_PROTO_ALT, STCC_KIND_PROTO_ALT, 7, 4, "SEGA Racing Proto"},
};
