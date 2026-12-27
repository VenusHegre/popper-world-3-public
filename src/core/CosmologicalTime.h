#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace core {

    struct GregorianDateTime {
        int64_t year = 2000; // 天文紀年法：0 = 西元前 1 年 (1 BCE), -1 = 2 BCE
        int month = 1;
        int day = 1;
        int hour = 12;
        int minute = 0;
        int sub_step = 0;    // 同一日內展開的多個步進節點索引
    };

    class CosmologicalTimeMapper {
    public:
        static constexpr double kBigBangYearsAgo = 1.38e10; // 138 億年前
        static constexpr double kJ2000JulianDay = 2451545.0; // 2000-01-01 12:00 TT
        static constexpr double kDaysPerJulianYear = 365.25;

        // 對數滑桿 u in [0.0, 1.0] <-> 距今多少年 (0.0 = 138億年前, 1.0 = 當代)
        static double SliderToYearsAgo(double u) noexcept {
            const double clamped = std::clamp(u, 0.0, 1.0);
            if (clamped >= 0.999999) return 0.0;
            const double log_max = std::log10(kBigBangYearsAgo + 1.0);
            const double years = std::pow(10.0, (1.0 - clamped) * log_max) - 1.0;
            return std::clamp(years, 0.0, kBigBangYearsAgo);
        }

        static double YearsAgoToSlider(double years_ago) noexcept {
            const double clamped = std::clamp(years_ago, 0.0, kBigBangYearsAgo);
            const double log_max = std::log10(kBigBangYearsAgo + 1.0);
            return std::clamp(1.0 - (std::log10(clamped + 1.0) / log_max), 0.0, 1.0);
        }

        static double YearsAgoToJulianDay(double years_ago, double ref_year = 2000.0) noexcept {
            const double target_year = ref_year - years_ago;
            return kJ2000JulianDay + (target_year - 2000.0) * kDaysPerJulianYear;
        }

        static double JulianDayToYearsAgo(double jd, double ref_year = 2000.0) noexcept {
            const double year = 2000.0 + (jd - kJ2000JulianDay) / kDaysPerJulianYear;
            return std::max(0.0, ref_year - year);
        }

        // 格里曆轉儒略日 (Fliegel & Van Flandern 演算法，支援負數天文紀年)
        static double GregorianToJulianDay(const GregorianDateTime& dt) noexcept {
            const int64_t y = dt.year;
            const int64_t m = dt.month;
            const int64_t d = dt.day;
            const int64_t a = (14 - m) / 12;
            const int64_t y_adj = y + 4800 - a;
            const int64_t m_adj = m + 12 * a - 3;
            const int64_t jdn = d + (153 * m_adj + 2) / 5 + 365 * y_adj + y_adj / 4 - y_adj / 100 + y_adj / 400 - 32045;
            const double frac = (static_cast<double>(dt.hour) - 12.0) / 24.0 + static_cast<double>(dt.minute) / 1440.0;
            return static_cast<double>(jdn) + frac;
        }

        // 儒略日轉格里曆
        static GregorianDateTime JulianDayToGregorian(double jd, int sub_step = 0) noexcept {
            const double jd_shifted = jd + 0.5;
            const int64_t z = static_cast<int64_t>(std::floor(jd_shifted));
            const double f = jd_shifted - static_cast<double>(z);
            int64_t a = z;
            if (z >= 2299161) {
                const int64_t alpha = static_cast<int64_t>(std::floor((static_cast<double>(z) - 1867216.25) / 36524.25));
                a = z + 1 + alpha - (alpha / 4);
            }
            const int64_t b = a + 1524;
            const int64_t c = static_cast<int64_t>(std::floor((static_cast<double>(b) - 122.1) / 365.25));
            const int64_t d = static_cast<int64_t>(std::floor(365.25 * static_cast<double>(c)));
            const int64_t e = static_cast<int64_t>(std::floor(static_cast<double>(b - d) / 30.6001));

            GregorianDateTime out{};
            out.day = static_cast<int>(b - d - static_cast<int64_t>(std::floor(30.6001 * static_cast<double>(e))));
            out.month = static_cast<int>((e < 14) ? (e - 1) : (e - 13));
            out.year = (out.month > 2) ? (c - 4716) : (c - 4715);
            const double total_mins = std::round(f * 1440.0);
            out.hour = static_cast<int>(total_mins / 60.0) % 24;
            out.minute = static_cast<int>(total_mins) % 60;
            out.sub_step = sub_step;
            return out;
        }

        // 六十干支紀日換算（基準：JDN 2451545 = 2000-01-01 為戊午日，序號 54）
        static std::string FormatGanZhiDay(double jd) {
            static constexpr std::array<const char*, 10> kStems{ "甲","乙","丙","丁","戊","己","庚","辛","壬","癸" };
            static constexpr std::array<const char*, 12> kBranches{ "子","丑","寅","卯","辰","巳","午","未","申","酉","戌","亥" };
            const int64_t jdn = static_cast<int64_t>(std::floor(jd + 0.5));
            int64_t idx = (jdn + 49) % 60;
            if (idx < 0) idx += 60;
            return std::string(kStems.at(static_cast<size_t>(idx % 10))) + kBranches.at(static_cast<size_t>(idx % 12)) + "日";
        }

        // 輸出標準 EDTF (Extended Date/Time Format) 字串（含同日內步進標記）
        static std::string FormatEdtf(double jd, int sub_step = 0) {
            const GregorianDateTime dt = JulianDayToGregorian(jd, sub_step);
            char buf[96];
            if (dt.year < -10000) {
                std::snprintf(buf, sizeof(buf), "Y%lld", static_cast<long long>(dt.year));
            } else {
                std::snprintf(buf, sizeof(buf), "%04lld-%02d-%02dT%02d:%02d#S%d",
                    static_cast<long long>(dt.year), dt.month, dt.day, dt.hour, dt.minute, dt.sub_step);
            }
            return std::string(buf);
        }
    };

} // namespace core