# Taichung Adaptive Travel — Game Flow

## Runtime flow

```mermaid
flowchart TD
    A[Launch terminal app] --> B[Show English greeting]
    B --> C[Load attraction catalog]
    C --> D{Catalog loaded?}
    D -- No --> E[Show data-file guidance and exit]
    D -- Yes --> F[Choose a broad Taichung region or let planner decide]
    F --> G{Already in Taichung?}
    G -- Yes --> H[Choose a named Taichung starting point]
    G -- No --> I[Choose how to arrive in Taichung]
    I --> J{TRA train or HSR?}
    J -- TRA train --> K[Start at Taichung TRA Station]
    J -- HSR --> L[Start at HSR Taichung Station]
    J -- Bus, car, or other --> M[Choose a named Taichung starting point]
    H --> N[Choose local transport mode]
    K --> N
    L --> N
    M --> N
    N --> O[Enter available time in Taichung]
    O --> O2[Enter the start time of the day]
    O2 --> P[Initialize five-interest preference profile]
    P --> P2[Pick one theme and a 13-form sequence for the session]
    P2 --> Q{More questions needed?}
    Q -- Yes --> R[Generate scenario, question, and options with CF AI]
    R --> S{Valid English question available?}
    S -- Yes --> T[Show four English answer choices]
    T --> U[Apply selected answer to preference profile]
    U --> Q
    S -- No --> V[Use the matching built-in English question and choices]
    V --> T
    Q -- No --> V2[Show the traveller type]
    V2 --> W[Select planning region]
    W --> X[Hard-filter attractions to districts in the selected region]
    X --> Y[Rank candidates by preference match and origin travel estimate]
    Y --> Z[Search routes until the time window is filled]
    Z --> AA{Any route within the time window?}
    AA -- Yes --> AB[Choose the best route in the window: average stop match plus closeness to the available time]
    AA -- No --> AC[Choose the best route in the selected region and calculate overage]
    AB --> AD[Display English route report]
    AC --> AD
    AD --> AD2[Write the two-sentence trip brief]
    AD2 --> AD3[Print the closing day pass]
    AD3 --> AD4[Optional feedback survey]
    AD4 --> AE{Adjust and replan?}
    AE -- Change time, travel mode, or region --> W
    AE -- Take the runner-up route --> AD
    AE -- Finish --> AF[End the session]
```

## Planning rules

- The user may select one of four broad regions or choose `Let the planner choose`: Central City, Tun Districts, Mountain Line, or Coastal Line. These groupings follow the Taichung City Government's regional map: Central City has Central, East, West, South, and North; Tun Districts has Xitun, Beitun, Nantun, Taiping, Dali, Wufeng, and Wuri; Mountain Line has Fengyuan, Houli, Shengang, Daya, Tanzi, Shigang, Dongshi, Xinshe, and Heping; Coastal Line has Dajia, Daan, Waipu, Qingshui, Wuqi, Shalu, Longjing, and Dadu.
- A selected region is a hard boundary. Attractions from multiple districts inside the selected region may be combined; attractions outside it are never selected. The planner does not switch regions because of the transport mode or a long estimated trip.
- If no region is selected, the planner chooses the region containing the strongest preference-matched attraction. Estimated travel time from the origin breaks a preference tie.
- The user never enters coordinates. If already in Taichung, they choose one of three named starting points. Visitors arriving by TRA train or HSR start at the corresponding Taichung station; visitors arriving by bus, car, or another way choose a named starting point.
- The local route uses the selected Taichung starting point, local transport mode, and available time. It includes the origin-to-first-stop leg, each inter-stop leg, and each stop's estimated visit duration. Travel into Taichung is outside the estimate because the planner does not collect an out-of-city departure point.
- Up to 16 region candidates are retained for bounded search. Candidate priority is preference match minus the estimated origin-leg travel penalty. 
- Routes are ranked by preference match minus travel-time and overtime penalties. The report states the region source, the top-ranked candidate, how many stops were pooled and compared, the chosen route's score, and the best alternative with a different set of stops.
- Each report opens with the chosen region's fixed ASCII texture and tagline, and each stop carries a one-line guide aside from `data/attractions.json`. These are editorial, not factual claims about the venue.
- A short trip brief opens the day: up to two sentences. When Workers AI answers, the report credits it; otherwise a local summary built from the same facts is used. A response that arrives but is unusable is retried once and trimmed at a sentence boundary; the brief is requested at most three times per session and is abandoned after a network failure, so an unreachable provider cannot delay every report.
- The report closes with a day-pass card (date, region, traveller type, travel mode, stops with times, total distance, and a decorative ASCII barcode) meant to be screenshotted. The barcode is decorative and is never presented as a scannable or replayable code.
- Every leg keeps its own estimated minutes and road distance, so the report can print an arrival and departure clock time for each stop, a per-leg line, and a total distance. The departure time defaults to the current Taiwan time (UTC+8) and can be entered as `HH:MM`; trips that cross midnight gain a `+1d` marker. The day-pass date also uses UTC+8.
- A route fits when its total time is within available time +/-10% (at least 15 minutes); the number of stops follows from the time (a short day gets one or two, a long day several). Up to the margin an overage is shown as a normal fit. A route outside the window is still returned when no route fits, and is flagged as over budget. The report shows the selected region and each stop's district, as well as travel time, visit time, total time, available time, and overage.
- After the report the traveller can change the available time, travel mode, or region and replan without repeating the questionnaire, take the runner-up route, or finish.
- Estimates use static distance and transit data. The planner has no live traffic, live departures, complete bus routes, opening-day checks, or temporary-closure data.

