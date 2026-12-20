# Changelog

## 1.0.0
- First release: counts down to the next public holiday where you are, in days with hours and minutes; under 24 hours just the hours, in the last hour the minutes.
- Finds the country, state and timezone from the internet address. Holidays from Nager.Date (about 120 countries, with state holidays) or the country's Google public-holiday calendar elsewhere (India, the Gulf states, Malaysia, Taiwan and more). Override with `holiday_country` in Vibe Mode's shared settings.
- Weekends are not holidays; a holiday that falls on a weekend is still shown.
- A small animation for each holiday (snow, fireworks, lanterns, lamps, colours, crescent moon, leaves, eggs, stars, hearts, confetti) and a greeting on the day.
- Tap to see later holidays; long-press to preview the greeting. Uses the Wi-Fi saved in Vibe Mode.
