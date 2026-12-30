/* Display order, labels and audio events for the Sound Test menu. */
typedef struct StccTestSound {
    uint32_t event;
    const char *name;
} StccTestSound;

static const StccTestSound test_music[] = {
    {35, "So High"},
    {37, "Are U Wake Up"},
    {36, "Don't Drop Me"},
    {43, "Sonic Drive"},
    {41, "intense"},
    {47, "Rising High"},
    {44, "Brave Nu Charge"},
    {40, "Loose Control"},
    {49, "Game Over"},
    {45, "Inductee"},
    {46, "Cool Tropics"},
    {42, "Higher Streamer"},
    {38, "Condition RED"},
    {39, "Target"},
    {124, "regen"},
    {125, "overture"},
    {126, "Kansei"},
    {127, "Rally remix"},
};

static const StccTestSound test_effects[] = {
    {16, "rdnoiz.wav"},   {50, "Crash_00.wav"}, {51, "Crash_04.wav"}, {52, "Crash_08.wav"},
    {53, "Crash_09.wav"}, {54, "Crash_10.wav"}, {55, "Crash_11.wav"}, {56, "Crash_12.wav"},
    {57, "Crash_13.wav"}, {58, "Crash_14.wav"}, {59, "Crash_15.wav"}, {60, "AT_MT.wav"},
    {61, "SelectCa.wav"}, {62, "MoveChar.wav"}, {63, "DeleteCh.wav"}, {64, "SelectCh.wav"},
    {65, "SelectNa.wav"}, {66, "Signal1.wav"},  {67, "Wipe.wav"},     {68, "CheckPoi.wav"},
    {70, "AddTime2.wav"}, {71, "Signal_1.wav"}, {72, "Signal_2.wav"}, {73, "Signal_3.wav"},
    {74, "Signal_4.wav"}, {76, "Signal_5.wav"}, {77, "Wipe_0.wav"},   {78, "Zoom_0.wav"},
    {79, "Signal_6.wav"}, {81, "Select.wav"},   {82, "Gear1.wav"},    {84, "Fukasi1.wav"},
    {85, "Pass_03.wav"},  {86, "Pass_05.wav"},  {87, "Land_00.wav"},  {88, "Land_01.wav"},
    {89, "Horn.wav"},     {90, "Pit1.wav"},     {91, "Pit2.wav"},     {92, "Comp01.wav"},
    {93, "Comp02.wav"},   {94, "Pit4.wav"},     {97, "cursor01.wav"}, {98, "cancel.wav"},
    {99, "kettei1.wav"},
};
