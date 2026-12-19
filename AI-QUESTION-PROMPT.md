# AI Question Prompt and Local Fallback

- Project: Taichung Adaptive Travel
- Interface and generated question language: English
- Cloudflare model: `@cf/ibm-granite/granite-4.0-h-micro`
- Runtime entry: `src/question/AiQuestionGenerator.cpp`

## Model and usage budget

Cloudflare's documentation lists a free allocation of 10,000 Workers AI Neurons per day. Granite 4.0 H Micro is listed at 1,542 Neurons per million input tokens and 10,158 Neurons per million output tokens. This application allows up to 13 calls and caps each response at 192 generated tokens, so the maximum output allowance for a full questionnaire is about 25.4 Neurons, plus input usage. The free allocation is shared with other Workers AI usage on the account; when a request cannot run, the local question set takes over. Pricing and model availability were checked on 2026-12-02 against the [Granite model page](https://developers.cloudflare.com/workers-ai/models/granite-4.0-h-micro/) and [Workers AI pricing](https://developers.cloudflare.com/workers-ai/platform/pricing/).

## System prompt

```text
You write one scenario-based multiple-choice question for a Taichung day-trip planner. Reply with one JSON object and nothing else, using exactly these string keys: scenario, question, optionA, optionB, optionC, optionD.
Rules:
1. scenario: one or two short second-person sentences describing a moment inside the given theme. question: one sentence ending with a question mark.
2. Each option is one short first-person sentence starting with "I". The four options differ clearly and follow the order and meaning of the given profiles A to D. Never refer to the other options.
3. Never write any proper noun except the word Taichung: no attraction, venue, shop, street, district, station, or other city. Describe general activity types only, and promise no opening hours or transport.
4. No numbers, scores, Markdown, or extra keys. ASCII only.
(followed by a short example object)
```

## User prompt template

The program, not the model, decides the theme and the form. One theme is drawn per session from a pool of 14. A sequence of 13 distinct question forms is drawn from a pool of 36 forms in six families, with no two adjacent questions from the same family. Each question receives the current form's stem and the four profiles as words.

```text
Question {n} of 13 (Taichung day trip).
Theme of the whole outing: {theme}.
Previous moments (do not repeat; move the outing forward):
- {previous_scenario_1}
- {previous_scenario_2}
Question to ask (adapt lightly to fit your scenario): {form_stem}
Profiles:
A: {profile_a}
B: {profile_b}
C: {profile_c}
D: {profile_d}
```

The "Previous moments" block is omitted on question 1. After a rejected reply, the next attempt for the same question adds: `Your previous reply was rejected. Name no place of any kind (not even a district or city other than Taichung), start every option with "I", and never mention the other options.`

Profile phrases are built from the five interest areas: "mostly ..." when one score leads, "equal parts ... and ..." for a close pair, "a light mix of ..." for three, and "a little of everything" when flat.

- Nature: parks, gardens, and scenic walks
- Culture: historic sites, temples, and local heritage
- Food: local dishes, food markets, and cafes
- Urban: city districts, modern landmarks, and shopping streets
- Art: galleries, public art, and creative spaces

## Acceptance rules

The application accepts a response only when Cloudflare returns a successful envelope no larger than 64 KiB. It reads model text from `result.response` or `result.choices[0].message.content` and parses the first complete `{...}` object in it. The six string fields must be concise ASCII. The reply is rejected when it names a proper noun other than Taichung (capitalized words that do not start a sentence, with possessive `'s` removed), when an option starts with or contains the profile wording ("mostly", "equal parts", "a light mix", "a little of everything", "you", "your", "both options"), when options are not distinct, or when the question repeats an earlier one. Usage (`prompt_tokens`, `completion_tokens`, `neurons`) is read from `result.usage` and recorded for the statistics panel.

## Local fallback question wording

The fallback covers all 13 possible questions and uses the same form stem the model would have received; on question 1 it also shows the theme's scene line. Its four answer choices are written from the same profile vectors used by the adaptive preference engine, so the selection continues to update the user's interests.

1. What would you most like your Taichung outing to include?
2. Which kind of visit would grab your attention today?
3. How would you like to spend a free hour during the trip?
4. Which scene would you choose to explore first?
5. What would make this outing feel most rewarding?
6. How would you balance these interests across one day?
7. If there were room for one more stop, what would you add?
8. Which experience deserves the largest share of your time?
9. Which part of the outing would you be excited to tell someone about?
10. Which travel plan feels most like your style?
11. If time were limited, which experience would you prioritize?
12. What would you be curious to discover at your next stop?
13. What mix of activities would make this your ideal Taichung day?

Each fallback answer is a short first-person choice such as focusing on parks and scenic walks, making two interests the main highlights, or splitting time evenly between two interests. It does not name a specific venue or promise current availability.

## Failure behavior

- Missing credentials use the local question set from the first question.
- Each question gets up to three attempts. The retry hint is added only after a rejected reply; a retryable HTTP error (429, 5xx) waits one second first; a connection-level failure ends the attempts for that question.
- AI is disabled for the rest of the session only when the response indicates the daily allowance is used up (body mentions allocation, neurons, or code 4006) or the credentials are refused (HTTP 401 or 403). One English notice is shown.
- Every other failure affects only that question: it uses the local wording built from the same form stem, and the next question tries AI again. After three questions in a row end in connection failure, the next two questions skip AI before it is tried again.
- Each failure is recorded as a short reason (for example `Q6 http 503`) with the count of AI and built-in questions, and appears under `issues` in the statistics panel.
- The questionnaire always continues and retains answers already collected.
