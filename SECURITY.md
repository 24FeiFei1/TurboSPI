# Security

TurboSPI loads an out-of-tree kernel module and changes the SPI0 device tree at runtime. Review the source and the systemd units before running the installer as root. Only build trusted revisions. Do not install the experimental branch on unattended systems.

Use [private vulnerability reporting](https://github.com/24FeiFei1/TurboSPI/security/advisories/new) for suspected security issues. Include the affected commit and a minimal reproducer. Remove credentials, hostnames, addresses and device identifiers from diagnostic material.
