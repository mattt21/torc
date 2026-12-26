# Blood pressure without a cuff: methods, evidence and what to try first

**Updated:** 2026-12-26

This note covers estimating blood pressure from the band's own signals, with the wearer doing nothing. The two-hand reading (ECG plus pulse timing) appears where it helps. Sources are listed at the end.

---

## 1. Summary

1. **Shipping wrist products rely on a cuff for calibration.** The best documented one reads the shape of the optical pulse wave (pulse wave analysis) and is re-anchored to the wearer every month.
2. **It works best seated and still,** with the wrist at heart level, soon after calibration. Night-time and other postures are the open problem, and a good place to contribute.
3. **The bar is known.** The FDA's January 2026 draft guidance asks for three tests (static, stability, change), at least 85 participants per population, and the cuff standard's limits: mean error within ±5 mmHg, standard deviation under 8 mmHg.
4. **The published literature overstates accuracy.** The most common flaw is testing on people the model was trained on. Tested on new people, many models barely beat a predictor that always outputs the training average.
5. **Recommendation:** start with calibrated pulse wave analysis on the night and at-rest snapshots, measured against that naive predictor from the first day. Collect the data in a way that already matches the guidance's three tests. Details in §5.

---

## 2. The methods

| Method | What it uses | Needs the wearer to act? | Calibration | Fit for the band |
|---|---|---|---|---|
| **Pulse wave analysis** | Shape of the PPG pulse from one optical site: rise time, the reflected wave, second-derivative features, heart rate | No | Yes, against a cuff, repeated | **The passive method.** Uses the snapshots as specified |
| **Pulse arrival time** | Delay from the ECG R-wave to the PPG pulse | Yes: the two-hand reading | Yes | Already in the design as the spot check. Useful as a second, independent estimate at calibration times |
| **Pulse transit time, two sites** | Delay between two points along an artery | No | Yes | Not available: the band has one optical site, and two sites on one wrist are too close together |
| **Machine-learned on the raw waveform** | Raw PPG into a neural network | No | Often claimed none; in practice still needed | A later step, once there is enough of our own data. Vulnerable to the testing flaw in §4 |
| **Tonometry, ultrasound, oscillometric finger or wrist cuffs** | Mechanical or acoustic sensing of the artery | Varies | Less | Out of scope: different hardware |

The survey's comparison table puts it this way: pulse-timing and personalized methods "rely on reference readings explicitly", and deep-learning methods are "often presented as calibration-free, a claim that holds only under the evaluation conditions" used [S1].

---

## 3. What ships today

| Product | Method | Calibration | Regulatory status | Notes |
|---|---|---|---|---|
| **Aktiia / Hilo Band** | Optical pulse wave analysis at the wrist | Monthly, against a cuff [S6] | FDA 510(k) K250415, July 2025 [S4] | In 86 people, seated, error was 0.46 ± 7.75 mmHg systolic and 0.39 ± 6.86 mmHg diastolic over one month [S6] |
| **Whoop MG** | Not published in detail; daily estimates | Three cuff readings at setup [S9] | Offered as a wellness feature. The FDA sent a warning letter in July 2025 and closed it in June 2026, after product and label changes and under its updated wellness guidance [S7] | — |
| **Samsung Galaxy Watch** | Estimates from the watch's heart rate sensor, against a calibrated value | Cuff, every 28 days [S8] | US rollout began March 2026 [S8] | — |

One independent validation of a commercial optical bracelet is the most useful single data point: agreement with a trained observer met the cuff standard's limits when participants sat with the wrist at heart level, but the standard deviation of the error rose to about 10 mmHg lying down and about 12.5 mmHg standing [S1, citing its ref. 81]. The limit is 8.

---

## 4. What the evidence says against it

