# Activation and recovery

The installer copies the module and overlay to `/usr/local/lib/turbospi` and installs two services and a timer in `/etc/systemd/system`. It does not rebuild an initramfs or edit boot files. Rebuild with the running kernel headers after each kernel upgrade.

At about 30 seconds after boot, the service checks that SSH is active, the release matches, SPI0 is free and no previous startup marker exists. It creates `/var/lib/turbospi/in-progress` before loading the module. It removes the marker after the connector and metrics appear, the error count is zero and SSH still runs. This checks local service state only. It cannot detect a broken cable, loss of remote routing or a blank panel.

On a service failure the rollback unit disables the timer. If the marker remains after a reset, the following startup refuses to reload the driver. This does not recover every possible kernel fault or a failure after the initial check. Reinstall only after diagnosing the original problem.

```sh
sudo systemctl disable --now turbospi.timer
systemctl status turbospi.service turbospi-rollback.service
sudo journalctl -b -u turbospi.service --no-pager
```

A reboot with the timer disabled is the simplest way to recover the original device tree. If remote access is lost, use a local console or mount the root filesystem offline and remove only the `etc/systemd/system/timers.target.wants/turbospi.timer` symlink. Do not modify firmware to remove this runtime overlay.

On the test system Linux warned about possible property leaks when removing runtime overlays. Avoid repeated overlay cycles. A desktop client may keep the DRM device open after disconnect. The kernel refused to unload the module with active references. Never force removal. Three module unload and reload cycles succeeded with the desktop stopped. Two warm reboots restored SSH. Cold boot, injected transfer faults and recovery after power loss have not been validated.
