PackPriorityOverride, MIT, sh-ayu
================================

Source: https://github.com/sh-ayu/PackPriorityOverride at dd062e8bf37a55d2e70d71a73b0dd535117e0c37 (local checkout).
The core is a snapshot; PackImporter.cpp additionally checks ownsStagedDir /
ownsStagedPath before it deletes a staged folder (same as standalone 44a23a6). For joint development set xmake option
--ppo_core_src=<absolute path to PPO src> to compile the standalone project's
core directly. Update the snapshot before packaging. No SDK is vendored.

The Windows host excludes ModMain and MemoryOperators (owned by JavaUI).
PackPriorityMod.cpp/.h use the standalone configuration and source folder,
stage inside JavaUI, check hook installation and drain callbacks before
unhooking outside the state lock. Keep those adaptations when updating.
JavaUI also adds PpoStartupStackHook / filterStartupStack: disabled packs are
taken off the startup stack, which LeviLamina fills with every pack below mods/.
The full restack is queued per client frame (pumpFrame), not on level ticks, so it
also runs while a local world is paused. Requests during a reload run after it.
