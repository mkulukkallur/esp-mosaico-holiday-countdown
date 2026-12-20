# Holiday Countdown

An ESP-Mosaico app that counts down to the next public holiday where you are.

- **Finds your region** from the internet address: country, state/province
  and timezone.
- **Next public holiday** for that country and state, from
  [Nager.Date](https://date.nager.at) (about 120 countries, with state-level
  holidays) or, where Nager.Date has no data (India, the Gulf states,
  Malaysia, Taiwan, Thailand and others), the country's Google public-holiday
  calendar. Weekends are not counted as holidays; a holiday that falls on a
  weekend is still shown.
- **Big countdown**: days, with hours and minutes underneath; under 24 hours
  just the hours; in the last hour the minutes.
- **On the day** a greeting ("Merry Christmas!", "Happy Diwali!",
  "Eid Mubarak!") with a busier animation, and how long until the next one.
- **A small animation for each holiday**: snow for Christmas, fireworks for
  New Year and national days, lanterns for Lunar New Year, lamps for Diwali,
  colour bursts for Holi, a crescent moon for Eid, falling leaves for
  Thanksgiving and harvest festivals, eggs for Easter, quiet stars for days of
  remembrance, hearts, and confetti for everything else.

## Using it

- **Tap** to look at the following holidays (back to the next one after 20 s).
- **Long press** to preview the holiday-day greeting for 10 s.
- Wrong region (VPN, travel)? In Vibe Mode > Settings > Shared information set
  `holiday_country` to a country code (`IN`) or country-state code (`US-CA`).

Wi-Fi comes from the shared Vibe Mode settings.

## Build and install

```powershell
python mosaico.py iris system-update --project projects/holiday_countdown
```

## Layout

| Path | What |
|------|------|
| `main/` | composition root |
| `components/app_net` | Wi-Fi, SNTP, HTTPS GET |
| `components/app_holiday` | location, holiday sources, countdown logic (host-tested) |
| `components/app_ui` | LVGL screen and animations |
| `components/app_config` | shared Vibe Mode settings |
| `tools/build_tz.py` | regenerates the IANA → POSIX timezone table |

## Licence

Apache-2.0. DejaVu fonts: see `components/app_ui/fonts/LICENSE`.
