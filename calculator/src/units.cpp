// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "units.hpp"

#include <string_view>

// Only marks them for the translators; the window translates.
#define N_(text) text

namespace nexo {

namespace {

constexpr Unit kLength[] = {
    {N_("metres"), "m", "1"}, {N_("kilometres"), "km", "1000"}, {N_("centimetres"), "cm", "0.01"}, {N_("millimetres"), "mm", "0.001"},
    {N_("micrometres"), "µm", "1e-6"}, {N_("nanometres"), "nm", "1e-9"}, {N_("inches"), "in", "0.0254"}, {N_("feet"), "ft", "0.3048"},
    {N_("yards"), "yd", "0.9144"}, {N_("miles"), "mi", "1609.344"}, {N_("nautical miles"), "nmi", "1852"},
    {N_("light-years"), "ly", "9460730472580800"}};
constexpr Unit kMass[] = {
    {N_("kilograms"), "kg", "1"}, {N_("grams"), "g", "0.001"}, {N_("milligrams"), "mg", "1e-6"}, {N_("tonnes"), "t", "1000"},
    {N_("decagrams"), "dag", "0.01"}, {N_("pounds"), "lb", "0.45359237"}, {N_("ounces"), "oz", "0.028349523125"},
    {N_("stones"), "st", "6.35029318"}, {N_("carats"), "ct", "0.0002"}};
constexpr Unit kTemperature[] = {{N_("degrees Celsius"), "°C", "1", "273.15"},
                                 {N_("degrees Fahrenheit"), "°F", "5/9", "255.37222222222222222222222222222222222222222222222222222222222222222222222222222"},
                                 {N_("kelvins"), "K", "1"}};
constexpr Unit kArea[] = {
    {N_("square metres"), "m²", "1"}, {N_("square kilometres"), "km²", "1e6"}, {N_("square centimetres"), "cm²", "0.0001"},
    {N_("square millimetres"), "mm²", "1e-6"}, {N_("ares"), "a", "100"}, {N_("hectares"), "ha", "10000"},
    {N_("acres"), "ac", "4046.8564224"}, {N_("square feet"), "ft²", "0.09290304"}, {N_("square inches"), "in²", "0.00064516"},
    {N_("square miles"), "mi²", "2589988.110336"}};
constexpr Unit kVolume[] = {
    {N_("litres"), "l", "1"}, {N_("millilitres"), "ml", "0.001"}, {N_("cubic metres"), "m³", "1000"}, {N_("cubic centimetres"), "cm³", "0.001"},
    {N_("US gallons"), "gal", "3.785411784"}, {N_("imperial gallons"), "imp gal", "4.54609"}, {N_("US pints"), "pt", "0.473176473"},
    {N_("US cups"), "cup", "0.2365882365"}, {N_("US fluid ounces"), "fl oz", "0.0295735295625"}, {N_("teaspoons"), "tsp", "0.005"},
    {N_("tablespoons"), "tbsp", "0.015"}, {N_("cubic feet"), "ft³", "28.316846592"}, {N_("barrels of oil"), "bbl", "158.987294928"}};
constexpr Unit kSpeed[] = {{N_("kilometres per hour"), "km/h", "1/3.6"}, {N_("metres per second"), "m/s", "1"}, {N_("miles per hour"), "mph", "0.44704"},
                           {N_("knots"), "kn", "1852/3600"}, {N_("feet per second"), "ft/s", "0.3048"}, {N_("speed of light"), "c", "299792458"}};
constexpr Unit kTime[] = {
    {N_("seconds"), "s", "1"}, {N_("milliseconds"), "ms", "0.001"}, {N_("microseconds"), "µs", "1e-6"}, {N_("nanoseconds"), "ns", "1e-9"},
    {N_("minutes"), "min", "60"}, {N_("hours"), "h", "3600"}, {N_("days"), "d", "86400"}, {N_("weeks"), "wk", "604800"},
    {N_("years of 365.25 days"), "a", "31557600"}};
constexpr Unit kData[] = {
    {N_("bytes"), "B", "1"}, {N_("bits"), "bit", "0.125"}, {N_("kilobytes"), "kB", "1e3"}, {N_("megabytes"), "MB", "1e6"},
    {N_("gigabytes"), "GB", "1e9"}, {N_("terabytes"), "TB", "1e12"}, {N_("kibibytes"), "KiB", "1024"}, {N_("mebibytes"), "MiB", "1048576"},
    {N_("gibibytes"), "GiB", "1073741824"}, {N_("tebibytes"), "TiB", "1099511627776"}, {N_("megabits"), "Mbit", "125000"},
    {N_("gigabits"), "Gbit", "125000000"}};
constexpr Unit kEnergy[] = {{N_("joules"), "J", "1"}, {N_("kilojoules"), "kJ", "1000"}, {N_("calories"), "cal", "4.184"},
                            {N_("kilocalories"), "kcal", "4184"}, {N_("watt-hours"), "Wh", "3600"}, {N_("kilowatt-hours"), "kWh", "3600000"},
                            {N_("electronvolts"), "eV", "1.602176634e-19"}, {N_("British thermal units"), "BTU", "1055.05585262"}};
constexpr Unit kPower[] = {{N_("watts"), "W", "1"}, {N_("kilowatts"), "kW", "1000"}, {N_("megawatts"), "MW", "1e6"},
                           {N_("metric horsepower"), "PS", "735.49875"}, {N_("mechanical horsepower"), "hp", "745.69987158227022"}};
constexpr Unit kPressure[] = {{N_("pascals"), "Pa", "1"}, {N_("hectopascals"), "hPa", "100"}, {N_("kilopascals"), "kPa", "1000"},
                              {N_("bars"), "bar", "100000"}, {N_("atmospheres"), "atm", "101325"},
                              {N_("millimetres of mercury"), "mmHg", "133.322387415"}, {N_("pounds per square inch"), "psi", "6894.757293168361"}};
constexpr Unit kAngle[] = {{N_("degrees"), "°", "1"}, {N_("radians"), "rad", "57.295779513082320876798154814105170332405472466564321549160243861"},
                           {N_("gradians"), "gon", "0.9"}, {N_("turns"), "tr", "360"}, {N_("minutes of arc"), "′", "1/60"},
                           {N_("seconds of arc"), "″", "1/3600"}};

constexpr UnitKind kKinds[] = {
    {"length", N_("Length"), kLength}, {"mass", N_("Mass"), kMass}, {"temperature", N_("Temperature"), kTemperature},
    {"area", N_("Area"), kArea}, {"volume", N_("Volume"), kVolume}, {"speed", N_("Speed"), kSpeed}, {"time", N_("Time"), kTime},
    {"data", N_("Data"), kData}, {"energy", N_("Energy"), kEnergy}, {"power", N_("Power output"), kPower}, {"pressure", N_("Pressure"), kPressure},
    {"angle", N_("Angle"), kAngle}};

struct Ratio {
  Real above = 1, below = 1;
};
Ratio ratio(std::string_view text) {
  const std::size_t slash = text.find('/');
  if (slash == std::string_view::npos) return {Real(text), 1};
  return {Real(text.substr(0, slash)), Real(text.substr(slash + 1))};
}

}  // namespace

std::span<const UnitKind> unit_kinds() { return kKinds; }

Real convert(const Real &amount, const Unit &from, const Unit &to) {
  if (&from == &to) return amount;
  const Ratio a = ratio(from.factor), b = ratio(to.factor);
  // Multiplied first, so what comes out even stays exact.
  const Real first = amount * a.above * b.below, second = a.below * b.above;
  const Real shift = (Real(std::string_view(from.zero)) - Real(std::string_view(to.zero))) * b.below / b.above;
  return kept(first / second + shift);
}

}  // namespace nexo
