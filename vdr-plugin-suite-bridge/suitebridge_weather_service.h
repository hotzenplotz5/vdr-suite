// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VDR_SUITE_BRIDGE_WEATHER_SERVICE_H
#define VDR_SUITE_BRIDGE_WEATHER_SERVICE_H
#include <string>
#include <ctime>
#include <vector>

// Native ABI mirror from weatherforecast services.h:
// forecast: upstream 2976a4b99fef8f577127f08e82e05dde1383917f
// config read: candidate 45a41f86045787a93ec5cb0786c3439f82ce5ca7.
// Keep native names, types and layout. No build/link dependency on provider.
struct cServiceWeatherPointV1 {
    std::time_t timeStamp = 0;            // Unix time in seconds
    float temperature = 0;                // degrees Celsius
    float apparentTemperature = 0;        // degrees Celsius
    float minTemperature = 0;             // degrees Celsius
    float maxTemperature = 0;             // degrees Celsius
    std::string summary;
    std::string icon;                     // existing forecast.io-compatible icon name
    float precipitationAmount = 0;        // mm per source period
    float precipitationProbability = 0;   // 0..1
    std::string precipitationType;
    float humidity = 0;                   // 0..1
    float windSpeed = 0;                  // km/h
    int windBearing = 0;                  // degrees
    float visibility = 0;                 // km
    float cloudCover = 0;                 // 0..1
    float pressure = 0;                   // hPa
    std::time_t sunrise = 0;              // Unix time, only current weather and today, else 0
    std::time_t sunset = 0;               // Unix time, only current weather and today, else 0
};

struct cServiceWeatherForecastV1 {
    bool hasCurrent = false;
    bool currentIsForecast = false;              // true if a forecast step substitutes for current weather
    cServiceWeatherPointV1 current;
    std::vector<cServiceWeatherPointV1> hourly;  // up to 16 three-hour steps
    std::vector<cServiceWeatherPointV1> daily;   // available day summaries, including today
};

// Service ID: "Weatherforecast-GetConfig-v1.0"
// Read-only configuration, never contains the stored API key.
struct cServiceWeatherConfigV1 {
    std::string city;
    float latitude = 0;
    float longitude = 0;
    int updateInterval = 30; // minutes
    bool apiKeyConfigured = false;
    bool refreshPending = false;
};

enum class eWeatherConfigResultV1 {
    notApplied, applied, invalidInput, saveFailed, wrongThread
};

// Service ID: "Weatherforecast-SetConfig-v1.0"
// Call on VDR's main thread (SetupStore / Setup.Save ownership).
// Only explicitly selected fields are modified. The response never echoes the key.
struct cServiceWeatherConfigUpdateV1 {
    bool setLocation = false;
    std::string city;
    float latitude = 0;
    float longitude = 0;
    bool setInterval = false;
    int updateInterval = 30;
    bool replaceApiKey = false;
    std::string apiKey; // input only; a blank field without replaceApiKey preserves the key
    eWeatherConfigResultV1 result = eWeatherConfigResultV1::notApplied;
    cServiceWeatherConfigV1 config;
};

#endif
