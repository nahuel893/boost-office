# Calc: why deleting filtered rows and Remove Duplicates freeze, and the fixes

Status on 2026-12-14: both fixes are merged into `main` (pull request #2) and measured. They are not in a release yet.
The Lean models of the duplicate search and of the range deletions in `product/proofs` build with Lean v4.36.0.

## Results with the fixes

On a copy of the workbook below:

| Operation | Before | After |
|---|---|---|
| Delete 309 separate rows | about 14 min (extrapolated) | 14.5 s, plus 2.6 s to recalculate |
| Undo that deletion | 270 s with the deletion fixed alone | 11.8 s |
| Remove Duplicates on 5 columns, 24,307 rows, no duplicates | froze | under 0.1 s |

On the test documents (20,000 rows): deleting about 330 filtered rows went from 34.6 s to 5.1 s; Remove Duplicates
with 5,000 separate runs of duplicates went from 44.4 s to about 22 s, and undoing it from 139.5 s to 42 s. These
gain less because each run still makes its own undo record, which holds a copy of all the formulas.

Existing suites on the fixed build: `sc_ucalc` (125), `sc_ucalc_sharedformula` (27), `sc_uicalc` (91), `sc_uicalc2`
(73) and `UITest_calc_tests6` (19) pass.

## The symptom

On a workbook with one big sheet (75,000 rows, 53 columns, about 225,000 formula cells):

- Filtering a column, selecting the 309 visible rows and deleting them freezes Calc for many minutes, with automatic
  calculation on or off.
- Data > Remove Duplicates on 5 columns of a 24,000-row sheet freezes the same way.

## Measurements

Dev build, headless (`SAL_USE_VCLPLUGIN=svp`), automatic calculation off, on a copy of that workbook:

| Operation | Time |
|---|---|
| Delete 309 contiguous rows (one block) | 2.4 s |
| Delete 8 separate rows (one selection) | 21.2 s |
| Delete 20 separate rows (one selection) | 53.7 s |
| Delete 309 separate rows | about 14 min (extrapolated, about 2.6 s per span) |

The cost does not depend on how many rows are deleted. It depends on how many separate spans they form. A filter
makes the selected rows non-contiguous, so 309 filtered rows are up to 309 spans.

All four stack samples taken during the deletion were in the same place:

```
ScViewFunc::DeleteMulti > ScDocument::DeleteRow > ScDocument::UpdateReference > ScColumn::UpdateReference
  > ScFormulaCell::EndListeningTo > ScBroadcastAreaSlot::EndListeningArea > FindBroadcastArea (hash lookup)
```

## How the original code works

### Formula listening

Calc keeps the dependency graph as explicit registrations. Every formula cell is a listener (`SvtListener`) of what
it reads:

- a single-cell reference registers on that cell's broadcaster;
- a range reference registers on a broadcast area, kept in hash sets by `ScBroadcastAreaSlotMachine`
  (`sc/source/core/data/bcaslot.cxx`).

When a cell changes, its broadcaster tells the listeners to mark themselves dirty.

### Deleting one span: `ScDocument::DeleteRow`

`sc/source/core/data/document.cxx:1461`. For one span of rows it:

1. deletes the broadcast areas inside the span and shifts the ones below it (`DelBroadcastAreasInRange`,
   `UpdateBroadcastAreas`);
2. runs `UpdateReference` over the formulas of the whole document, which adjusts every reference that points at or
   below the span;
3. for every formula group that moved or whose references changed, calls `EndListeningTo` on each cell of the group
   and flags it as needing listening (`UpdateRefOnNonCopy::updateRefOnShift`,
   `sc/source/core/data/column.cxx:2039`);
4. deletes the cells and shifts the rest up (`ScTable::DeleteRow`);
5. registers every flagged cell again (`StartNeededListeners`).

Step 3 tears the listeners down even when the references did not change, because the cell itself moved. The code
carries an upstream note about it (tdf#129396): "investigate if that could be short-cut to avoid all the
EndListeningTo() / StartListeningTo() overhead".

### Deleting a multi-selection: `ScViewFunc::DeleteMulti`

`sc/source/ui/view/viewfunc.cxx:2017`. It collects the marked row spans (filtered rows are unmarked first), copies
the undo data once, then loops over the spans bottom-up and calls `ScDocument::DeleteRow` once per span. Every
iteration repeats steps 1 to 5 above for all the formulas, although almost nothing changes between two spans.

### Remove Duplicates: `ScTabViewShell::HandleDuplicateRecordsRemove`

`sc/source/ui/view/tabvwsh4.cxx:2058`. Two separate costs:

- **Search.** `lcl_CheckInArrayRows` compares each row with every unique row found so far, column by column.
- **Deletion.** It forces automatic calculation on, then calls `removeRange` once per run of duplicate rows. Each
  call is a full deletion pass like the one above, with its own undo record.

## Complexity

- `F`: formula cells that move or reference what moves (about 225,000 here).
- `r`: references per formula.
- `k`: separate spans in the selection.
- `n`: rows in the Remove Duplicates range; `c`: compared columns; `d`: runs of duplicate rows.

| Operation | Original | With the fixes |
|---|---|---|
| Delete one block of rows | O(F·r) | unchanged |
| Delete k separate spans | O(k·F·r) | O(F·r) once, plus k reference-only passes |
| Remove Duplicates, search | O(n²·c) | O(n·c) expected |
| Remove Duplicates, deletion | O(d·F·r) | O(F·r) once, plus d reference-only passes |

Each listener removal or registration is an O(1) average hash operation. The freeze comes from the count: 309 spans
times 225,000 formulas is about 70 million removals and as many registrations, each a cache miss.

## Fix 1: Remove Duplicates search

Replaces `lcl_CheckInArrayRows` and `lcl_CheckInArrayCols` with a `SeenRecords` class in `tabvwsh4.cxx`: an
`std::unordered_set` of record indexes whose hash and equality read the compared values straight from the data
array.

- The hash agrees with `uno::Any` equality, which is what the original compared with: numbers hash as `double` with
  0 and -0 alike, strings by `OUString::hashCode`. A number and the text of that number stay different, as before.
- The data array is read through const access. Non-const `Sequence::operator[]` copies the sequence.
- The per-row copy into a `aUnionArray` of unique records is gone.

Tests (`sc/qa/uitest/calc_tests/removeDuplicatesLarge.py`): 20,000 rows with a lookup sheet reading them, checking
the remaining data, the lookup results and that one Undo restores everything; and a small case pinning that values
equal across types stay apart. The deletion loop of Remove Duplicates runs under the guard of fix 2.

## Fix 2: delete all spans in one listening pass

`sc::ListeningPause` (`sc/inc/scopetools.hxx`) is an RAII guard for a run of structural changes:

1. it switches automatic calculation off, so no formula is interpreted while nothing listens;
2. `ScDocument::EndAllListeners()` ends the listening of every formula cell once, with its current, still correct
   references;
3. `ScDocument::SetNoListening(true)` makes `ScFormulaCell::StartListeningTo` return early. `EndListeningTo` has
   no such check: it does nothing because step 2 left the cells without broadcasters.
   `ScDocument::StartNeededListeners()` now returns early under that flag too, as it would register formula groups
   that nothing would end. Each pass then only adjusts references and moves cells;
4. on destruction it clears the flag and calls `ScDocument::StartAllListeners()` once, which registers formula groups
   as groups;
5. it then marks all formulas dirty (`ScDocument::SetAllFormulasDirty`) and restores automatic calculation. A
   formula tells its readers that it changed through its listeners, and during the pause there are none: without
   this step a formula reading another formula kept its old result (`=C1*2` over a `SUM` that lost rows). Which
   formulas changed is not known at the end, so all are calculated again: 2.6 s on the big workbook. It also marks
   every sheet as changed (`ScDocument::InvalidateStreamOnSave`), because dirty set this way does not, and an
   unchanged sheet is saved to .ods by copying its stored XML.

`SetNoListening`, a full restart of the listeners and all formulas dirty is the pattern `ScDocument::MoveTab`
already uses. The guard does nothing for a single span, so a plain block deletion keeps the original code path.

It is used by:

- `ScViewFunc::DeleteMulti`, around the per-span loop;
- `ScUndoDeleteMulti::Undo`, around the row insertions and the per-span copies back (each copy restarted the
  listening of the formula groups it touched: 270 s for 309 spans), and `ScUndoDeleteMulti::Redo`;
- `ScTabViewShell::HandleDuplicateRecordsRemove`, around the `removeRange` loop;
- `ScUndoListeningPause`, for undoing and redoing Remove Duplicates. Its runs are separate undo actions inside one
  undo list, so no scope can hold a guard around them. Two marker actions go around the run instead: undoing the
  list meets the last marker first, which starts the pause, and the first marker ends it; redoing goes the other
  way. The markers also lock the row heights, which every action of the run would set again for all the rows below
  it, and set them once at the end.

`ScUndoDeleteMulti::Undo` also brings the references of all formulas back under its guard
(`ScMoveUndo::UndoDrawAndRefs`); before, that copy ran after the guard and restarted listeners a second time.

Listeners that are not formula cells (charts, conditional formats, validations) are outside the guard and follow
the per-span path as before. Making all formulas dirty tells none of them, so every guarded operation ends with a
repaint of the grid on all sheets (`ScDocShell::PostPaintGridAll`): a conditional format is evaluated when it is
painted, and reads the new results then.

Test (`testDeleteSeparateRowsRepaintsConditionalFormat` in `sc/qa/unit/tiledrendering/tiledrendering2.cxx`): a cell
is formatted by a condition on a formula that reads another formula, on a row without formulas above the deleted
rows. After deleting two separate rows, undoing and redoing, the condition gives the new result and the cell is
inside what the view is told to paint. Without the repaint the redo step fails; the deletion and the undo already
reached the cell through other paints.

Test (`sc/qa/uitest/calc_tests/deleteFilteredRows.py`): 20,000 rows with two formula columns and a lookup sheet; it
filters, deletes the visible rows, then undoes and redoes. After each step it edits cells and checks that formulas
on the same row, through a range and on the other sheet follow, which is what a lost listener would break. It also
checks formulas whose own references do not change: one reading another formula, one summing a whole column and
one reading a lookup that turns into an error.

An independent review found the missing step 5 on 2026-11-23; the test did not cover formulas reading formulas
until then.

Further tests in the same file: deleting three separate spans of columns, with undo and redo; deleting filtered
rows with automatic calculation off (the next recalculation gives the new results, and the mode stays off); and
saving to `.ods` after a deletion. `removeDuplicatesLarge.py` also covers duplicate columns, the time of the undo
and the results of formulas reading formulas after remove, undo and redo.

## Proofs

`product/proofs` holds Lean models of the two algorithms with machine-checked proofs (see its README):

- the hash search of Remove Duplicates flags the same records as the old search, provided equal records hash alike;
  a counterexample shows the condition is needed, which is why `hashValue` gives 0 and -0 one hash;
- the first record is never a duplicate, so the loop never calls `aDelRanges.back()` on an empty vector, although
  `nPrevRowDeleted + 1 == nRow` holds at row 0;
- deleting the ranges of `aDelRanges` in order, with their `nRow - nDeleteCount` start rows, leaves the records that
  are not duplicates, in order, with and without a header row;
- deleting the spans of a multi-selection bottom-up leaves the rows that are not marked.

The listening pause is not modelled: it is a protocol of side effects, covered by the tests.

## Known limits

- A deletion of k spans still makes k reference-only passes: 14.5 s for 309 spans on the big workbook.
- Every guarded operation ends with a recalculation of all formulas, also the ones the deletion did not touch.
  With automatic calculation off the next F9 calculates the whole workbook. It is the price of not knowing which
  formulas changed during the pause; `ScDocument::MoveTab` pays the same.
- Undoing Remove Duplicates is still one action per run of duplicates: 42 s for 5,000 runs on the test document.
  One undo action for the whole removal would need its own undo data.
- The time limits of the tests are wall-clock seconds and can fail on a much slower machine.

## Not planned yet

Lowering the 2.4 s of a single deletion means not tearing the listeners down for cells that only moved (the
tdf#129396 note). It changes the core listening rules for every row and column shift, so it is left for later.

## Workaround without the fix

Sort the sheet so the rows to delete are contiguous, then delete them as one block: one pass, about 2.5 s on the
workbook above.
