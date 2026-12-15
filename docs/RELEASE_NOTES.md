# PulseView 1.2.0

- The latest point in a dense RAM, VRAM or network chart now matches the displayed value and hover reading.
- To exclude LAN traffic, right-click a Network pane and choose **Widget settings → Traffic → Internet only · exclude LAN → Apply**. Existing panes keep their current settings.
- Right-click to **Restart** with your current workspace or **Copy image to clipboard** to capture the dashboard without the menu.

The Internet view estimates public TCP/UDP traffic on physical adapters and skips virtual VPN copies. It requires Windows tracing permission and has about 1.25 seconds of delay. Proxies on other LAN devices and tunnels without visible TCP/UDP traffic can produce incomplete readings.

**Setup** — Run `PulseView-Setup-x64.exe` and open PulseView from Start.

**Portable** — Extract `PulseView-Portable-x64.zip` and run `PulseView.exe`. Keep the included UI and DLLs together.

Windows 11 x64 required. Setup installs WebView2 if missing and preserves existing presets. The installer is unsigned. Checksums are in `SHA256SUMS.txt`.
