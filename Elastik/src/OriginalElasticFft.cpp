#include "OriginalElasticFft.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace elastik_state {
namespace {

constexpr float pi = 0x1.921fb6p+1f;
constexpr float sqrt_half = 0x1.6a09e6p-1f;

void bit_reverse(float* data, int count) noexcept {
    int reversed = 0;
    for (int index = 0; index < count - 1; ++index) {
        if (index < reversed) std::swap(data[index], data[reversed]);
        int bit = count / 2;
        while (bit <= reversed) {
            reversed -= bit;
            bit /= 2;
        }
        reversed += bit;
    }
}

void adjacent_butterflies(float* data, int count) noexcept {
    for (int first = 0, stride = 4; first < count - 1; first = stride * 2 - 2, stride *= 4) {
        for (int index = first; index < count - 1; index += stride) {
            const float left = data[index];
            data[index] = left + data[index + 1];
            data[index + 1] = left - data[index + 1];
        }
    }
}

} // namespace

bool ElasticRealFft::initialize(int frames) {
    if (frames < 2 || frames > 65536 || (frames & (frames - 1))) return false;
    ElasticRealFft updated;
    updated.frames_ = frames;
    const int half_table = std::max(0, frames / 8 - 1);
    updated.sine_.resize(static_cast<std::size_t>(half_table) * 2);
    updated.cosine_.resize(updated.sine_.size());
    // The original rounds pi/(N/2) to float before widening to double. Its
    // third-harmonic step is then multiplied by 3 in double precision.
    const double step = static_cast<double>(pi / static_cast<float>(frames / 2));
    const double third_step = step * 3.0;
    for (int index = 0; index < half_table; ++index) {
        const double order = static_cast<double>(index + 1);
        updated.sine_[index] = static_cast<float>(std::sin(step * order));
        updated.cosine_[index] = static_cast<float>(std::cos(step * order));
        updated.sine_[index + half_table] = static_cast<float>(std::sin(third_step * order));
        updated.cosine_[index + half_table] = static_cast<float>(std::cos(third_step * order));
    }
    *this = std::move(updated);
    return true;
}

bool ElasticRealFft::forward(float* data, std::size_t count) const noexcept {
    if (!frames_ || !data || count != static_cast<std::size_t>(frames_)) return false;
    const int n = frames_;
    bit_reverse(data, n);
    adjacent_butterflies(data, n);
    int table_step = n / 4;
    int width = 2;
    for (int remaining = n; remaining > 2; remaining /= 2) {
        width *= 2;
        const int quarter = width / 4;
        const int eighth = width / 8;
        for (int first = 0, stride = width * 2; first < n; first = stride * 2 - width, stride *= 4) {
            for (int base = first; base < n; base += stride) {
                const int two = base + quarter * 2;
                const int three = two + quarter;
                const float high = data[three];
                const float low = data[two];
                const float sum = high + low;
                data[three] = high - low;
                data[two] = data[base] - sum;
                data[base] = sum + data[base];
                if (quarter != 1) {
                    const int upper = two + eighth;
                    const int last = upper + quarter;
                    const int middle = base + eighth + quarter;
                    const float a = data[upper];
                    const float b = data[last];
                    const float summed = (a + b) * sqrt_half;
                    const float difference = (a - b) * sqrt_half;
                    data[last] = data[middle] - summed;
                    data[upper] = -data[middle] - summed;
                    data[middle] = data[base + eighth] - difference;
                    data[base + eighth] = difference + data[base + eighth];
                }
            }
        }
        int table_index = 0;
        for (int order = 2; order <= eighth; ++order) {
            table_index += table_step;
            const float c1 = cosine_[table_index - 1];
            const float s1 = sine_[table_index - 1];
            const float c3 = cosine_[n / 8 - 2 + table_index];
            const float s3 = sine_[n / 8 - 2 + table_index];
            for (int first = 0, stride = width * 2; first < n; first = stride * 2 - width, stride *= 4) {
                for (int base = first; base < n; base += stride) {
                    const int one = base + order - 1;
                    const int two = one + quarter;
                    const int three = two + quarter;
                    const int four = three + quarter;
                    const int mirror = base + quarter - order + 1;
                    const int mirror_two = mirror + quarter;
                    const int mirror_three = mirror_two + quarter;
                    const int mirror_four = mirror_three + quarter;
                    const float a = data[three];
                    const float b = data[mirror_three];
                    const float real1 = c1 * a + s1 * b;
                    const float imag1 = c1 * b - a * s1;
                    const float c = data[four];
                    const float d = data[mirror_four];
                    const float real3 = c3 * c + s3 * d;
                    const float imag3 = c3 * d - c * s3;
                    const float sum_real = real1 + real3;
                    const float sum_imag = imag1 + imag3;
                    const float diff_real = real1 - real3;
                    const float diff_imag = imag1 - imag3;
                    const float left_mirror = data[mirror_two];
                    data[three] = sum_imag - left_mirror;
                    data[mirror_four] = sum_imag + left_mirror;
                    const float left_two = data[two];
                    data[mirror_three] = -left_two - diff_real;
                    data[four] = left_two - diff_real;
                    const float left_one = data[one];
                    data[mirror_two] = left_one - sum_real;
                    data[one] = sum_real + left_one;
                    const float left = data[mirror];
                    data[mirror] = left - diff_imag;
                    data[two] = diff_imag + left;
                }
            }
        }
        table_step /= 2;
    }
    const float gain = 1.0f / static_cast<float>(n / 2);
    for (int index = 0; index < n; ++index) data[index] = gain * data[index];
    return true;
}

