# PulseView 1.3.0

- **Internet only** now shows the total bytes received and sent while Internet monitoring is active. Totals exclude LAN traffic and reset on app restart.
- **Right-drag inside a Network or Internet plot** to highlight an interval. Download and upload volumes appear between the totals. The interval moves with live data. Partial samples at its edges are estimated and an asterisk marks gaps.
- Click the selected volumes or press Escape to clear. A regular right-click still opens the pane menu.

The Internet view estimates public TCP/UDP traffic on physical adapters and skips virtual VPN copies. It requires Windows tracing permission and has about 1.25 seconds of delay. Proxies on other LAN devices and tunnels without visible TCP/UDP traffic can produce incomplete readings.

**Setup** — Run `PulseView-Setup-x64.exe` and open PulseView from Start.

**Portable** — Extract `PulseView-Portable-x64.zip` and run `PulseView.exe`. Keep the included UI and DLLs together.

Windows 11 x64 required. Setup installs WebView2 if missing and preserves existing presets. The installer is unsigned. Checksums are in `SHA256SUMS.txt`.
