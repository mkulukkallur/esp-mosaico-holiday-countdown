# main: device composition root

Starts Iris and Recovery first (so the board can always go back to Vibe Mode),
then the display/UI, Wi-Fi from the shared Vibe Mode settings (`app_config`,
credentials cleared after use), and the holiday service, whose callbacks feed
the UI. Contains no UI or network logic and exports no headers.

Private dependencies: `app_config`, `app_net`, `app_holiday`, `app_ui`, Iris,
Recovery, Mbed TLS, NVS and logging. Dependency pins live in `idf_component.yml`.