- **Night is the weak point.** A meta-analysis against 24-hour cuff monitoring found cuffless wearables close by day (−0.99 mmHg systolic, 0.70 diastolic) but reading high at night (4.48 systolic, 5.64 diastolic). It points to better calibration as the way forward [S2].
- **Calibration hides error.** Calibrating to a cuff zeroes the average error at that moment, including the cuff's own error. A study that measures accuracy only in the calibration session sees the best case [S1].
- **Drift.** Posture, stress, temperature, strap tightness, sensor position and medication all change the pulse shape without changing blood pressure. Error grows with time since calibration, and a drifting device keeps producing plausible numbers [S1].
- **Contact pressure.** Too loose adds motion noise; too tight changes local blood flow and can look like a blood-pressure change [S1].
- **Testing on the training subjects.** Long recordings are cut into many windows; if windows from one person are in both training and test sets, the model recognises the person. In one benchmark, honest subject-wise testing left most models only modestly better than always predicting the training mean, and some worse [S1].
- **Wrist evidence is thin.** Far less has been published on the wrist than on the finger [S5].
- **Skin tone.** It affects optical readings and is little studied for blood pressure, so record it from the first volunteer.

---

## 5. What to try first on the band

**Method:** calibrated pulse wave analysis on the snapshots (BND-19), in three steps of rising ambition. Each step must beat the one before on data from people it has not seen.

| Step | Estimator | Why |
|---|---|---|
| 0 | **The naive baseline:** the last cuff calibration value, unchanged | The published evidence says this is hard to beat. Everything else is reported as improvement over it |
| 1 | **Per-user linear model** on a few pulse-shape features and heart rate, fitted at calibration | Small, explainable, needs little data, shows whether the wrist waveform carries the signal at all |
| 2 | **Population model with a per-user offset** from calibration | Aktiia's calibration works this way: one offset per person [S6] |
| 3 | **Learned model on the raw waveform**, with a pretrained PPG model as the starting point | Only when steps 1–2 show signal and there are enough subjects. |

**What the band has that helps, and should be used:**

1. **The two-hand reading as a second estimate.** At every calibration and whenever the wearer takes one, pulse arrival time gives an independent estimate to compare with the passive one.
2. **The accelerometer.** It says whether the wearer is still, lying or upright, and how the wrist is oriented. Posture is the largest documented error source, so every snapshot is tagged with it and estimates are made only in known postures at first: lying still at night, and seated at rest.
3. **Skin temperature.** Cold narrows the vessels and changes the pulse shape; it is a free covariate.
4. **Strap tension.** Constant tension is exactly what the method needs. The optical DC level and pulse amplitude are logged as a contact measure.
5. **Raw data kept (BND-25).** Any estimator can be re-run on old data.

**What the band cannot know:** the height of the wrist relative to the heart. Pressure at the wrist changes by about 7.8 mmHg for every 10 cm of height, from the density of blood. Lying flat this is small; seated it is not. This is the argument for night estimates first.

---

## 6. How to collect the data so it counts later

The draft guidance [S3] sets out what a submission needs. Collecting research data in the same shape costs little now.

| Guidance item | What it asks | What the research protocol should do |
|---|---|---|
| **Static test** | Accuracy shortly after calibration, seated at rest | Paired cuff readings and snapshots in the calibration session |
| **Stability test** | Accuracy across the labelled time window; for a 28-day claim, again around day 14 and day 28, at varied times of day | Repeat paired readings weekly for at least four weeks, at different times of day |
| **Change test** | Accuracy after blood pressure moves: at least 15 mmHg systolic and 10 mmHg diastolic above and below the calibration point; at least 30% of measurements large increases and 30% large decreases | Induce changes in the session (for example isometric handgrip, exercise recovery, cold) and record natural changes over days |
| **Reference** | Manual auscultation by trained observers for spot readings; an arterial line for continuous devices | Research: a validated upper-arm cuff. A submission needs trained observers |
| **Numbers** | At least 85 participants aged 21–50, at least 30% of each sex, and 85 more for each special population (for example over 50) | Research: start with a handful of volunteers; record age, sex and arm size from the first subject |
| **Skin tone** | At least 25% in each of Monk scale 1–4, 5–7 and 8–10 | Record the Monk scale value for every subject from the start |
| **Pass limits** | Mean error within ±5.0 mmHg and standard deviation under 8.0 mmHg, on each test separately | Report the same two numbers, per test, per posture |

