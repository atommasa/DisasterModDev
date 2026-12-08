# RPG Id reference rename and migration

`RPGIdReferenceMigrationPlanner` owns the operation mode. Production Apply rebuilds the plan and compares the mode alongside ownership, index generation, edits, artifacts and issues before opening the transaction.

| Mode | Eligibility | Release redirect |
| --- | --- | --- |
| `DevelopmentRename` | Old Id absent from committed/prepared reservation history; new Id unreserved; registered ordinary owner | None |
| `ReleasedMigration` | Old Id belongs to the canonical current Release; new Id unreserved | Persisted handoff to the next Release |

Both modes require distinct valid same-type Ids, one exact old owner, an unclaimed target, complete reference coverage, certified writers and writable artifacts. Production planning additionally requires a clean authored workspace and no unfinished migration saves. Development Rename rejects GameZone and unregistered owner classes. Clear is not a reference rename.

The Claim widget offers **Apply Rename** for referenced unsealed ordinary owners: Item, Character, Character Appearance, Ability and MapMarker. **Apply Migration** remains the current-Release action. The owner-only Claim writer still requires zero references; the widget routes a complete referenced Change through the migration workflow instead.

Both production planning passes use the common Claim authoring preflight. Wrong numeric length, wrong type, stale owner, read-only owner, play/Cook, dirty workspace and unresolved identity reservations remain blocked. The post-audit pass also catches packages dirtied while inspecting references.

## Save convergence

`FRPGIdMigrationSaveStore` owns the save journal. The production instance lives under `Saved/IronicRPG/RPGIdMigrationSaves/<operation-guid>/`:

- `journal.bin` has a versioned, bounded format and is replaced through a temporary file.
- `<index>.before` contains the exact original file bytes. Backups and their hashes are verified before any authored mutation.
- Required package/config filenames, original fingerprints, successful save receipts, operation mode and Undo direction are persisted.
- The transaction participant records the same Undo/Redo direction as the owner, references, config and redirect handoff.

Apply fully prepares the writers, snapshots every required artifact, and only then opens the transaction. Config persistence during Commit records its own save receipt. Package receipts only come from successful authored saves to the original filename; autosave, procedural saves and Cook do not finish an operation.

Claim mutation, owner deletion, another migration, Release Preview/Seal/Resume and Release validation remain blocked while required artifacts are unsaved or mismatched. Prepared Release Abort remains available. A successful save of one package does not release the operation gate. Completion requires all receipts to match current disk bytes and every loaded required package to be clean.

Undo after successful saving reopens convergence. `Save All` writes the undone values; Redo reopens it again for forward values. Undo save receipts are independent of original backup hashes because reserializing a semantically restored package can produce different bytes. Backups remain available for recovery; completed records are retained to preserve later Undo/Redo within that Editor session.

The journal makes interrupted multi-file saves detectable and recoverable. Saving several packages is sequential; a filesystem-wide atomic commit is not assumed.

## Author workflow

The Claim panel shows the current status and any preview or blockers. Hover **?** beside **Check Current** for Claim, Rename and Migration guidance. Use **Check** on a change draft to inspect references.

1. Open an ordinary Asset, choose **Change Id**, enter the new full Id, then **Check**. A complete referenced change shows the edit/artifact count and **Apply Rename**. An unsupported reference, coverage gap or unwritable artifact keeps Apply disabled.
2. Choose **Apply Rename** and confirm. The confirmation names old/new Ids, reference/artifact counts, config writes and player-save scope. Packages remain dirty. Choose **Open RPGId Manager** in the Claim panel, or **Tools > RPGId Manager**. Both focus the same dockable tab.
3. Choose **Save All Migration Packages**. This saves only the operation's packages through UE's saving helper, after confirming they remain writable. The package-selection dialog and checkout step are skipped. Invoke it outside an active editor script.
4. UE **Save All** is also supported. Use **Refresh Save Status** after ordinary per-package saves or Undo/Redo to verify convergence.
5. Once converged, Released Migration continues to Release Seal. Development Rename creates no save-version redirect.

The same checks apply to UI and commandlet Release entry points. A writer, snapshot, save, rollback or recovery failure retains a diagnostic and keeps the gate closed. Config mutation still participates in the existing transaction participant; it is not deferred to the package Save All button.

Typing, Suggest, Cancel and externally changing the owner invalidate the previous Preview. Cancelling the confirmation leaves the ready draft intact without opening a transaction. Apply always rebuilds and compares a fresh plan, even if the button remains visible after an external workspace change.

