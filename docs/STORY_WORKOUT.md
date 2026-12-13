# Story workout extension for the local Kerosene build

This build of ViceHook 0.3.4 adds two optional operations for offline story mode, game 1.0.2.1.
It leaves the standard plugin ABI in place. The caller may request a single ordinary strength
or cardio gain or loss for the active character. The host chooses the script and method. An accepted
request means queued, and the plugin still needs to read the actual results.

The menu runs inside an engine command. Calling the script there would re-enter the interpreter.
The host holds a request only for the remainder of the same outer story call on the same worker.
It checks the linked module, character class, tier, mission hold, script heap and idle VM stack.
It passes the character and the game's current 24-byte tier definition to the original promotion.
Only when the script advanced exactly one tier does it remove the old decay timer with the game's
own helper. It does not manufacture individual exercise repetitions.

The loss path uses the game's own timer scheduler and maintenance callback (Jason 126BA7 and
263EC7, Lucia 0BCA8D and 255C96). It expires the selected track's maintenance event, checks for
progress after each callback and stops after one tier. The callback can process other naturally
due events. It does not advance the world clock. If the game refuses a step and the requested
timer is still pending, the host asks the game to restore the prior timer.

The profile layout and promotion paths were checked with LeonidaPedia's Game Modes script export.
The VM calling convention and post-return timing are based on the published findings of
[modpapi/ScriptHook VI](https://github.com/modpapi/scripthook-vi/blob/main/docs/TRAINER.md).
No ScriptHook VI installation is needed. No script bytecode is edited.

Build and run workouttest for synthetic dispatch tests, plus the standard selftest and reloadtest.
These do not establish in-game stability or save persistence. Keep both original files for rollback.
