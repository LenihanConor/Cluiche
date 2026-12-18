// Weather testbed reopen-section text (Feature 2): what a Hard check's `reopenSection` names on a Fail, exactly as the
// spec table ("The nine tests as checks", Reopen column) words it. Defined once, as UTF-8 byte escapes (the section sign
// is C2 A7, the en dash E2 80 93) so no editor or compiler code page can damage it. Test 7's `years_differ` has none.
#pragma once

namespace CoW {
namespace WeatherTestbed {
namespace Reopen {

constexpr const char* kA4S2 = "A4 \xC2\xA7" "2";                                          // Test 3
constexpr const char* kA4S3 = "A4 \xC2\xA7" "3";                                          // Test 4, Test 7 seasonal_shape
constexpr const char* kA4S3ToS4 = "A4 \xC2\xA7" "3\xE2\x80\x93\xC2\xA7" "4";               // Test 1
constexpr const char* kA4S4ToS6 = "A4 \xC2\xA7" "4\xE2\x80\x93\xC2\xA7" "6";               // Test 6
constexpr const char* kA4S5 = "A4 \xC2\xA7" "5";                                          // Test 2
constexpr const char* kA4S7 = "A4 \xC2\xA7" "7";                                          // Test 5
constexpr const char* kBoundary = "DraoiHexWorldWeather boundary";                       // Test 8
constexpr const char* kIterationOrder = "RNG/iteration order";                           // Test 9

}  // namespace Reopen
}  // namespace WeatherTestbed
}  // namespace CoW
