#pragma once

#include "Training.h"
#include <array>

namespace defense {
struct ReplayBody {
    training::Position position, velocity, angularVelocity;
    int pitch, yaw, roll;
};

struct ReplayShot {
    int tier;
    const char* name;
    const char* sourceRank;
    const char* playlist;
    const char* practiceRank;
    const char* sourceUrl;
    float replaySeconds;
    ReplayBody defender, ball;
    float boost;
};

// Starts are oriented so the player defends the negative-Y goal.
inline constexpr std::array<ReplayShot, 20> replayShots{{
    {0, "Low central shot", "Silver II", "2v2", "Silver II",
     "https://ballchasing.com/replay/e5e8576f-f9ed-474d-8020-8803420efe13", 408.1088f,
     {{-1217.18f, -3417.11f, 17.06f}, {675.54f, -2162.87f, 0.23f}, {-0.0003f, 0.0012f, 1.7844f}, -175, -12683, -2},
     {{-20.23f, -2261.57f, 147.78f}, {14.21f, -2332.66f, 27.14f}, {-3.0807f, 0.7974f, 2.008f}, 8630, -17118, 22758}, 89.0f / 255.0f},
    {0, "Cross-goal shot", "Silver II", "2v2", "Silver II",
     "https://ballchasing.com/replay/e5e8576f-f9ed-474d-8020-8803420efe13", 128.0044f,
     {{-4.84f, -3879.27f, 17.01f}, {414.97f, -756.97f, 0.25f}, {0.0011f, -0.0001f, 1.7546f}, -99, -364, 1},
     {{1803.8f, -2074.17f, 164.11f}, {-1295.0f, -1889.29f, 343.96f}, {-1.3938f, 5.1408f, 2.4229f}, -766, -30671, -8923}, 255.0f / 255.0f},
    {0, "Wide-angle bounce", "Bronze III", "1v1", "Silver III",
     "https://ballchasing.com/replay/e12693ea-4886-4cbc-a5e2-d8ae1c3ad761", 67.5714f,
     {{555.523f, -3079.417f, 17.01f}, {1107.83f, -801.77f, 0.29f}, {0.0004f, -0.0006f, -2.9118f}, -100, -10090, 1},
     {{-3756.43f, -2064.78f, 96.31f}, {1236.35f, -1146.3f, 361.4f}, {-3.4344f, -1.2921f, 0.4725f}, 3627, -1226, 18614}, 61.0f / 255.0f},
    {0, "Long midfield shot", "Silver II", "1v1", "Gold II",
     "https://ballchasing.com/replay/e972a6b1-d6e5-46ad-97a6-de96877a6b98", 397.1002f,
     {{1250.42f, -699.74f, 17.01f}, {761.29f, -846.84f, 0.29f}, {0.0002f, -0.0001f, -2.3796f}, -99, -9381, 0},
     {{1108.95f, 2153.79f, 113.78f}, {-176.66f, -2217.04f, 500.85f}, {-4.863f, -3.2189f, 1.4102f}, -2183, 725, -5702}, 211.0f / 255.0f},
    {0, "Near-post recovery", "Silver III", "1v1", "Gold III",
     "https://ballchasing.com/replay/28bbe6a3-935b-42e6-a9aa-af5a67f2e0d1", 306.6851f,
     {{-2481.27f, -4170.4f, 17.05f}, {1374.69f, -284.65f, 0.26f}, {-0.0007f, 0.0f, -0.013f}, -175, -2147, -1},
     {{-1734.44f, -3181.37f, 120.4f}, {685.56f, -1150.41f, 48.26f}, {-0.7995f, 0.2279f, -5.9421f}, -2197, 12702, -7574}, 31.0f / 255.0f},
    {1, "Wide bouncing shot", "Gold II", "2v2", "Gold II",
     "https://ballchasing.com/replay/3f64607e-ce5e-46b9-be4e-ab010304f250", 112.2842f,
     {{965.97f, -4304.236f, 17.06f}, {131.45f, 593.15f, 0.2f}, {-0.0015f, -0.0063f, 0.84f}, -176, 14115, -1},
     {{1668.32f, -2493.64f, 404.09f}, {-607.28f, -827.48f, 471.11f}, {-5.5394f, 1.7903f, 1.4522f}, -6937, 22639, -30554}, 255.0f / 255.0f},
    {1, "Central low shot", "Gold III", "1v1", "Platinum III",
     "https://ballchasing.com/replay/b08fc1b2-c4ef-4661-8e20-1f7b0597e6e6", 57.1154f,
     {{653.81f, -4122.15f, 17.0f}, {-1034.09f, 523.07f, 0.42f}, {0.0f, 0.0f, -2.3688f}, -100, 27246, 0},
     {{19.89f, -3321.39f, 116.03f}, {197.13f, -1193.84f, 57.24f}, {-1.3183f, -0.3439f, 4.3877f}, 9383, 19696, 9012}, 217.0f / 255.0f},
    {1, "Track the long shot", "Platinum II", "2v2", "Platinum II",
     "https://ballchasing.com/replay/02101b8f-90fb-43b4-bd15-ff3d5a30c05c", 51.8908f,
     {{2153.731f, -762.337f, 17.0f}, {-1278.5f, -480.98f, 0.33f}, {0.0012f, 0.0002f, -0.1341f}, -100, -29207, -2},
     {{1841.47f, 1741.54f, 201.54f}, {-663.01f, -2482.09f, 672.69f}, {-3.8556f, -4.1668f, -1.9419f}, -7885, 29859, 6252}, 117.0f / 255.0f},
    {1, "Close-range cut", "Platinum II", "2v2", "Platinum II",
     "https://ballchasing.com/replay/02101b8f-90fb-43b4-bd15-ff3d5a30c05c", 103.843f,
     {{1760.63f, -4572.41f, 17.02f}, {-1956.75f, 236.44f, -0.06f}, {0.0012f, 0.0f, 1.746f}, -100, 31956, -2},
     {{689.13f, -3235.81f, 96.64f}, {-607.12f, -1355.14f, -119.41f}, {0.8315f, 1.6768f, 3.2015f}, -3511, -7670, -32511}, 168.0f / 255.0f},
    {1, "Turn and recover", "Gold II", "1v1", "Platinum II",
     "https://ballchasing.com/replay/ff3d57b2-71cf-4f0c-99f5-7ce0d9749d00", 142.9043f,
     {{1476.24f, 1200.73f, 17.02f}, {250.56f, -2286.31f, -0.12f}, {0.0002f, -0.0024f, -0.2409f}, -100, -15428, 0},
     {{3036.78f, 1102.55f, 98.3f}, {-767.85f, -1801.71f, 361.07f}, {-0.2533f, 1.1242f, -5.8882f}, 11066, 29755, -19189}, 108.0f / 255.0f},
    {2, "Low near-post shot", "Diamond II", "2v2", "Diamond II",
     "https://ballchasing.com/replay/37d34d06-0539-4636-8694-100a6bcb67b6", 49.1625f,
     {{-401.47f, -4072.52f, 17.01f}, {-462.18f, -192.42f, 0.31f}, {-0.0021f, 0.0026f, 0.9769f}, -103, -29443, -3},
     {{-799.02f, -3568.38f, 95.59f}, {397.7f, -541.61f, 624.84f}, {4.0058f, 2.9414f, -3.3617f}, -1465, -12491, 29298}, 255.0f / 255.0f},
    {2, "High central aerial", "Diamond II", "2v2", "Diamond II",
     "https://ballchasing.com/replay/37d34d06-0539-4636-8694-100a6bcb67b6", 204.8288f,
     {{63.408f, -3594.071f, 17.01f}, {-97.9f, -401.6f, 0.25f}, {-0.0021f, 0.0005f, 0.0014f}, -103, -18872, 0},
     {{-1544.56f, -1051.56f, 1016.83f}, {867.89f, -2255.19f, 26.19f}, {2.3295f, -4.3042f, -1.2813f}, 552, -30985, -3705}, 116.0f / 255.0f},
    {2, "Near-side challenge", "Platinum III", "1v1", "Diamond III",
     "https://ballchasing.com/replay/518ddb61-d66b-4ca1-9d12-f0c7470a913b", 58.5055f,
     {{1685.33f, -3433.93f, 17.01f}, {-137.48f, -435.96f, 0.27f}, {-0.0003f, 0.0002f, 0.5205f}, -99, -19790, -1},
     {{2358.63f, -2980.45f, 154.37f}, {-879.8f, -937.93f, 317.23f}, {0.0437f, -0.2056f, 4.4063f}, 11664, -12632, 17871}, 255.0f / 255.0f},
    {2, "Far-post recovery", "Diamond II", "1v1", "Champion II",
     "https://ballchasing.com/replay/d6ea838d-6d83-4f7b-b70c-ac2f931acd7c", 340.3747f,
     {{-231.102f, -4663.031f, 17.01f}, {-975.34f, 566.24f, 0.28f}, {-0.0031f, 0.0013f, -1.5501f}, -100, 26771, 0},
     {{-1163.83f, -3284.99f, 147.59f}, {443.08f, -1221.56f, 483.35f}, {-2.6004f, -0.9161f, 0.3537f}, -7921, 23322, 18046}, 57.0f / 255.0f},
    {2, "Reverse goal-line save", "Champion II", "2v2", "Champion II",
     "https://ballchasing.com/replay/f7cc1421-9660-4be7-9a3e-5356383bb5db", 125.3747f,
     {{1849.052f, -4546.477f, 17.01f}, {-688.59f, -762.29f, 0.26f}, {-0.0025f, -0.0013f, -2.3791f}, -100, -27717, -1},
     {{958.59f, -1786.06f, 165.27f}, {-233.09f, -1203.35f, 387.12f}, {-3.7762f, -1.2399f, -0.2465f}, 11544, -3672, 12891}, 72.0f / 255.0f},
    {3, "Driven aerial", "Champion II", "1v1", "Grand Champion I",
     "https://ballchasing.com/replay/761c1955-6bdb-45bc-8104-f2ab79d4e8de", 118.6131f,
     {{-295.417f, -2613.221f, 17.01f}, {-368.33f, -1532.45f, 0.26f}, {-0.0001f, -0.001f, 0.0513f}, -100, -18769, 1},
     {{1269.3f, -1662.54f, 681.19f}, {-626.85f, -1567.15f, 85.79f}, {0.1428f, 0.4338f, 1.0919f}, -4442, 30974, -8259}, 202.0f / 255.0f},
    {3, "Long aerial shot", "Grand Champion II", "2v2", "Grand Champion II",
     "https://ballchasing.com/replay/e04ad96a-829e-4249-b15a-af15c7f378e7", 323.8286f,
     {{2922.937f, -339.028f, 17.01f}, {-1230.68f, -1136.22f, 0.0f}, {-0.0003f, -0.0008f, 0.0242f}, -100, -24958, 1},
     {{2703.94f, 1649.23f, 390.34f}, {-1039.66f, -2414.84f, 400.44f}, {-4.0907f, 3.9434f, 1.9276f}, -1991, 24576, 27984}, 255.0f / 255.0f},
    {3, "Fast midfield shot", "Grand Champion III", "1v1", "Supersonic Legend",
     "https://ballchasing.com/replay/da9b9e46-489c-4a69-ad8a-d97d3b55e80e", 178.0513f,
     {{-1197.866f, -1318.079f, 17.01f}, {-228.92f, -968.49f, 0.29f}, {0.0009f, 0.0047f, -1.1247f}, -100, -18785, 0},
     {{-1572.59f, 372.33f, 230.91f}, {693.47f, -2618.66f, 440.44f}, {-2.7442f, -3.318f, -0.6065f}, -5837, -28505, 13015}, 144.0f / 255.0f},
    {3, "Close aerial save", "Supersonic Legend", "2v2", "Supersonic Legend",
     "https://ballchasing.com/replay/fb4d324c-3543-4877-bfec-71284cb8a1dd", 349.7538f,
     {{1416.61f, -4542.746f, 17.01f}, {-1087.45f, -682.45f, 0.27f}, {-0.0039f, -0.0029f, -1.5361f}, -100, -27597, 0},
     {{219.4f, -2122.45f, 768.26f}, {-17.23f, -1900.53f, -379.45f}, {0.7677f, -0.5784f, -0.1188f}, 9542, 7794, -22121}, 255.0f / 255.0f},
    {3, "High midfield aerial", "Supersonic Legend", "2v2", "Supersonic Legend",
     "https://ballchasing.com/replay/fb4d324c-3543-4877-bfec-71284cb8a1dd", 108.8154f,
     {{-1777.7840f, -3073.5890f, 17.0100f}, {564.7200f, -815.6900f, 0.2600f}, {-0.0010f, 0.0007f, 0.5968f}, -101, -9523, 2},
     {{-1280.6600f, -1014.6900f, 746.8400f}, {452.7800f, -2143.2600f, 139.9800f}, {-2.9044f, 1.4747f, 1.2542f}, 3043, 8260, 17547}, 255.0f / 255.0f},
}};
}
