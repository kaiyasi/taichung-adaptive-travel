# Taichung Adaptive Travel

A terminal trip planner for Taichung, written in C++17 for the Programming Design course (Group 13).

You pick a region, a starting point, how you get around and how much time you have. The program then asks up to 13 multiple-choice questions to figure out what kind of traveller you are (nature, culture, food, urban, art) and builds a one-day route that fits your time.

- 449 attractions across all 29 districts, from the Taichung City Government open data
- Route search over walking, bike, scooter, car, bus, TRA and MRT travel-time estimates
- Questions are worded by Cloudflare Workers AI when a token is set; otherwise a built-in question set is used
- After the report you can change one input (time, mode, region) or switch to the runner-up route

## Build

Needs CMake 3.16+, a C++17 compiler and OpenSSL. nlohmann/json and cpp-httplib are fetched by CMake.

```sh
cmake -S . -B build
cmake --build build --parallel
```

## Run

Run from the project root so `data/` can be found:

```sh
./build/TaichungAdaptiveTravel
```

It works without any configuration. Optional environment variables:

| Variable | Purpose |
| --- | --- |
| `CF_ACCOUNT_ID`, `CF_API_TOKEN` | Cloudflare Workers AI credentials for generated questions and the trip brief |
| `CF_API_TOKEN_FILE` | Read the token from a file instead |
| `STATS_DIR` | Directory for the session / feedback log (disabled when unset) |
| `STATS_KEYWORD` | Typing this at the first prompt opens the statistics panel (disabled when unset) |
| `NO_COLOR` | Turn off colors |

## Layout

```
include/, src/
  core/        session flow
  attraction/  catalog loading
  question/    question selection and AI wording
  profile/     user profile and preference scoring (src/preference)
  route/       route search and travel-time model
  brief/       AI-written trip intro
  ui/          terminal output and stats panel
  stats/       event log and API usage
  common/      locations and region/district mapping
data/          attractions, TRA/MRT stations, MRT segments
```

More detail: [GAME-FLOW.md](GAME-FLOW.md), [ROUTE-PLANNING-SPEC.md](ROUTE-PLANNING-SPEC.md), [AI-QUESTION-PROMPT.md](AI-QUESTION-PROMPT.md).

## Data

Attraction data comes from the [Taichung City Government attraction dataset](https://data.gov.tw/en/datasets/85008) under the Open Government Data License v1.0. Planning scores and visit durations are our own estimates. Opening hours are from the June 2026 listing and may be out of date.