Initial Claim, zero-reference Change and zero-reference Clear retain their owner-only workflow. Referenced Clear remains blocked. GameZone continues to use its coordinator and does not enter Development Rename.

### RPGId Manager

The single global Tools entry contains pending migration saves, an expandable **Advanced: Release** section and **Advanced: Diagnostics** for the reference index. Opening it again focuses the existing tab and preserves its Release draft. Release history is inspected only when that section is first expanded or explicitly refreshed, and after Release actions. Resume and Abort Prepared appear only when a verified prepared Release exists. Preview, confirmation, Seal, Undo barrier and redirect consumption still use the original Release workflow.

Index status and pending saves update from the existing stores without scanning references during Slate repaint. Rebuild and Cancel report inline; rebuilding invalidates previous Check evidence. **Refresh Save Status** remains an explicit convergence check. Offline recovery still requires the Editor to be closed; no journal-reset or in-memory restore action is added.

**Create RPG Asset** opens the existing Wizard with an unrestricted DataAssets-root context. The Content Browser Add and folder context-menu entries retain their folder-specific type restrictions. **Category Settings** opens the original Project Settings page; the Manager does not host a second category draft or change Runtime settings.

### Manual acceptance

1. With saved ordinary owner/reference assets, Check a valid new Id. Verify Preview lists the references and leaves every package clean.
2. Cancel the draft and the confirmation separately; neither should change owner/reference values or create pending saves.
3. Confirm Apply Rename. Verify owner, native references and supported Blueprint literals change together, packages are dirty, and the save-workflow button appears.
4. Save All, Undo, Save All, Redo and Save All. Verify values and AssetManager resolution in each direction.
5. After complete saving, restart Editor and verify owner/reference values remain correct. For a partial save, verify the journal blocks another identity change/Release and use recovery on a disposable project copy.
6. Verify malformed/wrong-type/colliding candidates, dirty references, referenced Clear and GameZone do not obtain an actionable Development Rename.

## Restart and recovery

A complete journal can be verified after restart. A partial operation cannot resume by saving the reloaded packages, because unsaved reference edits no longer exist in memory. Its saved originals must be restored first.

Close the Editor, then inspect the production journal:

```powershell
& 'D:\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' 'D:\DisasterModDev\DisasterModDev.uproject' -run=RPGIdMigrationSave -unattended -nop4 -NullRHI
```

To explicitly restore original files:

```powershell
& 'D:\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' 'D:\DisasterModDev\DisasterModDev.uproject' -run=RPGIdMigrationSave -RestoreOriginal -unattended -nop4 -NullRHI
```

Recovery requires the affected packages to be unloaded, the target files writable, all backups verified, and existing target bytes to match an original or known save receipt. External changes are refused rather than overwritten. Each restored file is replaced via a temporary file; an interrupted recovery retains its journal for retry. Recovery removes an exact matching pending Release redirect only after restoring the original artifacts.

Malformed/unsupported journals fail closed. Keep the operation directory when diagnosing corruption. Removing a journal by hand discards evidence and does not repair its authored files.

## Scope

- GameZone owner migration still requires binding/Bake coordinator integration. SubZone remains frozen.
- An exact writer target in an external package absent from the certified plan is rejected during preflight. Package sidecars (`.uexp`, `.ubulk`, `.uptnl`) are rejected until recovery covers those files.
- Source control checkout is explicit. Read-only artifacts remain blocked.
- Connected runtime values, arbitrary strings, C++ literals and development player slots are outside the authored-reference guarantee.
- This editor-local journal is not a Release lineage catalog and does not add Runtime dependencies.

## Verification

`IronicRPG.RPGId.SaveMigration` covers mode selection, conditional redirect handoff, stale-mode rejection, certified writer rollback, save receipts, partial-save reload, external-change/corrupt-journal refusal, original-byte recovery, real `.uasset` Save All and Undo/Redo.

`SaveMigration.DevelopmentAuthoring` additionally exercises the real Slate Claim widget: draft Check, default-No confirmation, Cancel, Preview invalidation, confirmed Apply with an injected confirmation adapter, explicit Save All and Undo/Redo. It uses production planner/Apply and package save callbacks with an isolated journal and Category store. Common authoring guards and all five ordinary registrations are covered; the native modal dialog's desktop presentation remains a manual check.

The independent-process acceptance uses the same `SaveConvergence.IndependentProcessRecovery` Automation test in two separate Editor processes, first with `-RPGIdMigrationSavePhase=Write`, then `-RPGIdMigrationSavePhase=Read`. Fixtures live only under `Saved/Automation/RPGIdMigrationSave/IndependentProcess`; the Read phase verifies recovery and removes them.
