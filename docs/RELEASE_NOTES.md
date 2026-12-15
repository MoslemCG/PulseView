# PulseView 1.3.1

- Switch **Exclude LAN** on in the Network pane header to see Internet traffic. Switch it off to return to the original network series. The switch is also available in Charts-only mode.
- Right-drag inside the plot to see the duration at the top of the selected interval, for example `1m28s`. The time label moves with the highlight and the footer shows both transfer volumes.

The Internet view estimates public TCP/UDP traffic on physical adapters and skips virtual VPN copies. It requires Windows tracing permission and has about 1.25 seconds of delay. Proxies on other LAN devices and tunnels without visible TCP/UDP traffic can produce incomplete readings.

**Setup** — Run `PulseView-Setup-x64.exe` and open PulseView from Start.

**Portable** — Extract `PulseView-Portable-x64.zip` and run `PulseView.exe`. Keep the included UI and DLLs together.

Windows 11 x64 required. Setup installs WebView2 if missing and preserves existing presets. The installer is unsigned. Checksums are in `SHA256SUMS.txt`.
