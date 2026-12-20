# app_net

Wi-Fi station (RAM-only credentials, automatic reconnect), SNTP time, and a
blocking HTTPS GET into a PSRAM buffer (`app_net_https_get`) using the
certificate bundle. Call `app_net_start()` once from `app_main`; call the GET
from a worker task.
