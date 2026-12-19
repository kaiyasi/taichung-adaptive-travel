# Route Planning

## Goal

Keep a user's selected broad Taichung region fixed while planning across its constituent districts. Estimate all travel legs from the actual origin and return the best route even when it exceeds the available time.

## Region model

The application offers four planning regions. Their district assignments follow the [Taichung City Government regional map](https://www.rdec.taichung.gov.tw/media/260527/811217115714.pdf) and are centralized in `include/common/TaichungRegion.hpp`.

| Planning region | Districts |
| --- | --- |
| Central City | Central, East, West, South, North |
| Tun Districts | Xitun, Beitun, Nantun, Taiping, Dali, Wufeng, Wuri |
| Mountain Line | Fengyuan, Houli, Shengang, Daya, Tanzi, Shigang, Dongshi, Xinshe, Heping |
| Coastal Line | Dajia, Daan, Waipu, Qingshui, Wuqi, Shalu, Longjing, Dadu |

## Requirements

1. `TravelContext.preferredRegion` names one of the four planning regions. A valid selected region is a hard attraction filter; matching is case-insensitive. The planner never substitutes another region.
2. Attractions from any district assigned to the selected region are eligible. Attractions from other regions must never enter the route, regardless of preference score, transportation mode, origin, or available time.
3. With no preferred region, choose the region containing the attraction with the highest preference match. Break a match tie by estimated travel time from the origin when one is available.
4. The origin is selected from named Taichung starting points; the interface never asks the user to provide coordinates. If traveling to Taichung by TRA train or HSR, use the corresponding Taichung station. For bus, car, or another arrival mode, ask the user to select a named Taichung starting point. Include the origin-to-first-attraction leg.
5. Include every attraction-to-attraction travel leg and each attraction's visit duration in route totals.
6. Route length is set by time, not by a stop count. A route fits when its total (travel plus visit) is within available time +/-10% (at least 15 minutes). Among routes that fit, prefer the highest score: the average stop match (so extra stops earn nothing by themselves) plus a closeness bonus of up to 0.2 for a total near the available time, minus 0.001 per travel minute. Routes outside the window are used only when none fits, with 0.004 per minute outside. If none fits, return the highest-scoring route in the selected region and report its overage through `Route` fields.
7. Keep route search bounded to at most 16 ranked candidates, a safety cap of 12 stops, and 3,000,000 compared routes. The search stops extending a route once its total passes the window; leg times are computed once per candidate pair.
8. An unknown nonempty region returns an empty route. A blank or whitespace-only region means planner selection; it must not disable region filtering and include every attraction.
9. All distances and travel times are estimates; no live traffic, public-transit departures, bus routes, or opening-day checks are available.

## Travel estimates

- Walking, cycling, scooter, car, and bus use great-circle distance multiplied by `1.25`, divided by a constant speed of 4.5, 15, 25, 30, and 18 km/h respectively. Bus legs include a 10-minute waiting allowance.
- Train legs find the nearest Taichung TRA station to each endpoint. Access and egress use the walking estimate. The station-to-station leg uses great-circle distance multiplied by `1.35`, a 45 km/h assumed speed, and an 8-minute wait allowance. This is not a TRA timetable or track-routing result.
- MRT legs find the nearest Green Line station to each endpoint. Access and egress use the walking estimate. The ride uses the shortest path over the published Green Line segment times and stop times, with an 8-minute wait allowance when boarding.
- If a station file cannot be loaded, rail modes use a conservative distance-based estimate with a fixed allowance rather than treating an attraction as a station.

## Search bounds

The citywide catalog contains 449 attractions across 29 districts (59 curated entries plus 390 imported from the Taichung City Government datasets). Search first filters to the selected region, ranks eligible attractions by preference match and origin travel estimate, and keeps at most 16 candidates before enumerating itineraries. Lower-ranked attractions beyond that bound are not considered; increase the bound only with a search strategy that keeps runtime practical. Route legs between districts in the same selected region remain part of the time and score calculations.

## Backend interface

`TravelContext` carries the selected region, local transport mode, available hours, named origin, and origin location. `Attraction` keeps its English district name. `Route` returns the selected region, named starting point, mode, travel minutes, visit minutes, total minutes, available minutes, and over-budget minutes. Available time and travel estimates begin at the chosen Taichung starting point; intercity travel is not estimated because no departure point outside Taichung is collected.

## Acceptance scenarios

- A `Central City` request may return attractions in Central, East, West, South, and North districts, but none outside those five districts.
- A selected region is never replaced by another region even when an outside attraction has a better preference score or a shorter estimated trip.
- A route may include stops in more than one district when those districts belong to the same selected region.
- With no region request, preference match selects the planning region before route search; origin travel breaks a preference tie.
- When an origin is supplied, estimated travel time includes the first leg to the first attraction.
- The terminal does not request latitude or longitude. TRA and HSR arrival modes select their corresponding named station; other arrival modes ask for a named starting point.
- Route totals equal travel plus visit minutes; an overage is reported as the positive difference; up to the margin it is shown as a normal fit, beyond it as over budget.
- If the selected region has no attraction data, the planner returns an empty route rather than switching regions.
- Whitespace-only region input invokes planner selection; if no known region is available, the result is empty rather than unfiltered.
- If the attraction JSON root or its `attractions` field has the wrong type, attraction loading returns an empty list.
