# Module contract for contributors

* C++20, namespace `ichor`, 4-space indent, `Source/` is the include root. `Source/core` and `Source/dsp` must not include JUCE.
* You own only the files named in your brief. Public signatures in the headers are frozen; add private members freely.
  If a contract is wrong or impossible, say so in your report instead of editing someone else's file.
* Audio-thread code (anything reached from render/process/noteOn): no allocation, locks, file access, logging or exceptions.
* Must be correct at 44.1, 48, 96 and 192 kHz, for every n in 1..kCtl (call sizes vary), and for the full range of every
  parameter, including jumping from min to max between calls. Never output NaN/Inf; recover if fed a huge or silent signal.
  Flush denormals in recursive state (Voice/Engine sets FTZ, but tools may not).
* Must build for arm64 and x86_64 with `-Wall -Wextra -Wshadow` and no warnings. No arch-specific intrinsics; write loops clang can vectorise.
* CPU matters: up to 32 voices x 3 oscillators x 16 unison, 4 filters per voice. Target is Release -O3.
* Comments: only for non-obvious reasoning. No filler.
* Tests: a self-contained `tests/test_<module>.cpp` with its own main(), returning non-zero on failure, that measures behaviour
  (spectra, levels, timing), not just that it runs.
* Commit and push every single finished change yourself, only your own files: rule 7 in `../WORKERS.md` ("Git after every change"). Build only in the scratch directory given in your brief, never inside the repo.
* User interface: macOS repaints and sends mouse events whenever it likes, including before the first frame and between a change to
  the sound and the message about it. `paint()` and every mouse handler must be right in those moments (1.1.0 crashed Live this
  way). In `Source/ui/viz`, call `sync()` first in mouse handlers, and let pages drive a picture only through `open()`, `step()` and
  `close()`. Check with `ichor_shots --viztest Abrupt`; `--viztest Layouts3` does the same to every control of layout 3 (0 to 4), with
  sounds, layouts and the editor itself disappearing at bad moments, and `--viztest Graphs` checks that graphs keep up with the sound.
  A host may restore a session on its own thread: read the patch only through the processor's getters, which copy under the lock
  (`--viztest Restores`, best with the address sanitizer).
* No real windows. Menus, tooltips and dialogs are windows too: thousands of them once blocked the window manager of the whole Mac. All
  of the above draws into images, with menus inside the picture, and `ichor_shots` ends before any window opens. Only the Mac debugger
  runs `--viztest Window` (12 real windows, too faint to see, one at a time) and `--viztest LayoutWindow` (15, or 3 with a layout number).
* A released parameter never changes: `tests/test_params.cpp` holds place, name, default, range, curve and list of every one against `tests/params_table.h`. If it fails, the source is wrong, not the table.
* Tests use a temporary home folder (`ichor_shots` sees to it for every `--` option), never the user's settings and presets.