bool ElasticRealFft::inverse(float* data, std::size_t count) const noexcept {
    if (!frames_ || !data || count != static_cast<std::size_t>(frames_)) return false;
    const int n = frames_;
    int wide = n * 2;
    int table_step = 1;
    for (int remaining = n; remaining > 2; remaining /= 2) {
        const int width = wide / 2;
        const int quarter = wide / 8;
        const int eighth = wide / 16;
        for (int first = 0, stride = wide; first < n - 1; first = stride * 2 - width, stride *= 4) {
            for (int base = first; base < n; base += stride) {
                const int one = base + quarter;
                const int two = one + quarter;
                const int three = two + quarter;
                const float a = data[base];
                const float b = data[two];
                const float difference = a - b;
                data[base] = a + b;
                data[one] = data[one] + data[one];
                data[two] = -2.0f * data[three] + difference;
                data[three] = difference + (data[three] + data[three]);
                if (quarter != 1) {
                    const int upper = one + eighth;
                    const int low = base + eighth;
                    const int last = three + eighth;
                    const int middle = two + eighth;
                    const float c = data[upper];
                    const float d = data[low];
                    const float diff = (c - d) * sqrt_half;
                    const float sum = (data[last] + data[middle]) * sqrt_half;
                    data[low] = c + d;
                    data[upper] = data[last] - data[middle];
                    const float x = -sum - diff;
                    data[middle] = x + x;
                    const float y = diff - sum;
                    data[last] = y + y;
                }
            }
        }
        int table_index = 0;
        for (int order = 2; order <= eighth; ++order) {
            table_index += table_step;
            const float c1 = cosine_[table_index - 1];
            const float s1 = sine_[table_index - 1];
            const float c3 = cosine_[n / 8 - 2 + table_index];
            const float s3 = sine_[n / 8 - 2 + table_index];
            for (int first = 0, stride = wide; first < n - 1; first = stride * 2 - width, stride *= 4) {
                for (int base = first; base < n; base += stride) {
                    const int one = base + order - 1;
                    const int two = one + quarter;
                    const int three = two + quarter;
                    const int four = three + quarter;
                    const int mirror = base + quarter - order + 1;
                    const int mirror_two = mirror + quarter;
                    const int mirror_three = mirror_two + quarter;
                    const int mirror_four = mirror_three + quarter;
                    const float a = data[one];
                    const float b = data[mirror_two];
                    const float diff_real = a - b;
                    data[one] = a + b;
                    const float c = data[mirror];
                    const float d = data[two];
                    const float diff_imag = c - d;
                    data[mirror] = c + d;
                    const float e = data[mirror_four];
                    const float f = data[three];
                    const float sum_mirror = e + f;
                    data[mirror_two] = e - f;
                    const float g = data[four];
                    const float h = data[mirror_three];
                    const float sum = g + h;
                    data[two] = g - h;
                    const float real1 = diff_real - sum;
                    const float real3 = diff_real + sum;
                    const float imag1 = diff_imag - sum_mirror;
                    const float imag3 = diff_imag + sum_mirror;
                    data[three] = c1 * real1 + s1 * imag1;
                    data[mirror_three] = real1 * s1 - imag1 * c1;
                    data[four] = c3 * real3 - s3 * imag3;
                    data[mirror_four] = imag3 * c3 + real3 * s3;
                }
            }
        }
        table_step *= 2;
        wide = width;
    }
    adjacent_butterflies(data, n);
    bit_reverse(data, n);
    return true;
}

} // namespace elastik_state
