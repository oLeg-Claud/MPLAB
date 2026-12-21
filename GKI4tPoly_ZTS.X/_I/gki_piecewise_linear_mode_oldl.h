#ifndef GKI_PIECEWISE_LINEAR_MODEL_H
#define GKI_PIECEWISE_LINEAR_MODEL_H

#include <stddef.h>
#include <stdint.h>

#ifdef USE_RTC
#include <DataRtc.h> // данные для метаданных
#else
#include <Data.h> // данные для метаданных  update build events !!
#endif

using namespace adxl356gk_v2;


static const uint8_t GKI_PACKED_MIN_NODES = 5;
static const uint8_t GKI_PACKED_MAX_NODES = 10;
static const uint8_t GKI_PACKED_MAX_COEFFICIENTS =
    2 * GKI_PACKED_MAX_NODES + 4;
static const uint8_t GKI_AXIS_COUNT = 3;
static const size_t GKI_PACKED_BINARY_SIZE = 626;

//struct GkiVector3f {
//    float x;
//    float y;
//    float z;
//};

typedef struct __attribute__((packed))
{
    uint8_t node_count;
    uint8_t coefficient_count;
    float acc_scale;
    float mag_scale;
    float nodes[GKI_PACKED_MAX_NODES];
    float acc[GKI_AXIS_COUNT][GKI_PACKED_MAX_COEFFICIENTS];
    float mag[GKI_AXIS_COUNT][GKI_PACKED_MAX_COEFFICIENTS];
} GkiPackedLinearModel;

#define model_ (*(GkiPackedLinearModel*)0x8400)

//static_assert(sizeof(float) == 4, "GKI format requires IEEE-754 float32");
//static_assert(sizeof(GkiPackedLinearModel) == GKI_PACKED_BINARY_SIZE,
//              "GKI packed-model layout mismatch");

class GkiPiecewiseLinearCorrector {
public:

    Dat_m_t correct_acc(float temperature,
                            const Dat_m_t& raw) const;
     
    Dat_m_t correct_mag(float temperature,
                            const Dat_m_t& raw) const;
//    void correct_all(float temperature,
//                     const Dat_m_t& raw_acc,
//                     const Dat_m_t& raw_mag,
//                     Dat_m_t& corrected_acc,
//                     Dat_m_t& corrected_mag) const;

private:
    Dat_m_t correct_sensor(
        float temperature,
        const Dat_m_t& raw,
        float scale,
        const float coefficients[GKI_AXIS_COUNT]
                                [GKI_PACKED_MAX_COEFFICIENTS]) const;

//    const GkiPackedLinearModel& model_;
};

inline Dat_m_t GkiPiecewiseLinearCorrector::correct_sensor(
    float temperature,
    const Dat_m_t& raw,
    float scale,
    const float coefficients[GKI_AXIS_COUNT]
                            [GKI_PACKED_MAX_COEFFICIENTS]) const {
    const uint8_t n = model_.node_count;
    uint8_t left = 0;
    uint8_t right = 0;
    float u = 0.0F;

    if (temperature <= model_.nodes[0]) {
        left = right = 0;
    } else if (temperature >= model_.nodes[n - 1]) {
        left = right = static_cast<uint8_t>(n - 1);
    } else {
        while (temperature > model_.nodes[left + 1]) {
            ++left;
        }
        right = static_cast<uint8_t>(left + 1);
        u = (temperature - model_.nodes[left]) /
            (model_.nodes[right] - model_.nodes[left]);
    }

    float tau = 2.0F * (temperature - model_.nodes[0]) /
                (model_.nodes[n - 1] - model_.nodes[0]) - 1.0F;
    if (tau < -1.0F) {
        tau = -1.0F;
    } else if (tau > 1.0F) {
        tau = 1.0F;
    }

    const uint8_t offset_index = static_cast<uint8_t>(n + 4);
    const float raw_value[3] = {raw.X, raw.Y, raw.Z};
    float corrected[3];
    static const uint8_t first_cross_axis[3] = {1, 0, 0};
    static const uint8_t second_cross_axis[3] = {2, 2, 1};

    for (uint8_t axis = 0; axis < GKI_AXIS_COUNT; ++axis) {
        float diagonal;
        float offset;
        if (left == right) {
            diagonal = coefficients[axis][left];
            offset = coefficients[axis][offset_index + left];
        } else {
            diagonal = coefficients[axis][left] * (1.0F - u) +
                       coefficients[axis][right] * u;
            offset = coefficients[axis][offset_index + left] * (1.0F - u) +
                     coefficients[axis][offset_index + right] * u;
        }
        const float first_cross = coefficients[axis][n] +
                                  coefficients[axis][n + 1] * tau;
        const float second_cross = coefficients[axis][n + 2] +
                                   coefficients[axis][n + 3] * tau;
        corrected[axis] = raw_value[axis] / scale * diagonal +
                          raw_value[first_cross_axis[axis]] / scale *
                              first_cross +
                          raw_value[second_cross_axis[axis]] / scale *
                              second_cross + offset;
    }
    Dat_m_t result = {corrected[0], corrected[1], corrected[2]};
    return result;
}

inline Dat_m_t GkiPiecewiseLinearCorrector::correct_acc(
    float temperature, const Dat_m_t& raw) const {
    return correct_sensor(temperature, raw, model_.acc_scale, model_.acc);
}

inline Dat_m_t GkiPiecewiseLinearCorrector::correct_mag(
    float temperature, const Dat_m_t& raw) const {
    return correct_sensor(temperature, raw, model_.mag_scale, model_.mag);
}

//inline void GkiPiecewiseLinearCorrector::correct_all(
//    float temperature,
//    const Dat_m_t& raw_acc,
//    const Dat_m_t& raw_mag,
//    Dat_m_t& corrected_acc,
//    Dat_m_t& corrected_mag) const {
//    corrected_acc = correct_acc(temperature, raw_acc);
//    corrected_mag = correct_mag(temperature, raw_mag);
//}

#endif