The guidance is a draft, published 2026-01-23, with comments closed in March 2026. It was still a draft in December 2026.

**Rules for our own analysis**, from §4: split by subject, never by window; report the number of subjects; report error against time since calibration; report the share of snapshots rejected for quality; always show the naive baseline beside the result.

---

## 7. Consequences for the band design

| # | Consequence | Where |
|---|---|---|
| 1 | Snapshots carry posture, stillness, contact and skin temperature with them | [BND-26](../SPEC.md) |
| 2 | Calibration uses a validated upper-arm cuff, at least three readings, and the date is kept so error against time since calibration can be computed | [BND-21](../SPEC.md) |
| 3 | The analysis rules of §6 are requirements on the estimator module | [BND-27](../SPEC.md) |
| 4 | Night and seated-at-rest estimates first; no estimates while moving | Estimator |
| 5 | Nothing changes in the hardware. 250 Hz is adequate for pulse-shape features; the rate is a setting if finer timing is wanted | — |
| 6 | Beating the naive baseline is the first milestone, and the data will show early whether the wrist signal can do it | Estimator |

---

## 8. Still to read

- The cuffless and continuous monitoring standards themselves (ISO 81060-3:2022 and IEEE 1708).
- The FDA's summary for K250415.
- The [American Heart Association statement on cuffless devices](https://www.ahajournals.org/doi/10.1161/HYP.0000000000000254).

## 9. Sources

- [S1] *Continuous Cuffless Blood Pressure Estimation Using PPG: From Methods to Clinical Translation*, arXiv 2611.17499 (preprint, 2026). https://arxiv.org/html/2611.17499.
- [S2] *Comparing the accuracy of continuous blood pressure monitoring using wearable cuffless devices with conventional 24-hour ambulatory blood pressure monitoring: a systematic review and meta-analysis*. https://pmc.ncbi.nlm.nih.gov/articles/PMC12663680.
- [S3] FDA, *Cuffless Non-Invasive Blood Pressure Measuring Devices: Clinical Performance Testing and Evaluation*, draft guidance, 2026-01-23. https://www.fda.gov/media/190675/download. Federal Register notice: https://www.federalregister.gov/documents/2026/01/23/2026-01288/cuffless-non-invasive-blood-pressure-measuring-devices-clinical-performance-testing-and-evaluation
- [S4] FDA 510(k) database, K250415, G0 Blood Pressure Monitoring System, Aktiia SA, 2025-07-02. https://www.accessdata.fda.gov/scripts/cdrh/cfdocs/cfpmn/pmn.cfm?ID=K250415
- [S5] *Optical methods for cuffless blood pressure measurements*. https://pmc.ncbi.nlm.nih.gov/articles/PMC13052489/
- [S6] Validation of the Aktiia Bracelet against ISO 81060-2 in 86 people. https://pmc.ncbi.nlm.nih.gov/articles/PMC8248249/
- [S7] FDA letters to WHOOP: [warning, 2025-07-14](https://www.fda.gov/inspections-compliance-enforcement-and-criminal-investigations/warning-letters/whoop-inc-709755-07142025) and [close-out, 2026-06-17](https://www.fda.gov/inspections-compliance-enforcement-and-criminal-investigations/warning-letters/whoop-inc-709755-06172026). FDA, [*General Wellness: Policy for Low Risk Devices*](https://www.fda.gov/regulatory-information/search-fda-guidance-documents/general-wellness-policy-low-risk-devices), January 2026.
- [S8] Samsung, [*Blood Pressure Monitoring Feature Now Available to U.S. Users*](https://news.samsung.com/us/samsungs-blood-pressure-monitoring-feature-now-available-to-u-s-users-in-samsung-health/), 2026.
- [S9] WHOOP, [*Blood Pressure Insights*](https://www.whoop.com/us/en/thelocker/blood-pressure-insights/).
