# Activation and recovery

Before installing packages the installer archives firmware text settings, including config.txt and cmdline.txt, and available labwc, kanshi, Wayfire, monitors.xml and X11 configuration files for the system and invoking user. Root owns the private directories under `/var/lib/turbospi/backups/pre-install-*/`. These archives can contain local information. Keep them private.

The installer does not edit those files. Removing TurboSPI disables its boot service and removes the installed files under `/usr/local/lib/turbospi`, its uninstaller and systemd units. Rebooting clears the runtime overlay. Automatic removal leaves unrelated settings and shared packages alone. If the original desktop had no attached output, make sure SSH is reachable before restarting.

An installation error during staging restores previous file contents, modes and boot service or legacy timer enablement. APT changes and backups are retained. Unexpected power loss or a filesystem failure can interrupt restoration.

The service starts after local filesystems and before the display manager. SSH remains independent and may start later. Installation still checks SSH. Activation checks the kernel release and SPI0 availability. It writes `/var/lib/turbospi/in-progress` before loading the module. It clears the marker after detecting a 480 × 320 DRM connector and zero reported driver errors. These checks cannot detect a blank display, pixel corruption, a broken network route or every kernel failure.

On failure, the rollback service disables future starts. It leaves the kernel module and any active overlay attached until reboot. An interrupted start also leaves a marker blocking another activation. Inspect the failure over SSH.

```sh
systemctl status turbospi.service turbospi-rollback.service
sudo journalctl -b -u turbospi.service --no-pager
sudo systemctl disable turbospi.service
```

To clear a failed installation, use `sudo /usr/local/sbin/turbospi-uninstall` and reboot when ready. Fix the underlying cause before reinstalling. If remote access is lost, use a local console or remove only the `etc/systemd/system/multi-user.target.wants/turbospi.service` symlink on the offline root filesystem. Never force removal of an in-use DRM module.
