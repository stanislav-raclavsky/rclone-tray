# rclone tray

A native, minimalist (programmed in C, only ~60 KB) Windows tray indicator for scheduled rclone jobs.
The same executable runs in the notification area and wraps the rclone command from Task Scheduler.
Hover over the icon for details or right-click it to exit.

| Icon | Status | Description |
| --- | --- | --- |
| ![Idle](icons/idle.png) | Idle | No sync time recorded yet, or the last sync succeeded. Hover for the local completion time. |
| ![Syncing](icons/sync.png) | Syncing | Sync is running |
| ![Error](icons/sync-error.png) | Error | The last sync failed or ended before recording a result |

Why? I used to use Dropbox, but its client constantly consumes over 500 MB of memory-even when it’s doing nothing. To reclaim that 500 MB, I decided to switch to an [rclone](https://github.com/rclone/rclone) scheduled task and wrote this small app to serve as a visual indicator.

## Build

Open an MSYS2 UCRT64 shell with GCC, CMake 3.20 or newer, and Ninja installed.
From the project directory, run:

```sh
cmake --preset release
cmake --build --preset release
```

The build produces `release\rclone-tray.exe` with the icons embedded. Use the
`debug` preset for a debug build.

## Start the tray indicator

Run `rclone-tray.exe` without arguments. To start it automatically at sign-in,
press **Win+R**, enter `shell:startup`, and place a shortcut to the executable
in the folder that opens.

## Schedule a sync

Install rclone and configure your remote under the Windows account that will
run the task. In **Task Scheduler**, create a task under that same account and
choose a trigger for when the sync should run.

Set the action to **Start a program** and fill in these fields:

| Field | Example |
| --- | --- |
| **Program/script** | `C:\Tools\rclone-tray.exe` |
| **Add arguments** | `--run "C:\Tools\rclone.exe" sync "C:\My Files" "gdrive:Backup"` |

Substitute your actual executable paths, source, and configured remote. Run the
task manually once with the tray open to check the status. The indicator
refreshes about once a second, and the wrapper returns rclone's exit code to
Task Scheduler.

## Choose a status directory (optional)

By default, the app stores sync status under `%LOCALAPPDATA%\rclone-tray`.
To use a different base directory, pass `--temp-dir` to both the tray shortcut
and the scheduled task. Use the same absolute path in both places. The app
creates a `rclone-tray` subdirectory there.

| Where | Arguments |
| --- | --- |
| Tray shortcut | `--temp-dir "D:\Sync Status"` |
| Task Scheduler | `--temp-dir "D:\Sync Status" --run "C:\Tools\rclone.exe" sync "C:\My Files" "gdrive:Backup"` |

In the scheduled task, put `--temp-dir` before `--run`.


## License

MIT License (MIT)

Copyright © 2026 Stanislav Raclavsky

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

[Icons created by Uniconlabs - Flaticon](https://www.flaticon.com)