#pragma once
#include <array>
#include <vector>
#include <cstdint>

namespace Aica {
// One shared stereo insertion bus, placed before the system effects.
// Register numbers are the low byte of 40 03 xx.
class GsInsert {
    struct Filter {
        double integrator = 0, memory = 0;
        double Run(double input, double hz, double q, bool band);
    };
    struct Lane {
        Filter filter[8];
        double low[10]{}, ph[6]{}, feedback = 0, envelope = 0, held = 0, radio = 0;
        double Low(double x, int state, double hz);
        double Color(double x, int lo, int hi, double lf = 300, double hf = 4500);
        double Peak(double x, int n, int freq, int q, int gain);
        double Drive(double x, int drive, bool distortion, int amp, bool cabinet);
        double Compress(double x, int attack, int sustain);
        double Phaser(double x, int manual, int depth, int res, int mix, double wave);
        double Wah(double x, int mode, int manual, int peak, int depth, double wave, int sense = 0);
    } lane[2];
    struct Memory {
        std::vector<float> samples = std::vector<float>(65536);
        unsigned head = 0, valid = 0;
        void Push(double x);
        double Read(double ms) const;
    } history[2][2];
    int control[2]{}, target[2]{};
    double phase[8]{}, rotor[2]{}, tapTime[2]{}, feed[2]{}, room[2][4]{};
    unsigned frame = 0, seed = 1, tail = 0;
    double Osc(int id, double hz, double offset = 0);
    double Noise();
    void Update();
    void Select(int type);

  public:
    void Clear();
    int type = 0;
    std::array<int, 32> reg{}, value{};
    static const wchar_t *Name(int type);
    void Reset();
    bool Write(int address, const uint8_t *bytes, int length, bool apply);
    void Control(int source, int amount);
    void Step(int &left, int &right);
};
} // namespace Aica