## Questionnaire behavior

- The preference profile tracks Nature, Culture, Food, Urban, and Art. Scores start equal and always sum to the same total.
- Each answer is applied as a relative update: the evidence is the chosen option's profile minus the expected profile under a softmax choice model, the mean evidence is subtracted so the five axes move against each other, and the result is scaled by a learning rate of `0.2`, clamped to 0-1, and rebalanced so the total is constant. Choosing an option therefore never lowers the axis it favours.
- The questionnaire starts with five broad questions, then refines the closest preference pair. It stops when the closest pair is separated by at least `0.2`, or after 13 questions.
- Each session picks one theme from a pool of 14 (for example a day out with friends) and a sequence of 13 distinct question forms from a pool of 36 (six families; no two adjacent questions share a family). Every question therefore reads as the next moment of the same outing.
- For each question the program sends the theme, the previous two scenarios, the chosen form's stem, and the four A-D profiles phrased in words ("mostly ...", "equal parts ... and ...", "a light mix of ..."). Cloudflare Workers AI writes a `scenario`, a `question`, and four first-person options using the prompt in `AI-QUESTION-PROMPT.md`. The screen shows `SCENE`, the scenario line, the question, and `[A]`-`[D]`.
- The validator rejects replies that name any proper noun other than Taichung, repeat the profile wording, refer to other options, run long, or repeat an earlier question. The JSON is taken from the first complete `{...}` object, so stray braces or a Markdown fence do not cause a rejection.
- AI is used for every question unless the daily allowance is used up or the credentials are refused; those two cases disable AI for the session and show one notice. Any other failure (timeout, HTTP 429 or 5xx, an unusable reply) is retried up to three times for that question and, if it still fails, only that question uses the built-in wording; the next question tries AI again. If the connection itself fails for three questions in a row, the next two questions skip AI before it is probed again. Earlier answers are preserved in every case.
- After each valid answer, ANSI-capable terminals clear the previous question before the next screen is shown. When `TERM=dumb` or terminal capability is unknown, the interface keeps its plain scrolling output. No scores are shown during the questionnaire; it ends with a `YOUR PROFILE` block naming the traveller type, and the runner-up interest when the top two scores are within 0.10.
- Color is optional and never affects layout. It appears only when stdout is a terminal, `TERM` is capable, and `NO_COLOR` is unset; the opening tent logo uses 256-color codes and is plain ASCII otherwise.
- The built-in bank contains wording for all 13 possible questions; each has four option descriptions derived from the answer profiles, so the route can be planned without an AI service connection.
- Questionnaire answers accept `A`-`D` in either case or `1`-`4`, in the displayed option order.
- End-of-file input exits the terminal session cleanly.

## Opening, ticket, feedback, and statistics

- The opening screen is a 60-column colored Taichung tent logo, a centered title, a two-column information block (course, group 13, catalog size), and short start and limit lines. The report closes with a ticket: a 30-column ring logo on the left and a route line (start, numbered stops, legs, end, barcode) on the right.
- After the report an optional feedback survey asks for an overall rating, fit, clarity, and a comment. Each submission receives a sequential id from a counter that is never reused. It is labeled for class statistics.
- Typing the value of `STATS_KEYWORD` (any case) at the first prompt opens a terminal statistics panel with Overview, Sessions, Feedback, and API usage pages (`n`/`p` to page, `r` to refresh, `q` to quit). It shows people started and completed, average tendency, each session's five scores and AI question count, all feedback comments, and estimated Workers AI usage and cost. Failure reasons per session are listed under `issues`.
- Statistics are JSON lines in `$STATS_DIR/events.jsonl` (`start`, `done`, `usage`, `feedback`). No IP address is stored; the session id is random. Statistics are disabled when `STATS_DIR` is unset. Sessions recorded before the built-in question count existed show `n/a`.

## Attraction data

`data/attractions.json` contains 449 records across all 29 Taichung districts: 59 original curated English entries and 390 additional records from the Taichung City Government attraction datasets. Every entry retains all 28 official source fields in `officialSource.raw`. The original 59 entries keep their curated names, planning scores, hours, and guide hooks; imported labels and available hours are translated drafts, while planner scores and visit durations are estimates. District assignments and coordinates come from the [Taichung City Government attraction dataset](https://data.gov.tw/en/datasets/85008), published under the Open Government Data License, version 1.0. Three missing coordinates have attributed supplements; the Wuri bike-path location represents an access point rather than a route centroid. The broad-region mapping follows the [Taichung City Government regional map](https://www.rdec.taichung.gov.tw/media/260527/811217115714.pdf). Official hours are from the June 2026 listing and should be checked before visiting.
